#include "stpch.h"
#include "Strata/Scripting/ScriptGlue.h"

#include "Strata/Renderer/PixelTexture.h"
#include "Strata/Simulation/MaterialWorld.h"
#include "Strata/Simulation/MaterialWorldPainter.h"

#include <pybind11/native_enum.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <span>

namespace Strata {

	namespace {

		constexpr int64_t c_MaxWorldSize = MaterialWorld::MaxSize;
		constexpr int64_t c_MinCoordinate = std::numeric_limits<int32_t>::min();
		constexpr int64_t c_MaxCoordinate = std::numeric_limits<int32_t>::max();

		// A world as scripts hold it: strata.MaterialWorld. The painter draws it into the
		// texture that scripts name.
		struct ScriptMaterialWorld
		{
			Scope<MaterialWorld> World;
			Scope<MaterialWorldPainter> Painter;
			// Kept between calls of collision_rects so that they allocate no more than their list.
			std::vector<CellRect> Rects;
		};

		int64_t RequireRange(int64_t value, int64_t first, int64_t last, const char* name)
		{
			if (value < first || value > last)
				throw py::value_error(fmt::format("{0} has to be from {1} to {2}, not {3}", name, first, last, value));

			return value;
		}

		// A column or a row that a script names: any that a cell could have, in the world or not.
		int32_t ToCoordinate(int64_t value, const char* name)
		{
			return (int32_t)RequireRange(value, c_MinCoordinate, c_MaxCoordinate, name);
		}

		// The cell that a script names, which need not lie within the world. Braces evaluate
		// their parts from left to right, so that of two mistakes the first is reported.
		glm::ivec2 ToCell(int64_t x, int64_t y)
		{
			return { ToCoordinate(x, "x"), ToCoordinate(y, "y") };
		}

		// The rectangle of cells that a script names, which need not lie within the world.
		CellRect ToRect(int64_t x, int64_t y, int64_t width, int64_t height, int64_t maxSize = c_MaxCoordinate)
		{
			return {
				ToCoordinate(x, "x"), ToCoordinate(y, "y"),
				(int32_t)RequireRange(width, 0, maxSize, "width"), (int32_t)RequireRange(height, 0, maxSize, "height")
			};
		}

		CellRect GetBounds(const MaterialWorld& world)
		{
			return { 0, 0, (int32_t)world.GetWidth(), (int32_t)world.GetHeight() };
		}

		// The number of a material that a script names, which the world has to have.
		MaterialId ToMaterial(const MaterialWorld& world, int64_t value)
		{
			return (MaterialId)RequireRange(value, 0, (int64_t)world.GetMaterials().GetCount() - 1, "material");
		}

		uint32_t ToDamage(int64_t value)
		{
			return (uint32_t)RequireRange(value, 0, std::numeric_limits<uint8_t>::max(), "amount");
		}

		int32_t ToRadius(int64_t value)
		{
			return (int32_t)RequireRange(value, 0, c_MaxWorldSize, "radius");
		}

		MaterialDefinition CreateMaterial(const std::string& name, MaterialKind kind, float density, const glm::vec4& color, float colorVariation,
			int64_t dispersion, int64_t hardness, int64_t breaksInto)
		{
			RequireFinite(density, "density");
			RequireFinite(color, "color");
			for (int channel = 0; channel < 4; channel++)
			{
				if (color[channel] < 0.0f || color[channel] > 1.0f)
					throw py::value_error(fmt::format("the parts of color have to be from 0 to 1, not ({0}, {1}, {2}, {3})", color.r, color.g, color.b, color.a));
			}
			if (!std::isfinite(colorVariation) || colorVariation < 0.0f || colorVariation > 1.0f)
				throw py::value_error(fmt::format("color_variation has to be from 0 to 1, not {0}", colorVariation));

			MaterialDefinition definition;
			definition.Name = name;
			definition.Kind = kind;
			definition.Density = density;
			definition.Color = color;
			definition.ColorVariation = colorVariation;
			definition.Dispersion = (uint32_t)RequireRange(dispersion, 0, MaterialTable::MaxDispersion, "dispersion");
			definition.Hardness = (uint8_t)RequireRange(hardness, 0, std::numeric_limits<uint8_t>::max(), "hardness");
			definition.BreaksInto = (MaterialId)RequireRange(breaksInto, 0, MaterialTable::MaxMaterials - 1, "breaks_into");
			return definition;
		}

		std::unique_ptr<ScriptMaterialWorld> CreateWorld(int64_t width, int64_t height, const std::vector<MaterialDefinition>& materials, const py::int_& seed,
			int64_t threads)
		{
			RequireScriptThread();

			MaterialWorldSpecification specification;
			specification.Width = (uint32_t)RequireRange(width, 1, c_MaxWorldSize, "width");
			specification.Height = (uint32_t)RequireRange(height, 1, c_MaxWorldSize, "height");
			if (materials.size() >= MaterialTable::MaxMaterials)
				throw py::value_error(fmt::format("a world has at most {0} materials, not {1}", MaterialTable::MaxMaterials - 1, materials.size()));

			MaterialTable table;
			for (const MaterialDefinition& material : materials)
			{
				if (material.BreaksInto > materials.size())
				{
					throw py::value_error(fmt::format("the material '{0}' breaks into material {1}, and the world has the materials from 0 to {2}",
						material.Name, (uint32_t)material.BreaksInto, materials.size()));
				}

				table.Add(material);
			}

			// Any whole number is a seed, of which the lowest 64 bits count: negative ones too.
			specification.Seed = PyLong_AsUnsignedLongLongMask(seed.ptr());
			RequireRange(threads, 0, MaterialWorld::MaxThreads, "threads");
			specification.ThreadCount = threads == 0 ? MaterialWorld::GetRecommendedThreadCount() : (uint32_t)threads;

			std::unique_ptr<ScriptMaterialWorld> world = std::make_unique<ScriptMaterialWorld>();
			world->World = MaterialWorld::Create(specification, table);
			world->Painter = CreateScope<MaterialWorldPainter>(*world->World);
			return world;
		}

		py::bytes GetMaterials(const ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t width, int64_t height)
		{
			RequireScriptThread();
			const CellRect region = ToRect(x, y, width, height, c_MaxWorldSize);

			// The bytes of the result are written where Python keeps them: empty for what lies
			// outside of the world, and the cells of the world for the rest.
			const size_t size = (size_t)region.Width * (size_t)region.Height;
			py::bytes result = py::reinterpret_steal<py::bytes>(PyBytes_FromStringAndSize(nullptr, (Py_ssize_t)size));
			if (!result)
				throw py::error_already_set();

			MaterialId* materials = reinterpret_cast<MaterialId*>(PyBytes_AS_STRING(result.ptr()));
			std::memset(materials, 0, size);
			const CellRect inside = region.Intersect(GetBounds(*world.World));
			if (!inside.IsEmpty())
			{
				MaterialId* first = materials + (size_t)(inside.Y - region.Y) * (size_t)region.Width + (size_t)(inside.X - region.X);
				world.World->ReadMaterials(inside, first, (uint32_t)region.Width);
			}

			return result;
		}

		void SetMaterials(ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t width, int64_t height, const py::object& materials)
		{
			RequireScriptThread();
			const CellRect region = ToRect(x, y, width, height, c_MaxWorldSize);

			const BorrowedBuffer buffer(materials, "materials");
			const std::span<const uint8_t> bytes = buffer.GetBytes();
			const uint64_t expected = (uint64_t)region.Width * (uint64_t)region.Height;
			if (bytes.size() != expected)
				throw py::value_error(fmt::format("materials has {0} bytes, and {1}x{2} cells take {3}: one a cell", bytes.size(), width, height, expected));

			const uint32_t count = world.World->GetMaterials().GetCount();
			for (size_t index = 0; index < bytes.size(); index++)
			{
				if (bytes[index] >= count)
				{
					throw py::value_error(fmt::format("materials names material {0} for the cell at {1}, {2}, and the world has the materials from 0 to {3}",
						(uint32_t)bytes[index], x + (int64_t)(index % (size_t)region.Width), y + (int64_t)(index / (size_t)region.Width), count - 1));
				}
			}

			const CellRect inside = region.Intersect(GetBounds(*world.World));
			if (!inside.IsEmpty())
			{
				const MaterialId* first = bytes.data() + (size_t)(inside.Y - region.Y) * (size_t)region.Width + (size_t)(inside.X - region.X);
				world.World->WriteMaterials(inside, first, (uint32_t)region.Width);
			}
		}

		py::object RayCast(const ScriptMaterialWorld& world, const glm::vec2& start, const glm::vec2& end)
		{
			RequireScriptThread();
			RequireFinite(start, "start");
			RequireFinite(end, "end");
			const std::optional<MaterialRayHit> hit = world.World->RayCast(start, end);
			return hit ? py::cast(*hit) : py::object(py::none());
		}

		py::list GetCollisionRects(ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t width, int64_t height)
		{
			RequireScriptThread();
			world.World->GetCollisionRects(ToRect(x, y, width, height), world.Rects);

			py::list result(world.Rects.size());
			for (size_t index = 0; index < world.Rects.size(); index++)
			{
				const CellRect& rect = world.Rects[index];
				result[index] = py::make_tuple(rect.X, rect.Y, rect.Width, rect.Height);
			}
			return result;
		}

		void Draw(ScriptMaterialWorld& world, const Ref<PixelTexture>& texture, int64_t x, int64_t y)
		{
			RequireScriptThread();
			RequireRange(x, -c_MaxWorldSize, c_MaxWorldSize, "x");
			RequireRange(y, -c_MaxWorldSize, c_MaxWorldSize, "y");
			world.Painter->Paint(texture, (int32_t)x, (int32_t)y);
		}

		void BindMaterial(py::class_<MaterialDefinition>& type)
		{
			type.def(py::init(&CreateMaterial), py::arg("name"), py::arg("kind"), py::kw_only(), py::arg("density") = 1.0f,
				py::arg("color") = glm::vec4(1.0f), py::arg("color_variation") = 0.0f, py::arg("dispersion") = 0, py::arg("hardness") = 0,
				py::arg("breaks_into") = 0,
				"Describes a material. Raises ValueError for a value that is not finite, or outside of what its property says.");
			type.def_property_readonly("name", [](const MaterialDefinition& material) { return material.Name; },
				"What the game calls the material. The simulation does not use it.");
			type.def_property_readonly("kind", [](const MaterialDefinition& material) { return material.Kind; }, "How its cells behave.");
			type.def_property_readonly("density", [](const MaterialDefinition& material) { return material.Density; },
				"How heavy a cell is. Powders and liquids sink through powders, liquids and gases that are lighter, and gases rise through those that are heavier, by trading places with them. Only the order of the densities matters; equal ones do not mix.");
			type.def_property_readonly("color", [](const MaterialDefinition& material) { return material.Color; },
				"The color of the material: red, green, blue and alpha from 0 to 1, with straight alpha.");
			type.def_property_readonly("color_variation", [](const MaterialDefinition& material) { return material.ColorVariation; },
				"How much the brightness of single cells differs from color, from 0 (not at all) to 1 (from black to twice as bright). Every cell keeps the shade it was made with.");
			type.def_property_readonly("dispersion", [](const MaterialDefinition& material) { return material.Dispersion; },
				"How far a liquid flows sideways in a step, and a gas under a ceiling, in cells: from 0 to 16. Other kinds do not use it.");
			type.def_property_readonly("hardness", [](const MaterialDefinition& material) { return (uint32_t)material.Hardness; },
				"For solids: how much damage a cell takes before it breaks (see MaterialWorld.damage), from 0 to 255. 0 makes the material unbreakable. Other kinds do not use it.");
			type.def_property_readonly("breaks_into", [](const MaterialDefinition& material) { return (uint32_t)material.BreaksInto; },
				"The number of the material that a broken solid turns into, from 0 to 255, such as the powder of dirt for a block of dirt. 0 makes it vanish.");
			type.def("__repr__", [](const MaterialDefinition& material) { return fmt::format("<strata.Material '{0}'>", material.Name); });
		}

		void BindHit(py::class_<MaterialRayHit>& type)
		{
			type.def_property_readonly("x", [](const MaterialRayHit& hit) { return hit.Cell.x; }, "The column of the cell that was hit.");
			type.def_property_readonly("y", [](const MaterialRayHit& hit) { return hit.Cell.y; }, "The row of the cell that was hit.");
			type.def_property_readonly("point", [](const MaterialRayHit& hit) { return hit.Point; }, "Where the ray entered the cell, in cells.");
			type.def_property_readonly("normal", [](const MaterialRayHit& hit) { return hit.Normal; },
				"The direction straight out of the side of the cell that the ray entered through: (0, -1) for its top, as rows count down. Zero when the ray began in the cell.");
			type.def_property_readonly("distance", [](const MaterialRayHit& hit) { return hit.Distance; },
				"How far the ray went before it entered the cell, in cells.");
			type.def("__repr__", [](const MaterialRayHit& hit) { return fmt::format("<strata.MaterialRaycastHit of the cell {0}, {1}>", hit.Cell.x, hit.Cell.y); });
		}

		void BindWorld(py::class_<ScriptMaterialWorld>& type)
		{
			type.def(py::init(&CreateWorld), py::arg("width"), py::arg("height"), py::arg("materials"), py::arg("seed") = 0, py::arg("threads") = 0,
				"Makes a world of empty cells that is width cells wide and height cells high, each from 1 to 32768, with up to 255 materials: the first of materials is material 1. Raises ValueError when a material breaks into a material that the world does not have. Worlds with the same seed that are given the same changes look the same after the same steps, on any number of threads. Any whole number is a seed, of which the lowest 64 bits count: -1 is the seed 2**64 - 1. threads says how many threads simulate the steps, from 1 to 64, or 0 for as many as suit the processor.");

			type.def_property_readonly("width", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetWidth();
			}, "How many cells wide the world is.");
			type.def_property_readonly("height", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetHeight();
			}, "How many cells high the world is.");
			type.def_property_readonly("seed", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetSeed();
			}, "The lowest 64 bits of the seed that the world was made with: the seed modulo 2**64, from 0 to 2**64 - 1.");
			type.def_property_readonly("material_count", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetMaterials().GetCount();
			}, "How many materials the world has, the empty one included: one more than the number of its last material.");
			type.def_property("threads",
				[](const ScriptMaterialWorld& world)
				{
					RequireScriptThread();
					return world.World->GetThreadCount();
				},
				[](ScriptMaterialWorld& world, int64_t threads)
				{
					RequireScriptThread();
					world.World->SetThreadCount((uint32_t)RequireRange(threads, 1, MaterialWorld::MaxThreads, "threads"));
				}, "How many threads simulate the steps, from 1 to 64. The outcome of a step is the same with any number of them.");
			type.def_property_readonly("step_count", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetStatistics().StepCount;
			}, "How many steps have been simulated.");
			type.def_property_readonly("simulated_cells", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetStatistics().SimulatedCells;
			}, "How many cells the last step looked at: those around the cells that changed. 0 in a world in which nothing moves.");
			type.def_property_readonly("step_milliseconds", [](const ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				return world.World->GetStatistics().StepMilliseconds;
			}, "How long the last step took, in milliseconds.");

			type.def("get_material", [](const ScriptMaterialWorld& world, int64_t x, int64_t y)
			{
				RequireScriptThread();
				const glm::ivec2 cell = ToCell(x, y);
				return (uint32_t)world.World->GetMaterial(cell.x, cell.y);
			}, py::arg("x"), py::arg("y"), "The number of the material of the cell at x, y; 0 outside of the world.");
			type.def("set_material", [](ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t material)
			{
				RequireScriptThread();
				const glm::ivec2 cell = ToCell(x, y);
				world.World->SetCell(cell.x, cell.y, ToMaterial(*world.World, material));
			}, py::arg("x"), py::arg("y"), py::arg("material"), "Makes the cell at x, y a new cell of a material, 0 to empty it.");
			type.def("fill_rect", [](ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t width, int64_t height, int64_t material)
			{
				RequireScriptThread();
				const CellRect rect = ToRect(x, y, width, height);
				world.World->FillRect(rect, ToMaterial(*world.World, material));
			}, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("material"),
				"Makes every cell of the rectangle at x, y of width by height cells a new cell of a material.");
			type.def("fill_circle", [](ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t radius, int64_t material)
			{
				RequireScriptThread();
				const glm::ivec2 center = ToCell(x, y);
				const int32_t reach = ToRadius(radius);
				world.World->FillCircle(center.x, center.y, reach, ToMaterial(*world.World, material));
			}, py::arg("x"), py::arg("y"), py::arg("radius"), py::arg("material"),
				"Makes every cell whose distance from the cell at x, y is at most radius cells, from 0 to 32768, a new cell of a material: a single cell for a radius of 0.");
			type.def("get_materials", &GetMaterials, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"),
				"The numbers of the materials of the cells of the rectangle at x, y of width by height cells, each up to 32768: one byte a cell, row by row from the top.");
			type.def("set_materials", &SetMaterials, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("materials"),
				"Makes every cell of the rectangle at x, y of width by height cells, each up to 32768, a new cell of the material that materials names for it: bytes, a bytearray, a memoryview, an array or another object with the buffer protocol that holds one byte for every cell, row by row from the top, as get_materials gives them. Nothing is written when a byte names no material of the world. Raises ValueError when a byte names no material of the world, when materials does not hold one byte for every cell or its bytes are not in one piece, and the error of materials itself when it does not lend its bytes.");

			type.def("damage", [](ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t radius, int64_t amount)
			{
				RequireScriptThread();
				const glm::ivec2 center = ToCell(x, y);
				const int32_t reach = ToRadius(radius);
				return world.World->Damage(center.x, center.y, reach, ToDamage(amount));
			}, py::arg("x"), py::arg("y"), py::arg("radius"), py::arg("amount"),
				"Wears down the breakable solids whose distance from the cell at x, y is at most radius cells, from 0 to 32768, by amount each, from 0 to 255. A cell that has taken as much damage as the hardness of its material turns into what the material breaks into, in the same shade. Returns how many cells broke.");
			type.def("damage_rect", [](ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t width, int64_t height, int64_t amount)
			{
				RequireScriptThread();
				const CellRect rect = ToRect(x, y, width, height);
				return world.World->DamageRect(rect, ToDamage(amount));
			}, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("amount"),
				"Wears down the breakable solids of the rectangle at x, y of width by height cells by amount each, as damage does those of a circle. Returns how many cells broke.");
			type.def("step", [](ScriptMaterialWorld& world)
			{
				RequireScriptThread();
				world.World->Step();
			}, "Moves every cell that can move by one step.");

			type.def("is_blocking", [](const ScriptMaterialWorld& world, int64_t x, int64_t y)
			{
				RequireScriptThread();
				const glm::ivec2 cell = ToCell(x, y);
				return world.World->IsBlocking(cell.x, cell.y);
			}, py::arg("x"), py::arg("y"),
				"Whether the cell at x, y blocks characters and rays: a solid or a powder, moving or not. Liquids, gases and empty cells do not, and neither do cells outside of the world.");
			type.def("any_blocking", [](const ScriptMaterialWorld& world, int64_t x, int64_t y, int64_t width, int64_t height)
			{
				RequireScriptThread();
				return world.World->AnyBlockingInRect(ToRect(x, y, width, height));
			}, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"),
				"Whether any cell of the rectangle at x, y of width by height cells is blocking, as for is_blocking.");
			type.def("raycast", &RayCast, py::arg("start"), py::arg("end"),
				"The first blocking cell on the way from start to end, both in cells, where the cell x, y covers the points from (x, y) up to but not including (x + 1, y + 1), so a ray that starts on the right or bottom edge of the world and points away from it hits nothing, or None. Raises ValueError for a point that is not finite.");
			type.def("collision_rects", &GetCollisionRects, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"),
				"Rectangles, each as (x, y, width, height), that together cover exactly the blocking cells of the rectangle at x, y of width by height cells, without overlapping: few of them, for colliders. Those of a part of the world are made again only when its blocking cells changed.");

			type.def("draw", &Draw, py::arg("texture").none(false), py::arg("x") = 0, py::arg("y") = 0,
				"Draws the cells of the world from x, y on, each from -32768 to 32768, into a PixelTexture, one texel a cell: all that the texture shows the first time and for another texture, x or y than the last time, and otherwise only the parts of the world that changed since, which are then all that the texture uploads. Texels beyond the edges of the world are transparent. What else was drawn into the texture stays where the world does not change.");

			type.def("__repr__", [](const ScriptMaterialWorld& world)
			{
				return fmt::format("<strata.MaterialWorld of {0}x{1} cells>", world.World->GetWidth(), world.World->GetHeight());
			});
		}

	}

	void BindSimulation(py::module_& module)
	{
		py::native_enum<MaterialKind>(module, "MaterialKind", "enum.Enum", "How the cells of a material behave in a MaterialWorld.")
			.value("SOLID", MaterialKind::Solid, "Stays where it is, such as rock or dirt. Damage can break it.")
			.value("POWDER", MaterialKind::Powder, "Falls, and slides down diagonally into piles, such as sand.")
			.value("LIQUID", MaterialKind::Liquid, "Falls, slides down diagonally and flows sideways, such as water.")
			.value("GAS", MaterialKind::Gas, "Rises, slides up diagonally and flows sideways under ceilings, such as steam.")
			.finalize();

		// The classes first, so that the signatures of the functions name them.
		py::class_<MaterialDefinition> material(module, "Material",
			"What a material of a MaterialWorld is: how its cells move, how heavy they are, what they look like and how they break. Games make theirs from their data, and a world keeps a copy of those it is made with.",
			py::is_final());
		py::class_<MaterialRayHit> hit(module, "MaterialRaycastHit", "Where a ray met a blocking cell of a MaterialWorld (see MaterialWorld.raycast).",
			py::is_final());
		py::class_<ScriptMaterialWorld> world(module, "MaterialWorld",
			"A world of material cells seen from the side, in which sand falls and piles up, water flows and levels out, gas rises, and rock stays where it is until it is broken: a falling-sand simulation. Cells are named by their column x, from 0 at the left, and their row y, from 0 at the top down, as the texels of a PixelTexture are. The edges of the world are walls. Material 0 is empty, air, and the materials that the world is made with are numbered from 1 on. Cells outside of the world are empty to those who read them, and writing them changes nothing. Columns and rows are from -2147483648 to 2147483647, and widths and heights of rectangles from 0 to 2147483647 where a method names no other range: other numbers raise ValueError, and those beyond -2**63 to 2**63 - 1 TypeError. Empty parts of the world take no memory, and parts in which nothing moves take no time.",
			py::is_final());

		BindMaterial(material);
		BindHit(hit);
		BindWorld(world);
	}

}

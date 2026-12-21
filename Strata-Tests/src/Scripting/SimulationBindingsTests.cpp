#include "ScriptTestUtils.h"
#include "GraphicsTestUtils.h"

#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// What the tests of the worlds of scripts begin with: the materials of a small game, and
	// their numbers.
	constexpr std::string_view c_Materials = R"py(
		import array
		import math
		import threading

		import strata
		from strata import Material, MaterialKind, MaterialRaycastHit, MaterialWorld, PixelTexture, SpriteRenderer, Vec2, Vec4
		from strata_tests import check_raises

		materials = [
			Material("Rock", MaterialKind.SOLID, density=3, color=(0.5, 0.5, 0.5, 1)),
			Material("Dirt", MaterialKind.SOLID, density=2, color=(0.5, 0.25, 0, 1), hardness=10, breaks_into=3),
			Material("Sand", MaterialKind.POWDER, density=1.5, color=(1, 1, 0, 1)),
			Material("Water", MaterialKind.LIQUID, density=1, color=(0, 0, 1, 0.5), dispersion=5),
			Material("Steam", MaterialKind.GAS, density=0.01, color=(1, 1, 1, 0.25), dispersion=3),
		]
		ROCK, DIRT, SAND, WATER, STEAM = range(1, 6)
	)py";

	// Runs Python code that begins with the materials of c_Materials.
	PythonResult RunWithMaterials(std::string_view code)
	{
		return RunPython(Dedent(c_Materials) + "\n" + Dedent(code));
	}

	Ref<PixelTexture> GetPixelTexture(const Entity& entity)
	{
		return std::dynamic_pointer_cast<PixelTexture>(entity.GetComponent<SpriteRendererComponent>().Texture.Get());
	}

}

TEST_CASE("Scripts describe the materials of their worlds", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunPython(R"py(
		import math

		from strata import Material, MaterialKind, Vec4
		from strata_tests import check_raises

		assert [(kind.name, kind.value) for kind in MaterialKind] == [("SOLID", 1), ("POWDER", 2), ("LIQUID", 3), ("GAS", 4)]

		# A material is what its kind makes it unless more is said.
		sand = Material("Sand", MaterialKind.POWDER)
		assert (sand.name, sand.kind, sand.density, sand.color, sand.color_variation) == ("Sand", MaterialKind.POWDER, 1, Vec4(1, 1, 1, 1), 0)
		assert (sand.dispersion, sand.hardness, sand.breaks_into) == (0, 0, 0)
		assert repr(sand) == "<strata.Material 'Sand'>"

		dirt = Material("Dirt", MaterialKind.SOLID, density=2.5, color=(0.5, 0.25, 0.125, 0.75), color_variation=0.25, dispersion=16, hardness=255,
			breaks_into=255)
		assert (dirt.name, dirt.kind, dirt.density, dirt.color, dirt.color_variation) == ("Dirt", MaterialKind.SOLID, 2.5, Vec4(0.5, 0.25, 0.125, 0.75), 0.25)
		assert (dirt.dispersion, dirt.hardness, dirt.breaks_into) == (16, 255, 255)
		steam = Material("", MaterialKind.GAS, density=-0.5, color=Vec4(0, 0, 0, 0), color_variation=1)
		assert (steam.name, steam.kind, steam.density, steam.color, steam.color_variation) == ("", MaterialKind.GAS, -0.5, Vec4(0, 0, 0, 0), 1)
		assert Material("Water", MaterialKind.LIQUID).kind == MaterialKind.LIQUID

		# Materials do not change, and all but the name and the kind is given by name.
		for name in ("name", "kind", "density", "color", "color_variation", "dispersion", "hardness", "breaks_into"):
			check_raises(AttributeError, None, setattr, sand, name, getattr(dirt, name))
		check_raises(TypeError, None, Material, "Sand")
		check_raises(TypeError, None, Material, "Sand", 2)
		check_raises(TypeError, None, Material, 5, MaterialKind.POWDER)
		check_raises(TypeError, None, Material, "Sand", MaterialKind.POWDER, 1.5)
		check_raises(TypeError, None, Material, "Sand", MaterialKind.POWDER, hardness=1.5)
		check_raises(TypeError, None, Material, "Sand", MaterialKind.POWDER, weight=1)

		check_raises(ValueError, "density has to be a finite number, not inf", Material, "Sand", MaterialKind.POWDER, density=math.inf)
		check_raises(ValueError, "density has to be a finite number, not nan", Material, "Sand", MaterialKind.POWDER, density=math.nan)
		check_raises(ValueError, "color has to be made of finite numbers, not Vec4(1, nan, 1, 1)", Material, "Sand", MaterialKind.POWDER,
			color=(1, math.nan, 1, 1))
		check_raises(ValueError, "the parts of color have to be from 0 to 1, not (1, 1, 1, 1.5)", Material, "Sand", MaterialKind.POWDER,
			color=(1, 1, 1, 1.5))
		check_raises(ValueError, "the parts of color have to be from 0 to 1, not (-0.5, 1, 1, 1)", Material, "Sand", MaterialKind.POWDER,
			color=(-0.5, 1, 1, 1))
		check_raises(ValueError, "color_variation has to be from 0 to 1, not 1.5", Material, "Sand", MaterialKind.POWDER, color_variation=1.5)
		check_raises(ValueError, "color_variation has to be from 0 to 1, not -1", Material, "Sand", MaterialKind.POWDER, color_variation=-1)
		check_raises(ValueError, "color_variation has to be from 0 to 1, not nan", Material, "Sand", MaterialKind.POWDER, color_variation=math.nan)
		check_raises(ValueError, "dispersion has to be from 0 to 16, not 17", Material, "Water", MaterialKind.LIQUID, dispersion=17)
		check_raises(ValueError, "dispersion has to be from 0 to 16, not -1", Material, "Water", MaterialKind.LIQUID, dispersion=-1)
		check_raises(ValueError, "hardness has to be from 0 to 255, not 256", Material, "Dirt", MaterialKind.SOLID, hardness=256)
		check_raises(ValueError, "hardness has to be from 0 to 255, not -1", Material, "Dirt", MaterialKind.SOLID, hardness=-1)
		check_raises(ValueError, "breaks_into has to be from 0 to 255, not 256", Material, "Dirt", MaterialKind.SOLID, breaks_into=256)
		check_raises(ValueError, "breaks_into has to be from 0 to 255, not -1", Material, "Dirt", MaterialKind.SOLID, breaks_into=-1)
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts make worlds of the materials of their games", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunWithMaterials(R"py(
		world = MaterialWorld(96, 64, materials, seed=7, threads=2)
		assert (world.width, world.height, world.seed, world.material_count, world.threads) == (96, 64, 7, 6, 2)
		assert (world.step_count, world.simulated_cells, world.step_milliseconds) == (0, 0, 0)
		assert repr(world) == "<strata.MaterialWorld of 96x64 cells>"

		# Without a word about them, the seed is 0 and the threads are as many as suit the processor.
		plain = MaterialWorld(1, 1, [])
		assert (plain.width, plain.height, plain.seed, plain.material_count) == (1, 1, 0, 1)
		assert 1 <= plain.threads <= 8

		# Any sequence of materials makes a world, and any whole number is a seed.
		assert MaterialWorld(4, 4, tuple(materials), 2 ** 64 + 5).seed == 5
		assert MaterialWorld(4, 4, materials, -1).seed == 2 ** 64 - 1
		assert MaterialWorld(4, 4, materials, True).seed == 1
		largest = MaterialWorld(32768, 32768, materials, threads=64)
		assert (largest.width, largest.height, largest.threads) == (32768, 32768, 64)
		assert MaterialWorld(4, 4, materials[:1] * 255).material_count == 256

		# The world keeps the materials as they were when it was made.
		kept = list(materials)
		kept.clear()
		assert world.material_count == 6

		world.threads = 1
		assert world.threads == 1
		world.threads = 64
		assert world.threads == 64
		world.threads = 2
		check_raises(ValueError, "threads has to be from 1 to 64, not 0", setattr, world, "threads", 0)
		check_raises(ValueError, "threads has to be from 1 to 64, not 65", setattr, world, "threads", 65)
		check_raises(TypeError, None, setattr, world, "threads", 1.5)
		assert world.threads == 2
		for name in ("width", "height", "seed", "material_count", "step_count", "simulated_cells", "step_milliseconds"):
			check_raises(AttributeError, None, setattr, world, name, 1)

		check_raises(ValueError, "width has to be from 1 to 32768, not 0", MaterialWorld, 0, 4, materials)
		check_raises(ValueError, "width has to be from 1 to 32768, not -3", MaterialWorld, -3, 4, materials)
		check_raises(ValueError, "height has to be from 1 to 32768, not 32769", MaterialWorld, 4, 32769, materials)
		check_raises(ValueError, "threads has to be from 0 to 64, not 65", MaterialWorld, 4, 4, materials, 0, 65)
		check_raises(ValueError, "threads has to be from 0 to 64, not -1", MaterialWorld, 4, 4, materials, threads=-1)
		check_raises(ValueError, "a world has at most 255 materials, not 256", MaterialWorld, 4, 4, materials[:1] * 256)
		check_raises(ValueError, "the material 'Dirt' breaks into material 3, and the world has the materials from 0 to 2", MaterialWorld, 4, 4,
			materials[:2])
		check_raises(TypeError, None, MaterialWorld, 4, 4)
		check_raises(TypeError, None, MaterialWorld, 4, 4, ["Rock"])
		check_raises(TypeError, None, MaterialWorld, 4, 4, materials[0])
		check_raises(TypeError, None, MaterialWorld, 4, 4, materials, 1.5)
		check_raises(TypeError, None, MaterialWorld, 4.5, 4, materials)

		# Worlds cannot be derived from, and neither can what they are made of.
		for kind in (Material, MaterialWorld, MaterialRaycastHit):
			check_raises(TypeError, None, type, "Derived", (kind,), {})
		check_raises(TypeError, None, MaterialRaycastHit)

		# strata belongs to the thread of the script engine. The texture is made on it, so that
		# only the draw is refused.
		texture = PixelTexture(1, 1)
		messages = []
		def work():
			calls = (lambda: MaterialWorld(1, 1, []), lambda: world.width, lambda: world.step(), lambda: world.get_material(0, 0),
				lambda: world.set_material(0, 0, SAND), lambda: world.get_materials(0, 0, 1, 1), lambda: world.damage(0, 0, 1, 1),
				lambda: world.is_blocking(0, 0), lambda: world.raycast((0, 0), (1, 1)), lambda: world.collision_rects(0, 0, 1, 1),
				lambda: world.draw(texture), lambda: setattr(world, "threads", 1))
			for call in calls:
				try:
					call()
				except RuntimeError as error:
					messages.append(str(error))
		thread = threading.Thread(target=work)
		thread.start()
		thread.join()
		assert messages == ["strata is used on the thread of the script engine only"] * 12, messages
		assert world.get_material(0, 0) == 0 and world.threads == 2
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts read and write the cells of worlds", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunWithMaterials(R"py(
		world = MaterialWorld(96, 64, materials)

		# One by one, by rectangles and by circles.
		world.set_material(3, 2, SAND)
		world.fill_rect(0, 60, 96, 4, ROCK)
		world.fill_circle(48, 30, 2, WATER)
		world.fill_circle(80, 10, 0, STEAM)
		assert world.get_material(3, 2) == SAND and world.get_material(0, 60) == ROCK and world.get_material(95, 63) == ROCK
		assert [world.get_material(x, 30) for x in range(45, 52)] == [0, WATER, WATER, WATER, WATER, WATER, 0]
		assert world.get_material(49, 29) == WATER and world.get_material(50, 29) == 0 and world.get_material(48, 28) == WATER
		assert world.get_material(80, 10) == STEAM and world.get_material(81, 10) == 0

		# Outside of the world, cells are empty to those who read them, and writing them changes nothing.
		assert world.get_material(-1, 0) == 0 and world.get_material(96, 0) == 0 and world.get_material(0, 64) == 0
		assert world.get_material(2 ** 31 - 1, -2 ** 31) == 0
		world.set_material(-1, 0, SAND)
		world.set_material(96, 63, SAND)
		world.fill_rect(-10, -10, 5, 5, SAND)
		world.fill_rect(5, 5, 0, 10, SAND)
		world.fill_rect(5, 5, 10, 0, SAND)
		world.fill_circle(-5, -5, 3, SAND)
		world.fill_rect(-2 ** 31, -2 ** 31, 2 ** 31 - 1, 2 ** 31 - 1, SAND)
		world.fill_circle(2 ** 31 - 1, 2 ** 31 - 1, 32768, SAND)
		assert world.get_materials(0, 0, 96, 60).count(SAND) == 1

		# Of a rectangle across the edge, the part inside is written.
		world.fill_rect(90, 0, 100, 1, DIRT)
		assert world.get_materials(88, 0, 8, 1) == bytes([0, 0, DIRT, DIRT, DIRT, DIRT, DIRT, DIRT])
		world.set_material(3, 2, 0)
		assert world.get_material(3, 2) == 0

		# A byte a cell, row by row, from any object that lends its bytes.
		world.set_materials(10, 10, 3, 2, bytes([SAND, 0, DIRT, DIRT, ROCK, WATER]))
		assert world.get_materials(10, 10, 3, 2) == bytes([SAND, 0, DIRT, DIRT, ROCK, WATER])
		assert type(world.get_materials(10, 10, 3, 2)) is bytes
		assert (world.get_material(10, 10), world.get_material(12, 10), world.get_material(10, 11), world.get_material(12, 11)) == (SAND, DIRT, DIRT, WATER)
		world.set_materials(20, 10, 2, 1, bytearray([ROCK, ROCK]))
		world.set_materials(22, 10, 2, 1, memoryview(bytes([0, 0, SAND, SAND]))[2:])
		world.set_materials(24, 10, 2, 1, array.array("B", [DIRT, DIRT]))
		assert world.get_materials(20, 10, 6, 1) == bytes([ROCK, ROCK, SAND, SAND, DIRT, DIRT])

		# What lies outside of the world is empty when it is read, and left out when it is written.
		assert world.get_materials(-2, 59, 4, 2) == bytes([0, 0, 0, 0, 0, 0, ROCK, ROCK])
		world.set_materials(94, 62, 4, 3, bytes([SAND] * 12))
		assert world.get_materials(93, 61, 3, 3) == bytes([ROCK, ROCK, ROCK, ROCK, SAND, SAND, ROCK, SAND, SAND])
		assert world.get_materials(200, 200, 2, 2) == bytes(4)
		assert world.get_materials(-2 ** 31, 2 ** 31 - 1, 3, 1) == bytes(3)
		assert world.get_materials(0, 0, 0, 5) == b"" and world.get_materials(0, 0, 5, 0) == b""
		world.set_materials(0, 0, 0, 0, b"")
		world.set_materials(-50, -50, 2, 2, bytes([SAND] * 4))
		world.set_materials(2 ** 31 - 1, 0, 2, 1, bytes([SAND] * 2))

		# A whole world goes into another one as it is.
		copy = world.get_materials(0, 0, 96, 64)
		assert len(copy) == 96 * 64 and copy.count(ROCK) == 96 * 4 - 4 + 3
		other = MaterialWorld(96, 64, materials, seed=99)
		other.set_materials(0, 0, 96, 64, copy)
		assert other.get_materials(0, 0, 96, 64) == copy
		other.set_materials(0, 0, 96, 64, bytes(96 * 64))
		assert other.get_materials(0, 0, 96, 64) == bytes(96 * 64)

		check_raises(ValueError, "material has to be from 0 to 5, not 6", world.set_material, 0, 0, 6)
		check_raises(ValueError, "material has to be from 0 to 5, not -1", world.fill_rect, 0, 0, 1, 1, -1)
		check_raises(ValueError, "material has to be from 0 to 5, not 256", world.fill_circle, 0, 0, 1, 256)
		check_raises(ValueError, "x has to be from -2147483648 to 2147483647, not 2147483648", world.get_material, 2 ** 31, 0)
		check_raises(ValueError, "y has to be from -2147483648 to 2147483647, not -2147483649", world.set_material, 0, -2 ** 31 - 1, SAND)
		check_raises(ValueError, "x has to be from -2147483648 to 2147483647, not 2147483648", world.set_material, 2 ** 31, 2 ** 31, 6)
		check_raises(ValueError, "width has to be from 0 to 2147483647, not -1", world.fill_rect, 0, 0, -1, 1, SAND)
		check_raises(ValueError, "height has to be from 0 to 2147483647, not 2147483648", world.fill_rect, 0, 0, 1, 2 ** 31, SAND)
		# Numbers that 64 bits cannot hold are no numbers that the world takes at all.
		check_raises(ValueError, "x has to be from -2147483648 to 2147483647, not 9223372036854775807", world.get_material, 2 ** 63 - 1, 0)
		check_raises(TypeError, None, world.get_material, 2 ** 63, 0)
		check_raises(TypeError, None, world.fill_rect, 0, 0, -2 ** 63 - 1, 1, SAND)
		check_raises(ValueError, "radius has to be from 0 to 32768, not -1", world.fill_circle, 0, 0, -1, SAND)
		check_raises(ValueError, "radius has to be from 0 to 32768, not 32769", world.fill_circle, 0, 0, 32769, SAND)
		check_raises(TypeError, None, world.set_material, 0.5, 0, SAND)
		check_raises(TypeError, None, world.get_material, 0)
		check_raises(TypeError, None, world.fill_rect, 0, 0, 1, 1, "Sand")

		check_raises(ValueError, "materials has 5 bytes, and 3x2 cells take 6: one a cell", world.set_materials, 0, 0, 3, 2, bytes(5))
		check_raises(ValueError, "materials has 1 bytes, and 0x0 cells take 0: one a cell", world.set_materials, 0, 0, 0, 0, bytes(1))
		check_raises(ValueError, "materials names material 6 for the cell at 31, 21, and the world has the materials from 0 to 5",
			world.set_materials, 30, 20, 2, 2, bytes([SAND, 0, 0, 6]))
		check_raises(ValueError, "materials names material 255 for the cell at -5, 70, and the world has the materials from 0 to 5",
			world.set_materials, -5, 70, 1, 1, bytes([255]))
		check_raises(TypeError, "materials has to be bytes, a bytearray, a memoryview, an array or another object with the buffer protocol, not list",
			world.set_materials, 0, 0, 1, 1, [SAND])
		check_raises(ValueError, "materials has to lie in memory in one piece, as a memoryview of every other byte does not",
			world.set_materials, 0, 0, 2, 1, memoryview(bytes(4))[::2])
		# One byte lies in one piece whatever the steps of its view are.
		world.set_materials(0, 0, 1, 1, memoryview(bytes(2))[::2])
		# An object that refuses to lend its bytes for another reason says why itself.
		released = memoryview(bytes(1))
		released.release()
		check_raises(ValueError, "operation forbidden on released memoryview object", world.set_materials, 0, 0, 1, 1, released)
		check_raises(ValueError, "width has to be from 0 to 32768, not 32769", world.get_materials, 0, 0, 32769, 1)
		check_raises(ValueError, "height has to be from 0 to 32768, not -1", world.set_materials, 0, 0, 1, -1, b"")
		check_raises(ValueError, "x has to be from -2147483648 to 2147483647, not -2147483649", world.get_materials, -2 ** 31 - 1, 0, 1, 1)
		# Nothing was written of the materials that named one too many.
		assert world.get_materials(30, 20, 2, 2) == bytes(4)
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts step worlds, in which sand falls the same way every time", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunWithMaterials(R"py(
		# A grain of sand falls one cell a step, and lies still on the rock.
		world = MaterialWorld(8, 16, materials, seed=3, threads=1)
		world.fill_rect(0, 15, 8, 1, ROCK)
		world.set_material(3, 2, SAND)
		for step in range(5):
			world.step()
		assert world.get_material(3, 7) == SAND and world.get_material(3, 2) == 0
		assert world.step_count == 5 and world.simulated_cells > 0 and world.step_milliseconds >= 0
		for step in range(10):
			world.step()
		assert world.get_material(3, 14) == SAND
		assert world.step_count == 15 and world.simulated_cells == 0

		# The same seed and the same changes give the same world, on any number of threads.
		def run(seed, threads):
			world = MaterialWorld(200, 150, materials, seed=seed, threads=threads)
			world.fill_rect(0, 140, 200, 10, ROCK)
			world.fill_rect(20, 10, 60, 30, SAND)
			world.fill_rect(110, 20, 50, 20, WATER)
			world.fill_rect(90, 120, 20, 10, STEAM)
			for step in range(150):
				world.step()
				if step == 60:
					world.threads = max(1, threads // 2)
			return world.get_materials(0, 0, 200, 150)

		first = run(11, 1)
		assert first == run(11, 1) and first == run(11, 4) and first == run(11, 8)
		assert first != run(12, 1)
		assert (first.count(ROCK), first.count(SAND), first.count(WATER), first.count(STEAM)) == (2000, 1800, 1000, 200)
		# The sand lies in a heap by now, and the steam is under the top edge.
		assert first[:200 * 5].count(STEAM) > 0 and first[200 * 100:].count(SAND) > 0 and first[:200 * 40].count(SAND) == 0
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts wear down and break the solids of worlds", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunWithMaterials(R"py(
		world = MaterialWorld(32, 32, materials)
		world.fill_rect(8, 8, 16, 16, DIRT)
		world.fill_rect(0, 30, 32, 2, ROCK)

		# Dirt has a hardness of 10: six leave four, which the next four take.
		assert world.damage(16, 16, 2, 6) == 0
		assert world.get_material(16, 16) == DIRT
		assert world.damage(16, 16, 2, 4) == 13
		assert world.get_material(16, 16) == SAND and world.get_material(18, 16) == SAND and world.get_material(17, 17) == SAND
		assert world.get_material(19, 16) == DIRT and world.get_material(18, 17) == DIRT
		# What it broke into takes no damage.
		assert world.damage(16, 16, 0, 255) == 0 and world.get_material(16, 16) == SAND

		# A block of cells breaks as one.
		assert world.damage_rect(8, 8, 16, 4, 9) == 0
		assert world.damage_rect(8, 8, 16, 4, 0) == 0
		assert world.damage_rect(8, 8, 16, 4, 1) == 64
		assert world.get_materials(8, 8, 16, 4) == bytes([SAND] * 64)
		assert world.get_material(8, 12) == DIRT

		# Rock is unbreakable, and so is what is not there.
		assert world.damage_rect(0, 28, 32, 4, 255) == 0 and world.damage(16, 31, 3, 255) == 0
		assert world.damage_rect(0, 0, 0, 5, 255) == 0 and world.damage(-50, -50, 3, 255) == 0
		assert world.get_materials(0, 30, 32, 2) == bytes([ROCK] * 64)

		# The rest of the dirt, from a rectangle and a circle that reach far beyond the world.
		assert world.damage_rect(-100, -100, 1000, 12 + 100, 255) == 0
		assert world.damage_rect(-100, 12, 1000, 4, 255) == 16 * 4 - 4
		assert world.damage(16, 16, 32768, 255) == 16 * 16 - 64 - 13 - (16 * 4 - 4)
		assert world.get_materials(0, 0, 32, 32).count(DIRT) == 0
		assert world.get_materials(0, 0, 32, 32).count(SAND) == 16 * 16

		check_raises(ValueError, "amount has to be from 0 to 255, not 256", world.damage, 0, 0, 1, 256)
		check_raises(ValueError, "amount has to be from 0 to 255, not -1", world.damage_rect, 0, 0, 1, 1, -1)
		check_raises(ValueError, "radius has to be from 0 to 32768, not 32769", world.damage, 0, 0, 32769, 1)
		check_raises(ValueError, "radius has to be from 0 to 32768, not -1", world.damage, 0, 0, -1, 1)
		check_raises(ValueError, "width has to be from 0 to 2147483647, not -5", world.damage_rect, 0, 0, -5, 1, 1)
		check_raises(ValueError, "y has to be from -2147483648 to 2147483647, not 2147483648", world.damage, 0, 2 ** 31, 1, 1)
		check_raises(TypeError, None, world.damage, 0, 0, 1.5, 1)
		check_raises(TypeError, None, world.damage_rect, 0, 0, 1, 1)
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts ask worlds what blocks the way", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunWithMaterials(R"py(
		# A floor of rock with a pillar of dirt on it, a puddle, a grain of sand and a wisp of steam.
		world = MaterialWorld(96, 64, materials)
		world.fill_rect(0, 60, 96, 4, ROCK)
		world.fill_rect(40, 50, 4, 10, DIRT)
		world.fill_rect(10, 59, 5, 1, WATER)
		world.set_material(70, 59, SAND)
		world.set_material(72, 59, STEAM)

		# Solids and powders block; liquids, gases, nothing and what lies outside of the world do not.
		assert world.is_blocking(0, 60) and world.is_blocking(40, 50) and world.is_blocking(70, 59)
		assert not world.is_blocking(10, 59) and not world.is_blocking(72, 59) and not world.is_blocking(0, 0)
		assert not world.is_blocking(-1, 60) and not world.is_blocking(96, 60) and not world.is_blocking(0, 64)
		assert world.is_blocking(0, 60) is True and world.is_blocking(0, 0) is False

		assert world.any_blocking(38, 48, 4, 4) and world.any_blocking(-100, -100, 1000, 1000) and world.any_blocking(70, 59, 1, 1)
		assert not world.any_blocking(0, 0, 40, 50) and not world.any_blocking(10, 59, 5, 1) and not world.any_blocking(72, 59, 1, 1)
		assert not world.any_blocking(0, 60, 0, 4) and not world.any_blocking(0, 60, 4, 0) and not world.any_blocking(100, 60, 5, 5)
		assert not world.any_blocking(-2 ** 31, -2 ** 31, 2 ** 31 - 1, 2 ** 31 - 1)

		# Rays stop at the first cell that blocks: the side of the pillar, and the top of the floor.
		hit = world.raycast((10.5, 55.5), (60.5, 55.5))
		assert (hit.x, hit.y, hit.point, hit.normal, hit.distance) == (40, 55, Vec2(40, 55.5), Vec2(-1, 0), 29.5)
		assert repr(hit) == "<strata.MaterialRaycastHit of the cell 40, 55>"
		hit = world.raycast(Vec2(20.5, 10.5), Vec2(20.5, 70.5))
		assert (hit.x, hit.y, hit.point, hit.normal, hit.distance) == (20, 60, Vec2(20.5, 60), Vec2(0, -1), 49.5)
		hit = world.raycast([60.5, 55.5], [10.5, 55.5])
		assert (hit.x, hit.y, hit.point, hit.normal, hit.distance) == (43, 55, Vec2(44, 55.5), Vec2(1, 0), 16.5)
		for name in ("x", "y", "point", "normal", "distance"):
			check_raises(AttributeError, None, setattr, hit, name, 0)

		# One that begins in such a cell stops there.
		hit = world.raycast((41.5, 52.5), (0, 0))
		assert (hit.x, hit.y, hit.point, hit.normal, hit.distance) == (41, 52, Vec2(41.5, 52.5), Vec2(0, 0), 0)

		# Water and steam let rays through, and so does the air.
		assert world.raycast((9.5, 59.5), (16.5, 59.5)) is None
		assert world.raycast((71.5, 59.5), (90.5, 59.5)) is None
		assert world.raycast((0, 0), (90, 40)) is None
		assert world.raycast((5, 5), (5, 5)) is None

		# A ray from outside of the world meets its cells where it enters, and none where it does not.
		hit = world.raycast((-10.5, 61.5), (5, 61.5))
		assert (hit.x, hit.y, hit.normal, hit.distance) == (0, 61, Vec2(-1, 0), 10.5)
		assert abs(hit.point.x) < 1e-4 and hit.point.y == 61.5
		assert world.raycast((-10, -10), (-5, -5)) is None
		assert world.raycast((1e30, 1e30), (2e30, -1e30)) is None

		check_raises(ValueError, "start has to be made of finite numbers, not Vec2(nan, 0)", world.raycast, (math.nan, 0), (1, 1))
		check_raises(ValueError, "end has to be made of finite numbers, not Vec2(1, inf)", world.raycast, (0, 0), (1, math.inf))
		check_raises(TypeError, None, world.raycast, 5, (1, 1))
		check_raises(TypeError, None, world.raycast, (0, 0))

		# Few rectangles cover what blocks: the floor of each chunk, the pillar and the grain.
		assert sorted(world.collision_rects(0, 0, 96, 64)) == [(0, 60, 64, 4), (40, 50, 4, 10), (64, 60, 32, 4), (70, 59, 1, 1)]
		assert sorted(world.collision_rects(38, 48, 8, 14)) == [(38, 60, 8, 2), (40, 50, 4, 10)]
		assert sorted(world.collision_rects(-100, -100, 1000, 1000)) == sorted(world.collision_rects(0, 0, 96, 64))
		assert world.collision_rects(0, 0, 40, 50) == [] and world.collision_rects(200, 200, 5, 5) == [] and world.collision_rects(0, 0, 0, 0) == []
		assert all(type(rect) is tuple and len(rect) == 4 for rect in world.collision_rects(0, 0, 96, 64))

		# They follow the cells: without the pillar, and with the grain where it comes to lie.
		world.fill_rect(40, 50, 4, 10, 0)
		world.set_material(70, 59, 0)
		world.set_material(70, 40, SAND)
		assert sorted(world.collision_rects(0, 0, 96, 64)) == [(0, 60, 64, 4), (64, 60, 32, 4), (70, 40, 1, 1)]
		for step in range(30):
			world.step()
		assert (70, 59, 1, 1) in world.collision_rects(64, 0, 32, 64) and world.is_blocking(70, 59)

		check_raises(ValueError, "x has to be from -2147483648 to 2147483647, not 2147483648", world.is_blocking, 2 ** 31, 0)
		check_raises(ValueError, "height has to be from 0 to 2147483647, not -1", world.any_blocking, 0, 0, 1, -1)
		check_raises(ValueError, "width has to be from 0 to 2147483647, not 2147483648", world.collision_rects, 0, 0, 2 ** 31, 1)
		check_raises(TypeError, None, world.is_blocking, 0)
		check_raises(TypeError, None, world.collision_rects, 0, 0, 1)
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts draw worlds into pixel textures", "[scripting][bindings][simulation]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;
	REQUIRE_FALSE(Renderer::IsInitialized());

	Scene scene;
	const Entity whole = scene.CreateEntity("Whole");
	whole.AddComponent<SpriteRendererComponent>();
	const Entity part = scene.CreateEntity("Part");
	part.AddComponent<SpriteRendererComponent>();
	const Entity outside = scene.CreateEntity("Far");
	outside.AddComponent<SpriteRendererComponent>();
	const Entity shared = scene.CreateEntity("Shared");
	shared.AddComponent<SpriteRendererComponent>();
	REQUIRE(scene.OnRuntimeStart());

	// Without a GPU, the textures keep their pixels in memory alone.
	CHECK(RunWithMaterials(R"py(
		world = MaterialWorld(8, 4, materials)
		world.set_material(1, 1, ROCK)
		world.set_material(2, 1, WATER)
		world.fill_rect(0, 3, 8, 1, DIRT)
		scene, = strata.scenes()

		# A part of the world, and what lies beyond its edges, which is transparent.
		part = PixelTexture(4, 4)
		part.fill((1, 0, 1, 1))
		world.draw(part, 6, 1)
		scene.find_entity_by_name("Part").get_component(SpriteRenderer).texture = part

		# Textures that show nothing of the world, which are transparent all over.
		far = PixelTexture(2, 2)
		far.fill((1, 0, 1, 1))
		world.draw(far, 8, 0)
		world.draw(far, -32768, 32768)
		world.draw(far, y=-2)
		scene.find_entity_by_name("Far").get_component(SpriteRenderer).texture = far

		# The whole world, and a texel of the script's own where the world stays empty.
		whole = PixelTexture(8, 4)
		world.draw(whole)
		whole.set_pixels(0, 0, 1, 1, bytes([255, 0, 255, 255]))
		scene.find_entity_by_name("Whole").get_component(SpriteRenderer).texture = whole

		# What changes is drawn by the next call, and nothing else: the grain and the water, which fell a cell.
		world.set_material(5, 0, SAND)
		world.draw(whole)
		world.step()
		world.draw(texture=whole, x=0, y=0)

		check_raises(TypeError, None, world.draw)
		check_raises(TypeError, None, world.draw, None)
		check_raises(TypeError, None, world.draw, "Textures/Crate.png")
		check_raises(TypeError, None, world.draw, whole, 0.5, 0)
		check_raises(ValueError, "x has to be from -32768 to 32768, not 32769", world.draw, whole, 32769, 0)
		check_raises(ValueError, "y has to be from -32768 to 32768, not -32769", world.draw, whole, 0, -32769)
		# What could not be drawn left the texture and the changes of the world alone.
		world.set_material(7, 0, ROCK)
		check_raises(ValueError, "x has to be from -32768 to 32768, not -32769", world.draw, whole, -32769, 0)
		world.draw(whole)

		# Two worlds that draw into one texture take turns: each draws what changed in it since
		# it drew last, and leaves the rest of the picture of the other.
		left = MaterialWorld(2, 1, materials)
		left.fill_rect(0, 0, 2, 1, ROCK)
		right = MaterialWorld(2, 1, materials)
		right.fill_rect(0, 0, 2, 1, DIRT)
		mixed = PixelTexture(2, 1)
		left.draw(mixed)
		right.draw(mixed)
		left.set_material(1, 0, WATER)
		left.draw(mixed)
		scene.find_entity_by_name("Shared").get_component(SpriteRenderer).texture = mixed
	)py"));

	const uint32_t rock = PixelTexture::ToPixel(128, 128, 128);
	const uint32_t dirt = PixelTexture::ToPixel(128, 64, 0);
	const uint32_t sand = PixelTexture::ToPixel(255, 255, 0);
	const uint32_t water = PixelTexture::Premultiply(PixelTexture::ToPixel(0, 0, 255, 128));

	// The last three draws drew only what had changed: the texel of the script is still there.
	const Ref<PixelTexture> texture = GetPixelTexture(whole);
	REQUIRE(texture);
	CHECK(texture->GetHandle() == nullptr);
	CHECK(texture->GetPixel(0, 0) == PixelTexture::ToPixel(255, 0, 255));
	CHECK(texture->GetPixel(1, 1) == rock);
	CHECK(texture->GetPixel(2, 1) == 0);
	CHECK(texture->GetPixel(2, 2) == water);
	CHECK(texture->GetPixel(5, 0) == 0);
	CHECK(texture->GetPixel(5, 1) == sand);
	CHECK(texture->GetPixel(7, 0) == rock);
	for (uint32_t x = 0; x < 8; x++)
		CHECK(texture->GetPixel(x, 3) == dirt);

	// The cells from 6, 1 on: the two last columns of the world with the dirt of its last
	// row, beside two columns and above a row of nothing.
	const Ref<PixelTexture> window = GetPixelTexture(part);
	REQUIRE(window);
	for (uint32_t y = 0; y < 4; y++)
	{
		for (uint32_t x = 0; x < 4; x++)
		{
			INFO("Texel " << x << ", " << y);
			CHECK(window->GetPixel(x, y) == (y == 2 && x < 2 ? dirt : 0));
		}
	}

	// What the script filled the texture with is gone.
	const Ref<PixelTexture> beyond = GetPixelTexture(outside);
	REQUIRE(beyond);
	for (uint32_t y = 0; y < 2; y++)
	{
		for (uint32_t x = 0; x < 2; x++)
		{
			INFO("Texel " << x << ", " << y);
			CHECK(beyond->GetPixel(x, y) == 0);
		}
	}

	// The dirt of the world that drew second, and the water of the first one.
	const Ref<PixelTexture> mixed = GetPixelTexture(shared);
	REQUIRE(mixed);
	CHECK(mixed->GetPixel(0, 0) == dirt);
	CHECK(mixed->GetPixel(1, 0) == water);
	CHECK(errors.GetErrorCount() == 0);
	scene.OnRuntimeStop();
}

TEST_CASE("Worlds that scripts draw are shown by sprites", "[scripting][bindings][simulation]")
{
	ApplicationSpecification specification = GetHeadlessSpecification();
	specification.EnableScripting = false;
	GraphicsFixture graphics(specification);
	const ScopedScriptEngine engine;
	TestCanvas canvas;

	Scene scene;
	const Entity camera = scene.CreateEntity("Camera");
	camera.AddComponent<CameraComponent>().Camera.SetOrthographicSize(64.0f);
	const Entity entity = scene.CreateEntity("World");
	entity.GetComponent<TransformComponent>().Scale = { 32.0f, 32.0f };
	entity.AddComponent<SpriteRendererComponent>();
	REQUIRE(scene.OnRuntimeStart());

	// Two cells by two on a sprite of 32 units: a grain of green sand above a red floor on
	// the left, and nothing on the right.
	CHECK(RunPython(R"py(
		import strata
		import strata_tests
		from strata import Material, MaterialKind, MaterialWorld, PixelTexture, SpriteRenderer

		world = MaterialWorld(2, 4, [Material("Red", MaterialKind.SOLID, color=(1, 0, 0, 1)), Material("Green", MaterialKind.POWDER, color=(0, 1, 0, 1))])
		world.fill_rect(0, 3, 2, 1, 1)
		world.set_material(0, 0, 2)
		texture = PixelTexture(2, 4)
		world.draw(texture)
		scene, = strata.scenes()
		scene.find_entity_by_name("World").get_component(SpriteRenderer).texture = texture
		# Kept for the frames to come.
		strata_tests.world = world
		strata_tests.texture = texture
	)py"));

	// The sprite is 32 units wide and high: its texels are 16 units wide and 8 high, the top
	// left one from -16, 16 on.
	REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));
	Image image = canvas.Capture("MaterialWorld-Script");
	CHECK_PIXEL(image, -8.0f, 12.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -8.0f, 4.0f, 26, 26, 26, 255);
	CHECK_PIXEL(image, 8.0f, 12.0f, 26, 26, 26, 255);
	CHECK_PIXEL(image, -8.0f, -12.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.0f, -12.0f, 255, 0, 0, 255);

	// The grain falls a cell a step, and the picture follows.
	CHECK(RunPython(R"py(
		import strata_tests

		strata_tests.world.step()
		strata_tests.world.draw(strata_tests.texture)
	)py"));
	Renderer::EndFrame();
	REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));
	image = canvas.Capture("MaterialWorld-ScriptStepped");
	CHECK_PIXEL(image, -8.0f, 12.0f, 26, 26, 26, 255);
	CHECK_PIXEL(image, -8.0f, 4.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -8.0f, -12.0f, 255, 0, 0, 255);

	const Ref<PixelTexture> texture = GetPixelTexture(entity);
	REQUIRE(texture);
	CHECK(texture->GetStats().Uploads == 2);
	CHECK(texture->GetStats().Texels == 2 * 4 + 2);

	// The texture of the script goes before the renderer does.
	CHECK(RunPython(R"py(
		import strata_tests

		del strata_tests.world, strata_tests.texture
	)py"));
	scene.OnRuntimeStop();
}

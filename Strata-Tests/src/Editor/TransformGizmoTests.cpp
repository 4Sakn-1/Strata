#include "TestUtils.h"

#include <Editor/EditorCamera.h>
#include <Editor/EditorScene.h>
#include <Editor/TransformGizmo.h>

#include <Strata/Scene/Components.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>
#include <limits>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::WithinAbs;

namespace {

	using Handle = TransformGizmo::Handle;
	using Mode = TransformGizmo::Mode;

	// The rounding of floats, in units, radians and scales: points of the view go through a
	// division by the pixels of a unit, which 1/60 does not take exactly.
	constexpr float c_Tolerance = 1e-4f;

	// A scene in the editor with an entity "Box", and "Child" below it when the test asks for
	// one; the view of the world, 800 by 600 pixels large and 10 units high, 60 pixels a
	// unit, with the origin in the middle; and the gizmo, whose arrows are 100 pixels long.
	class GizmoScene
	{
	public:
		explicit GizmoScene(const TransformComponent& box, const TransformComponent* child = nullptr)
			: m_Editor(CreateScene(box, child), "Scenes/Gizmo.stscene")
		{
			m_Camera.SetViewportSize(800, 600);
			m_Gizmo.SetSize(100.0f);
		}

		EditorScene& GetEditor() { return m_Editor; }
		const EditorCamera& GetCamera() const { return m_Camera; }
		TransformGizmo& GetGizmo() { return m_Gizmo; }

		Entity GetEntity(std::string_view name)
		{
			const Entity entity = m_Editor.GetScene()->FindEntityByName(name);
			REQUIRE(entity);
			return entity;
		}

		TransformComponent& GetTransform(std::string_view name)
		{
			return GetEntity(name).GetComponent<TransformComponent>();
		}

		// Where the view shows the entity.
		glm::vec2 GetOrigin(std::string_view name)
		{
			return m_Camera.WorldToViewport(glm::vec2(GetEntity(name).GetWorldTransform()[3]));
		}

		void Begin(std::string_view name, Handle handle, const glm::vec2& point)
		{
			m_Gizmo.Begin(m_Editor, GetEntity(name), handle, m_Camera, point);
		}

		void Drag(const glm::vec2& point, bool snap = false, float gridSpacing = 1.0f)
		{
			m_Gizmo.Drag(m_Editor, m_Camera, point, snap, gridSpacing);
		}

		void End()
		{
			m_Gizmo.End(m_Editor);
		}
	private:
		static Ref<Scene> CreateScene(const TransformComponent& box, const TransformComponent* child)
		{
			const Ref<Scene> scene = CreateRef<Scene>();
			const Entity entity = scene->CreateEntity("Box");
			entity.GetComponent<TransformComponent>() = box;
			if (child)
			{
				const Entity below = scene->CreateEntity("Child");
				below.SetParent(entity, false);
				below.GetComponent<TransformComponent>() = *child;
			}
			return scene;
		}
	private:
		EditorScene m_Editor;
		EditorCamera m_Camera;
		TransformGizmo m_Gizmo;
	};

	TransformComponent MakeTransform(const glm::vec3& translation, float rotation = 0.0f, const glm::vec2& scale = { 1.0f, 1.0f })
	{
		TransformComponent transform;
		transform.Translation = translation;
		transform.Rotation = rotation;
		transform.Scale = scale;
		return transform;
	}

	// The point of the view that is @p distance pixels from @p center at @p degrees,
	// counter-clockwise from the right, as the world turns.
	glm::vec2 OnCircle(const glm::vec2& center, float distance, float degrees)
	{
		const float radians = glm::radians(degrees);
		return center + glm::vec2(std::cos(radians), -std::sin(radians)) * distance;
	}

}

TEST_CASE("The gizmo finds its handles where the view shows them", "[editor][gizmo]")
{
	// Turned a quarter, the box has its X axis upwards and its Y axis to the left.
	GizmoScene scene(MakeTransform({ 1.0f, 2.0f, 0.0f }, glm::half_pi<float>()));
	TransformGizmo& gizmo = scene.GetGizmo();
	const Entity box = scene.GetEntity("Box");
	const glm::vec2 origin = scene.GetOrigin("Box");
	const auto handleAt = [&](const glm::vec2& offset)
	{
		return gizmo.HitTest(box, scene.GetCamera(), origin + offset);
	};

	SECTION("Moving: the square in the middle, and arrows along the axes of the world")
	{
		CHECK(gizmo.GetMode() == Mode::Move);
		CHECK(handleAt({ 0.0f, 0.0f }) == Handle::XY);
		CHECK(handleAt({ 9.0f, -9.0f }) == Handle::XY);
		CHECK(handleAt({ 50.0f, 0.0f }) == Handle::X);
		CHECK(handleAt({ 50.0f, 7.0f }) == Handle::X);
		CHECK(handleAt({ 50.0f, 9.0f }) == Handle::None);
		CHECK(handleAt({ 107.0f, 0.0f }) == Handle::X);
		CHECK(handleAt({ 109.0f, 0.0f }) == Handle::None);
		CHECK(handleAt({ 0.0f, -50.0f }) == Handle::Y);
		CHECK(handleAt({ 0.0f, 50.0f }) == Handle::None);
		CHECK(handleAt({ -50.0f, 0.0f }) == Handle::None);
		CHECK(handleAt({ 50.0f, -50.0f }) == Handle::None);
	}

	SECTION("Turning: the ring around the entity")
	{
		gizmo.SetMode(Mode::Rotate);
		CHECK(handleAt({ 87.5f, 0.0f }) == Handle::Ring);
		CHECK(handleAt({ 0.0f, -87.5f }) == Handle::Ring);
		CHECK(handleAt({ -60.0f, 60.0f }) == Handle::Ring);
		CHECK(handleAt({ 0.0f, 0.0f }) == Handle::None);
		CHECK(handleAt({ 50.0f, 0.0f }) == Handle::None);
		CHECK(handleAt({ 100.0f, 0.0f }) == Handle::None);
	}

	SECTION("Scaling: the square in the middle, and the axes of the entity")
	{
		gizmo.SetMode(Mode::Scale);
		CHECK(handleAt({ 0.0f, 0.0f }) == Handle::XY);
		CHECK(handleAt({ 0.0f, -50.0f }) == Handle::X);
		CHECK(handleAt({ 0.0f, -107.0f }) == Handle::X);
		CHECK(handleAt({ -50.0f, 0.0f }) == Handle::Y);
		CHECK(handleAt({ 50.0f, 0.0f }) == Handle::None);
		CHECK(handleAt({ 0.0f, 50.0f }) == Handle::None);
	}

	SECTION("Selecting: none")
	{
		gizmo.SetMode(Mode::Select);
		for (const glm::vec2 offset : { glm::vec2(0.0f, 0.0f), glm::vec2(50.0f, 0.0f), glm::vec2(0.0f, -50.0f), glm::vec2(87.5f, 0.0f) })
			CHECK(handleAt(offset) == Handle::None);
	}
}

TEST_CASE("The arrows of the gizmo move the entity along the axes of the world", "[editor][gizmo]")
{
	// Turned, which the arrows do not follow.
	GizmoScene scene(MakeTransform({ 1.0f, 2.0f, 0.5f }, 0.3f));
	EditorScene& editor = scene.GetEditor();
	const TransformGizmo& gizmo = scene.GetGizmo();
	const glm::vec2 origin = scene.GetOrigin("Box");
	const auto checkPosition = [&](float x, float y)
	{
		const TransformComponent& transform = scene.GetTransform("Box");
		CHECK_THAT(transform.Translation.x, WithinAbs(x, c_Tolerance));
		CHECK_THAT(transform.Translation.y, WithinAbs(y, c_Tolerance));
		CHECK(transform.Translation.z == 0.5f);
		CHECK(transform.Rotation == 0.3f);
		CHECK(transform.Scale == glm::vec2(1.0f));
	};

	SECTION("X")
	{
		scene.Begin("Box", Handle::X, origin + glm::vec2(50.0f, 0.0f));
		CHECK(gizmo.IsDragging());
		CHECK(gizmo.GetHeldHandle() == Handle::X);
		CHECK(editor.IsChanging());

		// 60 pixels to the right and 30 down: a unit to the right, and nothing along Y.
		scene.Drag(origin + glm::vec2(110.0f, 30.0f));
		checkPosition(2.0f, 2.0f);
		scene.Drag(origin + glm::vec2(20.0f, 0.0f));
		checkPosition(0.5f, 2.0f);

		scene.End();
		CHECK_FALSE(gizmo.IsDragging());
		CHECK(gizmo.GetHeldHandle() == Handle::None);
		CHECK_FALSE(editor.IsChanging());
		CHECK(editor.GetUndoName() == "Move Box");

		editor.Undo();
		checkPosition(1.0f, 2.0f);
		CHECK_FALSE(editor.CanUndo());
		editor.Redo();
		checkPosition(0.5f, 2.0f);
	}

	SECTION("Y")
	{
		scene.Begin("Box", Handle::Y, origin + glm::vec2(0.0f, -50.0f));
		scene.Drag(origin + glm::vec2(40.0f, -110.0f));
		checkPosition(1.0f, 3.0f);
		scene.End();
		CHECK(editor.GetUndoName() == "Move Box");
	}

	SECTION("both ways")
	{
		scene.Begin("Box", Handle::XY, origin);
		scene.Drag(origin + glm::vec2(30.0f, 90.0f));
		checkPosition(1.5f, 0.5f);
		scene.End();
		CHECK(editor.GetUndoName() == "Move Box");
	}
}

TEST_CASE("Moves of the gizmo snap to the lines of the grid", "[editor][gizmo]")
{
	GizmoScene scene(MakeTransform({ 0.3f, 0.2f, 0.0f }));
	const TransformComponent& transform = scene.GetTransform("Box");
	const glm::vec2 origin = scene.GetOrigin("Box");

	SECTION("both ways")
	{
		// 25 pixels right and up, to (0.717, 0.617): the closest line is at 0.5 both ways.
		scene.Begin("Box", Handle::XY, origin);
		scene.Drag(origin + glm::vec2(25.0f, -25.0f), true, 0.5f);
		CHECK(glm::vec2(transform.Translation) == glm::vec2(0.5f, 0.5f));

		// Without snapping, the mouse again.
		scene.Drag(origin + glm::vec2(25.0f, -25.0f));
		CHECK_THAT(transform.Translation.x, WithinAbs(0.3f + 25.0f / 60.0f, c_Tolerance));
		CHECK_THAT(transform.Translation.y, WithinAbs(0.2f + 25.0f / 60.0f, c_Tolerance));
		scene.End();
	}

	SECTION("along one axis, which leaves the other as it was")
	{
		// To 1.083, whose closest line a quarter apart is at 1.
		scene.Begin("Box", Handle::X, origin + glm::vec2(50.0f, 0.0f));
		scene.Drag(origin + glm::vec2(97.0f, 13.0f), true, 0.25f);
		CHECK(transform.Translation.x == 1.0f);
		CHECK(transform.Translation.y == 0.2f);
		scene.End();
	}
}

TEST_CASE("The gizmo moves children in the world, in the space of their parents", "[editor][gizmo]")
{
	// A parent at (2, 0), turned a quarter and twice as large, takes the child at (1, 0) of
	// its own to (2, 2) in the world.
	const TransformComponent child = MakeTransform({ 1.0f, 0.0f, 0.25f });
	GizmoScene scene(MakeTransform({ 2.0f, 0.0f, 0.0f }, glm::half_pi<float>(), { 2.0f, 2.0f }), &child);
	EditorScene& editor = scene.GetEditor();
	const glm::vec2 origin = scene.GetOrigin("Child");
	REQUIRE_THAT(origin.x, WithinAbs(400.0f + 2.0f * 60.0f, c_Tolerance));
	REQUIRE_THAT(origin.y, WithinAbs(300.0f - 2.0f * 60.0f, c_Tolerance));

	SECTION("A unit to the right in the world")
	{
		// (3, 2) in the world is (1, -0.5) for the parent.
		scene.Begin("Child", Handle::X, origin + glm::vec2(50.0f, 0.0f));
		scene.Drag(origin + glm::vec2(110.0f, 0.0f));
		const TransformComponent& transform = scene.GetTransform("Child");
		CHECK_THAT(transform.Translation.x, WithinAbs(1.0f, c_Tolerance));
		CHECK_THAT(transform.Translation.y, WithinAbs(-0.5f, c_Tolerance));
		CHECK(transform.Translation.z == 0.25f);
		const glm::vec4 world = scene.GetEntity("Child").GetWorldTransform()[3];
		CHECK_THAT(world.x, WithinAbs(3.0f, c_Tolerance));
		CHECK_THAT(world.y, WithinAbs(2.0f, c_Tolerance));
		scene.End();
		CHECK(editor.GetUndoName() == "Move Child");
	}

	SECTION("Nowhere when the parent has no area")
	{
		scene.GetTransform("Box").Scale.x = 0.0f;
		scene.Begin("Child", Handle::XY, scene.GetOrigin("Child"));
		scene.Drag(scene.GetOrigin("Child") + glm::vec2(60.0f, 60.0f));
		CHECK(glm::vec3(scene.GetTransform("Child").Translation) == glm::vec3(1.0f, 0.0f, 0.25f));
		scene.End();
		CHECK_FALSE(editor.CanUndo());
	}
}

TEST_CASE("The ring of the gizmo turns the entity around its position", "[editor][gizmo]")
{
	const TransformComponent child = MakeTransform({ 0.0f, 1.0f, 0.0f });
	GizmoScene scene(MakeTransform({ 0.0f, 0.0f, 0.0f }, 0.1f, { 1.0f, 2.0f }), &child);
	EditorScene& editor = scene.GetEditor();
	scene.GetGizmo().SetMode(Mode::Rotate);
	const glm::vec2 origin = scene.GetOrigin("Box");
	const float radius = 87.5f;
	const auto checkRotation = [&](float radians)
	{
		const TransformComponent& transform = scene.GetTransform("Box");
		CHECK_THAT(transform.Rotation, WithinAbs(radians, c_Tolerance));
		CHECK(glm::vec3(transform.Translation) == glm::vec3(0.0f));
		CHECK(transform.Scale == glm::vec2(1.0f, 2.0f));
	};

	SECTION("as the mouse goes around it, more than once")
	{
		scene.Begin("Box", Handle::Ring, OnCircle(origin, radius, 0.0f));
		for (int quarter = 1; quarter <= 5; quarter++)
		{
			scene.Drag(OnCircle(origin, radius, 90.0f * (float)quarter));
			checkRotation(0.1f + glm::half_pi<float>() * (float)quarter);
		}

		// Over the entity itself, the mouse turns nothing; from there, it turns on.
		scene.Drag(origin);
		checkRotation(0.1f + glm::half_pi<float>() * 5.0f);
		scene.Drag(OnCircle(origin, radius, 0.0f));
		checkRotation(0.1f + glm::two_pi<float>());

		// The other way, back to where it began.
		scene.Drag(OnCircle(origin, radius, -90.0f));
		scene.Drag(OnCircle(origin, radius, -180.0f));
		scene.Drag(OnCircle(origin, radius, -270.0f));
		scene.Drag(OnCircle(origin, radius, -360.0f));
		checkRotation(0.1f);

		scene.Drag(OnCircle(origin, radius, -30.0f));
		scene.End();
		CHECK(editor.GetUndoName() == "Rotate Box");
		editor.Undo();
		CHECK(scene.GetTransform("Box").Rotation == 0.1f);
	}

	SECTION("in steps of 15 degrees from where it was")
	{
		scene.Begin("Box", Handle::Ring, OnCircle(origin, radius, 0.0f));
		scene.Drag(OnCircle(origin, radius, 20.0f), true);
		checkRotation(0.1f + glm::radians(15.0f));
		scene.Drag(OnCircle(origin, radius, 23.0f), true);
		checkRotation(0.1f + glm::radians(30.0f));
		scene.Drag(OnCircle(origin, radius, -7.0f), true);
		checkRotation(0.1f);
		scene.Drag(OnCircle(origin, radius, 23.0f));
		checkRotation(0.1f + glm::radians(23.0f));
		scene.End();
	}

	SECTION("the other way below a mirrored parent, so that it turns with the mouse")
	{
		scene.GetTransform("Box").Scale = { -1.0f, 1.0f };
		const glm::vec2 before(scene.GetEntity("Child").GetWorldTransform()[0]);
		const glm::vec2 childOrigin = scene.GetOrigin("Child");
		scene.Begin("Child", Handle::Ring, OnCircle(childOrigin, radius, 0.0f));
		scene.Drag(OnCircle(childOrigin, radius, 90.0f));
		CHECK_THAT(scene.GetTransform("Child").Rotation, WithinAbs(-glm::half_pi<float>(), c_Tolerance));

		// Its X axis turned a quarter counter-clockwise in the world, as the mouse went.
		const glm::vec2 after(scene.GetEntity("Child").GetWorldTransform()[0]);
		CHECK_THAT(after.x, WithinAbs(-before.y, c_Tolerance));
		CHECK_THAT(after.y, WithinAbs(before.x, c_Tolerance));
		scene.End();
	}
}

TEST_CASE("The axes of the gizmo scale the entity along its own axes", "[editor][gizmo]")
{
	// Turned a quarter, the box has its X axis upwards and its Y axis to the left.
	GizmoScene scene(MakeTransform({ 0.0f, 0.0f, 0.0f }, glm::half_pi<float>(), { 2.0f, 3.0f }));
	EditorScene& editor = scene.GetEditor();
	scene.GetGizmo().SetMode(Mode::Scale);
	const glm::vec2 origin = scene.GetOrigin("Box");
	const auto checkScale = [&](float x, float y)
	{
		const TransformComponent& transform = scene.GetTransform("Box");
		CHECK_THAT(transform.Scale.x, WithinAbs(x, c_Tolerance));
		CHECK_THAT(transform.Scale.y, WithinAbs(y, c_Tolerance));
		CHECK(glm::vec3(transform.Translation) == glm::vec3(0.0f));
		CHECK(transform.Rotation == glm::half_pi<float>());
	};

	SECTION("X, by as many lengths of the axis as the mouse goes along it")
	{
		scene.Begin("Box", Handle::X, origin + glm::vec2(0.0f, -50.0f));
		scene.Drag(origin + glm::vec2(20.0f, -100.0f));
		checkScale(3.0f, 3.0f);

		// Past the middle, which mirrors the entity...
		scene.Drag(origin + glm::vec2(0.0f, 100.0f));
		checkScale(-1.0f, 3.0f);
		// ...with which it would have no area.
		scene.Drag(origin + glm::vec2(0.0f, 50.0f));
		CHECK(scene.GetTransform("Box").Scale.x == TransformGizmo::MinScale);

		scene.End();
		CHECK(editor.GetUndoName() == "Scale Box");
		editor.Undo();
		checkScale(2.0f, 3.0f);
	}

	SECTION("Y")
	{
		scene.Begin("Box", Handle::Y, origin + glm::vec2(-50.0f, 0.0f));
		scene.Drag(origin + glm::vec2(-75.0f, 10.0f));
		checkScale(2.0f, 3.75f);
		scene.End();
	}

	SECTION("both, in proportion: larger to the right and upwards")
	{
		scene.Begin("Box", Handle::XY, origin);
		scene.Drag(origin + glm::vec2(30.0f, -20.0f));
		checkScale(3.0f, 4.5f);
		scene.Drag(origin + glm::vec2(-30.0f, 20.0f));
		checkScale(1.0f, 1.5f);
		scene.End();
	}

	SECTION("in steps of a tenth, which keep the smallest one")
	{
		scene.Begin("Box", Handle::X, origin + glm::vec2(0.0f, -50.0f));
		scene.Drag(origin + glm::vec2(0.0f, -63.0f), true);
		checkScale(2.3f, 3.0f);
		scene.Drag(origin + glm::vec2(0.0f, 48.0f), true);
		checkScale(TransformGizmo::SnapScale, 3.0f);
		scene.Drag(origin + glm::vec2(0.0f, 52.0f), true);
		checkScale(-TransformGizmo::SnapScale, 3.0f);
		scene.End();
	}

	SECTION("not an axis whose scale is 0")
	{
		scene.GetTransform("Box").Scale.x = 0.0f;
		scene.Begin("Box", Handle::XY, origin);
		scene.Drag(origin + glm::vec2(30.0f, -20.0f));
		checkScale(0.0f, 4.5f);
		scene.End();
	}
}

TEST_CASE("The gizmo writes no number larger than a float holds", "[editor][gizmo]")
{
	// Values that are finite, and so large that a step of the grid or a doubling is not. The
	// drags begin in the middle of the view, which the arithmetic of the view can still take:
	// the gizmo takes hold wherever it is told to.
	GizmoScene scene(MakeTransform({ 1.0e38f, 0.0f, 0.0f }, 0.0f, { 2.0e38f, 1.0f }));
	const glm::vec2 middle(400.0f, 300.0f);
	const TransformComponent& transform = scene.GetTransform("Box");

	SECTION("Snapped moves keep positions whose steps a float cannot tell apart")
	{
		// A unit to the right, onto a grid a tenth apart, whose steps there overflow.
		scene.Begin("Box", Handle::X, middle);
		scene.Drag(middle + glm::vec2(60.0f, 0.0f), true, 0.1f);
		CHECK(transform.Translation.x == 1.0e38f);
		scene.End();
	}

	SECTION("Scaling past the largest float leaves the scale as it was")
	{
		scene.GetGizmo().SetMode(Mode::Scale);
		scene.Begin("Box", Handle::X, middle);
		scene.Drag(middle + glm::vec2(25.0f, 0.0f));
		CHECK(transform.Scale.x == 2.0e38f * 1.25f);

		// 3.5 times as large, and the same snapped.
		scene.Drag(middle + glm::vec2(250.0f, 0.0f));
		CHECK(transform.Scale.x == 2.0e38f * 1.25f);
		scene.Drag(middle + glm::vec2(250.0f, 0.0f), true);
		CHECK(transform.Scale.x == 2.0e38f * 1.25f);
		CHECK(transform.Scale.y == 1.0f);
		scene.End();
	}
}

TEST_CASE("Every drag of the gizmo is a step of the history of its own", "[editor][gizmo]")
{
	GizmoScene scene(MakeTransform({ 1.0f, 0.0f, 0.0f }));
	EditorScene& editor = scene.GetEditor();
	TransformGizmo& gizmo = scene.GetGizmo();
	const glm::vec2 origin = scene.GetOrigin("Box");
	const auto x = [&] { return scene.GetTransform("Box").Translation.x; };

	SECTION("none for a drag that changes nothing")
	{
		scene.Begin("Box", Handle::X, origin);
		scene.Drag(origin + glm::vec2(0.0f, 40.0f));
		scene.End();
		CHECK_FALSE(editor.CanUndo());
		CHECK_FALSE(editor.HasUnsavedChanges());
	}

	SECTION("none for a drag that ends where it began, below a parent whose space rounds")
	{
		// A parent turned and scaled unevenly, through whose space a position of the world
		// need not come back unchanged.
		const TransformComponent child = MakeTransform({ 0.1f, 0.7f, 0.0f });
		GizmoScene nested(MakeTransform({ 1.0f, 0.0f, 0.0f }, 0.7f, { 1.3f, 0.3f }), &child);
		const glm::vec2 childOrigin = nested.GetOrigin("Child");
		nested.Begin("Child", Handle::XY, childOrigin);
		nested.Drag(childOrigin + glm::vec2(37.0f, -11.0f));
		CHECK(glm::vec2(nested.GetTransform("Child").Translation) != glm::vec2(0.1f, 0.7f));
		nested.Drag(childOrigin);
		CHECK(glm::vec2(nested.GetTransform("Child").Translation) == glm::vec2(0.1f, 0.7f));
		nested.End();
		CHECK_FALSE(nested.GetEditor().CanUndo());
	}

	SECTION("two when the change ends during the drag, as when the scene is saved")
	{
		scene.Begin("Box", Handle::X, origin);
		scene.Drag(origin + glm::vec2(60.0f, 0.0f));
		editor.EndChange();
		scene.Drag(origin + glm::vec2(120.0f, 0.0f));
		CHECK(editor.IsChanging());
		scene.End();

		CHECK_THAT(x(), WithinAbs(3.0f, c_Tolerance));
		editor.Undo();
		CHECK_THAT(x(), WithinAbs(2.0f, c_Tolerance));
		CHECK(editor.GetUndoName() == "Move Box");
		editor.Undo();
		CHECK(x() == 1.0f);
		CHECK_FALSE(editor.CanUndo());
	}

	SECTION("one for a drag that a new one ends")
	{
		scene.Begin("Box", Handle::X, origin);
		scene.Drag(origin + glm::vec2(60.0f, 0.0f));
		scene.Begin("Box", Handle::Y, scene.GetOrigin("Box"));
		CHECK(gizmo.GetHeldHandle() == Handle::Y);
		scene.End();

		CHECK(editor.GetUndoName() == "Move Box");
		editor.Undo();
		CHECK(x() == 1.0f);
		CHECK_FALSE(editor.CanUndo());
	}

	SECTION("as it began, when the tool changes during the drag")
	{
		scene.Begin("Box", Handle::X, origin);
		gizmo.SetMode(Mode::Rotate);
		scene.Drag(origin + glm::vec2(60.0f, 0.0f));
		scene.End();
		CHECK(gizmo.GetMode() == Mode::Rotate);
		CHECK_THAT(x(), WithinAbs(2.0f, c_Tolerance));
		CHECK(scene.GetTransform("Box").Rotation == 0.0f);
		CHECK(editor.GetUndoName() == "Move Box");
	}

	SECTION("none after the entity is gone, which lets go of it")
	{
		scene.Begin("Box", Handle::X, origin);
		editor.DestroyEntity(scene.GetEntity("Box"));
		scene.Drag(origin + glm::vec2(60.0f, 0.0f));
		CHECK_FALSE(gizmo.IsDragging());
		CHECK_FALSE(editor.IsChanging());
		CHECK(editor.GetUndoName() == "Delete Box");
		editor.Undo();
		CHECK_FALSE(editor.CanUndo());
	}
}

TEST_CASE("The gizmo refuses handles that it does not have and drags that it does not hold", "[editor][gizmo]")
{
	GizmoScene scene(MakeTransform({ 0.0f, 0.0f, 0.0f }));
	EditorScene& editor = scene.GetEditor();
	TransformGizmo& gizmo = scene.GetGizmo();
	const EditorCamera& camera = scene.GetCamera();
	const Entity box = scene.GetEntity("Box");
	Scene other;
	const Entity stranger = other.CreateEntity("Stranger");
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float infinity = std::numeric_limits<float>::infinity();
	const ScopedErrorCounter errors;

	CHECK_THROWS_AS(gizmo.Begin(editor, box, Handle::Ring, camera, { 0.0f, 0.0f }), AssertionException);
	CHECK_THROWS_AS(gizmo.Begin(editor, box, Handle::None, camera, { 0.0f, 0.0f }), AssertionException);
	gizmo.SetMode(Mode::Rotate);
	CHECK_THROWS_AS(gizmo.Begin(editor, box, Handle::X, camera, { 0.0f, 0.0f }), AssertionException);
	gizmo.SetMode(Mode::Select);
	CHECK_THROWS_AS(gizmo.Begin(editor, box, Handle::XY, camera, { 0.0f, 0.0f }), AssertionException);
	gizmo.SetMode(Mode::Move);
	CHECK_THROWS_AS(gizmo.Begin(editor, stranger, Handle::X, camera, { 0.0f, 0.0f }), AssertionException);
	CHECK_THROWS_AS(gizmo.Begin(editor, Entity(), Handle::X, camera, { 0.0f, 0.0f }), AssertionException);
	CHECK_FALSE(gizmo.IsDragging());
	CHECK_FALSE(editor.IsChanging());

	CHECK_THROWS_AS(gizmo.Drag(editor, camera, { 0.0f, 0.0f }, false, 1.0f), AssertionException);
	gizmo.End(editor);
	CHECK_FALSE(editor.IsChanging());

	gizmo.Begin(editor, box, Handle::X, camera, { 400.0f, 300.0f });
	for (const float spacing : { 0.0f, -1.0f, nan, infinity })
		CHECK_THROWS_AS(gizmo.Drag(editor, camera, { 460.0f, 300.0f }, true, spacing), AssertionException);
	gizmo.End(editor);
	CHECK(glm::vec3(scene.GetTransform("Box").Translation) == glm::vec3(0.0f));
	CHECK_FALSE(editor.CanUndo());
	CHECK(errors.GetErrorCount() == 11);

	// Sizes that cannot be used are not.
	for (const float size : { 0.0f, -1.0f, nan, infinity })
		gizmo.SetSize(size);
	CHECK(gizmo.GetSize() == 100.0f);
}

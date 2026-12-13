#include "TestUtils.h"

#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	constexpr float c_Gravity = 9.81f;

	// A box one unit across that falls.
	Entity CreateBox(Scene& scene, std::string_view name, const glm::vec2& position)
	{
		const Entity entity = scene.CreateEntity(name);
		entity.GetComponent<TransformComponent>().Translation = { position.x, position.y, 0.0f };
		entity.AddComponent<Rigidbody2DComponent>();
		entity.AddComponent<BoxCollider2DComponent>();
		return entity;
	}

	glm::vec2 GetPosition(Entity entity)
	{
		const glm::vec3& translation = entity.GetComponent<TransformComponent>().Translation;
		return { translation.x, translation.y };
	}

	float GetVerticalVelocity(Entity entity)
	{
		return entity.GetComponent<Rigidbody2DComponent>().LinearVelocity.y;
	}

	// Steps of a sixty-fourth of a second, whose sums floats hold exactly.
	constexpr uint32_t c_ExactStepsPerSecond = 64;
	constexpr float c_ExactStep = 1.0f / 64.0f;

	PhysicsSettings GetExactSettings()
	{
		PhysicsSettings settings;
		settings.StepsPerSecond = c_ExactStepsPerSecond;
		return settings;
	}

	uint64_t GetStepCount(Scene& scene)
	{
		const PhysicsWorld2D* physics = scene.GetPhysicsWorld();
		REQUIRE(physics);
		return physics->GetStepCount();
	}

}

TEST_CASE("Scenes run between OnRuntimeStart and OnRuntimeStop", "[scene][runtime]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 10.0f });
	CHECK_FALSE(scene.IsRunning());
	CHECK(scene.GetPhysicsWorld() == nullptr);

	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	CHECK(scene.IsRunning());
	REQUIRE(scene.GetPhysicsWorld());
	CHECK(scene.GetPhysicsWorld()->GetSettings().StepsPerSecond == c_ExactStepsPerSecond);
	CHECK(scene.GetPhysicsWorld()->GetBodyCount() == 1);
	CHECK(GetStepCount(scene) == 0);

	for (int frame = 0; frame < 32; frame++)
		scene.OnUpdateRuntime(c_ExactStep);
	CHECK(GetStepCount(scene) == 32);
	const glm::vec2 fallen = GetPosition(box);
	CHECK(fallen.y < 9.0f);

	// The entities stay where the physics left them.
	scene.OnRuntimeStop();
	CHECK_FALSE(scene.IsRunning());
	CHECK(scene.GetPhysicsWorld() == nullptr);
	CHECK(GetPosition(box) == fallen);
	CHECK(GetVerticalVelocity(box) < 0.0f);

	// Stopping a scene that does not run changes nothing.
	scene.OnRuntimeStop();
	CHECK_FALSE(scene.IsRunning());
	CHECK(GetPosition(box) == fallen);
}

TEST_CASE("Scenes start again where they were stopped", "[scene][runtime]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 10.0f });
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	for (int frame = 0; frame < 16; frame++)
		scene.OnUpdateRuntime(c_ExactStep);
	scene.OnRuntimeStop();
	const glm::vec2 stopped = GetPosition(box);
	const float velocity = GetVerticalVelocity(box);

	// The physics begins anew, with the entities where they are and the velocities in their
	// components.
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	CHECK(GetStepCount(scene) == 0);
	scene.OnUpdateRuntime(c_ExactStep);
	CHECK(GetStepCount(scene) == 1);
	CHECK(GetVerticalVelocity(box) == Approx(velocity - c_Gravity * c_ExactStep).margin(1e-4f));
	CHECK(GetPosition(box).x == stopped.x);
	CHECK(GetPosition(box).y < stopped.y + velocity * c_ExactStep * 0.5f);
}

TEST_CASE("Scenes take physics steps of a fixed length", "[scene][runtime]")
{
	Scene scene;
	CreateBox(scene, "Box", { 0.0f, 0.0f });
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	const uint64_t maxSteps = PhysicsSettings().MaxStepsPerFrame;

	SECTION("as many as fit into the time")
	{
		scene.OnUpdateRuntime(c_ExactStep);
		CHECK(GetStepCount(scene) == 1);
		scene.OnUpdateRuntime(0.0f);
		CHECK(GetStepCount(scene) == 1);
		scene.OnUpdateRuntime(3.0f * c_ExactStep);
		CHECK(GetStepCount(scene) == 4);
	}

	SECTION("what is left over is carried to the next update")
	{
		scene.OnUpdateRuntime(0.5f * c_ExactStep);
		CHECK(GetStepCount(scene) == 0);
		scene.OnUpdateRuntime(0.5f * c_ExactStep);
		CHECK(GetStepCount(scene) == 1);

		scene.OnUpdateRuntime(1.5f * c_ExactStep);
		CHECK(GetStepCount(scene) == 2);
		scene.OnUpdateRuntime(1.5f * c_ExactStep);
		CHECK(GetStepCount(scene) == 4);
	}

	SECTION("no more than MaxStepsPerFrame, skipping the steps beyond them")
	{
		scene.OnUpdateRuntime(1.0f);
		CHECK(GetStepCount(scene) == maxSteps);
		scene.OnUpdateRuntime(0.0f);
		CHECK(GetStepCount(scene) == maxSteps);
		scene.OnUpdateRuntime(c_ExactStep);
		CHECK(GetStepCount(scene) == maxSteps + 1);
	}

	SECTION("the part of a step beyond them is carried over")
	{
		scene.OnUpdateRuntime(1.0f + 0.5f * c_ExactStep);
		CHECK(GetStepCount(scene) == maxSteps);
		scene.OnUpdateRuntime(0.5f * c_ExactStep);
		CHECK(GetStepCount(scene) == maxSteps + 1);
	}
}

TEST_CASE("Scenes running at the default rate take one step per frame of a sixtieth of a second", "[scene][runtime]")
{
	Scene scene;
	CreateBox(scene, "Box", { 0.0f, 0.0f });
	REQUIRE(scene.OnRuntimeStart());

	for (int frame = 0; frame < 600; frame++)
	{
		scene.OnUpdateRuntime(1.0f / 60.0f);
		REQUIRE(GetStepCount(scene) == uint64_t(frame + 1));
	}
}

TEST_CASE("Running scenes check how they are used", "[scene][runtime]")
{
	Scene scene;
	CreateBox(scene, "Box", { 0.0f, 0.0f });
	CHECK_THROWS_AS(scene.OnUpdateRuntime(c_ExactStep), AssertionException);

	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	const PhysicsWorld2D* physics = scene.GetPhysicsWorld();
	CHECK_THROWS_AS(scene.OnRuntimeStart(), AssertionException);
	CHECK(scene.GetPhysicsWorld() == physics);

	CHECK_THROWS_AS(scene.OnUpdateRuntime(-c_ExactStep), AssertionException);
	CHECK_THROWS_AS(scene.OnUpdateRuntime(std::numeric_limits<float>::quiet_NaN()), AssertionException);
	CHECK_THROWS_AS(scene.OnUpdateRuntime(std::numeric_limits<float>::infinity()), AssertionException);
	CHECK(GetStepCount(scene) == 0);

	// The scene runs on as before.
	scene.OnUpdateRuntime(c_ExactStep);
	CHECK(GetStepCount(scene) == 1);
}

TEST_CASE("Copies of running scenes do not run", "[scene][runtime]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 10.0f });
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	for (int frame = 0; frame < 8; frame++)
		scene.OnUpdateRuntime(c_ExactStep);

	const Ref<Scene> copy = Scene::Copy(scene);
	CHECK_FALSE(copy->IsRunning());
	CHECK(copy->GetPhysicsWorld() == nullptr);
	const Entity copied = copy->FindEntity(box.GetUUID());
	REQUIRE(copied);
	CHECK(GetPosition(copied) == GetPosition(box));
	CHECK(GetVerticalVelocity(copied) == GetVerticalVelocity(box));

	// Each runs on its own.
	REQUIRE(copy->OnRuntimeStart(GetExactSettings()));
	for (int frame = 0; frame < 8; frame++)
		copy->OnUpdateRuntime(c_ExactStep);
	CHECK(GetStepCount(*copy) == 8);
	CHECK(GetStepCount(scene) == 8);
	CHECK(GetPosition(copied).y < GetPosition(box).y);
}

TEST_CASE("Scenes do not start when their physics cannot", "[scene][runtime]")
{
	Scene other;
	std::vector<Scope<PhysicsWorld2D>> worlds;
	for (uint32_t index = 0; index < PhysicsWorld2D::MaxWorlds; index++)
	{
		worlds.push_back(PhysicsWorld2D::Create(other));
		REQUIRE(worlds.back());
	}

	Scene scene;
	CreateBox(scene, "Box", { 0.0f, 0.0f });
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(scene.OnRuntimeStart());
		CHECK(errors.GetErrorCount() == 1);
	}
	CHECK_FALSE(scene.IsRunning());
	CHECK(scene.GetPhysicsWorld() == nullptr);

	worlds.clear();
	CHECK(scene.OnRuntimeStart());
}

TEST_CASE("Scenes that run can be destroyed", "[scene][runtime]")
{
	const ScopedErrorCounter errors;
	{
		Scene scene;
		CreateBox(scene, "Box", { 0.0f, 0.0f });
		REQUIRE(scene.OnRuntimeStart());
		scene.OnUpdateRuntime(1.0f / 60.0f);
	}
	CHECK(errors.GetErrorCount() == 0);

	// They take their physics with them: every world can be made again.
	Scene scene;
	std::vector<Scope<PhysicsWorld2D>> worlds;
	for (uint32_t index = 0; index < PhysicsWorld2D::MaxWorlds; index++)
	{
		worlds.push_back(PhysicsWorld2D::Create(scene));
		REQUIRE(worlds.back());
	}
}

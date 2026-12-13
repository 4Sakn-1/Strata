#include "Core/InputTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Input.h>
#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/glm.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

using namespace Strata;
using namespace Strata::Tests;

// What the README shows of the engine is tried here, so that it stays true.

namespace {

	// Steps of a sixty-fourth of a second, which floats hold exactly.
	constexpr float c_Step = 1.0f / 64.0f;

	// The script that the README shows: its first block of Python.
	std::string ReadScript()
	{
		const std::optional<std::string> readme = FileSystem::ReadFileText(GetSourceDirectory() / "README.md");
		REQUIRE(readme);

		constexpr std::string_view open = "```python\n";
		const size_t start = readme->find(open);
		REQUIRE(start != std::string::npos);
		const size_t end = readme->find("```", start + open.size());
		REQUIRE(end != std::string::npos);
		return readme->substr(start + open.size(), end - start - open.size());
	}

	const glm::vec2& GetVelocity(Entity entity)
	{
		return entity.GetComponent<Rigidbody2DComponent>().LinearVelocity;
	}

}

TEST_CASE_METHOD(InputFixture, "The script that the README shows moves its entity as it says", "[scripting][scene][physics]")
{
	const ScopedAssetDirectory assets("Readme-Script");
	const std::string code = ReadScript();
	assets.WriteFile("Scripts/Player.py", std::string_view(code));
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// A player that gravity leaves alone, so that it is as fast as its script makes it, and
	// spikes to its right.
	Scene scene;
	const Entity player = scene.CreateEntity("Player");
	player.AddComponent<Rigidbody2DComponent>().GravityScale = 0.0f;
	player.AddComponent<BoxCollider2DComponent>();
	ScriptComponent& script = player.AddComponent<ScriptComponent>();
	script.File = "Scripts/Player.py";
	script.ClassName = "Player";
	const Entity spikes = scene.CreateEntity("Spikes");
	spikes.GetComponent<TransformComponent>().Translation = { 3.0f, 0.0f, 0.0f };
	spikes.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	spikes.AddComponent<BoxCollider2DComponent>().Size = { 1.0f, 100.0f };

	PhysicsSettings settings;
	settings.StepsPerSecond = 64;
	REQUIRE(scene.OnRuntimeStart(settings));
	// A frame as an application plays it, which lets go of what was pressed in the frame
	// once the scene has updated.
	const auto playFrame = [&scene]()
	{
		scene.OnUpdateRuntime(c_Step);
		Input::TransitionFrame();
	};

	playFrame();
	CHECK(GetVelocity(player) == glm::vec2(0.0f, 0.0f));

	// Left moves the player at its speed, and Space makes it jump: once, however long the
	// key is held. A unit box weighs one, so that the impulse is the velocity it gives.
	Input::SetKeyHeld(Key::Left, true);
	Input::SetKeyHeld(Key::Space, true);
	playFrame();
	CHECK(GetVelocity(player) == glm::vec2(-6.0f, 9.0f));
	playFrame();
	CHECK(GetVelocity(player) == glm::vec2(-6.0f, 9.0f));

	// Both ways at once, it stands still, and goes on rising.
	Input::SetKeyHeld(Key::Right, true);
	playFrame();
	CHECK(GetVelocity(player) == glm::vec2(0.0f, 9.0f));

	// To the right are the spikes, which are the end of it. In the first frame the player
	// stands, as the script gives it its velocity after the step of the frame; then every
	// step takes it 6/64 of a unit further, from 0.1875 to the left of where it started,
	// 2.1875 units from the spikes. After 23 steps 0.03125 are left between them, more than
	// the 0.02 within which Box2D finds that boxes touch, and after 24 they overlap: the step
	// after, in the 26th frame, finds them touching.
	Input::SetKeyHeld(Key::Left, false);
	uint32_t frames = 0;
	while (player.IsValid() && frames < 64)
	{
		playFrame();
		frames++;
	}
	CHECK_FALSE(player.IsValid());
	CHECK(spikes.IsValid());
	CHECK(frames == 26);

	scene.OnRuntimeStop();
	CHECK(errors.GetErrorCount() == 0);
}

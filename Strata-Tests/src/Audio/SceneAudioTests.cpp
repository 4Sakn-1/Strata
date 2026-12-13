#include "AudioTestUtils.h"
#include "TestUtils.h"

#include <Strata/Audio/AudioEngine.h>
#include <Strata/Audio/SceneAudio.h>
#include <Strata/Audio/Sound.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/constants.hpp>

#include <limits>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

// miniaudio's resampler, which every sound goes through, puts each frame of a clip out one
// frame late, and holds back the last frame of a clip that does not loop: the first frame
// of a source that starts is silent.

namespace {

	constexpr float c_NotANumber = std::numeric_limits<float>::quiet_NaN();
	constexpr float c_Infinity = std::numeric_limits<float>::infinity();

	using Samples = std::vector<float>;

	// An entity at @p position with a source that plays @p clip.
	Entity CreateSource(Scene& scene, std::string_view name, const Ref<AudioClip>& clip, const glm::vec2& position = { 0.0f, 0.0f })
	{
		const Entity entity = scene.CreateEntity(name);
		entity.GetComponent<TransformComponent>().Translation = { position.x, position.y, 0.0f };
		entity.AddComponent<AudioSourceComponent>().Clip = clip;
		return entity;
	}

	AudioSourceComponent& GetSource(Entity entity)
	{
		return entity.GetComponent<AudioSourceComponent>();
	}

	// Has the running scene take on what changed, without moving it on.
	void Update(Scene& scene)
	{
		scene.OnUpdateRuntime(0.0f);
	}

	// The next frame of the mix: left, then right.
	std::pair<float, float> MixFrame()
	{
		const StereoFrames frames = MixFrames(1);
		return { frames.Left[0], frames.Right[0] };
	}

}

TEST_CASE("Running scenes play their sources from the start", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	const Ref<AudioClip> clip = CreateConstantClip(0.5f, 1000);

	Scene scene;
	const Entity music = CreateSource(scene, "Music", clip);
	const Entity later = CreateSource(scene, "Later", clip);
	GetSource(later).PlayOnStart = false;
	const Entity hidden = CreateSource(scene, "Hidden", clip);
	hidden.SetActive(false);

	// Nothing plays before the scene runs.
	CHECK(scene.GetAudio() == nullptr);
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	REQUIRE(scene.OnRuntimeStart());
	SceneAudio* audio = scene.GetAudio();
	REQUIRE(audio);
	CHECK(audio->IsPlaying(music));
	CHECK_FALSE(audio->IsPlaying(later));
	CHECK_FALSE(audio->IsPlaying(hidden));
	CHECK(audio->GetSoundCount() == 1);

	const StereoFrames frames = MixFrames(3);
	CHECK(frames.Left == Samples{ 0.0f, 0.5f, 0.5f });
	CHECK(frames.Right == frames.Left);

	// Updates do not start a source over.
	scene.OnUpdateRuntime(0.25f);
	CHECK(MixFrames(1).Left == Samples{ 0.5f });

	// A source that is added while the scene runs plays from the next update on.
	CreateSource(scene, "Added", CreateConstantClip(0.25f, 1000));
	CHECK(MixFrames(1).Left == Samples{ 0.5f });
	Update(scene);
	CHECK(MixFrames(2).Left == Samples{ 0.5f, 0.75f });
	CHECK(audio->GetSoundCount() == 2);

	scene.OnRuntimeStop();
	CHECK(scene.GetAudio() == nullptr);
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	// A scene that runs again starts over.
	REQUIRE(scene.OnRuntimeStart());
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.75f });
}

TEST_CASE("Sources are played, paused, resumed and stopped through the running scene", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity entity = CreateSource(scene, "Source", CreateRampClip(8, 0.125f));
	GetSource(entity).PlayOnStart = false;

	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	CHECK_FALSE(audio.IsPlaying(entity));
	CHECK(audio.GetSoundCount() == 0);

	audio.Play(entity);
	CHECK(audio.IsPlaying(entity));
	CHECK(audio.GetSoundCount() == 1);
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });

	// Updates leave a paused source paused.
	audio.Pause(entity);
	Update(scene);
	CHECK(audio.IsPaused(entity));
	CHECK_FALSE(audio.IsPlaying(entity));
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	audio.Resume(entity);
	CHECK_FALSE(audio.IsPaused(entity));
	CHECK(MixFrames(3).Left == Samples{ 0.375f, 0.5f, 0.625f });

	audio.Stop(entity);
	CHECK_FALSE(audio.IsPlaying(entity));
	CHECK_FALSE(audio.IsPaused(entity));
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	audio.Play(entity);
	CHECK(MixFrames(9).Left == Samples{ 0.0f, 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f, 0.0f });
	CHECK_FALSE(audio.IsPlaying(entity));

	// A source that was added since the last update can be played at once.
	const Entity added = CreateSource(scene, "Added", CreateConstantClip(0.25f, 100));
	GetSource(added).PlayOnStart = false;
	audio.Play(added);
	CHECK(audio.IsPlaying(added));
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.25f });
}

TEST_CASE("Running scenes hold their sounds while their game is paused", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity entity = CreateSource(scene, "Source", CreateRampClip(8, 0.125f));

	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	CHECK_FALSE(audio.IsHeld());
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });

	// To the game, a held source plays as it did.
	audio.SetHeld(true);
	CHECK(audio.IsHeld());
	CHECK(audio.IsPlaying(entity));
	CHECK_FALSE(audio.IsPaused(entity));
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	SECTION("Sounds that start while held are held as they start, and go on with the others")
	{
		audio.PlayOneShot(CreateConstantClip(0.5f, 1000));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		// Updates keep a one-shot that is held.
		Update(scene);
		CHECK(audio.GetSoundCount() == 2);

		audio.SetHeld(false);
		CHECK_FALSE(audio.IsHeld());
		CHECK(MixFrames(2).Left == Samples{ 0.375f, 1.0f });
	}

	SECTION("A source that the game pauses stays paused")
	{
		audio.Pause(entity);
		CHECK(audio.IsPaused(entity));
		audio.SetHeld(false);
		CHECK(audio.IsPaused(entity));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		audio.Resume(entity);
		CHECK(MixFrames(2).Left == Samples{ 0.375f, 0.5f });
	}

	SECTION("A source that the game resumes while held goes on once the hold ends")
	{
		audio.SetHeld(false);
		CHECK(MixFrames(1).Left == Samples{ 0.375f });
		audio.Pause(entity);
		audio.SetHeld(true);
		audio.Resume(entity);
		CHECK(audio.IsPlaying(entity));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		audio.SetHeld(false);
		CHECK(MixFrames(2).Left == Samples{ 0.5f, 0.625f });
	}

	SECTION("A source that the game stops or plays anew while held is no longer held")
	{
		audio.Stop(entity);
		CHECK_FALSE(audio.IsPlaying(entity));
		audio.SetHeld(false);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		audio.SetHeld(true);
		audio.Play(entity);
		CHECK(audio.IsPlaying(entity));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
		audio.SetHeld(false);
		CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });
	}
}

TEST_CASE("Scenes that start with their sounds held play nothing until the hold ends", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity entity = CreateSource(scene, "Source", CreateRampClip(8, 0.125f));

	REQUIRE(scene.OnRuntimeStart({}, true));
	SceneAudio& audio = *scene.GetAudio();
	CHECK(audio.IsHeld());
	CHECK(audio.IsPlaying(entity));
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	audio.SetHeld(false);
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });
}

TEST_CASE("Sources follow their components in every update", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity entity = CreateSource(scene, "Source", CreateConstantClip(0.5f, 10000));
	AudioSourceComponent& source = GetSource(entity);

	REQUIRE(scene.OnRuntimeStart());
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });

	SECTION("the volume")
	{
		source.Volume = 0.5f;
		CHECK(MixFrames(1).Left == Samples{ 0.5f });
		Update(scene);
		CHECK(MixFrames(1).Left == Samples{ 0.25f });
	}

	SECTION("a volume that cannot be used")
	{
		// Too loud is as loud as a sound can be, and less than nothing is nothing.
		for (const auto& [volume, sample] : { std::pair(Sound::MaxVolume * 2.0f, 5.0f), std::pair(c_Infinity, 5.0f), std::pair(-1.0f, 0.0f), std::pair(c_NotANumber, 0.0f) })
		{
			INFO("Volume " << volume);
			source.Volume = volume;
			Update(scene);
			CHECK(MixFrames(1).Left == Samples{ sample });
		}
	}

	SECTION("a source that is not spatial is heard wherever it is")
	{
		entity.GetComponent<TransformComponent>().Translation = { 1000.0f, -1000.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.5f, 0.5f));
	}
}

TEST_CASE("The pitch of a source is limited to that of sounds", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity entity = CreateSource(scene, "Source", CreateRampClip(64, 1.0f / 64.0f));
	AudioSourceComponent& source = GetSource(entity);

	SECTION("a pitch above the highest")
	{
		// 16 times as fast: every 16th frame.
		source.Pitch = 100.0f;
		REQUIRE(scene.OnRuntimeStart());
		CHECK(MixFrames(6).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.75f, 0.0f, 0.0f });
	}

	SECTION("an infinite pitch")
	{
		source.Pitch = c_Infinity;
		REQUIRE(scene.OnRuntimeStart());
		CHECK(MixFrames(6).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.75f, 0.0f, 0.0f });
	}

	SECTION("a pitch below the lowest")
	{
		// 16 times as slow, which miniaudio rounds down to 62 thousandths of a frame of the
		// clip per frame of the mix: the first frame of the clip, 1/64, is reached in steps
		// of 31/500.
		source.Pitch = -2.0f;
		REQUIRE(scene.OnRuntimeStart());
		CHECK(MixFrames(4).Left == Samples{ 0.0f, (31.0f / 500.0f) / 64.0f, (62.0f / 500.0f) / 64.0f, (93.0f / 500.0f) / 64.0f });
	}

	SECTION("a pitch that is not a number")
	{
		source.Pitch = c_NotANumber;
		REQUIRE(scene.OnRuntimeStart());
		CHECK(MixFrames(4).Left == Samples{ 0.0f, 1.0f / 64.0f, 2.0f / 64.0f, 3.0f / 64.0f });
	}
}

TEST_CASE("Sources loop as their components say", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity entity = CreateSource(scene, "Source", CreateClip(Samples{ 0.25f, 0.5f, 0.75f }));
	GetSource(entity).Loop = true;

	REQUIRE(scene.OnRuntimeStart());
	CHECK(MixFrames(8).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.75f, 0.25f, 0.5f, 0.75f, 0.25f });

	// Once it does not loop, the source ends after what miniaudio has read ahead.
	GetSource(entity).Loop = false;
	Update(scene);
	MixFrames(1024);
	CHECK_FALSE(scene.GetAudio()->IsPlaying(entity));
}

TEST_CASE("Spatial sources are heard from where they are, relative to the listener", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;

	const Entity listener = scene.CreateEntity("Listener");
	listener.AddComponent<AudioListenerComponent>().PanDistance = 8.0f;

	const Entity entity = CreateSource(scene, "Source", CreateConstantClip(0.5f, 100000), { 6.0f, 0.0f });
	AudioSourceComponent& source = GetSource(entity);
	source.Spatial = true;
	source.MinDistance = 2.0f;
	source.MaxDistance = 10.0f;

	REQUIRE(scene.OnRuntimeStart());
	CHECK(MixFrame() == std::pair(0.0f, 0.0f));

	// Halfway from where it fades to where it is gone, the source is heard at half its
	// volume. It is 6 of the 8 units to the right that make the left side silent: the left
	// side hears a quarter of what the right one hears.
	CHECK(MixFrame() == std::pair(0.0625f, 0.25f));

	TransformComponent& sourceTransform = entity.GetComponent<TransformComponent>();
	TransformComponent& listenerTransform = listener.GetComponent<TransformComponent>();

	SECTION("the source moves")
	{
		sourceTransform.Translation = { -6.0f, 0.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.25f, 0.0625f));

		// 5 units away, 3 of them to the right.
		sourceTransform.Translation = { 3.0f, 4.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.1953125f, 0.3125f));

		// Within the near distance, straight ahead.
		sourceTransform.Translation = { 0.0f, 1.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.5f, 0.5f));

		sourceTransform.Translation = { 0.0f, -10.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));
	}

	SECTION("the listener moves and turns")
	{
		listenerTransform.Translation = { 6.0f, 0.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.5f, 0.5f));

		// Turned around, the listener hears the source on its other side.
		listenerTransform.Translation = { 0.0f, 0.0f, 0.0f };
		listenerTransform.Rotation = glm::pi<float>();
		Update(scene);
		CHECK(MixFrame() == std::pair(0.25f, 0.0625f));

		// Turned to the left, its right points up.
		listenerTransform.Rotation = glm::half_pi<float>();
		sourceTransform.Translation = { 0.0f, 6.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0625f, 0.25f));
	}

	SECTION("with a parent")
	{
		const Entity parent = scene.CreateEntity("Parent");
		parent.GetComponent<TransformComponent>().Translation = { -6.0f, 0.0f, 0.0f };
		entity.SetParent(parent, false);
		Update(scene);
		CHECK(MixFrame() == std::pair(0.5f, 0.5f));
	}

	SECTION("distances that cannot be used")
	{
		// The near distance counts as 0: halfway to 12.
		source.MaxDistance = 12.0f;
		source.MinDistance = -1.0f;
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0625f, 0.25f));
		source.MinDistance = c_NotANumber;
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0625f, 0.25f));

		// So does the far one, which ends the sound at the listener.
		source.MaxDistance = c_NotANumber;
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));

		// A far distance without end does not let the sound fade.
		source.MinDistance = 2.0f;
		source.MaxDistance = c_Infinity;
		Update(scene);
		CHECK(MixFrame() == std::pair(0.125f, 0.5f));

		// A far distance within the near one ends the sound at the near one.
		source.MinDistance = 8.0f;
		source.MaxDistance = 4.0f;
		Update(scene);
		CHECK(MixFrame() == std::pair(0.125f, 0.5f));
		sourceTransform.Translation = { 9.0f, 0.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));
	}

	SECTION("pan distances that cannot be used")
	{
		// Without a distance to pan over, a source is heard on its side only.
		AudioListenerComponent& component = listener.GetComponent<AudioListenerComponent>();
		for (const float panDistance : { 0.0f, -5.0f, c_NotANumber })
		{
			INFO("Pan distance " << panDistance);
			component.PanDistance = panDistance;
			Update(scene);
			CHECK(MixFrame() == std::pair(0.0f, 0.25f));
		}

		// Over a distance without end, it is heard on both sides alike.
		component.PanDistance = c_Infinity;
		Update(scene);
		CHECK(MixFrame() == std::pair(0.25f, 0.25f));
	}

	SECTION("a source or a listener that is nowhere")
	{
		sourceTransform.Translation = { c_NotANumber, 0.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));

		sourceTransform.Translation = { c_Infinity, 0.0f, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));

		sourceTransform.Translation = { 6.0f, 0.0f, 0.0f };
		listenerTransform.Translation = { 0.0f, c_NotANumber, 0.0f };
		Update(scene);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));
	}
}

TEST_CASE("Without a listener, the scene is heard from its primary camera or from the origin", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;

	// 5 units to the right of the camera, which halves the volume, and of the default pan
	// distance of 10, which halves the left side.
	const Entity entity = CreateSource(scene, "Source", CreateConstantClip(0.5f, 100000), { 15.0f, 0.0f });
	AudioSourceComponent& source = GetSource(entity);
	source.Spatial = true;
	source.MinDistance = 1.0f;
	source.MaxDistance = 9.0f;

	SECTION("the camera")
	{
		const Entity camera = scene.CreateEntity("Camera");
		camera.AddComponent<CameraComponent>();
		camera.GetComponent<TransformComponent>().Translation = { 10.0f, 0.0f, 0.0f };

		REQUIRE(scene.OnRuntimeStart());
		MixFrame();
		CHECK(MixFrame() == std::pair(0.125f, 0.25f));
	}

	SECTION("the origin")
	{
		entity.GetComponent<TransformComponent>().Translation = { 5.0f, 0.0f, 0.0f };

		REQUIRE(scene.OnRuntimeStart());
		MixFrame();
		CHECK(MixFrame() == std::pair(0.125f, 0.25f));
	}

	SECTION("a listener without a size")
	{
		// Its axes are gone: the X axis of the world is its right.
		const Entity listener = scene.CreateEntity("Listener");
		listener.AddComponent<AudioListenerComponent>();
		TransformComponent& transform = listener.GetComponent<TransformComponent>();
		transform.Translation = { 10.0f, 0.0f, 0.0f };
		transform.Rotation = glm::pi<float>();
		transform.Scale = { 0.0f, 0.0f };

		REQUIRE(scene.OnRuntimeStart());
		MixFrame();
		CHECK(MixFrame() == std::pair(0.125f, 0.25f));
	}
}

TEST_CASE("Sources stop with their entities, and start over when the entities come back", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	const Entity parent = scene.CreateEntity("Parent");
	const Entity entity = CreateSource(scene, "Source", CreateConstantClip(0.5f, 100000));
	entity.SetParent(parent);

	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });

	SECTION("deactivated")
	{
		entity.SetActive(false);
		Update(scene);
		CHECK(audio.GetSoundCount() == 0);
		CHECK_FALSE(audio.IsPlaying(entity));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		// The source of an entity that is not active does not play.
		audio.Play(entity);
		CHECK_FALSE(audio.IsPlaying(entity));
		CHECK(MixFrames(1).Left == Samples{ 0.0f });

		entity.SetActive(true);
		Update(scene);
		CHECK(audio.IsPlaying(entity));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });
	}

	SECTION("with its parent")
	{
		parent.SetActive(false);
		Update(scene);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		parent.SetActive(true);
		Update(scene);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });
	}

	SECTION("when it does not play on start")
	{
		GetSource(entity).PlayOnStart = false;
		entity.SetActive(false);
		Update(scene);
		entity.SetActive(true);
		Update(scene);
		CHECK_FALSE(audio.IsPlaying(entity));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
	}

	SECTION("destroyed")
	{
		scene.DestroyEntity(parent);
		Update(scene);
		CHECK(audio.GetSoundCount() == 0);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
	}

	SECTION("without its source")
	{
		entity.RemoveComponent<AudioSourceComponent>();
		Update(scene);
		CHECK(audio.GetSoundCount() == 0);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		// A source that is added again is a new one.
		entity.AddComponent<AudioSourceComponent>().Clip = CreateConstantClip(0.25f, 100);
		Update(scene);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.25f });
	}
}

TEST_CASE("A source stops when it gets another clip", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	const Ref<AudioClip> first = CreateConstantClip(0.5f, 1000);
	const Ref<AudioClip> second = CreateConstantClip(0.25f, 1000);

	Scene scene;
	const Entity entity = CreateSource(scene, "Source", first);
	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });

	// The same clip again changes nothing.
	GetSource(entity).Clip = first;
	Update(scene);
	CHECK(MixFrames(1).Left == Samples{ 0.5f });

	GetSource(entity).Clip = second;
	Update(scene);
	CHECK_FALSE(audio.IsPlaying(entity));
	CHECK(audio.GetSoundCount() == 0);
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	audio.Play(entity);
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.25f });

	// Without a clip, there is nothing to play.
	GetSource(entity).Clip.Reset();
	audio.Play(entity);
	CHECK_FALSE(audio.IsPlaying(entity));
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
}

TEST_CASE("One-shots play by themselves until they end", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	const Ref<AudioClip> beep = CreateConstantClip(0.5f, 4);

	SECTION("with a volume and a pitch")
	{
		// The beep at half its volume, and a ramp twice as fast as it is.
		audio.PlayOneShot(beep, 0.5f);
		audio.PlayOneShot(CreateRampClip(8, 0.125f), 1.0f, 2.0f);
		CHECK(audio.GetSoundCount() == 2);
		CHECK(MixFrames(6).Left == Samples{ 0.0f, 0.5f, 0.75f, 1.0f, 0.0f, 0.0f });

		// Updates forget the one-shots that have ended.
		CHECK(audio.GetSoundCount() == 2);
		Update(scene);
		CHECK(audio.GetSoundCount() == 0);
	}

	SECTION("not too many at once")
	{
		// The one beyond the limit ends the first one.
		const Ref<AudioClip> hum = CreateConstantClip(1.0f / 128.0f, 1000);
		for (size_t i = 0; i <= SceneAudio::MaxOneShots; i++)
			audio.PlayOneShot(hum);

		CHECK(audio.GetSoundCount() == SceneAudio::MaxOneShots);
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });
	}

	SECTION("until the scene stops")
	{
		audio.PlayOneShot(CreateConstantClip(0.5f, 1000));
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });
		scene.OnRuntimeStop();
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
	}

	SECTION("only with what they can be played with")
	{
		CHECK_THROWS_AS(audio.PlayOneShot(nullptr), AssertionException);
		CHECK_THROWS_AS(audio.PlayOneShot(beep, -0.5f), AssertionException);
		CHECK_THROWS_AS(audio.PlayOneShot(beep, Sound::MaxVolume * 2.0f), AssertionException);
		CHECK_THROWS_AS(audio.PlayOneShot(beep, c_NotANumber), AssertionException);
		CHECK_THROWS_AS(audio.PlayOneShot(beep, 1.0f, 0.0f), AssertionException);
		CHECK_THROWS_AS(audio.PlayOneShot(beep, 1.0f, Sound::MaxPitch * 2.0f), AssertionException);
		CHECK_THROWS_AS(audio.PlayOneShot(beep, 1.0f, c_NotANumber), AssertionException);
		CHECK(audio.GetSoundCount() == 0);
	}
}

TEST_CASE("Sources load their clips from the assets when they play", "[audio][scene][asset]")
{
	const ScopedAssetDirectory assets("SceneAudioClips");
	assets.WriteFile("Audio/Tone.wav", CreateFloatWav(Samples{ 0.5f, 0.25f, 0.125f }));
	const ScopedAudioEngine engine;

	Scene scene;
	const Entity tone = scene.CreateEntity("Tone");
	tone.AddComponent<AudioSourceComponent>().Clip = "Audio/Tone.wav";
	const Entity missing = scene.CreateEntity("Missing");
	AudioSourceComponent& source = missing.AddComponent<AudioSourceComponent>();
	source.Clip = "Audio/Missing.wav";
	source.PlayOnStart = false;

	// A clip is not looked for before its source plays.
	const ScopedErrorCounter errors;
	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	CHECK(errors.GetErrorCount() == 0);
	CHECK(audio.IsPlaying(tone));
	CHECK(MixFrames(4).Left == Samples{ 0.0f, 0.5f, 0.25f, 0.0f });

	// A clip that is missing is reported once, and the source stays silent.
	audio.Play(missing);
	CHECK(errors.GetErrorCount() == 1);
	CHECK_FALSE(audio.IsPlaying(missing));
	audio.Play(missing);
	Update(scene);
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("Sources are played through the scene of their entity", "[audio][scene]")
{
	const ScopedAudioEngine engine;
	Scene scene;
	Scene other;
	const Entity plain = scene.CreateEntity("Plain");
	const Entity stranger = CreateSource(other, "Stranger", CreateConstantClip(0.5f, 4));
	const Entity gone = CreateSource(scene, "Gone", CreateConstantClip(0.5f, 4));
	scene.DestroyEntity(gone);

	REQUIRE(scene.OnRuntimeStart());
	SceneAudio& audio = *scene.GetAudio();
	for (const Entity entity : { Entity(), plain, stranger, gone })
	{
		INFO("Entity " << (entity.IsValid() ? entity.GetName() : "that is not valid"));
		CHECK_THROWS_AS(audio.Play(entity), AssertionException);
		CHECK_THROWS_AS(audio.Pause(entity), AssertionException);
		CHECK_THROWS_AS(audio.Resume(entity), AssertionException);
		CHECK_THROWS_AS(audio.Stop(entity), AssertionException);
		CHECK_THROWS_AS(audio.IsPlaying(entity), AssertionException);
		CHECK_THROWS_AS(audio.IsPaused(entity), AssertionException);
	}
}

TEST_CASE("Running scenes play nothing without an audio engine", "[audio][scene]")
{
	REQUIRE_FALSE(AudioEngine::IsInitialized());

	Scene scene;
	const Entity entity = scene.CreateEntity("Source");
	entity.AddComponent<AudioSourceComponent>().Clip = "Audio/Missing.wav";

	const ScopedErrorCounter errors;
	REQUIRE(scene.OnRuntimeStart());
	SceneAudio* audio = scene.GetAudio();
	REQUIRE(audio);

	audio->Play(entity);
	CHECK_FALSE(audio->IsPlaying(entity));
	audio->PlayOneShot(CreateConstantClip(0.5f, 4));
	scene.OnUpdateRuntime(0.5f);
	CHECK(audio->GetSoundCount() == 0);

	// Not even the clips are looked for.
	CHECK(errors.GetErrorCount() == 0);

	// Mistakes are mistakes all the same.
	CHECK_THROWS_AS(audio->Play(Entity()), AssertionException);
	CHECK_THROWS_AS(audio->PlayOneShot(nullptr), AssertionException);
}

TEST_CASE("Sources and listeners can be deeper in the hierarchy than the call stack", "[audio][scene]")
{
	RunWithSmallStack([]()
	{
		const ScopedAudioEngine engine;
		Scene scene;
		const Entity top = scene.CreateEntity("Top");

		Entity bottom = top;
		for (size_t i = 1; i < SmallStackDepth; i++)
		{
			const Entity link = scene.CreateEntity("Link");
			link.SetParent(bottom, false);
			bottom = link;
		}

		// Two listeners, which have the scene search its hierarchy for the first one: the top.
		top.AddComponent<AudioListenerComponent>().PanDistance = 8.0f;
		top.GetChildren()[0].AddComponent<AudioListenerComponent>();

		bottom.GetComponent<TransformComponent>().Translation = { 6.0f, 0.0f, 0.0f };
		AudioSourceComponent& source = bottom.AddComponent<AudioSourceComponent>();
		source.Clip = CreateConstantClip(0.5f, 100000);
		source.Spatial = true;
		source.MinDistance = 2.0f;
		source.MaxDistance = 10.0f;

		REQUIRE(scene.OnRuntimeStart());
		MixFrame();
		CHECK(MixFrame() == std::pair(0.0625f, 0.25f));

		top.SetActive(false);
		Update(scene);
		CHECK(scene.GetAudio()->GetSoundCount() == 0);
		CHECK(MixFrame() == std::pair(0.0f, 0.0f));
	});
}

#include "Audio/AudioTestUtils.h"
#include "Core/InputTestUtils.h"
#include "Editor/Automation/AutomationTestUtils.h"
#include "Game/GameTestUtils.h"
#include "GraphicsTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Editor/ImportSettings.h>
#include <Strata/Asset/AssetMetadata.h>
#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Input.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Game/GameLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Scripting/ScriptEngine.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

// The feature project, Strata-Tests/Project, is a game that tries the engine out while it
// plays: every component is in its scenes with values of its own, and its scripts use all
// of the module strata and check what they get. The tests here play it in every way a game
// is played, and keep it complete as the engine grows.

namespace {

	using Lines = std::vector<std::string>;

	// Frames of a sixty-fourth of a second, which floats hold exactly.
	constexpr uint32_t c_FramesPerSecond = 64;
	constexpr float c_Step = 1.0f / c_FramesPerSecond;
	// More frames than the director of the features gives its checks, which is ten seconds
	// of them: a game that has not ended after these never ends.
	constexpr uint32_t c_MaxFrames = 1000;

	// What the project logs at the level of errors while nothing is wrong, to show such
	// messages: why a scene that does not exist cannot be loaded, an error and a critical
	// message of LogCheck, and the traceback of Faulty.
	constexpr uint64_t c_ShownErrors = 4;
	constexpr std::string_view c_MissingScene = "Asset 'Scenes/Missing.stscene' does not exist in ";
	constexpr std::string_view c_ShownWarning = "The feature project logs this warning to show one";
	constexpr std::string_view c_ShownError = "The feature project logs this error to show one";
	constexpr std::string_view c_ShownCritical = "The feature project logs this critical message to show one";
	constexpr std::string_view c_ShownFailure = "The script Faulty of the entity 'Faulty' failed in on_update and stops:";

	// What the last scene logs before it ends the game with success.
	constexpr std::string_view c_Success = "The features of Strata work";

	std::filesystem::path GetProjectFile()
	{
		return GetTestProjectDirectory() / "Features.stproj";
	}

	std::filesystem::path GetAssetDirectory()
	{
		return GetTestProjectDirectory() / "Assets";
	}

	Ref<Project> LoadProject(const std::filesystem::path& projectFile = GetProjectFile())
	{
		const Ref<Project> project = Project::Load(projectFile);
		REQUIRE(project);
		return project;
	}

	// A copy of the project in a directory of the tests, for what changes its files or might.
	// Gives back its project file.
	std::filesystem::path CopyProject(const std::string& name)
	{
		const std::filesystem::path directory = CreateCleanDirectory(name) / "Project";
		REQUIRE(FileSystem::Copy(GetTestProjectDirectory(), directory));
		return directory / "Features.stproj";
	}

	std::string ReadText(const std::filesystem::path& file)
	{
		const std::optional<std::string> text = FileSystem::ReadFileText(file);
		INFO("The file " << FileSystem::ToString(file) << " cannot be read");
		REQUIRE(text);
		return *text;
	}

	std::string ReadAsset(const std::string& path)
	{
		return ReadText(GetAssetDirectory() / FileSystem::ToPath(path));
	}

	// The asset paths of the files of the project whose names end with @p extension.
	Lines ListAssets(std::string_view extension)
	{
		Lines paths;
		for (const std::filesystem::path& file : FileSystem::ListFiles(GetAssetDirectory(), true))
		{
			const std::string path = FileSystem::ToString(file);
			if (path.ends_with(extension))
				paths.push_back(path);
		}
		return paths;
	}

	// The entities of the scene of the features, as its file holds them.
	std::vector<Json> ReadFeatures()
	{
		const Json root = ParseJson(ReadAsset("Scenes/Features.stscene"));
		return root.at("Entities").get<std::vector<Json>>();
	}

	// The entities of every scene and every prefab of the project, as the files hold them.
	std::vector<Json> ReadEntities()
	{
		Lines files = ListAssets(SceneSerializer::FileExtension);
		const Lines prefabs = ListAssets(Prefab::FileExtension);
		files.insert(files.end(), prefabs.begin(), prefabs.end());

		std::vector<Json> entities;
		for (const std::string& file : files)
		{
			const Json root = ParseJson(ReadAsset(file));
			for (const Json& entity : root.at("Entities"))
				entities.push_back(entity);
		}
		return entities;
	}

	// The checks of the scene of the features, in the order of their names: the classes of
	// its scripts that are named so.
	Lines ReadChecks()
	{
		Lines checks;
		for (const Json& entity : ReadFeatures())
		{
			const Json* script = JsonUtils::FindObject(entity, "Script");
			const std::string name = script ? JsonUtils::GetString(*script, "Class") : std::string();
			if (name.ends_with("Check"))
				checks.push_back(name);
		}
		std::sort(checks.begin(), checks.end());
		return checks;
	}

	// The components of an entity that has every one of them, each as it starts out.
	template<typename... Component>
	Json SerializeDefaults(ComponentGroup<Component...>)
	{
		Scene scene;
		const Entity entity = scene.CreateEntity("Defaults");
		(entity.AddComponent<Component>(), ...);
		return SceneSerializer::SerializeComponents(entity);
	}

	size_t Count(const Lines& lines, std::string_view line)
	{
		return (size_t)std::count(lines.begin(), lines.end(), line);
	}

	// Checks the messages of a game of the project at the level of warnings and above: those
	// that it logs to show them, in the order it logs them, and nothing else.
	void CheckShownMessages(const Lines& warnings, const Lines& errors, const Lines& criticals)
	{
		CHECK(warnings == Lines{ std::string(c_ShownWarning) });
		CHECK(criticals == Lines{ std::string(c_ShownCritical) });
		REQUIRE(errors.size() == 3);
		CHECK_THAT(errors[0], StartsWith(std::string(c_MissingScene)));
		CHECK(errors[1] == c_ShownError);
		CHECK_THAT(errors[2], StartsWith(std::string(c_ShownFailure)));
	}

	// Checks that the messages of a game of the project are those of one in which every
	// check passed, and that nothing else was logged at the level of warnings and above.
	void CheckLogOfSuccess(const ScopedLogCapture& log)
	{
		const Lines texts = log.GetClientTexts(LogLevel::Info);
		const Lines checks = ReadChecks();
		for (const std::string& check : checks)
		{
			INFO(check);
			CHECK(Count(texts, check + " passed") == 1);
		}
		CHECK(Count(texts, "All " + std::to_string(checks.size()) + " checks of the features passed") == 1);
		CHECK(Count(texts, c_Success) == 1);

		CheckShownMessages(log.GetTexts(LogLevel::Warn), log.GetTexts(LogLevel::Error), log.GetTexts(LogLevel::Critical));
	}

	// The messages of a level in the text of a log file, each without the name of its logger
	// in front of it and without the lines that go on below its first.
	Lines ReadLogged(const std::string& text, std::string_view level)
	{
		const std::string mark = "] [" + std::string(level) + "] ";
		Lines messages;
		for (const std::string& line : SplitLines(text))
		{
			const size_t found = line.find(mark);
			if (found == std::string::npos)
				continue;
			const size_t logger = line.find(": ", found + mark.size());
			REQUIRE(logger != std::string::npos);
			messages.push_back(line.substr(logger + 2));
		}
		return messages;
	}

	// Whether a warning is one that the runtime gives about the machine it runs on, before a
	// game starts: that it has no Vulkan and so no graphics device, or no layer that validates
	// Vulkan, which builds for debugging ask for.
	bool IsAboutTheMachine(const std::string& warning)
	{
		return warning.ends_with("is running without a graphics device; nothing can be rendered.")
			|| warning.starts_with("Vulkan validation was requested but")
			|| warning.starts_with("The Vulkan loader library could not be found.")
			|| warning.starts_with("No Vulkan driver is installed.")
			|| warning == "No Vulkan capable graphics device was found.";
	}

	// How many squares of two pixels by two two pictures of the same size differ in, by more
	// than a tolerance in a channel of every pixel of the square.
	uint64_t CountDifferentSquares(const Image& a, const Image& b, int tolerance)
	{
		const uint32_t width = a.GetWidth();
		const uint32_t height = a.GetHeight();
		std::vector<uint8_t> different((size_t)width * height);
		for (uint32_t y = 0; y < height; y++)
		{
			for (uint32_t x = 0; x < width; x++)
			{
				const glm::ivec4 difference = glm::abs(glm::ivec4(a.GetPixel(x, y)) - glm::ivec4(b.GetPixel(x, y)));
				different[(size_t)y * width + x] = std::max({ difference.r, difference.g, difference.b, difference.a }) > tolerance;
			}
		}

		uint64_t squares = 0;
		for (uint32_t y = 1; y < height; y++)
		{
			for (uint32_t x = 1; x < width; x++)
			{
				const size_t index = (size_t)y * width + x;
				if (different[index] && different[index - 1] && different[index - width] && different[index - width - 1])
					squares++;
			}
		}
		return squares;
	}

	// Moves a game on by a frame, and what is heard of it by as much. Gives back the
	// loudest sample of the frame.
	float PlayFrame(Game& game)
	{
		game.OnUpdate(c_Step);

		const StereoFrames mix = MixFrames(TestSampleRate / c_FramesPerSecond);
		float loudest = 0.0f;
		for (size_t i = 0; i < mix.Left.size(); i++)
			loudest = std::max({ loudest, std::abs(mix.Left[i]), std::abs(mix.Right[i]) });
		return loudest;
	}

	// Plays a game until it ends, or for as many frames as no game of the features takes.
	// Gives back how many frames it played.
	uint32_t PlayToEnd(Game& game)
	{
		uint32_t frames = 0;
		while (!game.HasEnded() && frames < c_MaxFrames)
		{
			PlayFrame(game);
			frames++;
		}
		return frames;
	}

	// Plays a frame of a game as an application does, which lets go of what was heard in
	// the frame once the game has updated. Gives back the lines of the readout of the
	// input that the scene of the features shows.
	Lines PlayFrameOfInput(Game& game)
	{
		PlayFrame(game);
		Input::TransitionFrame();

		REQUIRE(game.GetScene());
		const Entity readout = game.GetScene()->FindEntityByName("Input readout");
		REQUIRE(readout.IsValid());
		REQUIRE(readout.HasComponent<TextComponent>());
		return SplitLines(readout.GetComponent<TextComponent>().TextString);
	}

	// Has every function, method and property of the module strata tell when it is used.
	constexpr std::string_view c_RecordUsage = R"py(
		import enum
		import inspect
		import sys
		import types

		import strata

		usage = types.ModuleType("feature_usage")
		usage.members = set()
		usage.used = set()
		sys.modules["feature_usage"] = usage

		def record(name, function):
			def call(*arguments, **keywords):
				usage.used.add(name)
				return function(*arguments, **keywords)

			usage.members.add(name)
			return call

		for owner_name, owner in list(vars(strata).items()):
			if owner_name.startswith("_"):
				continue
			if inspect.isroutine(owner):
				setattr(strata, owner_name, record(owner_name, owner))
			elif inspect.isclass(owner) and not issubclass(owner, enum.Enum):
				for name, member in list(vars(owner).items()):
					if name.startswith("_"):
						continue
					full = f"{owner_name}.{name}"
					if isinstance(member, property):
						setter = record(f"{full} = ...", member.fset) if member.fset else None
						setattr(owner, name, property(record(full, member.fget), setter, doc=member.__doc__))
					elif isinstance(member, staticmethod):
						setattr(owner, name, staticmethod(record(full, member.__func__)))
					elif inspect.isroutine(member):
						setattr(owner, name, record(full, member))

		# The module is more than a few names: a recorder that finds less looks in the wrong place.
		assert len(usage.members) > 300, sorted(usage.members)
	)py";

	// Fails with a list of what the scripts in the directory `scripts` left unused. What is
	// not called cannot tell: the scripts have to name the constants and the members of the
	// enumerations, or go through a whole enumeration, and to define every method that the
	// engine calls, which the documentation of Script lists.
	constexpr std::string_view c_ReportUsage = R"py(
		import ast
		import enum
		import inspect
		import pathlib
		import re
		import sys

		import strata

		usage = sys.modules["feature_usage"]
		unused = sorted(usage.members - usage.used)

		named = set()
		whole = set()
		defined = set()
		for path in sorted(pathlib.Path(scripts).glob("*.py")):
			for node in ast.walk(ast.parse(path.read_text(encoding="utf-8"))):
				if isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name):
					named.add(f"{node.value.id}.{node.attr}")
				elif isinstance(node, (ast.For, ast.comprehension)) and isinstance(node.iter, ast.Name):
					whole.add(node.iter.id)
				elif isinstance(node, ast.FunctionDef):
					defined.add(node.name)
		assert named and whole and defined, scripts

		for owner_name, owner in vars(strata).items():
			if owner_name.startswith("_"):
				continue
			if inspect.isclass(owner) and issubclass(owner, enum.Enum):
				if owner_name not in whole:
					unused += [f"{owner_name}.{member.name}" for member in owner if f"{owner_name}.{member.name}" not in named]
			elif inspect.isclass(owner):
				unused += [f"{owner_name}.{name}" for name, member in vars(owner).items()
					if not name.startswith("_") and isinstance(member, owner) and f"{owner_name}.{name}" not in named]
			elif not inspect.isroutine(owner) and not inspect.ismodule(owner) and f"strata.{owner_name}" not in named:
				unused.append(f"strata.{owner_name}")

		methods = re.findall(r"``(on_\w+)\(", strata.Script.__doc__)
		assert {"on_create", "on_update", "on_destroy"} <= set(methods), methods
		unused += [f"Script.{method}" for method in methods if method not in defined]

		assert not unused, "The scripts of the feature project do not use: " + ", ".join(unused)
	)py";

}

TEST_CASE("The feature project has every component, with a value of its own for every member", "[features]")
{
	const Json defaults = SerializeDefaults(OptionalComponents());
	const std::vector<Json> entities = ReadEntities();
	REQUIRE(defaults.size() > 10);

	// A member that has the value it starts out with wherever it is does not show that the
	// engine reads, uses and writes it: it would be drawn, played and saved the same if it
	// were left out.
	Lines unused;
	for (const auto& [component, members] : defaults.items())
	{
		for (const auto& [member, value] : members.items())
		{
			const bool used = std::any_of(entities.begin(), entities.end(), [&](const Json& entity)
			{
				const Json* found = JsonUtils::FindObject(entity, component);
				return found && found->contains(member) && found->at(member) != value;
			});
			if (!used)
				unused.push_back(component + "." + member);
		}
	}
	CHECK(unused == Lines{});

	// And so for what entities and scenes have besides components.
	CHECK(std::any_of(entities.begin(), entities.end(), [](const Json& entity) { return !JsonUtils::GetBool(entity, "Active", true); }));
	CHECK(std::any_of(entities.begin(), entities.end(), [](const Json& entity) { return JsonUtils::Find(entity, "Parent") != nullptr; }));
	const Json scene = ParseJson(ReadAsset("Scenes/Features.stscene"));
	CHECK(scene.at("Lighting").at("AmbientColor") != Json::array({ 1.0, 1.0, 1.0 }));
}

TEST_CASE("The files of the feature project are as the engine writes them", "[features]")
{
	const Ref<Project> project = LoadProject();
	const ScopedActiveProject active(project);
	const ScopedWarningCounter warnings;
	const ScopedErrorCounter errors;

	CHECK(project->Serialize() == ReadText(GetProjectFile()));

	const Lines scenes = ListAssets(SceneSerializer::FileExtension);
	CHECK(scenes == Lines{ "Scenes/Features.stscene", "Scenes/Finale.stscene" });
	for (const std::string& path : scenes)
	{
		INFO(path);
		const std::string text = ReadAsset(path);
		const Ref<Scene> scene = SceneSerializer::Deserialize(text, path);
		REQUIRE(scene);
		CHECK(SceneSerializer::Serialize(*scene) == text);
	}

	const Lines prefabs = ListAssets(Prefab::FileExtension);
	CHECK(prefabs == Lines{ "Prefabs/Spark.stprefab" });
	for (const std::string& path : prefabs)
	{
		INFO(path);
		const std::string text = ReadAsset(path);
		const Ref<Prefab> prefab = Prefab::Deserialize(text, path);
		REQUIRE(prefab);
		CHECK(prefab->Serialize() == text);
	}

	// Nothing in them had to be left out or put right.
	CHECK(warnings.GetWarningCount() == 0);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("The import settings of the feature project are as the editor writes them", "[features][editor]")
{
	// The editor writes them into the project that is being made: into a copy of it here.
	const std::filesystem::path projectFile = CopyProject("Features-Settings");
	const std::filesystem::path copies = projectFile.parent_path() / "Assets";
	const Ref<Project> project = LoadProject(projectFile);
	const ScopedActiveProject active(project);
	const ScopedWarningCounter warnings;
	const ScopedErrorCounter errors;

	const Lines settings = ListAssets(AssetMetadata::Extension);
	CHECK(settings.size() == 4);
	for (const std::string& path : settings)
	{
		// Writing what a file of settings holds leaves the file as it is: nothing in it is
		// left out or put right, and it holds more than defaults, which need no file.
		INFO(path);
		const std::string texture = AssetMetadata::GetAssetPath(path);
		REQUIRE(ImportSettings::WriteTexture(texture, ImportSettings::ReadTexture(texture)));
		CHECK(ReadText(copies / FileSystem::ToPath(path)) == ReadAsset(path));
	}
	CHECK(warnings.GetWarningCount() == 0);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("The fields of the check of fields are the attributes that its class annotates", "[features][scripting]")
{
	const Ref<Project> project = LoadProject();
	const ScopedActiveProject active(project);
	const ScopedScriptEngine scripts;

	// Its class has two attributes that are no fields, which the scene cannot give values:
	// one whose name starts with an underscore, and one that is not annotated.
	const std::optional<std::vector<ScriptField>> fields = ScriptEngine::GetFields("Scripts/Scripting.py", "FieldsCheck");
	REQUIRE(fields);
	Lines names;
	for (const ScriptField& field : *fields)
		names.push_back(field.Name);
	CHECK(names == Lines{ "flag", "count", "ratio", "whole", "label", "offset", "place", "tint", "holder", "nobody", "default_count", "default_label" });
}

TEST_CASE("The director of the feature project waits for every check that there is", "[features]")
{
	// How many checks the director expects to finish, and those that the scene has.
	std::optional<int64_t> expected;
	for (const Json& entity : ReadFeatures())
	{
		const Json* script = JsonUtils::FindObject(entity, "Script");
		if (script && JsonUtils::GetString(*script, "Class") == "Director")
			expected = script->at("Fields").at("checks").at("Value").get<int64_t>();
	}
	const Lines checks = ReadChecks();
	REQUIRE(expected);
	CHECK(*expected == (int64_t)checks.size());

	// Every check that the scripts define is in the scene, once: one that is not never runs.
	constexpr std::string_view start = "class ";
	constexpr std::string_view end = "(Check):";
	Lines defined;
	for (const std::string& path : ListAssets(".py"))
	{
		for (const std::string& line : SplitLines(ReadAsset(path)))
		{
			if (line.starts_with(start) && line.ends_with(end))
				defined.push_back(line.substr(start.size(), line.size() - start.size() - end.size()));
		}
	}
	std::sort(defined.begin(), defined.end());
	CHECK(defined == checks);
	CHECK(checks.size() > 10);
}

TEST_CASE("The feature project plays to its end as the runtime plays it", "[features][game]")
{
	const Ref<Project> project = LoadProject();
	ApplicationSpecification specification = GetHeadlessSpecification("FeatureProjectTests");
	specification.WindowWidth = project->GetSpecification().WindowWidth;
	specification.WindowHeight = project->GetSpecification().WindowHeight;
	specification.FixedTimestep = c_Step;
	specification.MaxFrames = c_MaxFrames;
	GraphicsFixture fixture(specification);
	fixture.ExpectErrors(c_ShownErrors);
	const ScopedLogCapture log;

	// As the runtime does it: the project stays the active one until the application goes,
	// and the game with it.
	Application& application = fixture.GetApplication();
	REQUIRE(Project::GetActive() == nullptr);
	Project::SetActive(project);
	GameLayer* layer = new GameLayer();
	application.PushLayer(layer);
	REQUIRE(layer->GetGame().IsRunning());
	application.Run();

	// The game ended by itself, with success, and was drawn the size of its window.
	CHECK(layer->GetGame().HasEnded());
	CHECK(application.GetExitCode() == 0);
	CHECK(application.GetFrameCount() < c_MaxFrames);
	REQUIRE(layer->GetFramebuffer());
	CHECK(layer->GetFramebuffer()->GetWidth() == 960);
	CHECK(layer->GetFramebuffer()->GetHeight() == 540);

	CheckLogOfSuccess(log);
}

TEST_CASE("The feature project plays without a graphics device, and is heard", "[features][game][audio]")
{
	const Ref<Project> project = LoadProject();
	const ScopedActiveProject active(project);
	const ScopedAudioEngine audio;
	const ScopedScriptEngine scripts;
	const ScopedLogCapture log;

	Game game;
	REQUIRE(game.Start());
	const Ref<Scene> features = game.GetScene();

	// The loudest sample of every frame of the scene of the features, and of the finale.
	std::vector<float> loudness;
	std::vector<float> finale;
	while (!game.HasEnded() && loudness.size() + finale.size() < c_MaxFrames)
	{
		const float loudest = PlayFrame(game);
		(game.GetScene() == features ? loudness : finale).push_back(loudest);
	}
	REQUIRE(game.HasEnded());
	CHECK(game.GetExitCode() == 0);
	CheckLogOfSuccess(log);

	// The sound of the project is a quarter of a second of a tone, a fifth as loud as a
	// sound can be. It is heard most in the first frames: the scene plays it at once as it
	// is, and with it the music, at a quarter of its volume and in step with it, a second
	// one at half the volume and the beep, which is no louder than it.
	REQUIRE(loudness.size() > c_FramesPerSecond / 2);
	const float start = *std::max_element(loudness.begin(), loudness.begin() + c_FramesPerSecond / 4);
	CHECK(start > 0.2f);
	CHECK(start < 0.2f * (1.0f + 0.25f + 0.5f + 1.0f));

	// Twice as fast, the second one and the beep are over in an eighth of a second, half the
	// time of the tone. They are heard in the first eight frames, and not in those after the
	// next, which may have their last sample: the resampler puts every sample out one late.
	// The first one goes on in step with the music until the quarter of a second is over, as
	// loud as the two are together, but for the fiftieth that is lost at most between the
	// samples of a wave that has fifty of them.
	const float eighth = *std::max_element(loudness.begin(), loudness.begin() + c_FramesPerSecond / 8);
	const float later = *std::max_element(loudness.begin() + c_FramesPerSecond / 8 + 1, loudness.begin() + c_FramesPerSecond / 4 - 1);
	CHECK(eighth > 0.2f * (1.0f + 0.25f));
	CHECK(later > 0.2f * (1.0f + 0.25f) * 0.98f);
	CHECK(later <= 0.2f * (1.0f + 0.25f));

	// At the end of the scene, more than a quarter of a second later, only the music is left,
	// which goes round and round. Its ends are soft for a hundredth of a second each: any
	// eighth of a second has the tone as loud as it gets, but for that fiftieth.
	const float end = *std::max_element(loudness.end() - c_FramesPerSecond / 8, loudness.end());
	CHECK(end > 0.2f * 0.25f * 0.98f);
	CHECK(end <= 0.2f * 0.25f);

	// The music stops with its scene: nothing is heard of the finale.
	REQUIRE_FALSE(finale.empty());
	CHECK(*std::max_element(finale.begin(), finale.end()) == 0.0f);
}

TEST_CASE("The scripts of the feature project use all of the module strata", "[features][scripting]")
{
	const Ref<Project> project = LoadProject();
	const ScopedActiveProject active(project);
	const ScopedAudioEngine audio;
	const ScopedScriptEngine scripts;

	REQUIRE(RunPython(c_RecordUsage));
	{
		// It plays as it does without the recorder.
		const ScopedLogCapture log;
		Game game;
		REQUIRE(game.Start());
		PlayToEnd(game);
		REQUIRE(game.HasEnded());
		CHECK(game.GetExitCode() == 0);
		CheckLogOfSuccess(log);
	}

	// A new function, property, constant or method of scripts is listed here until a script
	// of the project uses it, and checks what it does.
	const std::string directory = JsonUtils::ToString(Json(FileSystem::ToString(GetAssetDirectory() / "Scripts")));
	CHECK(RunPython("scripts = " + directory + "\n" + Dedent(c_ReportUsage)));
}

TEST_CASE("The feature project ends without success when a check does not pass", "[features][game]")
{
	// A copy of the project in which the check of the vectors does not pass.
	const std::filesystem::path projectFile = CopyProject("Features-Failing");
	const std::filesystem::path script = projectFile.parent_path() / "Assets" / "Scripts" / "MathCheck.py";
	const size_t count = ReadChecks().size();
	const std::string passed = "Only " + std::to_string(count - 1) + " of the " + std::to_string(count) + " checks of the features passed";

	// What is logged at the level of errors, the shown ones aside, and what the director
	// says at the end.
	Lines failures;
	std::string verdict;

	SECTION("A check whose assert does not hold")
	{
		REQUIRE(FileSystem::WriteFileText(script, ReadText(script) + Dedent(R"py(


			def fail(self):
				assert False, "This copy of the feature project fails on purpose"


			MathCheck.check_vec2 = fail
		)py")));
		failures = { "The script MathCheck of the entity 'Math check' failed in on_create and stops:" };
		verdict = passed + "; 1 failed, as the log says above";
	}

	SECTION("A check that never finishes")
	{
		REQUIRE(FileSystem::WriteFileText(script, ReadText(script) + Dedent(R"py(


			def wait(self):
				pass


			MathCheck.finish = wait
		)py")));
		verdict = passed + "; still running: MathCheck";
	}

	const Ref<Project> project = LoadProject(projectFile);
	const ScopedActiveProject active(project);
	const ScopedAudioEngine audio;
	const ScopedScriptEngine scripts;
	const ScopedLogCapture log;

	Game game;
	REQUIRE(game.Start());
	const uint32_t frames = PlayToEnd(game);

	// The director gives the checks ten seconds, and then ends the game.
	REQUIRE(game.HasEnded());
	CHECK(game.GetExitCode() == 1);
	CHECK(frames > 10 * c_FramesPerSecond);
	CHECK(frames < 11 * c_FramesPerSecond);

	const Lines texts = log.GetClientTexts(LogLevel::Info);
	CHECK(Count(texts, "MathCheck passed") == 0);
	CHECK(Count(texts, "EntityCheck passed") == 1);
	CHECK(Count(texts, c_Success) == 0);

	// A check of the vectors that fails does so as it starts: nothing that starts before it
	// logs an error, and the checks after it, of the scene and of the log, log theirs after
	// its failure. The director says at the end how the others fared.
	const Lines errors = log.GetTexts(LogLevel::Error);
	REQUIRE(errors.size() == failures.size() + 4);
	for (size_t i = 0; i < failures.size(); i++)
	{
		CHECK_THAT(errors[i], StartsWith(failures[i]));
		CHECK_THAT(errors[i], ContainsSubstring("AssertionError: This copy of the feature project fails on purpose"));
	}
	CHECK_THAT(errors[failures.size()], StartsWith(std::string(c_MissingScene)));
	CHECK(errors[failures.size() + 1] == c_ShownError);
	CHECK_THAT(errors[failures.size() + 2], StartsWith(std::string(c_ShownFailure)));
	CHECK(errors[failures.size() + 3] == verdict);
}

TEST_CASE_METHOD(InputFixture, "The feature project shows the input that it is given", "[features][input]")
{
	const Ref<Project> project = LoadProject();
	const ScopedActiveProject active(project);
	const ScopedAudioEngine audio;
	const ScopedScriptEngine scripts;

	Game game;
	REQUIRE(game.Start());

	Lines lines = PlayFrameOfInput(game);
	REQUIRE(lines.size() == 5);
	CHECK(lines[0] == "Keys: - | down: - | up: -");
	CHECK(lines[1] == "Mouse: 0, 0 | moved: 0, 0 | scrolled: 0, 0");
	CHECK(lines[2] == "Buttons: - | down: - | up: -");
	CHECK(lines[3] == "Typed: -");
	CHECK(lines[4] == "Gamepad: -");

	// Keys and buttons go down, a text is typed, the mouse moves and scrolls, and a gamepad
	// is there. The first place of a mouse is no motion.
	Input::SetKeyHeld(Key::A, true);
	Input::SetKeyHeld(Key::Space, true);
	Input::SetMouseButtonHeld(Mouse::ButtonRight, true);
	Send<KeyTypedEvent>((uint32_t)'S');
	Send<KeyTypedEvent>(0xE9u);
	Send<MouseMovedEvent>(120.0f, 45.5f);
	Send<MouseScrolledEvent>(0.0f, -1.0f);
	GamepadState gamepad;
	gamepad.Connected = true;
	gamepad.Name = "Feature pad";
	gamepad.Buttons[Gamepad::ButtonA] = true;
	gamepad.Axes[Gamepad::AxisLeftX] = 1.0f;
	gamepad.Axes[Gamepad::AxisRightTrigger] = 1.0f;
	Input::SetGamepadState(0, gamepad);
	lines = PlayFrameOfInput(game);
	REQUIRE(lines.size() == 5);
	CHECK(lines[0] == "Keys: SPACE A | down: SPACE A | up: -");
	CHECK(lines[1] == "Mouse: 120, 45.5 | moved: 0, 0 | scrolled: 0, -1");
	CHECK(lines[2] == "Buttons: RIGHT | down: RIGHT | up: -");
	CHECK(lines[3] == "Typed: Sé");
	CHECK(lines[4] == "Gamepad: A | down: A | up: - | LEFT_X 1 RIGHT_TRIGGER 1 | Feature pad");

	// They are held, and the mouse moves on.
	Send<MouseMovedEvent>(100.0f, 50.0f);
	lines = PlayFrameOfInput(game);
	REQUIRE(lines.size() == 5);
	CHECK(lines[0] == "Keys: SPACE A | down: - | up: -");
	CHECK(lines[1] == "Mouse: 100, 50 | moved: -20, 4.5 | scrolled: 0, 0");
	CHECK(lines[2] == "Buttons: RIGHT | down: - | up: -");
	CHECK(lines[3] == "Typed: Sé");
	CHECK(lines[4] == "Gamepad: A | down: - | up: - | LEFT_X 1 RIGHT_TRIGGER 1 | Feature pad");

	// And they are let go: the sticks of the gamepad rest in the middle, and its triggers at
	// the end.
	Input::SetKeyHeld(Key::A, false);
	Input::SetMouseButtonHeld(Mouse::ButtonRight, false);
	Input::SetGamepadState(0, GamepadState{ .Connected = true });
	lines = PlayFrameOfInput(game);
	REQUIRE(lines.size() == 5);
	CHECK(lines[0] == "Keys: SPACE | down: - | up: A");
	CHECK(lines[1] == "Mouse: 100, 50 | moved: 0, 0 | scrolled: 0, 0");
	CHECK(lines[2] == "Buttons: - | down: - | up: RIGHT");
	CHECK(lines[4] == "Gamepad: - | down: - | up: A | - | -");
}

TEST_CASE("The scene of the feature project is drawn as its picture shows it", "[features][renderer]")
{
	GraphicsFixture fixture;
	const Ref<Project> project = LoadProject();
	const ScopedActiveProject active(project);
	const Ref<Scene> scene = SceneSerializer::Load("Scenes/Features.stscene");
	REQUIRE(scene);

	// The scene as it is saved, through its camera, the size of the window of the game.
	FramebufferSpecification specification;
	specification.Width = project->GetSpecification().WindowWidth;
	specification.Height = project->GetSpecification().WindowHeight;
	specification.DebugName = "Features";
	const Ref<Framebuffer> framebuffer = Framebuffer::Create(specification);
	REQUIRE(framebuffer);
	REQUIRE(SceneRenderer::Render(*scene, framebuffer));
	const Image actual = framebuffer->ReadPixels();
	REQUIRE(actual.IsValid());
	REQUIRE(actual.SavePNG(GetOutputDirectory() / "images" / "Features.png"));

	const Image expected = Image::Load(GetDataDirectory() / "Features.png");
	REQUIRE(expected.IsValid());
	REQUIRE(expected.GetWidth() == actual.GetWidth());
	REQUIRE(expected.GetHeight() == actual.GetHeight());

	// Vulkan leaves details to the device: how precisely textures are sampled and corners are
	// placed within pixels, and whether the slopes that smooth the edges of text are taken for
	// every pixel or for four at a time. Here and there a pixel differs by more than a
	// twentieth of the brightest color, alone or in lines one pixel wide: drawn with the least
	// precision that Vulkan allows, or with the slopes taken four pixels at a time, the scene
	// differs in a few hundred pixels, far fewer than the one in two hundred that the test
	// allows, and in no square of two pixels by two. Anything that is missing, moved by more
	// than a pixel or lit otherwise makes such squares: hundreds of them where the smallest
	// letters of the scene are missing.
	constexpr int tolerance = 12;
	const ImageComparison comparison = Image::Compare(actual, expected, tolerance);
	const uint64_t squares = CountDifferentSquares(actual, expected, tolerance);
	const uint64_t pixels = (uint64_t)actual.GetWidth() * actual.GetHeight();
	INFO(comparison.DifferentPixels << " of " << pixels << " pixels differ, by up to " << comparison.MaxDifference << ", and " << squares
		<< " squares of them. Look at images/Features.png in the output directory of the tests next to Strata-Tests/Data/Features.png, which it replaces when the scene was changed on purpose.");
	CHECK(squares == 0);
	CHECK(comparison.DifferentPixels <= pixels / 200);
}

TEST_CASE("The runtime plays the feature project, from its directory and exported", "[features][runtime]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Features-Runtime");

	const auto play = [&directory](const std::filesystem::path& executable, std::vector<std::string> arguments, const std::string& name)
	{
		const std::filesystem::path log = directory / (name + ".log");
		const Lines options = { "--headless", "--fixed-timestep", "0.015625", "--frames", std::to_string(c_MaxFrames), "--log", FileSystem::ToString(log) };
		arguments.insert(arguments.end(), options.begin(), options.end());
		const ProcessResult result = RunProcess(executable, arguments);
		REQUIRE(result.Started);
		INFO("The game wrote:\n" << result.Output);
		CHECK(result.ExitCode == 0);

		// A game that runs out of frames ends with success as well: the log says whether
		// this one came to its end.
		const std::string text = ReadText(log);
		CHECK_THAT(text, ContainsSubstring("[info] APP: " + std::string(c_Success)));
		for (const std::string& check : ReadChecks())
			CHECK_THAT(text, ContainsSubstring("[info] APP: " + check + " passed"));

		// Nothing else was logged at the level of warnings and above, but what the runtime
		// says about the machine.
		Lines warnings = ReadLogged(text, "warning");
		std::erase_if(warnings, IsAboutTheMachine);
		CheckShownMessages(warnings, ReadLogged(text, "error"), ReadLogged(text, "critical"));
	};

	SECTION("from its directory")
	{
		play(GetRuntimeExecutable(), { "--project", FileSystem::ToString(GetProjectFile()) }, "Project");
	}

	SECTION("exported")
	{
		const Ref<Project> project = LoadProject();
		const std::filesystem::path game = directory / "Game";
		REQUIRE(GameExporter::Export(*project, { game }));
		play(game / FileSystem::ToPath(GameExporter::GetExecutableName(project->GetSpecification().Name)), {}, "Exported");
	}
}

TEST_CASE("Agents open the feature project in the editor and play it", "[features][editor][automation]")
{
	const std::filesystem::path projectFile = CopyProject("Features-Editor");
	AutomationFixture fixture;

	Json arguments;
	arguments["project_file"] = FileSystem::ToString(projectFile);
	Json state;
	std::string readout;
	{
		// The editor opens the project and shows every entity of its scene, with the
		// properties of all its components, and has nothing to say against any of them.
		const ScopedWarningCounter warnings;
		state = fixture.CallForJson("open_project", arguments);
		CHECK(state.at("scene").at("path") == "Scenes/Features.stscene");
		CHECK(state.at("project").at("start_scene") == "Scenes/Features.stscene");

		const Json entities = fixture.CallForJson("list_entities", ParseJson(R"json({ "limit": 500 })json")).at("entities");
		CHECK(entities.size() == state.at("scene").at("entities"));
		for (const Json& entity : entities)
		{
			arguments = Json::object();
			arguments["id"] = entity.at("id");
			fixture.CallForJson("select_entity", arguments);
			fixture.CallForJson("run_frames");
			if (entity.at("name") == "Input readout")
				readout = entity.at("id").get<std::string>();
		}
		CHECK(warnings.GetWarningCount() == 0);
	}
	REQUIRE_FALSE(readout.empty());
	state = fixture.CallForJson("get_editor_state");
	CHECK(state.at("scene").at("unsaved_changes") == false);

	// The picture of the scene has the shape of the window of the game.
	const ToolResult picture = fixture.Call("render_scene");
	REQUIRE(picture.Images.size() == 1);
	const Image image = Image::Decode(picture.Images[0].Bytes, "render_scene");
	CHECK(image.GetWidth() == 960);
	CHECK(image.GetHeight() == 540);

	// The game hears the keys that the tools hold for it, and shows them.
	fixture.ExpectErrors(c_ShownErrors);
	CHECK(fixture.CallForJson("play_game").at("game").at("playing") == true);
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2, "keys": [ "LEFT", "X" ], "mouse_buttons": [ "MIDDLE" ], "text": "Hi" })json"));
	arguments = Json::object();
	arguments["ids"] = Json::array({ readout });
	arguments["game"] = true;
	const Json shown = fixture.CallForJson("get_entities", arguments).at("entities").at(0).at("components").at("Text").at("Text");
	const Lines lines = SplitLines(shown.get<std::string>());
	REQUIRE(lines.size() == 5);
	CHECK(lines[0] == "Keys: X LEFT | down: - | up: -");
	CHECK_THAT(lines[2], StartsWith("Buttons: MIDDLE | "));
	CHECK(lines[3] == "Typed: Hi");

	// It plays to its end, as it does on its own.
	arguments = Json::object();
	arguments["since"] = state.at("log").at("next");
	const Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 1000, "frame_time": 0.015625 })json"));
	CHECK(result.at("frames") < 1000);
	CHECK(result.at("game").at("playing") == false);
	CHECK(result.at("game").at("exit_code") == 0);
	const Json messages = fixture.CallForJson("get_log", arguments).at("messages");
	CHECK(std::any_of(messages.begin(), messages.end(), [](const Json& message) { return message.at("text") == std::string(c_Success); }));
}

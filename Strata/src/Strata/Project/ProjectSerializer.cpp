#include "stpch.h"
#include "Strata/Project/ProjectSerializer.h"

#include "Strata/Asset/AssetPath.h"
#include "Strata/Physics/PhysicsSettings.h"
#include "Strata/Project/Project.h"
#include "Strata/Renderer/Texture.h"

namespace Strata {

	Json ProjectSerializer::SerializeSpecification(const ProjectSpecification& specification)
	{
		Json window;
		window["Width"] = specification.WindowWidth;
		window["Height"] = specification.WindowHeight;
		window["Resizable"] = specification.Resizable;
		window["Fullscreen"] = specification.Fullscreen;
		window["VSync"] = specification.VSync;

		Json rendering;
		rendering["DefaultTextureFilter"] = JsonUtils::FromEnum(specification.DefaultTextureFilter, TextureFilterNames);

		const PhysicsSettings& settings = specification.Physics;
		Json physics;
		physics["Gravity"] = JsonUtils::FromVec2(settings.Gravity);
		physics["StepsPerSecond"] = settings.StepsPerSecond;
		physics["SubSteps"] = settings.SubSteps;
		physics["MaxStepsPerFrame"] = settings.MaxStepsPerFrame;

		Json json;
		json["Name"] = specification.Name;
		json["AssetDirectory"] = specification.AssetDirectory;
		json["StartScene"] = specification.StartScene;
		json["Window"] = std::move(window);
		json["Rendering"] = std::move(rendering);
		json["Physics"] = std::move(physics);
		return json;
	}

	bool ProjectSerializer::DeserializeSpecification(const Json& json, ProjectSpecification& specification)
	{
		// A project file is not allowed to send the engine reading elsewhere on the disk.
		const std::string assetDirectory = AssetPath::Normalize(JsonUtils::GetString(json, "AssetDirectory", specification.AssetDirectory));
		if (assetDirectory.empty())
			return false;
		specification.AssetDirectory = assetDirectory;

		// A game without a name keeps the one it has.
		const std::string name = JsonUtils::GetString(json, "Name", specification.Name);
		if (!name.empty())
			specification.Name = name;

		const std::string startScene = JsonUtils::GetString(json, "StartScene", specification.StartScene);
		if (startScene.empty() || !AssetPath::Normalize(startScene).empty())
			specification.StartScene = AssetPath::Normalize(startScene);
		else
			JsonUtils::WarnUnusable(json, "StartScene", "an asset path");

		if (const Json* window = JsonUtils::FindObject(json, "Window"))
		{
			specification.WindowWidth = (uint32_t)JsonUtils::GetInt(*window, "Width", (int)specification.WindowWidth, (int)Project::MinWindowSize, (int)Project::MaxWindowSize);
			specification.WindowHeight = (uint32_t)JsonUtils::GetInt(*window, "Height", (int)specification.WindowHeight, (int)Project::MinWindowSize, (int)Project::MaxWindowSize);
			specification.Resizable = JsonUtils::GetBool(*window, "Resizable", specification.Resizable);
			specification.Fullscreen = JsonUtils::GetBool(*window, "Fullscreen", specification.Fullscreen);
			specification.VSync = JsonUtils::GetBool(*window, "VSync", specification.VSync);
		}

		if (const Json* rendering = JsonUtils::FindObject(json, "Rendering"))
			specification.DefaultTextureFilter = JsonUtils::GetEnum(*rendering, "DefaultTextureFilter", TextureFilterNames, specification.DefaultTextureFilter);

		if (const Json* physics = JsonUtils::FindObject(json, "Physics"))
		{
			PhysicsSettings& settings = specification.Physics;
			settings.Gravity = JsonUtils::GetVec2(*physics, "Gravity", settings.Gravity);
			settings.StepsPerSecond = (uint32_t)JsonUtils::GetInt(*physics, "StepsPerSecond", (int)settings.StepsPerSecond, 1, (int)PhysicsSettings::StepsPerSecondLimit);
			settings.SubSteps = (uint32_t)JsonUtils::GetInt(*physics, "SubSteps", (int)settings.SubSteps, 1, (int)PhysicsSettings::SubStepsLimit);
			settings.MaxStepsPerFrame = (uint32_t)JsonUtils::GetInt(*physics, "MaxStepsPerFrame", (int)settings.MaxStepsPerFrame, 1, (int)PhysicsSettings::StepsPerFrameLimit);
		}
		return true;
	}

}

#include "Editor/ImportSettings.h"

#include "Editor/AssetFiles.h"
#include "Editor/ProjectFiles.h"
#include "Editor/UI.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetMetadata.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/Json.h>

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

namespace Strata {

	namespace {

		// The file of the import settings of the asset file at the asset path @p path, as the
		// disk spells it when it is there.
		std::filesystem::path GetMetadataFile(const std::filesystem::path& assetDirectory, const std::string& path)
		{
			const std::filesystem::path file = assetDirectory / FileSystem::ToPath(path);
			const std::string name = FileSystem::ToString(file.filename()) + std::string(AssetMetadata::Extension);
			std::error_code error;
			for (std::filesystem::directory_iterator it(file.parent_path(), error), end; !error && it != end; it.increment(error))
			{
				if (AssetPath::ToKey(FileSystem::ToString(it->path().filename())) == AssetPath::ToKey(name))
					return it->path();
			}
			return file.parent_path() / FileSystem::ToPath(name);
		}

		// Reads the settings in @p file as they are, an empty object when there is none.
		// Returns no value after logging an error when they cannot be read or changed.
		std::optional<Json> ReadSettingsFile(const std::filesystem::path& file, const std::string& path)
		{
			if (!FileSystem::IsFile(file))
				return Json::object();

			const std::optional<std::string> text = FileSystem::ReadFileText(file);
			Json settings;
			std::string error;
			if (!text || !JsonUtils::Parse(*text, settings, error) || !settings.is_object())
			{
				ST_ERROR("The import settings of '{0}' cannot be changed: '{1}' is not a JSON object that they could be read from", path, AssetMetadata::GetPath(path));
				return std::nullopt;
			}

			// Settings that the engine would not read are not overwritten either.
			if (!AssetMetadata::CheckVersion(settings, AssetMetadata::GetPath(path)))
				return std::nullopt;
			return settings;
		}

		// The settings of the texture file at @p path that @p settings, the members of its file
		// of settings, hold, changed as @p change says. What the change leaves alone is read as
		// TextureImporter reads it: values that cannot be used are left out after a warning.
		ImportSettings::Texture ReadTextureSettings(const Json& settings, std::string_view path, const ImportSettings::TextureChange& change)
		{
			const JsonContext context(AssetMetadata::GetPath(path));

			ImportSettings::Texture texture;
			if (change.Filter)
			{
				texture.Filter = *change.Filter;
			}
			else if (const Json* filter = JsonUtils::Find(settings, TextureImporter::FilterSetting))
			{
				texture.Filter = JsonUtils::ToEnum(*filter, TextureFilterNames);
				// Says what is wrong with a value that names no filter.
				if (!texture.Filter)
					JsonUtils::GetEnum(settings, TextureImporter::FilterSetting, TextureFilterNames, TextureFilter::Linear);
			}

			if (change.Wrap)
				texture.Wrap = *change.Wrap;
			else
				texture.Wrap = JsonUtils::GetEnum(settings, TextureImporter::WrapSetting, TextureWrapNames, TextureImporter::DefaultWrap);
			return texture;
		}

	}

	ImportSettings::Texture ImportSettings::ReadTexture(std::string_view path)
	{
		return ReadTextureSettings(AssetMetadata::Read(path), path, TextureChange());
	}

	bool ImportSettings::WriteTexture(std::string_view path, const Texture& settings)
	{
		TextureChange change;
		change.Filter = std::make_optional(settings.Filter);
		change.Wrap = settings.Wrap;
		return ChangeTexture(path, change).has_value();
	}

	std::optional<ImportSettings::Texture> ImportSettings::ChangeTexture(std::string_view path, const TextureChange& change)
	{
		const Ref<Project>& project = Project::GetActive();
		ST_VERIFY(project && !project->IsPacked(), "The import settings of '{0}' can only be changed in a project that is being made", path);

		const std::string canonical = ProjectFiles::GetCanonicalPath(path);
		if (canonical.empty() || ProjectFiles::IsFolder(canonical) || !UI::HasExtension(canonical, AssetFiles::TextureExtensions))
		{
			ST_ERROR("The import settings of '{0}' cannot be written: there is no texture file of that name in the assets", path);
			return std::nullopt;
		}

		const std::filesystem::path file = GetMetadataFile(project->GetAssetDirectory(), canonical);
		const std::optional<Json> previous = ReadSettingsFile(file, canonical);
		if (!previous)
			return std::nullopt;
		const Texture texture = ReadTextureSettings(*previous, canonical, change);

		// The version first, then what the editor knows, then the rest as it was.
		const std::string filterKey(TextureImporter::FilterSetting);
		const std::string wrapKey(TextureImporter::WrapSetting);
		Json settings = Json::object();
		settings["Version"] = AssetMetadata::Version;
		if (texture.Filter)
			settings[filterKey] = JsonUtils::FromEnum(*texture.Filter, TextureFilterNames);
		if (texture.Wrap != TextureImporter::DefaultWrap)
			settings[wrapKey] = JsonUtils::FromEnum(texture.Wrap, TextureWrapNames);
		for (const auto& [key, value] : previous->items())
		{
			if (key != "Version" && key != filterKey && key != wrapKey)
				settings[key] = value;
		}

		if (settings.size() == 1)
		{
			std::error_code error;
			FileSystem::RemoveEntry(file, error);
			if (error)
			{
				ST_ERROR("Could not delete the import settings '{0}': {1}", AssetMetadata::GetPath(canonical), error.message());
				return std::nullopt;
			}
		}
		else if (!FileSystem::WriteFileText(file, JsonUtils::ToString(settings)))
		{
			// The file system said why.
			return std::nullopt;
		}

		AssetManager::Refresh();
		ST_INFO("Changed the import settings of '{0}'", canonical);
		return texture;
	}

}

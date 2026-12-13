#include "stpch.h"
#include "Strata/Asset/AssetMetadata.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetPath.h"

namespace Strata {

	std::string AssetMetadata::GetPath(std::string_view assetPath)
	{
		return std::string(assetPath) + std::string(Extension);
	}

	bool AssetMetadata::IsMetadataPath(std::string_view path)
	{
		return path.size() > Extension.size() && AssetPath::GetExtension(path) == Extension;
	}

	std::string AssetMetadata::GetAssetPath(std::string_view metadataPath)
	{
		if (IsMetadataPath(metadataPath))
			metadataPath.remove_suffix(Extension.size());

		return std::string(metadataPath);
	}

	Json AssetMetadata::Read(std::string_view assetPath)
	{
		const Ref<AssetSource>& source = AssetManager::GetSource();
		const std::string path = GetPath(assetPath);
		if (!source || !source->Exists(path))
			return Json::object();

		const std::optional<std::string> text = source->ReadText(path);
		if (!text)
			return Json::object();

		Json settings;
		std::string error;
		if (!JsonUtils::Parse(*text, settings, error))
		{
			ST_CORE_ERROR("The import settings '{0}' cannot be parsed: {1}", path, error);
			return Json::object();
		}

		if (!settings.is_object())
		{
			ST_CORE_ERROR("The import settings '{0}' are not a JSON object", path);
			return Json::object();
		}

		if (!CheckVersion(settings, path))
			return Json::object();
		return settings;
	}

	bool AssetMetadata::CheckVersion(const Json& settings, std::string_view path)
	{
		int version = Version;
		{
			const JsonContext context(path);
			version = JsonUtils::GetInt(settings, "Version", Version);
		}
		if (version > Version)
		{
			ST_CORE_ERROR("The import settings '{0}' were written by a newer version of Strata: they have version {1}, this build reads up to version {2}", path, version, Version);
			return false;
		}
		if (version < 1)
		{
			ST_CORE_ERROR("The import settings '{0}' have version {1}, which no version of Strata has written", path, version);
			return false;
		}
		return true;
	}

}

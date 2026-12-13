#pragma once

#include "Strata/Utils/Json.h"

#include <string>
#include <string_view>

namespace Strata {

	/// Import settings: what the engine has to know about an asset file beyond its contents,
	/// such as how a texture is filtered.
	///
	/// They are a JSON object stored next to the file, in "Textures/Player.png.meta" for
	/// "Textures/Player.png", that starts with a "Version" member as every file of the engine
	/// does. A file without import settings is loaded with the defaults.
	class AssetMetadata
	{
	public:
		/// What is appended to the name of a file to name its import settings.
		static constexpr std::string_view Extension = ".meta";
		/// The version of import settings that this build writes and reads. Settings without
		/// a version are taken to have it.
		static constexpr int Version = 1;

		/// The path of the import settings of the asset @p assetPath.
		static std::string GetPath(std::string_view assetPath);
		/// Whether @p path names import settings rather than an asset.
		static bool IsMetadataPath(std::string_view path);
		/// The path of the asset whose import settings @p metadataPath names. A path that
		/// does not name import settings is returned as it is.
		static std::string GetAssetPath(std::string_view metadataPath);

		/// Reads the import settings of an asset from the asset source of AssetManager.
		/// Returns an empty object when the asset has none, and also, after logging an error,
		/// when they cannot be read, are not a JSON object or have a version this build does
		/// not know: settings of a newer build are refused rather than read wrongly.
		static Json Read(std::string_view assetPath);
		/// Whether this build reads the import settings @p settings, an object read from the
		/// file @p path. Returns false after logging an error that names the file when their
		/// version is newer than Version or below 1. A version that is no whole number counts
		/// as Version, after a warning.
		static bool CheckVersion(const Json& settings, std::string_view path);
	};

}

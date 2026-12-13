#pragma once

#include <Strata/Asset/TextureImporter.h>
#include <Strata/Renderer/Texture.h>

#include <optional>
#include <string_view>

namespace Strata {

	/// The import settings of the asset files of the project that is being made (see
	/// AssetMetadata), as the editor shows and changes them: in their own form for every kind
	/// of asset that has any.
	///
	/// Writing keeps the members of the settings that the editor does not know, and deletes
	/// the file of settings that hold nothing but defaults. AssetManager looks at the files
	/// again then (AssetManager::Refresh), so that the asset is loaded with the new settings
	/// on its next use. Writing while no project is active, or an exported one, is a mistake
	/// of the caller.
	class ImportSettings
	{
	public:
		/// How a texture is sampled (see TextureImporter).
		struct Texture
		{
			/// No value takes the default filter of the project.
			std::optional<TextureFilter> Filter;
			TextureWrap Wrap = TextureImporter::DefaultWrap;

			bool operator==(const Texture&) const = default;
		};

		/// A change of the settings of a texture: what has a value is changed, and the rest
		/// stays as the file of the settings has it, unless the file holds a value that cannot
		/// be used, which gives way to the default (see ChangeTexture).
		struct TextureChange
		{
			/// The filter to take, where one of no value takes the default of the project.
			std::optional<std::optional<TextureFilter>> Filter;
			std::optional<TextureWrap> Wrap;
		};

		/// The settings of the texture file at @p path, as TextureImporter reads them: values
		/// that cannot be used are left out after a warning.
		static Texture ReadTexture(std::string_view path);
		/// Writes the settings of the texture file at @p path. Returns false after logging an
		/// error when there is no such file in the assets or it is no texture (see
		/// AssetFiles::TextureExtensions), when its settings cannot be read or are of a version
		/// that the engine does not read (AssetMetadata::CheckVersion), which leaves them as
		/// they are, or when the file of the settings cannot be written.
		static bool WriteTexture(std::string_view path, const Texture& settings);
		/// Changes the settings of the texture file at @p path as @p change says and gives
		/// back the settings that it has then. What the change leaves alone is read from the
		/// disk, as ReadTexture reads it, so that settings that other programs wrote count.
		/// Fails as WriteTexture does, with no value.
		static std::optional<Texture> ChangeTexture(std::string_view path, const TextureChange& change);
	};

}

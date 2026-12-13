#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Buffer.h"
#include "Strata/Renderer/Texture.h"

#include <string>
#include <string_view>

namespace Strata {

	/// Turns image files into textures for AssetManager.
	///
	/// How a texture is sampled comes from its import settings (see AssetMetadata):
	/// "Filter" is "Nearest" or "Linear", "Wrap" is "Clamp" or "Repeat". A texture without a
	/// filter of its own gets the default one, which is a setting of the project.
	class TextureImporter
	{
	public:
		/// The members of the import settings of textures.
		static constexpr std::string_view FilterSetting = "Filter";
		static constexpr std::string_view WrapSetting = "Wrap";
		/// The wrap of textures whose import settings do not name one.
		static constexpr TextureWrap DefaultWrap = TextureWrap::Clamp;

		/// Sets the filter of textures whose import settings do not name one. Textures that
		/// are already loaded are loaded again on their next use.
		static void SetDefaultFilter(TextureFilter filter);
		/// The filter of textures whose import settings do not name one. Linear until it is set.
		static TextureFilter GetDefaultFilter();

		/// Creates a texture from the contents of an image file. Returns null and logs an
		/// error when the image cannot be decoded. Without a graphics device there are no
		/// textures: null is returned and nothing is logged, so that tools without one can
		/// work with scenes that name textures.
		static Ref<Texture2D> Import(const std::string& path, const Buffer& data);
	};

}

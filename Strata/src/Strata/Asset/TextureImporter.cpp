#include "stpch.h"
#include "Strata/Asset/TextureImporter.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetMetadata.h"
#include "Strata/Renderer/Image.h"
#include "Strata/Renderer/Renderer.h"

namespace Strata {

	namespace {

		TextureFilter s_DefaultFilter = TextureFilter::Linear;

	}

	void TextureImporter::SetDefaultFilter(TextureFilter filter)
	{
		if (s_DefaultFilter == filter)
			return;

		s_DefaultFilter = filter;
		AssetManager::Clear();
	}

	TextureFilter TextureImporter::GetDefaultFilter()
	{
		return s_DefaultFilter;
	}

	Ref<Texture2D> TextureImporter::Import(const std::string& path, const Buffer& data)
	{
		ST_PROFILE_FUNCTION();

		if (!Renderer::IsInitialized())
			return nullptr;

		const Image image = Image::Decode(data.AsSpan(), path);
		if (!image)
			return nullptr;

		TextureSpecification specification;
		specification.DebugName = path;

		const Json settings = AssetMetadata::Read(path);
		{
			const JsonContext context(AssetMetadata::GetPath(path));
			specification.Filter = JsonUtils::GetEnum(settings, FilterSetting, TextureFilterNames, s_DefaultFilter);
			specification.Wrap = JsonUtils::GetEnum(settings, WrapSetting, TextureWrapNames, DefaultWrap);
		}

		return Texture2D::Create(image, specification);
	}

}

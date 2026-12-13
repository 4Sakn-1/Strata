#include "stpch.h"
#include "Strata/Scene/Components.h"

namespace Strata {

	glm::vec2 SpriteRendererComponent::GetSize() const
	{
		if (!(PixelsPerUnit > 0.0f))
			return { 1.0f, 1.0f };

		const Ref<Texture2D>& texture = Texture.Get();
		if (!texture)
			return { 1.0f, 1.0f };

		const glm::vec2 textureSize = { (float)texture->GetWidth(), (float)texture->GetHeight() };
		return glm::abs(UVMax - UVMin) * textureSize / PixelsPerUnit;
	}

}

#include "stpch.h"
#include "Strata/Simulation/MaterialWorldPainter.h"

#include "Strata/Core/Assert.h"
#include "Strata/Renderer/PixelTexture.h"
#include "Strata/Simulation/MaterialWorld.h"

namespace Strata {

	MaterialWorldPainter::MaterialWorldPainter(MaterialWorld& world)
		: m_World(world)
	{
	}

	void MaterialWorldPainter::Paint(const Ref<PixelTexture>& texture, int32_t originX, int32_t originY)
	{
		ST_PROFILE_FUNCTION();

		m_PaintedTexels = 0;

		// A Paint that cannot paint leaves the changes of the world to the next one.
		constexpr int32_t maxOrigin = (int32_t)MaterialWorld::MaxSize;
		const bool originValid = originX >= -maxOrigin && originX <= maxOrigin && originY >= -maxOrigin && originY <= maxOrigin;
		ST_CORE_VERIFY(texture, "A material world is painted into a texture");
		ST_CORE_VERIFY(originValid, "A material world is painted from an origin within {0} cells of its first cell, not from ({1}, {2})", maxOrigin, originX, originY);
		if (!texture || !originValid)
			return;

		m_World.TakeChangedRegions(m_Regions);
		const CellRect window = { originX, originY, (int32_t)texture->GetWidth(), (int32_t)texture->GetHeight() };
		const CellRect shown = window.Intersect({ 0, 0, (int32_t)m_World.GetWidth(), (int32_t)m_World.GetHeight() });

		const bool everything = m_Texture.lock() != texture || originX != m_OriginX || originY != m_OriginY;
		m_Texture = texture;
		m_OriginX = originX;
		m_OriginY = originY;

		if (everything)
		{
			// Nothing of what the texture held before is left around the world.
			if (shown != window)
				texture->Fill(0);
			if (!shown.IsEmpty())
				PaintRegion(*texture, shown);
			return;
		}

		for (const CellRect& region : m_Regions)
		{
			const CellRect part = region.Intersect(shown);
			if (!part.IsEmpty())
				PaintRegion(*texture, part);
		}
	}

	void MaterialWorldPainter::PaintRegion(PixelTexture& texture, const CellRect& region)
	{
		const uint32_t x = (uint32_t)(region.X - m_OriginX);
		const uint32_t y = (uint32_t)(region.Y - m_OriginY);
		const size_t width = texture.GetWidth();
		uint32_t* pixels = texture.GetPixelsForWriting().data() + y * width + x;
		m_World.RenderRegion(region, pixels, (uint32_t)width);

		// The world draws with straight alpha, and the texture holds its pixels premultiplied.
		for (int32_t row = 0; row < region.Height; row++)
		{
			uint32_t* line = pixels + (size_t)row * width;
			for (int32_t column = 0; column < region.Width; column++)
			{
				const uint32_t pixel = line[column];
				if (pixel != 0 && (pixel >> 24) != 0xFF)
					line[column] = PixelTexture::Premultiply(pixel);
			}
		}

		texture.MarkChanged(x, y, (uint32_t)region.Width, (uint32_t)region.Height);
		m_PaintedTexels += (uint64_t)region.GetArea();
	}

}

#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Simulation/CellRect.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace Strata {

	class MaterialWorld;
	class PixelTexture;

	/// Draws a MaterialWorld into a PixelTexture, one texel a cell, and keeps the picture up to
	/// date for the price of what changed: the first Paint draws every cell that the texture
	/// shows, and those after it only the parts of the world that look different since the
	/// one before (MaterialWorld::TakeChangedRegions), which are then all that the texture
	/// uploads.
	///
	/// The texture shows the cells from an origin on, to the right and down, as many as it has
	/// texels. Texels beyond the edges of the world are transparent. Everything is drawn again
	/// when the texture or the origin is not that of the Paint before, and after Invalidate,
	/// which is for code that drew into the texture itself.
	///
	/// A painter takes the changed regions of its world, so a world has one painter, which
	/// does not outlive it. Like the texture, it belongs to the main thread.
	class MaterialWorldPainter
	{
	public:
		/// A painter for @p world, which has painted nothing yet.
		explicit MaterialWorldPainter(MaterialWorld& world);

		/// Draws the cells of the world from (@p originX, @p originY) on into @p texture: all
		/// that it shows the first time, and for another texture or origin than the last time,
		/// and otherwise the parts that changed since. Each part of the origin is from
		/// -MaterialWorld::MaxSize to MaterialWorld::MaxSize. Without a texture or with another
		/// origin, which are mistakes of the caller, nothing is drawn, and the next Paint draws
		/// what changed until then.
		void Paint(const Ref<PixelTexture>& texture, int32_t originX = 0, int32_t originY = 0);
		/// Has the next Paint draw everything again.
		void Invalidate() { m_Texture.reset(); }

		/// How many cells of the world the last Paint drew, one texel each: 0 when nothing that
		/// the texture shows changed, and when the texture shows no part of the world. The
		/// texels beyond the edges of the world that it made transparent are not counted.
		uint64_t GetPaintedTexels() const { return m_PaintedTexels; }
	private:
		void PaintRegion(PixelTexture& texture, const CellRect& region);
	private:
		MaterialWorld& m_World;
		// What the last Paint drew into, and from where.
		std::weak_ptr<PixelTexture> m_Texture;
		int32_t m_OriginX = 0;
		int32_t m_OriginY = 0;
		uint64_t m_PaintedTexels = 0;

		// Kept between paints so that they allocate nothing.
		std::vector<CellRect> m_Regions;
	};

}

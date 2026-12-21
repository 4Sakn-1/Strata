#include "stpch.h"
#include "Strata/Simulation/ChunkUpdater.h"

#include "Strata/Simulation/CellHash.h"

#include <algorithm>

namespace Strata {

	namespace {

		constexpr int32_t c_Size = MaterialChunk::Size;
		constexpr int32_t c_Center = 4;
		constexpr uint8_t c_StepFlags = MaterialCell::MovedFlag | MaterialCell::ParityFlag;

		// Chunks updated at the same time are a chunk apart, and each reaches MaxDispersion cells
		// into the chunks around it.
		static_assert(2 * (int32_t)MaterialTable::MaxDispersion < c_Size, "Chunks updated at the same time must not reach the same cells");

	}

	ChunkUpdater::ChunkUpdater(const MaterialRules& rules, const ChunkUpdateSetup& setup, ChunkUpdateResult& result)
		: m_Rules(rules), m_Setup(setup), m_Result(result), m_Chunks(setup.Chunks)
	{
		m_MinX = std::max(-c_Size, -setup.OriginX);
		m_MinY = std::max(-c_Size, -setup.OriginY);
		const int32_t endX = (int32_t)std::min<int64_t>(2 * c_Size, (int64_t)setup.WorldWidth - setup.OriginX);
		const int32_t endY = (int32_t)std::min<int64_t>(2 * c_Size, (int64_t)setup.WorldHeight - setup.OriginY);
		m_SpanX = (uint32_t)(endX - m_MinX);
		m_SpanY = (uint32_t)(endY - m_MinY);
		m_MovedFlags = MaterialCell::MovedFlag | ((setup.Step & 1) != 0 ? MaterialCell::ParityFlag : 0);
	}

	void ChunkUpdater::Run()
	{
		MaterialChunk& chunk = *m_Chunks[c_Center];
		const ChunkArea area = chunk.Current;
		if (area.IsEmpty())
			return;

		const int32_t width = area.GetWidth();
		m_Result.UpdatedCells = (uint32_t)(width * area.GetHeight());

		// From the bottom up, so that what falls falls once. A cell that moved this step is
		// marked with the moved flag and the parity of the step; one marked with the parity of
		// the last step moved then, and is cleared when it is reached.
		for (int32_t y = area.MaxY; y >= area.MinY; y--)
		{
			const int32_t worldY = m_Setup.OriginY + y;
			const uint32_t rowKey = CellHash::Row(m_Setup.StepKey, worldY);
			const bool rightward = ((m_Setup.Step + (uint64_t)worldY) & 1) == 0;
			const int32_t direction = rightward ? 1 : -1;
			MaterialCell* row = &chunk.Cells[(size_t)y << MaterialChunk::SizeShift];
			m_RowMinX = 2 * c_Size;
			m_RowMaxX = -2 * c_Size;
			m_RowMinY = y;
			m_RowMaxY = y;

			int32_t x = rightward ? area.MinX : area.MaxX;
			for (int32_t remaining = width; remaining > 0; remaining--, x += direction)
			{
				MaterialCell cell = row[x];
				if (!m_Rules.Moves(cell.Material))
					continue;
				if ((cell.Flags & MaterialCell::MovedFlag) != 0)
				{
					if ((cell.Flags & c_StepFlags) == m_MovedFlags)
						continue;
					cell.Flags = (uint8_t)(cell.Flags & ~c_StepFlags);
					row[x] = cell;
				}
				UpdateCell(row[x], x, y, cell, rowKey);
			}
			if (m_RowMinX <= m_RowMaxX)
				Mark(m_RowMinX, m_RowMinY, m_RowMaxX, m_RowMaxY);
		}
	}

	void ChunkUpdater::UpdateCell(MaterialCell& source, int32_t x, int32_t y, MaterialCell cell, uint32_t rowKey)
	{
		const MaterialId material = cell.Material;
		const int32_t fallY = m_Rules.Rises(material) ? y - 1 : y + 1;

		// The cells of the chunk lie within the world, so only the row can be outside of it.
		if (IsInside(x, fallY))
		{
			MaterialCell& target = At(x, fallY);
			if (m_Rules.Displaces(material, target.Material))
			{
				Move(source, target, x, x, fallY, cell);
				return;
			}
		}

		// Diagonally, not between two cells it cannot displace.
		const uint32_t random = CellHash::Cell(rowKey, m_Setup.OriginX + x);
		const int32_t firstSide = (random & 1) != 0 ? 1 : -1;
		for (const int32_t side : { firstSide, -firstSide })
		{
			const int32_t targetX = x + side;
			if (!IsInside(targetX, fallY) || !m_Rules.Displaces(material, At(targetX, y).Material))
				continue;
			MaterialCell& target = At(targetX, fallY);
			if (m_Rules.Displaces(material, target.Material))
			{
				Move(source, target, x, targetX, fallY, cell);
				return;
			}
		}

		// Sideways to the nearest place from which it can fall, along cells it can displace.
		const int32_t dispersion = (int32_t)m_Rules.GetDispersion(material);
		if (dispersion == 0)
			return;
		const int32_t firstFlow = (random & 2) != 0 ? 1 : -1;
		for (const int32_t side : { firstFlow, -firstFlow })
		{
			for (int32_t distance = 1; distance <= dispersion; distance++)
			{
				const int32_t targetX = x + side * distance;
				if (!CanEnter(material, targetX, y))
					break;
				if (CanEnter(material, targetX, fallY))
				{
					Move(source, At(targetX, y), x, targetX, y, cell);
					return;
				}
			}
		}
	}

	void ChunkUpdater::Move(MaterialCell& source, MaterialCell& target, int32_t x, int32_t targetX, int32_t targetY, MaterialCell cell)
	{
		MaterialCell displaced = target;

		cell.Flags = (uint8_t)((cell.Flags & ~c_StepFlags) | m_MovedFlags);
		if (displaced.Material != 0)
			displaced.Flags = (uint8_t)((displaced.Flags & ~c_StepFlags) | m_MovedFlags);
		target = cell;
		source = displaced;

		const int32_t neighbour = NeighbourOf(targetX, targetY);
		if (neighbour != c_Center && displaced.Material == 0)
		{
			m_Result.FilledChange[c_Center]--;
			m_Result.FilledChange[neighbour]++;
		}
		if (m_Rules.IsBlocking(cell.Material) != m_Rules.IsBlocking(displaced.Material))
			m_Result.BlockingChanged |= (1u << c_Center) | (1u << neighbour);

		m_RowMinX = std::min(m_RowMinX, std::min(x, targetX));
		m_RowMaxX = std::max(m_RowMaxX, std::max(x, targetX));
		m_RowMinY = std::min(m_RowMinY, targetY);
		m_RowMaxY = std::max(m_RowMaxY, targetY);
	}

	void ChunkUpdater::Mark(int32_t minX, int32_t minY, int32_t maxX, int32_t maxY)
	{
		Include(m_Result.Changed, minX, minY, maxX, maxY);
		const int32_t wake = m_Setup.WakeDistance;
		Include(m_Result.Next, minX - wake, minY - 1, maxX + wake, maxY + 1);
	}

	void ChunkUpdater::Include(std::array<ChunkArea, 9>& areas, int32_t minX, int32_t minY, int32_t maxX, int32_t maxY) const
	{
		minX = std::max(minX, m_MinX);
		minY = std::max(minY, m_MinY);
		maxX = std::min(maxX, m_MinX + (int32_t)m_SpanX - 1);
		maxY = std::min(maxY, m_MinY + (int32_t)m_SpanY - 1);
		if (minX > maxX || minY > maxY)
			return;

		if (minX >= 0 && minY >= 0 && maxX < c_Size && maxY < c_Size)
		{
			areas[c_Center].Include(minX, minY, maxX, maxY);
			return;
		}

		for (int32_t chunkY = (minY + c_Size) >> MaterialChunk::SizeShift; chunkY <= (maxY + c_Size) >> MaterialChunk::SizeShift; chunkY++)
		{
			const int32_t baseY = (chunkY - 1) * c_Size;
			for (int32_t chunkX = (minX + c_Size) >> MaterialChunk::SizeShift; chunkX <= (maxX + c_Size) >> MaterialChunk::SizeShift; chunkX++)
			{
				const int32_t baseX = (chunkX - 1) * c_Size;
				areas[chunkY * 3 + chunkX].Include(
					std::max(minX, baseX) - baseX, std::max(minY, baseY) - baseY,
					std::min(maxX, baseX + c_Size - 1) - baseX, std::min(maxY, baseY + c_Size - 1) - baseY);
			}
		}
	}

}

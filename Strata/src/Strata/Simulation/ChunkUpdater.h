#pragma once

#include "Strata/Simulation/MaterialChunk.h"
#include "Strata/Simulation/MaterialRules.h"

#include <array>
#include <cstdint>

namespace Strata {

	/// What the update of one chunk changed in it and the eight around it, which the world takes
	/// on once every chunk of the step has been updated. Chunks are numbered from the top left
	/// to the bottom right, the updated one in the middle as number 4.
	struct ChunkUpdateResult
	{
		/// The cells that may move in the next step, of every chunk.
		std::array<ChunkArea, 9> Next;
		/// The cells that look different, of every chunk.
		std::array<ChunkArea, 9> Changed;
		/// How many more cells of every chunk are filled.
		std::array<int32_t, 9> FilledChange{};
		/// A bit for every chunk whose blocking cells changed.
		uint32_t BlockingChanged = 0;
		/// How many cells the update looked at.
		uint32_t UpdatedCells = 0;
	};

	/// What the update of a chunk works with.
	struct ChunkUpdateSetup
	{
		/// The chunk and the eight around it, numbered as in ChunkUpdateResult. Those outside of
		/// the world are null, and so are those that the update cannot reach.
		std::array<MaterialChunk*, 9> Chunks{};
		/// Where the chunk begins in the world, in cells.
		int32_t OriginX = 0;
		int32_t OriginY = 0;
		uint32_t WorldWidth = 0;
		uint32_t WorldHeight = 0;
		/// How far around a changed cell other cells may move as a result, sideways.
		int32_t WakeDistance = 1;
		/// The number of the step and its random key.
		uint64_t Step = 0;
		uint32_t StepKey = 0;
	};

	/// Moves the cells of one chunk by one step: the cells of its current area, rows from the
	/// bottom up, every row in the direction that the step and the row choose, every cell at
	/// most once a step. Powders fall, or slide down diagonally; liquids also flow sideways to
	/// a place from which they can fall, within their dispersion; gases do the same upwards.
	/// Cells move into empty cells, or trade places with the cells they displace (see
	/// MaterialRules::Displaces), and never diagonally between two cells that they cannot
	/// displace. The edges of the world are walls.
	///
	/// A cell moves at most MaterialTable::MaxDispersion cells sideways and one up or down, so
	/// the update reads and writes cells of the neighbours within that distance of the chunk
	/// alone. Chunks that are further apart can be updated at the same time.
	class ChunkUpdater
	{
	public:
		ChunkUpdater(const MaterialRules& rules, const ChunkUpdateSetup& setup, ChunkUpdateResult& result);

		void Run();
	private:
		void UpdateCell(MaterialCell& source, int32_t x, int32_t y, MaterialCell cell, uint32_t rowKey);
		void Move(MaterialCell& source, MaterialCell& target, int32_t x, int32_t targetX, int32_t targetY, MaterialCell cell);
		void Mark(int32_t minX, int32_t minY, int32_t maxX, int32_t maxY);
		void Include(std::array<ChunkArea, 9>& areas, int32_t minX, int32_t minY, int32_t maxX, int32_t maxY) const;

		static int32_t NeighbourOf(int32_t x, int32_t y) { return ((y + MaterialChunk::Size) >> MaterialChunk::SizeShift) * 3 + ((x + MaterialChunk::Size) >> MaterialChunk::SizeShift); }

		// The cell at (x, y) from the top left of the chunk, which lies within the reach of the
		// update and within the world.
		MaterialCell& At(int32_t x, int32_t y) const
		{
			MaterialChunk* chunk = m_Chunks[NeighbourOf(x, y)];
			return chunk->Cells[((y & (MaterialChunk::Size - 1)) << MaterialChunk::SizeShift) | (x & (MaterialChunk::Size - 1))];
		}

		bool IsInside(int32_t x, int32_t y) const { return (uint32_t)(x - m_MinX) < m_SpanX && (uint32_t)(y - m_MinY) < m_SpanY; }

		bool CanEnter(MaterialId mover, int32_t x, int32_t y) const { return IsInside(x, y) && m_Rules.Displaces(mover, At(x, y).Material); }
	private:
		const MaterialRules& m_Rules;
		const ChunkUpdateSetup& m_Setup;
		ChunkUpdateResult& m_Result;
		std::array<MaterialChunk*, 9> m_Chunks;
		// The cells of the neighbourhood within the world, from the top left of the chunk.
		int32_t m_MinX = 0;
		int32_t m_MinY = 0;
		uint32_t m_SpanX = 0;
		uint32_t m_SpanY = 0;
		uint8_t m_MovedFlags = 0;
		// What the moves of the row being updated reached, which is marked once the row is done.
		int32_t m_RowMinX = 0;
		int32_t m_RowMinY = 0;
		int32_t m_RowMaxX = 0;
		int32_t m_RowMaxY = 0;
	};

}

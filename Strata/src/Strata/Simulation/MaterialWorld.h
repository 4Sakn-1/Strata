#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Simulation/CellRect.h"
#include "Strata/Simulation/MaterialCell.h"
#include "Strata/Simulation/MaterialChunk.h"
#include "Strata/Simulation/MaterialRules.h"
#include "Strata/Simulation/MaterialTable.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace Strata {

	struct ChunkUpdateResult;
	class WorkerPool;

	/// How a MaterialWorld is made.
	struct MaterialWorldSpecification
	{
		/// How many cells wide and high the world is, each from 1 to MaterialWorld::MaxSize.
		uint32_t Width = 256;
		uint32_t Height = 256;
		/// Where the randomness of the world comes from: worlds with the same seed that are
		/// given the same changes look the same after the same steps.
		uint64_t Seed = 0;
		/// How many threads simulate the steps, the one that calls Step included: 0 and 1
		/// simulate them on the calling thread. At most MaterialWorld::MaxThreads.
		uint32_t ThreadCount = 1;
	};

	/// Where a ray met a blocking cell; see MaterialWorld::RayCast.
	struct MaterialRayHit
	{
		/// The cell that was hit.
		glm::ivec2 Cell = { 0, 0 };
		/// Where the ray entered it, in cells.
		glm::vec2 Point = { 0.0f, 0.0f };
		/// The direction straight out of the side of the cell that the ray entered through:
		/// (0, -1) for the top side, as rows count down. Zero when the ray began in the cell.
		glm::vec2 Normal = { 0.0f, 0.0f };
		/// How far the ray went before it entered the cell, in cells.
		float Distance = 0.0f;
	};

	/// What the last step of a MaterialWorld did, for overlays that show it.
	struct MaterialWorldStatistics
	{
		/// How many steps have been simulated.
		uint64_t StepCount = 0;
		/// How many cells the last step looked at: those around the cells that changed. 0 in
		/// a world in which nothing moves.
		uint32_t SimulatedCells = 0;
		/// How many chunks had cells to look at in the last step.
		uint32_t ActiveChunks = 0;
		/// How many chunks hold cells after the last step.
		uint32_t AllocatedChunks = 0;
		/// How long the last step took, in milliseconds.
		float StepMilliseconds = 0.0f;
	};

	/// A world of material cells seen from the side, in which sand falls and piles up, water
	/// flows and levels out, gas rises, and rock stays where it is until it is broken: a
	/// falling-sand simulation.
	///
	/// Cells are named by their column x, from 0 at the left, and their row y, from 0 at the top
	/// down: the order in which images store their pixels, so that RenderRegion writes rows of
	/// textures as they are. The edges of the world are walls. What a cell is made of and
	/// how it behaves comes from the MaterialTable the world is made with.
	///
	/// The world is stored in square chunks of MaterialChunk::Size cells, which are allocated
	/// when something is written into them and freed once they are empty again: empty parts of
	/// the world take no memory and no time. Every step only looks at the cells around those
	/// that changed in the last step, or were written since; parts in which nothing moves cost
	/// nothing. Steps can be simulated by several threads (see SetThreadCount), in four passes
	/// over chunks that are a chunk apart, which cannot reach the same cells. The outcome does
	/// not depend on the number of threads: all randomness comes from the seed, the number of
	/// the step and the position of a cell.
	///
	/// A world belongs to the thread that made it. Its functions are not called while another
	/// of them runs; steps use their threads within Step alone.
	class MaterialWorld
	{
	public:
		/// The widest and highest a world can be, in cells.
		static constexpr uint32_t MaxSize = 32768;
		/// The most threads a world simulates with.
		static constexpr uint32_t MaxThreads = 64;

		/// How many threads suit the processor of this machine for the steps of a world: as
		/// many as it runs at once, from 1 to 8.
		static uint32_t GetRecommendedThreadCount();

		/// Makes a world of empty cells with the materials of @p materials, which it keeps a copy
		/// of. A size of 0 or above MaxSize, or more threads than MaxThreads, is a mistake of the
		/// caller.
		static Scope<MaterialWorld> Create(const MaterialWorldSpecification& specification, const MaterialTable& materials);
		~MaterialWorld();

		MaterialWorld(const MaterialWorld&) = delete;
		MaterialWorld& operator=(const MaterialWorld&) = delete;

		uint32_t GetWidth() const { return m_Width; }
		uint32_t GetHeight() const { return m_Height; }
		uint64_t GetSeed() const { return m_Seed; }
		const MaterialTable& GetMaterials() const { return m_Materials; }

		/// How many threads simulate the steps, the calling one included.
		uint32_t GetThreadCount() const { return m_ThreadCount; }
		/// Has @p threadCount threads simulate the steps from now on, as
		/// MaterialWorldSpecification::ThreadCount says. The threads start with the first step
		/// that has work enough for them.
		void SetThreadCount(uint32_t threadCount);

		/// The cell at (@p x, @p y); an empty one outside of the world.
		MaterialCell GetCell(int32_t x, int32_t y) const;
		/// The material of the cell at (@p x, @p y); 0 outside of the world.
		MaterialId GetMaterial(int32_t x, int32_t y) const { return GetCell(x, y).Material; }

		/// Makes the cell at (@p x, @p y) a new cell of material @p material, 0 to empty it. The
		/// material has to be in the table. Cells outside of the world are left alone.
		void SetCell(int32_t x, int32_t y, MaterialId material);
		/// Makes every cell of @p rect within the world a new cell of @p material.
		void FillRect(const CellRect& rect, MaterialId material);
		/// Makes every cell within the world whose distance from (@p centerX, @p centerY) is at
		/// most @p radius cells a new cell of @p material: a single cell for a radius of 0. The
		/// radius is from 0 to MaxSize.
		void FillCircle(int32_t centerX, int32_t centerY, int32_t radius, MaterialId material);

		/// Copies the materials of the cells of @p region, which has to lie within the world and
		/// hold cells, into @p materials: one byte a cell, row by row from the top, @p stride
		/// bytes from the start of one row to the start of the next.
		void ReadMaterials(const CellRect& region, MaterialId* materials, uint32_t stride) const;
		/// Makes every cell of @p region, which has to lie within the world and hold cells, a
		/// new cell of the material that @p materials names for it, laid out as ReadMaterials
		/// writes them. Every one of them has to be in the table: nothing is written when one
		/// is not.
		void WriteMaterials(const CellRect& region, const MaterialId* materials, uint32_t stride);

		/// Wears down the breakable solids within @p radius cells of (@p centerX, @p centerY), as
		/// for FillCircle, by @p amount each. A cell whose health runs out turns into what its
		/// material breaks into, in the same shade. Other cells are left alone. Returns how many
		/// cells broke.
		uint32_t Damage(int32_t centerX, int32_t centerY, int32_t radius, uint32_t amount);
		/// Wears down the breakable solids of @p rect within the world by @p amount each, as
		/// Damage does those of a circle: a block of cells that breaks as one. Returns how many
		/// cells broke.
		uint32_t DamageRect(const CellRect& rect, uint32_t amount);

		/// Moves every cell that can move by one step.
		void Step();

		/// Whether the cell at (@p x, @p y) blocks characters and rays: a solid or a powder,
		/// moving or not. Liquids, gases and empty cells do not, and neither do cells outside of
		/// the world.
		bool IsBlocking(int32_t x, int32_t y) const;
		/// How many cells of @p rect within the world are of the kinds whose bits
		/// (MaterialKindBit) are set in @p kinds.
		uint64_t CountInRect(const CellRect& rect, uint32_t kinds) const;
		/// Whether any cell of @p rect is blocking, as for IsBlocking.
		bool AnyBlockingInRect(const CellRect& rect) const;
		/// The first blocking cell on the way from @p from to @p to, both in cells, where the
		/// cell (x, y) covers the points from (x, y) up to, but not including, (x + 1, y + 1).
		/// The right and bottom edges of the world are thus outside of it: a ray that starts on
		/// one enters the cells along it through their sides there only when it goes inwards.
		/// Nothing when there is no such cell. The points have to be finite.
		std::optional<MaterialRayHit> RayCast(const glm::vec2& from, const glm::vec2& to) const;
		/// Replaces the contents of @p rects with rectangles that together cover exactly the
		/// blocking cells of @p region within the world, without overlapping: few of them,
		/// merged within every chunk, for colliders. The rectangles of a chunk are made again
		/// only when its blocking cells changed since they were made last.
		void GetCollisionRects(const CellRect& region, std::vector<CellRect>& rects);

		/// Draws the cells of @p region, which has to lie within the world and hold cells, into
		/// @p rgba: one pixel of four bytes, red, green, blue and alpha with straight alpha, a
		/// cell, row by row from the top, @p strideInPixels pixels from the start of one row to
		/// the start of the next. Empty cells are transparent black.
		void RenderRegion(const CellRect& region, uint32_t* rgba, uint32_t strideInPixels) const;
		/// Replaces the contents of @p regions with the parts of the world that look different
		/// since the last call, at most one rectangle a chunk, and forgets them. Empty when
		/// nothing changed. A world that was just made has no regions: it is all empty.
		void TakeChangedRegions(std::vector<CellRect>& regions);

		/// What the last step did.
		const MaterialWorldStatistics& GetStatistics() const { return m_Statistics; }
		/// How many chunks hold cells now.
		uint32_t GetAllocatedChunkCount() const { return m_AllocatedChunks; }
	private:
		MaterialWorld(const MaterialWorldSpecification& specification, const MaterialTable& materials);

		struct StepPass;

		uint32_t GetSlot(int32_t chunkX, int32_t chunkY) const { return (uint32_t)chunkY * m_ChunksX + (uint32_t)chunkX; }
		MaterialChunk* GetChunk(int32_t x, int32_t y) const;
		MaterialChunk& AllocateChunk(uint32_t slot);
		void ReleaseChunk(uint32_t slot);

		void WriteSpan(int32_t y, int32_t minX, int32_t maxX, MaterialId material);
		// Wears down the breakable solids of row y from minX to maxX, which lie within the
		// world, and gives back how many broke.
		uint32_t DamageSpan(int32_t y, int32_t minX, int32_t maxX, uint32_t amount);
		// Lets the cells around those from (minX, minY) to (maxX, maxY) move in the next step.
		void Wake(int32_t minX, int32_t minY, int32_t maxX, int32_t maxY);
		void WakeChunk(uint32_t slot, const ChunkArea& area);
		void MarkChanged(uint32_t slot, const ChunkArea& area);
		// Takes on what the cells of a row of a chunk from minX to maxX did, after a write.
		void FinishWrite(uint32_t slot, int32_t localY, int32_t minX, int32_t maxX, bool blockingChanged);

		void PrepareStep();
		void FinishStep();
		static void UpdateChunk(void* context, uint32_t index);

		void RebuildCollisionRects(MaterialChunk& chunk, uint32_t slot);
	private:
		uint32_t m_Width = 0;
		uint32_t m_Height = 0;
		uint64_t m_Seed = 0;
		uint32_t m_SeedKey = 0;
		uint32_t m_ShadeKey = 0;
		MaterialTable m_Materials;
		MaterialRules m_Rules;
		// How far around a changed cell other cells may move as a result, and how far cells
		// move in a step: as far sideways as the farthest flow, one cell up and down.
		int32_t m_WakeDistance = 1;

		int32_t m_ChunksX = 0;
		int32_t m_ChunksY = 0;
		std::vector<Scope<MaterialChunk>> m_Chunks;
		std::vector<Scope<MaterialChunk>> m_FreeChunks;
		uint32_t m_AllocatedChunks = 0;

		// The chunks with cells for the next step, and the parts of every chunk that look
		// different since TakeChangedRegions, which outlive the chunks.
		std::vector<uint32_t> m_WakingSlots;
		std::vector<uint32_t> m_ChangedSlots;
		std::vector<ChunkArea> m_Changed;

		// What a step works with, kept from step to step so that steps allocate nothing.
		uint64_t m_StepCount = 0;
		std::vector<uint32_t> m_ActiveSlots;
		std::array<std::vector<uint32_t>, 4> m_PassJobs;
		std::vector<ChunkUpdateResult> m_Results;
		std::vector<uint32_t> m_EmptyCandidates;

		uint32_t m_ThreadCount = 1;
		Scope<WorkerPool> m_Workers;
		MaterialWorldStatistics m_Statistics;
	};

}

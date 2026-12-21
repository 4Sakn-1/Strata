#include "stpch.h"
#include "Strata/Simulation/MaterialWorld.h"

#include "Strata/Core/Assert.h"
#include "Strata/Core/Timer.h"
#include "Strata/Core/WorkerPool.h"
#include "Strata/Simulation/CellHash.h"
#include "Strata/Simulation/ChunkUpdater.h"
#include "Strata/Simulation/GreedyRectangles.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

namespace Strata {

	static_assert(MaterialWorld::MaxThreads <= WorkerPool::MaxThreads);
	static_assert(MaterialWorld::MaxSize % MaterialChunk::Size == 0);

	namespace {

		constexpr int32_t c_ChunkSize = MaterialChunk::Size;
		constexpr int32_t c_ChunkShift = MaterialChunk::SizeShift;
		constexpr int32_t c_ChunkMask = MaterialChunk::Size - 1;
		// How many freed chunks are kept for the next ones to be allocated, so that cells that
		// move to and fro across the edge of a chunk do not allocate memory every step.
		constexpr size_t c_KeptFreeChunks = 64;
		// Mixed into the seed for the shades of cells, which then differ from the randomness
		// of the steps.
		constexpr uint64_t c_ShadeSalt = 0x5bd1e9955bd1e995ull;
		// The most threads that are recommended whatever the processor has: a pass of a step
		// shares out a quarter of the chunks in which cells move, and the worlds of games
		// seldom have more of those than this many threads take at once.
		constexpr uint32_t c_MostRecommendedThreads = 8;

		// The largest integer whose square is at most @p value.
		int64_t IntegerSquareRoot(int64_t value)
		{
			int64_t root = (int64_t)std::sqrt((double)value);
			while (root * root > value)
				root--;
			while ((root + 1) * (root + 1) <= value)
				root++;
			return root;
		}

		ChunkArea MakeArea(int32_t minX, int32_t minY, int32_t maxX, int32_t maxY)
		{
			return { (int16_t)minX, (int16_t)minY, (int16_t)maxX, (int16_t)maxY };
		}

	}

	struct MaterialWorld::StepPass
	{
		MaterialWorld* World = nullptr;
		uint32_t Pass = 0;
		uint32_t StepKey = 0;
	};

	uint32_t MaterialWorld::GetRecommendedThreadCount()
	{
		// A machine that does not say how many threads it runs has one.
		return std::clamp(std::thread::hardware_concurrency(), 1u, c_MostRecommendedThreads);
	}

	Scope<MaterialWorld> MaterialWorld::Create(const MaterialWorldSpecification& specification, const MaterialTable& materials)
	{
		MaterialWorldSpecification checked = specification;
		const bool sizeValid = specification.Width >= 1 && specification.Width <= MaxSize && specification.Height >= 1 && specification.Height <= MaxSize;
		ST_CORE_VERIFY(sizeValid, "A material world is from 1 to {0} cells wide and high, not {1} by {2}", MaxSize, specification.Width, specification.Height);
		checked.Width = std::clamp(specification.Width, 1u, MaxSize);
		checked.Height = std::clamp(specification.Height, 1u, MaxSize);
		ST_CORE_VERIFY(specification.ThreadCount <= MaxThreads, "A material world simulates with at most {0} threads, not {1}", MaxThreads, specification.ThreadCount);
		checked.ThreadCount = std::min(specification.ThreadCount, MaxThreads);
		return Scope<MaterialWorld>(new MaterialWorld(checked, materials));
	}

	MaterialWorld::MaterialWorld(const MaterialWorldSpecification& specification, const MaterialTable& materials)
		: m_Width(specification.Width), m_Height(specification.Height), m_Seed(specification.Seed), m_Materials(materials), m_Rules(materials)
	{
		m_SeedKey = CellHash::Key(m_Seed);
		m_ShadeKey = CellHash::Key(m_Seed ^ c_ShadeSalt);
		m_WakeDistance = std::max<int32_t>(1, (int32_t)m_Rules.GetMaxDispersion());

		m_ChunksX = (int32_t)((m_Width + c_ChunkMask) >> c_ChunkShift);
		m_ChunksY = (int32_t)((m_Height + c_ChunkMask) >> c_ChunkShift);
		const size_t chunkCount = (size_t)m_ChunksX * (size_t)m_ChunksY;
		m_Chunks.resize(chunkCount);
		m_Changed.resize(chunkCount);

		SetThreadCount(specification.ThreadCount);
	}

	MaterialWorld::~MaterialWorld() = default;

	void MaterialWorld::SetThreadCount(uint32_t threadCount)
	{
		ST_CORE_VERIFY(threadCount <= MaxThreads, "A material world simulates with at most {0} threads, not {1}", MaxThreads, threadCount);
		const uint32_t count = std::clamp(threadCount, 1u, MaxThreads);
		if (count == m_ThreadCount)
			return;
		m_ThreadCount = count;
		m_Workers = count > 1 ? CreateScope<WorkerPool>(count) : nullptr;
	}

	MaterialCell MaterialWorld::GetCell(int32_t x, int32_t y) const
	{
		if ((uint32_t)x >= m_Width || (uint32_t)y >= m_Height)
			return {};
		const MaterialChunk* chunk = GetChunk(x, y);
		return chunk ? chunk->Cells[((y & c_ChunkMask) << c_ChunkShift) | (x & c_ChunkMask)] : MaterialCell{};
	}

	void MaterialWorld::SetCell(int32_t x, int32_t y, MaterialId material)
	{
		ST_CORE_VERIFY(m_Materials.Contains(material), "There is no material {0} in a table of {1}", (uint32_t)material, m_Materials.GetCount());
		if (!m_Materials.Contains(material) || (uint32_t)x >= m_Width || (uint32_t)y >= m_Height)
			return;
		WriteSpan(y, x, x, material);
	}

	void MaterialWorld::FillRect(const CellRect& rect, MaterialId material)
	{
		ST_CORE_VERIFY(m_Materials.Contains(material), "There is no material {0} in a table of {1}", (uint32_t)material, m_Materials.GetCount());
		const CellRect area = rect.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height });
		if (!m_Materials.Contains(material) || area.IsEmpty())
			return;
		for (int32_t y = area.Y; y < area.Y + area.Height; y++)
			WriteSpan(y, area.X, area.X + area.Width - 1, material);
	}

	void MaterialWorld::FillCircle(int32_t centerX, int32_t centerY, int32_t radius, MaterialId material)
	{
		ST_CORE_VERIFY(m_Materials.Contains(material), "There is no material {0} in a table of {1}", (uint32_t)material, m_Materials.GetCount());
		ST_CORE_VERIFY(radius >= 0 && (uint32_t)radius <= MaxSize, "A circle of cells has a radius from 0 to {0}, not {1}", MaxSize, radius);
		if (!m_Materials.Contains(material) || radius < 0 || (uint32_t)radius > MaxSize)
			return;

		const int64_t radiusSquared = (int64_t)radius * radius;
		const int64_t top = std::max<int64_t>((int64_t)centerY - radius, 0);
		const int64_t bottom = std::min<int64_t>((int64_t)centerY + radius, (int64_t)m_Height - 1);
		for (int64_t y = top; y <= bottom; y++)
		{
			const int64_t offset = y - centerY;
			const int64_t half = IntegerSquareRoot(radiusSquared - offset * offset);
			const int64_t left = std::max<int64_t>((int64_t)centerX - half, 0);
			const int64_t right = std::min<int64_t>((int64_t)centerX + half, (int64_t)m_Width - 1);
			if (left <= right)
				WriteSpan((int32_t)y, (int32_t)left, (int32_t)right, material);
		}
	}

	void MaterialWorld::ReadMaterials(const CellRect& region, MaterialId* materials, uint32_t stride) const
	{
		const bool inside = !region.IsEmpty() && region.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height }) == region;
		ST_CORE_VERIFY(inside, "Only cells of the world are read: ({0}, {1}) with a size of {2} by {3} is not within {4} by {5}", region.X, region.Y, region.Width, region.Height, m_Width, m_Height);
		ST_CORE_VERIFY(materials != nullptr, "Materials are read into bytes");
		ST_CORE_VERIFY(stride >= (uint32_t)std::max(region.Width, 0), "Rows of {0} bytes do not hold {1} cells", stride, region.Width);
		if (!inside || materials == nullptr || stride < (uint32_t)region.Width)
			return;

		const int32_t right = region.X + region.Width - 1;
		for (int32_t row = 0; row < region.Height; row++)
		{
			const int32_t y = region.Y + row;
			MaterialId* line = materials + (size_t)row * stride;
			for (int32_t chunkX = region.X >> c_ChunkShift; chunkX <= right >> c_ChunkShift; chunkX++)
			{
				const int32_t baseX = chunkX << c_ChunkShift;
				const int32_t fromX = std::max(region.X, baseX);
				const int32_t toX = std::min(right, baseX + c_ChunkMask);
				MaterialId* out = line + (fromX - region.X);
				const MaterialChunk* chunk = m_Chunks[GetSlot(chunkX, y >> c_ChunkShift)].get();
				if (!chunk)
				{
					std::memset(out, 0, (size_t)(toX - fromX + 1));
					continue;
				}
				const MaterialCell* cells = &chunk->Cells[((size_t)(y & c_ChunkMask) << c_ChunkShift) + (size_t)(fromX - baseX)];
				for (int32_t x = 0; x <= toX - fromX; x++)
					out[x] = cells[x].Material;
			}
		}
	}

	void MaterialWorld::WriteMaterials(const CellRect& region, const MaterialId* materials, uint32_t stride)
	{
		const bool inside = !region.IsEmpty() && region.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height }) == region;
		ST_CORE_VERIFY(inside, "Only cells of the world are written: ({0}, {1}) with a size of {2} by {3} is not within {4} by {5}", region.X, region.Y, region.Width, region.Height, m_Width, m_Height);
		ST_CORE_VERIFY(materials != nullptr, "Materials are written from bytes");
		ST_CORE_VERIFY(stride >= (uint32_t)std::max(region.Width, 0), "Rows of {0} bytes do not hold {1} cells", stride, region.Width);
		if (!inside || materials == nullptr || stride < (uint32_t)region.Width)
			return;

		// Nothing is written unless everything can be.
		const uint32_t count = m_Materials.GetCount();
		for (int32_t row = 0; row < region.Height && count < MaterialTable::MaxMaterials; row++)
		{
			const MaterialId* line = materials + (size_t)row * stride;
			const MaterialId* unknown = std::find_if(line, line + region.Width, [count](MaterialId material) { return material >= count; });
			ST_CORE_VERIFY(unknown == line + region.Width, "There is no material {0} in a table of {1}", (uint32_t)*unknown, count);
			if (unknown != line + region.Width)
				return;
		}

		// Runs of one material are written as FillRect writes its rows.
		for (int32_t row = 0; row < region.Height; row++)
		{
			const MaterialId* line = materials + (size_t)row * stride;
			int32_t start = 0;
			for (int32_t x = 1; x <= region.Width; x++)
			{
				if (x < region.Width && line[x] == line[start])
					continue;
				WriteSpan(region.Y + row, region.X + start, region.X + x - 1, line[start]);
				start = x;
			}
		}
	}

	uint32_t MaterialWorld::Damage(int32_t centerX, int32_t centerY, int32_t radius, uint32_t amount)
	{
		ST_CORE_VERIFY(radius >= 0 && (uint32_t)radius <= MaxSize, "Damage reaches from 0 to {0} cells, not {1}", MaxSize, radius);
		if (radius < 0 || (uint32_t)radius > MaxSize || amount == 0)
			return 0;

		uint32_t broken = 0;
		const int64_t radiusSquared = (int64_t)radius * radius;
		const int64_t top = std::max<int64_t>((int64_t)centerY - radius, 0);
		const int64_t bottom = std::min<int64_t>((int64_t)centerY + radius, (int64_t)m_Height - 1);
		for (int64_t row = top; row <= bottom; row++)
		{
			const int64_t offset = row - centerY;
			const int64_t half = IntegerSquareRoot(radiusSquared - offset * offset);
			const int32_t left = (int32_t)std::max<int64_t>((int64_t)centerX - half, 0);
			const int32_t right = (int32_t)std::min<int64_t>((int64_t)centerX + half, (int64_t)m_Width - 1);
			if (left <= right)
				broken += DamageSpan((int32_t)row, left, right, amount);
		}
		return broken;
	}

	uint32_t MaterialWorld::DamageRect(const CellRect& rect, uint32_t amount)
	{
		const CellRect area = rect.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height });
		if (area.IsEmpty() || amount == 0)
			return 0;

		uint32_t broken = 0;
		for (int32_t y = area.Y; y < area.Y + area.Height; y++)
			broken += DamageSpan(y, area.X, area.X + area.Width - 1, amount);
		return broken;
	}

	void MaterialWorld::Step()
	{
		Timer timer;
		m_StepCount++;

		PrepareStep();
		uint64_t simulated = 0;
		if (!m_ActiveSlots.empty())
		{
			StepPass pass;
			pass.World = this;
			pass.StepKey = CellHash::Mix(m_SeedKey ^ CellHash::Key(m_StepCount));
			for (pass.Pass = 0; pass.Pass < 4; pass.Pass++)
			{
				const uint32_t count = (uint32_t)m_PassJobs[pass.Pass].size();
				if (m_Workers)
					m_Workers->Run(count, &MaterialWorld::UpdateChunk, &pass);
				else
				{
					for (uint32_t index = 0; index < count; index++)
						UpdateChunk(&pass, index);
				}
			}
			for (const ChunkUpdateResult& result : m_Results)
				simulated += result.UpdatedCells;
			FinishStep();
		}

		m_Statistics.StepCount = m_StepCount;
		m_Statistics.SimulatedCells = (uint32_t)simulated;
		m_Statistics.ActiveChunks = (uint32_t)m_ActiveSlots.size();
		m_Statistics.AllocatedChunks = m_AllocatedChunks;
		m_Statistics.StepMilliseconds = timer.ElapsedMillis();
	}

	void MaterialWorld::PrepareStep()
	{
		// The chunks that were woken become those of this step. A slot can be listed twice when
		// its chunk was freed and allocated again; it is taken once.
		m_ActiveSlots.clear();
		for (const uint32_t slot : m_WakingSlots)
		{
			MaterialChunk* chunk = m_Chunks[slot].get();
			if (!chunk || !chunk->Waking)
				continue;
			chunk->Waking = false;
			chunk->Current = chunk->Next;
			chunk->Next.Clear();
			m_ActiveSlots.push_back(slot);
		}
		m_WakingSlots.clear();
		std::sort(m_ActiveSlots.begin(), m_ActiveSlots.end());

		// Cells move into the chunks around, which have to be there before the passes begin:
		// while they run, the chunks stay as they are.
		m_EmptyCandidates.clear();
		for (const uint32_t slot : m_ActiveSlots)
		{
			const ChunkArea& area = m_Chunks[slot]->Current;
			const int32_t chunkX = (int32_t)(slot % (uint32_t)m_ChunksX);
			const int32_t chunkY = (int32_t)(slot / (uint32_t)m_ChunksX);
			const int32_t firstX = area.MinX - m_WakeDistance < 0 ? -1 : 0;
			const int32_t lastX = area.MaxX + m_WakeDistance >= c_ChunkSize ? 1 : 0;
			const int32_t firstY = area.MinY - 1 < 0 ? -1 : 0;
			const int32_t lastY = area.MaxY + 1 >= c_ChunkSize ? 1 : 0;
			for (int32_t y = chunkY + firstY; y <= chunkY + lastY; y++)
			{
				for (int32_t x = chunkX + firstX; x <= chunkX + lastX; x++)
				{
					if (x < 0 || y < 0 || x >= m_ChunksX || y >= m_ChunksY)
						continue;
					const uint32_t neighbour = GetSlot(x, y);
					if (m_Chunks[neighbour])
						continue;
					AllocateChunk(neighbour);
					m_EmptyCandidates.push_back(neighbour);
				}
			}
		}

		m_Results.assign(m_ActiveSlots.size(), ChunkUpdateResult{});
		for (std::vector<uint32_t>& jobs : m_PassJobs)
			jobs.clear();
		for (uint32_t job = 0; job < (uint32_t)m_ActiveSlots.size(); job++)
		{
			const uint32_t slot = m_ActiveSlots[job];
			const uint32_t chunkX = slot % (uint32_t)m_ChunksX;
			const uint32_t chunkY = slot / (uint32_t)m_ChunksX;
			m_PassJobs[(chunkX & 1) | ((chunkY & 1) << 1)].push_back(job);
		}
	}

	void MaterialWorld::UpdateChunk(void* context, uint32_t index)
	{
		const StepPass& pass = *(const StepPass*)context;
		MaterialWorld& world = *pass.World;
		const uint32_t job = world.m_PassJobs[pass.Pass][index];
		const uint32_t slot = world.m_ActiveSlots[job];
		const int32_t chunkX = (int32_t)(slot % (uint32_t)world.m_ChunksX);
		const int32_t chunkY = (int32_t)(slot / (uint32_t)world.m_ChunksX);

		ChunkUpdateSetup setup;
		for (int32_t y = -1; y <= 1; y++)
		{
			for (int32_t x = -1; x <= 1; x++)
			{
				const int32_t neighbourX = chunkX + x;
				const int32_t neighbourY = chunkY + y;
				if (neighbourX >= 0 && neighbourY >= 0 && neighbourX < world.m_ChunksX && neighbourY < world.m_ChunksY)
					setup.Chunks[(y + 1) * 3 + x + 1] = world.m_Chunks[world.GetSlot(neighbourX, neighbourY)].get();
			}
		}
		setup.OriginX = chunkX << c_ChunkShift;
		setup.OriginY = chunkY << c_ChunkShift;
		setup.WorldWidth = world.m_Width;
		setup.WorldHeight = world.m_Height;
		setup.WakeDistance = world.m_WakeDistance;
		setup.Step = world.m_StepCount;
		setup.StepKey = pass.StepKey;

		ChunkUpdater updater(world.m_Rules, setup, world.m_Results[job]);
		updater.Run();
	}

	void MaterialWorld::FinishStep()
	{
		for (size_t job = 0; job < m_ActiveSlots.size(); job++)
		{
			const ChunkUpdateResult& result = m_Results[job];
			const uint32_t slot = m_ActiveSlots[job];
			const int32_t chunkX = (int32_t)(slot % (uint32_t)m_ChunksX);
			const int32_t chunkY = (int32_t)(slot / (uint32_t)m_ChunksX);
			for (int32_t neighbour = 0; neighbour < 9; neighbour++)
			{
				const int32_t x = chunkX + neighbour % 3 - 1;
				const int32_t y = chunkY + neighbour / 3 - 1;
				if (x < 0 || y < 0 || x >= m_ChunksX || y >= m_ChunksY)
					continue;
				const uint32_t neighbourSlot = GetSlot(x, y);
				MaterialChunk* chunk = m_Chunks[neighbourSlot].get();
				if (!chunk)
				{
					// Cells only move into chunks that were there; the step may only wake
					// empty parts of the world, which need nothing.
					ST_CORE_ASSERT(result.FilledChange[neighbour] == 0 && result.Changed[neighbour].IsEmpty());
					continue;
				}
				chunk->FilledCells = (uint32_t)((int64_t)chunk->FilledCells + result.FilledChange[neighbour]);
				if (!result.Next[neighbour].IsEmpty())
					WakeChunk(neighbourSlot, result.Next[neighbour]);
				if (!result.Changed[neighbour].IsEmpty())
					MarkChanged(neighbourSlot, result.Changed[neighbour]);
				if ((result.BlockingChanged >> neighbour) & 1)
					chunk->CollisionStale = true;
			}
		}

		for (const uint32_t slot : m_ActiveSlots)
		{
			m_Chunks[slot]->Current.Clear();
			m_EmptyCandidates.push_back(slot);
		}
		for (const uint32_t slot : m_EmptyCandidates)
		{
			const MaterialChunk* chunk = m_Chunks[slot].get();
			if (chunk && chunk->FilledCells == 0)
				ReleaseChunk(slot);
		}
	}

	bool MaterialWorld::IsBlocking(int32_t x, int32_t y) const
	{
		return m_Rules.IsBlocking(GetCell(x, y).Material);
	}

	uint64_t MaterialWorld::CountInRect(const CellRect& rect, uint32_t kinds) const
	{
		const CellRect area = rect.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height });
		if (area.IsEmpty())
			return 0;

		uint64_t count = 0;
		const bool countsEmpty = (kinds & MaterialKindBit(MaterialKind::Empty)) != 0;
		for (int32_t chunkY = area.Y >> c_ChunkShift; chunkY <= (area.Y + area.Height - 1) >> c_ChunkShift; chunkY++)
		{
			const int32_t baseY = chunkY << c_ChunkShift;
			const int32_t fromY = std::max(area.Y, baseY) - baseY;
			const int32_t toY = std::min(area.Y + area.Height - 1, baseY + c_ChunkMask) - baseY;
			for (int32_t chunkX = area.X >> c_ChunkShift; chunkX <= (area.X + area.Width - 1) >> c_ChunkShift; chunkX++)
			{
				const int32_t baseX = chunkX << c_ChunkShift;
				const int32_t fromX = std::max(area.X, baseX) - baseX;
				const int32_t toX = std::min(area.X + area.Width - 1, baseX + c_ChunkMask) - baseX;
				const MaterialChunk* chunk = m_Chunks[GetSlot(chunkX, chunkY)].get();
				if (!chunk)
				{
					if (countsEmpty)
						count += (uint64_t)(toX - fromX + 1) * (uint64_t)(toY - fromY + 1);
					continue;
				}
				for (int32_t y = fromY; y <= toY; y++)
				{
					for (int32_t x = fromX; x <= toX; x++)
					{
						const MaterialKind kind = m_Rules.GetKind(chunk->Cells[(y << c_ChunkShift) | x].Material);
						count += (kinds & MaterialKindBit(kind)) != 0 ? 1 : 0;
					}
				}
			}
		}
		return count;
	}

	bool MaterialWorld::AnyBlockingInRect(const CellRect& rect) const
	{
		const CellRect area = rect.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height });
		for (int32_t y = area.Y; y < area.Y + area.Height; y++)
		{
			for (int32_t chunkX = area.X >> c_ChunkShift; chunkX <= (area.X + area.Width - 1) >> c_ChunkShift; chunkX++)
			{
				const MaterialChunk* chunk = m_Chunks[GetSlot(chunkX, y >> c_ChunkShift)].get();
				if (!chunk)
					continue;
				const int32_t baseX = chunkX << c_ChunkShift;
				const int32_t fromX = std::max(area.X, baseX) - baseX;
				const int32_t toX = std::min(area.X + area.Width - 1, baseX + c_ChunkMask) - baseX;
				const MaterialCell* row = &chunk->Cells[(size_t)(y & c_ChunkMask) << c_ChunkShift];
				for (int32_t x = fromX; x <= toX; x++)
				{
					if (m_Rules.IsBlocking(row[x].Material))
						return true;
				}
			}
		}
		return false;
	}

	std::optional<MaterialRayHit> MaterialWorld::RayCast(const glm::vec2& from, const glm::vec2& to) const
	{
		const bool finite = std::isfinite(from.x) && std::isfinite(from.y) && std::isfinite(to.x) && std::isfinite(to.y);
		ST_CORE_VERIFY(finite, "A ray goes between finite points, not from ({0}, {1}) to ({2}, {3})", from.x, from.y, to.x, to.y);
		if (!finite)
			return std::nullopt;

		// The part of the ray within the world, as fractions of the way from one end to the other.
		const glm::dvec2 start(from);
		const glm::dvec2 delta = glm::dvec2(to) - start;
		const glm::dvec2 size = { (double)m_Width, (double)m_Height };
		const glm::ivec2 step = { delta.x > 0.0 ? 1 : (delta.x < 0.0 ? -1 : 0), delta.y > 0.0 ? 1 : (delta.y < 0.0 ? -1 : 0) };
		double enter = 0.0;
		double exit = 1.0;
		int32_t enterAxis = -1;
		for (int32_t axis = 0; axis < 2; axis++)
		{
			if (delta[axis] == 0.0)
			{
				if (start[axis] < 0.0 || start[axis] >= size[axis])
					return std::nullopt;
				continue;
			}
			double entering = (0.0 - start[axis]) / delta[axis];
			double leaving = (size[axis] - start[axis]) / delta[axis];
			if (entering > leaving)
				std::swap(entering, leaving);
			if (entering > enter)
			{
				enter = entering;
				enterAxis = axis;
			}
			else if (entering == enter && start[axis] == size[axis])
			{
				// From the far edge inwards, the ray enters the last cell through that side at once.
				enterAxis = axis;
			}
			exit = std::min(exit, leaving);
		}
		if (enter > exit)
			return std::nullopt;

		// Where the ray enters the world. Across the side that it enters through, the coordinate
		// is that of the side, which stays exact for starts so far away that rounding spoils the
		// sum for it; the other coordinate is kept within the world before it becomes a cell.
		glm::dvec2 entry = start + delta * enter;
		glm::ivec2 cell = { 0, 0 };
		for (int32_t axis = 0; axis < 2; axis++)
		{
			if (axis == enterAxis)
			{
				entry[axis] = step[axis] > 0 ? 0.0 : size[axis];
				cell[axis] = step[axis] > 0 ? 0 : (int32_t)size[axis] - 1;
				continue;
			}
			// The far edges belong to the outside of the world: a ray that reaches one only as
			// it leaves, from its start or at a corner, meets no cell.
			if (step[axis] > 0 && entry[axis] >= size[axis])
				return std::nullopt;
			entry[axis] = std::clamp(entry[axis], 0.0, size[axis]);
			cell[axis] = (int32_t)std::clamp(std::floor(entry[axis]), 0.0, size[axis] - 1.0);
		}
		const double length = glm::length(delta);
		if (IsBlocking(cell.x, cell.y))
		{
			glm::vec2 normal = { 0.0f, 0.0f };
			if (enterAxis >= 0)
				normal[enterAxis] = (float)-step[enterAxis];
			return MaterialRayHit{ cell, glm::vec2(entry), normal, (float)(enter * length) };
		}

		// Cell by cell along the ray: the next border it crosses is the nearer of the next
		// column border and the next row border.
		constexpr double infinity = std::numeric_limits<double>::infinity();
		glm::dvec2 next = { infinity, infinity };
		glm::dvec2 increment = { infinity, infinity };
		for (int32_t axis = 0; axis < 2; axis++)
		{
			if (step[axis] == 0)
				continue;
			const double border = step[axis] > 0 ? cell[axis] + 1.0 : (double)cell[axis];
			next[axis] = (border - start[axis]) / delta[axis];
			increment[axis] = 1.0 / std::abs(delta[axis]);
		}
		for (;;)
		{
			const int32_t axis = next.x < next.y ? 0 : 1;
			const double crossing = next[axis];
			if (crossing > exit)
				return std::nullopt;
			cell[axis] += step[axis];
			if ((uint32_t)cell.x >= m_Width || (uint32_t)cell.y >= m_Height)
				return std::nullopt;
			next[axis] += increment[axis];
			if (IsBlocking(cell.x, cell.y))
			{
				glm::vec2 normal = { 0.0f, 0.0f };
				normal[axis] = (float)-step[axis];
				// Across the border that it crossed, the point is the border itself, as above.
				glm::dvec2 point = start + delta * crossing;
				point[axis] = step[axis] > 0 ? (double)cell[axis] : cell[axis] + 1.0;
				return MaterialRayHit{ cell, glm::vec2(point), normal, (float)(crossing * length) };
			}
		}
	}

	void MaterialWorld::GetCollisionRects(const CellRect& region, std::vector<CellRect>& rects)
	{
		rects.clear();
		const CellRect area = region.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height });
		if (area.IsEmpty())
			return;

		for (int32_t chunkY = area.Y >> c_ChunkShift; chunkY <= (area.Y + area.Height - 1) >> c_ChunkShift; chunkY++)
		{
			for (int32_t chunkX = area.X >> c_ChunkShift; chunkX <= (area.X + area.Width - 1) >> c_ChunkShift; chunkX++)
			{
				const uint32_t slot = GetSlot(chunkX, chunkY);
				MaterialChunk* chunk = m_Chunks[slot].get();
				if (!chunk)
					continue;
				if (chunk->CollisionStale)
					RebuildCollisionRects(*chunk, slot);
				for (const CellRect& rect : chunk->CollisionRects)
				{
					const CellRect part = rect.Intersect(area);
					if (!part.IsEmpty())
						rects.push_back(part);
				}
			}
		}
	}

	void MaterialWorld::RebuildCollisionRects(MaterialChunk& chunk, uint32_t slot)
	{
		std::array<uint64_t, c_ChunkSize> rows{};
		for (int32_t y = 0; y < c_ChunkSize; y++)
		{
			const MaterialCell* row = &chunk.Cells[(size_t)y << c_ChunkShift];
			uint64_t bits = 0;
			for (int32_t x = 0; x < c_ChunkSize; x++)
				bits |= (uint64_t)m_Rules.IsBlocking(row[x].Material) << x;
			rows[y] = bits;
		}
		chunk.CollisionRects.clear();
		const int32_t originX = (int32_t)(slot % (uint32_t)m_ChunksX) << c_ChunkShift;
		const int32_t originY = (int32_t)(slot / (uint32_t)m_ChunksX) << c_ChunkShift;
		GreedyRectangles::Cover(rows, originX, originY, chunk.CollisionRects);
		chunk.CollisionStale = false;
	}

	void MaterialWorld::RenderRegion(const CellRect& region, uint32_t* rgba, uint32_t strideInPixels) const
	{
		const bool inside = !region.IsEmpty() && region.Intersect({ 0, 0, (int32_t)m_Width, (int32_t)m_Height }) == region;
		ST_CORE_VERIFY(inside, "Only cells of the world are drawn: ({0}, {1}) with a size of {2} by {3} is not within {4} by {5}", region.X, region.Y, region.Width, region.Height, m_Width, m_Height);
		ST_CORE_VERIFY(rgba != nullptr, "Cells are drawn into pixels");
		ST_CORE_VERIFY(strideInPixels >= (uint32_t)std::max(region.Width, 0), "Rows of {0} pixels do not hold {1} cells", strideInPixels, region.Width);
		if (!inside || rgba == nullptr || strideInPixels < (uint32_t)region.Width)
			return;

		const int32_t right = region.X + region.Width - 1;
		for (int32_t row = 0; row < region.Height; row++)
		{
			const int32_t y = region.Y + row;
			uint32_t* pixels = rgba + (size_t)row * strideInPixels;
			for (int32_t chunkX = region.X >> c_ChunkShift; chunkX <= right >> c_ChunkShift; chunkX++)
			{
				const int32_t baseX = chunkX << c_ChunkShift;
				const int32_t fromX = std::max(region.X, baseX);
				const int32_t toX = std::min(right, baseX + c_ChunkMask);
				uint32_t* out = pixels + (fromX - region.X);
				const MaterialChunk* chunk = m_Chunks[GetSlot(chunkX, y >> c_ChunkShift)].get();
				if (!chunk)
				{
					std::memset(out, 0, sizeof(uint32_t) * (size_t)(toX - fromX + 1));
					continue;
				}
				const MaterialCell* cells = &chunk->Cells[((size_t)(y & c_ChunkMask) << c_ChunkShift) + (size_t)(fromX - baseX)];
				for (int32_t x = 0; x <= toX - fromX; x++)
					out[x] = m_Rules.GetColor(cells[x]);
			}
		}
	}

	void MaterialWorld::TakeChangedRegions(std::vector<CellRect>& regions)
	{
		regions.clear();
		for (const uint32_t slot : m_ChangedSlots)
		{
			ChunkArea& area = m_Changed[slot];
			const int32_t originX = (int32_t)(slot % (uint32_t)m_ChunksX) << c_ChunkShift;
			const int32_t originY = (int32_t)(slot / (uint32_t)m_ChunksX) << c_ChunkShift;
			regions.push_back({ originX + area.MinX, originY + area.MinY, area.GetWidth(), area.GetHeight() });
			area.Clear();
		}
		m_ChangedSlots.clear();
	}

	MaterialChunk* MaterialWorld::GetChunk(int32_t x, int32_t y) const
	{
		return m_Chunks[GetSlot(x >> c_ChunkShift, y >> c_ChunkShift)].get();
	}

	MaterialChunk& MaterialWorld::AllocateChunk(uint32_t slot)
	{
		Scope<MaterialChunk>& chunk = m_Chunks[slot];
		ST_CORE_ASSERT(!chunk, "Chunk {0} is there already", slot);
		if (m_FreeChunks.empty())
			chunk = CreateScope<MaterialChunk>();
		else
		{
			chunk = std::move(m_FreeChunks.back());
			m_FreeChunks.pop_back();
		}
		m_AllocatedChunks++;
		return *chunk;
	}

	void MaterialWorld::ReleaseChunk(uint32_t slot)
	{
		Scope<MaterialChunk>& chunk = m_Chunks[slot];
		ST_CORE_ASSERT(chunk && chunk->FilledCells == 0, "Only empty chunks are freed");
		ST_CORE_ASSERT(std::all_of(chunk->Cells.begin(), chunk->Cells.end(), [](const MaterialCell& cell) { return cell == MaterialCell{}; }), "Empty cells are all zero");

		// Kept as a free chunk is made: cells all empty, which they are, and nothing else.
		chunk->Current.Clear();
		chunk->Next.Clear();
		chunk->Waking = false;
		chunk->CollisionRects.clear();
		chunk->CollisionStale = true;
		if (m_FreeChunks.size() < c_KeptFreeChunks)
			m_FreeChunks.push_back(std::move(chunk));
		else
			chunk.reset();
		m_AllocatedChunks--;
	}

	void MaterialWorld::WriteSpan(int32_t y, int32_t minX, int32_t maxX, MaterialId material)
	{
		const int32_t chunkY = y >> c_ChunkShift;
		const int32_t localY = y & c_ChunkMask;
		const uint32_t shadeRow = CellHash::Row(m_ShadeKey, y);
		const bool blocking = m_Rules.IsBlocking(material);
		for (int32_t chunkX = minX >> c_ChunkShift; chunkX <= maxX >> c_ChunkShift; chunkX++)
		{
			const uint32_t slot = GetSlot(chunkX, chunkY);
			MaterialChunk* chunk = m_Chunks[slot].get();
			if (!chunk)
			{
				if (material == 0)
					continue;
				chunk = &AllocateChunk(slot);
			}

			const int32_t baseX = chunkX << c_ChunkShift;
			const int32_t from = std::max(minX, baseX) - baseX;
			const int32_t to = std::min(maxX, baseX + c_ChunkMask) - baseX;
			MaterialCell* cells = &chunk->Cells[(size_t)localY << c_ChunkShift];
			int32_t changedMin = c_ChunkSize;
			int32_t changedMax = -1;
			bool blockingChanged = false;
			for (int32_t x = from; x <= to; x++)
			{
				const MaterialCell cell = m_Rules.MakeCell(material, (uint8_t)CellHash::Cell(shadeRow, baseX + x));
				MaterialCell& current = cells[x];
				if (current.Material == cell.Material && current.Shade == cell.Shade && current.Health == cell.Health)
					continue;
				if ((current.Material == 0) != (cell.Material == 0))
					chunk->FilledCells = cell.Material == 0 ? chunk->FilledCells - 1 : chunk->FilledCells + 1;
				blockingChanged |= m_Rules.IsBlocking(current.Material) != blocking;
				current = cell;
				changedMin = std::min(changedMin, x);
				changedMax = x;
			}
			if (changedMax >= 0)
				FinishWrite(slot, localY, changedMin, changedMax, blockingChanged);
		}
	}

	uint32_t MaterialWorld::DamageSpan(int32_t y, int32_t minX, int32_t maxX, uint32_t amount)
	{
		uint32_t broken = 0;
		for (int32_t chunkX = minX >> c_ChunkShift; chunkX <= maxX >> c_ChunkShift; chunkX++)
		{
			const uint32_t slot = GetSlot(chunkX, y >> c_ChunkShift);
			MaterialChunk* chunk = m_Chunks[slot].get();
			if (!chunk)
				continue;

			const int32_t baseX = chunkX << c_ChunkShift;
			const int32_t from = std::max(minX, baseX) - baseX;
			const int32_t to = std::min(maxX, baseX + c_ChunkMask) - baseX;
			MaterialCell* cells = &chunk->Cells[(size_t)(y & c_ChunkMask) << c_ChunkShift];
			int32_t changedMin = c_ChunkSize;
			int32_t changedMax = -1;
			bool blockingChanged = false;
			for (int32_t x = from; x <= to; x++)
			{
				MaterialCell& cell = cells[x];
				if (m_Rules.GetHardness(cell.Material) == 0)
					continue;
				if ((uint32_t)cell.Health > amount)
				{
					cell.Health = (uint8_t)(cell.Health - amount);
					continue;
				}
				const MaterialCell rubble = m_Rules.MakeCell(m_Rules.GetBreaksInto(cell.Material), cell.Shade);
				blockingChanged |= m_Rules.IsBlocking(cell.Material) != m_Rules.IsBlocking(rubble.Material);
				if (rubble.Material == 0)
					chunk->FilledCells--;
				cell = rubble;
				changedMin = std::min(changedMin, x);
				changedMax = x;
				broken++;
			}
			if (changedMax >= 0)
				FinishWrite(slot, y & c_ChunkMask, changedMin, changedMax, blockingChanged);
		}
		return broken;
	}

	void MaterialWorld::FinishWrite(uint32_t slot, int32_t localY, int32_t minX, int32_t maxX, bool blockingChanged)
	{
		MaterialChunk& chunk = *m_Chunks[slot];
		const int32_t originX = (int32_t)(slot % (uint32_t)m_ChunksX) << c_ChunkShift;
		const int32_t originY = (int32_t)(slot / (uint32_t)m_ChunksX) << c_ChunkShift;
		MarkChanged(slot, MakeArea(minX, localY, maxX, localY));
		if (blockingChanged)
			chunk.CollisionStale = true;
		Wake(originX + minX, originY + localY, originX + maxX, originY + localY);
		if (chunk.FilledCells == 0)
			ReleaseChunk(slot);
	}

	void MaterialWorld::Wake(int32_t minX, int32_t minY, int32_t maxX, int32_t maxY)
	{
		minX = std::max(minX - m_WakeDistance, 0);
		minY = std::max(minY - 1, 0);
		maxX = std::min(maxX + m_WakeDistance, (int32_t)m_Width - 1);
		maxY = std::min(maxY + 1, (int32_t)m_Height - 1);
		for (int32_t chunkY = minY >> c_ChunkShift; chunkY <= maxY >> c_ChunkShift; chunkY++)
		{
			const int32_t baseY = chunkY << c_ChunkShift;
			for (int32_t chunkX = minX >> c_ChunkShift; chunkX <= maxX >> c_ChunkShift; chunkX++)
			{
				const int32_t baseX = chunkX << c_ChunkShift;
				WakeChunk(GetSlot(chunkX, chunkY), MakeArea(
					std::max(minX, baseX) - baseX, std::max(minY, baseY) - baseY,
					std::min(maxX, baseX + c_ChunkMask) - baseX, std::min(maxY, baseY + c_ChunkMask) - baseY));
			}
		}
	}

	void MaterialWorld::WakeChunk(uint32_t slot, const ChunkArea& area)
	{
		MaterialChunk* chunk = m_Chunks[slot].get();
		if (!chunk)
			return;
		if (!chunk->Waking)
		{
			chunk->Waking = true;
			m_WakingSlots.push_back(slot);
		}
		chunk->Next.Include(area);
	}

	void MaterialWorld::MarkChanged(uint32_t slot, const ChunkArea& area)
	{
		ChunkArea& changed = m_Changed[slot];
		if (changed.IsEmpty())
			m_ChangedSlots.push_back(slot);
		changed.Include(area);
	}

}

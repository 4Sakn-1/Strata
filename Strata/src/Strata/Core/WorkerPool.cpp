#include "stpch.h"
#include "Strata/Core/WorkerPool.h"

#include "Strata/Core/Assert.h"
#include "Strata/Debug/CrashHandler.h"

#include <chrono>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
	#include <immintrin.h>
#elif defined(_MSC_VER) && defined(_M_ARM64)
	#include <intrin.h>
#endif

namespace Strata {

	namespace {

		// How long threads look out for the next list before they go to sleep: longer than the
		// gaps between the lists of one step of a simulation, far shorter than a frame.
		constexpr std::chrono::microseconds c_SpinTime{ 200 };
		// How often a spinning thread looks at the clock.
		constexpr uint32_t c_SpinsPerClockCheck = 64;
		// How often the thread that waits for the others to finish spins before it yields.
		constexpr uint32_t c_SpinsBeforeYield = 4096;

		// Tells the processor that the thread is waiting for another, which saves power and
		// lets the other thread of a core run.
		void RelaxProcessor()
		{
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
			_mm_pause();
#elif defined(_MSC_VER) && defined(_M_ARM64)
			__yield();
#elif defined(__aarch64__)
			__asm__ __volatile__("yield");
#else
			std::this_thread::yield();
#endif
		}

		// Marks a pool as being in Run until the end of the scope, also when a check fails.
		class RunScope
		{
		public:
			explicit RunScope(std::atomic<bool>& running)
				: m_Running(running)
			{
			}

			~RunScope() { m_Running.store(false); }

			RunScope(const RunScope&) = delete;
			RunScope& operator=(const RunScope&) = delete;
		private:
			std::atomic<bool>& m_Running;
		};

	}

	WorkerPool::WorkerPool(uint32_t threadCount)
	{
		ST_CORE_VERIFY(threadCount <= MaxThreads, "A worker pool works with at most {0} threads, not {1}", MaxThreads, threadCount);
		m_ThreadCount = std::clamp(threadCount, 1u, MaxThreads);
	}

	WorkerPool::~WorkerPool()
	{
		{
			std::lock_guard lock(m_Mutex);
			m_Stopping.store(true);
		}
		m_Wake.notify_all();
		for (std::thread& thread : m_Threads)
			thread.join();
	}

	void WorkerPool::Run(uint32_t count, Task task, void* context)
	{
		const bool running = m_Running.exchange(true);
		ST_CORE_VERIFY(!running, "A worker pool runs one list at a time, and not from one of its tasks");
		if (running)
			return;
		RunScope scope(m_Running);

		ST_CORE_VERIFY(task != nullptr, "A worker pool needs a task to run");
		if (count == 0 || task == nullptr)
			return;

		if (m_ThreadCount <= 1 || count == 1)
		{
			for (uint32_t index = 0; index < count; index++)
				task(context, index);
			return;
		}

		if (m_Threads.empty())
			Start();

		// Every task of the last list is done, and the threads that are still in Work for it
		// read neither the task nor the context again: m_List and m_Next tell them that the
		// list has nothing left, or that it is not theirs.
		m_Task = task;
		m_Context = context;
		m_Done.store(0, std::memory_order_relaxed);
		const uint32_t generation = m_Generation.load(std::memory_order_relaxed) + 1;
		m_List.store(((uint64_t)generation << 32) | count, std::memory_order_release);
		m_Next.store((uint64_t)generation << 32, std::memory_order_release);
		m_Generation.store(generation);
		// A thread that goes to sleep counts itself before it looks at the generation a last
		// time, so either it sees the new generation or the count shows it here. Taking the
		// lock then orders the notification after its look: it is asleep when it is woken.
		if (m_Sleeping.load() > 0)
		{
			{
				std::lock_guard lock(m_Mutex);
			}
			m_Wake.notify_all();
		}

		Work(generation);

		uint32_t spins = 0;
		while (m_Done.load(std::memory_order_acquire) != count)
		{
			if (++spins < c_SpinsBeforeYield)
				RelaxProcessor();
			else
				std::this_thread::yield();
		}
	}

	void WorkerPool::Start()
	{
		m_Threads.reserve(m_ThreadCount - 1);
		for (uint32_t index = 1; index < m_ThreadCount; index++)
			m_Threads.emplace_back([this]() { WorkerLoop(); });
	}

	void WorkerPool::WorkerLoop()
	{
		CrashHandler::PrepareThread();

		uint32_t seen = 0;
		for (;;)
		{
			const auto spinEnd = std::chrono::steady_clock::now() + c_SpinTime;
			uint32_t spins = 0;
			uint32_t generation = m_Generation.load();
			while (generation == seen && !m_Stopping.load(std::memory_order_relaxed))
			{
				RelaxProcessor();
				if (++spins % c_SpinsPerClockCheck == 0 && std::chrono::steady_clock::now() >= spinEnd)
				{
					std::unique_lock lock(m_Mutex);
					m_Sleeping.fetch_add(1);
					m_Wake.wait(lock, [&]() { return m_Generation.load() != seen || m_Stopping.load(); });
					m_Sleeping.fetch_sub(1);
				}
				generation = m_Generation.load();
			}
			if (m_Stopping.load())
				return;

			seen = generation;
			Work(generation);
		}
	}

	void WorkerPool::Work(uint32_t generation)
	{
		// The list was written before its generation, which the caller of Work has seen, so
		// m_List names this list or a later one, and m_Next as well. A later one means that
		// this list is done.
		const uint64_t list = m_List.load(std::memory_order_acquire);
		if ((uint32_t)(list >> 32) != generation)
			return;
		const uint32_t count = (uint32_t)list;

		uint64_t next = m_Next.load(std::memory_order_acquire);
		for (;;)
		{
			if ((uint32_t)(next >> 32) != generation)
				return;
			const uint32_t index = (uint32_t)next;
			if (index >= count)
				return;
			if (!m_Next.compare_exchange_weak(next, next + 1, std::memory_order_acq_rel, std::memory_order_acquire))
				continue;

			// The task taken is one of this list, which is not done before it is counted.
			m_Task(m_Context, index);
			m_Done.fetch_add(1, std::memory_order_release);
			next = m_Next.load(std::memory_order_acquire);
		}
	}

}

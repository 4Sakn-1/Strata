#pragma once

#include "Strata/Core/Base.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace Strata {

	/// A few threads that work through a numbered list of tasks together with the thread that
	/// hands them out, for work that is split into parts that do not depend on each other.
	///
	/// The threads start with the first Run that has more than one task, each calling
	/// CrashHandler::PrepareThread first, and wait for the next list in between: briefly
	/// spinning, so that lists that follow each other closely start at once, and then asleep.
	/// Handing out tasks takes no locks.
	///
	/// A pool belongs to the thread that made it: Run is not called from two threads at once,
	/// nor from a task, which ST_CORE_VERIFY checks.
	class WorkerPool
	{
	public:
		/// What Run calls for every task: @p context as Run got it, and the number of the task.
		/// It must not throw.
		using Task = void (*)(void* context, uint32_t index);

		/// The most threads a pool works with, the one that calls Run included.
		static constexpr uint32_t MaxThreads = 64;

		/// A pool that works with @p threadCount threads, the one that calls Run included: 0
		/// and 1 run every task on the calling thread. At most MaxThreads.
		explicit WorkerPool(uint32_t threadCount);
		~WorkerPool();

		WorkerPool(const WorkerPool&) = delete;
		WorkerPool& operator=(const WorkerPool&) = delete;

		/// How many threads the pool works with, the calling thread included; at least 1.
		uint32_t GetThreadCount() const { return m_ThreadCount; }
		/// How many threads of its own the pool has started so far.
		uint32_t GetStartedThreadCount() const { return (uint32_t)m_Threads.size(); }

		/// Calls @p task for every index below @p count, on the calling thread and the threads
		/// of the pool, in no particular order, and returns once every call has returned. A
		/// null @p task, a call from a task and a call while another thread is in Run are
		/// misuse, which ST_CORE_VERIFY reports.
		void Run(uint32_t count, Task task, void* context);
	private:
		void Start();
		void WorkerLoop();
		// Works on tasks of the list that @p generation names until none is left to take.
		void Work(uint32_t generation);
	private:
		uint32_t m_ThreadCount = 1;
		std::vector<std::thread> m_Threads;

		// The list being worked through. Task and context are read only by a thread that has
		// taken a task of the list, and so before the list is done; Run writes them for the
		// next list only once every task of the last one is done.
		Task m_Task = nullptr;
		void* m_Context = nullptr;
		// The number of the list in the upper half and its number of tasks in the lower, so
		// that a thread that is late for a list never compares its tasks with the size of
		// the next.
		std::atomic<uint64_t> m_List{ 0 };
		// The number of the list in the upper half and the next task to take in the lower, so
		// that a thread takes tasks of the list it woke for or none.
		std::atomic<uint64_t> m_Next{ 0 };
		std::atomic<uint32_t> m_Done{ 0 };
		// Whether a thread is in Run, to catch calls from tasks and from two threads at once.
		std::atomic<bool> m_Running{ false };

		std::atomic<uint32_t> m_Generation{ 0 };
		std::atomic<uint32_t> m_Sleeping{ 0 };
		std::atomic<bool> m_Stopping{ false };
		std::mutex m_Mutex;
		std::condition_variable m_Wake;
	};

}

#include "TestUtils.h"

#include <Strata/Core/WorkerPool.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <memory>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// Counts the calls of every task and the threads that made them.
	struct CallCounts
	{
		explicit CallCounts(uint32_t count)
			: Calls(count)
		{
		}

		std::vector<std::atomic<uint32_t>> Calls;
		std::atomic<uint32_t> OtherThreads{ 0 };
		std::thread::id Caller = std::this_thread::get_id();

		static void Count(void* context, uint32_t index)
		{
			CallCounts& counts = *(CallCounts*)context;
			counts.Calls[index].fetch_add(1);
			if (std::this_thread::get_id() != counts.Caller)
				counts.OtherThreads.fetch_add(1);
		}

		bool EachOnce() const
		{
			for (const std::atomic<uint32_t>& calls : Calls)
			{
				if (calls.load() != 1)
					return false;
			}
			return true;
		}
	};

	// Tasks that wait until every task of the list has started, so that a list of as many
	// tasks as the pool has threads is only done when every thread of the pool takes one.
	// Tasks give up at a deadline, so that a thread that never comes fails the test rather
	// than hanging it.
	struct Meeting
	{
		explicit Meeting(uint32_t count)
			: Threads(count)
		{
		}

		std::vector<std::thread::id> Threads;
		std::atomic<uint32_t> Arrived{ 0 };
		std::atomic<uint32_t> Met{ 0 };
		std::chrono::steady_clock::time_point Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);

		static void Meet(void* context, uint32_t index)
		{
			Meeting& meeting = *(Meeting*)context;
			meeting.Threads[index] = std::this_thread::get_id();
			const uint32_t count = (uint32_t)meeting.Threads.size();
			meeting.Arrived.fetch_add(1);
			while (meeting.Arrived.load() < count && std::chrono::steady_clock::now() < meeting.Deadline)
				std::this_thread::yield();
			if (meeting.Arrived.load() == count)
				meeting.Met.fetch_add(1);
		}

		bool AllMet() const { return Met.load() == Threads.size(); }

		size_t CountThreads() const
		{
			std::vector<std::thread::id> threads = Threads;
			std::sort(threads.begin(), threads.end());
			return (size_t)(std::unique(threads.begin(), threads.end()) - threads.begin());
		}
	};

	// Far longer than the threads of a pool look out for the next list before they sleep.
	constexpr std::chrono::milliseconds c_SleepTime{ 50 };

}

TEST_CASE("Worker pools run every task once", "[core][worker-pool]")
{
	for (const uint32_t threads : { 1u, 2u, 4u, 8u })
	{
		WorkerPool pool(threads);
		CHECK(pool.GetThreadCount() == threads);
		for (const uint32_t count : { 0u, 1u, 2u, 7u, 1000u })
		{
			INFO(threads << " threads, " << count << " tasks");
			CallCounts counts(count);
			pool.Run(count, &CallCounts::Count, &counts);
			CHECK(counts.EachOnce());
		}
	}
}

TEST_CASE("Worker pools run list after list", "[core][worker-pool]")
{
	// Lists that follow each other at once, while threads may still be leaving the last.
	WorkerPool pool(4);
	uint32_t wrong = 0;
	for (uint32_t run = 0; run < 5000; run++)
	{
		const uint32_t count = 1 + run % 13;
		CallCounts counts(count);
		pool.Run(count, &CallCounts::Count, &counts);
		wrong += counts.EachOnce() ? 0 : 1;
	}
	CHECK(wrong == 0);
}

TEST_CASE("Worker pools run lists that grow and shrink with the tasks and contexts of each", "[core][worker-pool]")
{
	// A thread that is late for a list must neither take a task of the next list that the
	// last did not have nor call the task of the next list with its context. Every list
	// counts its calls in counts of its own, which stay until the threads have ended, so
	// that a call that comes after Run has returned is counted as well.
	const uint32_t sizes[] = { 2, 3, 2, 9, 4, 64, 3, 17, 1, 5 };
	constexpr uint32_t runs = 4000;
	std::vector<std::unique_ptr<CallCounts>> lists;
	lists.reserve(runs);
	{
		WorkerPool pool(4);
		for (uint32_t run = 0; run < runs; run++)
		{
			const uint32_t count = sizes[run % std::size(sizes)];
			lists.push_back(std::make_unique<CallCounts>(count));
			pool.Run(count, &CallCounts::Count, lists.back().get());
		}
	}
	uint32_t wrong = 0;
	for (const std::unique_ptr<CallCounts>& counts : lists)
		wrong += counts->EachOnce() ? 0 : 1;
	CHECK(wrong == 0);
}

TEST_CASE("Worker pools run lists on all of their threads", "[core][worker-pool]")
{
	for (const uint32_t threads : { 2u, 4u, 8u })
	{
		INFO(threads << " threads");
		WorkerPool pool(threads);
		Meeting meeting(threads);
		pool.Run(threads, &Meeting::Meet, &meeting);
		CHECK(meeting.AllMet());
		CHECK(meeting.CountThreads() == threads);
	}
}

TEST_CASE("Worker pools wake their sleeping threads for the next list and when they end", "[core][worker-pool]")
{
	WorkerPool pool(4);
	for (uint32_t round = 0; round < 3; round++)
	{
		INFO("Round " << round);
		Meeting meeting(4);
		pool.Run(4, &Meeting::Meet, &meeting);
		CHECK(meeting.AllMet());
		CHECK(meeting.CountThreads() == 4);
		std::this_thread::sleep_for(c_SleepTime);
	}
	CallCounts counts(100);
	pool.Run(100, &CallCounts::Count, &counts);
	CHECK(counts.EachOnce());
	std::this_thread::sleep_for(c_SleepTime);
}

TEST_CASE("Worker pools start their threads with the first list that needs them", "[core][worker-pool]")
{
	WorkerPool pool(3);
	CHECK(pool.GetStartedThreadCount() == 0);
	CallCounts one(1);
	pool.Run(1, &CallCounts::Count, &one);
	CHECK(pool.GetStartedThreadCount() == 0);
	CHECK(one.OtherThreads.load() == 0);

	CallCounts many(64);
	pool.Run(64, &CallCounts::Count, &many);
	CHECK(pool.GetStartedThreadCount() == 2);
	CHECK(many.EachOnce());
}

TEST_CASE("Worker pools of one thread run their tasks on the calling thread", "[core][worker-pool]")
{
	for (const uint32_t threads : { 0u, 1u })
	{
		WorkerPool pool(threads);
		CHECK(pool.GetThreadCount() == 1);
		CallCounts counts(100);
		pool.Run(100, &CallCounts::Count, &counts);
		CHECK(counts.EachOnce());
		CHECK(counts.OtherThreads.load() == 0);
		CHECK(pool.GetStartedThreadCount() == 0);
	}
}

TEST_CASE("Worker pools take a task and a number of threads they can use", "[core][worker-pool]")
{
	CHECK_THROWS_AS(WorkerPool(WorkerPool::MaxThreads + 1), AssertionException);
	WorkerPool pool(2);
	CHECK_THROWS_AS(pool.Run(3, nullptr, nullptr), AssertionException);
}

TEST_CASE("Worker pools refuse to run a list from one of its tasks", "[core][worker-pool]")
{
	// The tasks run on the calling thread, a list of one task in a pool of several threads
	// as well, so that the failed check reaches the test.
	struct Nested
	{
		WorkerPool* Pool = nullptr;
		CallCounts Inner{ 2 };

		static void Run(void* context, uint32_t)
		{
			Nested& nested = *(Nested*)context;
			nested.Pool->Run(2, &CallCounts::Count, &nested.Inner);
		}
	};

	for (const uint32_t threads : { 1u, 4u })
	{
		INFO(threads << " threads");
		WorkerPool pool(threads);
		Nested nested;
		nested.Pool = &pool;
		CHECK_THROWS_AS(pool.Run(1, &Nested::Run, &nested), AssertionException);
		CHECK(nested.Inner.Calls[0].load() == 0);
		CHECK(nested.Inner.Calls[1].load() == 0);

		// The pool runs lists again afterwards.
		CallCounts counts(50);
		pool.Run(50, &CallCounts::Count, &counts);
		CHECK(counts.EachOnce());
	}
}

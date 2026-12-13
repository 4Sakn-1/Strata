#pragma once

#include <chrono>

namespace Strata {

	/// Measures wall-clock time elapsed since construction or the last Reset().
	class Timer
	{
	public:
		Timer()
		{
			Reset();
		}

		/// Starts measuring again from now.
		void Reset()
		{
			m_Start = std::chrono::steady_clock::now();
		}

		/// Elapsed time in seconds.
		float Elapsed() const
		{
			return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - m_Start).count() * 0.001f * 0.001f * 0.001f;
		}

		/// Elapsed time in milliseconds.
		float ElapsedMillis() const
		{
			return Elapsed() * 1000.0f;
		}
	private:
		std::chrono::time_point<std::chrono::steady_clock> m_Start;
	};

}

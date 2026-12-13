#pragma once

namespace Strata {

	/// Duration of a frame or simulation step, in seconds.
	class Timestep
	{
	public:
		/// A duration of @p time seconds.
		Timestep(float time = 0.0f)
			: m_Time(time)
		{
		}

		/// The duration in seconds, so that a Timestep takes part in arithmetic like a number.
		operator float() const { return m_Time; }

		/// The duration in seconds, as the conversion to float gives it.
		float GetSeconds() const { return m_Time; }
		/// The duration converted to milliseconds.
		float GetMilliseconds() const { return m_Time * 1000.0f; }
	private:
		float m_Time;
	};

}

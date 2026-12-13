#include "stpch.h"
#include "Strata/Core/UUID.h"

#include <random>

namespace Strata {

	namespace {

		uint64_t GenerateUUID()
		{
			// One generator per thread: asset loading may create identifiers off the main thread.
			thread_local std::mt19937_64 s_Engine{ std::random_device()() };
			thread_local std::uniform_int_distribution<uint64_t> s_UniformDistribution(1, std::numeric_limits<uint64_t>::max());

			return s_UniformDistribution(s_Engine);
		}

	}

	UUID::UUID()
		: m_UUID(GenerateUUID())
	{
	}

	UUID::UUID(uint64_t uuid)
		: m_UUID(uuid)
	{
	}

	std::string UUID::ToString() const
	{
		return std::to_string(m_UUID);
	}

}

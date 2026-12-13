#pragma once

#include "Strata/Core/Assert.h"

#include <cstdint>

// EnTT checks how it is used with assert(), which stops a Debug build with a dialog that
// nobody may be there to answer. Its checks are reported the way the engine's own are
// instead. This header has to be the only way EnTT gets included.
#ifdef ST_ENABLE_ASSERTS
	#define ENTT_ASSERT(condition, message) ((condition) ? (void)0 : ::Strata::Assert::ReportFailure(true, #condition, __FILE__, __LINE__, message))
#else
	#define ENTT_ASSERT(condition, message) ((void)0)
#endif

#include <entt/entity/registry.hpp>

namespace Strata {

	/// What a scene calls one of its entities. Code outside of the scene classes uses Entity.
	///
	/// A handle has 64 bits. Half of them count how often its place in the registry has been
	/// handed out, which is what tells the handle of a destroyed entity from that of the
	/// entity created in its place: with the 32 bits EnTT uses by default that count wraps
	/// around after 4096 entities, and a scene could not hold more than a million of them.
	enum class EntityHandle : uint64_t
	{
	};

	/// The container of the entities and components of a scene.
	using Registry = entt::basic_registry<EntityHandle>;

}

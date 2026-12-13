#pragma once

#include "Strata/Core/PlatformDetection.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

// Exactly one of ST_DEBUG, ST_RELEASE or ST_DIST is defined by the build system.
#if !defined(ST_DEBUG) && !defined(ST_RELEASE) && !defined(ST_DIST)
	#error "One of ST_DEBUG, ST_RELEASE or ST_DIST must be defined!"
#endif

#ifdef ST_DEBUG
	#define ST_ENABLE_ASSERTS
#endif

#define ST_EXPAND_MACRO(x) x
#define ST_STRINGIFY_MACRO(x) #x

#define BIT(x) (1 << x)

// Keeps a function out of its callers, for code that depends on its own stack frame.
#ifdef _MSC_VER
	#define ST_NOINLINE __declspec(noinline)
#else
	#define ST_NOINLINE __attribute__((noinline))
#endif

#define ST_BIND_EVENT_FN(fn) [this](auto&&... args) -> decltype(auto) { return this->fn(std::forward<decltype(args)>(args)...); }

namespace Strata {

	/// Uniquely owned heap object.
	template<typename T>
	using Scope = std::unique_ptr<T>;

	/// Creates a uniquely owned object, forwarding @p args to the constructor of @p T.
	template<typename T, typename ... Args>
	constexpr Scope<T> CreateScope(Args&& ... args)
	{
		return std::make_unique<T>(std::forward<Args>(args)...);
	}

	/// Reference counted heap object.
	template<typename T>
	using Ref = std::shared_ptr<T>;

	/// Creates a reference counted object, forwarding @p args to the constructor of @p T.
	template<typename T, typename ... Args>
	constexpr Ref<T> CreateRef(Args&& ... args)
	{
		return std::make_shared<T>(std::forward<Args>(args)...);
	}

}

#include "Strata/Core/Log.h"
#include "Strata/Core/Assert.h"

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// One file compiled into the engine binary.
	struct EmbeddedResourceEntry
	{
		const char* Name;
		const unsigned char* Data;
		size_t Size;
	};

	/// Table of embedded files. Generated at build time by cmake/StrataResources.cmake.
	const EmbeddedResourceEntry* GetEmbeddedResourceTable(size_t& count);

	/// Read-only access to the files compiled into the engine: built-in shaders and the
	/// default font. Embedding them means an exported game needs no loose engine files.
	class EmbeddedResources
	{
	public:
		/// Bytes of the resource called @p name (for example "Shaders/Renderer2D.vert.spv"),
		/// or an empty span when no such resource exists.
		static std::span<const uint8_t> Get(std::string_view name);
		/// Whether a resource called @p name was compiled in. The name has to match exactly, case
		/// included.
		static bool Exists(std::string_view name);
		/// Names of every embedded resource, sorted.
		static std::vector<std::string> List();
	};

}

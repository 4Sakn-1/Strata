#pragma once

#include <Strata/Core/EmbeddedResources.h>

#include <cstdint>
#include <span>
#include <string_view>

namespace Strata {

	/// Table of the files compiled into the editor. Generated at build time by
	/// cmake/StrataResources.cmake.
	const EmbeddedResourceEntry* GetEditorResourceTable(size_t& count);

	/// The files compiled into the editor, as EmbeddedResources has those of the engine: the
	/// fonts of the terminal (see TerminalPanel), which no game needs.
	class EditorResources
	{
	public:
		/// Bytes of the resource called @p name (for example "Fonts/DejaVuSansMono.ttf"). A
		/// name that no resource has is a mistake of the caller.
		static std::span<const uint8_t> Get(std::string_view name);
		/// Whether a resource called @p name was compiled in. The name has to match exactly,
		/// case included.
		static bool Exists(std::string_view name);
	};

}

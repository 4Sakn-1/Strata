#pragma once

#include <cstddef>

namespace Strata {

	class EditorAutomation;

	/// The tools that read the log of the editor, which holds what the engine, the editor and
	/// the scripts of games logged: get_log.
	class LogTools
	{
	public:
		/// How many messages get_log gives back at once when it is not told otherwise, and at
		/// most.
		static constexpr size_t DefaultLimit = 200;
		static constexpr size_t MaxLimit = 1000;

		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}

#pragma once

namespace Strata {

	class EditorAutomation;

	/// The tools that agents look things up with: get_scripting_api.
	class ReferenceTools
	{
	public:
		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}

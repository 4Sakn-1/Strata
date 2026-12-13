#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Tests {

	/// A component as THIRD_PARTY_NOTICES.md lists it, or as the notices that the build writes
	/// name it.
	struct NoticeComponent
	{
		std::string Name;
		std::string Version;
		/// The text of its license, in the notices that the build writes.
		std::string License;
	};

	/// The rows of the table in the section of THIRD_PARTY_NOTICES.md whose heading is
	/// @p section, without its "## ". A component is named by the text of the first link in
	/// its row.
	std::vector<NoticeComponent> ReadListedComponents(std::string_view markdown, std::string_view section);

	/// The components that notices which the build writes name, each with its version and
	/// license.
	std::vector<NoticeComponent> ReadNotices(std::string_view text);

	/// Whether @p name names the component @p component, maybe with more words after it.
	bool IsComponentNamed(std::string_view name, std::string_view component);

	/// Checks that the notices @p notices name Strata first, with its license, and then every
	/// component of the sections @p sections of THIRD_PARTY_NOTICES.md, with its version,
	/// each with the text of a license.
	void CheckNotices(std::string_view notices, const std::vector<std::string_view>& sections);

}

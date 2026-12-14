#include "NoticesTestUtils.h"
#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>

namespace Strata::Tests {

	namespace {

		std::string Trim(std::string_view text)
		{
			const size_t first = text.find_first_not_of(" \t\r\n");
			if (first == std::string_view::npos)
				return {};
			return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
		}

	}

	std::vector<NoticeComponent> ReadListedComponents(std::string_view markdown, std::string_view section)
	{
		std::vector<NoticeComponent> components;
		bool inSection = false;
		size_t tableLines = 0;
		for (const std::string& line : SplitLines(markdown))
		{
			if (line.starts_with("## "))
			{
				inSection = std::string_view(line).substr(3) == section;
				continue;
			}

			if (!inSection)
				continue;

			if (!line.starts_with("|"))
			{
				if (tableLines > 0)
					break;
				continue;
			}

			// The first two lines of the table are its head.
			if (++tableLines <= 2)
				continue;

			std::vector<std::string> cells;
			size_t start = 1;
			for (size_t end = line.find('|', start); end != std::string::npos; end = line.find('|', start))
			{
				cells.push_back(Trim(std::string_view(line).substr(start, end - start)));
				start = end + 1;
			}
			REQUIRE(cells.size() == 4);

			NoticeComponent component;
			const size_t linkStart = cells[0].find('[');
			const size_t linkEnd = cells[0].find(']');
			component.Name = linkStart == std::string::npos ? cells[0] : cells[0].substr(linkStart + 1, linkEnd - linkStart - 1);
			component.Version = cells[1];
			components.push_back(component);
		}
		return components;
	}

	std::vector<NoticeComponent> ReadNotices(std::string_view text)
	{
		const std::string rule(80, '=');
		const std::vector<std::string> lines = SplitLines(text);

		std::vector<NoticeComponent> components;
		for (size_t index = 0; index < lines.size(); index++)
		{
			const bool header = index + 5 < lines.size() && lines[index] == rule && lines[index + 5] == rule
				&& lines[index + 2].starts_with("Version: ") && lines[index + 3].starts_with("Website: ") && lines[index + 4].starts_with("License: ");
			if (header)
			{
				components.push_back({ lines[index + 1], lines[index + 2].substr(9), {} });
				index += 5;
			}
			else if (!components.empty())
			{
				components.back().License += lines[index] + "\n";
			}
		}
		return components;
	}

	bool IsComponentNamed(std::string_view name, std::string_view component)
	{
		return name.starts_with(component) && (name.size() == component.size() || name[component.size()] == ' ' || name[component.size()] == ',');
	}

	void CheckNotices(std::string_view notices, const std::vector<std::string_view>& sections)
	{
		const std::optional<std::string> markdown = FileSystem::ReadFileText(GetSourceDirectory() / "THIRD_PARTY_NOTICES.md");
		REQUIRE(markdown);
		std::vector<NoticeComponent> listed;
		for (const std::string_view section : sections)
		{
			const std::vector<NoticeComponent> components = ReadListedComponents(*markdown, section);
			INFO("The section is " << section);
			REQUIRE_FALSE(components.empty());
			listed.insert(listed.end(), components.begin(), components.end());
		}

		const std::vector<NoticeComponent> named = ReadNotices(notices);
		REQUIRE(named.size() > listed.size());

		// Strata comes first, with its license as the repository has it.
		const std::optional<std::string> license = FileSystem::ReadFileText(GetSourceDirectory() / "LICENSE");
		REQUIRE(license);
		CHECK(named.front().Name == "Strata");
		CHECK(named.front().Version == STRATA_VERSION);
		CHECK(Trim(named.front().License) == Trim(*license));

		for (const NoticeComponent& component : listed)
		{
			INFO("The component is " << component.Name << " " << component.Version);
			const auto notice = std::find_if(named.begin(), named.end(), [&](const NoticeComponent& candidate)
			{
				return IsComponentNamed(candidate.Name, component.Name) && candidate.Version == component.Version;
			});
			CHECK(notice != named.end());
		}

		// Every notice comes with the text of a license.
		for (const NoticeComponent& notice : named)
		{
			INFO("The notice is that of " << notice.Name);
			CHECK(Trim(notice.License).size() > 200);
		}
	}

}

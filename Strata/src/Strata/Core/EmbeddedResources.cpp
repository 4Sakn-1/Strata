#include "stpch.h"
#include "Strata/Core/EmbeddedResources.h"

namespace Strata {

	namespace {

		const EmbeddedResourceEntry* FindEntry(std::string_view name)
		{
			size_t count = 0;
			const EmbeddedResourceEntry* table = GetEmbeddedResourceTable(count);

			for (size_t i = 0; i < count; i++)
			{
				if (name == table[i].Name)
					return &table[i];
			}

			return nullptr;
		}

	}

	std::span<const uint8_t> EmbeddedResources::Get(std::string_view name)
	{
		const EmbeddedResourceEntry* entry = FindEntry(name);
		if (!entry)
		{
			ST_CORE_ERROR("Embedded resource '{0}' does not exist", name);
			return {};
		}

		return std::span<const uint8_t>(entry->Data, entry->Size);
	}

	bool EmbeddedResources::Exists(std::string_view name)
	{
		return FindEntry(name) != nullptr;
	}

	std::vector<std::string> EmbeddedResources::List()
	{
		size_t count = 0;
		const EmbeddedResourceEntry* table = GetEmbeddedResourceTable(count);

		std::vector<std::string> names;
		names.reserve(count);
		for (size_t i = 0; i < count; i++)
			names.emplace_back(table[i].Name);

		std::sort(names.begin(), names.end());
		return names;
	}

}

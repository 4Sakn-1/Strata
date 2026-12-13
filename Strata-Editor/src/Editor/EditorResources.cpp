#include "Editor/EditorResources.h"

#include <Strata/Core/Assert.h>

namespace Strata {

	namespace {

		const EmbeddedResourceEntry* FindEntry(std::string_view name)
		{
			size_t count = 0;
			const EmbeddedResourceEntry* table = GetEditorResourceTable(count);
			for (size_t i = 0; i < count; i++)
			{
				if (name == table[i].Name)
					return &table[i];
			}
			return nullptr;
		}

	}

	std::span<const uint8_t> EditorResources::Get(std::string_view name)
	{
		const EmbeddedResourceEntry* entry = FindEntry(name);
		ST_VERIFY(entry, "The editor has no resource '{0}'", name);
		return std::span<const uint8_t>(entry->Data, entry->Size);
	}

	bool EditorResources::Exists(std::string_view name)
	{
		return FindEntry(name) != nullptr;
	}

}

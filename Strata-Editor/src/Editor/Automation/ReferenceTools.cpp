#include "Editor/Automation/ReferenceTools.h"

#include "Editor/Automation/EditorAutomation.h"

#include <Strata/Core/EmbeddedResources.h>

#include <cstdint>
#include <span>
#include <string>

namespace Strata {

	void ReferenceTools::Add(EditorAutomation& automation)
	{
		automation.AddTool({
			.Name = "get_scripting_api",
			.Title = "Scripting API",
			.Description =
				"Gives back strata.pyi, which describes all of the module strata that scripts use, with the "
				"documentation of every class and function: how a script is written and what it hears of, "
				"and the entities, components, input, physics, audio and scenes that it reaches.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.ReadOnly = true,
			.Call = [](const Json&)
			{
				const std::span<const uint8_t> stub = EmbeddedResources::Get("Scripting/strata.pyi");
				return McpToolResult::Text(std::string((const char*)stub.data(), stub.size()));
			}
		});
	}

}

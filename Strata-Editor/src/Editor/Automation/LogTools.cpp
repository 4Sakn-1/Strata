#include "Editor/Automation/LogTools.h"

#include "Editor/Automation/EditorAutomation.h"

#include <Strata/Core/Log.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace Strata {

	namespace {

		const char* GetLevelName(LogLevel level)
		{
			switch (level)
			{
				case LogLevel::Trace: return "trace";
				case LogLevel::Info: return "info";
				case LogLevel::Warn: return "warning";
				default: return "error";
			}
		}

		LogLevel ParseLevel(const std::string& name)
		{
			if (name == "trace")
				return LogLevel::Trace;
			if (name == "warning")
				return LogLevel::Warn;
			if (name == "error")
				return LogLevel::Error;
			return LogLevel::Info;
		}

	}

	void LogTools::Add(EditorAutomation& automation)
	{
		automation.AddTool({
			.Name = "get_log",
			.Title = "Log",
			.Description =
				"Gives back what the engine ('engine') and the editor and the scripts of games ('application') "
				"logged, oldest first: the tracebacks of scripts that raised, the errors of files that could "
				"not be read, what scripts printed. Pass the 'next' of an earlier call, or of get_editor_state, "
				"as 'since' to get only what was logged after it. 'omitted' counts the messages of the levels "
				"asked for that the limit left out, and 'complete' says whether the log still held everything "
				"since 'since'.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"since": { "type": "integer", "minimum": 0, "description": "Where to go on from: the 'next' of an earlier call. Without it, the messages that the log holds." },
					"min_level": { "type": "string", "enum": [ "trace", "info", "warning", "error" ], "description": "The lowest level of the messages. Defaults to info." },
					"limit": { "type": "integer", "minimum": 1, "maximum": 1000, "description": "The most messages to give back: the newest ones. Defaults to 200." }
				},
				"additionalProperties": false
			})json"),
			.ReadOnly = true,
			.Call = [](const Json& arguments)
			{
				// Without 'since', everything that the log still holds.
				const bool hasSince = arguments.contains("since");
				const LogExcerpt excerpt = Log::GetHistorySince(hasSince ? arguments.at("since").get<uint64_t>() : 0);

				const LogLevel minimum = ParseLevel(arguments.value("min_level", std::string("info")));
				std::vector<const LogMessage*> matching;
				for (const LogMessage& message : excerpt.Messages)
				{
					if (message.Level >= minimum)
						matching.push_back(&message);
				}

				const size_t limit = arguments.value("limit", (uint64_t)LogTools::DefaultLimit);
				const size_t first = matching.size() - std::min(limit, matching.size());
				Json messages = Json::array();
				for (size_t i = first; i < matching.size(); i++)
				{
					Json json;
					json["level"] = GetLevelName(matching[i]->Level);
					json["source"] = matching[i]->Logger == "STRATA" ? "engine" : "application";
					json["text"] = matching[i]->Message;
					messages.push_back(std::move(json));
				}

				Json result;
				result["next"] = excerpt.End;
				result["messages"] = std::move(messages);
				result["omitted"] = first;
				result["complete"] = !hasSince || excerpt.Missing == 0;
				return EditorAutomation::JsonResult(result);
			}
		});
	}

}

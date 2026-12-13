#include "Editor/Automation/AgentBridge.h"

#include "Editor/Automation/AgentEndpoint.h"
#include "Editor/Automation/LocalChannel.h"

#include <Strata/Core/Log.h>
#include <Strata/Core/StdioChannel.h>

#include <optional>
#include <string>

namespace Strata {

	int AgentBridge::Run(uint16_t port, std::string_view token)
	{
		const Scope<LocalChannel> editor = LocalChannel::Connect(port);
		if (!editor)
		{
			ST_ERROR("No editor listens on port {0} of this computer: start Claude Code from the terminal of the editor again", port);
			return 1;
		}

		const std::optional<std::string> answer = editor->Send(token) ? editor->Receive(AgentEndpoint::HandshakeTime) : std::nullopt;
		if (answer == AgentEndpoint::Busy)
		{
			ST_ERROR("Another agent is connected to the editor on port {0}: one at a time can be", port);
			return 1;
		}
		if (answer != AgentEndpoint::Accepted)
		{
			ST_ERROR("The program on port {0} of this computer did not let the agent in: it is no editor, or the token is not that of the editor", port);
			return 1;
		}

		// The agent waits at most PollTime for its messages to go on, while the bridge waits for
		// the editor.
		StdioChannel agent;
		bool inputEnded = false;
		while (true)
		{
			while (const std::optional<std::string> message = agent.TryReceive())
			{
				if (!editor->Send(*message))
				{
					ST_ERROR("The connection to the editor was lost");
					return 1;
				}
			}
			if (!inputEnded && agent.IsClosed())
			{
				// The editor answers what came, and closes the connection then.
				inputEnded = true;
				editor->FinishSending();
			}

			if (const std::optional<std::string> response = editor->Receive(PollTime))
			{
				if (!agent.Send(*response))
				{
					ST_ERROR("The agent no longer reads what the editor answers");
					return 1;
				}
			}
			else if (editor->IsClosed())
			{
				if (inputEnded)
					return 0;
				ST_ERROR("The editor closed the connection, as it does when it closes");
				return 1;
			}
		}
	}

}

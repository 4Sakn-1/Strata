#include "Editor/Automation/AgentEndpoint.h"

#include "Editor/Automation/EditorAutomation.h"
#include "Editor/Automation/LocalChannel.h"
#include "Editor/Automation/LocalListener.h"
#include "Editor/EditorLayer.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/Log.h>

#include <array>
#include <optional>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <bcrypt.h>
#else
	#include <unistd.h>
	#if __has_include(<sys/random.h>)
		#include <sys/random.h>
	#endif
#endif

namespace Strata {

	namespace {

		// How many random bytes a token holds.
		constexpr size_t c_TokenBytes = 32;

		// A token from the random numbers of the system, which are fit for secrets, or empty
		// when they cannot be had.
		std::string MakeToken()
		{
			std::array<uint8_t, c_TokenBytes> bytes;
#ifdef ST_PLATFORM_WINDOWS
			if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, bytes.data(), (ULONG)bytes.size(), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
				return {};
#else
			if (getentropy(bytes.data(), bytes.size()) != 0)
				return {};
#endif
			constexpr char c_Digits[] = "0123456789abcdef";
			std::string token;
			for (const uint8_t byte : bytes)
			{
				token += c_Digits[byte >> 4];
				token += c_Digits[byte & 0x0F];
			}
			return token;
		}

		// Whether @p line is @p token, taking as long whatever the line holds, so that how
		// long the answer takes says nothing about the token.
		bool IsToken(std::string_view line, std::string_view token)
		{
			uint8_t difference = line.size() == token.size() ? 0 : 1;
			for (size_t i = 0; i < token.size(); i++)
				difference |= (uint8_t)(token[i] ^ (i < line.size() ? line[i] : 0));
			return difference == 0;
		}

	}

	AgentEndpoint::AgentEndpoint(EditorLayer& editor)
		: m_Editor(editor)
	{
	}

	AgentEndpoint::~AgentEndpoint() = default;

	bool AgentEndpoint::Open()
	{
		if (m_Listener)
			return true;

		std::string token = MakeToken();
		if (token.empty())
		{
			ST_ERROR("Agents cannot reach the editor: the system gave no random numbers for the token that lets them in");
			return false;
		}

		m_Listener = LocalListener::Listen();
		if (!m_Listener)
		{
			ST_ERROR("Agents cannot reach the editor: it cannot listen for them");
			return false;
		}

		m_Token = std::move(token);
		ST_INFO("The editor listens for agents on port {0} of this computer", m_Listener->GetPort());
		return true;
	}

	bool AgentEndpoint::IsOpen() const
	{
		return m_Listener != nullptr;
	}

	uint16_t AgentEndpoint::GetPort() const
	{
		return m_Listener ? m_Listener->GetPort() : 0;
	}

	void AgentEndpoint::Serve()
	{
		if (!m_Listener)
			return;

		// The messages of the agent come first: an agent that has gone makes room for the
		// next one.
		Application& application = Application::Get();
		const auto start = std::chrono::steady_clock::now();
		while (m_Agent && application.IsRunning())
		{
			// The next message waits until the answers before it are sent, so that what waits
			// for the agent stays small.
			if (!m_Agent->Flush(std::chrono::milliseconds(0)) && m_Agent->GetPendingOutput() > 0)
			{
				if (m_Agent->GetStallTime() >= StallTime)
				{
					ST_WARN("The agent took nothing of what the editor answered for {0} seconds, and was let go", StallTime.count());
					Disconnect();
				}
				break;
			}

			const std::optional<std::string> message = m_Agent->TryReceive();
			if (!message)
			{
				if (m_Agent->IsClosed())
					Disconnect();
				break;
			}

			LocalChannel& agent = *m_Agent;
			const auto send = [&agent](std::string_view response) { return agent.Send(response); };
			if (!m_Automation->HandleMessage(*message, send))
				Disconnect();
			if (std::chrono::steady_clock::now() - start >= ServeTime)
				break;
		}

		AcceptConnections();
	}

	void AgentEndpoint::AcceptConnections()
	{
		// Until a connection has sent the token, it can send no more than the token.
		while (Scope<LocalChannel> channel = m_Listener->TryAccept(MaxTokenLineLength))
		{
			// A program that floods the endpoint with connections that send nothing does not
			// keep others out for long: the waiting ones are closed in HandshakeTime.
			if (m_Waiting.size() < MaxWaitingConnections)
				m_Waiting.push_back({ std::move(channel), std::chrono::steady_clock::now() + HandshakeTime });
		}

		const auto now = std::chrono::steady_clock::now();
		for (auto it = m_Waiting.begin(); it != m_Waiting.end();)
		{
			LocalChannel& channel = *it->Channel;
			const std::optional<std::string> line = channel.TryReceive();
			if (!line)
			{
				if (channel.IsClosed() || now >= it->Deadline)
					it = m_Waiting.erase(it);
				else
					++it;
				continue;
			}

			if (!IsToken(*line, m_Token))
			{
				ST_WARN("A program that does not know the token of the editor connected to it, and was turned away");
			}
			else if (m_Agent)
			{
				channel.Send(Busy);
			}
			else if (channel.Send(Accepted))
			{
				channel.SetMaxLineLength(LocalChannel::DefaultMaxLineLength);
				m_Agent = std::move(it->Channel);
				m_Automation = CreateScope<EditorAutomation>(m_Editor, EditorAutomation::Sharing::WithUser);
				ST_INFO("An agent connected to the editor");
			}
			it = m_Waiting.erase(it);
		}
	}

	void AgentEndpoint::Disconnect()
	{
		m_Automation.reset();
		m_Agent.reset();
		ST_INFO("The agent disconnected from the editor");

		// No tools come any more that would move the game on.
		if (m_Editor.DoesGameWaitForTools())
			m_Editor.SetGameWaitsForTools(false);
	}

}

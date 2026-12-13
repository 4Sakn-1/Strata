#include "Editor/Automation/LocalChannel.h"

#include <Strata/Core/Assert.h>
#include <Strata/Core/Log.h>

#include <algorithm>
#include <mutex>
#include <system_error>

#ifdef ST_PLATFORM_WINDOWS
	#include <winsock2.h>
	#include <ws2tcpip.h>
#else
	#include <arpa/inet.h>
	#include <cerrno>
	#include <fcntl.h>
	#include <netinet/in.h>
	#include <netinet/tcp.h>
	#include <poll.h>
	#include <sys/socket.h>
	#include <unistd.h>
#endif

namespace Strata {

	namespace {

#ifdef ST_PLATFORM_WINDOWS
		using NativeSocket = SOCKET;
#else
		using NativeSocket = int;
#endif

		// How much is read at a time.
		constexpr size_t c_ReadSize = 64 * 1024;

		NativeSocket ToNative(intptr_t socket)
		{
			return (NativeSocket)socket;
		}

		int GetLastSocketError()
		{
#ifdef ST_PLATFORM_WINDOWS
			return WSAGetLastError();
#else
			return errno;
#endif
		}

		// Whether a call failed only because it would have had to wait.
		bool WouldWait(int error)
		{
#ifdef ST_PLATFORM_WINDOWS
			return error == WSAEWOULDBLOCK;
#else
			return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
#endif
		}

		// Waits up to @p time for @p socket to have what @p events name. Returns whether it has.
		bool Wait(intptr_t socket, short events, std::chrono::milliseconds time)
		{
			pollfd entry = {};
			entry.fd = ToNative(socket);
			entry.events = events;
			const int timeout = (int)std::clamp<int64_t>(time.count(), 0, INT32_MAX);
#ifdef ST_PLATFORM_WINDOWS
			return WSAPoll(&entry, 1, timeout) > 0;
#else
			return poll(&entry, 1, timeout) > 0;
#endif
		}

		// Sends without the signal that POSIX systems raise for a connection that is gone.
		int SendSome(intptr_t socket, const char* data, size_t size)
		{
			const int length = (int)std::min<size_t>(size, INT32_MAX);
#if defined(ST_PLATFORM_WINDOWS)
			return send(ToNative(socket), data, length, 0);
#elif defined(MSG_NOSIGNAL)
			return (int)send(ToNative(socket), data, (size_t)length, MSG_NOSIGNAL);
#else
			// macOS has the option of the socket instead (see PrepareSocket).
			return (int)send(ToNative(socket), data, (size_t)length, 0);
#endif
		}

	}

	bool LocalChannel::InitializeSockets()
	{
#ifdef ST_PLATFORM_WINDOWS
		// Winsock stays ready until the process ends.
		static const int s_Result = []
		{
			WSADATA data;
			return WSAStartup(MAKEWORD(2, 2), &data);
		}();
		static std::once_flag s_Reported;
		if (s_Result != 0)
		{
			std::call_once(s_Reported, [] { ST_CORE_ERROR("The sockets of the system cannot be used: {0}", std::system_category().message(s_Result)); });
			return false;
		}
#endif
		return true;
	}

	intptr_t LocalChannel::OpenSocket()
	{
#ifdef ST_PLATFORM_WINDOWS
		const SOCKET socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
		return socket == INVALID_SOCKET ? -1 : (intptr_t)socket;
#elif defined(SOCK_CLOEXEC)
		return ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
#else
		const int socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (socket >= 0 && fcntl(socket, F_SETFD, FD_CLOEXEC) != 0)
		{
			close(socket);
			return -1;
		}
		return socket;
#endif
	}

	bool LocalChannel::PrepareSocket(intptr_t socket)
	{
		// Messages are small and answered at once: they go out as they are sent.
		const int on = 1;
		setsockopt(ToNative(socket), IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof(on));
#ifdef ST_PLATFORM_WINDOWS
		// Connections that a listener took inherit what it has, but not on every system.
		SetHandleInformation((HANDLE)socket, HANDLE_FLAG_INHERIT, 0);
		u_long nonBlocking = 1;
		return ioctlsocket(ToNative(socket), FIONBIO, &nonBlocking) == 0;
#else
	#ifdef SO_NOSIGPIPE
		setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
	#endif
		const int descriptorFlags = fcntl((int)socket, F_GETFD);
		if (descriptorFlags < 0 || fcntl((int)socket, F_SETFD, descriptorFlags | FD_CLOEXEC) != 0)
			return false;
		const int flags = fcntl((int)socket, F_GETFL);
		return flags >= 0 && fcntl((int)socket, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
	}

	void LocalChannel::CloseSocket(intptr_t socket)
	{
#ifdef ST_PLATFORM_WINDOWS
		closesocket(ToNative(socket));
#else
		close((int)socket);
#endif
	}

	std::string LocalChannel::DescribeLastError()
	{
		return std::system_category().message(GetLastSocketError());
	}

	Scope<LocalChannel> LocalChannel::Connect(uint16_t port, size_t maxLineLength)
	{
		ST_CORE_VERIFY(maxLineLength > 0, "A channel has to take lines of at least one byte");
		if (!InitializeSockets())
			return nullptr;

		const intptr_t socket = OpenSocket();
		if (socket < 0)
		{
			ST_CORE_ERROR("Could not make a socket to connect to port {0} of this computer: {1}", port, DescribeLastError());
			return nullptr;
		}

		sockaddr_in address = {};
		address.sin_family = AF_INET;
		address.sin_port = htons(port);
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		// The loopback interface answers at once: the connection is made before the socket
		// stops waiting.
		if (connect(ToNative(socket), (const sockaddr*)&address, sizeof(address)) != 0)
		{
			ST_CORE_ERROR("Could not connect to port {0} of this computer: {1}", port, DescribeLastError());
			CloseSocket(socket);
			return nullptr;
		}
		if (!PrepareSocket(socket))
		{
			ST_CORE_ERROR("Could not prepare the connection to port {0} of this computer: {1}", port, DescribeLastError());
			CloseSocket(socket);
			return nullptr;
		}

		return Scope<LocalChannel>(new LocalChannel(socket, maxLineLength));
	}

	LocalChannel::LocalChannel(intptr_t connection, size_t maxLineLength)
		: m_Socket(connection), m_MaxLineLength(maxLineLength)
	{
		ST_CORE_VERIFY(maxLineLength > 0, "A channel has to take lines of at least one byte");
	}

	LocalChannel::~LocalChannel()
	{
		Close();
	}

	void LocalChannel::Close()
	{
		if (m_Socket >= 0)
			CloseSocket(m_Socket);
		m_Socket = -1;
		m_ReadEnded = true;
		// What waits can go nowhere any more.
		m_Output.clear();
		m_OutputSent = 0;
	}

	std::optional<std::string> LocalChannel::TakeLine()
	{
		while (true)
		{
			const size_t end = m_Input.find('\n', m_Searched);
			if (end == std::string::npos)
			{
				m_Searched = m_Input.size();
				if (m_Input.size() > m_MaxLineLength)
				{
					ST_CORE_ERROR("A connection sent a line longer than {0} bytes, and is closed", m_MaxLineLength);
					m_Input.clear();
					m_Searched = 0;
					Close();
					return std::nullopt;
				}
				if (!m_ReadEnded || m_Input.empty())
					return std::nullopt;

				// The last line can end with the connection.
				std::string line = std::move(m_Input);
				m_Input.clear();
				m_Searched = 0;
				if (line.ends_with('\r'))
					line.pop_back();
				if (line.empty())
					return std::nullopt;
				return line;
			}

			std::string line = m_Input.substr(0, end);
			m_Input.erase(0, end + 1);
			m_Searched = 0;
			if (line.ends_with('\r'))
				line.pop_back();
			if (line.size() > m_MaxLineLength)
			{
				ST_CORE_ERROR("A connection sent a line longer than {0} bytes, and is closed", m_MaxLineLength);
				m_Input.clear();
				Close();
				return std::nullopt;
			}
			if (!line.empty())
				return line;
		}
	}

	bool LocalChannel::Read(std::chrono::milliseconds time)
	{
		const auto deadline = std::chrono::steady_clock::now() + time;
		char buffer[c_ReadSize];
		while (m_Socket >= 0 && !m_ReadEnded)
		{
			SendPending();
			if (m_Socket < 0)
				break;

			const int received = (int)recv(ToNative(m_Socket), buffer, (int)sizeof(buffer), 0);
			if (received > 0)
			{
				m_Input.append(buffer, (size_t)received);
				// Lines are read as they are taken, so that what waits stays small.
				if (m_Input.find('\n', m_Searched) != std::string::npos || m_Input.size() > m_MaxLineLength)
					return true;
				continue;
			}

			// The other side finished sending, or the connection failed: what came is all there
			// is. A connection that failed is closed.
			if (received == 0)
			{
				m_ReadEnded = true;
				return !m_Input.empty();
			}
			if (!WouldWait(GetLastSocketError()))
			{
				Close();
				return !m_Input.empty();
			}

			const auto now = std::chrono::steady_clock::now();
			if (now >= deadline)
				return false;
			// What waits to be sent goes while the channel waits for what comes.
			const short events = (short)(POLLIN | (GetPendingOutput() > 0 ? POLLOUT : 0));
			Wait(m_Socket, events, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now) + std::chrono::milliseconds(1));
		}
		return false;
	}

	std::optional<std::string> LocalChannel::TryReceive()
	{
		SendPending();
		if (std::optional<std::string> line = TakeLine())
			return line;
		Read(std::chrono::milliseconds(0));
		return TakeLine();
	}

	std::optional<std::string> LocalChannel::Receive(std::chrono::milliseconds time)
	{
		const auto deadline = std::chrono::steady_clock::now() + time;
		while (true)
		{
			SendPending();
			if (std::optional<std::string> line = TakeLine())
				return line;
			const auto now = std::chrono::steady_clock::now();
			if (now >= deadline)
				return TakeLine();
			if (m_ReadEnded)
			{
				// Nothing more comes, but what waits can still go.
				if (GetPendingOutput() > 0 && m_Socket >= 0)
					Flush(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now));
				return TakeLine();
			}
			Read(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now));
		}
	}

	bool LocalChannel::IsClosed() const
	{
		return m_ReadEnded && m_Input.find_first_not_of("\r\n") == std::string::npos;
	}

	void LocalChannel::SetMaxLineLength(size_t maxLineLength)
	{
		ST_CORE_VERIFY(maxLineLength > 0, "A channel has to take lines of at least one byte");
		m_MaxLineLength = maxLineLength;
	}

	bool LocalChannel::Send(std::string_view message)
	{
		if (m_Socket < 0 || m_FinishRequested)
			return false;

		if (GetPendingOutput() == 0)
			m_OutputMoved = std::chrono::steady_clock::now();
		m_Output += message;
		m_Output += '\n';
		SendPending();
		return m_Socket >= 0;
	}

	void LocalChannel::SendPending()
	{
		while (m_Socket >= 0 && GetPendingOutput() > 0)
		{
			const int count = SendSome(m_Socket, m_Output.data() + m_OutputSent, GetPendingOutput());
			if (count > 0)
			{
				m_OutputSent += (size_t)count;
				m_OutputMoved = std::chrono::steady_clock::now();
				continue;
			}
			if (count < 0 && WouldWait(GetLastSocketError()))
				break;

			// The other side takes nothing any more: the connection failed.
			Close();
			return;
		}

		// What was sent makes room, not too often for large messages.
		if (GetPendingOutput() == 0)
		{
			m_Output.clear();
			m_OutputSent = 0;
		}
		else if (m_OutputSent > c_ReadSize && m_OutputSent > m_Output.size() / 2)
		{
			m_Output.erase(0, m_OutputSent);
			m_OutputSent = 0;
		}

		if (m_FinishRequested && !m_Finished && m_Socket >= 0 && GetPendingOutput() == 0)
		{
			m_Finished = true;
#ifdef ST_PLATFORM_WINDOWS
			shutdown(ToNative(m_Socket), SD_SEND);
#else
			shutdown((int)m_Socket, SHUT_WR);
#endif
		}
	}

	bool LocalChannel::Flush(std::chrono::milliseconds time)
	{
		const auto deadline = std::chrono::steady_clock::now() + time;
		while (true)
		{
			SendPending();
			if (m_Socket < 0)
				return false;
			if (GetPendingOutput() == 0)
				return true;
			const auto now = std::chrono::steady_clock::now();
			if (now >= deadline)
				return false;
			Wait(m_Socket, POLLOUT, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now) + std::chrono::milliseconds(1));
		}
	}

	std::chrono::steady_clock::duration LocalChannel::GetStallTime() const
	{
		if (GetPendingOutput() == 0)
			return std::chrono::steady_clock::duration::zero();
		return std::chrono::steady_clock::now() - m_OutputMoved;
	}

	void LocalChannel::FinishSending()
	{
		m_FinishRequested = true;
		SendPending();
	}

}

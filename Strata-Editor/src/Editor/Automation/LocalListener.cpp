#include "Editor/Automation/LocalListener.h"

#include <Strata/Core/Log.h>

#ifdef ST_PLATFORM_WINDOWS
	#include <winsock2.h>
	#include <ws2tcpip.h>
#else
	#include <arpa/inet.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
#endif

namespace Strata {

	namespace {

#ifdef ST_PLATFORM_WINDOWS
		using NativeSocket = SOCKET;
		using AddressLength = int;
#else
		using NativeSocket = int;
		using AddressLength = socklen_t;
#endif

	}

	Scope<LocalListener> LocalListener::Listen()
	{
		if (!LocalChannel::InitializeSockets())
			return nullptr;

		const intptr_t socket = LocalChannel::OpenSocket();
		if (socket < 0)
		{
			ST_CORE_ERROR("Could not make a socket to listen on: {0}", LocalChannel::DescribeLastError());
			return nullptr;
		}

		const NativeSocket native = (NativeSocket)socket;
#ifdef ST_PLATFORM_WINDOWS
		// No other program can take the port over while the listener has it.
		const BOOL exclusive = TRUE;
		setsockopt(native, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&exclusive, sizeof(exclusive));
#endif

		sockaddr_in address = {};
		address.sin_family = AF_INET;
		address.sin_port = 0;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		AddressLength length = sizeof(address);
		if (bind(native, (const sockaddr*)&address, sizeof(address)) != 0 || listen(native, SOMAXCONN) != 0
			|| getsockname(native, (sockaddr*)&address, &length) != 0 || !LocalChannel::PrepareSocket(socket))
		{
			ST_CORE_ERROR("Could not listen on the loopback interface of this computer: {0}", LocalChannel::DescribeLastError());
			LocalChannel::CloseSocket(socket);
			return nullptr;
		}

		return Scope<LocalListener>(new LocalListener(socket, ntohs(address.sin_port)));
	}

	LocalListener::LocalListener(intptr_t socket, uint16_t port)
		: m_Socket(socket), m_Port(port)
	{
	}

	LocalListener::~LocalListener()
	{
		LocalChannel::CloseSocket(m_Socket);
	}

	Scope<LocalChannel> LocalListener::TryAccept(size_t maxLineLength)
	{
		// Connections that failed before they were taken are passed over.
		while (true)
		{
#ifdef ST_PLATFORM_WINDOWS
			const SOCKET accepted = accept((NativeSocket)m_Socket, nullptr, nullptr);
			if (accepted == INVALID_SOCKET)
				return nullptr;
			const intptr_t connection = (intptr_t)accepted;
#else
	#ifdef SOCK_CLOEXEC
			// No program that another thread starts meanwhile inherits the connection.
			const int connection = accept4((NativeSocket)m_Socket, nullptr, nullptr, SOCK_CLOEXEC);
	#else
			const int connection = accept((NativeSocket)m_Socket, nullptr, nullptr);
	#endif
			if (connection < 0)
				return nullptr;
#endif
			if (LocalChannel::PrepareSocket(connection))
				return Scope<LocalChannel>(new LocalChannel(connection, maxLineLength));
			LocalChannel::CloseSocket(connection);
		}
	}

}

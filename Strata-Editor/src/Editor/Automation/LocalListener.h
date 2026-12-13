#pragma once

#include "Editor/Automation/LocalChannel.h"

#include <Strata/Core/Base.h>

#include <cstddef>
#include <cstdint>

namespace Strata {

	/// Takes the connections that programs of the computer make to a port of the loopback
	/// interface, which the system chooses, as channels of lines (see LocalChannel). Any
	/// program of the computer can connect: what comes over a connection proves who made it.
	class LocalListener
	{
	public:
		/// Listens on a free port of the loopback interface. Returns null and logs an error
		/// when it cannot.
		static Scope<LocalListener> Listen();

		~LocalListener();

		LocalListener(const LocalListener&) = delete;
		LocalListener& operator=(const LocalListener&) = delete;

		/// The port that programs connect to.
		uint16_t GetPort() const { return m_Port; }

		/// The next connection that a program made, as a channel that takes lines up to
		/// @p maxLineLength bytes long, or null when none is waiting. Does not wait.
		Scope<LocalChannel> TryAccept(size_t maxLineLength = LocalChannel::DefaultMaxLineLength);
	private:
		LocalListener(intptr_t socket, uint16_t port);
	private:
		intptr_t m_Socket;
		uint16_t m_Port;
	};

}

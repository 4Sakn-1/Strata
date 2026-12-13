#include "TestUtils.h"

#include <Editor/Automation/LocalChannel.h>
#include <Editor/Automation/LocalListener.h>

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// Far longer than the loopback interface takes, also on busy machines.
	constexpr std::chrono::seconds c_Patience{ 10 };

	// The connection that @p listener takes next, or null when none comes in time.
	Scope<LocalChannel> WaitForConnection(LocalListener& listener, size_t maxLineLength = LocalChannel::DefaultMaxLineLength)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (std::chrono::steady_clock::now() < deadline)
		{
			if (Scope<LocalChannel> channel = listener.TryAccept(maxLineLength))
				return channel;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return nullptr;
	}

	// A connected pair of channels: one that connected and one that a listener took.
	struct ChannelPair
	{
		Scope<LocalListener> Listener;
		Scope<LocalChannel> Client;
		Scope<LocalChannel> Server;
	};

	ChannelPair Connect(size_t serverMaxLineLength = LocalChannel::DefaultMaxLineLength)
	{
		ChannelPair pair;
		pair.Listener = LocalListener::Listen();
		REQUIRE(pair.Listener);
		pair.Client = LocalChannel::Connect(pair.Listener->GetPort());
		REQUIRE(pair.Client);
		pair.Server = WaitForConnection(*pair.Listener, serverMaxLineLength);
		REQUIRE(pair.Server);
		return pair;
	}

	// The next line that @p receiver gets from @p sender, which lets its connection take what
	// waits in it meanwhile, as the endpoint and the bridge do between their reads: a line
	// longer than the connection takes at once waits in the channel that sent it.
	std::optional<std::string> ReceiveFrom(LocalChannel& sender, LocalChannel& receiver)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (std::chrono::steady_clock::now() < deadline)
		{
			sender.Flush(std::chrono::milliseconds(0));
			if (std::optional<std::string> line = receiver.Receive(std::chrono::milliseconds(10)))
				return line;
		}
		return std::nullopt;
	}

}

TEST_CASE("Local channels carry lines both ways", "[automation][localchannel]")
{
	const ScopedErrorCounter errors;
	ChannelPair pair = Connect();
	CHECK(pair.Listener->GetPort() > 0);

	CHECK(pair.Client->Send("{\"jsonrpc\":\"2.0\"}"));
	CHECK(pair.Client->Send("Grüße ✓"));
	CHECK(pair.Server->Receive(c_Patience) == "{\"jsonrpc\":\"2.0\"}");
	CHECK(pair.Server->Receive(c_Patience) == "Grüße ✓");

	// Long lines come whole, however the connection splits them.
	const std::string longLine(3 * 1024 * 1024 + 17, 'x');
	CHECK(pair.Server->Send(longLine));
	CHECK(pair.Server->Send("after"));
	CHECK(ReceiveFrom(*pair.Server, *pair.Client) == longLine);
	CHECK(ReceiveFrom(*pair.Server, *pair.Client) == "after");

	// Empty lines carry nothing.
	CHECK(pair.Client->Send(""));
	CHECK(pair.Client->Send("last"));
	CHECK(pair.Server->Receive(c_Patience) == "last");

	CHECK_FALSE(pair.Client->IsClosed());
	CHECK_FALSE(pair.Server->IsClosed());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Local channels wait for lines only as long as they are told", "[automation][localchannel]")
{
	ChannelPair pair = Connect();
	CHECK_FALSE(pair.Server->TryReceive());

	const auto start = std::chrono::steady_clock::now();
	CHECK_FALSE(pair.Server->Receive(std::chrono::milliseconds(100)));
	const auto waited = std::chrono::steady_clock::now() - start;
	CHECK(waited >= std::chrono::milliseconds(100));
	CHECK(waited < c_Patience);
	CHECK_FALSE(pair.Server->IsClosed());

	// A line that comes while it waits ends the wait.
	std::thread sender([&pair]
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		pair.Client->Send("late");
	});
	CHECK(pair.Server->Receive(c_Patience) == "late");
	sender.join();
}

TEST_CASE("Local channels close when the other side has finished sending", "[automation][localchannel]")
{
	ChannelPair pair = Connect();
	CHECK(pair.Client->Send("one"));
	CHECK(pair.Client->Send("two"));
	pair.Client->FinishSending();

	// What came before is received first, and the other side still hears from it.
	CHECK(pair.Server->Receive(c_Patience) == "one");
	CHECK_FALSE(pair.Server->IsClosed());
	CHECK(pair.Server->Receive(c_Patience) == "two");
	CHECK_FALSE(pair.Server->Receive(c_Patience));
	CHECK(pair.Server->IsClosed());
	CHECK(pair.Server->Send("answer"));
	CHECK(pair.Client->Receive(c_Patience) == "answer");

	// Once the other side is gone, nothing more comes.
	pair.Server.reset();
	CHECK_FALSE(pair.Client->Receive(c_Patience));
	CHECK(pair.Client->IsClosed());
}

TEST_CASE("Local channels close when the other side is gone", "[automation][localchannel]")
{
	ChannelPair pair = Connect();
	CHECK(pair.Server->Send("bye"));
	pair.Server.reset();
	CHECK(pair.Client->Receive(c_Patience) == "bye");
	CHECK_FALSE(pair.Client->Receive(c_Patience));
	CHECK(pair.Client->IsClosed());
	CHECK_FALSE(pair.Client->TryReceive());

	// Lines to a side that is gone do not reach it, at the latest once the connection knows.
	bool sent = true;
	for (int i = 0; i < 100 && sent; i++)
		sent = pair.Client->Send("anyone?");
	CHECK_FALSE(sent);
}

TEST_CASE("Local channels close after lines longer than they take", "[automation][localchannel]")
{
	ChannelPair pair = Connect(16);

	// A line as long as the channel takes comes.
	CHECK(pair.Client->Send(std::string(16, 'a')));
	CHECK(pair.Server->Receive(c_Patience) == std::string(16, 'a'));

	const ScopedErrorCounter errors;
	CHECK(pair.Client->Send(std::string(17, 'b')));
	CHECK(pair.Client->Send("short"));
	CHECK_FALSE(pair.Server->Receive(c_Patience));
	CHECK(pair.Server->IsClosed());
	CHECK(errors.GetErrorCount() == 1);
	CHECK_FALSE(pair.Server->Send("too late"));
}

TEST_CASE("Local channels never wait to send, so that two sides that send at once do not wait for each other", "[automation][localchannel]")
{
	ChannelPair pair = Connect();

	// Both sides send until the connection holds no more of what either sends, as blocking
	// sends would wait for each other forever.
	const std::string fromClient(1024 * 1024, 'c');
	const std::string fromServer(1024 * 1024, 's');
	int clientSent = 0;
	int serverSent = 0;
	while ((pair.Client->GetPendingOutput() == 0 || pair.Server->GetPendingOutput() == 0) && clientSent < 256)
	{
		REQUIRE(pair.Client->Send(fromClient));
		REQUIRE(pair.Server->Send(fromServer));
		clientSent++;
		serverSent++;
	}
	REQUIRE(pair.Client->GetPendingOutput() > 0);
	REQUIRE(pair.Server->GetPendingOutput() > 0);

	// Everything goes while the sides look for lines.
	int atClient = 0;
	int atServer = 0;
	bool wrong = false;
	const auto deadline = std::chrono::steady_clock::now() + c_Patience;
	while ((atClient < serverSent || atServer < clientSent) && std::chrono::steady_clock::now() < deadline)
	{
		if (const std::optional<std::string> line = pair.Client->TryReceive())
		{
			wrong = wrong || *line != fromServer;
			atClient++;
		}
		if (const std::optional<std::string> line = pair.Server->TryReceive())
		{
			wrong = wrong || *line != fromClient;
			atServer++;
		}
	}
	CHECK(atClient == serverSent);
	CHECK(atServer == clientSent);
	CHECK_FALSE(wrong);
	CHECK(pair.Client->GetPendingOutput() == 0);
	CHECK(pair.Server->GetPendingOutput() == 0);
}

TEST_CASE("Local channels keep what the other side does not take, and say for how long it took nothing", "[automation][localchannel]")
{
	ChannelPair pair = Connect();
	CHECK(pair.Client->GetStallTime() == std::chrono::steady_clock::duration::zero());
	CHECK(pair.Client->Flush(std::chrono::milliseconds(0)));

	// The server reads nothing until the connection holds no more.
	const std::string line(1024 * 1024, 'x');
	int sent = 0;
	while (pair.Client->GetPendingOutput() == 0 && sent < 256)
	{
		REQUIRE(pair.Client->Send(line));
		sent++;
	}
	REQUIRE(pair.Client->GetPendingOutput() > 0);
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	CHECK(pair.Client->GetStallTime() >= std::chrono::milliseconds(50));
	CHECK_FALSE(pair.Client->Flush(std::chrono::milliseconds(10)));

	// What waits goes before the end of what is sent, and nothing comes after it.
	pair.Client->FinishSending();
	CHECK_FALSE(pair.Client->Send("after the end"));

	int received = 0;
	bool wrong = false;
	const auto deadline = std::chrono::steady_clock::now() + c_Patience;
	while (!pair.Server->IsClosed() && std::chrono::steady_clock::now() < deadline)
	{
		pair.Client->Flush(std::chrono::milliseconds(0));
		if (const std::optional<std::string> message = pair.Server->TryReceive())
		{
			wrong = wrong || *message != line;
			received++;
		}
	}
	CHECK(received == sent);
	CHECK_FALSE(wrong);
	CHECK(pair.Server->IsClosed());
	CHECK(pair.Client->GetPendingOutput() == 0);
	CHECK(pair.Client->GetStallTime() == std::chrono::steady_clock::duration::zero());

	// The other way is still open.
	CHECK(pair.Server->Send("still here"));
	CHECK(pair.Client->Receive(c_Patience) == "still here");
}

TEST_CASE("Local channels take longer lines once they are told to", "[automation][localchannel]")
{
	ChannelPair pair = Connect(16);
	CHECK(pair.Client->Send(std::string(16, 'a')));
	CHECK(pair.Server->Receive(c_Patience) == std::string(16, 'a'));

	pair.Server->SetMaxLineLength(64);
	CHECK(pair.Client->Send(std::string(64, 'b')));
	CHECK(pair.Server->Receive(c_Patience) == std::string(64, 'b'));
	CHECK_FALSE(pair.Server->IsClosed());
	CHECK_THROWS_AS(pair.Server->SetMaxLineLength(0), AssertionException);
}

TEST_CASE("Local channels take lines as programs send them, in parts and without a last line break", "[automation][localchannel]")
{
	const Scope<LocalListener> listener = LocalListener::Listen();
	REQUIRE(listener);

	// A program of the computer that sends bytes as it likes: Python, which the build has.
	const std::filesystem::path directory = CreateCleanDirectory("Local-Channel-Parts");
	const std::filesystem::path script = directory / "Client.py";
	REQUIRE(FileSystem::WriteFileText(script,
		"import socket, sys, time\n"
		"with socket.create_connection(('127.0.0.1', int(sys.argv[1]))) as connection:\n"
		"    for part in (b'fir', b'st\\r', b'\\n\\nsec', b'ond\\nthird'):\n"
		"        connection.sendall(part)\n"
		"        time.sleep(0.05)\n"));

	std::optional<ProcessResult> result;
	std::thread client([&] { result = RunProcess(GetPythonExecutable(), { "-I", FileSystem::ToString(script), std::to_string(listener->GetPort()) }); });
	const Scope<LocalChannel> server = WaitForConnection(*listener);
	std::optional<std::string> first;
	std::optional<std::string> second;
	std::optional<std::string> third;
	if (server)
	{
		first = server->Receive(c_Patience);
		second = server->Receive(c_Patience);
		third = server->Receive(c_Patience);
	}
	client.join();

	REQUIRE(result);
	INFO("Python wrote:\n" << result->Output);
	CHECK(result->ExitCode == 0);
	REQUIRE(server);
	CHECK(first == "first");
	CHECK(second == "second");
	CHECK(third == "third");
	CHECK(server->IsClosed());
}

TEST_CASE("Local channels cannot connect where nothing listens", "[automation][localchannel]")
{
	// A port that a listener had, and gave back.
	uint16_t port = 0;
	{
		const Scope<LocalListener> listener = LocalListener::Listen();
		REQUIRE(listener);
		port = listener->GetPort();
		CHECK_FALSE(listener->TryAccept());
	}

	const ScopedErrorCounter errors;
	CHECK_FALSE(LocalChannel::Connect(port));
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("Local channels refuse to take lines of no length", "[automation][localchannel]")
{
	const Scope<LocalListener> listener = LocalListener::Listen();
	REQUIRE(listener);
	CHECK_THROWS_AS(LocalChannel::Connect(listener->GetPort(), 0), AssertionException);
}

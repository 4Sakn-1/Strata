#include "TestUtils.h"

#include <Strata/Core/Buffer.h>

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace Strata;

TEST_CASE("Buffer starts empty", "[core][buffer]")
{
	Buffer buffer;
	CHECK(buffer.Empty());
	CHECK(buffer.Size() == 0);
	CHECK(buffer.Data() == nullptr);
	CHECK_FALSE((bool)buffer);
	CHECK(buffer.AsSpan().empty());
	CHECK(buffer.AsStringView().empty());
}

TEST_CASE("Buffer allocates and zero-initializes", "[core][buffer]")
{
	Buffer buffer(64);
	REQUIRE(buffer.Size() == 64);
	REQUIRE(buffer.Data() != nullptr);
	CHECK((bool)buffer);

	buffer.ZeroInitialize();
	for (const uint8_t byte : buffer.AsSpan())
		CHECK(byte == 0);

	buffer.Allocate(0);
	CHECK(buffer.Empty());
	CHECK(buffer.Data() == nullptr);
}

TEST_CASE("Buffer copies data", "[core][buffer]")
{
	const std::array<uint8_t, 5> source = { 'h', 'e', 'l', 'l', 'o' };

	Buffer buffer = Buffer::Copy(source.data(), source.size());
	REQUIRE(buffer.Size() == 5);
	CHECK(buffer.Data() != source.data());
	CHECK(buffer.AsStringView() == "hello");

	Buffer fromSpan = Buffer::Copy(std::span<const uint8_t>(source));
	CHECK(fromSpan.AsStringView() == "hello");

	Buffer empty = Buffer::Copy(nullptr, 0);
	CHECK(empty.Empty());
}

TEST_CASE("Buffer moves ownership", "[core][buffer]")
{
	Buffer source(16);
	const uint8_t* data = source.Data();

	Buffer moved = std::move(source);
	CHECK(moved.Data() == data);
	CHECK(moved.Size() == 16);
	CHECK(source.Empty());
	CHECK(source.Data() == nullptr);

	Buffer assigned(4);
	assigned = std::move(moved);
	CHECK(assigned.Data() == data);
	CHECK(assigned.Size() == 16);
	CHECK(moved.Empty());
}

TEST_CASE("Buffer reinterprets its contents", "[core][buffer]")
{
	struct Header
	{
		uint32_t Magic;
		uint32_t Version;
	};

	Buffer buffer(sizeof(Header));
	buffer.As<Header>()->Magic = 0x53545241;
	buffer.As<Header>()->Version = 7;

	const Buffer& constBuffer = buffer;
	CHECK(constBuffer.As<Header>()->Magic == 0x53545241);
	CHECK(constBuffer.As<Header>()->Version == 7);
}

TEST_CASE("Buffer release frees the memory", "[core][buffer]")
{
	Buffer buffer(8);
	buffer.Release();
	CHECK(buffer.Empty());
	CHECK(buffer.Data() == nullptr);

	// Releasing twice is harmless.
	buffer.Release();
	CHECK(buffer.Empty());
}

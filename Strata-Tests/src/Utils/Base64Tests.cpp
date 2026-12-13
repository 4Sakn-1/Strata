#include <Strata/Utils/Base64.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace {

	std::span<const uint8_t> AsBytes(std::string_view text)
	{
		return std::span<const uint8_t>((const uint8_t*)text.data(), text.size());
	}

	std::optional<std::string> DecodeText(std::string_view text)
	{
		const std::optional<std::vector<uint8_t>> data = Base64::Decode(text);
		if (!data)
			return std::nullopt;
		return std::string(data->begin(), data->end());
	}

}

TEST_CASE("Base64 encodes the test vectors of RFC 4648", "[utils][base64]")
{
	CHECK(Base64::Encode(AsBytes("")) == "");
	CHECK(Base64::Encode(AsBytes("f")) == "Zg==");
	CHECK(Base64::Encode(AsBytes("fo")) == "Zm8=");
	CHECK(Base64::Encode(AsBytes("foo")) == "Zm9v");
	CHECK(Base64::Encode(AsBytes("foob")) == "Zm9vYg==");
	CHECK(Base64::Encode(AsBytes("fooba")) == "Zm9vYmE=");
	CHECK(Base64::Encode(AsBytes("foobar")) == "Zm9vYmFy");
}

TEST_CASE("Base64 decodes the test vectors of RFC 4648", "[utils][base64]")
{
	CHECK(DecodeText("") == "");
	CHECK(DecodeText("Zg==") == "f");
	CHECK(DecodeText("Zm8=") == "fo");
	CHECK(DecodeText("Zm9v") == "foo");
	CHECK(DecodeText("Zm9vYg==") == "foob");
	CHECK(DecodeText("Zm9vYmE=") == "fooba");
	CHECK(DecodeText("Zm9vYmFy") == "foobar");
}

TEST_CASE("Base64 takes text without padding or broken into lines", "[utils][base64]")
{
	CHECK(DecodeText("Zg") == "f");
	CHECK(DecodeText("Zm8") == "fo");
	CHECK(DecodeText("Zm9v\r\nYmFy\n") == "foobar");
	CHECK(DecodeText(" Zm9v Yg = = ") == "foob");
	CHECK(DecodeText("\t\n") == "");
}

TEST_CASE("Base64 refuses text that is no Base64", "[utils][base64]")
{
	CHECK_FALSE(Base64::Decode("Zm9v!"));
	CHECK_FALSE(Base64::Decode("Zm-v"));
	CHECK_FALSE(Base64::Decode("Zm_v"));
	// Padding belongs at the end, and fills a group of four.
	CHECK_FALSE(Base64::Decode("Zg==Zm8="));
	CHECK_FALSE(Base64::Decode("Zg="));
	CHECK_FALSE(Base64::Decode("Zg==="));
	CHECK_FALSE(Base64::Decode("Zm9v="));
	CHECK_FALSE(Base64::Decode("="));
	CHECK_FALSE(Base64::Decode("===="));
	CHECK_FALSE(Base64::Decode("Zm9v===="));
	// No bytes take one character of six bits.
	CHECK_FALSE(Base64::Decode("Z"));
	CHECK_FALSE(Base64::Decode("Zm9vY"));
}

TEST_CASE("Base64 gives back every byte it was given", "[utils][base64]")
{
	std::vector<uint8_t> data;
	for (int i = 0; i < 256; i++)
		data.push_back((uint8_t)i);

	for (size_t size = 0; size <= data.size(); size += 37)
	{
		const std::span<const uint8_t> part(data.data(), size);
		const std::string text = Base64::Encode(part);
		CHECK(text.size() == (size + 2) / 3 * 4);

		const std::optional<std::vector<uint8_t>> decoded = Base64::Decode(text);
		REQUIRE(decoded);
		CHECK(*decoded == std::vector<uint8_t>(part.begin(), part.end()));
	}

	const std::optional<std::vector<uint8_t>> all = Base64::Decode(Base64::Encode(data));
	REQUIRE(all);
	CHECK(*all == data);
}

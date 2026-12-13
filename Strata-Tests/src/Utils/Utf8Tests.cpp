#include <Strata/Utils/Utf8.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace Strata;

TEST_CASE("Utf8::Append encodes code points of every length", "[utils][utf8]")
{
	std::string text;

	Utf8::Append(text, U'A');
	CHECK(text == "A");

	Utf8::Append(text, 0xE9); // e with acute accent, 2 bytes
	CHECK(text == "A\xC3\xA9");

	Utf8::Append(text, 0x20AC); // euro sign, 3 bytes
	CHECK(text == "A\xC3\xA9\xE2\x82\xAC");

	Utf8::Append(text, 0x1F600); // emoji, 4 bytes
	CHECK(text == "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
}

TEST_CASE("Utf8::Append encodes the boundaries of each length", "[utils][utf8]")
{
	auto encode = [](char32_t codepoint)
	{
		std::string text;
		Utf8::Append(text, codepoint);
		return text;
	};

	CHECK(encode(0x00) == std::string(1, '\0'));
	CHECK(encode(0x7F) == "\x7F");
	CHECK(encode(0x80) == "\xC2\x80");
	CHECK(encode(0x7FF) == "\xDF\xBF");
	CHECK(encode(0x800) == "\xE0\xA0\x80");
	CHECK(encode(0xFFFF) == "\xEF\xBF\xBF");
	CHECK(encode(0x10000) == "\xF0\x90\x80\x80");
	CHECK(encode(0x10FFFF) == "\xF4\x8F\xBF\xBF");
}

TEST_CASE("Utf8::Append ignores values that are not Unicode scalar values", "[utils][utf8]")
{
	std::string text = "x";

	Utf8::Append(text, 0xD800);   // first surrogate
	Utf8::Append(text, 0xDFFF);   // last surrogate
	Utf8::Append(text, 0x110000); // past the end of Unicode
	Utf8::Append(text, 0xFFFFFFFF);

	CHECK(text == "x");
}

TEST_CASE("Utf8::DecodeNext walks through a string", "[utils][utf8]")
{
	const std::string text = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80z";
	size_t index = 0;

	CHECK(Utf8::DecodeNext(text, index) == U'A');
	CHECK(index == 1);
	CHECK(Utf8::DecodeNext(text, index) == 0xE9);
	CHECK(index == 3);
	CHECK(Utf8::DecodeNext(text, index) == 0x20AC);
	CHECK(index == 6);
	CHECK(Utf8::DecodeNext(text, index) == 0x1F600);
	CHECK(index == 10);
	CHECK(Utf8::DecodeNext(text, index) == U'z');
	CHECK(index == text.size());
}

TEST_CASE("Utf8::Decode round-trips with Append", "[utils][utf8]")
{
	const std::u32string codepoints = { 0x00, 0x41, 0x7F, 0x80, 0x7FF, 0x800, 0xD7FF, 0xE000, 0xFFFD, 0xFFFF, 0x10000, 0x10FFFF };

	std::string encoded;
	for (const char32_t codepoint : codepoints)
		Utf8::Append(encoded, codepoint);

	CHECK(Utf8::Decode(encoded) == codepoints);
	CHECK(Utf8::Decode("").empty());
	CHECK(Utf8::Decode("plain ASCII") == U"plain ASCII");
}

TEST_CASE("Utf8::Decode replaces invalid input and always terminates", "[utils][utf8]")
{
	const char32_t bad = Utf8::ReplacementCharacter;

	SECTION("a continuation byte without a lead byte")
	{
		CHECK(Utf8::Decode("a\x80z") == std::u32string({ U'a', bad, U'z' }));
	}

	SECTION("bytes that never appear in UTF-8")
	{
		CHECK(Utf8::Decode("\xFF") == std::u32string({ bad }));
		CHECK(Utf8::Decode("\xF8\x88\x80\x80\x80") == std::u32string({ bad, bad, bad, bad, bad }));
	}

	SECTION("a sequence cut off by the end of the string")
	{
		CHECK(Utf8::Decode("\xC3") == std::u32string({ bad }));
		CHECK(Utf8::Decode("\xE2\x82") == std::u32string({ bad, bad }));
		CHECK(Utf8::Decode("\xF0\x9F\x98") == std::u32string({ bad, bad, bad }));
	}

	SECTION("a sequence interrupted by another character")
	{
		// The lead byte is replaced; the character that follows is kept.
		CHECK(Utf8::Decode("\xC3" "A") == std::u32string({ bad, U'A' }));
		CHECK(Utf8::Decode("\xE2\x82" "A") == std::u32string({ bad, bad, U'A' }));
	}

	SECTION("overlong encodings")
	{
		// '/' encoded in two and three bytes, a classic way to smuggle characters past filters.
		CHECK(Utf8::Decode("\xC0\xAF") == std::u32string({ bad, bad }));
		CHECK(Utf8::Decode("\xE0\x80\xAF") == std::u32string({ bad, bad, bad }));
		CHECK(Utf8::Decode("\xF0\x80\x80\xAF") == std::u32string({ bad, bad, bad, bad }));
	}

	SECTION("encoded surrogates and values past U+10FFFF")
	{
		CHECK(Utf8::Decode("\xED\xA0\x80") == std::u32string({ bad, bad, bad }));
		CHECK(Utf8::Decode("\xF4\x90\x80\x80") == std::u32string({ bad, bad, bad, bad }));
	}

	SECTION("every single byte value decodes to something")
	{
		for (int byte = 0; byte < 256; byte++)
		{
			const std::string text(1, (char)byte);
			const std::u32string decoded = Utf8::Decode(text);
			REQUIRE(decoded.size() == 1);
			CHECK(decoded[0] == (byte < 0x80 ? (char32_t)byte : bad));
		}
	}
}

TEST_CASE("Utf8::IsValid tells UTF-8 from other bytes", "[utils][utf8]")
{
	CHECK(Utf8::IsValid(""));
	CHECK(Utf8::IsValid("plain text"));
	CHECK(Utf8::IsValid("\xC3\xBC \xE2\x82\xAC \xF0\x9F\x98\x80"));
	// The replacement character is a character like any other.
	CHECK(Utf8::IsValid("\xEF\xBF\xBD"));

	CHECK_FALSE(Utf8::IsValid("\xFF"));
	CHECK_FALSE(Utf8::IsValid("text \x80"));
	CHECK_FALSE(Utf8::IsValid("\xC3"));
	CHECK_FALSE(Utf8::IsValid("\xE2\x82"));
	CHECK_FALSE(Utf8::IsValid("\xC0\xAF"));
	CHECK_FALSE(Utf8::IsValid("\xED\xA0\x80"));
	CHECK_FALSE(Utf8::IsValid("\xF4\x90\x80\x80"));
	CHECK_FALSE(Utf8::IsValid(std::string_view("a\0\xFF", 3)));
	CHECK(Utf8::IsValid(std::string_view("a\0b", 3)));
}

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Strata::Utf8 {

	/// Code point returned for bytes that are not valid UTF-8 (the Unicode replacement character).
	inline constexpr char32_t ReplacementCharacter = 0xFFFD;

	/// Appends @p codepoint to @p text. Values that are not Unicode scalar values are ignored.
	void Append(std::string& text, char32_t codepoint);

	/// Decodes the code point starting at @p index and advances @p index past it.
	/// Invalid sequences yield ReplacementCharacter and advance by one byte, so decoding
	/// always terminates. @p index must be less than text.size().
	char32_t DecodeNext(std::string_view text, size_t& index);

	/// Decodes a whole string.
	std::u32string Decode(std::string_view text);

	/// Whether @p text is valid UTF-8 all through: no stray or missing continuation bytes,
	/// overlong encodings, surrogates or values past U+10FFFF.
	bool IsValid(std::string_view text);

}

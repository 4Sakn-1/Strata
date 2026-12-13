#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Base64 {

	/// The Base64 text of @p data (RFC 4648, with padding): how bytes travel in JSON, as the
	/// images and files that tools give and take do.
	std::string Encode(std::span<const uint8_t> data);

	/// The bytes that the Base64 text @p text stands for. Whitespace between the characters
	/// is skipped, as in text that was broken into lines, and the padding at the end may be
	/// left out. Returns no value when the text is no Base64: other characters, padding
	/// anywhere but at the end, or a length that no bytes have.
	std::optional<std::vector<uint8_t>> Decode(std::string_view text);

}

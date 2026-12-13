#include "stpch.h"
#include "Strata/Utils/Base64.h"

namespace Strata::Base64 {

	namespace {

		constexpr char c_Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

		// The value of a character of the alphabet, or -1.
		int GetValue(char character)
		{
			if (character >= 'A' && character <= 'Z')
				return character - 'A';
			if (character >= 'a' && character <= 'z')
				return character - 'a' + 26;
			if (character >= '0' && character <= '9')
				return character - '0' + 52;
			if (character == '+')
				return 62;
			if (character == '/')
				return 63;
			return -1;
		}

		bool IsWhitespace(char character)
		{
			return character == ' ' || character == '\t' || character == '\n' || character == '\r' || character == '\f' || character == '\v';
		}

	}

	std::string Encode(std::span<const uint8_t> data)
	{
		std::string text;
		text.reserve((data.size() + 2) / 3 * 4);

		size_t i = 0;
		for (; i + 3 <= data.size(); i += 3)
		{
			const uint32_t group = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8) | data[i + 2];
			text += c_Alphabet[(group >> 18) & 0x3F];
			text += c_Alphabet[(group >> 12) & 0x3F];
			text += c_Alphabet[(group >> 6) & 0x3F];
			text += c_Alphabet[group & 0x3F];
		}

		const size_t rest = data.size() - i;
		if (rest == 1)
		{
			const uint32_t group = (uint32_t)data[i] << 16;
			text += c_Alphabet[(group >> 18) & 0x3F];
			text += c_Alphabet[(group >> 12) & 0x3F];
			text += "==";
		}
		else if (rest == 2)
		{
			const uint32_t group = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8);
			text += c_Alphabet[(group >> 18) & 0x3F];
			text += c_Alphabet[(group >> 12) & 0x3F];
			text += c_Alphabet[(group >> 6) & 0x3F];
			text += '=';
		}

		return text;
	}

	std::optional<std::vector<uint8_t>> Decode(std::string_view text)
	{
		std::vector<uint8_t> data;
		data.reserve(text.size() / 4 * 3);

		uint32_t group = 0;
		size_t count = 0;
		size_t padding = 0;
		for (const char character : text)
		{
			if (IsWhitespace(character))
				continue;

			if (character == '=')
			{
				padding++;
				continue;
			}

			// Nothing but padding and whitespace may follow padding.
			const int value = GetValue(character);
			if (value < 0 || padding > 0)
				return std::nullopt;

			group = (group << 6) | (uint32_t)value;
			count++;
			if (count == 4)
			{
				data.push_back((uint8_t)(group >> 16));
				data.push_back((uint8_t)(group >> 8));
				data.push_back((uint8_t)group);
				group = 0;
				count = 0;
			}
		}

		// What is left holds one or two bytes, and the padding fills its group of four.
		if (count == 1 || (padding > 0 && (count < 2 || count + padding != 4)))
			return std::nullopt;

		if (count == 2)
		{
			data.push_back((uint8_t)(group >> 4));
		}
		else if (count == 3)
		{
			data.push_back((uint8_t)(group >> 10));
			data.push_back((uint8_t)(group >> 2));
		}

		return data;
	}

}

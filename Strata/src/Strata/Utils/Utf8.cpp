#include "stpch.h"
#include "Strata/Utils/Utf8.h"

namespace Strata::Utf8 {

	void Append(std::string& text, char32_t codepoint)
	{
		// Surrogates and values past U+10FFFF cannot be encoded.
		if (codepoint >= 0x110000 || (codepoint >= 0xD800 && codepoint <= 0xDFFF))
			return;

		if (codepoint < 0x80)
		{
			text += (char)codepoint;
		}
		else if (codepoint < 0x800)
		{
			text += (char)(0xC0 | (codepoint >> 6));
			text += (char)(0x80 | (codepoint & 0x3F));
		}
		else if (codepoint < 0x10000)
		{
			text += (char)(0xE0 | (codepoint >> 12));
			text += (char)(0x80 | ((codepoint >> 6) & 0x3F));
			text += (char)(0x80 | (codepoint & 0x3F));
		}
		else
		{
			text += (char)(0xF0 | (codepoint >> 18));
			text += (char)(0x80 | ((codepoint >> 12) & 0x3F));
			text += (char)(0x80 | ((codepoint >> 6) & 0x3F));
			text += (char)(0x80 | (codepoint & 0x3F));
		}
	}

	char32_t DecodeNext(std::string_view text, size_t& index)
	{
		const uint8_t lead = (uint8_t)text[index];

		size_t length = 0;
		char32_t codepoint = 0;
		char32_t minimum = 0;

		if (lead < 0x80)
		{
			index++;
			return lead;
		}
		else if ((lead & 0xE0) == 0xC0)
		{
			length = 2;
			codepoint = lead & 0x1F;
			minimum = 0x80;
		}
		else if ((lead & 0xF0) == 0xE0)
		{
			length = 3;
			codepoint = lead & 0x0F;
			minimum = 0x800;
		}
		else if ((lead & 0xF8) == 0xF0)
		{
			length = 4;
			codepoint = lead & 0x07;
			minimum = 0x10000;
		}
		else
		{
			index++;
			return ReplacementCharacter;
		}

		if (index + length > text.size())
		{
			index++;
			return ReplacementCharacter;
		}

		for (size_t i = 1; i < length; i++)
		{
			const uint8_t continuation = (uint8_t)text[index + i];
			if ((continuation & 0xC0) != 0x80)
			{
				index++;
				return ReplacementCharacter;
			}

			codepoint = (codepoint << 6) | (continuation & 0x3F);
		}

		// Reject overlong encodings, surrogates and values past the end of Unicode.
		if (codepoint < minimum || codepoint >= 0x110000 || (codepoint >= 0xD800 && codepoint <= 0xDFFF))
		{
			index++;
			return ReplacementCharacter;
		}

		index += length;
		return codepoint;
	}

	std::u32string Decode(std::string_view text)
	{
		std::u32string result;
		result.reserve(text.size());

		size_t index = 0;
		while (index < text.size())
			result += DecodeNext(text, index);

		return result;
	}

	bool IsValid(std::string_view text)
	{
		size_t index = 0;
		while (index < text.size())
		{
			// Invalid bytes decode to the replacement character one byte at a time; the
			// character itself takes three.
			const size_t start = index;
			if (DecodeNext(text, index) == ReplacementCharacter && index - start == 1)
				return false;
		}
		return true;
	}

}

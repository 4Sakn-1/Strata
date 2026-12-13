#include "stpch.h"
#include "Strata/Utils/Json.h"

#include <charconv>

namespace Strata {

	namespace {

		// Longest value quoted in a warning, in bytes. A whole array of entities would drown
		// the message.
		constexpr size_t c_MaxQuotedLength = 48;

		thread_local JsonContext* t_Context = nullptr;

		// Whole numbers below this are written out in full, larger ones with an exponent.
		constexpr double c_FirstNumberWithExponent = 1e15;

		// Turns a number into the nearest float. Numbers that a float cannot hold, whose
		// nearest float would be infinity, are refused rather than turned into it, which
		// would spread through every calculation.
		bool NarrowToFloat(double number, float& result)
		{
			// Numbers round to the largest float up to halfway to the next power of two. That
			// takes in the short form of the largest float, 3.4028235e+38, which is a little
			// larger than the float itself.
			constexpr double c_FirstBeyondFloat = 0x1p128 - 0x1p103;
			if (!std::isfinite(number) || std::abs(number) >= c_FirstBeyondFloat)
				return false;

			const double largest = (double)std::numeric_limits<float>::max();
			result = (float)std::clamp(number, -largest, largest);
			return true;
		}

		// Reads a number that a float can hold.
		bool ReadFloat(const Json& value, float& result)
		{
			return value.is_number() && NarrowToFloat(value.get<double>(), result);
		}

		// The double nearest to the shortest decimal number that identifies a float. For 0.1f
		// that is the double 0.1, where the float itself, as a double, is 0.10000000149011612.
		bool ToShortestDouble(float value, double& result)
		{
#ifdef __cpp_lib_to_chars
			char text[64];
			const std::to_chars_result written = std::to_chars(text, text + sizeof(text), value);
			if (written.ec != std::errc())
				return false;

			const std::from_chars_result read = std::from_chars(text, written.ptr, result);
			return read.ec == std::errc() && read.ptr == written.ptr;
#else
			// A standard library that does not convert numbers with a fraction yet leaves it
			// to fmt and the parser, which get to the same number with more effort.
			const Json parsed = Json::parse(fmt::format("{}", value), nullptr, false);
			if (!parsed.is_number())
				return false;

			result = parsed.get<double>();
			return true;
#endif
		}

		// Reads a whole number between @p minimum and @p maximum. Goes through double, which
		// holds every int exactly, so that values out of range are refused instead of
		// wrapping around.
		bool ReadInt(const Json& value, int& result, int minimum, int maximum)
		{
			if (!value.is_number())
				return false;

			const double number = value.get<double>();
			if (!(number >= (double)minimum && number <= (double)maximum) || number != std::floor(number))
				return false;

			result = (int)number;
			return true;
		}

		// Like ReadInt, for the whole numbers a uint32_t holds. A double holds them exactly too.
		bool ReadUInt32(const Json& value, uint32_t& result)
		{
			if (!value.is_number())
				return false;

			const double number = value.get<double>();
			if (!(number >= 0.0 && number <= (double)std::numeric_limits<uint32_t>::max()) || number != std::floor(number))
				return false;

			result = (uint32_t)number;
			return true;
		}

		// Reads an array of exactly @p count numbers. Leaves @p values alone otherwise.
		bool ReadFloats(const Json& value, float* values, size_t count)
		{
			if (!value.is_array() || value.size() != count)
				return false;

			std::array<float, 4> numbers = {};
			ST_CORE_ASSERT(count <= numbers.size());
			for (size_t i = 0; i < count; i++)
			{
				if (!ReadFloat(value[i], numbers[i]))
					return false;
			}

			std::copy_n(numbers.begin(), count, values);
			return true;
		}

		// What a member that is to hold @p count numbers that floats can hold, or one number
		// without @p count, was expected to be. Where it holds as many numbers, some of them
		// are beyond the range of a float, which the message then names.
		std::string DescribeFloats(const Json& value, std::string_view expected, std::optional<size_t> count = std::nullopt)
		{
			const auto isNumber = [](const Json& item) { return item.is_number(); };
			const bool numbers = count ? value.is_array() && value.size() == *count && std::all_of(value.begin(), value.end(), isNumber) : value.is_number();
			if (!numbers)
				return std::string(expected);

			const float maximum = std::numeric_limits<float>::max();
			return fmt::format("{0} from {1} to {2}", expected, -maximum, maximum);
		}

		// How deep the objects and arrays of JSON text are nested at most; brackets inside
		// strings do not count. Text that is not JSON gets a number as well: what is wrong
		// with it is for the parser to say.
		size_t MeasureDepth(std::string_view text)
		{
			size_t depth = 0;
			size_t deepest = 0;
			bool inString = false;

			for (size_t i = 0; i < text.size(); i++)
			{
				const char character = text[i];
				if (inString)
				{
					// What follows a backslash is part of the string, a quote included.
					if (character == '\\')
						i++;
					else if (character == '"')
						inString = false;
				}
				else if (character == '"')
				{
					inString = true;
				}
				else if (character == '{' || character == '[')
				{
					depth++;
					deepest = std::max(deepest, depth);
				}
				else if ((character == '}' || character == ']') && depth > 0)
				{
					depth--;
				}
			}

			return deepest;
		}

		void Write(const Json& value, size_t depth, std::string& text);

		// Writes the elements of an object or an array one to a line, the way nlohmann's own
		// indented output looks.
		template<typename WriteElement>
		void WriteLines(const Json& container, char open, char close, size_t depth, std::string& text, WriteElement&& writeElement)
		{
			text += open;
			if (!container.empty())
			{
				size_t remaining = container.size();
				for (auto it = container.begin(); it != container.end(); ++it)
				{
					text += '\n';
					text.append((depth + 1) * 2, ' ');
					writeElement(it);
					if (--remaining > 0)
						text += ',';
				}

				text += '\n';
				text.append(depth * 2, ' ');
			}
			text += close;
		}

		// Whether a string can be written between quotes as it is: it has nothing that takes
		// an escape sequence and nothing that might be invalid UTF-8.
		bool IsPlainText(std::string_view text)
		{
			return std::all_of(text.begin(), text.end(), [](char character)
			{
				return character >= 0x20 && character < 0x7F && character != '"' && character != '\\';
			});
		}

		void WriteString(const std::string& string, std::string& text)
		{
			if (IsPlainText(string))
			{
				text += '"';
				text += string;
				text += '"';
			}
			else
			{
				text += Json(string).dump(-1, ' ', false, Json::error_handler_t::replace);
			}
		}

		// Writes a value that is neither an object nor an array. What files are full of is
		// written here, the way nlohmann writes it; nlohmann writes the rest. Left to it,
		// every single value would cost a formatter and a string of its own.
		void WritePlain(const Json& value, std::string& text)
		{
			switch (value.type())
			{
				case Json::value_t::null:
					text += "null";
					return;
				case Json::value_t::boolean:
					text += value.get<bool>() ? "true" : "false";
					return;
				case Json::value_t::number_integer:
					fmt::format_to(std::back_inserter(text), "{}", value.get<int64_t>());
					return;
				case Json::value_t::number_unsigned:
					fmt::format_to(std::back_inserter(text), "{}", value.get<uint64_t>());
					return;
				case Json::value_t::number_float:
				{
					// Whole numbers, which many numbers of a file are, keep a ".0" that tells
					// them from integers.
					const double number = value.get<double>();
					if (std::abs(number) < c_FirstNumberWithExponent && number == std::trunc(number))
					{
						if (std::signbit(number))
							text += '-';

						fmt::format_to(std::back_inserter(text), "{}.0", (int64_t)std::abs(number));
						return;
					}

					break;
				}
				case Json::value_t::string:
					WriteString(value.get_ref<const std::string&>(), text);
					return;
				default:
					break;
			}

			text += value.dump(-1, ' ', false, Json::error_handler_t::replace);
		}

		void Write(const Json& value, size_t depth, std::string& text)
		{
			if (value.is_object())
			{
				WriteLines(value, '{', '}', depth, text, [&](const Json::const_iterator& member)
				{
					WriteString(member.key(), text);
					text += ": ";
					Write(member.value(), depth + 1, text);
				});
			}
			else if (value.is_array() && std::any_of(value.begin(), value.end(), [](const Json& element) { return element.is_structured(); }))
			{
				WriteLines(value, '[', ']', depth, text, [&](const Json::const_iterator& element)
				{
					Write(*element, depth + 1, text);
				});
			}
			else if (value.is_array())
			{
				text += '[';
				for (size_t i = 0; i < value.size(); i++)
				{
					if (i > 0)
						text += ", ";
					WritePlain(value[i], text);
				}
				text += ']';
			}
			else
			{
				WritePlain(value, text);
			}
		}

		bool ReadUUID(const Json& value, UUID& result)
		{
			if (!value.is_string())
				return false;

			const std::string& text = value.get_ref<const std::string&>();
			uint64_t number = 0;
			const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
			if (error != std::errc() || end != text.data() + text.size())
				return false;

			result = UUID(number);
			return true;
		}

	}

	JsonContext::JsonContext(std::string_view name, Problems problems)
		: m_Name(name), m_Previous(t_Context)
	{
		m_Collector = problems == Problems::Collect ? this : (m_Previous ? m_Previous->m_Collector : nullptr);
		t_Context = this;
	}

	JsonContext::~JsonContext()
	{
		t_Context = m_Previous;
	}

	void JsonContext::Report(std::string_view problem)
	{
		const JsonContext* context = t_Context;
		if (!context)
		{
			ST_CORE_WARN("{0}; the default is used", problem);
			return;
		}

		if (context->m_Collector)
			context->m_Collector->m_Problems.push_back(fmt::format("{0}: {1}", context->m_Name, problem));
		else
			ST_CORE_WARN("{0}: {1}; the default is used", context->m_Name, problem);
	}

	bool JsonUtils::Parse(std::string_view text, Json& result, std::string& error)
	{
		// The parser itself copes with any depth. What walks a value afterwards, writing it
		// out for one, calls itself for every level and would run out of stack on text that
		// is nothing but a hundred thousand opening brackets.
		//
		// The depth is measured before the text is parsed. The parser could be told to
		// report every value it reads, but then it goes through an array from the start
		// after each object in it, and a scene with tens of thousands of entities takes
		// minutes to read.
		if (MeasureDepth(text) > (size_t)MaxDepth)
		{
			result = Json();
			error = fmt::format("objects and arrays are nested more than {0} levels deep", MaxDepth);
			return false;
		}

		try
		{
			result = Json::parse(text.begin(), text.end());
			error.clear();
			return true;
		}
		catch (const Json::exception& e)
		{
			result = Json();
			error = e.what();
			return false;
		}
	}

	bool JsonUtils::ParseFile(std::string_view text, std::string_view kind, std::string_view name, int newestVersion, Json& root)
	{
		std::string error;
		if (!Parse(text, root, error))
		{
			ST_CORE_ERROR("The {0} file '{1}' cannot be parsed: {2}", kind, name, error);
			return false;
		}

		if (!root.is_object())
		{
			ST_CORE_ERROR("The {0} file '{1}' does not describe a {0}", kind, name);
			return false;
		}

		const JsonContext context(name);

		const int version = GetInt(root, "Version", newestVersion);
		if (version > newestVersion)
		{
			ST_CORE_ERROR("The {0} file '{1}' was written by a newer version of Strata: it has version {2}, this build reads up to version {3}", kind, name, version, newestVersion);
			return false;
		}

		if (version < 1)
		{
			ST_CORE_ERROR("The {0} file '{1}' has version {2}, which no version of Strata has written", kind, name, version);
			return false;
		}

		return true;
	}

	std::string JsonUtils::ToString(const Json& value)
	{
		std::string text;
		Write(value, 0, text);
		text += '\n';
		return text;
	}

	const Json* JsonUtils::Find(const Json& object, std::string_view key)
	{
		if (!object.is_object())
			return nullptr;

		const auto it = object.find(key);
		return it != object.end() ? &*it : nullptr;
	}

	const Json* JsonUtils::FindObject(const Json& object, std::string_view key)
	{
		const Json* member = Find(object, key);
		if (!member || member->is_object())
			return member;

		ReportUnusable(key, *member, "an object");
		return nullptr;
	}

	const Json* JsonUtils::FindArray(const Json& object, std::string_view key)
	{
		const Json* member = Find(object, key);
		if (!member || member->is_array())
			return member;

		ReportUnusable(key, *member, "an array");
		return nullptr;
	}

	bool JsonUtils::GetBool(const Json& object, std::string_view key, bool fallback)
	{
		const Json* member = Find(object, key);
		if (!member)
			return fallback;

		if (member->is_boolean())
			return member->get<bool>();

		ReportUnusable(key, *member, "true or false");
		return fallback;
	}

	int JsonUtils::GetInt(const Json& object, std::string_view key, int fallback)
	{
		const Json* member = Find(object, key);
		if (!member)
			return fallback;

		int value = fallback;
		if (!ReadInt(*member, value, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()))
			ReportUnusable(key, *member, "a whole number");

		return value;
	}

	int JsonUtils::GetInt(const Json& object, std::string_view key, int fallback, int minimum, int maximum)
	{
		const Json* member = Find(object, key);
		if (!member)
			return fallback;

		int value = fallback;
		if (!ReadInt(*member, value, minimum, maximum))
			ReportUnusable(key, *member, fmt::format("a whole number from {0} to {1}", minimum, maximum));

		return value;
	}

	uint32_t JsonUtils::GetUInt32(const Json& object, std::string_view key, uint32_t fallback)
	{
		const Json* member = Find(object, key);
		if (!member)
			return fallback;

		uint32_t value = fallback;
		if (!ReadUInt32(*member, value))
			ReportUnusable(key, *member, fmt::format("a whole number from 0 to {0}", std::numeric_limits<uint32_t>::max()));

		return value;
	}

	float JsonUtils::GetFloat(const Json& object, std::string_view key, float fallback)
	{
		const Json* member = Find(object, key);
		if (!member)
			return fallback;

		float value = fallback;
		if (!ReadFloat(*member, value))
			ReportUnusable(key, *member, DescribeFloats(*member, "a number"));

		return value;
	}

	float JsonUtils::GetFloat(const Json& object, std::string_view key, float fallback, float minimum, float maximum)
	{
		const Json* member = Find(object, key);
		if (!member)
			return fallback;

		float value = fallback;
		if (!ReadFloat(*member, value) || value < minimum || value > maximum)
		{
			ReportUnusable(key, *member, fmt::format("a number from {0} to {1}", minimum, maximum));
			return fallback;
		}

		return value;
	}

	std::string JsonUtils::GetString(const Json& object, std::string_view key, std::string_view fallback)
	{
		const Json* member = Find(object, key);
		if (!member)
			return std::string(fallback);

		if (member->is_string())
			return member->get<std::string>();

		ReportUnusable(key, *member, "text");
		return std::string(fallback);
	}

	glm::vec2 JsonUtils::GetVec2(const Json& object, std::string_view key, const glm::vec2& fallback)
	{
		glm::vec2 value = fallback;
		const Json* member = Find(object, key);
		if (member && !ReadFloats(*member, &value.x, 2))
			ReportUnusable(key, *member, DescribeFloats(*member, "2 numbers", 2));

		return value;
	}

	glm::vec3 JsonUtils::GetVec3(const Json& object, std::string_view key, const glm::vec3& fallback)
	{
		glm::vec3 value = fallback;
		const Json* member = Find(object, key);
		if (member && !ReadFloats(*member, &value.x, 3))
			ReportUnusable(key, *member, DescribeFloats(*member, "3 numbers", 3));

		return value;
	}

	glm::vec4 JsonUtils::GetVec4(const Json& object, std::string_view key, const glm::vec4& fallback)
	{
		glm::vec4 value = fallback;
		const Json* member = Find(object, key);
		if (member && !ReadFloats(*member, &value.x, 4))
			ReportUnusable(key, *member, DescribeFloats(*member, "4 numbers", 4));

		return value;
	}

	UUID JsonUtils::GetUUID(const Json& object, std::string_view key)
	{
		UUID value = UUID::Null();
		const Json* member = Find(object, key);
		if (member && !ReadUUID(*member, value))
			ReportUnusable(key, *member, "an identifier");

		return value;
	}

	Json JsonUtils::FromFloat(float value)
	{
		if (!std::isfinite(value))
			return nullptr;

		// JSON stores doubles, and the double a float converts to is written with digits the
		// float never had: 0.1f becomes 0.10000000149011612. Stored instead is the double of
		// the shortest decimal number that identifies the float, which is written with the
		// digits of that number.
		double shortest = 0.0;
		float readBack = 0.0f;
		const bool readsBack = ToShortestDouble(value, shortest) && NarrowToFloat(shortest, readBack)
			&& readBack == value && std::signbit(readBack) == std::signbit(value);

		// Every digit is kept in the rare cases where the short form would not read back as
		// the same float.
		return readsBack ? shortest : (double)value;
	}

	Json JsonUtils::FromVec2(const glm::vec2& value)
	{
		return Json::array({ FromFloat(value.x), FromFloat(value.y) });
	}

	Json JsonUtils::FromVec3(const glm::vec3& value)
	{
		return Json::array({ FromFloat(value.x), FromFloat(value.y), FromFloat(value.z) });
	}

	Json JsonUtils::FromVec4(const glm::vec4& value)
	{
		return Json::array({ FromFloat(value.x), FromFloat(value.y), FromFloat(value.z), FromFloat(value.w) });
	}

	Json JsonUtils::FromUUID(UUID value)
	{
		return value.ToString();
	}

	UUID JsonUtils::ToUUID(const Json& value)
	{
		UUID result = UUID::Null();
		ReadUUID(value, result);
		return result;
	}

	std::optional<glm::vec2> JsonUtils::ToVec2(const Json& value)
	{
		glm::vec2 result(0.0f);
		if (!ReadFloats(value, &result.x, 2))
			return std::nullopt;

		return result;
	}

	std::optional<glm::vec3> JsonUtils::ToVec3(const Json& value)
	{
		glm::vec3 result(0.0f);
		if (!ReadFloats(value, &result.x, 3))
			return std::nullopt;

		return result;
	}

	std::optional<glm::vec4> JsonUtils::ToVec4(const Json& value)
	{
		glm::vec4 result(0.0f);
		if (!ReadFloats(value, &result.x, 4))
			return std::nullopt;

		return result;
	}

	bool JsonUtils::EqualsIgnoreCase(std::string_view a, std::string_view b)
	{
		return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y)
		{
			const auto lower = [](char character) { return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character; };
			return lower(x) == lower(y);
		});
	}

	void JsonUtils::WarnUnusable(const Json& object, std::string_view key, std::string_view expected)
	{
		if (const Json* member = Find(object, key))
			ReportUnusable(key, *member, expected);
	}

	void JsonUtils::ReportUnusable(std::string_view key, const Json& value, std::string_view expected)
	{
		// The value as it stands in the file. A long one is cut, and cut between characters:
		// a byte that continues a character is not where the rest may begin.
		std::string text = value.dump(-1, ' ', false, Json::error_handler_t::replace);
		if (text.size() > c_MaxQuotedLength)
		{
			size_t length = c_MaxQuotedLength;
			while (length > 0 && ((uint8_t)text[length] & 0xC0) == 0x80)
				length--;

			text = text.substr(0, length) + "...";
		}

		JsonContext::Report(fmt::format("'{0}' is {1}, not {2}", key, text, expected));
	}

}

#include "stpch.h"
#include "Strata/Core/CommandLine.h"

#include "Strata/Core/Log.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <locale>
#include <set>
#include <sstream>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <shellapi.h>
#endif

namespace Strata {

#ifdef ST_PLATFORM_WINDOWS
	namespace {

		std::string ToUtf8(const wchar_t* text)
		{
			const int size = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
			if (size <= 1)
				return {};

			std::string result((size_t)size, '\0');
			::WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
			result.pop_back();
			return result;
		}

	}
#endif

	std::vector<std::string> CommandLine::GetArguments(int argc, char** argv)
	{
		std::vector<std::string> arguments;

#ifdef ST_PLATFORM_WINDOWS
		int count = 0;
		LPWSTR* wide = ::CommandLineToArgvW(::GetCommandLineW(), &count);
		if (wide)
		{
			for (int i = 1; i < count; i++)
				arguments.push_back(ToUtf8(wide[i]));

			::LocalFree(wide);
			return arguments;
		}
#endif

		for (int i = 1; i < argc; i++)
			arguments.emplace_back(argv[i]);

		return arguments;
	}

	std::optional<std::vector<CommandLineValue>> CommandLine::ParseOptions(std::span<const std::string> arguments, std::span<const CommandLineOption> options, std::string_view programs)
	{
		std::vector<CommandLineValue> values;
		std::set<std::string_view> given;

		for (size_t i = 0; i < arguments.size(); i++)
		{
			std::string_view name = arguments[i];
			std::optional<std::string_view> value;
			if (const size_t equals = name.find('='); name.starts_with("--") && equals != std::string_view::npos)
			{
				value = name.substr(equals + 1);
				name = name.substr(0, equals);
			}

			const auto option = std::find_if(options.begin(), options.end(), [&](const CommandLineOption& candidate)
			{
				return candidate.Name == name;
			});
			if (option == options.end())
			{
				ST_CORE_ERROR("'{0}' is not an option of {1}: --help shows them", arguments[i], programs);
				return std::nullopt;
			}

			if (!given.emplace(option->Name).second)
			{
				ST_CORE_ERROR("The option '{0}' is given twice", option->Name);
				return std::nullopt;
			}

			if (!option->TakesValue)
			{
				if (value)
				{
					ST_CORE_ERROR("The option '{0}' takes no value", option->Name);
					return std::nullopt;
				}

				values.push_back({ option->Name, {} });
				continue;
			}

			if (!value)
			{
				if (i + 1 >= arguments.size())
				{
					ST_CORE_ERROR("The option '{0}' needs a value", option->Name);
					return std::nullopt;
				}
				value = arguments[++i];
			}

			values.push_back({ option->Name, std::string(*value) });
		}

		return values;
	}

	std::optional<uint64_t> CommandLine::ParseCount(std::string_view text)
	{
		uint64_t value = 0;
		const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		if (error != std::errc() || end != text.data() + text.size() || value == 0)
			return std::nullopt;

		return value;
	}

	std::optional<float> CommandLine::ParseSeconds(std::string_view text)
	{
		// The classic locale reads a dot as the decimal point, whatever the system says. Spaces
		// around the number are refused, as they are around counts.
		std::istringstream stream{ std::string(text) };
		stream.imbue(std::locale::classic());
		stream.unsetf(std::ios_base::skipws);

		float value = 0.0f;
		char rest = 0;
		if (!(stream >> value) || stream >> rest || !std::isfinite(value) || value <= 0.0f)
			return std::nullopt;

		return value;
	}

}

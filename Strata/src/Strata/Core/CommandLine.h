#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// An option that a program takes on its command line.
	struct CommandLineOption
	{
		/// The name, with its dashes: "--log".
		std::string_view Name;
		/// Whether a value follows it: "--log Game.log". Without one it is a flag.
		bool TakesValue = false;
	};

	/// An option given on a command line.
	struct CommandLineValue
	{
		/// The name of the option, as CommandLineOption gives it.
		std::string_view Name;
		/// Its value. Empty for flags.
		std::string Value;
	};

	/// The command line of the process.
	class CommandLine
	{
	public:
		/// The arguments the process was started with, after the name of the executable, as
		/// UTF-8. On Windows they are read from the command line in UTF-16: @p argv holds them
		/// in the code page of the system, which cannot spell every name of a file.
		static std::vector<std::string> GetArguments(int argc, char** argv);

		/// Reads @p arguments as the options of a program, which @p options lists: a flag
		/// alone ("--headless"), an option with a value either in the next argument or after
		/// an equals sign ("--frames 10" or "--frames=10"). Returns them in the order they are
		/// given. Returns no value and logs an error when an argument is not one of the
		/// options, an option comes twice, a flag has a value or an option has none. The error
		/// calls the options those "of @p programs": "of games", for example.
		static std::optional<std::vector<CommandLineValue>> ParseOptions(std::span<const std::string> arguments, std::span<const CommandLineOption> options, std::string_view programs);

		/// A count given on a command line: a whole number greater than 0, in digits alone.
		/// No value for anything else, spaces around the digits included.
		static std::optional<uint64_t> ParseCount(std::string_view text);
		/// A number of seconds given on a command line: a finite number greater than 0 that a
		/// float holds, with a dot as the decimal point, whatever the language of the system
		/// says. No value for anything else, spaces around the number included.
		static std::optional<float> ParseSeconds(std::string_view text);
	};

}

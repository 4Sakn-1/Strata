#include "TestUtils.h"

#include <Strata/Core/CommandLine.h>
#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <locale>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Arguments = std::vector<std::string>;

	// The options of a program that the tests make up.
	constexpr CommandLineOption c_Options[] = {
		{ "--name", true },
		{ "--count", true },
		{ "--quiet", false },
		{ "--help", false },
	};

	std::string Join(const Arguments& arguments)
	{
		std::string text;
		for (const std::string& argument : arguments)
			text += "[" + argument + "] ";
		return text;
	}

	// A language that writes a comma for the decimal point.
	class DecimalComma : public std::numpunct<char>
	{
	protected:
		char do_decimal_point() const override { return ','; }
	};

	// Makes a locale the global one of C++ while it lives.
	class ScopedGlobalLocale
	{
	public:
		explicit ScopedGlobalLocale(const std::locale& locale)
			: m_Previous(std::locale::global(locale))
		{
		}

		~ScopedGlobalLocale()
		{
			std::locale::global(m_Previous);
		}

		ScopedGlobalLocale(const ScopedGlobalLocale&) = delete;
		ScopedGlobalLocale& operator=(const ScopedGlobalLocale&) = delete;
	private:
		std::locale m_Previous;
	};

}

TEST_CASE("Command lines are read in UTF-8, whatever they spell", "[core][commandline]")
{
	// The tests run themselves with "--arguments", and print the arguments they get.
	const ProcessResult result = RunProcess(FileSystem::GetExecutablePath(), { "--arguments", "plain", "with spaces", "Grüße ✓ 日本", "" });
	REQUIRE(result.Started);
	CHECK(result.ExitCode == 0);
	CHECK(result.Output == "<--arguments>\n<plain>\n<with spaces>\n<Grüße ✓ 日本>\n<>\n");
}

TEST_CASE("Command lines give the options of a program in the order they come", "[core][commandline]")
{
	const ScopedErrorCounter errors;

	SECTION("without any")
	{
		const std::optional<std::vector<CommandLineValue>> values = CommandLine::ParseOptions(Arguments{}, c_Options, "tests");
		REQUIRE(values);
		CHECK(values->empty());
	}

	SECTION("with values in the next argument or after an equals sign")
	{
		const std::optional<std::vector<CommandLineValue>> values = CommandLine::ParseOptions(Arguments{ "--quiet", "--count=3", "--name", "Space Game", "--help" }, c_Options, "tests");
		REQUIRE(values);
		REQUIRE(values->size() == 4);
		CHECK((*values)[0].Name == "--quiet");
		CHECK((*values)[0].Value.empty());
		CHECK((*values)[1].Name == "--count");
		CHECK((*values)[1].Value == "3");
		CHECK((*values)[2].Name == "--name");
		CHECK((*values)[2].Value == "Space Game");
		CHECK((*values)[3].Name == "--help");
		CHECK((*values)[3].Value.empty());
	}

	SECTION("with values that hold equals signs, look like options or are empty")
	{
		const std::optional<std::vector<CommandLineValue>> values = CommandLine::ParseOptions(Arguments{ "--name=a=b", "--count", "--quiet" }, c_Options, "tests");
		REQUIRE(values);
		REQUIRE(values->size() == 2);
		CHECK((*values)[0].Name == "--name");
		CHECK((*values)[0].Value == "a=b");
		CHECK((*values)[1].Name == "--count");
		CHECK((*values)[1].Value == "--quiet");

		// Whether an empty value can be used is for the program to say.
		const std::optional<std::vector<CommandLineValue>> empty = CommandLine::ParseOptions(Arguments{ "--name=", "--count", "" }, c_Options, "tests");
		REQUIRE(empty);
		REQUIRE(empty->size() == 2);
		CHECK((*empty)[0].Value.empty());
		CHECK((*empty)[1].Value.empty());
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Command lines refuse what the options of the program do not allow", "[core][commandline]")
{
	const std::vector<Arguments> refused = {
		// Not options of the program
		{ "Game.stproj" }, { "-q" }, { "--Quiet" }, { "--" }, { "" }, { "--name-of=1" }, { "--quiet", "extra" },
		// Options given twice, in either way of giving values
		{ "--quiet", "--quiet" }, { "--name", "a", "--name=b" },
		// Flags with values, and options without them
		{ "--quiet=yes" }, { "--help=" }, { "--name" }, { "--quiet", "--count" },
	};

	for (const Arguments& arguments : refused)
	{
		INFO("The arguments are " << Join(arguments));
		const ScopedErrorCounter errors;
		CHECK_FALSE(CommandLine::ParseOptions(arguments, c_Options, "tests"));
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Command lines take counts in digits alone", "[core][commandline]")
{
	CHECK(CommandLine::ParseCount("1").value_or(0) == 1);
	CHECK(CommandLine::ParseCount("120").value_or(0) == 120);
	CHECK(CommandLine::ParseCount("007").value_or(0) == 7);
	CHECK(CommandLine::ParseCount("18446744073709551615").value_or(0) == std::numeric_limits<uint64_t>::max());

	for (const std::string_view text : { "", "0", "00", "-1", "+5", "1.5", "1e3", "ten", " 5", "5 ", "0x10", "18446744073709551616" })
	{
		INFO("The count is written '" << text << "'");
		CHECK_FALSE(CommandLine::ParseCount(text));
	}
}

TEST_CASE("Command lines take seconds with a dot, whatever the language of the program", "[core][commandline]")
{
	// Numbers that the stream of a program in such a language reads differently.
	const ScopedGlobalLocale language(std::locale(std::locale::classic(), new DecimalComma()));

	for (const auto& [text, seconds] : { std::pair{ "2", 2.0f }, std::pair{ "0.5", 0.5f }, std::pair{ ".25", 0.25f }, std::pair{ "5E-1", 0.5f }, std::pair{ "0.015625", 0.015625f } })
	{
		INFO("The seconds are written '" << text << "'");
		CHECK(CommandLine::ParseSeconds(text).value_or(0.0f) == seconds);
	}

	for (const std::string_view text : { "", ".", "0", "-0.25", "0,5", "nan", "inf", "1e40", "0.5s", " 0.5", "0.5 " })
	{
		INFO("The seconds are written '" << text << "'");
		CHECK_FALSE(CommandLine::ParseSeconds(text));
	}
}

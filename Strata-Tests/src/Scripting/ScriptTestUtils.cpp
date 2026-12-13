#include "ScriptTestUtils.h"

#include <Strata/Scripting/ScriptEngine.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace Strata::Tests {

	namespace {

		uint64_t CountMessages()
		{
			uint64_t count = 0;
			for (const LogLevel level : { LogLevel::Trace, LogLevel::Info, LogLevel::Warn, LogLevel::Error, LogLevel::Critical })
				count += Log::GetMessageCount(level);

			return count;
		}

		constexpr std::string_view c_TestModule = R"(
			import sys
			import types

			def check_raises(kind, message, function, *args, **kwargs):
				expected = f"{kind.__name__}: {message}" if message is not None else kind.__name__
				try:
					function(*args, **kwargs)
				except Exception as error:
					if type(error) is not kind or (message is not None and str(error) != message):
						raise AssertionError(f"expected {expected}, got {type(error).__name__}: {error}") from error
					return error
				raise AssertionError(f"expected {expected}, got no exception")

			module = types.ModuleType("strata_tests", "What the Python code of the tests of the engine uses.")
			check_raises.__module__ = module.__name__
			module.check_raises = check_raises
			sys.modules[module.__name__] = module
		)";

	}

	ScopedScriptEngine::ScopedScriptEngine()
	{
		REQUIRE(ScriptEngine::Init());

		// The destructor does not run when the constructor fails.
		const PythonResult result = RunPython(c_TestModule, "<strata_tests>");
		if (!result)
			ScriptEngine::Shutdown();
		REQUIRE(result);
	}

	ScopedScriptEngine::~ScopedScriptEngine()
	{
		ScriptEngine::Shutdown();
	}

	std::string Dedent(std::string_view code)
	{
		if (code.starts_with('\n'))
			code.remove_prefix(1);

		std::vector<std::string_view> lines;
		for (size_t start = 0; start <= code.size();)
		{
			const size_t end = std::min(code.find('\n', start), code.size());
			lines.push_back(code.substr(start, end - start));
			start = end + 1;
		}

		// The indentation of the lines that are not blank.
		size_t indentation = std::string_view::npos;
		for (const std::string_view line : lines)
		{
			const size_t text = line.find_first_not_of(" \t");
			if (text != std::string_view::npos)
				indentation = std::min(indentation, text);
		}

		std::string result;
		for (size_t i = 0; i < lines.size(); i++)
		{
			const std::string_view line = lines[i];
			if (line.find_first_not_of(" \t") != std::string_view::npos)
				result += line.substr(indentation);
			if (i + 1 < lines.size())
				result += '\n';
		}

		return result;
	}

	PythonResult RunPython(std::string_view code, std::string_view name)
	{
		const ScopedLogCapture log;
		PythonResult result;
		result.Succeeded = ScriptEngine::Execute(Dedent(code), name);
		result.Errors = log.GetTexts(LogLevel::Error);
		return result;
	}

	void WriteScript(const ScopedAssetDirectory& assets, const std::string& path, std::string_view code)
	{
		assets.WriteFile(path, Dedent(code));
	}

	ScopedLogCapture::ScopedLogCapture()
		: m_InitialCount(CountMessages())
	{
	}

	std::vector<LogMessage> ScopedLogCapture::GetMessages() const
	{
		const std::vector<LogMessage> history = Log::GetHistory();
		const uint64_t count = CountMessages() - m_InitialCount;
		REQUIRE(count <= history.size());
		return std::vector<LogMessage>(history.end() - (ptrdiff_t)count, history.end());
	}

	std::vector<LogMessage> ScopedLogCapture::GetClientMessages() const
	{
		std::vector<LogMessage> messages = GetMessages();
		std::erase_if(messages, [](const LogMessage& message) { return message.Logger != "APP"; });
		return messages;
	}

	std::vector<std::string> ScopedLogCapture::GetClientTexts(LogLevel level) const
	{
		std::vector<std::string> texts;
		for (const LogMessage& message : GetClientMessages())
		{
			if (message.Level == level)
				texts.push_back(message.Message);
		}

		return texts;
	}

	std::vector<std::string> ScopedLogCapture::GetTexts(LogLevel level) const
	{
		std::vector<std::string> texts;
		for (const LogMessage& message : GetMessages())
		{
			if (message.Level == level)
				texts.push_back(message.Message);
		}

		return texts;
	}

}

std::string Catch::StringMaker<Strata::Tests::PythonResult>::convert(const Strata::Tests::PythonResult& result)
{
	std::string text = result.Succeeded ? "Python ran to its end" : "Python stopped";
	for (const std::string& error : result.Errors)
		text += "\n" + error;

	return text;
}

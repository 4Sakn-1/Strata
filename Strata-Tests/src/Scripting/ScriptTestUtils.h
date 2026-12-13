#pragma once

#include "TestUtils.h"

#include <Strata/Core/Log.h>

#include <catch2/catch_tostring.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Tests {

	/// Runs the script engine while the object lives, on the thread that makes the object.
	/// There must not be a script engine already. Fails the test when it does not start.
	///
	/// The Python code of tests can import the module strata_tests, which has
	/// check_raises(kind, message, function, *args, **kwargs): it calls the function and fails
	/// unless the function raises an exception of exactly the type @c kind with the text
	/// @c message (any text for None), which it returns.
	class ScopedScriptEngine
	{
	public:
		ScopedScriptEngine();
		~ScopedScriptEngine();

		ScopedScriptEngine(const ScopedScriptEngine&) = delete;
		ScopedScriptEngine& operator=(const ScopedScriptEngine&) = delete;
	};

	/// Python code written inside C++ source: the indentation that all its lines share is
	/// removed, and so is the line break after the opening of a raw string literal.
	std::string Dedent(std::string_view code);

	/// How Python code ran: whether to its end, and the errors it logged on the way, such as the
	/// traceback of an assert statement that failed. Checks show the errors when they fail.
	struct PythonResult
	{
		bool Succeeded = false;
		std::vector<std::string> Errors;

		explicit operator bool() const { return Succeeded; }
	};

	/// Runs Python code (see Dedent) with ScriptEngine::Execute, under @p name in tracebacks.
	/// Tests check what they expect with assert statements: CHECK(RunPython(code)).
	PythonResult RunPython(std::string_view code, std::string_view name = "<test>");

	/// Writes a script file (see Dedent) among the assets.
	void WriteScript(const ScopedAssetDirectory& assets, const std::string& path, std::string_view code);

	/// The messages logged while the object lives, oldest first. They come from the history
	/// of the log, which keeps the most recent LogSpecification::HistoryCapacity messages.
	class ScopedLogCapture
	{
	public:
		ScopedLogCapture();

		/// The messages of the logger that applications and scripts use ("APP").
		std::vector<LogMessage> GetClientMessages() const;
		/// The texts of those messages that have the level @p level.
		std::vector<std::string> GetClientTexts(LogLevel level) const;
		/// The texts of the messages of both loggers that have the level @p level.
		std::vector<std::string> GetTexts(LogLevel level) const;
	private:
		std::vector<LogMessage> GetMessages() const;
	private:
		uint64_t m_InitialCount;
	};

}

template<>
struct Catch::StringMaker<Strata::Tests::PythonResult>
{
	static std::string convert(const Strata::Tests::PythonResult& result);
};

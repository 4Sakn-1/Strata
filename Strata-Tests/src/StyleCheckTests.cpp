#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

// scripts/check_style.py checks the repository that it is in. Here a copy of it checks
// repositories that the tests make, with files that keep its rules and files that break them.

namespace {

	using Lines = std::vector<std::string>;

	// A repository in a directory of the tests that holds a copy of the style check.
	class StyleRepository
	{
	public:
		explicit StyleRepository(const std::string& name)
			: m_Directory(CreateCleanDirectory(name))
		{
			const std::optional<std::string> script = FileSystem::ReadFileText(GetSourceDirectory() / "scripts" / "check_style.py");
			REQUIRE(script);
			Write("scripts/check_style.py", *script);
		}

		void Write(const std::string& path, std::string_view text) const
		{
			REQUIRE(FileSystem::WriteFileText(m_Directory / FileSystem::ToPath(path), text));
		}

		// Runs the check with the Python of the build, which writes nothing of its own next
		// to the script. Gives back the lines that it wrote, and its exit code as the last of
		// them.
		Lines Check() const
		{
			const ProcessResult result = RunProcess(GetPythonExecutable(), { "-I", "-B", FileSystem::ToString(m_Directory / "scripts" / "check_style.py") });
			REQUIRE(result.Started);
			Lines lines = SplitLines(result.Output);
			REQUIRE(lines.back().empty());
			lines.back() = "exit code " + std::to_string(result.ExitCode);
			return lines;
		}
	private:
		std::filesystem::path m_Directory;
	};

	// A file that breaks a rule, and what the check says of it, line by line.
	struct Violation
	{
		std::string Path;
		std::string Text;
		Lines Messages;
	};

}

TEST_CASE("The style check passes files that keep the rules", "[style]")
{
	const StyleRepository repository("Style-Kept");
	repository.Write("Strata/src/Strata/Thing.h",
		"#pragma once\n"
		"\n"
		"namespace Strata {\n"
		"\n"
		"\t/// A thing.\n"
		"\tclass Thing\n"
		"\t{\n"
		"\tpublic:\n"
		"\t\tint GetValue() const { return m_Value; }\n"
		"\tprivate:\n"
		"\t\tint m_Value = 1'000;\n"
		"\t};\n"
		"\n"
		"}\n");
	// Comments and literals may use the words that the Windows headers take, and a literal
	// may hold what looks like code that breaks the rules.
	repository.Write("Strata/src/Strata/Thing.cpp",
		"#include \"stpch.h\"\n"
		"#include \"Strata/Thing.h\"\n"
		"\n"
		"// How near and how far.\n"
		"static const char* s_Text = \"far\";\n"
		"static const char* s_Code = R\"py(\n"
		"float near = CreateWindow();\n"
		")py\";\n"
		"static const char s_Quote = '\"';\n");
	repository.Write("CMakeLists.txt", "if(MSVC)\n\tadd_compile_options(/W4)\nendif()\n");
	repository.Write("cmake/Options.cmake", "set(STRATA_OPTION ON)\n");
	repository.Write("scripts/tool.py", "def main():\n    return 0\n");
	repository.Write("Strata/Resources/module.pyi", "def call() -> None:\n    \"\"\"Calls.\"\"\"\n");
	// Other files are none of its business.
	repository.Write("README.md", "Text with a trailing space \r\n");

	CHECK(repository.Check() == Lines{ "Code style OK (7 files checked)", "exit code 0" });
}

TEST_CASE("The style check says which line of which file breaks a rule", "[style]")
{
	// The marker is spelled in two parts here, as this file keeps the rules itself.
	const std::vector<Violation> violations = {
		{ "Crlf.cpp", "int x;\r\n", { "Crlf.cpp: has CRLF line endings", "Crlf.cpp:1: trailing whitespace" } },
		{ "Open.cpp", "int x;", { "Open.cpp: does not end with a newline" } },
		{ "Blank.cpp", "int x;\n\n", { "Blank.cpp: ends with blank lines" } },
		{ "Bytes.cpp", "\xFF\n", { "Bytes.cpp: is not valid UTF-8" } },
		{ "Trailing.py", "x = 1\ny = 2 \n", { "Trailing.py:2: trailing whitespace" } },
		{ "Spaces.cpp", "void Run()\n{\n    int x;\n}\n", { "Spaces.cpp:3: indented with spaces instead of tabs" } },
		{ "Spaces.cmake", "if(MSVC)\n  set(X ON)\nendif()\n", { "Spaces.cmake:2: indented with spaces instead of tabs" } },
		{ "Sub/CMakeLists.txt", "if(MSVC)\n \tset(X ON)\nendif()\n", { "Sub/CMakeLists.txt:2: indented with spaces instead of tabs" } },
		{ "Tabs.py", "def run():\n\treturn 0\n", { "Tabs.py:2: indented with tabs instead of spaces" } },
		{ "Function.cpp", "void Run() {\n}\n", { "Function.cpp:1: opening brace belongs on its own line" } },
		{ "Type.h", "#pragma once\n\nstruct Thing {\n};\n", { "Type.h:3: opening brace belongs on its own line" } },
		{ "Control.cpp", "void Run()\n{\n\tif (true) {\n\t}\n}\n", { "Control.cpp:3: opening brace belongs on its own line" } },
		{ "Marker.cpp", "// TO" "DO: finish this\nint x;\n", { "Marker.cpp:1: leftover TO" "DO marker" } },
		{ "Macro.cpp", "float near = 0.0f;\nint x; // far\nvoid* y = GetObject();\n",
			{ "Macro.cpp:1: \"near\" is a macro of the Windows headers, which cannot name anything",
				"Macro.cpp:3: \"GetObject\" is a macro of the Windows headers, which cannot name anything" } },
		{ "Header.h", "class Thing;\n", { "Header.h:1: header does not start with \"#pragma once\"" } },
		{ "Strata/src/Strata/First.cpp", "#include <vector>\n", { "Strata/src/Strata/First.cpp:1: the first line is not #include \"stpch.h\"" } },
	};

	for (const Violation& violation : violations)
	{
		INFO("The file " << violation.Path);
		const StyleRepository repository("Style-Broken");
		repository.Write(violation.Path, violation.Text);

		// The check itself is the other file of the repository.
		Lines expected = violation.Messages;
		expected.push_back(std::to_string(violation.Messages.size()) + " style violation(s) in 2 files checked");
		expected.push_back("exit code 1");
		CHECK(repository.Check() == expected);
	}
}

TEST_CASE("The style check leaves alone what is no source of the repository", "[style]")
{
	// Build trees, what tools keep, and the games that are made with the editor in the
	// repository: in the directory Games at its root, and nowhere else.
	const StyleRepository repository("Style-Skipped");
	const std::string broken = "def run():\n\treturn 0 \n";
	for (const char* directory : { "build", "build-debug", "Strata/build", ".git", ".tools", ".vs", ".vscode", ".idea", "out", "Testing", "scripts/__pycache__", "Games", "Games/Blocks/Assets/Scripts" })
		repository.Write(std::string(directory) + "/Broken.py", broken);

	CHECK(repository.Check() == Lines{ "Code style OK (1 files checked)", "exit code 0" });

	repository.Write("Strata/Games/Broken.py", broken);
	CHECK(repository.Check() == Lines{
		"Strata/Games/Broken.py:2: trailing whitespace",
		"Strata/Games/Broken.py:2: indented with tabs instead of spaces",
		"2 style violation(s) in 2 files checked",
		"exit code 1" });
}

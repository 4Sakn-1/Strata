#pragma once

#include <Strata/Core/Assert.h>
#include <Strata/Core/Log.h>
#include <Strata/Renderer/Image.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace Strata::Tests {

	/// Thrown when an ST_ASSERT / ST_VERIFY fails while the test assertion handler is installed.
	class AssertionException : public std::runtime_error
	{
	public:
		explicit AssertionException(const std::string& message)
			: std::runtime_error(message)
		{
		}
	};

	/// Makes failed engine assertions throw AssertionException.
	void InstallAssertionHandler();

	/// Directory for files written by tests (logs, screenshots, exported games). Created on
	/// demand. The environment variable STRATA_TEST_OUTPUT_DIRECTORY names another one, as
	/// tests do for the runs of the tests that they start.
	std::filesystem::path GetOutputDirectory();

	/// The longest name of a log file that GetLogFileName gives, which paths take on every
	/// system below an output directory of an ordinary length.
	constexpr size_t LongestLogFileName = 100;
	/// The name of the file in "Logs" below the output directory that the engine logs into
	/// in a run of the test @p testName alone, as every run that CTest starts is: the name of
	/// the test, with an underscore for every byte other than ASCII letters, digits, spaces,
	/// "-", "_", "." and ",", without the dots and spaces at its end, which Windows drops, and
	/// with ".log". A file name that would be longer than LongestLogFileName is cut short and
	/// ends in a hash of the whole name of the test. Other runs log into "StrataTests.log"
	/// there, and runs that only list or describe the tests log nothing.
	std::string GetLogFileName(std::string_view testName);
	/// A fresh, empty directory below the output directory, unique to @p name. Fails the test
	/// when what was there cannot be deleted.
	std::filesystem::path CreateCleanDirectory(const std::string& name);
	/// Directory holding checked-in test input files.
	std::filesystem::path GetDataDirectory();
	/// Root of the feature test project.
	std::filesystem::path GetTestProjectDirectory();
	/// Root of the source tree.
	std::filesystem::path GetSourceDirectory();
	/// The Python interpreter that the build downloads, with which tests run the development
	/// tools of scripts/.
	std::filesystem::path GetPythonExecutable();

	/// Makes @p link a link to the existing directory @p target. Returns false when the file
	/// system or the account does not allow links; tests that need them skip themselves then.
	bool CreateDirectoryLink(const std::filesystem::path& target, const std::filesystem::path& link);

	/// What a child process left behind.
	struct ProcessResult
	{
		bool Started = false;  ///< False when the process could not be launched.
		int ExitCode = -1;     ///< Not zero when the process failed or crashed.
		/// What it wrote to its standard output, and to its standard error unless
		/// ProcessOptions::CaptureErrors is off, with "\n" line endings.
		std::string Output;
	};

	/// What RunProcess gives a child process besides its arguments.
	struct ProcessOptions
	{
		/// A file whose contents the process reads as its standard input. Empty leaves it the
		/// standard input of the tests.
		std::filesystem::path Input = {};
		/// Whether the output holds what the process writes to its standard error as well.
		bool CaptureErrors = true;
	};

	/// Runs an executable, waits for it to exit and captures its output.
	/// Arguments must not contain double quotes.
	ProcessResult RunProcess(const std::filesystem::path& executable, const std::vector<std::string>& arguments, const ProcessOptions& options = {});

	/// The lines of a text, which end with LF or with CRLF. A text that ends with the end of
	/// a line has an empty line last.
	std::vector<std::string> SplitLines(std::string_view text);

	/// How deep tests make what they hand to RunWithSmallStack: a hierarchy with this many
	/// levels, for example. A function that calls itself that often needs more stack than
	/// there is, however little it keeps there.
	inline constexpr size_t SmallStackDepth = 20000;

	/// Runs @p function on a thread with a stack far smaller than that of the main thread,
	/// waits for it and passes on what it throws. A function that calls itself once for
	/// every level of something deep runs out of stack there, on every platform and at a
	/// depth that is quick to build: this is how tests show that deep data is handled
	/// without recursion. Where it is not, the tests end with a crash rather than a failed
	/// check.
	void RunWithSmallStack(const std::function<void()>& function);

	/// A clean directory that AssetManager reads assets from while the object lives, the way
	/// it reads them from the asset directory of a project. When the object goes, AssetManager
	/// forgets the directory and everything it loaded.
	class ScopedAssetDirectory
	{
	public:
		/// @p name names the directory, as for CreateCleanDirectory.
		explicit ScopedAssetDirectory(const std::string& name);
		~ScopedAssetDirectory();

		ScopedAssetDirectory(const ScopedAssetDirectory&) = delete;
		ScopedAssetDirectory& operator=(const ScopedAssetDirectory&) = delete;

		const std::filesystem::path& GetDirectory() const { return m_Directory; }

		/// Writes a file at an asset path, in place of one that is there, and has AssetManager
		/// notice it.
		void WriteFile(const std::string& path, std::string_view contents) const;
		/// Like the function above, for a file that is not text.
		void WriteFile(const std::string& path, std::span<const uint8_t> contents) const;
		/// Writes an image as a PNG file at an asset path and has AssetManager notice it.
		void WriteImage(const std::string& path, const Image& image) const;
	private:
		std::filesystem::path m_Directory;
	};

	/// Sets a variable of the environment of the process while the object lives, and gives
	/// it back the value it had, or none, afterwards. Values are ASCII: the environment of the
	/// C runtime of Windows is in the code page of the system.
	class ScopedEnvironmentValue
	{
	public:
		/// Throws std::runtime_error when the variable cannot be set.
		ScopedEnvironmentValue(const std::string& name, const std::string& value);
		~ScopedEnvironmentValue();

		ScopedEnvironmentValue(const ScopedEnvironmentValue&) = delete;
		ScopedEnvironmentValue& operator=(const ScopedEnvironmentValue&) = delete;
	private:
		std::string m_Name;
		std::optional<std::string> m_Previous;
	};

	/// Keeps a file open, as other programs do, while it lives or until the time that
	/// LetGoAfter gives it has passed. On Windows, other programs can do with the file only
	/// what its sharing allows meanwhile; other systems let them do everything.
	class HeldFile
	{
	public:
		/// What other programs can do with the file while it is held, on Windows.
		enum class Sharing
		{
			/// Read, write, rename and delete it, as search indexers and virus scanners let
			/// them. A directory that holds the file still cannot be renamed.
			Everything,
			/// Read and write it, but neither rename nor delete it.
			AllButDeletion,
			/// Nothing, not even read it.
			Nothing
		};

		/// A moment for which programs such as virus scanners keep files open, as tests let
		/// them: far shorter than changes of files wait for them (FileSystem::RetryTime).
		static constexpr std::chrono::milliseconds Moment{ 100 };

		/// Opens @p file for reading, once programs that have it open for a moment let it be
		/// opened with this sharing, up to FileSystem::RetryTime. Fails the test when it cannot.
		HeldFile(const std::filesystem::path& file, Sharing sharing);
		~HeldFile();

		HeldFile(const HeldFile&) = delete;
		HeldFile& operator=(const HeldFile&) = delete;

		/// Closes the file on a thread of its own once @p time has passed.
		void LetGoAfter(std::chrono::milliseconds time);
	private:
		void Close();
	private:
#ifdef ST_PLATFORM_WINDOWS
		void* m_Handle = nullptr;
#else
		int m_Descriptor = -1;
#endif
		std::thread m_Closer;
	};

	/// Counts messages logged at Error or Critical level while it is alive.
	///
	/// Tests use it to assert that an operation completed without the engine reporting errors.
	class ScopedErrorCounter
	{
	public:
		ScopedErrorCounter();

		/// Errors and critical messages logged since construction.
		uint64_t GetErrorCount() const;
	private:
		uint64_t m_InitialCount;
	};

	/// Counts messages logged at Warn level while it is alive.
	///
	/// Tests use it to check that the engine mentions input it had to correct or ignore.
	class ScopedWarningCounter
	{
	public:
		ScopedWarningCounter();

		/// Warnings logged since construction.
		uint64_t GetWarningCount() const;
		/// Text of the most recent warning in the log history, or an empty string.
		std::string GetLastWarning() const;
	private:
		uint64_t m_InitialCount;
	};

}

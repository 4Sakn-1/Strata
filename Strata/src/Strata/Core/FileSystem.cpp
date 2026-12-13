#include "stpch.h"
#include "Strata/Core/FileSystem.h"

#include "Strata/Core/UUID.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <thread>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <ShlObj.h>
#else
	#include <pwd.h>
	#include <unistd.h>
	#ifdef ST_PLATFORM_MACOS
		#include <mach-o/dyld.h>
	#endif
#endif

namespace Strata {

	namespace {

		// The longest pause between two tries of a change that another program keeps from
		// being made, so that the change follows soon after the program lets go.
		constexpr std::chrono::milliseconds c_LongestRetryPause{ 100 };

		// What kept a change of files from being made, as far as making it again goes.
		enum class Refusal
		{
			Other,
			// Another program has a file open without sharing it for the change: for reading,
			// writing or deleting it.
			SharingViolation,
			// Windows gives no reason. It refuses so while another program has open a file that
			// the change replaces, any file below a directory that the change renames, or a file
			// that was deleted but stays until the program lets go of it, and while a program
			// runs that the change deletes. It refuses so for good when the change would replace
			// a read-only file or a directory, or permissions forbid it.
			AccessDenied,
			// A directory that is being deleted still holds a file that was deleted, which stays
			// where the file system cannot do otherwise until the last program lets go of it.
			DirectoryNotEmpty
		};

		// Why Windows refused a change of files. Other systems make changes while other
		// programs have files open: none of their failures is such a refusal.
		Refusal GetRefusal(const std::error_code& error)
		{
			if (error.category() != std::system_category())
				return Refusal::Other;
#ifdef ST_PLATFORM_WINDOWS
			switch (error.value())
			{
				case ERROR_SHARING_VIOLATION: return Refusal::SharingViolation;
				case ERROR_ACCESS_DENIED:     return Refusal::AccessDenied;
				case ERROR_DIR_NOT_EMPTY:     return Refusal::DirectoryNotEmpty;
			}
#endif
			return Refusal::Other;
		}

		// Whether a copy failed because another program has a file open. Windows gives no
		// reason when the copy would replace a read-only file, which waiting does not change.
		bool IsCopyInUse(const std::error_code& error)
		{
			return GetRefusal(error) == Refusal::SharingViolation;
		}

		// Whether a deletion failed because another program has a file open or runs it.
		// std::filesystem deletes read-only files.
		bool IsDeletionInUse(const std::error_code& error)
		{
			const Refusal refusal = GetRefusal(error);
			return refusal == Refusal::SharingViolation || refusal == Refusal::AccessDenied;
		}

		// Like IsDeletionInUse, for a directory with everything below it.
		bool IsTreeDeletionInUse(const std::error_code& error)
		{
			return IsDeletionInUse(error) || GetRefusal(error) == Refusal::DirectoryNotEmpty;
		}

		// Makes @p change, which reports failures through its error code, and makes it again
		// while @p isInUse says that another program kept it from being made, until it
		// succeeds, fails for another reason or FileSystem::RetryTime has passed.
		template<typename Change, typename InUse>
		void MakeChange(std::error_code& error, Change change, InUse isInUse)
		{
			const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
			error.clear();
			change(error);

			std::chrono::milliseconds pause(1);
			while (error && isInUse(error) && std::chrono::steady_clock::now() - start < FileSystem::RetryTime)
			{
				std::this_thread::sleep_for(pause);
				pause = std::min(pause * 2, c_LongestRetryPause);
				error.clear();
				change(error);
			}
		}

		bool WriteFileAtomic(const std::filesystem::path& filepath, const char* data, size_t size)
		{
			std::error_code error;

			const std::filesystem::path directory = filepath.parent_path();
			if (!directory.empty())
			{
				std::filesystem::create_directories(directory, error);
				if (error)
				{
					ST_CORE_ERROR("Could not create directory '{0}': {1}", directory, error.message());
					return false;
				}
			}

			// A unique sibling file keeps the rename on the same volume, which makes it atomic.
			std::filesystem::path temporary = filepath;
			temporary += "." + UUID().ToString() + ".tmp";

			{
				std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
				if (!stream)
				{
					ST_CORE_ERROR("Could not open '{0}' for writing", filepath);
					return false;
				}

				if (size > 0)
					stream.write(data, (std::streamsize)size);
				stream.flush();

				if (!stream)
				{
					ST_CORE_ERROR("Could not write to '{0}'", filepath);
					stream.close();
					FileSystem::RemoveEntry(temporary, error);
					return false;
				}
			}

			FileSystem::Rename(temporary, filepath, error);
			if (error)
			{
				ST_CORE_ERROR("Could not replace '{0}': {1}", filepath, error.message());
				FileSystem::RemoveEntry(temporary, error);
				return false;
			}

			return true;
		}

		// Opens a file and finds out how large it is. Only regular files are opened: some
		// platforms open directories and devices like files and then report sizes that mean
		// nothing.
		bool OpenForReading(const std::filesystem::path& filepath, std::ifstream& stream, uint64_t& size)
		{
			std::error_code error;
			if (!std::filesystem::is_regular_file(filepath, error))
				return false;

			stream.open(filepath, std::ios::binary | std::ios::ate);
			if (!stream)
				return false;

			const std::streamoff end = stream.tellg();
			if (end < 0)
				return false;

			stream.seekg(0, std::ios::beg);
			size = (uint64_t)end;
			return true;
		}

	}

	std::optional<Buffer> FileSystem::ReadFileBinary(const std::filesystem::path& filepath)
	{
		std::ifstream stream;
		uint64_t size = 0;
		if (!OpenForReading(filepath, stream, size))
			return std::nullopt;

		Buffer buffer(size);
		if (size > 0)
		{
			stream.read(buffer.As<char>(), (std::streamsize)size);
			if (!stream)
				return std::nullopt;
		}

		return buffer;
	}

	std::optional<std::string> FileSystem::ReadFileText(const std::filesystem::path& filepath)
	{
		std::ifstream stream;
		uint64_t size = 0;
		if (!OpenForReading(filepath, stream, size))
			return std::nullopt;

		std::string result((size_t)size, '\0');
		if (size > 0)
		{
			stream.read(result.data(), (std::streamsize)size);
			if (!stream)
				return std::nullopt;
		}

		// Strip the UTF-8 byte order mark some editors add.
		if (result.size() >= 3 && (uint8_t)result[0] == 0xEF && (uint8_t)result[1] == 0xBB && (uint8_t)result[2] == 0xBF)
			result.erase(0, 3);

		return result;
	}

	bool FileSystem::WriteFileBinary(const std::filesystem::path& filepath, std::span<const uint8_t> data)
	{
		return WriteFileAtomic(filepath, (const char*)data.data(), data.size());
	}

	bool FileSystem::WriteFileText(const std::filesystem::path& filepath, std::string_view text)
	{
		return WriteFileAtomic(filepath, text.data(), text.size());
	}

	bool FileSystem::Exists(const std::filesystem::path& path)
	{
		std::error_code error;
		return std::filesystem::exists(path, error);
	}

	bool FileSystem::IsDirectory(const std::filesystem::path& path)
	{
		std::error_code error;
		return std::filesystem::is_directory(path, error);
	}

	bool FileSystem::IsFile(const std::filesystem::path& path)
	{
		std::error_code error;
		return std::filesystem::is_regular_file(path, error);
	}

	bool FileSystem::CreateDirectories(const std::filesystem::path& path)
	{
		std::error_code error;
		std::filesystem::create_directories(path, error);
		if (error)
		{
			ST_CORE_ERROR("Could not create directory '{0}': {1}", path, error.message());
			return false;
		}
		return true;
	}

	bool FileSystem::Remove(const std::filesystem::path& path)
	{
		std::error_code error;
		RemoveTree(path, error);
		if (error)
		{
			ST_CORE_ERROR("Could not remove '{0}': {1}", path, error.message());
			return false;
		}
		return true;
	}

	bool FileSystem::Copy(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		std::error_code error;

		const std::filesystem::path directory = to.parent_path();
		if (!directory.empty())
			std::filesystem::create_directories(directory, error);

		const std::filesystem::copy_options options = std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing;
		MakeChange(error, [&](std::error_code& result) { std::filesystem::copy(from, to, options, result); }, IsCopyInUse);
		if (error)
		{
			ST_CORE_ERROR("Could not copy '{0}' to '{1}': {2}", from, to, error.message());
			return false;
		}
		return true;
	}

	bool FileSystem::Move(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		std::error_code error;

		const std::filesystem::path directory = to.parent_path();
		if (!directory.empty())
			std::filesystem::create_directories(directory, error);

		Rename(from, to, error);
		if (error)
		{
			ST_CORE_ERROR("Could not move '{0}' to '{1}': {2}", from, to, error.message());
			return false;
		}
		return true;
	}

	void FileSystem::Rename(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& error)
	{
		const auto isInUse = [&](const std::error_code& result)
		{
			const Refusal refusal = GetRefusal(result);
			if (refusal != Refusal::AccessDenied)
				return refusal == Refusal::SharingViolation;

			// Nothing takes the place of a directory or of a read-only file, whatever programs
			// have open: those refusals stay. A directory meets itself there when only the case
			// of its name changes.
			std::error_code ignored;
			const std::filesystem::file_status target = std::filesystem::status(to, ignored);
			if (std::filesystem::is_directory(target))
				return std::filesystem::equivalent(from, to, ignored);
			const bool readOnly = std::filesystem::exists(target) && (target.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none;
			return !readOnly;
		};
		MakeChange(error, [&](std::error_code& result) { std::filesystem::rename(from, to, result); }, isInUse);
	}

	void FileSystem::CopyNewFile(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& error)
	{
		MakeChange(error, [&](std::error_code& result) { std::filesystem::copy_file(from, to, std::filesystem::copy_options::none, result); }, IsCopyInUse);
	}

	void FileSystem::RemoveEntry(const std::filesystem::path& path, std::error_code& error)
	{
		MakeChange(error, [&](std::error_code& result) { std::filesystem::remove(path, result); }, IsDeletionInUse);
	}

	void FileSystem::RemoveTree(const std::filesystem::path& path, std::error_code& error)
	{
		MakeChange(error, [&](std::error_code& result) { std::filesystem::remove_all(path, result); }, IsTreeDeletionInUse);
	}

	std::vector<std::filesystem::path> FileSystem::ListFiles(const std::filesystem::path& directory, bool recursive)
	{
		std::vector<std::filesystem::path> files;
		std::error_code error;

		if (!std::filesystem::is_directory(directory, error))
			return files;

		if (recursive)
		{
			for (std::filesystem::recursive_directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
			{
				if (it->is_regular_file(error))
					files.emplace_back(std::filesystem::relative(it->path(), directory, error));
			}
		}
		else
		{
			for (std::filesystem::directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
			{
				if (it->is_regular_file(error))
					files.emplace_back(it->path().filename());
			}
		}

		std::sort(files.begin(), files.end());
		return files;
	}

	std::string FileSystem::ToString(const std::filesystem::path& path)
	{
		const std::u8string utf8 = path.generic_u8string();
		return std::string(utf8.begin(), utf8.end());
	}

	std::filesystem::path FileSystem::ToPath(std::string_view utf8)
	{
		return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
	}

	std::filesystem::path FileSystem::GetExecutablePath()
	{
#ifdef ST_PLATFORM_WINDOWS
		std::wstring buffer(MAX_PATH, L'\0');
		for (;;)
		{
			const DWORD length = ::GetModuleFileNameW(nullptr, buffer.data(), (DWORD)buffer.size());
			if (length == 0)
				return {};

			if (length < buffer.size())
			{
				buffer.resize(length);
				return std::filesystem::path(buffer);
			}

			// The path was truncated: retry with a larger buffer.
			buffer.resize(buffer.size() * 2);
		}
#elif defined(ST_PLATFORM_MACOS)
		uint32_t size = 0;
		_NSGetExecutablePath(nullptr, &size);
		std::string buffer(size, '\0');
		if (_NSGetExecutablePath(buffer.data(), &size) != 0)
			return {};

		std::error_code error;
		std::filesystem::path path = std::filesystem::canonical(buffer.c_str(), error);
		return error ? std::filesystem::path(buffer.c_str()) : path;
#else
		std::error_code error;
		std::filesystem::path path = std::filesystem::read_symlink("/proc/self/exe", error);
		return error ? std::filesystem::path() : path;
#endif
	}

	std::filesystem::path FileSystem::GetExecutableDirectory()
	{
		return GetExecutablePath().parent_path();
	}

	std::filesystem::path FileSystem::GetUserDataDirectory()
	{
#ifdef ST_PLATFORM_WINDOWS
		PWSTR buffer = nullptr;
		std::filesystem::path directory;
		if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &buffer)))
			directory = buffer;

		// The buffer is the caller's to free, even when the call fails.
		::CoTaskMemFree(buffer);
		return directory;
#else
		// Directories named by the environment count only when they are absolute, as the XDG
		// Base Directory Specification has it.
		const auto absolute = [](const char* value)
		{
			const std::filesystem::path path = value ? ToPath(value) : std::filesystem::path();
			return path.is_absolute() ? path : std::filesystem::path();
		};

	#ifdef ST_PLATFORM_LINUX
		if (const std::filesystem::path dataHome = absolute(std::getenv("XDG_DATA_HOME")); !dataHome.empty())
			return dataHome;
	#endif

		std::filesystem::path home = absolute(std::getenv("HOME"));
		if (home.empty())
		{
			const passwd* user = ::getpwuid(::getuid());
			home = absolute(user ? user->pw_dir : nullptr);
		}
		if (home.empty())
			return {};

	#ifdef ST_PLATFORM_MACOS
		return home / "Library" / "Application Support";
	#else
		return home / ".local" / "share";
	#endif
#endif
	}

}

#include "stpch.h"
#include "Strata/Asset/AssetSource.h"

#include "Strata/Asset/AssetPath.h"
#include "Strata/Core/FileSystem.h"

#include <map>

namespace Strata {

	namespace {

		bool IsIgnoredName(const std::string& name)
		{
			return name.empty() || name.front() == '.' || name == "__pycache__";
		}

		class DirectoryAssetSource : public AssetSource
		{
		public:
			explicit DirectoryAssetSource(const std::filesystem::path& directory)
				: m_Directory(directory)
			{
				Refresh();
			}

			bool Exists(std::string_view path) const override
			{
				std::scoped_lock<std::mutex> lock(m_Mutex);
				return m_Files.contains(AssetPath::ToKey(path));
			}

			std::string GetCanonicalPath(std::string_view path) const override
			{
				std::scoped_lock<std::mutex> lock(m_Mutex);
				const auto it = m_Files.find(AssetPath::ToKey(path));
				return it != m_Files.end() ? it->second : std::string();
			}

			std::optional<Buffer> Read(std::string_view path) const override
			{
				const std::string canonicalPath = GetCanonicalPath(path);
				if (canonicalPath.empty())
				{
					ST_CORE_ERROR("Asset '{0}' does not exist in '{1}'", path, GetName());
					return std::nullopt;
				}

				std::optional<Buffer> data = FileSystem::ReadFileBinary(m_Directory / FileSystem::ToPath(canonicalPath));
				if (!data)
					ST_CORE_ERROR("Could not read asset '{0}' from '{1}'", canonicalPath, GetName());

				return data;
			}

			std::vector<std::string> List(std::string_view directory) const override
			{
				std::vector<std::string> result;

				std::string prefix;
				if (!AssetPath::ToKeyPrefix(directory, prefix))
					return result;

				std::scoped_lock<std::mutex> lock(m_Mutex);
				for (auto it = m_Files.lower_bound(prefix); it != m_Files.end() && it->first.starts_with(prefix); ++it)
					result.push_back(it->second);

				return result;
			}

			void Refresh() override
			{
				std::map<std::string, std::string> files;
				std::vector<std::filesystem::path> openDirectories;
				Scan(m_Directory, {}, openDirectories, files);

				std::scoped_lock<std::mutex> lock(m_Mutex);
				m_Files = std::move(files);
			}

			std::string GetName() const override
			{
				return FileSystem::ToString(m_Directory);
			}
		private:
			// Adds the files of @p directory, whose asset path is @p path, and of the
			// directories below it. @p openDirectories are the directories being scanned.
			void Scan(const std::filesystem::path& directory, const std::string& path, std::vector<std::filesystem::path>& openDirectories, std::map<std::string, std::string>& files) const
			{
				std::error_code error;

				// Links to directories are followed, so one that leads back to a directory it
				// is inside of would be followed forever.
				std::filesystem::path location = std::filesystem::canonical(directory, error);
				if (error)
				{
					ST_CORE_ERROR("Could not read the directory '{0}': {1}", directory, error.message());
					return;
				}

				if (std::find(openDirectories.begin(), openDirectories.end(), location) != openDirectories.end())
				{
					ST_CORE_WARN("'{0}' in '{1}' is ignored: it is a link to a directory it is inside of", path, GetName());
					return;
				}

				openDirectories.push_back(std::move(location));

				for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
				{
					const std::string name = FileSystem::ToString(it->path().filename());
					if (IsIgnoredName(name))
						continue;

					const std::string entryPath = path.empty() ? name : path + "/" + name;

					// An entry that cannot be examined is neither a directory nor a file.
					std::error_code entryError;
					const bool isDirectory = it->is_directory(entryError);
					if (!isDirectory && !it->is_regular_file(entryError))
						continue;

					// Said once for a directory, not for every file inside it.
					const std::string key = AssetPath::ToKey(entryPath);
					if (key.empty())
					{
						ST_CORE_WARN("'{0}' in '{1}' is ignored: its name cannot be used on every platform", entryPath, GetName());
						continue;
					}

					if (isDirectory)
					{
						Scan(it->path(), entryPath, openDirectories, files);
						continue;
					}

					const auto [existing, inserted] = files.emplace(key, entryPath);
					if (!inserted)
						ST_CORE_ERROR("Assets '{0}' and '{1}' in '{2}' differ only by case; '{1}' is ignored", existing->second, entryPath, GetName());
				}

				if (error)
					ST_CORE_ERROR("Could not read the directory '{0}': {1}", directory, error.message());

				openDirectories.pop_back();
			}
		private:
			std::filesystem::path m_Directory;

			mutable std::mutex m_Mutex;
			// Key (see AssetPath::ToKey) -> path as spelled on disk
			std::map<std::string, std::string> m_Files;
		};

	}

	std::optional<std::string> AssetSource::ReadText(std::string_view path) const
	{
		const std::optional<Buffer> data = Read(path);
		if (!data)
			return std::nullopt;

		// Some editors put a UTF-8 byte order mark in front of the text.
		std::string_view text = data->AsStringView();
		if (text.starts_with("\xEF\xBB\xBF"))
			text.remove_prefix(3);

		return std::string(text);
	}

	Ref<AssetSource> AssetSource::OpenDirectory(const std::filesystem::path& directory)
	{
		if (!FileSystem::IsDirectory(directory))
		{
			ST_CORE_ERROR("Asset directory '{0}' does not exist", directory);
			return nullptr;
		}

		// Absolute, so that the source keeps working when the working directory changes.
		std::error_code error;
		const std::filesystem::path absoluteDirectory = std::filesystem::absolute(directory, error);
		return CreateRef<DirectoryAssetSource>(error ? directory : absoluteDirectory);
	}

}

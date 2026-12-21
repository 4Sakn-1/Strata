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

			bool ExistsNow(std::string_view path) const override
			{
				return !FindNow(path).empty();
			}

			std::optional<Buffer> ReadNow(std::string_view path) const override
			{
				const std::filesystem::path file = FindNow(path);
				if (file.empty())
					return std::nullopt;

				std::optional<Buffer> data = FileSystem::ReadFileBinary(file);
				// A file that another program removed in the meantime does not exist, which is
				// no error.
				if (!data && FileSystem::IsFile(file))
					ST_CORE_ERROR("Could not read asset '{0}' from '{1}'", AssetPath::Normalize(path), GetName());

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

					// Said once for a directory, not for every file inside it. A backslash in a
					// name would read as a separator elsewhere, and FindNow could not follow it.
					const std::string key = name.find('\\') == std::string::npos ? AssetPath::ToKey(entryPath) : std::string();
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

					// Of paths that differ only by case, the one that comes first byte by byte is
					// kept, whatever order the directories list their entries in. FindNow looks
					// for the same one.
					const auto [existing, inserted] = files.emplace(key, entryPath);
					if (!inserted)
					{
						std::string ignored = entryPath;
						if (ignored < existing->second)
							std::swap(ignored, existing->second);

						ST_CORE_ERROR("Assets '{0}' and '{1}' in '{2}' differ only by case; '{1}' is ignored", existing->second, ignored, GetName());
					}
				}

				if (error)
					ST_CORE_ERROR("Could not read the directory '{0}': {1}", directory, error.message());

				openDirectories.pop_back();
			}

			// The file on disk that @p path names now, or an empty path when there is none: the
			// file that a refresh would list under the key of @p path. What the source listed
			// is not used; the disk is searched by the rules of Scan. A case-sensitive file
			// system can hold several directories or files whose names have the key of one name
			// of the path. They are tried in the order of their names byte by byte, and where
			// one leads nowhere the search goes on with the next. Names with the same key differ
			// only in the case of ASCII letters and are equally long, so the first file found is
			// the one whose path comes first byte by byte, which is the one Scan keeps.
			std::filesystem::path FindNow(std::string_view path) const
			{
				const std::string key = AssetPath::ToKey(path);
				if (key.empty())
					return {};

				std::vector<std::string_view> names;
				for (size_t start = 0; start < key.size();)
				{
					const size_t end = std::min(key.find('/', start), key.size());
					names.push_back(std::string_view(key).substr(start, end - start));
					start = end + 1;
				}

				// A directory on the way to the file, one for every name of the path that was
				// reached.
				struct Level
				{
					// Where the directory is, as Scan compares directories.
					std::filesystem::path Location;
					// The entries of the directory that have the name of the level, in the order
					// they are tried.
					std::vector<std::filesystem::path> Entries;
					// How many of them were tried.
					size_t Tried = 0;
				};

				// A stack of its own rather than recursion, as the path can have any number of
				// names.
				std::vector<Level> levels;
				const auto enter = [&names, &levels](const std::filesystem::path& directory)
				{
					// As in Scan, a link to a directory that the search is inside of is not
					// followed, and neither is a directory whose location cannot be found out.
					std::error_code error;
					std::filesystem::path location = std::filesystem::canonical(directory, error);
					if (error || std::any_of(levels.begin(), levels.end(), [&location](const Level& level) { return level.Location == location; }))
						return;

					const size_t depth = levels.size();
					std::vector<std::filesystem::path> entries = FindEntries(directory, names[depth], depth + 1 == names.size());
					levels.push_back({ std::move(location), std::move(entries) });
				};

				enter(m_Directory);
				while (!levels.empty())
				{
					Level& level = levels.back();
					if (level.Tried == level.Entries.size())
					{
						levels.pop_back();
						continue;
					}

					const std::filesystem::path entry = level.Entries[level.Tried++];
					if (levels.size() == names.size())
						return entry;

					enter(entry);
				}

				return {};
			}

			// The entries of @p directory whose names have the key @p name, and which are files
			// or directories as @p isFile says, in the order of their names byte by byte. Every
			// entry is compared, as a file system that ignores case also takes names spelled
			// otherwise, and other names that Scan does not list. Only a case-sensitive file
			// system has more than one.
			static std::vector<std::filesystem::path> FindEntries(const std::filesystem::path& directory, std::string_view name, bool isFile)
			{
				std::vector<std::pair<std::string, std::filesystem::path>> found;

				std::error_code error;
				for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
				{
					std::string entryName = FileSystem::ToString(it->path().filename());
					if (IsIgnoredName(entryName) || AssetPath::ToKey(entryName) != name)
						continue;

					std::error_code entryError;
					if (isFile ? it->is_regular_file(entryError) : it->is_directory(entryError))
						found.emplace_back(std::move(entryName), it->path());
				}

				std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

				std::vector<std::filesystem::path> entries;
				entries.reserve(found.size());
				for (std::pair<std::string, std::filesystem::path>& entry : found)
					entries.push_back(std::move(entry.second));

				return entries;
			}
		private:
			std::filesystem::path m_Directory;

			mutable std::mutex m_Mutex;
			// Key (see AssetPath::ToKey) -> path as spelled on disk
			std::map<std::string, std::string> m_Files;
		};

	}

	std::optional<Buffer> AssetSource::ReadNow(std::string_view path) const
	{
		if (!Exists(path))
			return std::nullopt;

		return Read(path);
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

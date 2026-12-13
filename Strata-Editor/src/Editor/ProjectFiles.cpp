#include "Editor/ProjectFiles.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetMetadata.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Project/Project.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata {

	namespace {

		// A folder or file that is there, on disk and as an asset path.
		struct Location
		{
			std::filesystem::path Disk;
			std::string Path;
			bool IsFolder = false;
		};

		std::filesystem::path GetAssetDirectory(const char* function)
		{
			const Ref<Project>& project = Project::GetActive();
			ST_VERIFY(project && !project->IsPacked(), "ProjectFiles::{0} needs a project that is being made", function);
			return project->GetAssetDirectory();
		}

		std::string JoinPath(std::string_view folder, std::string_view name)
		{
			return folder.empty() ? std::string(name) : std::string(folder) + "/" + std::string(name);
		}

		bool IsRoot(std::string_view path)
		{
			return path.empty() || path == ".";
		}

		// The entry of @p directory that the name @p name stands for: the one spelled like it,
		// or else one whose name differs only in case. Entries that are not listed do not count.
		std::optional<std::filesystem::directory_entry> FindEntry(const std::filesystem::path& directory, std::string_view name)
		{
			const std::string key = AssetPath::ToKey(name);
			std::optional<std::filesystem::directory_entry> found;
			std::error_code error;
			for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
			{
				const std::string entryName = FileSystem::ToString(it->path().filename());
				if (!ProjectFiles::IsValidName(entryName) || AssetPath::ToKey(entryName) != key)
					continue;

				if (entryName == name)
					return *it;
				if (!found)
					found = *it;
			}
			return found;
		}

		std::optional<Location> Locate(const char* function, std::string_view path)
		{
			Location location{ GetAssetDirectory(function), std::string(), true };
			if (IsRoot(path))
				return location;

			const std::string normalized = AssetPath::Normalize(path);
			if (normalized.empty())
				return std::nullopt;

			size_t start = 0;
			while (start < normalized.size())
			{
				if (!location.IsFolder)
					return std::nullopt;

				const size_t end = std::min(normalized.find('/', start), normalized.size());
				const std::optional<std::filesystem::directory_entry> entry = FindEntry(location.Disk, std::string_view(normalized).substr(start, end - start));
				if (!entry)
					return std::nullopt;

				std::error_code error;
				location.Disk = entry->path();
				location.Path = JoinPath(location.Path, FileSystem::ToString(entry->path().filename()));
				location.IsFolder = entry->is_directory(error);
				if (!location.IsFolder && !entry->is_regular_file(error))
					return std::nullopt;

				start = end + 1;
			}
			return location;
		}

		// The import settings of the file at @p location, when it has any.
		std::optional<Location> LocateMetadata(const Location& location)
		{
			if (location.IsFolder)
				return std::nullopt;

			const std::filesystem::path directory = location.Disk.parent_path();
			const std::string name = FileSystem::ToString(location.Disk.filename()) + std::string(AssetMetadata::Extension);
			std::error_code error;
			for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
			{
				const std::string entryName = FileSystem::ToString(it->path().filename());
				if (AssetPath::ToKey(entryName) == AssetPath::ToKey(name) && it->is_regular_file(error))
					return Location{ it->path(), AssetMetadata::GetPath(location.Path), false };
			}
			return std::nullopt;
		}

		// Whether @p target is on disk and is not @p self: a file system that ignores more of
		// case than asset paths do, such as in letters beyond ASCII, sees names alike that
		// they tell apart. A rename would replace it.
		bool IsOnDisk(const std::filesystem::path& target, const Location* self)
		{
			std::error_code error;
			if (!std::filesystem::exists(std::filesystem::symlink_status(target, error)))
				return false;

			return !self || !std::filesystem::equivalent(target, self->Disk, error);
		}

		// Whether the folder @p folder has something named @p name other than @p self.
		bool IsTaken(const Location& folder, std::string_view name, const Location* self)
		{
			if (IsOnDisk(folder.Disk / FileSystem::ToPath(name), self))
				return true;

			const std::optional<std::filesystem::directory_entry> entry = FindEntry(folder.Disk, name);
			if (!entry)
				return false;

			std::error_code error;
			return !self || !std::filesystem::equivalent(entry->path(), self->Disk, error);
		}

		// Whether the folder @p folder has import settings for the name @p name.
		bool HasMetadataFor(const Location& folder, std::string_view name)
		{
			const std::string metadataName = std::string(name) + std::string(AssetMetadata::Extension);
			std::error_code error;
			if (std::filesystem::exists(std::filesystem::symlink_status(folder.Disk / FileSystem::ToPath(metadataName), error)))
				return true;

			for (std::filesystem::directory_iterator it(folder.Disk, error), end; !error && it != end; it.increment(error))
			{
				if (AssetPath::ToKey(FileSystem::ToString(it->path().filename())) == AssetPath::ToKey(metadataName))
					return true;
			}
			return false;
		}

		// Copies the directory @p from to @p to, which does not exist yet, with the files and
		// directories in it. Anything else is left out and counted in @p skipped: links and
		// junctions, which could lead back into the directory, into the assets or anywhere
		// else, and devices. Directories as deep as the data makes them are gone through
		// without recursion.
		void CopyDirectory(const std::filesystem::path& from, const std::filesystem::path& to, size_t& skipped, std::error_code& error)
		{
			std::vector<std::pair<std::filesystem::path, std::filesystem::path>> pending = { { from, to } };
			while (!pending.empty() && !error)
			{
				const auto [source, destination] = std::move(pending.back());
				pending.pop_back();
				if (!std::filesystem::create_directory(destination, error) && !error)
					error = std::make_error_code(std::errc::file_exists);

				for (std::filesystem::directory_iterator it(source, error), end; !error && it != end; it.increment(error))
				{
					const std::filesystem::file_status status = it->symlink_status(error);
					if (error)
						break;

					// The status of the entry itself: a link to a directory is no directory.
					const std::filesystem::path target = destination / it->path().filename();
					if (std::filesystem::is_directory(status))
						pending.emplace_back(it->path(), target);
					else if (std::filesystem::is_regular_file(status))
						FileSystem::CopyNewFile(it->path(), target, error);
					else
						skipped++;
				}
			}
		}

		// Import settings at the place of @p name in @p folder that belong to nothing there:
		// a file that moved there would take them on.
		bool HasStrayMetadata(const Location& folder, std::string_view name, const Location& self)
		{
			if (self.IsFolder)
				return false;

			const std::string metadataName = std::string(name) + std::string(AssetMetadata::Extension);
			const std::optional<Location> own = LocateMetadata(self);
			const std::filesystem::path target = folder.Disk / FileSystem::ToPath(metadataName);
			std::error_code error;
			if (std::filesystem::exists(std::filesystem::symlink_status(target, error)) && (!own || !std::filesystem::equivalent(target, own->Disk, error)))
				return true;

			for (std::filesystem::directory_iterator it(folder.Disk, error), end; !error && it != end; it.increment(error))
			{
				const std::string entryName = FileSystem::ToString(it->path().filename());
				if (AssetPath::ToKey(entryName) != AssetPath::ToKey(metadataName))
					continue;

				// The settings of the file itself, when only the case of its name changes.
				std::error_code sameError;
				return !own || !std::filesystem::equivalent(it->path(), own->Disk, sameError);
			}
			return false;
		}

		// Puts the folder or file at @p from into @p folder as @p name, with its import
		// settings, after checking that nothing is in the way.
		std::string Relocate(const Location& from, const Location& folder, std::string_view name)
		{
			const std::string path = JoinPath(folder.Path, name);
			if (path == from.Path)
				return path;

			if (IsTaken(folder, name, &from))
			{
				ST_ERROR("'{0}' cannot become '{1}': something of that name is in the assets already", from.Path, path);
				return {};
			}

			if (HasStrayMetadata(folder, name, from))
			{
				ST_ERROR("'{0}' cannot become '{1}': the import settings '{2}' of a file that is gone are in the way", from.Path, path, AssetMetadata::GetPath(path));
				return {};
			}

			const std::optional<Location> metadata = LocateMetadata(from);
			const std::filesystem::path target = folder.Disk / FileSystem::ToPath(name);
			std::error_code error;
			FileSystem::Rename(from.Disk, target, error);
			if (error)
			{
				ST_ERROR("Could not move '{0}' to '{1}': {2}", from.Path, path, error.message());
				return {};
			}

			if (metadata)
			{
				const std::filesystem::path metadataTarget = folder.Disk / FileSystem::ToPath(std::string(name) + std::string(AssetMetadata::Extension));
				FileSystem::Rename(metadata->Disk, metadataTarget, error);
				if (error)
				{
					// The file goes back to its settings rather than lose them.
					ST_ERROR("Could not move the import settings '{0}' to '{1}': {2}", metadata->Path, AssetMetadata::GetPath(path), error.message());
					std::error_code undoError;
					FileSystem::Rename(target, from.Disk, undoError);
					if (undoError)
						ST_ERROR("Could not move '{0}' back to '{1}': {2}", path, from.Path, undoError.message());
					AssetManager::Refresh();
					return {};
				}
			}

			AssetManager::Refresh();
			ST_INFO("'{0}' is now '{1}'", from.Path, path);
			return path;
		}

	}

	std::vector<ProjectFiles::Entry> ProjectFiles::List(std::string_view folder)
	{
		std::vector<Entry> entries;
		const std::optional<Location> location = Locate("List", folder);
		if (!location || !location->IsFolder)
			return entries;

		std::error_code error;
		for (std::filesystem::directory_iterator it(location->Disk, error), end; !error && it != end; it.increment(error))
		{
			const std::string name = FileSystem::ToString(it->path().filename());
			if (!IsValidName(name))
				continue;

			std::error_code entryError;
			const bool isFolder = it->is_directory(entryError);
			if (!isFolder && !it->is_regular_file(entryError))
				continue;

			entries.push_back({ name, JoinPath(location->Path, name), isFolder });
		}

		if (error)
			ST_ERROR("Could not read the folder '{0}' of the assets: {1}", location->Path, error.message());

		std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
		{
			return std::make_tuple(!a.IsFolder, AssetPath::ToKey(a.Name), a.Name) < std::make_tuple(!b.IsFolder, AssetPath::ToKey(b.Name), b.Name);
		});

		// Of names that differ only in case, asset sources read one; so does the list.
		entries.erase(std::unique(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
		{
			return AssetPath::ToKey(a.Name) == AssetPath::ToKey(b.Name);
		}), entries.end());
		return entries;
	}

	bool ProjectFiles::IsFolder(std::string_view path)
	{
		const std::optional<Location> location = Locate("IsFolder", path);
		return location && location->IsFolder;
	}

	std::string ProjectFiles::GetCanonicalPath(std::string_view path)
	{
		const std::optional<Location> location = Locate("GetCanonicalPath", path);
		return location ? location->Path : std::string();
	}

	bool ProjectFiles::IsValidName(std::string_view name)
	{
		return !name.empty() && name.find('/') == std::string_view::npos && AssetPath::Normalize(name) == name
			&& name.front() != '.' && name != "__pycache__" && !AssetMetadata::IsMetadataPath(name);
	}

	std::string ProjectFiles::GetUniqueName(std::string_view folder, std::string_view name)
	{
		const std::optional<Location> location = Locate("GetUniqueName", folder);
		// Import settings without their file would be taken on by a new file of that name.
		const auto isFree = [&](std::string_view candidate)
		{
			return !IsTaken(*location, candidate, nullptr) && !HasMetadataFor(*location, candidate);
		};
		if (!location || !location->IsFolder || isFree(name))
			return std::string(name);

		// The extension as it is spelled, which AssetPath gives in lower case.
		const size_t stemLength = name.size() - AssetPath::GetExtension(name).size();
		const std::string stem(name.substr(0, stemLength));
		const std::string extension(name.substr(stemLength));
		for (uint32_t number = 2;; number++)
		{
			std::string candidate = stem + " " + std::to_string(number) + extension;
			if (isFree(candidate))
				return candidate;
		}
	}

	std::string ProjectFiles::CreateFolder(std::string_view parent, std::string_view name)
	{
		const std::optional<Location> location = Locate("CreateFolder", parent);
		if (!location || !location->IsFolder)
		{
			ST_ERROR("No folder can be created in '{0}': there is no such folder in the assets", parent);
			return {};
		}

		if (!IsValidName(name))
		{
			ST_ERROR("'{0}' cannot be the name of a folder in the assets", name);
			return {};
		}

		const std::string path = JoinPath(location->Path, name);
		if (IsTaken(*location, name, nullptr))
		{
			ST_ERROR("The folder '{0}' cannot be created: something of that name is in the assets already", path);
			return {};
		}

		std::error_code error;
		if (!std::filesystem::create_directory(location->Disk / FileSystem::ToPath(name), error))
		{
			ST_ERROR("Could not create the folder '{0}' in the assets: {1}", path, error ? error.message() : std::string("it exists"));
			return {};
		}

		ST_INFO("Created the folder '{0}'", path);
		return path;
	}

	std::string ProjectFiles::Rename(std::string_view path, std::string_view name)
	{
		const std::optional<Location> location = Locate("Rename", path);
		if (!location)
		{
			ST_ERROR("'{0}' cannot be renamed: it is not in the assets", path);
			return {};
		}

		if (location->Path.empty())
		{
			ST_ERROR("The asset directory cannot be renamed");
			return {};
		}

		if (!IsValidName(name))
		{
			ST_ERROR("'{0}' cannot be renamed to '{1}': that cannot be the name of a file in the assets", location->Path, name);
			return {};
		}

		const std::optional<Location> folder = Locate("Rename", AssetPath::GetDirectory(location->Path));
		ST_ASSERT(folder && folder->IsFolder, "What is in the assets is in a folder");
		return Relocate(*location, *folder, name);
	}

	std::string ProjectFiles::Move(std::string_view path, std::string_view folder)
	{
		const std::optional<Location> location = Locate("Move", path);
		if (!location)
		{
			ST_ERROR("'{0}' cannot be moved: it is not in the assets", path);
			return {};
		}

		if (location->Path.empty())
		{
			ST_ERROR("The asset directory cannot be moved");
			return {};
		}

		const std::optional<Location> target = Locate("Move", folder);
		if (!target || !target->IsFolder)
		{
			ST_ERROR("'{0}' cannot be moved to '{1}': there is no such folder in the assets", location->Path, folder);
			return {};
		}

		const std::string key = AssetPath::ToKey(location->Path);
		const std::string targetKey = AssetPath::ToKey(target->Path);
		if (location->IsFolder && (targetKey == key || targetKey.starts_with(key + "/")))
		{
			ST_ERROR("The folder '{0}' cannot be moved into '{1}', which is inside it", location->Path, target->Path);
			return {};
		}

		return Relocate(*location, *target, FileSystem::ToString(location->Disk.filename()));
	}

	std::string ProjectFiles::Import(const std::filesystem::path& source, std::string_view folder)
	{
		const std::optional<Location> target = Locate("Import", folder);
		std::error_code error;
		const bool isDirectory = std::filesystem::is_directory(source, error);
		if (!isDirectory && !std::filesystem::is_regular_file(source, error))
		{
			ST_ERROR("'{0}' cannot be imported: it is neither a file nor a directory", source);
			return {};
		}

		if (!target || !target->IsFolder)
		{
			ST_ERROR("'{0}' cannot be imported into '{1}': there is no such folder in the assets", source, folder);
			return {};
		}

		// "C:/Images/" names the directory "Images" as well.
		std::filesystem::path normalized = source.lexically_normal();
		if (!normalized.has_filename())
			normalized = normalized.parent_path();
		const std::string sourceName = FileSystem::ToString(normalized.filename());
		if (!IsValidName(sourceName))
		{
			ST_ERROR("'{0}' cannot be imported: '{1}' cannot be the name of a file in the assets", source, sourceName);
			return {};
		}

		if (isDirectory)
		{
			// A directory that holds the folder would be copied into itself without end.
			const std::filesystem::path from = std::filesystem::weakly_canonical(source, error);
			const std::filesystem::path into = std::filesystem::weakly_canonical(target->Disk, error);
			const std::filesystem::path relative = into.lexically_relative(from);
			if (!error && !relative.empty() && *relative.begin() != "..")
			{
				ST_ERROR("'{0}' cannot be imported into '{1}', which is inside it", source, target->Path);
				return {};
			}
		}

		const std::string name = GetUniqueName(target->Path, sourceName);
		const std::filesystem::path destination = target->Disk / FileSystem::ToPath(name);
		const std::filesystem::path metadataDestination = target->Disk / FileSystem::ToPath(name + std::string(AssetMetadata::Extension));
		size_t skipped = 0;
		if (isDirectory)
			CopyDirectory(source, destination, skipped, error);
		else
			FileSystem::CopyNewFile(source, destination, error);

		// The import settings of a file go along, when it has any.
		const std::filesystem::path metadata = FileSystem::ToPath(FileSystem::ToString(normalized) + std::string(AssetMetadata::Extension));
		std::error_code metadataError;
		if (!error && !isDirectory && std::filesystem::is_regular_file(metadata, metadataError))
			FileSystem::CopyNewFile(metadata, metadataDestination, error);

		if (error)
		{
			ST_ERROR("Could not import '{0}' into '{1}': {2}", source, target->Path, error.message());
			// The name and its settings were free (GetUniqueName): what is there now was made here.
			std::error_code cleanupError;
			FileSystem::RemoveTree(destination, cleanupError);
			if (!isDirectory)
				FileSystem::RemoveEntry(metadataDestination, cleanupError);
			AssetManager::Refresh();
			return {};
		}

		const std::string path = JoinPath(target->Path, name);
		AssetManager::Refresh();
		if (skipped > 0)
			ST_WARN("Imported '{0}' as '{1}' without {2} links or other entries in it that are neither files nor folders", source, path, skipped);
		else
			ST_INFO("Imported '{0}' as '{1}'", source, path);
		return path;
	}

	bool ProjectFiles::Remove(std::string_view path)
	{
		const std::optional<Location> location = Locate("Remove", path);
		if (!location)
		{
			ST_ERROR("'{0}' cannot be deleted: it is not in the assets", path);
			return false;
		}

		if (location->Path.empty())
		{
			ST_ERROR("The asset directory cannot be deleted");
			return false;
		}

		const std::optional<Location> metadata = LocateMetadata(*location);
		std::error_code error;
		if (location->IsFolder)
			FileSystem::RemoveTree(location->Disk, error);
		else
			FileSystem::RemoveEntry(location->Disk, error);

		if (!error && metadata)
			FileSystem::RemoveEntry(metadata->Disk, error);

		AssetManager::Refresh();
		if (error)
		{
			ST_ERROR("Could not delete '{0}' from the assets: {1}", location->Path, error.message());
			return false;
		}

		ST_INFO("Deleted '{0}'", location->Path);
		return true;
	}

	std::string ProjectFiles::Write(std::string_view path, std::span<const uint8_t> contents)
	{
		std::string written = WriteFile(path, contents);
		if (!written.empty())
			AssetManager::Refresh();
		return written;
	}

	std::vector<std::string> ProjectFiles::Write(std::span<const FileContents> files)
	{
		// The project is needed without files as well.
		GetAssetDirectory("Write");

		std::vector<std::string> written;
		written.reserve(files.size());
		bool anyWritten = false;
		for (const FileContents& file : files)
		{
			written.push_back(WriteFile(file.Path, std::span<const uint8_t>((const uint8_t*)file.Data.data(), file.Data.size())));
			if (!written.back().empty())
				anyWritten = true;
		}

		if (anyWritten)
			AssetManager::Refresh();
		return written;
	}

	std::string ProjectFiles::WriteFile(std::string_view path, std::span<const uint8_t> contents)
	{
		Location folder{ GetAssetDirectory("Write"), std::string(), true };
		const std::string normalized = AssetPath::Normalize(path);
		if (normalized.empty())
		{
			ST_ERROR("'{0}' cannot be written: it is no asset path", path);
			return {};
		}

		std::vector<std::string> names;
		for (size_t start = 0; start <= normalized.size();)
		{
			const size_t end = std::min(normalized.find('/', start), normalized.size());
			names.push_back(normalized.substr(start, end - start));
			start = end + 1;
		}

		for (const std::string& name : names)
		{
			if (!IsValidName(name))
			{
				ST_ERROR("'{0}' cannot be written: '{1}' cannot be the name of one of the assets", path, name);
				return {};
			}
		}

		// The folders on the way are those that are there, in whatever case, and new ones
		// for the rest; the first new one goes again when the file cannot be written.
		std::filesystem::path firstCreated;
		const auto removeCreated = [&firstCreated]()
		{
			std::error_code error;
			if (!firstCreated.empty())
				FileSystem::RemoveTree(firstCreated, error);
		};

		for (size_t i = 0; i + 1 < names.size(); i++)
		{
			std::error_code error;
			const std::optional<std::filesystem::directory_entry> entry = FindEntry(folder.Disk, names[i]);
			if (entry && !entry->is_directory(error))
			{
				ST_ERROR("'{0}' cannot be written: '{1}' is no folder", path, JoinPath(folder.Path, FileSystem::ToString(entry->path().filename())));
				removeCreated();
				return {};
			}

			if (entry)
			{
				folder.Disk = entry->path();
				folder.Path = JoinPath(folder.Path, FileSystem::ToString(entry->path().filename()));
				continue;
			}

			folder.Disk /= FileSystem::ToPath(names[i]);
			folder.Path = JoinPath(folder.Path, names[i]);
			if (!std::filesystem::create_directory(folder.Disk, error))
			{
				ST_ERROR("Could not create the folder '{0}' in the assets: {1}", folder.Path, error ? error.message() : std::string("something of that name is there"));
				removeCreated();
				return {};
			}
			if (firstCreated.empty())
				firstCreated = folder.Disk;
		}

		const std::string& name = names.back();
		std::filesystem::path target = folder.Disk / FileSystem::ToPath(name);
		std::string assetPath = JoinPath(folder.Path, name);
		if (const std::optional<std::filesystem::directory_entry> entry = FindEntry(folder.Disk, name))
		{
			std::error_code error;
			target = entry->path();
			assetPath = JoinPath(folder.Path, FileSystem::ToString(entry->path().filename()));
			if (!entry->is_regular_file(error))
			{
				ST_ERROR("'{0}' cannot be written: it is no file", assetPath);
				return {};
			}
		}
		else if (IsOnDisk(target, nullptr) || HasMetadataFor(folder, name))
		{
			// A file system that ignores more of case than asset paths do, or the import
			// settings of a file that is gone, which a new file would take on.
			ST_ERROR("'{0}' cannot be written: something of that name is in the way", assetPath);
			removeCreated();
			return {};
		}

		if (!FileSystem::WriteFileBinary(target, contents))
		{
			removeCreated();
			return {};
		}

		ST_INFO("Wrote '{0}'", assetPath);
		return assetPath;
	}

}

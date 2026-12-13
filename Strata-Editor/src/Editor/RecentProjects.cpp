#include "Editor/RecentProjects.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Utils/Json.h>

#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace Strata {

	namespace {

		// @p path as the list holds it: absolute, without "." and "..".
		std::filesystem::path MakeAbsolute(const std::filesystem::path& path)
		{
			std::error_code error;
			const std::filesystem::path absolute = std::filesystem::absolute(path, error);
			return (error ? path : absolute).lexically_normal();
		}

		// Whether two absolute paths name the same file, also when they are written apart,
		// as in another case on Windows.
		bool IsSameFile(const std::filesystem::path& a, const std::filesystem::path& b)
		{
			std::error_code error;
			return a == b || (std::filesystem::equivalent(a, b, error) && !error);
		}

	}

	RecentProjects::RecentProjects(std::filesystem::path file)
		: m_File(std::move(file))
	{
		Load();
	}

	bool RecentProjects::Add(const std::filesystem::path& projectFile)
	{
		const std::filesystem::path absolute = MakeAbsolute(projectFile);
		if (const auto it = Find(absolute); it != m_ProjectFiles.end())
			m_ProjectFiles.erase(it);

		m_ProjectFiles.insert(m_ProjectFiles.begin(), absolute);
		if (m_ProjectFiles.size() > MaxCount)
			m_ProjectFiles.resize(MaxCount);
		return Save();
	}

	bool RecentProjects::Remove(const std::filesystem::path& projectFile)
	{
		const auto it = Find(MakeAbsolute(projectFile));
		if (it == m_ProjectFiles.end())
			return true;

		m_ProjectFiles.erase(it);
		return Save();
	}

	bool RecentProjects::Clear()
	{
		m_ProjectFiles.clear();
		return Save();
	}

	void RecentProjects::Load()
	{
		if (m_File.empty() || !FileSystem::Exists(m_File))
			return;

		const std::string name = FileSystem::ToString(m_File);
		const std::optional<std::string> text = FileSystem::ReadFileText(m_File);
		if (!text)
		{
			ST_ERROR("Could not read the recent projects from '{0}'", name);
			return;
		}

		Json root;
		if (!JsonUtils::ParseFile(*text, "recent project list", name, Version, root))
			return;

		const JsonContext context(name);
		const Json* projects = JsonUtils::FindArray(root, "Projects");
		if (!projects)
			return;

		for (const Json& entry : *projects)
		{
			if (!entry.is_string() || entry.get_ref<const std::string&>().empty())
			{
				ST_WARN("{0}: an entry of 'Projects' is not the path of a project file and is left out", name);
				continue;
			}

			const std::filesystem::path projectFile = MakeAbsolute(FileSystem::ToPath(entry.get_ref<const std::string&>()));
			if (m_ProjectFiles.size() < MaxCount && Find(projectFile) == m_ProjectFiles.end())
				m_ProjectFiles.push_back(projectFile);
		}
	}

	bool RecentProjects::Save() const
	{
		if (m_File.empty())
			return true;

		Json projects = Json::array();
		for (const std::filesystem::path& projectFile : m_ProjectFiles)
			projects.push_back(FileSystem::ToString(projectFile));

		Json root;
		root["Version"] = Version;
		root["Projects"] = std::move(projects);
		return FileSystem::WriteFileText(m_File, JsonUtils::ToString(root));
	}

	std::vector<std::filesystem::path>::iterator RecentProjects::Find(const std::filesystem::path& projectFile)
	{
		for (auto it = m_ProjectFiles.begin(); it != m_ProjectFiles.end(); ++it)
		{
			if (IsSameFile(*it, projectFile))
				return it;
		}
		return m_ProjectFiles.end();
	}

}

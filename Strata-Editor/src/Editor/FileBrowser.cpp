#include "Editor/FileBrowser.h"

#include <Strata/Core/FileSystem.h>

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <system_error>
#include <utility>

namespace Strata {

	namespace {

		char ToLower(char c)
		{
			return (char)std::tolower((unsigned char)c);
		}

		// Names in the order people look for them in: without regard to the case of letters.
		bool ComesBefore(const std::string& a, const std::string& b)
		{
			return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y)
			{
				return ToLower(x) < ToLower(y);
			});
		}

	}

	FileBrowser::FileBrowser(Mode mode, std::vector<std::string> extensions)
		: m_Mode(mode), m_Extensions(std::move(extensions))
	{
		std::error_code error;
		const std::filesystem::path current = std::filesystem::current_path(error);
		if (!error)
			SetDirectory(current);
	}

	bool FileBrowser::SetDirectory(const std::filesystem::path& directory)
	{
		std::error_code error;
		if (directory.empty() || !std::filesystem::is_directory(directory, error))
			return false;

		std::filesystem::path absolute = std::filesystem::absolute(directory, error);
		if (error)
			absolute = directory;

		// Without a separator at the end, which would make the directory its own parent.
		absolute = absolute.lexically_normal();
		if (!absolute.has_filename() && absolute != absolute.root_path())
			absolute = absolute.parent_path();

		m_Directory = absolute;
		m_Selected.clear();
		m_PathText = FileSystem::ToString(m_Directory);
		Refresh();
		return true;
	}

	std::filesystem::path FileBrowser::GetSelection() const
	{
		if (!m_Selected.empty())
			return m_Directory / FileSystem::ToPath(m_Selected);

		return m_Mode == Mode::Directory ? m_Directory : std::filesystem::path();
	}

	bool FileBrowser::Draw(float height)
	{
		bool chosen = false;
		ImGui::PushID(this);

		const std::filesystem::path parent = m_Directory.parent_path();
		ImGui::BeginDisabled(parent.empty() || parent == m_Directory);
		if (ImGui::Button("Up"))
			SetDirectory(parent);
		ImGui::EndDisabled();

		// A path that is typed is gone to once the user is done with it; one that is no
		// directory leaves the browser where it is.
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-FLT_MIN);
		std::string path = m_PathText;
		ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputText, false);
		if (ImGui::InputText("##Path", &path))
			SetDirectory(FileSystem::ToPath(path));
		ImGui::PopItemFlag();

		std::string entered;
		if (ImGui::BeginChild("##Entries", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
		{
			if (!m_Readable)
				ImGui::TextDisabled("This directory cannot be read.");

			for (size_t i = 0; i < m_Entries.size(); i++)
			{
				const Entry& entry = m_Entries[i];
				const std::string label = entry.IsDirectory ? entry.Name + "/" : entry.Name;
				ImGui::PushID((int)i);
				if (ImGui::Selectable(label.c_str(), entry.Name == m_Selected, ImGuiSelectableFlags_AllowDoubleClick))
				{
					if (!entry.IsDirectory || m_Mode == Mode::Directory)
						m_Selected = entry.Name;

					if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					{
						if (entry.IsDirectory)
							entered = entry.Name;
						else
							chosen = true;
					}
				}
				ImGui::PopID();
			}
		}
		ImGui::EndChild();
		ImGui::PopID();

		if (!entered.empty())
			SetDirectory(m_Directory / FileSystem::ToPath(entered));

		return chosen;
	}

	void FileBrowser::Refresh()
	{
		m_Entries.clear();

		std::error_code error;
		std::filesystem::directory_iterator iterator(m_Directory, std::filesystem::directory_options::skip_permission_denied, error);
		m_Readable = !error;
		for (; !error && iterator != std::filesystem::directory_iterator(); iterator.increment(error))
		{
			const std::filesystem::directory_entry& file = *iterator;
			std::string name = FileSystem::ToString(file.path().filename());
			// Names that start with a dot are hidden, as they are among assets.
			if (name.empty() || name.front() == '.')
				continue;

			std::error_code typeError;
			const bool isDirectory = file.is_directory(typeError);
			if (typeError)
				continue;

			if (!isDirectory)
			{
				if (m_Mode == Mode::Directory)
					continue;

				std::string extension = FileSystem::ToString(file.path().extension());
				std::transform(extension.begin(), extension.end(), extension.begin(), ToLower);
				if (!m_Extensions.empty() && std::find(m_Extensions.begin(), m_Extensions.end(), extension) == m_Extensions.end())
					continue;
			}

			m_Entries.push_back({ std::move(name), isDirectory });
		}

		std::sort(m_Entries.begin(), m_Entries.end(), [](const Entry& a, const Entry& b)
		{
			if (a.IsDirectory != b.IsDirectory)
				return a.IsDirectory;
			return ComesBefore(a.Name, b.Name);
		});
	}

}

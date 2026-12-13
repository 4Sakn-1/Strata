#pragma once

#include "Strata/Asset/AssetSource.h"
#include "Strata/Core/Base.h"
#include "Strata/Physics/PhysicsSettings.h"
#include "Strata/Renderer/Texture.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace Strata {

	/// The settings of a project, as stored in its project file.
	struct ProjectSpecification
	{
		/// Name of the game. Also the title of its window.
		std::string Name = "Untitled";
		/// Directory of the asset files, relative to the directory of the project file. A
		/// project that is open keeps reading the directory it was opened with.
		std::string AssetDirectory = "Assets";
		/// Asset path of the scene the game starts with. Empty until one is chosen.
		std::string StartScene;

		/// Size of the game window in pixels.
		uint32_t WindowWidth = 1280;
		uint32_t WindowHeight = 720;
		bool Resizable = true;
		bool Fullscreen = false;
		bool VSync = true;

		/// Filter of textures whose import settings do not name one. Nearest suits pixel art.
		TextureFilter DefaultTextureFilter = TextureFilter::Linear;

		/// How the physics of the game behaves. The scenes of the game run with these.
		PhysicsSettings Physics;
	};

	/// A game being made, or a game that has been exported: its settings and its assets.
	///
	/// A project under development is a directory with a project file (".stproj") and an
	/// asset directory. An exported game carries the same in an asset pack, which cannot be
	/// changed. At most one project is active at a time; that is the one assets are loaded
	/// from.
	class Project
	{
	public:
		/// Extension of project files, with the dot.
		static constexpr std::string_view FileExtension = ".stproj";
		/// Where an asset pack keeps the settings of the project it was exported from. Asset
		/// directories ignore names that start with a dot, so no asset can be in the way.
		static constexpr std::string_view PackedSettingsPath = ".strata/Project.stproj";
		/// Name of the asset pack of an exported game, which its executable finds next to it.
		static constexpr std::string_view PackFileName = "Game.stpack";
		/// Smallest and largest window size a project may ask for.
		static constexpr uint32_t MinWindowSize = 16;
		static constexpr uint32_t MaxWindowSize = 16384;

		/// Creates a project on disk: "<directory>/<name>.stproj" and an empty asset
		/// directory. Returns null and logs an error when the name cannot be a file name,
		/// such a project exists already or the files cannot be written.
		static Ref<Project> Create(const std::filesystem::path& directory, const std::string& name);

		/// Whether @p name can be the name of a project, and so of the files that are named
		/// after it, such as the executable of the exported game: it has to work as the name
		/// of a file on every platform (see AssetPath::Normalize).
		static bool IsValidName(std::string_view name);

		/// Opens the project described by a project file. Returns null and logs an error
		/// when the file cannot be read, is not a project file this build understands, or
		/// its asset directory does not exist.
		static Ref<Project> Load(const std::filesystem::path& projectFile);

		/// Opens the project inside an asset pack made by exporting a game. Returns null and
		/// logs an error when the pack is damaged or does not contain a project.
		static Ref<Project> LoadPacked(const std::filesystem::path& packFile);

		/// Writes the settings to the project file. Returns false and logs an error when
		/// that fails, and for packed projects, which cannot be changed.
		bool Save() const;

		/// The settings in the form they have in a project file.
		std::string Serialize() const;

		/// The settings. Changes take effect on the next start of the game; SetActive applies
		/// those that affect loaded assets.
		ProjectSpecification& GetSpecification() { return m_Specification; }
		/// The settings, for reading.
		const ProjectSpecification& GetSpecification() const { return m_Specification; }

		/// Whether the project lives in an asset pack.
		bool IsPacked() const { return m_Packed; }
		/// The project file. Empty for packed projects.
		const std::filesystem::path& GetProjectFile() const { return m_ProjectFile; }
		/// The directory the project file or the asset pack is in.
		const std::filesystem::path& GetProjectDirectory() const { return m_ProjectDirectory; }
		/// The directory the asset files are read from. Empty for packed projects.
		const std::filesystem::path& GetAssetDirectory() const { return m_AssetDirectory; }
		/// Where the assets of the project are read from.
		const Ref<AssetSource>& GetAssetSource() const { return m_AssetSource; }

		/// The project assets are loaded from, or null.
		static const Ref<Project>& GetActive() { return s_ActiveProject; }
		/// Makes @p project the one assets are loaded from. Loaded assets are forgotten. Null
		/// closes the active project.
		static void SetActive(const Ref<Project>& project);
	private:
		Project() = default;
		bool Deserialize(std::string_view text, const std::string& name);
		bool OpenAssetDirectory();
	private:
		ProjectSpecification m_Specification;
		std::filesystem::path m_ProjectFile;
		std::filesystem::path m_ProjectDirectory;
		std::filesystem::path m_AssetDirectory;
		Ref<AssetSource> m_AssetSource;
		bool m_Packed = false;
	private:
		static Ref<Project> s_ActiveProject;
	};

}

#pragma once

#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetPath.h"
#include "Strata/Core/Base.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace Strata {

	/// What a component stores to use an asset: usually the path of a file, which is what
	/// gets saved with a scene, and otherwise an asset that code created at run time.
	///
	/// The file is loaded when the asset is first asked for, and again after AssetManager
	/// has forgotten it. A reference to a file that cannot be loaded keeps its path, so that
	/// saving a scene does not lose what it referred to.
	template<typename T>
	class AssetRef
	{
	public:
		AssetRef() = default;
		AssetRef(std::nullptr_t) {}
		/// Refers to the file at an asset path.
		AssetRef(std::string_view path) { SetPath(path); }
		AssetRef(const std::string& path) { SetPath(path); }
		AssetRef(const char* path) { SetPath(path ? path : ""); }
		/// Refers to an asset that is not stored in a file. Nothing is saved for it.
		AssetRef(const Ref<T>& asset) : m_Asset(asset) {}

		/// The asset path of the file, or an empty string.
		const std::string& GetPath() const { return m_Path; }

		/// Refers to the file at an asset path; an empty path refers to nothing. The path is
		/// normalized (see AssetPath::Normalize). An invalid path is kept as it is and
		/// reported when the asset is asked for.
		void SetPath(std::string_view path)
		{
			std::string normalized = AssetPath::Normalize(path);
			m_Path = normalized.empty() ? std::string(path) : std::move(normalized);
			m_Asset = nullptr;
			m_Generation = 0;
		}

		/// Refers to an asset that is not stored in a file, or to nothing when it is null.
		void SetAsset(const Ref<T>& asset)
		{
			m_Path.clear();
			m_Asset = asset;
			m_Generation = 0;
		}

		/// Refers to nothing.
		void Reset() { SetAsset(nullptr); }

		/// Whether the reference names a file or holds an asset. A named file may still fail
		/// to load.
		bool IsSet() const { return !m_Path.empty() || m_Asset != nullptr; }

		/// The asset. Null when the reference is not set, and also, after AssetManager has
		/// logged an error, when the file cannot be loaded.
		const Ref<T>& Get() const
		{
			if (!m_Path.empty())
			{
				const uint64_t generation = AssetManager::GetGeneration();
				if (m_Generation != generation)
				{
					m_Asset = AssetManager::Get<T>(m_Path);
					m_Generation = generation;
				}
			}

			return m_Asset;
		}

		/// References are equal when they name the same file or hold the same asset.
		bool operator==(const AssetRef& other) const
		{
			if (!m_Path.empty() || !other.m_Path.empty())
				return AssetPath::Equals(m_Path, other.m_Path) || m_Path == other.m_Path;

			return m_Asset == other.m_Asset;
		}
	private:
		std::string m_Path;
		mutable Ref<T> m_Asset;
		// Generation of AssetManager the asset was looked up in; 0 before the first lookup.
		mutable uint64_t m_Generation = 0;
	};

}

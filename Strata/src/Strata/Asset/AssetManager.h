#pragma once

#include "Strata/Asset/AssetSource.h"
#include "Strata/Core/Base.h"
#include "Strata/Core/Buffer.h"

#include <functional>
#include <string>
#include <string_view>
#include <typeindex>

namespace Strata {

	/// Loads the assets of a project and keeps them, so that everything that uses a file
	/// shares one asset.
	///
	/// Assets are named by asset paths (see AssetPath) and read from the current AssetSource.
	/// An asset stays loaded until it is reloaded or the cache is cleared. A file that could
	/// not be loaded is not tried again until then either, so every problem is reported once.
	///
	/// Textures, fonts, prefabs and audio clips can be loaded out of the box; RegisterLoader
	/// adds other types.
	/// Everything here belongs to the main thread.
	class AssetManager
	{
	public:
		/// Turns the contents of the file @p path into an asset. Returns null, after logging
		/// an error, when the contents cannot be used.
		template<typename T>
		using Loader = std::function<Ref<T>(const std::string& path, const Buffer& data)>;

		/// Makes Get<T> work for another type, or replaces the loader of a type. Assets that
		/// are already loaded are forgotten.
		template<typename T>
		static void RegisterLoader(Loader<T> loader)
		{
			ST_CORE_VERIFY(loader, "An asset loader cannot be empty");
			if (!loader)
				return;

			RegisterLoader(typeid(T), [loader = std::move(loader)](const std::string& path, const Buffer& data) -> Ref<void>
			{
				return loader(path, data);
			});
		}

		/// Sets where assets are read from: the asset directory or the asset pack of a
		/// project. Null means no project is open. Loaded assets are forgotten.
		static void SetSource(const Ref<AssetSource>& source);
		/// Where assets are read from. Null while no project is open.
		static const Ref<AssetSource>& GetSource();

		/// Whether the asset source has a file at @p path.
		static bool Exists(std::string_view path);

		/// The asset stored at @p path, loaded on first use. Returns null and logs an error
		/// when the file does not exist or cannot be loaded as a @p T. Textures are null
		/// without an error when the application runs without a graphics device.
		template<typename T>
		static Ref<T> Get(std::string_view path)
		{
			return std::static_pointer_cast<T>(Get(typeid(T), path));
		}

		/// Forgets what was loaded from @p path, or from the file whose import settings
		/// @p path names. The file is read again on its next use. For a file whose contents
		/// changed; added and removed files take Refresh.
		static void Reload(std::string_view path);
		/// Looks at the asset source again and forgets every loaded asset.
		static void Refresh();
		/// Forgets every loaded asset.
		static void Clear();

		/// A number that grows whenever loaded assets are forgotten. Whoever holds on to an
		/// asset compares it to notice that the asset may have been replaced; see AssetRef.
		static uint64_t GetGeneration();
		/// Number of assets that are loaded right now.
		static size_t GetLoadedCount();

		/// Forgets the asset source and every loaded asset. The application calls it before
		/// the renderer goes away.
		static void Shutdown();
	private:
		static void RegisterLoader(std::type_index type, std::function<Ref<void>(const std::string&, const Buffer&)> loader);
		static Ref<void> Get(std::type_index type, std::string_view path);
	};

}

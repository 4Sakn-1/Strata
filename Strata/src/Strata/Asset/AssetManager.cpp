#include "stpch.h"
#include "Strata/Asset/AssetManager.h"

#include "Strata/Asset/AssetMetadata.h"
#include "Strata/Asset/AssetPath.h"
#include "Strata/Asset/TextureImporter.h"
#include "Strata/Audio/AudioClip.h"
#include "Strata/Renderer/Font.h"
#include "Strata/Scene/Prefab.h"

#include <map>

namespace Strata {

	namespace {

		using AnyLoader = std::function<Ref<void>(const std::string&, const Buffer&)>;
		// Type of the asset and key of its path (see AssetPath::ToKey).
		using AssetKey = std::pair<std::type_index, std::string>;

		struct AssetManagerData
		{
			Ref<AssetSource> Source;
			std::unordered_map<std::type_index, AnyLoader> Loaders;
			// Null marks a file that could not be loaded, so that it is reported only once.
			std::map<AssetKey, Ref<void>> Assets;
			// The assets whose loaders are running, outermost first.
			std::vector<AssetKey> Loading;
			uint64_t Generation = 1;
		};

		Scope<AssetManagerData> s_Data;

		AssetManagerData& GetData()
		{
			if (!s_Data)
			{
				s_Data = CreateScope<AssetManagerData>();

				AssetManager::RegisterLoader<Texture2D>(&TextureImporter::Import);
				AssetManager::RegisterLoader<Font>([](const std::string& path, const Buffer& data)
				{
					return Font::Create(data.AsSpan(), path);
				});
				AssetManager::RegisterLoader<Prefab>([](const std::string& path, const Buffer& data)
				{
					return Prefab::Deserialize(data.AsStringView(), path);
				});
				AssetManager::RegisterLoader<AudioClip>([](const std::string& path, const Buffer& data)
				{
					return AudioClip::Create(data.AsSpan(), path);
				});
			}

			return *s_Data;
		}

		void ForgetAssets(AssetManagerData& data)
		{
			data.Assets.clear();
			data.Generation++;
		}

		// Marks an asset as being loaded for as long as its loader runs, also when the loader
		// is left by an exception.
		class LoadingScope
		{
		public:
			LoadingScope(std::vector<AssetKey>& loading, const AssetKey& key)
				: m_Loading(loading)
			{
				m_Loading.push_back(key);
			}

			~LoadingScope()
			{
				m_Loading.pop_back();
			}

			LoadingScope(const LoadingScope&) = delete;
			LoadingScope& operator=(const LoadingScope&) = delete;
		private:
			std::vector<AssetKey>& m_Loading;
		};

	}

	void AssetManager::SetSource(const Ref<AssetSource>& source)
	{
		AssetManagerData& data = GetData();
		data.Source = source;
		ForgetAssets(data);
	}

	const Ref<AssetSource>& AssetManager::GetSource()
	{
		return GetData().Source;
	}

	bool AssetManager::Exists(std::string_view path)
	{
		const AssetManagerData& data = GetData();
		return data.Source && data.Source->Exists(path);
	}

	void AssetManager::Reload(std::string_view path)
	{
		AssetManagerData& data = GetData();

		// Changed import settings change the asset they belong to.
		const std::string key = AssetPath::ToKey(path);
		const std::string describedKey = AssetPath::ToKey(AssetMetadata::GetAssetPath(path));

		std::erase_if(data.Assets, [&](const auto& entry)
		{
			return entry.first.second == key || entry.first.second == describedKey;
		});
		data.Generation++;
	}

	void AssetManager::Refresh()
	{
		AssetManagerData& data = GetData();
		if (data.Source)
			data.Source->Refresh();

		ForgetAssets(data);
	}

	void AssetManager::Clear()
	{
		ForgetAssets(GetData());
	}

	uint64_t AssetManager::GetGeneration()
	{
		return GetData().Generation;
	}

	size_t AssetManager::GetLoadedCount()
	{
		const AssetManagerData& data = GetData();
		return (size_t)std::count_if(data.Assets.begin(), data.Assets.end(), [](const auto& entry) { return entry.second != nullptr; });
	}

	void AssetManager::Shutdown()
	{
		if (!s_Data)
			return;

		s_Data->Source = nullptr;
		ForgetAssets(*s_Data);
	}

	void AssetManager::RegisterLoader(std::type_index type, std::function<Ref<void>(const std::string&, const Buffer&)> loader)
	{
		AssetManagerData& data = GetData();
		data.Loaders[type] = std::move(loader);
		ForgetAssets(data);
	}

	Ref<void> AssetManager::Get(std::type_index type, std::string_view path)
	{
		ST_PROFILE_FUNCTION();

		AssetManagerData& data = GetData();

		const auto registered = data.Loaders.find(type);
		ST_CORE_VERIFY(registered != data.Loaders.end(), "No loader is registered for assets of type '{0}'", type.name());
		if (registered == data.Loaders.end())
			return nullptr;

		// A path that cannot be an asset path is remembered like a file that cannot be
		// loaded. ':' is not allowed in asset paths, so its key cannot be that of a file.
		const std::string pathKey = AssetPath::ToKey(path);
		const bool validPath = !pathKey.empty();
		const AssetKey key(type, validPath ? pathKey : ":" + std::string(path));

		if (const auto loaded = data.Assets.find(key); loaded != data.Assets.end())
			return loaded->second;

		if (std::find(data.Loading.begin(), data.Loading.end(), key) != data.Loading.end())
		{
			ST_CORE_ERROR("Cannot load '{0}' while it is being loaded: the asset refers to itself", path);
			return nullptr;
		}

		const uint64_t generation = data.Generation;

		Ref<void> asset;
		if (!validPath)
		{
			ST_CORE_ERROR("Cannot load '{0}': it is not a valid asset path", path);
		}
		else if (!data.Source)
		{
			ST_CORE_ERROR("Cannot load '{0}': no project is open", path);
		}
		else if (const std::optional<Buffer> contents = data.Source->Read(path))
		{
			// A loader may load other assets and register loaders, which moves the entries of
			// the table: it runs from a copy, and nothing found above is used afterwards.
			const AnyLoader load = registered->second;
			const std::string canonicalPath = data.Source->GetCanonicalPath(path);

			const LoadingScope loading(data.Loading, key);
			asset = load(canonicalPath, *contents);
		}

		// Whatever forgot the loaded assets in the meantime meant this one as well.
		if (data.Generation == generation)
			data.Assets[key] = asset;

		return asset;
	}

}

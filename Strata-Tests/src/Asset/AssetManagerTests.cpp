#include "GraphicsTestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetMetadata.h>
#include <Strata/Asset/AssetPack.h>
#include <Strata/Asset/AssetRef.h>
#include <Strata/Core/EmbeddedResources.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Renderer/Font.h>
#include <Strata/Renderer/Renderer.h>

#include <catch2/catch_test_macros.hpp>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// An asset type that needs no graphics device: the text of a file.
	struct TextAsset
	{
		std::string Path;
		std::string Text;
	};

	// A second type that can be loaded from the same files.
	struct SizeAsset
	{
		uint64_t Size = 0;
	};

	// A list of other assets, one path per line.
	struct ListAsset
	{
		std::vector<Ref<TextAsset>> Items;
	};

	// An asset that names the next one: the file holds its path, or nothing at the end.
	struct ChainAsset
	{
		Ref<ChainAsset> Next;
	};

	// An asset whose loader fails a check, which throws in tests.
	struct StrictAsset
	{
	};

	struct UnknownAsset
	{
	};

	int s_TextLoadCount = 0;

	// Points AssetManager at a fresh asset directory and takes it away again afterwards.
	class AssetFixture
	{
	public:
		explicit AssetFixture(const std::string& name)
			: m_Directory(CreateCleanDirectory(name))
		{
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Notes" / "A.txt", "alpha"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Notes" / "B.txt", "beta"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Broken.txt", "broken"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "List.txt", "Notes/A.txt\nNotes/B.txt"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Chain" / "First.txt", "Chain/Last.txt"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Chain" / "Last.txt", ""));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Chain" / "Loop.txt", "chain/LOOP.txt"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Chain" / "Ping.txt", "Chain/Pong.txt"));
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Chain" / "Pong.txt", "Chain/Ping.txt"));

			s_TextLoadCount = 0;

			AssetManager::RegisterLoader<TextAsset>([](const std::string& path, const Buffer& data) -> Ref<TextAsset>
			{
				s_TextLoadCount++;

				if (data.AsStringView() == "broken")
				{
					ST_CORE_ERROR("Could not load the text '{0}': it is broken", path);
					return nullptr;
				}

				Ref<TextAsset> asset = CreateRef<TextAsset>();
				asset->Path = path;
				asset->Text = std::string(data.AsStringView());
				return asset;
			});

			AssetManager::RegisterLoader<SizeAsset>([](const std::string&, const Buffer& data)
			{
				Ref<SizeAsset> asset = CreateRef<SizeAsset>();
				asset->Size = data.Size();
				return asset;
			});

			AssetManager::RegisterLoader<ListAsset>([](const std::string&, const Buffer& data)
			{
				Ref<ListAsset> list = CreateRef<ListAsset>();

				const std::string_view text = data.AsStringView();
				size_t start = 0;
				while (start < text.size())
				{
					size_t end = text.find('\n', start);
					if (end == std::string_view::npos)
						end = text.size();

					list->Items.push_back(AssetManager::Get<TextAsset>(text.substr(start, end - start)));
					start = end + 1;
				}

				return list;
			});

			AssetManager::RegisterLoader<ChainAsset>([](const std::string&, const Buffer& data)
			{
				Ref<ChainAsset> chain = CreateRef<ChainAsset>();
				if (data.Size() > 0)
					chain->Next = AssetManager::Get<ChainAsset>(data.AsStringView());

				return chain;
			});

			AssetManager::RegisterLoader<StrictAsset>([](const std::string& path, const Buffer&) -> Ref<StrictAsset>
			{
				ST_VERIFY(false, "'{0}' does not pass the check", path);
				return nullptr;
			});

			m_Source = AssetSource::OpenDirectory(m_Directory);
			REQUIRE(m_Source);
			AssetManager::SetSource(m_Source);
		}

		~AssetFixture()
		{
			AssetManager::Shutdown();
		}

		const std::filesystem::path& GetDirectory() const { return m_Directory; }
	private:
		std::filesystem::path m_Directory;
		Ref<AssetSource> m_Source;
	};

}

TEST_CASE("AssetManager loads a file once and shares the asset", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Share");
	const ScopedErrorCounter errors;

	CHECK(AssetManager::GetLoadedCount() == 0);
	CHECK(AssetManager::Exists("Notes/A.txt"));
	CHECK(AssetManager::Exists("notes\\a.TXT"));
	CHECK_FALSE(AssetManager::Exists("Notes/Missing.txt"));
	CHECK(s_TextLoadCount == 0);

	const Ref<TextAsset> first = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(first);
	CHECK(first->Text == "alpha");
	CHECK(s_TextLoadCount == 1);
	CHECK(AssetManager::GetLoadedCount() == 1);

	// However the path is spelled, it is the same asset.
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == first);
	CHECK(AssetManager::Get<TextAsset>("notes\\A.TXT") == first);
	CHECK(AssetManager::Get<TextAsset>("./Notes/../Notes/A.txt") == first);
	CHECK(s_TextLoadCount == 1);

	// Loaders are told how the source spells the path.
	const Ref<TextAsset> second = AssetManager::Get<TextAsset>("NOTES/b.txt");
	REQUIRE(second);
	CHECK(second->Path == "Notes/B.txt");
	CHECK(second != first);
	CHECK(AssetManager::GetLoadedCount() == 2);

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager keeps the types loaded from one file apart", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Types");
	const ScopedErrorCounter errors;

	const Ref<TextAsset> text = AssetManager::Get<TextAsset>("Notes/A.txt");
	const Ref<SizeAsset> size = AssetManager::Get<SizeAsset>("Notes/A.txt");
	REQUIRE(text);
	REQUIRE(size);
	CHECK(text->Text == "alpha");
	CHECK(size->Size == 5);
	CHECK(AssetManager::GetLoadedCount() == 2);

	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == text);
	CHECK(AssetManager::Get<SizeAsset>("Notes/A.txt") == size);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager reports a file it cannot load once", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Failures");
	const ScopedErrorCounter errors;

	SECTION("a missing file")
	{
		CHECK(AssetManager::Get<TextAsset>("Notes/Missing.txt") == nullptr);
		CHECK(errors.GetErrorCount() == 1);

		CHECK(AssetManager::Get<TextAsset>("Notes/Missing.txt") == nullptr);
		CHECK(AssetManager::Get<TextAsset>("notes/MISSING.txt") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
		CHECK(s_TextLoadCount == 0);
	}

	SECTION("a file the loader refuses")
	{
		CHECK(AssetManager::Get<TextAsset>("Broken.txt") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
		CHECK(s_TextLoadCount == 1);

		CHECK(AssetManager::Get<TextAsset>("Broken.txt") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
		CHECK(s_TextLoadCount == 1);

		// Another type can still make something of the file.
		CHECK(AssetManager::Get<SizeAsset>("Broken.txt") != nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a path that is not an asset path")
	{
		CHECK(AssetManager::Get<TextAsset>("../AssetManager-Failures/Notes/A.txt") == nullptr);
		CHECK(AssetManager::Get<TextAsset>("") == nullptr);
		CHECK(AssetManager::Get<TextAsset>("/Notes/A.txt") == nullptr);
		CHECK(errors.GetErrorCount() == 3);

		// Asking again does not fill the log.
		CHECK(AssetManager::Get<TextAsset>("") == nullptr);
		CHECK(AssetManager::Get<TextAsset>("/Notes/A.txt") == nullptr);
		CHECK(errors.GetErrorCount() == 3);
		CHECK(s_TextLoadCount == 0);
	}

	SECTION("a directory")
	{
		CHECK(AssetManager::Get<TextAsset>("Notes") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	CHECK(AssetManager::GetLoadedCount() <= 1);
}

TEST_CASE("AssetManager needs an asset source", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-NoSource");
	const Ref<TextAsset> loaded = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(loaded);

	const uint64_t generation = AssetManager::GetGeneration();
	AssetManager::SetSource(nullptr);
	CHECK(AssetManager::GetSource() == nullptr);
	CHECK(AssetManager::GetGeneration() > generation);
	CHECK(AssetManager::GetLoadedCount() == 0);
	CHECK_FALSE(AssetManager::Exists("Notes/A.txt"));

	const ScopedErrorCounter errors;
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == nullptr);
	CHECK(errors.GetErrorCount() == 1);
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == nullptr);
	CHECK(errors.GetErrorCount() == 1);

	// Nothing to look at again, but nothing to trip over either.
	AssetManager::Refresh();
	AssetManager::Reload("Notes/A.txt");
	CHECK(errors.GetErrorCount() == 1);

	// What was loaded before stays usable for whoever holds it.
	CHECK(loaded->Text == "alpha");
}

TEST_CASE("AssetManager reads a changed file again after a reload", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Reload");
	const ScopedErrorCounter errors;

	const Ref<TextAsset> before = AssetManager::Get<TextAsset>("Notes/A.txt");
	const Ref<TextAsset> other = AssetManager::Get<TextAsset>("Notes/B.txt");
	REQUIRE(before);
	REQUIRE(other);

	REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt", "changed"));

	// Nothing happens by itself.
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == before);

	const uint64_t generation = AssetManager::GetGeneration();

	SECTION("by the path of the file")
	{
		AssetManager::Reload("notes\\a.txt");
	}

	SECTION("by the path of its import settings")
	{
		AssetManager::Reload("Notes/A.txt.meta");
	}

	CHECK(AssetManager::GetGeneration() > generation);

	const Ref<TextAsset> after = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(after);
	CHECK(after != before);
	CHECK(after->Text == "changed");

	// The old asset is still what it was for whoever holds it, and other files were left alone.
	CHECK(before->Text == "alpha");
	CHECK(AssetManager::Get<TextAsset>("Notes/B.txt") == other);
	CHECK(s_TextLoadCount == 3);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager tries a failed file again after a reload", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Retry");
	const ScopedErrorCounter errors;

	CHECK(AssetManager::Get<TextAsset>("Broken.txt") == nullptr);
	CHECK(errors.GetErrorCount() == 1);

	REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Broken.txt", "fixed"));
	AssetManager::Reload("Broken.txt");

	const Ref<TextAsset> fixed = AssetManager::Get<TextAsset>("Broken.txt");
	REQUIRE(fixed);
	CHECK(fixed->Text == "fixed");
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("AssetManager finds added and removed files after a refresh", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Refresh");
	const ScopedErrorCounter errors;

	const Ref<TextAsset> before = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(before);

	REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "New.txt", "new"));
	REQUIRE(FileSystem::Remove(fixture.GetDirectory() / "Notes" / "B.txt"));
	CHECK_FALSE(AssetManager::Exists("Notes/New.txt"));
	CHECK(AssetManager::Exists("Notes/B.txt"));

	const uint64_t generation = AssetManager::GetGeneration();
	AssetManager::Refresh();
	CHECK(AssetManager::GetGeneration() > generation);
	CHECK(AssetManager::GetLoadedCount() == 0);

	CHECK(AssetManager::Exists("Notes/New.txt"));
	CHECK_FALSE(AssetManager::Exists("Notes/B.txt"));

	const Ref<TextAsset> added = AssetManager::Get<TextAsset>("Notes/New.txt");
	REQUIRE(added);
	CHECK(added->Text == "new");
	CHECK(errors.GetErrorCount() == 0);

	CHECK(AssetManager::Get<TextAsset>("Notes/B.txt") == nullptr);
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("AssetManager forgets assets when asked to", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Clear");
	const ScopedErrorCounter errors;

	const Ref<TextAsset> before = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(before);
	const uint64_t generation = AssetManager::GetGeneration();

	SECTION("Clear")
	{
		AssetManager::Clear();
	}

	SECTION("a new loader for the type")
	{
		AssetManager::RegisterLoader<TextAsset>([](const std::string&, const Buffer&)
		{
			s_TextLoadCount++;
			Ref<TextAsset> asset = CreateRef<TextAsset>();
			asset->Text = "replaced";
			return asset;
		});
	}

	SECTION("setting the source again")
	{
		AssetManager::SetSource(AssetManager::GetSource());
	}

	CHECK(AssetManager::GetGeneration() > generation);
	CHECK(AssetManager::GetLoadedCount() == 0);

	const Ref<TextAsset> after = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(after);
	CHECK(after != before);
	CHECK(s_TextLoadCount == 2);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager lets a loader load other assets", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Nested");
	const ScopedErrorCounter errors;

	const Ref<ListAsset> list = AssetManager::Get<ListAsset>("List.txt");
	REQUIRE(list);
	REQUIRE(list->Items.size() == 2);
	REQUIRE(list->Items[0]);
	REQUIRE(list->Items[1]);
	CHECK(list->Items[0]->Text == "alpha");
	CHECK(list->Items[1]->Text == "beta");

	// The assets it loaded are the shared ones.
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == list->Items[0]);
	CHECK(AssetManager::Get<ListAsset>("List.txt") == list);
	CHECK(AssetManager::GetLoadedCount() == 3);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager stops assets from loading themselves", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Cycles");
	const ScopedErrorCounter errors;

	SECTION("a chain that ends is fine")
	{
		const Ref<ChainAsset> first = AssetManager::Get<ChainAsset>("Chain/First.txt");
		REQUIRE(first);
		REQUIRE(first->Next);
		CHECK(first->Next->Next == nullptr);
		CHECK(first->Next == AssetManager::Get<ChainAsset>("Chain/Last.txt"));
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("an asset that names itself")
	{
		const Ref<ChainAsset> loop = AssetManager::Get<ChainAsset>("Chain/Loop.txt");
		REQUIRE(loop);
		CHECK(loop->Next == nullptr);
		CHECK(errors.GetErrorCount() == 1);

		// What came of it is kept like any other asset.
		CHECK(AssetManager::Get<ChainAsset>("Chain/Loop.txt") == loop);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("two assets that name each other")
	{
		const Ref<ChainAsset> ping = AssetManager::Get<ChainAsset>("Chain/Ping.txt");
		REQUIRE(ping);
		REQUIRE(ping->Next);
		CHECK(ping->Next->Next == nullptr);
		CHECK(errors.GetErrorCount() == 1);

		CHECK(AssetManager::Get<ChainAsset>("Chain/Pong.txt") == ping->Next);
		CHECK(AssetManager::Get<ChainAsset>("Chain/Ping.txt") == ping);
		CHECK(errors.GetErrorCount() == 1);
	}

	// Another type loaded from the same file is another asset: no cycle.
	CHECK(AssetManager::Get<TextAsset>("Chain/Loop.txt") != nullptr);
}

TEST_CASE("AssetManager recovers from a loader that fails a check", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Strict");

	CHECK_THROWS_AS(AssetManager::Get<StrictAsset>("Notes/A.txt"), AssertionException);

	// Nothing of the attempt is left: the file is not taken for one that is still being
	// loaded, and the next attempt runs the loader again.
	CHECK_THROWS_AS(AssetManager::Get<StrictAsset>("Notes/A.txt"), AssertionException);
	CHECK(AssetManager::GetLoadedCount() == 0);

	const Ref<TextAsset> text = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(text);
	CHECK(text->Text == "alpha");
}

TEST_CASE("AssetManager does not keep what was loaded while assets were forgotten", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Forgotten");
	const ScopedErrorCounter errors;

	// A loader that forgets every asset, as changing an import default would.
	AssetManager::RegisterLoader<SizeAsset>([](const std::string&, const Buffer& data)
	{
		AssetManager::Clear();

		Ref<SizeAsset> asset = CreateRef<SizeAsset>();
		asset->Size = data.Size();
		return asset;
	});

	const Ref<SizeAsset> first = AssetManager::Get<SizeAsset>("Notes/A.txt");
	REQUIRE(first);
	CHECK(first->Size == 5);
	CHECK(AssetManager::GetLoadedCount() == 0);

	const Ref<SizeAsset> second = AssetManager::Get<SizeAsset>("Notes/A.txt");
	REQUIRE(second);
	CHECK(second != first);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager reloads a file whose name looks like import settings", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-MetaNames");
	const ScopedErrorCounter errors;

	REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt.meta", "settings"));
	AssetManager::Refresh();

	const Ref<TextAsset> settings = AssetManager::Get<TextAsset>("Notes/A.txt.meta");
	const Ref<TextAsset> asset = AssetManager::Get<TextAsset>("Notes/A.txt");
	REQUIRE(settings);
	REQUIRE(asset);

	// Both the file itself and the asset it describes are read again.
	AssetManager::Reload("Notes/A.txt.meta");
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt.meta") != settings);
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") != asset);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager refuses types it has no loader for", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Unknown");

	CHECK_THROWS_AS(AssetManager::Get<UnknownAsset>("Notes/A.txt"), AssertionException);
	CHECK_THROWS_AS(AssetManager::RegisterLoader<UnknownAsset>(nullptr), AssertionException);
}

TEST_CASE("AssetManager reads asset packs like directories", "[asset][assetmanager]")
{
	const AssetFixture fixture("AssetManager-Pack");
	const ScopedErrorCounter errors;

	// The fixture's directory, packed.
	const Ref<AssetSource> directory = AssetManager::GetSource();
	AssetPackWriter writer;
	for (const std::string& path : directory->List())
		REQUIRE(writer.AddFile(path, fixture.GetDirectory() / FileSystem::ToPath(path)));

	const std::filesystem::path packFile = CreateCleanDirectory("AssetManager-Pack-Output") / "Game.stpak";
	REQUIRE(writer.Write(packFile));

	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);
	AssetManager::SetSource(pack);

	const Ref<TextAsset> text = AssetManager::Get<TextAsset>("notes/a.txt");
	REQUIRE(text);
	CHECK(text->Text == "alpha");
	CHECK(text->Path == "Notes/A.txt");

	const Ref<ListAsset> list = AssetManager::Get<ListAsset>("List.txt");
	REQUIRE(list);
	CHECK(list->Items.size() == 2);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetManager loads fonts from the font files of a project", "[asset][assetmanager][font]")
{
	const AssetFixture fixture("AssetManager-Fonts");
	REQUIRE(FileSystem::WriteFileBinary(fixture.GetDirectory() / "Fonts" / "Roboto.ttf", EmbeddedResources::Get("Fonts/Roboto-Medium.ttf")));
	REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Fonts" / "Broken.ttf", "this is not a font"));
	AssetManager::Refresh();

	const ScopedErrorCounter errors;

	SECTION("without a graphics device, for measuring text")
	{
		REQUIRE_FALSE(Renderer::IsInitialized());

		const Ref<Font> font = AssetManager::Get<Font>("fonts/roboto.ttf");
		REQUIRE(font);
		CHECK(font->GetName() == "Fonts/Roboto.ttf");
		CHECK(font->GetAtlasTexture() == nullptr);
		CHECK(font->HasGlyph(U'A'));
		CHECK(font->MeasureString("Strata").x > 1.0f);
		CHECK(AssetManager::Get<Font>("Fonts/Roboto.ttf") == font);
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("with a graphics device, for drawing it")
	{
		GraphicsFixture graphics;

		const Ref<Font> font = AssetManager::Get<Font>("Fonts/Roboto.ttf");
		REQUIRE(font);
		CHECK(font->GetAtlasTexture() != nullptr);
		CHECK(AssetRef<Font>("Fonts/Roboto.ttf").Get() == font);
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a file that is not a font")
	{
		CHECK(AssetManager::Get<Font>("Fonts/Broken.ttf") == nullptr);
		CHECK(AssetManager::Get<Font>("Fonts/Broken.ttf") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("AssetRef loads its file when the asset is asked for", "[asset][assetref]")
{
	const AssetFixture fixture("AssetRef-Lazy");
	const ScopedErrorCounter errors;

	AssetRef<TextAsset> reference("Notes\\A.txt");
	CHECK(reference.IsSet());
	CHECK(reference.GetPath() == "Notes/A.txt");
	CHECK(s_TextLoadCount == 0);

	const Ref<TextAsset> asset = reference.Get();
	REQUIRE(asset);
	CHECK(asset->Text == "alpha");
	CHECK(s_TextLoadCount == 1);

	// The same asset everybody else gets, and no further loading.
	CHECK(reference.Get() == asset);
	CHECK(AssetManager::Get<TextAsset>("Notes/A.txt") == asset);
	CHECK(s_TextLoadCount == 1);

	SECTION("a copy refers to the same file")
	{
		const AssetRef<TextAsset> copy = reference;
		CHECK(copy.GetPath() == "Notes/A.txt");
		CHECK(copy.Get() == asset);
		CHECK(copy == reference);
	}

	SECTION("a reloaded file is picked up")
	{
		REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt", "changed"));
		AssetManager::Reload("Notes/A.txt");

		const Ref<TextAsset> reloaded = reference.Get();
		REQUIRE(reloaded);
		CHECK(reloaded != asset);
		CHECK(reloaded->Text == "changed");
	}

	SECTION("another path replaces the asset")
	{
		reference.SetPath("Notes/B.txt");
		REQUIRE(reference.Get());
		CHECK(reference.Get()->Text == "beta");
	}

	SECTION("resetting it lets go of the asset")
	{
		reference.Reset();
		CHECK_FALSE(reference.IsSet());
		CHECK(reference.GetPath().empty());
		CHECK(reference.Get() == nullptr);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetRef keeps the path of a file that cannot be loaded", "[asset][assetref]")
{
	const AssetFixture fixture("AssetRef-Missing");
	const ScopedErrorCounter errors;

	SECTION("a missing file")
	{
		const AssetRef<TextAsset> reference("Notes/Missing.txt");
		CHECK(reference.IsSet());
		CHECK(reference.Get() == nullptr);
		CHECK(reference.Get() == nullptr);
		CHECK(errors.GetErrorCount() == 1);
		CHECK(reference.GetPath() == "Notes/Missing.txt");

		// Once the file is there, the reference finds it.
		REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "Missing.txt", "found"));
		AssetManager::Refresh();
		REQUIRE(reference.Get());
		CHECK(reference.Get()->Text == "found");
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("an invalid path")
	{
		const AssetRef<TextAsset> reference("..\\Outside.txt");
		CHECK(reference.IsSet());
		CHECK(reference.GetPath() == "..\\Outside.txt");

		// Reported when the asset is asked for, and not again until assets are reloaded.
		CHECK(reference.Get() == nullptr);
		CHECK(reference.Get() == nullptr);
		CHECK(errors.GetErrorCount() == 1);

		AssetManager::Clear();
		CHECK(reference.Get() == nullptr);
		CHECK(errors.GetErrorCount() == 2);
	}
}

TEST_CASE("AssetRef holds assets that are not files", "[asset][assetref]")
{
	const AssetFixture fixture("AssetRef-Runtime");
	const ScopedErrorCounter errors;

	const Ref<TextAsset> made = CreateRef<TextAsset>();
	made->Text = "made in code";

	AssetRef<TextAsset> reference = made;
	CHECK(reference.IsSet());
	CHECK(reference.GetPath().empty());
	CHECK(reference.Get() == made);

	// Forgetting loaded assets does not concern it.
	AssetManager::Clear();
	CHECK(reference.Get() == made);

	// A path takes its place, and the other way round.
	reference.SetPath("Notes/A.txt");
	REQUIRE(reference.Get());
	CHECK(reference.Get()->Text == "alpha");

	reference.SetAsset(made);
	CHECK(reference.GetPath().empty());
	CHECK(reference.Get() == made);

	reference = nullptr;
	CHECK_FALSE(reference.IsSet());
	CHECK(reference.Get() == nullptr);

	CHECK(s_TextLoadCount == 1);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("AssetRef can be empty and compared", "[asset][assetref]")
{
	const AssetFixture fixture("AssetRef-Compare");
	const ScopedErrorCounter errors;

	const AssetRef<TextAsset> empty;
	CHECK_FALSE(empty.IsSet());
	CHECK(empty.GetPath().empty());
	CHECK(empty.Get() == nullptr);
	CHECK(empty == AssetRef<TextAsset>());
	CHECK(empty == AssetRef<TextAsset>(""));
	CHECK(empty == AssetRef<TextAsset>(nullptr));
	CHECK(empty == AssetRef<TextAsset>((const char*)nullptr));
	CHECK(empty == AssetRef<TextAsset>(std::string_view()));

	const AssetRef<TextAsset> a("Notes/A.txt");
	CHECK(a == AssetRef<TextAsset>(std::string("notes\\A.TXT")));
	CHECK(a == AssetRef<TextAsset>(std::string_view("NOTES/a.txt")));
	CHECK_FALSE(a == AssetRef<TextAsset>("Notes/B.txt"));
	CHECK_FALSE(a == empty);

	// Whether the file has been loaded makes no difference.
	AssetRef<TextAsset> loaded("Notes/A.txt");
	REQUIRE(loaded.Get());
	CHECK(loaded == a);

	const Ref<TextAsset> first = CreateRef<TextAsset>();
	const Ref<TextAsset> second = CreateRef<TextAsset>();
	CHECK(AssetRef<TextAsset>(first) == AssetRef<TextAsset>(first));
	CHECK_FALSE(AssetRef<TextAsset>(first) == AssetRef<TextAsset>(second));
	CHECK_FALSE(AssetRef<TextAsset>(first) == a);
	CHECK_FALSE(AssetRef<TextAsset>(first) == empty);

	// Invalid paths equal only themselves.
	CHECK(AssetRef<TextAsset>("../x") == AssetRef<TextAsset>("../x"));
	CHECK_FALSE(AssetRef<TextAsset>("../x") == AssetRef<TextAsset>("../y"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Import settings are named after their asset", "[asset][assetmetadata]")
{
	CHECK(AssetMetadata::GetPath("Textures/Player.png") == "Textures/Player.png.meta");

	CHECK(AssetMetadata::IsMetadataPath("Textures/Player.png.meta"));
	CHECK(AssetMetadata::IsMetadataPath("Textures/Player.png.META"));
	CHECK_FALSE(AssetMetadata::IsMetadataPath("Textures/Player.png"));
	CHECK_FALSE(AssetMetadata::IsMetadataPath("Textures/meta"));
	CHECK_FALSE(AssetMetadata::IsMetadataPath(".meta"));
	CHECK_FALSE(AssetMetadata::IsMetadataPath("Textures/.meta"));
	CHECK_FALSE(AssetMetadata::IsMetadataPath(""));

	CHECK(AssetMetadata::GetAssetPath("Textures/Player.png.meta") == "Textures/Player.png");
	CHECK(AssetMetadata::GetAssetPath("Textures/Player.png") == "Textures/Player.png");
}

TEST_CASE("Import settings are read from the file next to the asset", "[asset][assetmetadata]")
{
	const AssetFixture fixture("AssetMetadata-Read");
	const ScopedErrorCounter errors;

	SECTION("an asset without import settings has none")
	{
		const Json settings = AssetMetadata::Read("Notes/A.txt");
		CHECK(settings.is_object());
		CHECK(settings.empty());
		CHECK(AssetMetadata::Read("Notes/Missing.txt").empty());
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("valid settings")
	{
		REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt.meta", R"({ "Version": 1, "Filter": "Nearest" })"));
		AssetManager::Refresh();

		const Json settings = AssetMetadata::Read("notes/a.txt");
		CHECK(JsonUtils::GetString(settings, "Filter") == "Nearest");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("settings that are not JSON")
	{
		REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt.meta", "{ \"Filter\": "));
		AssetManager::Refresh();

		const Json settings = AssetMetadata::Read("Notes/A.txt");
		CHECK(settings.is_object());
		CHECK(settings.empty());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("settings that are not an object")
	{
		REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt.meta", "[1, 2, 3]"));
		AssetManager::Refresh();

		const Json settings = AssetMetadata::Read("Notes/A.txt");
		CHECK(settings.is_object());
		CHECK(settings.empty());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("settings of a version that this build does not know")
	{
		const ScopedWarningCounter warnings;
		for (const char* text : { R"({ "Version": 2, "Filter": "Nearest" })", R"({ "Version": 0, "Filter": "Nearest" })" })
		{
			REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt.meta", text));
			AssetManager::Refresh();
			CHECK(AssetMetadata::Read("Notes/A.txt").empty());
		}
		CHECK(errors.GetErrorCount() == 2);

		// A version that is no number is the newest, after a word.
		REQUIRE(FileSystem::WriteFileText(fixture.GetDirectory() / "Notes" / "A.txt.meta", R"({ "Version": "one", "Filter": "Nearest" })"));
		AssetManager::Refresh();
		CHECK(JsonUtils::GetString(AssetMetadata::Read("Notes/A.txt"), "Filter") == "Nearest");
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(errors.GetErrorCount() == 2);
	}

	SECTION("no asset source")
	{
		AssetManager::SetSource(nullptr);
		CHECK(AssetMetadata::Read("Notes/A.txt").empty());
		CHECK(errors.GetErrorCount() == 0);
	}
}

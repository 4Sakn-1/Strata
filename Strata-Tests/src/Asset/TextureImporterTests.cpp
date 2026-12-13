#include "GraphicsTestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPack.h>
#include <Strata/Asset/AssetRef.h>
#include <Strata/Asset/TextureImporter.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>

#include <catch2/catch_test_macros.hpp>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// Writes a PNG file of one color.
	void WriteImage(const std::filesystem::path& file, const glm::u8vec4& color, uint32_t width = 2, uint32_t height = 2)
	{
		Image image(width, height);
		image.Fill(color);
		REQUIRE(image.SavePNG(file));
	}

	// An asset directory with two images that AssetManager reads from: an opaque red one and
	// a half-transparent red one.
	class TextureAssets
	{
	public:
		explicit TextureAssets(const std::string& name)
			: m_Directory(CreateCleanDirectory(name))
		{
			WriteImage(m_Directory / "Textures" / "Red.png", { 255, 0, 0, 255 });
			WriteImage(m_Directory / "Textures" / "Glass.png", { 255, 0, 0, 128 });

			const Ref<AssetSource> source = AssetSource::OpenDirectory(m_Directory);
			REQUIRE(source);
			AssetManager::SetSource(source);
		}

		~TextureAssets()
		{
			TextureImporter::SetDefaultFilter(TextureFilter::Linear);
			AssetManager::Shutdown();
		}

		TextureAssets(const TextureAssets&) = delete;
		TextureAssets& operator=(const TextureAssets&) = delete;

		const std::filesystem::path& GetDirectory() const { return m_Directory; }

		/// Writes import settings for one of the images and makes AssetManager notice them.
		void WriteSettings(const std::string& imageName, std::string_view settings) const
		{
			REQUIRE(FileSystem::WriteFileText(m_Directory / "Textures" / (imageName + ".meta"), settings));
			AssetManager::Refresh();
		}
	private:
		std::filesystem::path m_Directory;
	};

	// Draws a texture into the middle of a blue canvas and returns the color that comes out.
	glm::ivec4 DrawTexture(const Ref<Texture2D>& texture, const std::string& name)
	{
		TestCanvas canvas;
		canvas.Clear({ 0.0f, 0.0f, 1.0f, 1.0f });

		SpriteParams sprite;
		sprite.Texture = texture;

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		return PixelAt(canvas.Capture(name), 0.0f, 0.0f);
	}

}

TEST_CASE_METHOD(GraphicsFixture, "Textures are loaded from the image files of a project", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-Load");

	const Ref<Texture2D> red = AssetManager::Get<Texture2D>("textures/red.png");
	REQUIRE(red);
	CHECK(red->GetWidth() == 2);
	CHECK(red->GetHeight() == 2);
	CHECK(red->GetSpecification().Filter == TextureFilter::Linear);
	CHECK(red->GetSpecification().Wrap == TextureWrap::Clamp);
	CHECK(red->GetSpecification().DebugName == "Textures/Red.png");

	// Everything that asks for the file shares the texture.
	CHECK(AssetManager::Get<Texture2D>("Textures/Red.png") == red);
	const AssetRef<Texture2D> reference("Textures\\Red.png");
	CHECK(reference.Get() == red);
	CHECK(AssetManager::GetLoadedCount() == 1);

	CHECK(ColorsMatch(DrawTexture(red, "TextureImporter-Red"), { 255, 0, 0, 255 }));

	// Images are premultiplied on the way in, like every texture: half red over blue.
	const Ref<Texture2D> glass = AssetManager::Get<Texture2D>("Textures/Glass.png");
	REQUIRE(glass);
	CHECK(ColorsMatch(DrawTexture(glass, "TextureImporter-Glass"), { 128, 0, 127, 255 }));
}

TEST_CASE_METHOD(GraphicsFixture, "Import settings say how a texture is sampled", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-Settings");
	assets.WriteSettings("Red.png", R"({ "Version": 1, "Filter": "Nearest", "Wrap": "Repeat" })");

	const Ref<Texture2D> red = AssetManager::Get<Texture2D>("Textures/Red.png");
	REQUIRE(red);
	CHECK(red->GetSpecification().Filter == TextureFilter::Nearest);
	CHECK(red->GetSpecification().Wrap == TextureWrap::Repeat);

	// A texture without settings has the defaults.
	const Ref<Texture2D> glass = AssetManager::Get<Texture2D>("Textures/Glass.png");
	REQUIRE(glass);
	CHECK(glass->GetSpecification().Filter == TextureFilter::Linear);
	CHECK(glass->GetSpecification().Wrap == TextureWrap::Clamp);

	SECTION("settings may name only some of them")
	{
		assets.WriteSettings("Glass.png", R"({ "Wrap": "repeat" })");

		const Ref<Texture2D> repeated = AssetManager::Get<Texture2D>("Textures/Glass.png");
		REQUIRE(repeated);
		CHECK(repeated->GetSpecification().Filter == TextureFilter::Linear);
		CHECK(repeated->GetSpecification().Wrap == TextureWrap::Repeat);
	}

	SECTION("changed settings apply after a reload")
	{
		REQUIRE(FileSystem::WriteFileText(assets.GetDirectory() / "Textures" / "Red.png.meta", R"({ "Filter": "Linear" })"));

		// Nothing changes by itself.
		CHECK(AssetManager::Get<Texture2D>("Textures/Red.png") == red);

		AssetManager::Reload("Textures/Red.png.meta");
		const Ref<Texture2D> reloaded = AssetManager::Get<Texture2D>("Textures/Red.png");
		REQUIRE(reloaded);
		CHECK(reloaded != red);
		CHECK(reloaded->GetSpecification().Filter == TextureFilter::Linear);
		CHECK(reloaded->GetSpecification().Wrap == TextureWrap::Clamp);

		// Textures that had nothing to do with it stay.
		CHECK(AssetManager::Get<Texture2D>("Textures/Glass.png") == glass);
	}

	SECTION("settings travel with the image into an asset pack")
	{
		AssetPackWriter writer;
		for (const std::string& path : AssetManager::GetSource()->List())
			REQUIRE(writer.AddFile(path, assets.GetDirectory() / FileSystem::ToPath(path)));

		const std::filesystem::path packFile = CreateCleanDirectory("TextureImporter-Settings-Pack") / "Game.stpak";
		REQUIRE(writer.Write(packFile));

		const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
		REQUIRE(pack);
		AssetManager::SetSource(pack);

		const Ref<Texture2D> packed = AssetManager::Get<Texture2D>("Textures/Red.png");
		REQUIRE(packed);
		CHECK(packed != red);
		CHECK(packed->GetSpecification().Filter == TextureFilter::Nearest);
		CHECK(packed->GetSpecification().Wrap == TextureWrap::Repeat);
		CHECK(ColorsMatch(DrawTexture(packed, "TextureImporter-Packed"), { 255, 0, 0, 255 }));
	}
}

TEST_CASE_METHOD(GraphicsFixture, "The default texture filter applies to textures without one of their own", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-DefaultFilter");
	assets.WriteSettings("Red.png", R"({ "Filter": "Linear" })");

	REQUIRE(TextureImporter::GetDefaultFilter() == TextureFilter::Linear);
	const Ref<Texture2D> before = AssetManager::Get<Texture2D>("Textures/Glass.png");
	REQUIRE(before);
	CHECK(before->GetSpecification().Filter == TextureFilter::Linear);

	// Loaded textures are forgotten, so the new default reaches them as well.
	uint64_t generation = AssetManager::GetGeneration();
	TextureImporter::SetDefaultFilter(TextureFilter::Nearest);
	CHECK(TextureImporter::GetDefaultFilter() == TextureFilter::Nearest);
	CHECK(AssetManager::GetGeneration() > generation);

	const Ref<Texture2D> after = AssetManager::Get<Texture2D>("Textures/Glass.png");
	REQUIRE(after);
	CHECK(after != before);
	CHECK(after->GetSpecification().Filter == TextureFilter::Nearest);

	// What a texture asks for itself wins.
	const Ref<Texture2D> red = AssetManager::Get<Texture2D>("Textures/Red.png");
	REQUIRE(red);
	CHECK(red->GetSpecification().Filter == TextureFilter::Linear);

	// Setting the default it already has changes nothing.
	generation = AssetManager::GetGeneration();
	TextureImporter::SetDefaultFilter(TextureFilter::Nearest);
	CHECK(AssetManager::GetGeneration() == generation);
	CHECK(AssetManager::Get<Texture2D>("Textures/Glass.png") == after);
}

TEST_CASE_METHOD(GraphicsFixture, "Import settings that cannot be used are left out", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-BadSettings");

	SECTION("values nobody knows")
	{
		assets.WriteSettings("Red.png", R"({ "Filter": "Blurry", "Wrap": 3 })");
		const ScopedWarningCounter warnings;

		const Ref<Texture2D> red = AssetManager::Get<Texture2D>("Textures/Red.png");
		REQUIRE(red);
		CHECK(red->GetSpecification().Filter == TextureFilter::Linear);
		CHECK(red->GetSpecification().Wrap == TextureWrap::Clamp);

		// The warnings say which file to fix.
		CHECK(warnings.GetWarningCount() == 2);
		CHECK(warnings.GetLastWarning() == "Textures/Red.png.meta: 'Wrap' is 3, not one of Clamp, Repeat; the default is used");
	}

	SECTION("settings that are not JSON")
	{
		assets.WriteSettings("Red.png", "{ \"Filter\": ");
		ExpectErrors(1);

		const Ref<Texture2D> red = AssetManager::Get<Texture2D>("Textures/Red.png");
		REQUIRE(red);
		CHECK(red->GetSpecification().Filter == TextureFilter::Linear);
		CHECK(GetErrorCount() == 1);

		// The texture is loaded, so the problem is not reported again.
		CHECK(AssetManager::Get<Texture2D>("Textures/Red.png") == red);
		CHECK(GetErrorCount() == 1);
	}

	SECTION("settings that are not an object")
	{
		assets.WriteSettings("Red.png", "\"Nearest\"");
		ExpectErrors(1);

		const Ref<Texture2D> red = AssetManager::Get<Texture2D>("Textures/Red.png");
		REQUIRE(red);
		CHECK(red->GetSpecification().Filter == TextureFilter::Linear);
		CHECK(GetErrorCount() == 1);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Files that are not images do not become textures", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-NotImages");
	REQUIRE(FileSystem::WriteFileText(assets.GetDirectory() / "Textures" / "Fake.png", "this is not an image"));
	REQUIRE(FileSystem::WriteFileBinary(assets.GetDirectory() / "Textures" / "Empty.png", {}));
	WriteImage(assets.GetDirectory() / "Textures" / "TooWide.png", { 0, 255, 0, 255 }, 16385, 1);
	AssetManager::Refresh();

	ExpectErrors(4);

	CHECK(AssetManager::Get<Texture2D>("Textures/Fake.png") == nullptr);
	CHECK(GetErrorCount() == 1);

	// Told once: asking again does not repeat it.
	CHECK(AssetManager::Get<Texture2D>("Textures/Fake.png") == nullptr);
	CHECK(AssetRef<Texture2D>("Textures/Fake.png").Get() == nullptr);
	CHECK(GetErrorCount() == 1);

	CHECK(AssetManager::Get<Texture2D>("Textures/Empty.png") == nullptr);
	CHECK(GetErrorCount() == 2);

	// A proper image, but larger than a texture can be.
	CHECK(AssetManager::Get<Texture2D>("Textures/TooWide.png") == nullptr);
	CHECK(GetErrorCount() == 3);

	CHECK(AssetManager::Get<Texture2D>("Textures/Missing.png") == nullptr);
	CHECK(GetErrorCount() == 4);

	CHECK(AssetManager::GetLoadedCount() == 0);
}

TEST_CASE_METHOD(GraphicsFixture, "A changed image file is picked up by a reload", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-Reload");

	AssetRef<Texture2D> reference("Textures/Red.png");
	const Ref<Texture2D> before = reference.Get();
	REQUIRE(before);

	WriteImage(assets.GetDirectory() / "Textures" / "Red.png", { 0, 255, 0, 255 }, 4, 4);
	CHECK(reference.Get() == before);

	AssetManager::Reload("Textures/Red.png");
	const Ref<Texture2D> after = reference.Get();
	REQUIRE(after);
	CHECK(after != before);
	CHECK(after->GetWidth() == 4);

	// Whoever still holds the old texture can keep drawing it.
	CHECK(ColorsMatch(DrawTexture(after, "TextureImporter-Reloaded"), { 0, 255, 0, 255 }));
	CHECK(ColorsMatch(DrawTexture(before, "TextureImporter-BeforeReload"), { 255, 0, 0, 255 }));
}

TEST_CASE_METHOD(GraphicsFixture, "Loaded textures are released with the asset manager", "[asset][textureimporter]")
{
	const TextureAssets assets("TextureImporter-Release");

	const std::weak_ptr<Texture2D> texture = AssetManager::Get<Texture2D>("Textures/Red.png");
	CHECK_FALSE(texture.expired());
	CHECK(AssetManager::GetLoadedCount() == 1);

	SECTION("when its assets are forgotten")
	{
		AssetManager::Clear();
	}

	SECTION("when it is shut down")
	{
		AssetManager::Shutdown();
		CHECK(AssetManager::GetSource() == nullptr);
	}

	CHECK(texture.expired());
	CHECK(AssetManager::GetLoadedCount() == 0);
}

TEST_CASE("An application releases the assets of its project before its renderer", "[asset][textureimporter][application]")
{
	const TextureAssets assets("TextureImporter-Shutdown");
	std::weak_ptr<Texture2D> texture;

	{
		// Its destructor checks that shutting down logged no errors, which is what the
		// validation layers do about a texture that outlives its device.
		GraphicsFixture graphics;

		texture = AssetManager::Get<Texture2D>("Textures/Red.png");
		REQUIRE_FALSE(texture.expired());
	}

	CHECK(texture.expired());
	CHECK(AssetManager::GetSource() == nullptr);
	CHECK(AssetManager::GetLoadedCount() == 0);
}

TEST_CASE("Textures are left out without a graphics device", "[asset][textureimporter]")
{
	REQUIRE_FALSE(Renderer::IsInitialized());

	const TextureAssets assets("TextureImporter-Headless");
	REQUIRE(FileSystem::WriteFileText(assets.GetDirectory() / "Textures" / "Fake.png", "this is not an image"));
	AssetManager::Refresh();

	const ScopedErrorCounter errors;

	// Tools that work on scenes without drawing them get no texture and no complaint, not
	// even about files that would not have loaded.
	CHECK(AssetManager::Get<Texture2D>("Textures/Red.png") == nullptr);
	CHECK(AssetManager::Get<Texture2D>("Textures/Fake.png") == nullptr);

	const AssetRef<Texture2D> reference("Textures/Red.png");
	CHECK(reference.IsSet());
	CHECK(reference.Get() == nullptr);
	CHECK(reference.GetPath() == "Textures/Red.png");
	CHECK(errors.GetErrorCount() == 0);

	// A file that is not there is a mistake in the scene, with or without a device.
	CHECK(AssetManager::Get<Texture2D>("Textures/Missing.png") == nullptr);
	CHECK(errors.GetErrorCount() == 1);
}

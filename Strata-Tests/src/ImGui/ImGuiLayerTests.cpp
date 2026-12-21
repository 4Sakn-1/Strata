#include "GraphicsTestUtils.h"
#include "ImGui/ImGuiTestUtils.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Layer.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/GraphicsContext.h>
#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr glm::u8vec4 c_Black = { 0, 0, 0, 255 };

	// A layer that keeps the types of the events that reach it.
	class EventRecorder : public Layer
	{
	public:
		EventRecorder()
			: Layer("EventRecorder")
		{
		}

		void OnEvent(Event& event) override { m_Types.push_back(event.GetEventType()); }

		const std::vector<EventType>& GetTypes() const { return m_Types; }
		void Clear() { m_Types.clear(); }
	private:
		std::vector<EventType> m_Types;
	};

	using EventTypes = std::vector<EventType>;

	// A headless application with graphics of the given size, without scripting.
	ApplicationSpecification GetSpecification(uint32_t width, uint32_t height)
	{
		ApplicationSpecification specification = GetHeadlessSpecification("ImGuiLayerTests");
		specification.WindowWidth = width;
		specification.WindowHeight = height;
		specification.EnableScripting = false;
		return specification;
	}

	// Hands an event to the layers of @p application, from the top down.
	template<typename T, typename... Arguments>
	void Send(Application& application, Arguments&&... arguments)
	{
		T event(std::forward<Arguments>(arguments)...);
		application.OnEvent(event);
	}

	// Hands an event to the layers and runs a frame, as input comes from a hand: what ImGui
	// wants follows from the frames before.
	template<typename T, typename... Arguments>
	void SendAndRunFrame(Application& application, Arguments&&... arguments)
	{
		Send<T>(application, std::forward<Arguments>(arguments)...);
		application.RunFrame();
	}

	// Reads @p framebuffer back and keeps it as "<test output>/images/<name>.png".
	Image Capture(const Ref<Framebuffer>& framebuffer, const std::string& name)
	{
		REQUIRE(framebuffer);
		Image image = framebuffer->ReadPixels();
		REQUIRE(image.IsValid());
		CHECK(image.SavePNG(GetOutputDirectory() / "images" / (name + ".png")));
		return image;
	}

	// How many of the pixels from @p min up to @p max are not black.
	int CountLitPixels(const Image& image, glm::ivec2 min, glm::ivec2 max)
	{
		int count = 0;
		for (int y = std::max(min.y, 0); y < std::min(max.y, (int)image.GetHeight()); y++)
			for (int x = std::max(min.x, 0); x < std::min(max.x, (int)image.GetWidth()); x++)
				if (image.GetPixel((uint32_t)x, (uint32_t)y) != c_Black)
					count++;
		return count;
	}

	// A texture of one row of texels, each given as premultiplied RGBA.
	Ref<Texture2D> CreateRowTexture(const std::vector<uint8_t>& texels, TextureFilter filter)
	{
		TextureSpecification specification;
		specification.Width = (uint32_t)texels.size() / 4;
		specification.Height = 1;
		specification.Filter = filter;
		const Ref<Texture2D> texture = Texture2D::Create(specification, texels);
		REQUIRE(texture);
		return texture;
	}

}

TEST_CASE("ImGui layers draw the user interfaces of the layers the size of the window", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(64, 48));
	Application& application = fixture.GetApplication();

	int renders = 0;
	application.PushLayer(new InterfaceLayer([&]
	{
		renders++;
		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
		drawList.AddRectFilled(ImVec2(8.0f, 8.0f), ImVec2(24.0f, 16.0f), IM_COL32(255, 0, 0, 255));
		drawList.AddRectFilled(ImVec2(32.0f, 8.0f), ImVec2(48.0f, 16.0f), IM_COL32(0, 255, 0, 128));
	}));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushOverlay(layer);
	REQUIRE(layer->GetContext() != nullptr);
	CHECK(renders == 0);

	application.RunFrame();
	CHECK(renders == 1);

	const Ref<Framebuffer>& framebuffer = layer->GetFramebuffer();
	REQUIRE(framebuffer);
	CHECK(framebuffer->GetWidth() == 64);
	CHECK(framebuffer->GetHeight() == 48);

	// The first rectangle covers the pixels from 8 to 23 across and from 8 to 15 down, on
	// the black that the layer clears to.
	const Image image = Capture(framebuffer, "ImGuiLayer-Rectangles");
	CHECK(image.GetPixel(8, 8) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(23, 15) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(7, 8) == c_Black);
	CHECK(image.GetPixel(24, 8) == c_Black);
	CHECK(image.GetPixel(8, 7) == c_Black);
	CHECK(image.GetPixel(8, 16) == c_Black);
	CHECK(image.GetPixel(63, 47) == c_Black);

	// The second covers half of what is below it: 128 of 255 of its green over the black.
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(40, 12)), { 0, 128, 0, 255 }));
}

TEST_CASE("ImGui layers draw text in the default font", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(128, 48));
	Application& application = fixture.GetApplication();

	float fontSize = 0.0f;
	ImVec2 textSize;
	application.PushLayer(new InterfaceLayer([&]
	{
		fontSize = ImGui::GetFontSize();
		textSize = ImGui::CalcTextSize("Strata");
		ImGui::GetForegroundDrawList()->AddText(ImVec2(4.0f, 4.0f), IM_COL32_WHITE, "Strata");
	}));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushOverlay(layer);
	application.RunFrame();

	// Without a window the content scale is 1.
	CHECK(fontSize == ImGuiLayer::FontSize);
	CHECK(textSize.y == ImGuiLayer::FontSize);
	REQUIRE(textSize.x > ImGuiLayer::FontSize);

	const Image image = Capture(layer->GetFramebuffer(), "ImGuiLayer-Text");
	const glm::ivec2 textEnd(4 + (int)textSize.x, 4 + (int)textSize.y);
	CHECK(CountLitPixels(image, { 4, 4 }, textEnd) > 40);

	// Nothing but the text is drawn. Its strokes may reach a pixel beyond its size.
	CHECK(CountLitPixels(image, { textEnd.x + 1, 0 }, { 128, 48 }) == 0);
	CHECK(CountLitPixels(image, { 0, textEnd.y + 1 }, { 128, 48 }) == 0);
}

TEST_CASE("ImGui layers keep the textures of ImGui up to date as it makes glyphs", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(320, 240));
	Application& application = fixture.GetApplication();

	int frame = 0;
	application.PushLayer(new InterfaceLayer([&]
	{
		ImDrawList& drawList = *ImGui::GetForegroundDrawList();
		drawList.AddText(ImVec2(0.0f, 0.0f), IM_COL32_WHITE, "A");

		// A glyph that the frames before did not need, at a size they did not use.
		if (frame >= 1)
			drawList.AddText(ImGui::GetFont(), 64.0f, ImVec2(16.0f, 32.0f), IM_COL32_WHITE, "Ω");

		// So many glyphs at so many sizes that they need a larger texture. They are drawn
		// beyond the right edge, where they are made but not seen.
		if (frame >= 2)
			for (int size = 20; size <= 200; size += 6)
				drawList.AddText(ImGui::GetFont(), (float)size, ImVec2(320.0f, 0.0f), IM_COL32_WHITE, "Strata Ωδ 0123456789");

		if (frame >= 3)
			drawList.AddText(ImGui::GetFont(), 64.0f, ImVec2(16.0f, 128.0f), IM_COL32_WHITE, "δ");
	}));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushOverlay(layer);

	const auto runFrame = [&]
	{
		application.RunFrame();
		frame++;
	};

	runFrame();
	REQUIRE(ImGui::GetPlatformIO().Textures.Size == 1);
	const int firstID = ImGui::GetPlatformIO().Textures[0]->UniqueID;
	const int firstArea = ImGui::GetPlatformIO().Textures[0]->Width * ImGui::GetPlatformIO().Textures[0]->Height;

	// The glyph goes into the texture that there is.
	runFrame();
	REQUIRE(ImGui::GetPlatformIO().Textures.Size == 1);
	CHECK(ImGui::GetPlatformIO().Textures[0]->UniqueID == firstID);
	Image image = Capture(layer->GetFramebuffer(), "ImGuiLayer-NewGlyph");
	CHECK(CountLitPixels(image, { 16, 32 }, { 80, 96 }) > 200);

	// ImGui moves the glyphs into a larger texture. It lets go of the old one once the
	// renderer has destroyed it.
	for (int i = 0; i < 4; i++)
		runFrame();

	REQUIRE(ImGui::GetPlatformIO().Textures.Size == 1);
	const ImTextureData& texture = *ImGui::GetPlatformIO().Textures[0];
	CHECK(texture.UniqueID != firstID);
	CHECK(texture.Status == ImTextureStatus_OK);
	CHECK(texture.Width * texture.Height > firstArea);

	image = Capture(layer->GetFramebuffer(), "ImGuiLayer-LargerTexture");
	CHECK(CountLitPixels(image, { 0, 0 }, { 16, 16 }) > 10);
	CHECK(CountLitPixels(image, { 16, 32 }, { 80, 96 }) > 200);
	CHECK(CountLitPixels(image, { 16, 128 }, { 80, 192 }) > 200);
}

TEST_CASE("ImGui layers show textures and framebuffers of the engine", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(64, 64));
	Application& application = fixture.GetApplication();

	// Premultiplied texels: red and green on top, blue and white that covers half below.
	TextureSpecification textureSpecification;
	textureSpecification.Width = 2;
	textureSpecification.Height = 2;
	textureSpecification.Filter = TextureFilter::Nearest;
	const uint8_t texels[] = {
		255, 0, 0, 255,    0, 255, 0, 255,
		0, 0, 255, 255,    128, 128, 128, 128
	};
	const Ref<Texture2D> texture = Texture2D::Create(textureSpecification, texels);
	REQUIRE(texture);

	FramebufferSpecification framebufferSpecification;
	framebufferSpecification.Width = 4;
	framebufferSpecification.Height = 4;
	const Ref<Framebuffer> framebuffer = Framebuffer::Create(framebufferSpecification);
	REQUIRE(framebuffer);
	framebuffer->Clear({ 1.0f, 1.0f, 0.0f, 1.0f });

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushLayer(new InterfaceLayer([&]
	{
		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
		drawList.AddImage(layer->GetTextureID(texture), ImVec2(0.0f, 0.0f), ImVec2(16.0f, 16.0f));
		drawList.AddImage(layer->GetTextureID(framebuffer), ImVec2(32.0f, 0.0f), ImVec2(48.0f, 16.0f));
		// Tinted to cover half.
		drawList.AddImage(layer->GetTextureID(texture), ImVec2(0.0f, 32.0f), ImVec2(16.0f, 48.0f), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(255, 255, 255, 128));
	}));
	application.PushOverlay(layer);
	application.RunFrame();

	// UV (0, 0) is the top left texel, which is at the top left corner of the image.
	const Image image = Capture(layer->GetFramebuffer(), "ImGuiLayer-Images");
	CHECK(image.GetPixel(4, 4) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(12, 4) == glm::u8vec4(0, 255, 0, 255));
	CHECK(image.GetPixel(4, 12) == glm::u8vec4(0, 0, 255, 255));
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(12, 12)), { 128, 128, 128, 255 }));
	CHECK(image.GetPixel(40, 8) == glm::u8vec4(255, 255, 0, 255));
	CHECK(image.GetPixel(20, 8) == c_Black);

	// Half of the red over black.
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(4, 36)), { 128, 0, 0, 255 }));
}

TEST_CASE("ImGui layers upload the changes of the pixel textures they show", "[imgui][imguilayer][renderer][pixeltexture]")
{
	GraphicsFixture fixture(GetSpecification(32, 32));
	Application& application = fixture.GetApplication();

	TextureSpecification specification;
	specification.Width = 2;
	specification.Height = 1;
	specification.Filter = TextureFilter::Nearest;
	const Ref<PixelTexture> texture = PixelTexture::Create(specification);
	REQUIRE(texture);
	const uint32_t green = PixelTexture::ToPixel(0, 255, 0);
	texture->Fill(PixelTexture::ToPixel(255, 0, 0));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushLayer(new InterfaceLayer([&]
	{
		ImGui::GetBackgroundDrawList()->AddImage(layer->GetTextureID(texture), ImVec2(0.0f, 0.0f), ImVec2(16.0f, 8.0f));
	}));
	application.PushOverlay(layer);
	application.RunFrame();

	// The GPU texture starts out transparent, which would leave the image black.
	CHECK_FALSE(texture->HasChanges());
	const Image image = Capture(layer->GetFramebuffer(), "ImGuiLayer-PixelTexture");
	CHECK(image.GetPixel(4, 4) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(12, 4) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(20, 4) == c_Black);

	// A change between frames is shown by the next one.
	texture->SetPixels(1, 0, 1, 1, &green, 1);
	CHECK(texture->HasChanges());
	application.RunFrame();
	CHECK_FALSE(texture->HasChanges());
	const Image changed = Capture(layer->GetFramebuffer(), "ImGuiLayer-PixelTextureChanged");
	CHECK(changed.GetPixel(4, 4) == glm::u8vec4(255, 0, 0, 255));
	CHECK(changed.GetPixel(12, 4) == glm::u8vec4(0, 255, 0, 255));
}

TEST_CASE("ImGui layers stop at identifiers of textures from frames before", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(32, 32));
	Application& application = fixture.GetApplication();

	const Ref<Texture2D> texture = CreateRowTexture({ 255, 255, 255, 255 }, TextureFilter::Nearest);

	ImGuiLayer* layer = new ImGuiLayer();
	ImTextureID earlier = ImTextureID_Invalid;
	application.PushLayer(new InterfaceLayer([&]
	{
		if (earlier == ImTextureID_Invalid)
			earlier = layer->GetTextureID(texture);
		else
			ImGui::GetBackgroundDrawList()->AddImage(earlier, ImVec2(0.0f, 0.0f), ImVec2(8.0f, 8.0f));
	}));
	application.PushOverlay(layer);

	application.RunFrame();
	fixture.ExpectErrors(1); // the failed check is logged
	CHECK_THROWS_AS(application.RunFrame(), AssertionException);
}

TEST_CASE("ImGui layers draw meshes with more vertices than 16-bit indices reach", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(32, 32));
	Application& application = fixture.GetApplication();

	application.PushLayer(new InterfaceLayer([]
	{
		// 80000 vertices in the top left pixel, then a square that only the last of them make.
		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
		for (int i = 0; i < 20000; i++)
			drawList.AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(0, 0, 255, 255));
		drawList.AddRectFilled(ImVec2(10.0f, 10.0f), ImVec2(20.0f, 20.0f), IM_COL32(255, 0, 0, 255));
	}));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushOverlay(layer);
	application.RunFrame();

	// ImGui has started the indices again from an offset into the vertices.
	bool offsetVertices = false;
	for (const ImDrawList* drawList : ImGui::GetDrawData()->CmdLists)
		for (const ImDrawCmd& command : drawList->CmdBuffer)
			offsetVertices |= command.VtxOffset > 0;
	CHECK(offsetVertices);

	const Image image = Capture(layer->GetFramebuffer(), "ImGuiLayer-LargeMesh");
	CHECK(image.GetPixel(0, 0) == glm::u8vec4(0, 0, 255, 255));
	CHECK(image.GetPixel(15, 15) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(5, 5) == c_Black);
}

TEST_CASE("ImGui layers sample as the draw callbacks of ImGui say", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(32, 40));
	Application& application = fixture.GetApplication();

	// Red then blue, sampled smoothly unless the draw lists say otherwise, and the same
	// sampled blockily.
	const Ref<Texture2D> smooth = CreateRowTexture({ 255, 0, 0, 255, 0, 0, 255, 255 }, TextureFilter::Linear);
	const Ref<Texture2D> blocky = CreateRowTexture({ 255, 0, 0, 255, 0, 0, 255, 255 }, TextureFilter::Nearest);

	ImGuiLayer* layer = new ImGuiLayer();
	int calls = 0;
	application.PushLayer(new InterfaceLayer([&]
	{
		const ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();

		drawList.AddCallback(platformIO.DrawCallback_SetSamplerNearest, nullptr);
		drawList.AddImage(layer->GetTextureID(smooth), ImVec2(0.0f, 0.0f), ImVec2(32.0f, 8.0f));
		drawList.AddCallback(platformIO.DrawCallback_ResetRenderState, nullptr);
		drawList.AddImage(layer->GetTextureID(smooth), ImVec2(0.0f, 8.0f), ImVec2(32.0f, 16.0f));
		drawList.AddCallback(platformIO.DrawCallback_SetSamplerLinear, nullptr);
		drawList.AddImage(layer->GetTextureID(blocky), ImVec2(0.0f, 16.0f), ImVec2(32.0f, 24.0f));

		// Callbacks of the layers are called as they come, and leave the sampler as it is.
		drawList.AddCallback([](const ImDrawList*, const ImDrawCmd* command)
		{
			(*(int*)command->UserCallbackData)++;
		}, &calls);
		drawList.AddImage(layer->GetTextureID(blocky), ImVec2(0.0f, 24.0f), ImVec2(32.0f, 32.0f));
		drawList.AddCallback(platformIO.DrawCallback_ResetRenderState, nullptr);
		drawList.AddImage(layer->GetTextureID(blocky), ImVec2(0.0f, 32.0f), ImVec2(32.0f, 40.0f));
	}));
	application.PushOverlay(layer);
	application.RunFrame();
	CHECK(calls == 1);

	// Pixel 15 of 32 samples at 0.484 across the two texels, pixel 16 at 0.516. Smoothly,
	// that weighs red and blue 0.531 to 0.469 and the other way round. GPUs filter with
	// weights of limited precision, which the tolerance of 2 allows for.
	const glm::ivec4 redFirst(135, 0, 120, 255);
	const glm::ivec4 blueFirst(120, 0, 135, 255);
	const Image image = Capture(layer->GetFramebuffer(), "ImGuiLayer-Samplers");
	CHECK(image.GetPixel(15, 4) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(16, 4) == glm::u8vec4(0, 0, 255, 255));
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(15, 12)), redFirst, 2));
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(16, 12)), blueFirst, 2));
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(15, 20)), redFirst, 2));
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(16, 20)), blueFirst, 2));
	CHECK(ColorsMatch(glm::ivec4(image.GetPixel(15, 28)), redFirst, 2));
	CHECK(image.GetPixel(15, 36) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(16, 36) == glm::u8vec4(0, 0, 255, 255));

	// The callbacks of the renderer only work while it draws.
	fixture.ExpectErrors(1); // the failed check is logged
	CHECK_THROWS_AS(ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest(nullptr, nullptr), AssertionException);
}

TEST_CASE("ImGui layers hand the mouse to ImGui", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(320, 240));
	Application& application = fixture.GetApplication();

	int clicks = 0;
	ImVec2 buttonCenter(-1.0f, -1.0f);
	ImVec2 wheel;
	application.PushLayer(new InterfaceLayer([&]
	{
		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(ImVec2(320.0f, 240.0f));
		ImGui::Begin("Mouse", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
		ImGui::SetCursorPos(ImVec2(100.0f, 80.0f));
		if (ImGui::Button("Press", ImVec2(80.0f, 40.0f)))
			clicks++;
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		buttonCenter = ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
		ImGui::End();

		wheel = ImVec2(ImGui::GetIO().MouseWheelH, ImGui::GetIO().MouseWheel);
	}));
	application.PushOverlay(new ImGuiLayer());
	application.RunFrame();
	CHECK(buttonCenter.x == 140.0f);
	CHECK(buttonCenter.y == 100.0f);

	// A click: the button goes down and up over the button, a frame each.
	Send<MouseMovedEvent>(application, buttonCenter.x, buttonCenter.y);
	application.RunFrame();
	Send<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
	application.RunFrame();
	CHECK(clicks == 0);
	Send<MouseButtonReleasedEvent>(application, Mouse::ButtonLeft);
	application.RunFrame();
	CHECK(clicks == 1);

	// Going down elsewhere and up over the button is no click.
	Send<MouseMovedEvent>(application, 10.0f, 10.0f);
	application.RunFrame();
	Send<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
	application.RunFrame();
	Send<MouseMovedEvent>(application, buttonCenter.x, buttonCenter.y);
	application.RunFrame();
	Send<MouseButtonReleasedEvent>(application, Mouse::ButtonLeft);
	application.RunFrame();
	CHECK(clicks == 1);

	// ImGui knows five buttons; the others go no further.
	Send<MouseButtonPressedEvent>(application, Mouse::Button7);
	application.RunFrame();
	Send<MouseButtonReleasedEvent>(application, Mouse::Button7);
	application.RunFrame();
	CHECK(clicks == 1);

	Send<MouseScrolledEvent>(application, 1.5f, -2.0f);
	application.RunFrame();
	CHECK(wheel.x == 1.5f);
	CHECK(wheel.y == -2.0f);
	application.RunFrame();
	CHECK(wheel.y == 0.0f);
}

TEST_CASE("ImGui layers record the items of the user interface when asked to", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(320, 240));
	Application& application = fixture.GetApplication();

	int presses = 0;
	bool enabled = true;
	bool stray = false;
	application.PushLayer(new InterfaceLayer([&]
	{
		ImGui::SetNextWindowPos(ImVec2(20.0f, 10.0f));
		ImGui::SetNextWindowSize(ImVec2(200.0f, 160.0f));
		ImGui::Begin("Tools", nullptr, ImGuiWindowFlags_NoSavedSettings);
		if (ImGui::Button("Press##First", ImVec2(80.0f, 30.0f)))
			presses++;
		ImGui::Checkbox("Enabled", &enabled);
		ImGui::BeginChild("Clipped", ImVec2(0.0f, 40.0f));
		ImGui::Button("Shown");
		ImGui::SetCursorPosY(30.0f);
		ImGui::Button("Partly", ImVec2(60.0f, 20.0f));
		ImGui::SetCursorPosY(200.0f);
		ImGui::Button("Hidden");
		ImGui::EndChild();
		ImGui::End();

		ImGui::SetNextWindowPos(ImVec2(240.0f, 10.0f));
		ImGui::Begin("Other###Second", nullptr, ImGuiWindowFlags_NoSavedSettings);
		ImGui::Button("Press");
		ImGui::BeginDisabled();
		ImGui::Button("Inert");
		ImGui::EndDisabled();
		ImGui::End();

		// Outside of any window.
		if (stray)
			ImGui::Button("Stray");
	}));
	ImGuiLayerSpecification specification;
	specification.RecordItems = true;
	ImGuiLayer* layer = new ImGuiLayer(specification);
	CHECK_FALSE(layer->IsRecordingItems());
	application.PushOverlay(layer);
	CHECK(layer->IsRecordingItems());
	application.RunFrame();

	// A new window that sizes itself is measured in a frame before ImGui shows it, and shows
	// none of its items meanwhile.
	CHECK(layer->FindItem("Press", "Other") == nullptr);
	application.RunFrame();

	// The window is an item itself, as large as the window.
	const ImGuiItem* window = layer->FindItem("Tools");
	REQUIRE(window);
	CHECK(window->Window == "Tools");
	CHECK(window->Min == glm::vec2(20.0f, 10.0f));
	CHECK(window->Max == glm::vec2(220.0f, 170.0f));

	// Items are found by the text they show, in the window they are in.
	const ImGuiItem* press = layer->FindItem("Press", "Tools");
	REQUIRE(press);
	CHECK(press->Label == "Press##First");
	CHECK(press->Window == "Tools");
	CHECK(press->Max - press->Min == glm::vec2(80.0f, 30.0f));
	CHECK(press->Min.x >= window->Min.x);
	CHECK(press->Min.y >= window->Min.y);
	CHECK(press->VisibleMin == press->Min);
	CHECK(press->VisibleMax == press->Max);
	// Windows are found by their names or by what they show of them.
	const ImGuiItem* otherPress = layer->FindItem("Press", "Other");
	REQUIRE(otherPress);
	CHECK(otherPress->Window == "Other###Second");
	CHECK(otherPress->GetWindowText() == "Other");
	CHECK(otherPress->Min.x >= 240.0f);
	CHECK(layer->FindItem("Press", "Other###Second") == otherPress);
	CHECK(layer->FindItem("Press", "Second") == nullptr);
	CHECK(layer->FindItem("Press") == press);
	CHECK(layer->FindItem("Press##First") == press);
	CHECK(layer->FindItem("Press", "Elsewhere") == nullptr);
	CHECK(layer->FindItem("##First") == nullptr);
	CHECK(layer->FindItem("Missing") == nullptr);

	const ImGuiItem* checkbox = layer->FindItem("Enabled");
	REQUIRE(checkbox);
	CHECK((checkbox->StatusFlags & ImGuiItemStatusFlags_Checked) != 0);

	// Items keep the flags that they were drawn with, and windows have none.
	const ImGuiItem* inert = layer->FindItem("Inert");
	REQUIRE(inert);
	CHECK((inert->ItemFlags & ImGuiItemFlags_Disabled) != 0);
	CHECK((press->ItemFlags & ImGuiItemFlags_Disabled) == 0);
	CHECK(window->ItemFlags == ImGuiItemFlags_None);

	// The window that ImGui begins in every frame for what is drawn outside of any other is
	// no part of the frame while nothing is drawn there.
	CHECK(std::none_of(layer->GetItems().begin(), layer->GetItems().end(), [](const ImGuiItem& item)
	{
		return item.Window == "Debug##Default";
	}));

	// Items of a child belong to the window around it, and what the child clips away is not
	// seen. Items that are clipped away entirely are not drawn and report no label.
	const ImGuiItem* shown = layer->FindItem("Shown");
	REQUIRE(shown);
	CHECK(shown->Window == "Tools");
	const ImGuiItem* partly = layer->FindItem("Partly");
	REQUIRE(partly);
	CHECK(partly->IsVisible());
	CHECK(partly->VisibleMin == partly->Min);
	CHECK(partly->VisibleMax.x == partly->Max.x);
	CHECK(partly->VisibleMax.y > partly->Min.y);
	CHECK(partly->VisibleMax.y < partly->Max.y);
	CHECK(layer->FindItem("Hidden") == nullptr);
	CHECK(std::none_of(layer->GetItems().begin(), layer->GetItems().end(), [](const ImGuiItem& item)
	{
		return item.GetText() == "Hidden";
	}));

	// The middle of what is seen of an item is where a click reaches it.
	const glm::vec2 center = press->GetVisibleCenter();
	Send<MouseMovedEvent>(application, center.x, center.y);
	application.RunFrame();
	Send<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
	application.RunFrame();
	Send<MouseButtonReleasedEvent>(application, Mouse::ButtonLeft);
	application.RunFrame();
	CHECK(presses == 1);

	// Every frame records its own items.
	const size_t count = layer->GetItems().size();
	application.RunFrame();
	CHECK(layer->GetItems().size() == count);

	// What is drawn outside of any window goes into that window, which ImGui shows then.
	stray = true;
	application.RunFrame();
	const ImGuiItem* strayButton = layer->FindItem("Stray");
	REQUIRE(strayButton);
	CHECK(strayButton->Window == "Debug##Default");
	CHECK(layer->FindItem("Debug", "Debug##Default") != nullptr);

	// Layers that are not asked record nothing.
	ImGuiLayer* quiet = new ImGuiLayer();
	application.PopOverlay(layer);
	delete layer;
	application.PushOverlay(quiet);
	application.RunFrame();
	CHECK_FALSE(quiet->IsRecordingItems());
	CHECK(quiet->GetItems().empty());
	CHECK(quiet->FindItem("Tools") == nullptr);
}

TEST_CASE("ImGui layers record the tabs of tab bars and of docks by their labels", "[imgui][imguilayer][renderer]")
{
	InterfaceFixture fixture({ 640, 360 });
	fixture.GetApplication().PushLayer(new InterfaceLayer([]
	{
		ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f));
		ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
		ImGui::Begin("Pages", nullptr, ImGuiWindowFlags_NoSavedSettings);
		if (ImGui::BeginTabBar("Tabs"))
		{
			for (const char* name : { "First", "Second" })
			{
				if (ImGui::BeginTabItem(name))
				{
					ImGui::Button((std::string("On ") + name).c_str());
					ImGui::EndTabItem();
				}
			}
			ImGui::EndTabBar();
		}
		ImGui::End();

		// Two windows docked together, of which the dock shows one.
		ImGui::SetNextWindowPos(ImVec2(320.0f, 10.0f));
		ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
		ImGui::Begin("Dock", nullptr, ImGuiWindowFlags_NoSavedSettings);
		const ImGuiID dock = ImGui::GetID("Space");
		ImGui::DockSpace(dock);
		ImGui::End();
		for (const char* name : { "Left", "Right" })
		{
			ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
			if (ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoSavedSettings))
				ImGui::Button((std::string("On ") + name).c_str());
			ImGui::End();
		}
	}));
	fixture.RunFrames(3);

	// The tabs of a tab bar are items of its window, above what the tab in front shows.
	const ImGuiItem& first = fixture.GetItem("First");
	CHECK(first.Label == "First");
	CHECK(first.Window == "Pages");
	const ImGuiItem& second = fixture.GetItem("Second", "Pages");
	CHECK(second.Min.x >= first.Max.x);
	CHECK(second.Max.y <= fixture.GetItem("On First").Min.y);

	// Of tabs, ImGui reports only whether the mouse is on them.
	fixture.ClickItem("Second");
	CHECK(fixture.FindItem("On Second"));
	CHECK_FALSE(fixture.FindItem("On First"));
	CHECK((fixture.GetItem("Second").StatusFlags & ImGuiItemStatusFlags_HoveredRect) != 0);
	CHECK((fixture.GetItem("First").StatusFlags & ImGuiItemStatusFlags_HoveredRect) == 0);
	fixture.ClickItem("First");
	CHECK(fixture.FindItem("On First"));
	CHECK_FALSE(fixture.FindItem("On Second"));
	CHECK((fixture.GetItem("First").StatusFlags & ImGuiItemStatusFlags_HoveredRect) != 0);
	CHECK((fixture.GetItem("Second").StatusFlags & ImGuiItemStatusFlags_HoveredRect) == 0);

	// The tab of a docked window is an item of the window that holds the dock, and comes
	// before the window, an item as large as itself. Of the window behind another tab
	// nothing is seen, though ImGui reports it.
	fixture.ClickItem("Left");
	const ImGuiItem& leftTab = fixture.GetItem("Left");
	CHECK(leftTab.Window == "Dock");
	CHECK(&fixture.GetItem("Left", "Dock") == &leftTab);
	const ImGuiItem& leftWindow = fixture.GetItem("Left", "Left");
	CHECK(leftWindow.Min.y <= leftTab.Min.y);
	CHECK(leftWindow.Max.y > leftTab.Max.y);
	CHECK(fixture.FindItem("On Left"));
	CHECK_FALSE(fixture.FindItem("Right", "Right"));
	CHECK_FALSE(fixture.FindItem("On Right"));
	const std::span<const ImGuiItem> items = fixture.GetImGuiLayer().GetItems();
	const auto behind = std::find_if(items.begin(), items.end(), [](const ImGuiItem& item)
	{
		return item.Label == "Right" && item.Window == "Right";
	});
	REQUIRE(behind != items.end());
	CHECK_FALSE(behind->IsVisible());
	CHECK((behind->StatusFlags & ImGuiItemStatusFlags_HoveredRect) == 0);

	fixture.ClickItem("Right");
	CHECK(fixture.FindItem("Right", "Right"));
	CHECK(fixture.FindItem("On Right"));
	CHECK_FALSE(fixture.FindItem("Left", "Left"));
	CHECK_FALSE(fixture.FindItem("On Left"));
}

TEST_CASE("ImGui layers hand the keys and the text of the keyboard to ImGui", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(320, 240));
	Application& application = fixture.GetApplication();

	std::vector<ImGuiKey> keysDown;
	bool focusText = false;
	char text[64] = "";
	application.PushLayer(new InterfaceLayer([&]
	{
		keysDown.clear();
		for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++)
			if (ImGui::IsKeyDown((ImGuiKey)key))
				keysDown.push_back((ImGuiKey)key);

		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(ImVec2(320.0f, 240.0f));
		ImGui::Begin("Keyboard", nullptr, ImGuiWindowFlags_NoDecoration);
		if (focusText)
			ImGui::SetKeyboardFocusHere();
		ImGui::InputText("##Text", text, sizeof(text));
		ImGui::End();
	}));
	application.PushOverlay(new ImGuiLayer());
	application.RunFrame();

	// Every key that ImGui knows is the key of the same name.
	const std::pair<KeyCode, ImGuiKey> keys[] = {
		{ Key::D0, ImGuiKey_0 }, { Key::D9, ImGuiKey_9 }, { Key::A, ImGuiKey_A }, { Key::Z, ImGuiKey_Z },
		{ Key::F1, ImGuiKey_F1 }, { Key::F24, ImGuiKey_F24 },
		{ Key::KP0, ImGuiKey_Keypad0 }, { Key::KP9, ImGuiKey_Keypad9 }, { Key::KPDecimal, ImGuiKey_KeypadDecimal },
		{ Key::KPDivide, ImGuiKey_KeypadDivide }, { Key::KPMultiply, ImGuiKey_KeypadMultiply },
		{ Key::KPSubtract, ImGuiKey_KeypadSubtract }, { Key::KPAdd, ImGuiKey_KeypadAdd },
		{ Key::KPEnter, ImGuiKey_KeypadEnter }, { Key::KPEqual, ImGuiKey_KeypadEqual },
		{ Key::Space, ImGuiKey_Space }, { Key::Apostrophe, ImGuiKey_Apostrophe }, { Key::Comma, ImGuiKey_Comma },
		{ Key::Minus, ImGuiKey_Minus }, { Key::Period, ImGuiKey_Period }, { Key::Slash, ImGuiKey_Slash },
		{ Key::Semicolon, ImGuiKey_Semicolon }, { Key::Equal, ImGuiKey_Equal }, { Key::LeftBracket, ImGuiKey_LeftBracket },
		{ Key::Backslash, ImGuiKey_Backslash }, { Key::RightBracket, ImGuiKey_RightBracket },
		{ Key::GraveAccent, ImGuiKey_GraveAccent }, { Key::World1, ImGuiKey_Oem102 }, { Key::World2, ImGuiKey_Oem102 },
		{ Key::Escape, ImGuiKey_Escape }, { Key::Enter, ImGuiKey_Enter }, { Key::Tab, ImGuiKey_Tab },
		{ Key::Backspace, ImGuiKey_Backspace }, { Key::Insert, ImGuiKey_Insert }, { Key::Delete, ImGuiKey_Delete },
		{ Key::Right, ImGuiKey_RightArrow }, { Key::Left, ImGuiKey_LeftArrow }, { Key::Down, ImGuiKey_DownArrow },
		{ Key::Up, ImGuiKey_UpArrow }, { Key::PageUp, ImGuiKey_PageUp }, { Key::PageDown, ImGuiKey_PageDown },
		{ Key::Home, ImGuiKey_Home }, { Key::End, ImGuiKey_End }, { Key::CapsLock, ImGuiKey_CapsLock },
		{ Key::ScrollLock, ImGuiKey_ScrollLock }, { Key::NumLock, ImGuiKey_NumLock },
		{ Key::PrintScreen, ImGuiKey_PrintScreen }, { Key::Pause, ImGuiKey_Pause }, { Key::Menu, ImGuiKey_Menu }
	};
	for (const auto& [key, imguiKey] : keys)
	{
		INFO("The key code is " << key);
		Send<KeyPressedEvent>(application, key, false);
		application.RunFrame();
		CHECK(keysDown == std::vector<ImGuiKey>{ imguiKey });
		Send<KeyReleasedEvent>(application, key);
		application.RunFrame();
		CHECK(keysDown.empty());
	}

	// Keys that ImGui does not know go no further.
	Send<KeyPressedEvent>(application, Key::F25, false);
	application.RunFrame();
	CHECK(keysDown.empty());
	Send<KeyReleasedEvent>(application, Key::F25);

	// Text goes into the field that has the keyboard, in UTF-8, characters beyond 16 bits
	// included. ImGui gives a field the keyboard in the frame after it is asked to, and the
	// field takes text from the frame after that.
	focusText = true;
	application.RunFrame();
	focusText = false;
	application.RunFrame();
	Send<KeyTypedEvent>(application, (uint32_t)'G');
	Send<KeyTypedEvent>(application, 0xFCu);
	Send<KeyTypedEvent>(application, 0x2713u);
	Send<KeyTypedEvent>(application, 0x1F600u);
	application.RunFrame();
	CHECK(std::string(text) == "Gü✓\xF0\x9F\x98\x80");

	Send<KeyPressedEvent>(application, Key::Backspace, false);
	application.RunFrame();
	Send<KeyReleasedEvent>(application, Key::Backspace);
	application.RunFrame();
	CHECK(std::string(text) == "Gü✓");
}

TEST_CASE("ImGui layers follow the modifier keys and the focus of the window", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(64, 64));
	Application& application = fixture.GetApplication();

	ImGuiKeyChord modifiers = 0;
	bool focusLost = false;
	bool macBehaviors = false;
	application.PushLayer(new InterfaceLayer([&]
	{
		const ImGuiIO& io = ImGui::GetIO();
		modifiers = io.KeyMods;
		focusLost = io.AppFocusLost;
		macBehaviors = io.ConfigMacOSXBehaviors;
	}));
	application.PushOverlay(new ImGuiLayer());
	application.RunFrame();

	const auto press = [&](KeyCode key)
	{
		Send<KeyPressedEvent>(application, key, false);
		application.RunFrame();
	};
	const auto release = [&](KeyCode key)
	{
		Send<KeyReleasedEvent>(application, key);
		application.RunFrame();
	};

	// A modifier is down while either of its keys is.
	press(Key::LeftShift);
	CHECK(modifiers == ImGuiMod_Shift);
	press(Key::RightShift);
	release(Key::LeftShift);
	CHECK(modifiers == ImGuiMod_Shift);
	release(Key::RightShift);
	CHECK(modifiers == 0);

	press(Key::RightAlt);
	CHECK(modifiers == ImGuiMod_Alt);
	release(Key::RightAlt);
	CHECK(modifiers == 0);

	// ImGui swaps control and command where macOS does.
	press(Key::LeftControl);
	CHECK(modifiers == (macBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl));
	release(Key::LeftControl);
	press(Key::RightSuper);
	CHECK(modifiers == (macBehaviors ? ImGuiMod_Ctrl : ImGuiMod_Super));
	release(Key::RightSuper);
	CHECK(modifiers == 0);

	// Keys let go of while another window has the focus are not heard of: losing the focus
	// lets go of all of them.
	press(Key::LeftShift);
	CHECK(modifiers == ImGuiMod_Shift);
	Send<WindowLostFocusEvent>(application);
	application.RunFrame();
	CHECK(focusLost);
	CHECK(modifiers == 0);

	Send<WindowFocusEvent>(application);
	application.RunFrame();
	CHECK_FALSE(focusLost);
	press(Key::RightShift);
	CHECK(modifiers == ImGuiMod_Shift);
	release(Key::RightShift);
	CHECK(modifiers == 0);
}

TEST_CASE("ImGui layers keep the events that ImGui wants from the layers below", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(200, 100));
	Application& application = fixture.GetApplication();

	EventRecorder* recorder = new EventRecorder();
	application.PushLayer(recorder);
	application.PushLayer(new InterfaceLayer([]
	{
		// A window over the left half.
		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(ImVec2(100.0f, 100.0f));
		ImGui::Begin("Panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
		ImGui::TextUnformatted("Panel");
		ImGui::End();
	}));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushOverlay(layer);
	CHECK(layer->GetBlockEvents());
	application.RunFrame();

	// Over the right half, where ImGui has nothing, everything goes on. A click there takes
	// the focus from the windows of ImGui, which then let the keyboard go on as well.
	SendAndRunFrame<MouseMovedEvent>(application, 150.0f, 50.0f);
	SendAndRunFrame<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
	SendAndRunFrame<MouseScrolledEvent>(application, 0.0f, 1.0f);
	SendAndRunFrame<MouseButtonReleasedEvent>(application, Mouse::ButtonLeft);
	SendAndRunFrame<KeyPressedEvent>(application, Key::A, false);
	SendAndRunFrame<KeyTypedEvent>(application, (uint32_t)'a');
	SendAndRunFrame<KeyReleasedEvent>(application, Key::A);
	CHECK(recorder->GetTypes() == EventTypes{
		EventType::MouseMoved, EventType::MouseButtonPressed, EventType::MouseScrolled, EventType::MouseButtonReleased,
		EventType::KeyPressed, EventType::KeyTyped, EventType::KeyReleased
	});

	// Over the window, ImGui keeps the mouse. Releases always go on, so that no layer below
	// misses the end of what it saw begin.
	recorder->Clear();
	SendAndRunFrame<MouseMovedEvent>(application, 50.0f, 50.0f);
	SendAndRunFrame<MouseMovedEvent>(application, 51.0f, 50.0f);
	SendAndRunFrame<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
	SendAndRunFrame<MouseScrolledEvent>(application, 0.0f, 1.0f);
	SendAndRunFrame<MouseButtonReleasedEvent>(application, Mouse::ButtonLeft);
	CHECK(recorder->GetTypes() == EventTypes{ EventType::MouseMoved, EventType::MouseButtonReleased });

	// The click gave the window the focus, and with it ImGui keeps the keyboard.
	recorder->Clear();
	SendAndRunFrame<KeyPressedEvent>(application, Key::A, false);
	SendAndRunFrame<KeyTypedEvent>(application, (uint32_t)'a');
	SendAndRunFrame<KeyReleasedEvent>(application, Key::A);
	CHECK(recorder->GetTypes() == EventTypes{ EventType::KeyReleased });

	// Events that are no input go on.
	recorder->Clear();
	Send<WindowLostFocusEvent>(application);
	Send<WindowFocusEvent>(application);
	CHECK(recorder->GetTypes() == EventTypes{ EventType::WindowLostFocus, EventType::WindowFocus });

	// Everything goes on when the layer is told not to keep anything.
	layer->SetBlockEvents(false);
	CHECK_FALSE(layer->GetBlockEvents());
	recorder->Clear();
	Send<KeyPressedEvent>(application, Key::B, false);
	Send<KeyTypedEvent>(application, (uint32_t)'b');
	Send<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
	CHECK(recorder->GetTypes() == EventTypes{ EventType::KeyPressed, EventType::KeyTyped, EventType::MouseButtonPressed });
}

TEST_CASE("ImGui layers keep a clipboard of their own without a window", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(64, 64));
	Application& application = fixture.GetApplication();

	const char* copy = nullptr;
	std::string pasted = "unset";
	application.PushLayer(new InterfaceLayer([&]
	{
		if (copy)
			ImGui::SetClipboardText(copy);

		const char* clipboard = ImGui::GetClipboardText();
		pasted = clipboard ? clipboard : "null";
	}));
	application.PushOverlay(new ImGuiLayer());

	application.RunFrame();
	CHECK(pasted.empty());

	copy = "Grüße ✓ 日本";
	application.RunFrame();
	CHECK(pasted == "Grüße ✓ 日本");

	copy = nullptr;
	application.RunFrame();
	CHECK(pasted == "Grüße ✓ 日本");
}

TEST_CASE("ImGui layers keep the arrangement of the windows in their settings file", "[imgui][imguilayer][renderer]")
{
	ImGuiLayerSpecification layerSpecification;
	layerSpecification.SettingsPath = CreateCleanDirectory("ImGuiLayer-Settings") / FileSystem::ToPath("Layouts/Grüße ✓.ini");

	// The window is put where the test says the first time, and written down when ImGui says
	// so and when the layer is detached.
	{
		GraphicsFixture fixture(GetSpecification(320, 240));
		Application& application = fixture.GetApplication();

		bool changed = false;
		application.PushLayer(new InterfaceLayer([&]
		{
			ImGui::SetNextWindowPos(ImVec2(40.0f, 30.0f), ImGuiCond_FirstUseEver);
			ImGui::SetNextWindowSize(ImVec2(120.0f, 80.0f), ImGuiCond_FirstUseEver);
			ImGui::Begin("Café ✓");
			ImGui::End();

			// What ImGui says some seconds after the arrangement has changed.
			if (changed)
				ImGui::GetIO().WantSaveIniSettings = true;
		}));

		ImGuiLayer* layer = new ImGuiLayer(layerSpecification);
		application.PushOverlay(layer);
		application.RunFrame();
		CHECK_FALSE(FileSystem::Exists(layerSpecification.SettingsPath));

		changed = true;
		application.RunFrame();
		CHECK(FileSystem::IsFile(layerSpecification.SettingsPath));
		CHECK_FALSE(ImGui::GetIO().WantSaveIniSettings);

		changed = false;
		REQUIRE(FileSystem::Remove(layerSpecification.SettingsPath));
		application.PopOverlay(layer);
		delete layer;
		CHECK(FileSystem::IsFile(layerSpecification.SettingsPath));
	}

	const std::optional<std::string> settings = FileSystem::ReadFileText(layerSpecification.SettingsPath);
	REQUIRE(settings);
	CHECK(settings->find("[Window][Café ✓]") != std::string::npos);
	CHECK(settings->find("Pos=40,30") != std::string::npos);
	CHECK(settings->find("Size=120,80") != std::string::npos);

	// The next time, the window is where the file says, not where it would be the first time.
	ImVec2 position;
	ImVec2 size;
	{
		GraphicsFixture fixture(GetSpecification(320, 240));
		Application& application = fixture.GetApplication();

		application.PushLayer(new InterfaceLayer([&]
		{
			ImGui::SetNextWindowPos(ImVec2(150.0f, 100.0f), ImGuiCond_FirstUseEver);
			ImGui::SetNextWindowSize(ImVec2(60.0f, 60.0f), ImGuiCond_FirstUseEver);
			ImGui::Begin("Café ✓");
			position = ImGui::GetWindowPos();
			size = ImGui::GetWindowSize();
			ImGui::End();
		}));
		application.PushOverlay(new ImGuiLayer(layerSpecification));
		application.RunFrame();
	}
	CHECK(position.x == 40.0f);
	CHECK(position.y == 30.0f);
	CHECK(size.x == 120.0f);
	CHECK(size.y == 80.0f);
}

TEST_CASE("ImGui layers start without the arrangement of the windows when they cannot read it", "[imgui][imguilayer][renderer]")
{
	// A directory where the file should be.
	ImGuiLayerSpecification layerSpecification;
	layerSpecification.SettingsPath = CreateCleanDirectory("ImGuiLayer-UnreadableSettings") / "Settings.ini";
	REQUIRE(FileSystem::CreateDirectories(layerSpecification.SettingsPath));

	GraphicsFixture fixture(GetSpecification(64, 64));
	Application& application = fixture.GetApplication();

	ImVec2 position;
	application.PushLayer(new InterfaceLayer([&]
	{
		ImGui::SetNextWindowPos(ImVec2(10.0f, 20.0f), ImGuiCond_FirstUseEver);
		ImGui::Begin("Panel");
		position = ImGui::GetWindowPos();
		ImGui::End();
	}));

	const ScopedWarningCounter warnings;
	ImGuiLayer* layer = new ImGuiLayer(layerSpecification);
	application.PushOverlay(layer);
	CHECK(warnings.GetWarningCount() == 1);

	application.RunFrame();
	CHECK(position.x == 10.0f);
	CHECK(position.y == 20.0f);

	// Writing it fails as well, which FileSystem reports.
	fixture.ExpectErrors(1);
	application.PopOverlay(layer);
	delete layer;
	CHECK(FileSystem::IsDirectory(layerSpecification.SettingsPath));
}

TEST_CASE("ImGui layers that are attached again start again", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(128, 48));
	Application& application = fixture.GetApplication();

	application.PushLayer(new InterfaceLayer([]
	{
		ImGui::GetForegroundDrawList()->AddText(ImVec2(4.0f, 4.0f), IM_COL32_WHITE, "Strata");
	}));

	ImGuiLayer* layer = new ImGuiLayer();
	application.PushOverlay(layer);
	application.RunFrame();
	CHECK(CountLitPixels(Capture(layer->GetFramebuffer(), "ImGuiLayer-Attached"), { 0, 0 }, { 128, 48 }) > 40);

	application.PopOverlay(layer);
	CHECK(layer->GetContext() == nullptr);
	CHECK(layer->GetFramebuffer() == nullptr);

	application.PushOverlay(layer);
	REQUIRE(layer->GetContext() != nullptr);
	application.RunFrame();
	CHECK(CountLitPixels(Capture(layer->GetFramebuffer(), "ImGuiLayer-AttachedAgain"), { 0, 0 }, { 128, 48 }) > 40);
}

TEST_CASE("ImGui layers report failed checks of ImGui as failed asserts of the engine", "[imgui][imguilayer][renderer]")
{
	GraphicsFixture fixture(GetSpecification(32, 32));
	fixture.GetApplication().PushOverlay(new ImGuiLayer());

	fixture.ExpectErrors(1); // the failed check is logged
	CHECK_THROWS_AS(ReportImGuiAssertion("1 == 2", "imgui.cpp", 7), AssertionException);
}

TEST_CASE("ImGui layers do nothing without graphics", "[imgui][imguilayer]")
{
	ApplicationSpecification specification;
	specification.Name = "ImGuiLayerTests";
	specification.Headless = true;
	specification.EnableGraphics = false;
	specification.EnableScripting = false;
	specification.FixedTimestep = 1.0f / 60.0f;

	const ScopedErrorCounter errors;
	{
		Application application(specification);

		EventRecorder* recorder = new EventRecorder();
		application.PushLayer(recorder);
		bool rendered = false;
		application.PushLayer(new InterfaceLayer([&]
		{
			rendered = true;
		}));

		// Not even items are recorded, though the layer is asked to.
		ImGuiLayerSpecification imguiSpecification;
		imguiSpecification.RecordItems = true;
		ImGuiLayer* layer = new ImGuiLayer(imguiSpecification);
		application.PushOverlay(layer);
		application.RunFrame();
		CHECK_FALSE(rendered);
		CHECK(layer->GetContext() == nullptr);
		CHECK(layer->GetFramebuffer() == nullptr);
		CHECK_FALSE(layer->IsRecordingItems());
		CHECK(layer->GetItems().empty());

		// Events reach the layers below.
		Send<KeyPressedEvent>(application, Key::A, false);
		Send<MouseButtonPressedEvent>(application, Mouse::ButtonLeft);
		CHECK(recorder->GetTypes() == EventTypes{ EventType::KeyPressed, EventType::MouseButtonPressed });

		CHECK_THROWS_AS(layer->GetTextureID(Ref<Texture2D>()), AssertionException);
	}
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("ImGui layers give the window the cursor shapes that ImGui asks for", "[imgui][imguilayer][renderer][window]")
{
	ApplicationSpecification specification = GetSpecification(320, 200);
	specification.Headless = false;
	specification.WindowVisible = false;
	specification.VSync = false;

	const ScopedErrorCounter errors;
	{
		Application application(specification);
		if (!application.HasWindow())
		{
			if (!PlatformUtils::GetEnvironment("STRATA_REQUIRE_DISPLAY").empty())
				FAIL("No display is available and STRATA_REQUIRE_DISPLAY is set");

			SKIP("No display is available");
		}
		if (!application.HasGraphicsContext())
		{
			if (!PlatformUtils::GetEnvironment("STRATA_REQUIRE_GPU").empty())
				FAIL("No Vulkan 1.3 capable graphics device is available and STRATA_REQUIRE_GPU is set");

			SKIP("No Vulkan 1.3 capable graphics device is available");
		}

		ImGuiMouseCursor cursor = ImGuiMouseCursor_ResizeEW;
		application.PushLayer(new InterfaceLayer([&]
		{
			ImGui::SetMouseCursor(cursor);
		}));
		ImGuiLayer* layer = new ImGuiLayer();
		application.PushOverlay(layer);

		Window& window = application.GetWindow();
		application.RunFrame();
		CHECK(window.GetCursorShape() == CursorShape::ResizeEW);

		cursor = ImGuiMouseCursor_TextInput;
		application.RunFrame();
		CHECK(window.GetCursorShape() == CursorShape::TextInput);

		// Cursors that windows lack show as the arrow.
		cursor = ImGuiMouseCursor_Wait;
		application.RunFrame();
		CHECK(window.GetCursorShape() == CursorShape::Arrow);

		// A cursor that a game hides or captures is left alone.
		cursor = ImGuiMouseCursor_Hand;
		window.SetCursorMode(CursorMode::Hidden);
		application.RunFrame();
		CHECK(window.GetCursorShape() == CursorShape::Arrow);
		window.SetCursorMode(CursorMode::Normal);
		application.RunFrame();
		CHECK(window.GetCursorShape() == CursorShape::Hand);

		// The layer gives the arrow back when it goes.
		application.PopOverlay(layer);
		delete layer;
		CHECK(window.GetCursorShape() == CursorShape::Arrow);

		// The layer draws the size of the window.
		CHECK(application.GetDrawingSize() == glm::uvec2(application.GetGraphicsContext().GetWidth(), application.GetGraphicsContext().GetHeight()));
	}
	CHECK(errors.GetErrorCount() == 0);
}

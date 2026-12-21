#include "ScriptTestUtils.h"
#include "GraphicsTestUtils.h"

#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>

#include <catch2/catch_test_macros.hpp>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	Ref<PixelTexture> GetPixelTexture(const Entity& entity)
	{
		return std::dynamic_pointer_cast<PixelTexture>(entity.GetComponent<SpriteRendererComponent>().Texture.Get());
	}

}

TEST_CASE("Scripts make pixel textures and change their pixels", "[scripting][bindings][pixeltexture]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;
	REQUIRE_FALSE(Renderer::IsInitialized());

	Scene scene;
	const Entity entity = scene.CreateEntity("World");
	entity.AddComponent<SpriteRendererComponent>();
	REQUIRE(scene.OnRuntimeStart());

	// Without a GPU, the texture keeps its pixels in memory alone.
	CHECK(RunPython(R"py(
		import array
		import strata
		from strata import PixelTexture, SpriteRenderer, Vec2
		from strata_tests import check_raises

		assert PixelTexture.max_size() == 16384
		texture = PixelTexture(4, 3)
		assert (texture.width, texture.height) == (4, 3)

		# bytes, bytearray, memoryview and array, red, green, blue and alpha a texel.
		texture.fill((0, 0, 1, 1))
		texture.set_pixels(0, 0, 2, 1, bytes([255, 0, 0, 255, 0, 255, 0, 255]))
		texture.set_pixels(2, 0, 1, 1, bytearray([10, 20, 30, 128]))
		texture.set_pixels(3, 0, 1, 1, memoryview(bytes([0, 0, 0, 0, 1, 2, 3, 4]))[4:])
		texture.set_pixels(0, 2, 2, 1, array.array("I", [0xFF00FFFF, 0x80FFFFFF]))
		texture.set_pixels(0, 1, 0, 0, b"")

		# The sprite of the scene shows it, and is as large as it is.
		scene, = strata.scenes()
		sprite = scene.find_entity_by_name("World").get_component(SpriteRenderer)
		sprite.texture = texture
		sprite.pixels_per_unit = 2
		assert sprite.texture is texture and sprite.size == Vec2(2, 1.5)
		sprite.normal_map = texture
		assert sprite.normal_map is texture
		sprite.normal_map = None
		assert sprite.normal_map == ""
		sprite.texture = ""
		assert sprite.texture == "" and sprite.size == Vec2.ONE
		sprite.texture = texture

		check_raises(TypeError, None, PixelTexture, 1.5, 2)
		check_raises(ValueError, "width has to be from 1 to 16384, the most texels a texture can have across, not 0", PixelTexture, 0, 2)
		check_raises(ValueError, "height has to be from 1 to 16384, the most texels a texture can have across, not 16385", PixelTexture, 2, 16385)

		check_raises(ValueError, "the rectangle at 3, 0 of 2x1 texels does not lie within the texture of 4x3", texture.set_pixels, 3, 0, 2, 1, bytes(8))
		check_raises(ValueError, "the rectangle at -1, 0 of 1x1 texels does not lie within the texture of 4x3", texture.set_pixels, -1, 0, 1, 1, bytes(4))
		check_raises(ValueError, "the rectangle at 0, 0 of 1x-1 texels does not lie within the texture of 4x3", texture.set_pixels, 0, 0, 1, -1, bytes(4))
		check_raises(ValueError, "the rectangle at 0, 9223372036854775807 of 1x1 texels does not lie within the texture of 4x3",
			texture.set_pixels, 0, 2 ** 63 - 1, 1, 1, bytes(4))
		check_raises(ValueError, "pixels has 7 bytes, and 2x1 texels take 8: four a texel", texture.set_pixels, 0, 0, 2, 1, bytes(7))
		check_raises(TypeError, "pixels has to be bytes, a bytearray, a memoryview, an array or another object with the buffer protocol, not list",
			texture.set_pixels, 0, 0, 1, 1, [255, 0, 0, 255])
		check_raises(TypeError, "pixels has to be bytes, a bytearray, a memoryview, an array or another object with the buffer protocol, not str",
			texture.set_pixels, 0, 0, 1, 1, "abcd")
		check_raises(ValueError, "pixels has to lie in memory in one piece, as a memoryview of every other byte does not",
			texture.set_pixels, 0, 0, 1, 1, memoryview(bytes(8))[::2])
		# An object that refuses to lend its bytes for another reason says why itself.
		released = memoryview(bytes(4))
		released.release()
		check_raises(ValueError, "operation forbidden on released memoryview object", texture.set_pixels, 0, 0, 1, 1, released)
		class Refusing:
			def __buffer__(self, flags):
				raise BufferError("these bytes are not lent")
		check_raises(BufferError, "these bytes are not lent", texture.set_pixels, 0, 0, 1, 1, Refusing())
		class SteppedOnly:
			def __buffer__(self, flags):
				if flags == 0:
					raise BufferError("these bytes are lent with their steps only")
				return memoryview(bytes(4))
		check_raises(BufferError, "these bytes are lent with their steps only", texture.set_pixels, 0, 0, 1, 1, SteppedOnly())
		check_raises(TypeError, None, texture.set_pixels, 0.5, 0, 1, 1, bytes(4))

		check_raises(ValueError, "color has to be made of finite numbers, not Vec4(nan, 0, 0, 1)", texture.fill, (float("nan"), 0, 0, 1))
		check_raises(ValueError, "the parts of color have to be from 0 to 1, not (2, 0, 0, 1)", texture.fill, (2, 0, 0, 1))
		check_raises(TypeError, None, texture.fill, 5)
		check_raises(AttributeError, None, setattr, texture, "width", 5)

		# strata belongs to the thread of the script engine.
		import threading
		messages = []
		def work():
			try:
				texture.fill((1, 1, 1, 1))
			except RuntimeError as error:
				messages.append(str(error))
		thread = threading.Thread(target=work)
		thread.start()
		thread.join()
		assert messages == ["strata is used on the thread of the script engine only"], messages
	)py"));

	const Ref<PixelTexture> texture = GetPixelTexture(entity);
	REQUIRE(texture);
	CHECK(texture->GetHandle() == nullptr);
	CHECK(texture->GetPixel(0, 0) == PixelTexture::ToPixel(255, 0, 0));
	CHECK(texture->GetPixel(1, 0) == PixelTexture::ToPixel(0, 255, 0));
	CHECK(texture->GetPixel(2, 0) == PixelTexture::ToPixel(5, 10, 15, 128));
	CHECK(texture->GetPixel(3, 0) == PixelTexture::ToPixel(0, 0, 0, 4));
	CHECK(texture->GetPixel(0, 1) == PixelTexture::ToPixel(0, 0, 255));
	CHECK(texture->GetPixel(0, 2) == PixelTexture::ToPixel(255, 255, 0));
	CHECK(texture->GetPixel(1, 2) == PixelTexture::ToPixel(128, 128, 128, 128));
	CHECK(errors.GetErrorCount() == 0);
	scene.OnRuntimeStop();
}

TEST_CASE("Pixel textures that scripts change are drawn by sprites", "[scripting][bindings][pixeltexture]")
{
	ApplicationSpecification specification = GetHeadlessSpecification();
	specification.EnableScripting = false;
	GraphicsFixture graphics(specification);
	const ScopedScriptEngine engine;
	TestCanvas canvas;

	Scene scene;
	const Entity camera = scene.CreateEntity("Camera");
	camera.AddComponent<CameraComponent>().Camera.SetOrthographicSize(64.0f);
	const Entity entity = scene.CreateEntity("World");
	entity.GetComponent<TransformComponent>().Scale = { 32.0f, 32.0f };
	entity.AddComponent<SpriteRendererComponent>();
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import PixelTexture, SpriteRenderer

		texture = PixelTexture(2, 2)
		assert PixelTexture.max_size() <= 16384
		texture.fill((0, 1, 0, 1))
		# The top left texel red, the bottom right half transparent white.
		texture.set_pixels(0, 0, 1, 1, bytes([255, 0, 0, 255]))
		texture.set_pixels(1, 1, 1, 1, bytes([255, 255, 255, 128]))
		scene, = strata.scenes()
		scene.find_entity_by_name("World").get_component(SpriteRenderer).texture = texture
	)py"));

	REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));
	Image image = canvas.Capture("PixelTexture-Script");
	CHECK_PIXEL(image, -8.0f, 8.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.0f, 8.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -8.0f, -8.0f, 0, 255, 0, 255);
	// Half of the white over the background of the camera, which is dark grey (0.1).
	CHECK_PIXEL(image, 8.0f, -8.0f, 141, 141, 141, 255);

	// Changes of later frames reach the picture as well.
	CHECK(RunPython(R"py(
		import strata
		from strata import SpriteRenderer

		scene, = strata.scenes()
		scene.find_entity_by_name("World").get_component(SpriteRenderer).texture.set_pixels(1, 0, 1, 1, bytes([0, 0, 255, 255]))
	)py"));
	Renderer::EndFrame();
	REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));
	image = canvas.Capture("PixelTexture-ScriptChanged");
	CHECK_PIXEL(image, -8.0f, 8.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.0f, 8.0f, 0, 0, 255, 255);
	scene.OnRuntimeStop();
}

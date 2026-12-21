#include "stpch.h"
#include "Strata/Scripting/ScriptGlue.h"

#include "Strata/Renderer/PixelTexture.h"

#include <span>

namespace Strata {

	namespace {

		uint32_t ToSize(int64_t value, const char* name)
		{
			const uint32_t maxSize = Texture2D::GetMaxSize();
			if (value < 1 || value > (int64_t)maxSize)
				throw py::value_error(fmt::format("{0} has to be from 1 to {1}, the most texels a texture can have across, not {2}", name, maxSize, value));

			return (uint32_t)value;
		}

		Ref<PixelTexture> CreatePixelTexture(int64_t width, int64_t height)
		{
			RequireScriptThread();

			TextureSpecification specification;
			specification.Width = ToSize(width, "width");
			specification.Height = ToSize(height, "height");
			specification.Filter = TextureFilter::Nearest;
			specification.Wrap = TextureWrap::Clamp;
			specification.DebugName = "PixelTexture";

			Ref<PixelTexture> texture = PixelTexture::Create(specification);
			if (!texture)
				throw std::runtime_error(fmt::format("the GPU could not create a texture of {0}x{1} texels, and the log says why", width, height));

			return texture;
		}

		// The rectangle that a script names, which has to lie within the texture.
		void CheckRegion(const PixelTexture& texture, int64_t x, int64_t y, int64_t width, int64_t height)
		{
			const int64_t textureWidth = texture.GetWidth();
			const int64_t textureHeight = texture.GetHeight();
			if (x < 0 || y < 0 || width < 0 || height < 0 || x > textureWidth || y > textureHeight || width > textureWidth - x || height > textureHeight - y)
			{
				throw py::value_error(fmt::format("the rectangle at {0}, {1} of {2}x{3} texels does not lie within the texture of {4}x{5}",
					x, y, width, height, texture.GetWidth(), texture.GetHeight()));
			}
		}

		void SetPixels(PixelTexture& texture, int64_t x, int64_t y, int64_t width, int64_t height, const py::object& pixels)
		{
			RequireScriptThread();
			CheckRegion(texture, x, y, width, height);

			const BorrowedBuffer buffer(pixels, "pixels");
			const std::span<const uint8_t> bytes = buffer.GetBytes();
			const uint64_t expected = (uint64_t)width * (uint64_t)height * 4;
			if (bytes.size() != expected)
				throw py::value_error(fmt::format("pixels has {0} bytes, and {1}x{2} texels take {3}: four a texel", bytes.size(), width, height, expected));

			texture.SetPixels((uint32_t)x, (uint32_t)y, (uint32_t)width, (uint32_t)height, bytes);
		}

		void Fill(PixelTexture& texture, const glm::vec4& color)
		{
			RequireScriptThread();
			RequireFinite(color, "color");
			for (int channel = 0; channel < 4; channel++)
			{
				if (color[channel] < 0.0f || color[channel] > 1.0f)
					throw py::value_error(fmt::format("the parts of color have to be from 0 to 1, not ({0}, {1}, {2}, {3})", color.r, color.g, color.b, color.a));
			}

			texture.Fill(PixelTexture::ToPixel(color));
		}

	}

	BorrowedBuffer::BorrowedBuffer(const py::handle& object, const char* name)
	{
		if (!PyObject_CheckBuffer(object.ptr()))
		{
			throw py::type_error(fmt::format("{0} has to be bytes, a bytearray, a memoryview, an array or another object with the buffer protocol, not {1}",
				name, py::type::of(object).attr("__name__").cast<std::string>()));
		}

		// Bytes as they lie in memory, which they have to do in one piece.
		if (PyObject_GetBuffer(object.ptr(), &m_View, PyBUF_SIMPLE) == 0)
			return;

		// An object that lends its bytes only with gaps between them is refused for that. Any
		// other refusal, such as that of a memoryview that was released, is the object's own,
		// and goes on as the object raised it.
		const py::error_already_set refusal;
		Py_buffer strided{};
		if (PyObject_GetBuffer(object.ptr(), &strided, PyBUF_STRIDES) != 0)
		{
			PyErr_Clear();
			throw refusal;
		}
		const bool contiguous = PyBuffer_IsContiguous(&strided, 'C') != 0;
		PyBuffer_Release(&strided);
		if (contiguous)
			throw refusal;

		throw py::value_error(fmt::format("{0} has to lie in memory in one piece, as a memoryview of every other byte does not", name));
	}

	BorrowedBuffer::~BorrowedBuffer()
	{
		PyBuffer_Release(&m_View);
	}

	void BindTextures(py::module_& module)
	{
		py::class_<PixelTexture, Ref<PixelTexture>> texture(module, "PixelTexture",
			"A texture whose pixels scripts change while the game runs, such as a world drawn one texel a cell. A SpriteRenderer whose texture is set to it shows it; nothing of it is saved with the scene. The changes of a frame reach the GPU together, when the texture is drawn next.",
			py::is_final());
		texture.def(py::init(&CreatePixelTexture), py::arg("width"), py::arg("height"),
			"Makes a texture of width by height texels, each from 1 to max_size(), that is transparent black everywhere. It is drawn with sharp texels, which are not smoothed into one another. Raises RuntimeError when the GPU cannot make it, and the log says why.");
		texture.def_static("max_size", []()
		{
			RequireScriptThread();
			return Texture2D::GetMaxSize();
		}, "The most texels a texture can have across and down: what the GPU supports, up to 16384.");
		texture.def_property_readonly("width", [](const PixelTexture& pixels)
		{
			RequireScriptThread();
			return pixels.GetWidth();
		}, "The width in texels.");
		texture.def_property_readonly("height", [](const PixelTexture& pixels)
		{
			RequireScriptThread();
			return pixels.GetHeight();
		}, "The height in texels.");
		texture.def("set_pixels", &SetPixels, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("pixels"),
			"Replaces the texels of the rectangle at x, y of width by height texels, which has to lie within the texture; 0, 0 is the top left texel. pixels is bytes, a bytearray, a memoryview, an array or another object with the buffer protocol that holds four bytes for every texel, red, green, blue and alpha from 0 to 255, row by row from the top. Alpha is straight: the color is not multiplied by it. Raises ValueError when the rectangle is not within the texture, when pixels does not hold four bytes for every texel or its bytes are not in one piece, and the error of pixels itself when it does not lend its bytes.");
		texture.def("fill", &Fill, py::arg("color"), "Gives every texel a color: red, green, blue and alpha from 0 to 1.");
	}

}

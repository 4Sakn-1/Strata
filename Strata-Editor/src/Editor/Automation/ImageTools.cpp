#include "Editor/Automation/ImageTools.h"

#include "Editor/AssetFiles.h"
#include "Editor/Automation/EditorAutomation.h"
#include "Editor/EditorCamera.h"
#include "Editor/EditorLayer.h"
#include "Editor/EditorScene.h"
#include "Editor/ImportSettings.h"
#include "Editor/UI.h"
#include "Editor/ViewportPanel.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/Buffer.h>
#include <Strata/Core/Log.h>
#include <Strata/Math/Math.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace Strata {

	namespace {

		// The files that create_image writes.
		constexpr std::array<std::string_view, 1> c_ImageExtensions = { ".png" };

		// The size of the image that render_scene makes: the one that the arguments give, or
		// the shape of the window of the game, as large as an image can be.
		glm::uvec2 GetRenderSize(const Project& project, const Json& arguments)
		{
			const ProjectSpecification& specification = project.GetSpecification();
			const double windowWidth = (double)std::max<uint32_t>(specification.WindowWidth, 1);
			const double windowHeight = (double)std::max<uint32_t>(specification.WindowHeight, 1);
			const auto limit = [](double size)
			{
				return (uint32_t)std::clamp(std::round(size), 1.0, (double)ImageTools::MaxImageSize);
			};

			const bool hasWidth = arguments.contains("width");
			const bool hasHeight = arguments.contains("height");
			const uint32_t width = hasWidth ? arguments.at("width").get<uint32_t>() : 0;
			const uint32_t height = hasHeight ? arguments.at("height").get<uint32_t>() : 0;
			if (hasWidth && hasHeight)
				return { width, height };
			if (hasWidth)
				return { width, limit(width * windowHeight / windowWidth) };
			if (hasHeight)
				return { limit(height * windowWidth / windowHeight), height };

			const double scale = std::min(1.0, ImageTools::MaxImageSize / std::max(windowWidth, windowHeight));
			return { limit(windowWidth * scale), limit(windowHeight * scale) };
		}

		McpToolResult RenderScene(EditorLayer& editor, const Json& arguments)
		{
			if (!Renderer::IsInitialized())
				return McpToolResult::Error("The editor has no graphics device to draw with, and so makes no images.");

			glm::vec2 center = { 0.0f, 0.0f };
			float height = 0.0f;
			float rotation = 0.0f;
			glm::vec4 background = ViewportPanel::BackgroundColor;
			const Json* view = JsonUtils::FindObject(arguments, "view");
			if (view)
			{
				const std::optional<glm::vec2> viewCenter = JsonUtils::ToVec2(view->at("center"));
				if (!viewCenter)
					return McpToolResult::Error("'view.center' holds a number that is too large.");
				center = *viewCenter;

				// The schema keeps it to the heights that the view of the editor can have.
				height = (float)view->at("height").get<double>();

				// The schema keeps it to three numbers from 0 to 1, which a float holds.
				if (const Json* color = JsonUtils::Find(arguments, "background"))
					background = glm::vec4(JsonUtils::ToVec3(*color).value_or(glm::vec3(background)), 1.0f);
			}
			else if (arguments.contains("background"))
			{
				return McpToolResult::Error("'background' is for a 'view': through the camera, the scene is drawn on the background of the camera.");
			}

			Scene& scene = *editor.GetScene()->GetScene();
			const Entity camera = scene.GetPrimaryCameraEntity();
			if (!view && !camera)
				return McpToolResult::Error("The scene has no camera to be seen through: give one of its active entities a Camera that is Primary, or give 'view'.");

			const glm::uvec2 size = GetRenderSize(*editor.GetProject(), arguments);
			FramebufferSpecification specification;
			specification.Width = size.x;
			specification.Height = size.y;
			specification.DebugName = "render_scene";
			const Ref<Framebuffer> target = Framebuffer::Create(specification);
			if (!target)
				return McpToolResult::Error("The editor could not make an image of that size.");

			const float aspectRatio = (float)size.x / (float)size.y;
			if (view)
			{
				const float halfHeight = height * 0.5f;
				const float halfWidth = halfHeight * aspectRatio;
				const glm::mat4 projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -1.0f, 1.0f);
				target->Clear(background);
				if (!SceneRenderer::Render(scene, target, projection * glm::translate(glm::mat4(1.0f), { -center.x, -center.y, 0.0f })))
					return McpToolResult::Error("The scene could not be drawn.");
			}
			else
			{
				if (!SceneRenderer::Render(scene, target))
					return McpToolResult::Error("The scene could not be drawn.");

				// Where the camera is and how it is turned, as SceneRenderer takes them from its
				// transform: its scale is no part of the view.
				glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
				glm::vec2 scale = { 1.0f, 1.0f };
				Math::DecomposeTransform(camera.GetWorldTransform(), translation, rotation, scale);
				center = { translation.x, translation.y };
				height = camera.GetComponent<CameraComponent>().Camera.GetOrthographicSize();
			}

			Json result;
			result["width"] = size.x;
			result["height"] = size.y;
			Json& shown = result["view"];
			shown["center"] = JsonUtils::FromVec2(center);
			shown["width"] = JsonUtils::FromFloat(height * aspectRatio);
			shown["height"] = JsonUtils::FromFloat(height);
			shown["rotation"] = JsonUtils::FromFloat(rotation);
			shown["camera"] = view ? Json(nullptr) : JsonUtils::FromUUID(camera.GetUUID());
			return EditorAutomation::PictureResult(result, *target);
		}

		int GetHexDigit(char c)
		{
			if (c >= '0' && c <= '9')
				return c - '0';
			if (c >= 'a' && c <= 'f')
				return c - 'a' + 10;
			if (c >= 'A' && c <= 'F')
				return c - 'A' + 10;
			return -1;
		}

		// The color of text such as "#FF8000" or "#FF800080", with alpha, or no value.
		std::optional<glm::u8vec4> ParseColor(std::string_view text)
		{
			if (text.size() != 7 && text.size() != 9)
				return std::nullopt;
			if (text[0] != '#')
				return std::nullopt;

			glm::u8vec4 color = { 0, 0, 0, 255 };
			for (size_t channel = 0; 1 + channel * 2 < text.size(); channel++)
			{
				const int high = GetHexDigit(text[1 + channel * 2]);
				const int low = GetHexDigit(text[2 + channel * 2]);
				if (high < 0 || low < 0)
					return std::nullopt;
				color[(glm::length_t)channel] = (uint8_t)(high * 16 + low);
			}
			return color;
		}

		bool IsPrintableAscii(unsigned char c)
		{
			return c >= 0x20 && c < 0x7F;
		}

		std::string DescribeCharacter(unsigned char c)
		{
			if (IsPrintableAscii(c))
				return fmt::format("'{0}'", (char)c);
			return "a character that is no printable ASCII";
		}

		std::string DescribeLength(size_t characters)
		{
			return characters == 1 ? std::string("1 character") : fmt::format("{0} characters", characters);
		}

		// The pixels that the arguments of create_image give, or why they give none.
		std::optional<Image> CreatePixels(const Json& arguments, std::string& error)
		{
			const bool hasRows = arguments.contains("rows");
			if (hasRows == arguments.contains("fill"))
			{
				error = "Give the pixels either as 'rows' with a 'palette', or as one 'fill' color with a 'width' and a 'height'.";
				return std::nullopt;
			}

			if (!hasRows)
			{
				if (!arguments.contains("width") || !arguments.contains("height") || arguments.contains("palette"))
				{
					error = "'fill' takes a 'width' and a 'height', and no 'palette'.";
					return std::nullopt;
				}

				const std::string& fill = arguments.at("fill").get_ref<const std::string&>();
				const std::optional<glm::u8vec4> color = ParseColor(fill);
				if (!color)
				{
					error = fmt::format("'fill' is '{0}', which is no color: colors are written '#RRGGBB', or '#RRGGBBAA' with alpha.", fill);
					return std::nullopt;
				}

				Image image(arguments.at("width").get<uint32_t>(), arguments.at("height").get<uint32_t>());
				image.Fill(*color);
				return image;
			}

			if (!arguments.contains("palette") || arguments.contains("width") || arguments.contains("height"))
			{
				error = "'rows' takes a 'palette', and no 'width' or 'height': the rows say how large the image is.";
				return std::nullopt;
			}

			// The color of every character of the rows, by its code.
			std::array<std::optional<glm::u8vec4>, 128> colors;
			const Json& palette = arguments.at("palette");
			for (auto it = palette.begin(); it != palette.end(); ++it)
			{
				const std::string& key = it.key();
				if (key.size() != 1 || !IsPrintableAscii((unsigned char)key[0]))
				{
					error = fmt::format("'palette' names '{0}', which is not one printable ASCII character.", key);
					return std::nullopt;
				}

				const std::string& text = it.value().get_ref<const std::string&>();
				std::optional<glm::u8vec4>& color = colors[(unsigned char)key[0]];
				color = ParseColor(text);
				if (!color)
				{
					error = fmt::format("'palette.{0}' is '{1}', which is no color: colors are written '#RRGGBB', or '#RRGGBBAA' with alpha.", key, text);
					return std::nullopt;
				}
			}

			const Json& rows = arguments.at("rows");
			const size_t width = rows[0].get_ref<const std::string&>().size();
			Image image((uint32_t)width, (uint32_t)rows.size());
			for (size_t y = 0; y < rows.size(); y++)
			{
				// A character is a pixel, and one byte, once it has a color: the characters are
				// checked before the rows are measured in them.
				const std::string& row = rows[y].get_ref<const std::string&>();
				for (size_t x = 0; x < row.size(); x++)
				{
					const unsigned char c = (unsigned char)row[x];
					if (c >= colors.size() || !colors[c])
					{
						error = fmt::format("'rows[{0}]' holds {1} at {2}, which 'palette' has no color for.", y, DescribeCharacter(c), x);
						return std::nullopt;
					}
				}
				if (row.size() != width)
				{
					error = fmt::format("'rows[{0}]' has {1}, but 'rows[0]' has {2}: all rows are equally long.", y, DescribeLength(row.size()), DescribeLength(width));
					return std::nullopt;
				}

				for (size_t x = 0; x < width; x++)
					image.SetPixel((uint32_t)x, (uint32_t)y, *colors[(unsigned char)row[x]]);
			}
			return image;
		}

		Json DescribeTextureSettings(const ImportSettings::Texture& settings)
		{
			Json json;
			json["filter"] = settings.Filter ? JsonUtils::FromEnum(*settings.Filter, TextureFilterNames) : Json(nullptr);
			json["wrap"] = JsonUtils::FromEnum(settings.Wrap, TextureWrapNames);
			return json;
		}

		// Changes the import settings of the texture at @p path as the arguments 'filter' and
		// 'wrap' say. Returns the settings it has then, or no value after an error.
		std::optional<ImportSettings::Texture> ChangeTextureSettings(std::string_view path, const Json& arguments)
		{
			ImportSettings::TextureChange change;
			if (const Json* filter = JsonUtils::Find(arguments, "filter"))
				change.Filter = filter->is_null() ? std::optional<TextureFilter>() : JsonUtils::ToEnum(*filter, TextureFilterNames);
			if (const Json* wrap = JsonUtils::Find(arguments, "wrap"))
				change.Wrap = JsonUtils::ToEnum(*wrap, TextureWrapNames);
			return ImportSettings::ChangeTexture(path, change);
		}

		McpToolResult CreateImage(EditorLayer& editor, const Json& arguments)
		{
			const std::string& path = arguments.at("path").get_ref<const std::string&>();
			if (!UI::HasExtension(path, c_ImageExtensions))
				return McpToolResult::Error(fmt::format("'path' is '{0}', which is not the path of a PNG file: its name has to end in .png.", path));

			std::string error;
			const std::optional<Image> image = CreatePixels(arguments, error);
			if (!image)
				return McpToolResult::Error(error);

			const Buffer png = image->EncodePNG();
			if (!png)
				return McpToolResult::Error("The image could not be encoded as PNG.");
			const std::string written = editor.WriteAssetFile(path, std::span<const uint8_t>(png.Data(), (size_t)png.Size()));
			if (written.empty())
				return McpToolResult::Error(fmt::format("The image could not be written to '{0}'.", path));

			Json result;
			result["path"] = written;
			result["width"] = image->GetWidth();
			result["height"] = image->GetHeight();
			if (arguments.contains("filter") || arguments.contains("wrap"))
			{
				const std::optional<ImportSettings::Texture> settings = ChangeTextureSettings(written, arguments);
				if (!settings)
					return McpToolResult::Error(fmt::format("The image was written to '{0}', but its import settings could not be.", written));
				result.update(DescribeTextureSettings(*settings));
			}
			else
			{
				result.update(DescribeTextureSettings(ImportSettings::ReadTexture(written)));
			}
			return EditorAutomation::JsonResult(result);
		}

		McpToolResult SetTextureSettings(EditorLayer& editor, const Json& arguments)
		{
			const std::string& path = arguments.at("path").get_ref<const std::string&>();
			if (!UI::HasExtension(path, AssetFiles::TextureExtensions))
				return McpToolResult::Error(fmt::format("'path' is '{0}', which is not an image file that textures are read from.", path));
			if (!arguments.contains("filter") && !arguments.contains("wrap"))
				return McpToolResult::Error("Give 'filter', 'wrap' or both: they are what the call changes.");

			// Files that other programs made are found once the source looks again.
			const Ref<AssetSource>& source = editor.GetProject()->GetAssetSource();
			if (!source->Exists(path))
				AssetManager::Refresh();
			if (!source->Exists(path))
				return McpToolResult::Error(fmt::format("There is no file '{0}' in the assets.", path));

			const std::string canonical = source->GetCanonicalPath(path);
			const std::optional<ImportSettings::Texture> settings = ChangeTextureSettings(canonical, arguments);
			if (!settings)
				return McpToolResult::Error(fmt::format("The import settings of '{0}' could not be written.", canonical));

			Json result;
			result["path"] = canonical;
			result.update(DescribeTextureSettings(*settings));
			return EditorAutomation::JsonResult(result);
		}

	}

	void ImageTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		Json renderSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"width": { "type": "integer", "minimum": 1, "description": "Width of the image in pixels. Without it, the image has the shape of the window of the game." },
				"height": { "type": "integer", "minimum": 1, "description": "Height of the image in pixels." },
				"view": {
					"type": "object",
					"properties": {
						"center": { "type": "array", "items": { "type": "number" }, "minItems": 2, "maxItems": 2, "description": "[x, y] of the middle of the view in the world." },
						"height": { "type": "number", "description": "How many world units high the view is, within what the view of the editor can show. The width follows from the shape of the image." }
					},
					"required": [ "center", "height" ],
					"additionalProperties": false,
					"description": "What part of the world to show, as the view of the editor does, rather than what the primary camera sees: everything is drawn, whatever its Z."
				},
				"background": { "type": "array", "items": { "type": "number", "minimum": 0, "maximum": 1 }, "minItems": 3, "maxItems": 3, "description": "With 'view': [red, green, blue] of what the image shows where nothing is drawn. The background of the editor without it." }
			},
			"additionalProperties": false
		})json");
		renderSchema["properties"]["width"]["maximum"] = MaxImageSize;
		renderSchema["properties"]["height"]["maximum"] = MaxImageSize;
		Json& viewHeight = renderSchema["properties"]["view"]["properties"]["height"];
		viewHeight["minimum"] = JsonUtils::FromFloat(EditorCamera::MinSize);
		viewHeight["maximum"] = JsonUtils::FromFloat(EditorCamera::MaxSize);

		automation.AddTool({
			.Name = "render_scene",
			.Title = "Render scene",
			.Description =
				"Draws the scene that is open as a PNG image, to see what was made: as the game shows it, "
				"through the primary camera on its background, or the part of the world that 'view' says. "
				"Gives back the image after a text that says how large it is and what of the world it shows "
				"('view': the 'center', 'width' and 'height' in world units, the 'rotation' of the camera in "
				"radians and its id, or null for a view). Pixel (0, 0) is the top-left corner. The scene is "
				"drawn as it is, not as a running game would have moved it.",
			.InputSchema = std::move(renderSchema),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return RenderScene(editor, arguments);
			}
		});

		Json createSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"path": { "type": "string", "minLength": 1, "description": "Asset path of the PNG file to write, such as 'Textures/Ship.png'. A file there is replaced." },
				"rows": { "type": "array", "items": { "type": "string", "minLength": 1 }, "minItems": 1, "description": "The pixels as text: a string for every row from the top, all equally long, with a character for every pixel from the left, which 'palette' gives the color of." },
				"palette": { "type": "object", "additionalProperties": { "type": "string" }, "description": "The colors of the characters of 'rows', such as { '#': '#FF0000', '.': '#00000000' } with double quotes: '#RRGGBB', or '#RRGGBBAA' with alpha, where 00 is transparent." },
				"fill": { "type": "string", "description": "One color for every pixel, written as in 'palette', for an image as large as 'width' and 'height' say." },
				"width": { "type": "integer", "minimum": 1, "description": "Width of an image of the color 'fill', in pixels." },
				"height": { "type": "integer", "minimum": 1, "description": "Height of an image of the color 'fill', in pixels." },
				"filter": { "type": "string", "enum": [ "Nearest", "Linear" ], "description": "How the texture is sampled where it is drawn larger or smaller than it is: Nearest keeps the pixels sharp, as pixel art wants, and Linear blends them. Without it, the file keeps the filter of its import settings: the default filter of the project for a new file." },
				"wrap": { "type": "string", "enum": [ "Clamp", "Repeat" ], "description": "Repeat lets the texture repeat across a sprite (see Tiling of SpriteRenderer); Clamp does not. Without it, the file keeps the wrap of its import settings: Clamp for a new file." }
			},
			"required": [ "path" ],
			"additionalProperties": false
		})json");
		createSchema["properties"]["rows"]["maxItems"] = MaxImageSize;
		createSchema["properties"]["rows"]["items"]["maxLength"] = MaxImageSize;
		createSchema["properties"]["width"]["maximum"] = MaxImageSize;
		createSchema["properties"]["height"]["maximum"] = MaxImageSize;

		automation.AddTool({
			.Name = "create_image",
			.Title = "Create image",
			.Description =
				"Writes a PNG image into the assets, for sprites to draw: pixel art from rows of characters "
				"and a palette of their colors, or one color all over. Sprites without a texture are rectangles "
				"of their color already, which needs no image. Gives back the 'path' of the file, its 'width' "
				"and 'height', and its import settings 'filter' (null for the default of the project) and "
				"'wrap'.",
			.InputSchema = std::move(createSchema),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return CreateImage(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "set_texture_settings",
			.Title = "Set texture settings",
			.Description =
				"Changes the import settings of an image file of the assets, which say how textures made of "
				"it are sampled: the settings it is given, while the others keep their values. Gives back the "
				"'path' of the file and its settings 'filter' (null for the default of the project) and 'wrap'.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the image file." },
					"filter": { "type": [ "string", "null" ], "enum": [ "Nearest", "Linear", null ], "description": "Nearest keeps the pixels sharp where the texture is drawn larger or smaller than it is, as pixel art wants, and Linear blends them; null takes the default filter of the project." },
					"wrap": { "type": "string", "enum": [ "Clamp", "Repeat" ], "description": "Repeat lets the texture repeat across a sprite (see Tiling of SpriteRenderer); Clamp does not." }
				},
				"required": [ "path" ],
				"additionalProperties": false
			})json"),
			// The file of the import settings is written or deleted, which undo does not take back.
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return SetTextureSettings(editor, arguments);
			}
		});
	}

}

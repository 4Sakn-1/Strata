#pragma once

#include <Strata/Core/UUID.h>

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace Strata {

	class Scene;

	/// Widgets of the user interface of the editor, made of those of Dear ImGui. They draw into
	/// the window of ImGui that is open.
	namespace UI {

		/// What the editor drags from one place to another: an entity, given by its identifier
		/// (a UUID as 8 bytes), and an asset file, given by its asset path (UTF-8 text).
		inline constexpr const char* EntityPayload = "STRATA_ENTITY";
		inline constexpr const char* AssetPayload = "STRATA_ASSET";

		/// Starts a table of properties: a name on the left of every value. The functions
		/// below draw its rows, until EndProperties, which only follows when it returns true:
		/// false means that the table is not shown at all.
		bool BeginProperties();
		/// Ends the table that BeginProperties started, when it returned true.
		void EndProperties();

		/// Rows of a table of properties. Each returns true when the user changed the value.
		/// Numbers that are not finite are not taken: the value stays as it was then.
		///
		/// The fields of a row show no label of their own: their labels name the property,
		/// as "##Speed", or the property and a component of a vector, as "##Translation X", and
		/// the buttons beside them name it too, as "...##Texture". Tools and tests find the
		/// fields by these labels (see ImGuiItemRecorder::FindItem). Colors are the color fields
		/// of ImGui, whose channels it labels "##X", "##Y", "##Z" and "##W".
		bool Property(const char* label, bool& value);
		/// A whole number, which dragging changes by one for every ten pixels.
		bool Property(const char* label, int32_t& value);
		/// The same for a 64-bit number.
		bool Property(const char* label, int64_t& value);
		/// A number that dragging changes by @p speed for every pixel. With @p min below
		/// @p max, it stays between them.
		bool Property(const char* label, float& value, float speed = 0.05f, float min = 0.0f, float max = 0.0f);
		/// A number of double precision, which dragging changes by @p speed for every pixel,
		/// without limits.
		bool Property(const char* label, double& value, float speed = 0.05f);
		/// A vector, a field for each of its parts, which dragging changes by @p speed for every
		/// pixel.
		bool Property(const char* label, glm::vec2& value, float speed = 0.05f);
		/// The same with three parts.
		bool Property(const char* label, glm::vec3& value, float speed = 0.05f);
		/// The same with four parts.
		bool Property(const char* label, glm::vec4& value, float speed = 0.05f);
		/// Text that changes as it is typed.
		bool Property(const char* label, std::string& value);
		/// Text that changes once the user is done with it: on Enter, Tab or a click elsewhere.
		bool PropertyOnEnd(const char* label, std::string& value);
		/// Text of several lines, which changes as it is typed.
		bool PropertyMultiline(const char* label, std::string& value);
		/// An angle that is kept in radians and shown in degrees. With @p minDegrees below
		/// @p maxDegrees, it stays between them.
		bool PropertyAngle(const char* label, float& radians, float minDegrees = 0.0f, float maxDegrees = 0.0f);
		/// Colors with straight alpha.
		bool PropertyColor(const char* label, glm::vec3& color);
		/// The same with alpha, which the field shows as a bar.
		bool PropertyColor(const char* label, glm::vec4& color);
		/// One of a list of names: @p index is the place of the name chosen.
		bool PropertyCombo(const char* label, size_t& index, std::span<const std::string_view> names);
		/// One of the values that @p names lists, by their names.
		template<typename T, size_t N>
		bool PropertyEnum(const char* label, T& value, const std::pair<T, std::string_view> (&names)[N])
		{
			std::array<std::string_view, N> labels;
			size_t index = 0;
			for (size_t i = 0; i < N; i++)
			{
				labels[i] = names[i].second;
				if (names[i].first == value)
					index = i;
			}

			if (!PropertyCombo(label, index, labels))
				return false;

			value = names[index].first;
			return true;
		}
		/// The asset path of a file of the active project: chosen from a list of the files
		/// with one of @p extensions (with the dot, in lower case; none takes every file), or
		/// dropped on it. The empty path is none.
		bool PropertyAsset(const char* label, std::string& path, std::span<const std::string_view> extensions);
		/// Collision layers, one bit for each of the 32 there are.
		bool PropertyLayers(const char* label, uint32_t& layers);
		/// An entity of @p scene, which an entity of the hierarchy can be dropped on, or none:
		/// the null identifier.
		bool PropertyEntity(const char* label, UUID& entity, Scene& scene);

		/// The asset path of a file with one of @p extensions that is dropped on the last
		/// item. Empty when none is.
		std::string AcceptAssetDrop(std::span<const std::string_view> extensions);
		/// Whether the asset path @p path ends in one of @p extensions; none takes every path.
		bool HasExtension(std::string_view path, std::span<const std::string_view> extensions);

	}

}

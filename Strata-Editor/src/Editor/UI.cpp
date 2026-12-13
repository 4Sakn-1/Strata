#include "Editor/UI.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <glm/gtc/type_ptr.hpp>

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace Strata::UI {

	namespace {

		// Width of the column of names, in multiples of the size of the font.
		constexpr float c_NameColumnWidth = 8.5f;

		// Starts a row: the name on the left, and on the right the value, as wide as the
		// column, under an identifier made of the name. Returns the label of the field of the
		// value, which shows nothing and names the property: "##Translation".
		std::string BeginRow(const char* label)
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			ImGui::TableSetColumnIndex(1);
			ImGui::PushID(label);
			ImGui::SetNextItemWidth(-FLT_MIN);
			return std::string("##") + label;
		}

		void EndRow()
		{
			ImGui::PopID();
		}

		// The fields of the components of a vector side by side, each named after the property
		// and its component: "##Translation X".
		bool DragComponents(const std::string& field, float* values, int count, float speed)
		{
			constexpr const char* c_Components[] = { " X", " Y", " Z", " W" };
			bool changed = false;
			ImGui::BeginGroup();
			ImGui::PushMultiItemsWidths(count, ImGui::CalcItemWidth());
			for (int i = 0; i < count; i++)
			{
				if (i > 0)
					ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
				changed |= ImGui::DragFloat((field + c_Components[i]).c_str(), &values[i], speed, 0.0f, 0.0f, "%.3f");
				ImGui::PopItemWidth();
			}
			ImGui::EndGroup();
			return changed;
		}

		bool AreFinite(const float* values, size_t count)
		{
			return std::all_of(values, values + count, [](float value)
			{
				return std::isfinite(value);
			});
		}

		// Whether @p text contains @p filter, without regard to the case of ASCII letters.
		bool ContainsIgnoringCase(std::string_view text, std::string_view filter)
		{
			const auto lower = [](char c)
			{
				return (char)std::tolower((unsigned char)c);
			};
			return std::search(text.begin(), text.end(), filter.begin(), filter.end(), [&](char a, char b)
			{
				return lower(a) == lower(b);
			}) != text.end();
		}

		// Tells the tools that find items by their labels (see ImGuiItemRecorder) the label of
		// the item @p id, for widgets of ImGui that do not tell it themselves, as combos.
		void ReportLabel(ImGuiID id, const char* label, ImGuiItemStatusFlags flags)
		{
			ImGuiContext& g = *ImGui::GetCurrentContext();
			IMGUI_TEST_ENGINE_ITEM_INFO(id, label, flags);
		}

		// A small square button on the same line as what came before it.
		bool InlineButton(const char* label)
		{
			ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
			return ImGui::Button(label, ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
		}

		// The width left for a field that is followed by @p buttons inline buttons.
		float GetFieldWidth(int buttons)
		{
			const float button = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
			return std::max(1.0f, ImGui::GetContentRegionAvail().x - button * (float)buttons);
		}

		std::string DescribeLayers(uint32_t layers)
		{
			if (layers == 0xFFFFFFFFu)
				return "Everything";
			if (layers == 0)
				return "Nothing";
			if (std::has_single_bit(layers))
				return "Layer " + std::to_string(std::countr_zero(layers));
			return std::to_string(std::popcount(layers)) + " layers";
		}

	}

	bool BeginProperties()
	{
		if (!ImGui::BeginTable("##Properties", 2, ImGuiTableFlags_SizingStretchProp))
			return false;

		ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * c_NameColumnWidth);
		ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
		return true;
	}

	void EndProperties()
	{
		ImGui::EndTable();
	}

	bool Property(const char* label, bool& value)
	{
		const std::string field = BeginRow(label);
		const bool changed = ImGui::Checkbox(field.c_str(), &value);
		EndRow();
		return changed;
	}

	bool Property(const char* label, int32_t& value)
	{
		const std::string field = BeginRow(label);
		const bool changed = ImGui::DragInt(field.c_str(), &value, 0.1f);
		EndRow();
		return changed;
	}

	bool Property(const char* label, int64_t& value)
	{
		const std::string field = BeginRow(label);
		const bool changed = ImGui::DragScalar(field.c_str(), ImGuiDataType_S64, &value, 0.1f);
		EndRow();
		return changed;
	}

	bool Property(const char* label, float& value, float speed, float min, float max)
	{
		const std::string field = BeginRow(label);
		float edited = value;
		const bool changed = ImGui::DragFloat(field.c_str(), &edited, speed, min, max, "%.3f", min < max ? ImGuiSliderFlags_AlwaysClamp : 0);
		EndRow();

		if (!changed || !std::isfinite(edited))
			return false;

		value = edited;
		return true;
	}

	bool Property(const char* label, double& value, float speed)
	{
		const std::string field = BeginRow(label);
		double edited = value;
		const bool changed = ImGui::DragScalar(field.c_str(), ImGuiDataType_Double, &edited, speed, nullptr, nullptr, "%.3f");
		EndRow();

		if (!changed || !std::isfinite(edited))
			return false;

		value = edited;
		return true;
	}

	bool Property(const char* label, glm::vec2& value, float speed)
	{
		const std::string field = BeginRow(label);
		glm::vec2 edited = value;
		const bool changed = DragComponents(field, glm::value_ptr(edited), 2, speed);
		EndRow();

		if (!changed || !AreFinite(glm::value_ptr(edited), 2))
			return false;

		value = edited;
		return true;
	}

	bool Property(const char* label, glm::vec3& value, float speed)
	{
		const std::string field = BeginRow(label);
		glm::vec3 edited = value;
		const bool changed = DragComponents(field, glm::value_ptr(edited), 3, speed);
		EndRow();

		if (!changed || !AreFinite(glm::value_ptr(edited), 3))
			return false;

		value = edited;
		return true;
	}

	bool Property(const char* label, glm::vec4& value, float speed)
	{
		const std::string field = BeginRow(label);
		glm::vec4 edited = value;
		const bool changed = DragComponents(field, glm::value_ptr(edited), 4, speed);
		EndRow();

		if (!changed || !AreFinite(glm::value_ptr(edited), 4))
			return false;

		value = edited;
		return true;
	}

	bool Property(const char* label, std::string& value)
	{
		const std::string field = BeginRow(label);
		const bool changed = ImGui::InputText(field.c_str(), &value);
		EndRow();
		return changed;
	}

	bool PropertyOnEnd(const char* label, std::string& value)
	{
		const std::string field = BeginRow(label);
		std::string edited = value;
		ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputText, false);
		const bool changed = ImGui::InputText(field.c_str(), &edited);
		ImGui::PopItemFlag();
		EndRow();

		if (!changed || edited == value)
			return false;

		value = std::move(edited);
		return true;
	}

	bool PropertyMultiline(const char* label, std::string& value)
	{
		const std::string field = BeginRow(label);
		const bool changed = ImGui::InputTextMultiline(field.c_str(), &value, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4.0f + ImGui::GetStyle().FramePadding.y * 2.0f));
		EndRow();
		return changed;
	}

	bool PropertyAngle(const char* label, float& radians, float minDegrees, float maxDegrees)
	{
		float degrees = glm::degrees(radians);
		if (!Property(label, degrees, 0.5f, minDegrees, maxDegrees))
			return false;

		radians = glm::radians(degrees);
		return true;
	}

	bool PropertyColor(const char* label, glm::vec3& color)
	{
		const std::string field = BeginRow(label);
		glm::vec3 edited = color;
		const bool changed = ImGui::ColorEdit3(field.c_str(), glm::value_ptr(edited));
		EndRow();

		if (!changed || !AreFinite(glm::value_ptr(edited), 3))
			return false;

		color = edited;
		return true;
	}

	bool PropertyColor(const char* label, glm::vec4& color)
	{
		const std::string field = BeginRow(label);
		glm::vec4 edited = color;
		const bool changed = ImGui::ColorEdit4(field.c_str(), glm::value_ptr(edited), ImGuiColorEditFlags_AlphaBar);
		EndRow();

		if (!changed || !AreFinite(glm::value_ptr(edited), 4))
			return false;

		color = edited;
		return true;
	}

	bool PropertyCombo(const char* label, size_t& index, std::span<const std::string_view> names)
	{
		const std::string field = BeginRow(label);
		bool changed = false;
		const std::string preview = index < names.size() ? std::string(names[index]) : std::string();
		const ImGuiID id = ImGui::GetID(field.c_str());
		const bool open = ImGui::BeginCombo(field.c_str(), preview.c_str());
		ReportLabel(id, field.c_str(), ImGuiItemStatusFlags_Openable | (open ? ImGuiItemStatusFlags_Opened : ImGuiItemStatusFlags_None));
		if (open)
		{
			for (size_t i = 0; i < names.size(); i++)
			{
				ImGui::PushID((int)i);
				const bool selected = i == index;
				if (ImGui::Selectable(std::string(names[i]).c_str(), selected) && !selected)
				{
					index = i;
					changed = true;
				}
				if (selected)
					ImGui::SetItemDefaultFocus();
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		EndRow();
		return changed;
	}

	bool PropertyAsset(const char* label, std::string& path, std::span<const std::string_view> extensions)
	{
		const std::string field = BeginRow(label);
		bool changed = false;

		std::string shown = path.empty() ? std::string("None") : path;
		ImGui::SetNextItemWidth(GetFieldWidth(2));
		ImGui::InputText(field.c_str(), &shown, ImGuiInputTextFlags_ReadOnly);
		if (std::string dropped = AcceptAssetDrop(extensions); !dropped.empty() && dropped != path)
		{
			path = std::move(dropped);
			changed = true;
		}
		if (ImGui::IsItemHovered() && !path.empty())
			ImGui::SetTooltip("%s", path.c_str());

		if (InlineButton(("..." + field).c_str()))
			ImGui::OpenPopup("##Choose");
		if (InlineButton(("x" + field).c_str()) && !path.empty())
		{
			path.clear();
			changed = true;
		}

		if (ImGui::BeginPopup("##Choose"))
		{
			static std::string s_Filter;
			if (ImGui::IsWindowAppearing())
			{
				s_Filter.clear();
				ImGui::SetKeyboardFocusHere();
			}
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18.0f);
			ImGui::InputTextWithHint("##Filter", "Filter", &s_Filter);

			if (ImGui::Selectable("None", path.empty()) && !path.empty())
			{
				path.clear();
				changed = true;
			}

			if (const Ref<AssetSource>& source = AssetManager::GetSource())
			{
				for (const std::string& file : source->List())
				{
					if (!HasExtension(file, extensions) || !ContainsIgnoringCase(file, s_Filter))
						continue;

					const bool selected = AssetPath::Equals(file, path);
					if (ImGui::Selectable(file.c_str(), selected) && !selected)
					{
						path = file;
						changed = true;
					}
				}
			}
			ImGui::EndPopup();
		}

		EndRow();
		return changed;
	}

	bool PropertyLayers(const char* label, uint32_t& layers)
	{
		const std::string field = BeginRow(label);
		bool changed = false;

		if (ImGui::Button((DescribeLayers(layers) + field).c_str(), ImVec2(-FLT_MIN, 0.0f)))
			ImGui::OpenPopup("##Layers");

		if (ImGui::BeginPopup("##Layers"))
		{
			if (ImGui::Button("Everything") && layers != 0xFFFFFFFFu)
			{
				layers = 0xFFFFFFFFu;
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::Button("Nothing") && layers != 0)
			{
				layers = 0;
				changed = true;
			}

			if (ImGui::BeginTable("##Bits", 4))
			{
				for (uint32_t bit = 0; bit < 32; bit++)
				{
					ImGui::TableNextColumn();
					bool set = (layers & (1u << bit)) != 0;
					const std::string name = "Layer " + std::to_string(bit);
					if (ImGui::Checkbox(name.c_str(), &set))
					{
						layers ^= 1u << bit;
						changed = true;
					}
				}
				ImGui::EndTable();
			}
			ImGui::EndPopup();
		}

		EndRow();
		return changed;
	}

	bool PropertyEntity(const char* label, UUID& entity, Scene& scene)
	{
		const std::string field = BeginRow(label);
		bool changed = false;

		std::string shown = "None";
		if (entity != UUID::Null())
		{
			const Entity found = scene.FindEntity(entity);
			shown = found ? found.GetName() : std::string("Missing");
		}
		ImGui::Button((shown + field).c_str(), ImVec2(GetFieldWidth(1), 0.0f));

		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EntityPayload); payload && payload->DataSize == sizeof(uint64_t))
			{
				uint64_t value = 0;
				std::memcpy(&value, payload->Data, sizeof(value));
				if (scene.FindEntity(UUID(value)) && UUID(value) != entity)
				{
					entity = UUID(value);
					changed = true;
				}
			}
			ImGui::EndDragDropTarget();
		}

		if (InlineButton(("x" + field).c_str()) && entity != UUID::Null())
		{
			entity = UUID::Null();
			changed = true;
		}

		EndRow();
		return changed;
	}

	std::string AcceptAssetDrop(std::span<const std::string_view> extensions)
	{
		if (!ImGui::BeginDragDropTarget())
			return {};

		std::string result;
		if (const ImGuiPayload* peek = ImGui::AcceptDragDropPayload(AssetPayload, ImGuiDragDropFlags_AcceptPeekOnly))
		{
			const std::string path((const char*)peek->Data, (size_t)peek->DataSize);
			if (HasExtension(path, extensions) && ImGui::AcceptDragDropPayload(AssetPayload))
				result = path;
		}
		ImGui::EndDragDropTarget();
		return result;
	}

	bool HasExtension(std::string_view path, std::span<const std::string_view> extensions)
	{
		if (extensions.empty())
			return true;

		const std::string extension = AssetPath::GetExtension(path);
		return std::find(extensions.begin(), extensions.end(), extension) != extensions.end();
	}

}

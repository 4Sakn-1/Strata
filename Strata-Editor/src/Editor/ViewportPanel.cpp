#include "Editor/ViewportPanel.h"

#include "Editor/AssetFiles.h"
#include "Editor/EditorScene.h"
#include "Editor/ScenePicking.h"
#include "Editor/Shortcuts.h"
#include "Editor/UI.h"

#include <Strata/Core/Application.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Renderer2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	namespace {

		// The lines of the grid are a power of ten of world units apart, and at least this
		// many pixels; every tenth is a major line.
		constexpr float c_MinGridSpacing = 12.0f;
		// More lines than this in one direction can only come from values that floats no
		// longer tell apart, far from the origin; such a grid is not drawn.
		constexpr int64_t c_MaxGridLines = 1000;
		// Widths of the lines of the panel and the size of the mark of a selected entity that
		// draws nothing, in pixels.
		constexpr float c_LineWidth = 1.0f;
		constexpr float c_SelectionWidth = 2.0f;
		constexpr float c_MarkSize = 12.0f;
		// How long the arrows of the handles are, in multiples of the size of the font.
		constexpr float c_GizmoSize = 6.0f;

		// What can be dropped on the view: textures, which become sprites, and prefabs.
		constexpr auto c_DropExtensions = []
		{
			std::array<std::string_view, AssetFiles::TextureExtensions.size() + AssetFiles::PrefabExtensions.size()> extensions;
			const auto next = std::copy(AssetFiles::TextureExtensions.begin(), AssetFiles::TextureExtensions.end(), extensions.begin());
			std::copy(AssetFiles::PrefabExtensions.begin(), AssetFiles::PrefabExtensions.end(), next);
			return extensions;
		}();

		// The shape of the window of the game, which the cameras of the scene fit their view to.
		float GetGameAspectRatio()
		{
			if (const Ref<Project>& project = Project::GetActive())
			{
				const ProjectSpecification& settings = project->GetSpecification();
				if (settings.WindowWidth > 0 && settings.WindowHeight > 0)
					return (float)settings.WindowWidth / (float)settings.WindowHeight;
			}
			return 16.0f / 9.0f;
		}

		// The lines of the grid across one direction of the view, from @p min to @p max, at
		// the given spacing: the lines that are drawn, by their number from the origin.
		bool GetGridRange(float min, float max, float spacing, int64_t& first, int64_t& last)
		{
			const double low = std::floor((double)min / spacing);
			const double high = std::ceil((double)max / spacing);
			if (!std::isfinite(low) || !std::isfinite(high) || high - low > (double)c_MaxGridLines)
				return false;

			first = (int64_t)low;
			last = (int64_t)high;
			return true;
		}

		// The world transforms of the active entities with a camera, gone through without
		// recursion as hierarchies can be deeper than the call stack.
		std::vector<std::pair<const CameraComponent*, glm::mat4>> GetActiveCameras(Scene& scene)
		{
			struct Visit
			{
				Entity Handle;
				glm::mat4 ParentTransform = glm::mat4(1.0f);
			};

			std::vector<std::pair<const CameraComponent*, glm::mat4>> cameras;
			std::vector<Visit> pending;
			for (const Entity root : scene.GetRootEntities())
				pending.push_back({ root });

			while (!pending.empty())
			{
				const Visit visit = pending.back();
				pending.pop_back();
				if (!visit.Handle.IsActive())
					continue;

				const glm::mat4 transform = visit.ParentTransform * visit.Handle.GetComponent<TransformComponent>().GetTransform();
				if (const CameraComponent* camera = visit.Handle.TryGetComponent<CameraComponent>())
					cameras.emplace_back(camera, transform);

				for (const Entity child : visit.Handle.GetChildren())
					pending.push_back({ child, transform });
			}
			return cameras;
		}

	}

	void ViewportPanel::OnUpdate(EditorScene& scene)
	{
		const glm::vec2 size = glm::floor(m_ViewMax - m_ViewMin);
		if (size.x < 1.0f || size.y < 1.0f || !Application::Get().HasGraphicsContext())
			return;

		const uint32_t width = (uint32_t)size.x;
		const uint32_t height = (uint32_t)size.y;
		if (!m_Framebuffer)
		{
			FramebufferSpecification specification;
			specification.Width = width;
			specification.Height = height;
			specification.DebugName = "Viewport";
			// Without a framebuffer, which said why, the scene is not seen.
			m_Framebuffer = Framebuffer::Create(specification);
			if (!m_Framebuffer)
				return;
		}

		m_Framebuffer->Resize(width, height);
		m_Camera.SetViewportSize(width, height);

		m_Framebuffer->Clear(BackgroundColor);
		DrawGrid();
		SceneRenderer::Render(*scene.GetScene(), m_Framebuffer, m_Camera.GetViewProjection());
		DrawOverlays(scene);
	}

	void ViewportPanel::OnImGuiRender(EditorScene& scene, ImGuiLayer& imguiLayer, bool& open)
	{
		// A drag of the handles ends when the view it began in is not shown.
		if (!DrawView(scene, imguiLayer, open))
			m_Gizmo.End(scene);
	}

	bool ViewportPanel::DrawView(EditorScene& scene, ImGuiLayer& imguiLayer, bool& open)
	{
		m_ViewMax = m_ViewMin;
		if (!open)
			return false;

		// The wheel of the mouse zooms instead of scrolling.
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		const bool visible = ImGui::Begin(Title, &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();
		if (!visible)
		{
			ImGui::End();
			return false;
		}

		const ImVec2 position = ImGui::GetCursorScreenPos();
		const ImVec2 available = ImGui::GetContentRegionAvail();
		m_ViewMin = glm::vec2(position);
		m_ViewMax = m_ViewMin + glm::max(glm::vec2(available), glm::vec2(0.0f));
		if (available.x < 1.0f || available.y < 1.0f)
		{
			ImGui::End();
			return false;
		}

		// What OnUpdate drew, which is as large as the panel was then: the same size, unless
		// the panel has just changed its size.
		if (m_Framebuffer)
		{
			const ImVec2 imageSize((float)m_Framebuffer->GetWidth(), (float)m_Framebuffer->GetHeight());
			ImGui::Image(imguiLayer.GetTextureID(m_Framebuffer), imageSize);
		}

		// The buttons come before the view, which leaves the mouse to them where they are.
		DrawToolbar(m_ViewMin);
		ImGui::SetCursorScreenPos(position);
		HandleMouse(scene);

		ImGui::End();
		return true;
	}

	void ViewportPanel::DrawToolbar(const glm::vec2& corner)
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		ImGui::SetCursorScreenPos(ImVec2(corner.x + style.ItemSpacing.x, corner.y + style.ItemSpacing.y));
		for (size_t i = 0; i < Tools.size(); i++)
		{
			const Tool& tool = Tools[i];
			if (i > 0)
				ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);

			const bool chosen = m_Gizmo.GetMode() == tool.Mode;
			if (chosen)
				ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonActive]);
			if (ImGui::Button(tool.Name))
				m_Gizmo.SetMode(tool.Mode);
			if (chosen)
				ImGui::PopStyleColor();
			ImGui::SetItemTooltip("%s (%s)", tool.Name, Shortcuts::GetText(tool.Key).c_str());
		}
	}

	void ViewportPanel::HandleMouse(EditorScene& scene)
	{
		// The mouse over the view: a button that takes all three buttons of the mouse.
		ImGui::InvisibleButton("##View", ImVec2(m_ViewMax.x - m_ViewMin.x, m_ViewMax.y - m_ViewMin.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 mouse = glm::vec2(io.MousePos) - m_ViewMin;
		const bool hovered = ImGui::IsItemHovered();
		const bool held = ImGui::IsItemActive();
		if (hovered && io.MouseWheel != 0.0f)
			m_Camera.Zoom(io.MouseWheel, mouse);
		if (held && (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)))
			m_Camera.Pan(glm::vec2(io.MouseDelta));

		// The handles of the selected entity come before what is under them. A drag goes on
		// while the left button is down, and takes the mouse where it was let go too.
		m_Gizmo.SetSize(ImGui::GetFontSize() * c_GizmoSize);
		const Entity selected = scene.GetSelectedEntity();
		TransformGizmo::Handle highlighted = TransformGizmo::Handle::None;
		if (m_Gizmo.IsDragging())
		{
			const bool dragging = held && ImGui::IsMouseDown(ImGuiMouseButton_Left);
			if (dragging || ImGui::IsItemDeactivated())
				m_Gizmo.Drag(scene, m_Camera, mouse, io.KeyCtrl, GetGridSpacing());
			if (!dragging)
				m_Gizmo.End(scene);
			highlighted = m_Gizmo.GetHeldHandle();
		}
		else if (selected && hovered)
		{
			highlighted = m_Gizmo.HitTest(selected, m_Camera, mouse);
		}

		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			if (highlighted != TransformGizmo::Handle::None)
				m_Gizmo.Begin(scene, selected, highlighted, m_Camera, mouse);
			else
				scene.SelectEntity(PickEntity(*scene.GetScene(), m_Camera.ViewportToWorld(mouse)));
		}
		if (highlighted != TransformGizmo::Handle::None)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

		AcceptDrops(scene, mouse);

		if (const Entity shown = scene.GetSelectedEntity())
			m_Gizmo.Draw(*ImGui::GetWindowDrawList(), m_ViewMin, shown, m_Camera, highlighted);
	}

	void ViewportPanel::AcceptDrops(EditorScene& scene, const glm::vec2& point)
	{
		const std::string path = UI::AcceptAssetDrop(c_DropExtensions);
		if (path.empty())
			return;

		const glm::vec2 position = m_Camera.ViewportToWorld(point);
		if (UI::HasExtension(path, AssetFiles::PrefabExtensions))
			scene.InstantiatePrefab(path, position);
		else
			scene.CreateSprite(path, position);
	}

	void ViewportPanel::FrameSelection(EditorScene& scene)
	{
		const Entity selected = scene.GetSelectedEntity();
		if (!selected)
			return;

		const glm::mat4 transform = selected.GetWorldTransform();
		const std::optional<EntityBounds> bounds = GetDrawBounds(selected);
		if (!bounds)
		{
			m_Camera.SetPosition(glm::vec2(transform[3]));
			return;
		}

		// The corners of the bounds in the world, which a turned entity turns along.
		glm::vec2 min(std::numeric_limits<float>::max());
		glm::vec2 max(std::numeric_limits<float>::lowest());
		for (const glm::vec2 corner : { bounds->Min, glm::vec2(bounds->Max.x, bounds->Min.y), bounds->Max, glm::vec2(bounds->Min.x, bounds->Max.y) })
		{
			const glm::vec2 world(transform * glm::vec4(corner, 0.0f, 1.0f));
			min = glm::min(min, world);
			max = glm::max(max, world);
		}
		m_Camera.Frame(min, max);
	}

	float ViewportPanel::GetGridSpacing() const
	{
		return std::pow(10.0f, std::ceil(std::log10(c_MinGridSpacing * m_Camera.GetUnitsPerPixel())));
	}

	void ViewportPanel::DrawGrid() const
	{
		const float unitsPerPixel = m_Camera.GetUnitsPerPixel();
		const float spacing = GetGridSpacing();
		const glm::vec2 topLeft = m_Camera.ViewportToWorld({ 0.0f, 0.0f });
		const glm::vec2 bottomRight = m_Camera.ViewportToWorld(glm::vec2(m_Camera.GetViewportSize()));
		const float width = c_LineWidth * unitsPerPixel;

		Renderer2D::BeginScene(m_Framebuffer, m_Camera.GetViewProjection());

		int64_t first = 0;
		int64_t last = 0;
		if (GetGridRange(topLeft.x, bottomRight.x, spacing, first, last))
		{
			for (int64_t line = first; line <= last; line++)
			{
				const float x = (float)line * spacing;
				const glm::vec4& color = line == 0 ? YAxisColor : (line % 10 == 0 ? MajorGridColor : GridColor);
				Renderer2D::DrawLine({ x, bottomRight.y, 0.0f }, { x, topLeft.y, 0.0f }, color, width);
			}
		}

		if (GetGridRange(bottomRight.y, topLeft.y, spacing, first, last))
		{
			for (int64_t line = first; line <= last; line++)
			{
				const float y = (float)line * spacing;
				const glm::vec4& color = line == 0 ? XAxisColor : (line % 10 == 0 ? MajorGridColor : GridColor);
				Renderer2D::DrawLine({ topLeft.x, y, 0.0f }, { bottomRight.x, y, 0.0f }, color, width);
			}
		}

		Renderer2D::EndScene();
	}

	void ViewportPanel::DrawOverlays(EditorScene& scene) const
	{
		const float unitsPerPixel = m_Camera.GetUnitsPerPixel();
		Renderer2D::BeginScene(m_Framebuffer, m_Camera.GetViewProjection());

		// What the cameras of the scene show of the window of the game.
		const float aspectRatio = GetGameAspectRatio();
		for (const auto& [camera, transform] : GetActiveCameras(*scene.GetScene()))
		{
			const float height = camera->Camera.GetOrthographicSize();
			const glm::mat4 view = glm::inverse(SceneRenderer::GetViewMatrix(transform));
			Renderer2D::DrawRect(view * glm::scale(glm::mat4(1.0f), { height * aspectRatio, height, 1.0f }), CameraColor, c_LineWidth * unitsPerPixel);
		}

		if (const Entity selected = scene.GetSelectedEntity())
		{
			const glm::mat4 transform = selected.GetWorldTransform();
			if (const std::optional<EntityBounds> bounds = GetDrawBounds(selected))
			{
				const glm::vec2 center = (bounds->Min + bounds->Max) * 0.5f;
				const glm::vec2 size = bounds->Max - bounds->Min;
				const glm::mat4 outline = transform * glm::translate(glm::mat4(1.0f), { center, 0.0f }) * glm::scale(glm::mat4(1.0f), { size, 1.0f });
				Renderer2D::DrawRect(outline, SelectionColor, c_SelectionWidth * unitsPerPixel);
			}
			else
			{
				const float size = c_MarkSize * unitsPerPixel;
				Renderer2D::DrawRect(glm::vec3(transform[3]), { size, size }, SelectionColor, c_SelectionWidth * unitsPerPixel);
			}
		}

		Renderer2D::EndScene();
	}

}

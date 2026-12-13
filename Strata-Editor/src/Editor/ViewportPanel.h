#pragma once

#include "Editor/EditorCamera.h"
#include "Editor/Shortcuts.h"
#include "Editor/TransformGizmo.h"

#include <Strata/Core/Base.h>

#include <glm/glm.hpp>

#include <array>

namespace Strata {

	class EditorScene;
	class Framebuffer;
	class ImGuiLayer;

	/// The window of the editor that shows the scene through a camera of its own, over a grid
	/// of world units, with the frames of the cameras of the scene and the outline of the
	/// selected entity. The wheel of the mouse zooms where the mouse is, the right and the
	/// middle button drag the view, and the left button selects what it clicks on, or takes
	/// hold of the handles of the selected entity (see TransformGizmo), whose tool the
	/// buttons in the corner choose. Holding Ctrl snaps what the handles do.
	///
	/// Textures dropped on the view become sprites where they are dropped, and prefabs are
	/// put there (see EditorScene::CreateSprite and EditorScene::InstantiatePrefab).
	class ViewportPanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Viewport";

		/// A tool of the buttons in the corner of the view: what the handles do with it, the
		/// name of its button and its key.
		struct Tool
		{
			TransformGizmo::Mode Mode;
			const char* Name;
			ImGuiKeyChord Key;
		};

		/// The tools, in the order of their buttons.
		static constexpr std::array<Tool, 4> Tools = { {
			{ TransformGizmo::Mode::Select, "Select", Shortcuts::SelectTool },
			{ TransformGizmo::Mode::Move, "Move", Shortcuts::MoveTool },
			{ TransformGizmo::Mode::Rotate, "Rotate", Shortcuts::RotateTool },
			{ TransformGizmo::Mode::Scale, "Scale", Shortcuts::ScaleTool },
		} };

		/// The colors that the panel draws with, with straight alpha: the background, the lines
		/// of the grid, every tenth of them, the axes through the origin, the frames of the
		/// cameras of the scene and the outline of the selected entity.
		static constexpr glm::vec4 BackgroundColor = { 0.12f, 0.12f, 0.13f, 1.0f };
		static constexpr glm::vec4 GridColor = { 1.0f, 1.0f, 1.0f, 0.05f };
		static constexpr glm::vec4 MajorGridColor = { 1.0f, 1.0f, 1.0f, 0.12f };
		static constexpr glm::vec4 XAxisColor = { 0.85f, 0.3f, 0.3f, 0.6f };
		static constexpr glm::vec4 YAxisColor = { 0.3f, 0.8f, 0.35f, 0.6f };
		static constexpr glm::vec4 CameraColor = { 0.8f, 0.8f, 0.8f, 0.5f };
		static constexpr glm::vec4 SelectionColor = { 1.0f, 0.6f, 0.1f, 1.0f };

		/// Draws the scene into the framebuffer of the panel, at the size the panel had when it
		/// was last shown. Does nothing before it is shown, and without graphics.
		void OnUpdate(EditorScene& scene);
		/// Draws the window while @p open is true, with what OnUpdate drew; its close button
		/// sets @p open to false. A drag of the handles ends in a frame that does not show the
		/// view.
		void OnImGuiRender(EditorScene& scene, ImGuiLayer& imguiLayer, bool& open);

		/// Moves the camera so that the selected entity fills the view, or onto its position
		/// when it draws nothing. Does nothing when none is selected.
		void FrameSelection(EditorScene& scene);

		/// How far apart the lines of the grid are, in world units, at the zoom of the camera: a
		/// power of ten, at least as many pixels apart as can be told apart. Every tenth line is
		/// a major one, and the lines through the origin are the axes.
		float GetGridSpacing() const;

		/// The camera that the view draws through, which the user moves and zooms.
		EditorCamera& GetCamera() { return m_Camera; }
		/// The same, for reading.
		const EditorCamera& GetCamera() const { return m_Camera; }
		/// The handles of the selected entity and the tool they belong to.
		TransformGizmo& GetGizmo() { return m_Gizmo; }
		/// The same, for reading.
		const TransformGizmo& GetGizmo() const { return m_Gizmo; }
		/// What OnUpdate drew last. Null before then.
		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }
		/// Where the panel shows the scene, in pixels of the user interface. Both corners are
		/// the same while it is not shown.
		glm::vec2 GetViewMin() const { return m_ViewMin; }
		/// The bottom-right corner of where the panel shows the scene; GetViewMin is the
		/// top-left one.
		glm::vec2 GetViewMax() const { return m_ViewMax; }
	private:
		// Draws the window; false when it does not show the view.
		bool DrawView(EditorScene& scene, ImGuiLayer& imguiLayer, bool& open);
		void DrawToolbar(const glm::vec2& corner);
		void HandleMouse(EditorScene& scene);
		void AcceptDrops(EditorScene& scene, const glm::vec2& point);
		void DrawGrid() const;
		void DrawOverlays(EditorScene& scene) const;
	private:
		EditorCamera m_Camera;
		TransformGizmo m_Gizmo;
		Ref<Framebuffer> m_Framebuffer;
		glm::vec2 m_ViewMin = { 0.0f, 0.0f };
		glm::vec2 m_ViewMax = { 0.0f, 0.0f };
	};

}

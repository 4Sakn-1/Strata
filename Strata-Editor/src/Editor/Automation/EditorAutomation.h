#pragma once

#include "Editor/Automation/McpServer.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>

namespace Strata {

	class Framebuffer;

	class EditorLayer;

	/// The editor as AI agents use it: an McpServer with the tools that drive an EditorLayer,
	/// which StrataEditor offers with --mcp, and to the agents that reach the editor that the
	/// user works with (see AgentEndpoint).
	///
	/// Tools act at once, as the functions of EditorLayer do, and drop what is not saved, unless
	/// the user works with the editor too. What the editor logs at the level of warnings and
	/// above while a tool works follows what the tool gives back, so that agents learn of what
	/// went wrong without asking.
	class EditorAutomation
	{
	public:
		/// Who works with the editor that the tools drive.
		enum class Sharing
		{
			/// The agent alone, which started the editor to make games with it.
			AgentAlone,
			/// The user as well, who sees what the agent does: tools that would drop the unsaved
			/// changes of the scene, or steps of its history that undo took back, refuse to, as
			/// those are the work of the user too, and so do the tools of the user interface
			/// while the editor asks the user whether to drop them.
			WithUser
		};

		/// How many of the warnings and errors that the editor logs while a tool works follow
		/// what the tool gives back: the first ones, which say how it began. get_log has all of
		/// them.
		static constexpr size_t MaxLoggedMessages = 50;

		/// The tools that drive @p editor, which has to outlive the object, for an agent that
		/// shares it as @p sharing says.
		explicit EditorAutomation(EditorLayer& editor, Sharing sharing = Sharing::AgentAlone);

		EditorAutomation(const EditorAutomation&) = delete;
		EditorAutomation& operator=(const EditorAutomation&) = delete;

		/// Handles a message of the agent (see McpServer::HandleMessage) and sends what it
		/// takes back, if anything, through @p send. Returns false, after an error, when @p send
		/// fails: the responses do not reach the agent any more, and its session is over.
		/// Ends a frame of the Renderer afterwards, which releases what the tools rendered once
		/// the graphics device is done with it, also where the application runs no frames. It
		/// is called between the frames of the application, never during one.
		bool HandleMessage(std::string_view message, const std::function<bool(std::string_view response)>& send);

		/// The server that speaks to the agent, with the tools that it offers.
		const McpServer& GetServer() const { return m_Server; }
		/// The editor that the tools drive.
		EditorLayer& GetEditor() { return m_Editor; }

		/// Offers @p tool, with what the editor logs while it works after what it gives back:
		/// the first MaxLoggedMessages warnings and errors. A tool without a function is a
		/// mistake of the caller.
		void AddTool(McpTool tool);

		/// A failed call of a tool that needs a project, or no value when one is open.
		std::optional<McpToolResult> RequireProject() const;
		/// A failed call of a tool that would drop the unsaved changes of the scene, and the
		/// steps that undo took back, while the user works with the editor too, or no value when
		/// it can (see Sharing).
		std::optional<McpToolResult> RequireNothingUnsaved() const;
		/// A failed call of a tool of the user interface while the editor asks the user whether
		/// to drop the unsaved changes of the scene and the user works with the editor too, as
		/// that is for the user to answer, or no value when it can be called (see Sharing).
		std::optional<McpToolResult> RequireNoQuestionForUser() const;
		/// A failed call of a tool that runs frames while the window of the editor is
		/// minimized, which updates no layers until the user restores it; no value otherwise.
		/// @p ran, when given, is how many frames the tool ran before it found the window
		/// minimized, which the result names.
		static std::optional<McpToolResult> RequireFrames(std::optional<uint32_t> ran = std::nullopt);

		/// A result that is the JSON value @p value, as text.
		static McpToolResult JsonResult(const Json& value);
		/// A result that is the JSON value @p value, as text, and the picture that
		/// @p framebuffer holds, as a PNG image that shows it as a window does: over black, as
		/// the colors of framebuffers are premultiplied. A failed call when the picture cannot
		/// be read back from the graphics device or encoded.
		static McpToolResult PictureResult(const Json& value, Framebuffer& framebuffer);
		/// The schema of the arguments of a tool, from its JSON text. Text that is no JSON is a
		/// mistake of the caller.
		static Json ParseSchema(std::string_view text);
	private:
		EditorLayer& m_Editor;
		Sharing m_Sharing;
		McpServer m_Server;
	};

}

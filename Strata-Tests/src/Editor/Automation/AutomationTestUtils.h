#pragma once

#include "Editor/EditorTestUtils.h"

#include <Editor/Automation/EditorAutomation.h>

#include <Strata/Core/Base.h>
#include <Strata/Core/Layer.h>
#include <Strata/Core/Timestep.h>
#include <Strata/Utils/Json.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Tests {

	/// An image that a tool gave back.
	struct ToolImage
	{
		std::string MimeType = {};
		/// The bytes of the file of the image, decoded from Base64.
		std::vector<uint8_t> Bytes = {};
	};

	/// What a call of a tool gave back.
	struct ToolResult
	{
		/// The texts of its content, in order. What the editor logged meanwhile comes last.
		std::vector<std::string> Texts = {};
		/// The images of its content, in order.
		std::vector<ToolImage> Images = {};
		bool IsError = false;
		/// The whole result, as the agent got it.
		Json Result = {};
	};

	/// The side of an agent in a session of the protocol with an EditorAutomation, which it
	/// begins when it is made.
	class AgentSession
	{
	public:
		/// Begins a session with @p automation, which has to outlive the object.
		explicit AgentSession(EditorAutomation& automation);

		/// Sends the request @p method with @p params, and gives back the response. Fails the
		/// test when there is none, or one that answers another request.
		Json Request(std::string_view method, const Json& params = Json::object());
		/// Calls the tool @p name with @p arguments. Fails the test when the response is no
		/// result, or holds anything but texts and images in Base64.
		ToolResult Call(std::string_view name, const Json& arguments = Json::object());
		/// Calls a tool that gives back a JSON value, and gives back the value. Fails the test
		/// when the call fails.
		Json CallForJson(std::string_view name, const Json& arguments = Json::object());
		/// Calls a tool that gives back a text, and gives back the text. Fails the test when
		/// the call fails.
		std::string CallForText(std::string_view name, const Json& arguments = Json::object());
		/// Calls a tool that is to fail, and gives back why it says it failed. Fails the test
		/// when the call does not fail.
		std::string CallForError(std::string_view name, const Json& arguments = Json::object());
	private:
		EditorAutomation& m_Automation;
		int64_t m_NextID = 1;
	};

	/// An editor driven by an agent: an EditorFixture with an EditorAutomation over its editor,
	/// with which a session of the protocol has begun. The functions that send are those of
	/// AgentSession.
	class AutomationFixture : public EditorFixture
	{
	public:
		/// An editor the size @p size, which runs the script engine when @p enableScripting.
		explicit AutomationFixture(const EditorSpecification& specification = EditorSpecification(), const glm::uvec2& size = { 1280, 720 }, bool enableScripting = true);

		EditorAutomation& GetAutomation() { return *m_Automation; }

		Json Request(std::string_view method, const Json& params = Json::object()) { return m_Session->Request(method, params); }
		ToolResult Call(std::string_view name, const Json& arguments = Json::object()) { return m_Session->Call(name, arguments); }
		Json CallForJson(std::string_view name, const Json& arguments = Json::object()) { return m_Session->CallForJson(name, arguments); }
		std::string CallForText(std::string_view name, const Json& arguments = Json::object()) { return m_Session->CallForText(name, arguments); }
		std::string CallForError(std::string_view name, const Json& arguments = Json::object()) { return m_Session->CallForError(name, arguments); }
	private:
		Scope<EditorAutomation> m_Automation;
		Scope<AgentSession> m_Session;
	};

	/// A layer that minimizes the window of the application in one of the updates to come, as
	/// the user can while tools run frames. Pushed as an overlay after the ImGuiLayer, it does
	/// so once the frame has drawn the user interface.
	class MinimizingLayer : public Layer
	{
	public:
		MinimizingLayer();

		/// Minimizes the window in the update @p updates from now: 1 is the next one.
		void MinimizeIn(uint32_t updates) { m_Updates = updates; }

		void OnUpdate(Timestep timestep) override;
	private:
		uint32_t m_Updates = 0;
	};

	/// Parses @p text, which has to be JSON. Fails the test otherwise.
	Json ParseJson(std::string_view text);

	/// The messages that a server of the protocol wrote to its standard output, one a line,
	/// as StrataEditor --mcp does. Fails the test when a line is no JSON or the last one does
	/// not end.
	std::vector<Json> ParseMessages(std::string_view output);

	/// The names of the tools that EditorAutomation offers, in the order in which it lists
	/// them. A new tool is added here.
	const std::vector<std::string>& GetToolNames();

}

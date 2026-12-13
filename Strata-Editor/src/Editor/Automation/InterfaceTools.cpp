#include "Editor/Automation/InterfaceTools.h"

#include "Editor/Automation/EditorAutomation.h"
#include "Editor/Automation/GameTools.h"
#include "Editor/EditorLayer.h"
#include "Editor/GamePanel.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/InputNames.h>
#include <Strata/Core/Log.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Core/Timestep.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Utils/Utf8.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	namespace {

		// One action of send_ui_input.
		struct UIAction
		{
			enum class Kind
			{
				Move = 0,
				MouseDown,
				MouseUp,
				Scroll,
				KeyDown,
				KeyUp,
				Type,
				Wait
			};

			Kind Type = Kind::Wait;
			glm::vec2 Values = { 0.0f, 0.0f };
			uint16_t Code = 0;
			std::string Text;
			uint32_t Frames = 1;
		};

		std::string ToLower(std::string_view text)
		{
			std::string result(text);
			for (char& c : result)
			{
				if (c >= 'A' && c <= 'Z')
					c = (char)(c - 'A' + 'a');
			}
			return result;
		}

		// Where an agent finds the items that no tool found.
		constexpr std::string_view c_LookFurther = "list_ui_items lists those there are, and send_ui_input scrolls windows to bring others into sight.";

		std::optional<McpToolResult> RequireInterface(EditorLayer& editor)
		{
			if (!editor.GetImGuiLayer().GetFramebuffer())
				return McpToolResult::Error("The editor has no graphics device to draw with, and so no user interface.");
			return std::nullopt;
		}

		std::optional<McpToolResult> RequireDrawnEditor(EditorLayer& editor)
		{
			if (std::optional<McpToolResult> error = RequireInterface(editor))
				return error;
			if (Application::Get().GetFrameCount() == 0)
				return McpToolResult::Error("The editor has not been drawn yet: run_frames draws it.");
			return std::nullopt;
		}

		std::optional<McpToolResult> RequireItems(EditorLayer& editor)
		{
			if (std::optional<McpToolResult> error = RequireDrawnEditor(editor))
				return error;
			if (!editor.GetImGuiLayer().IsRecordingItems())
				return McpToolResult::Error("The editor does not record the items of its user interface, which it does while it serves agents (--mcp).");
			return std::nullopt;
		}

		// What a window shows of its name @p name, or all of it when it shows none, as popups
		// and the main menu bar do: either names the window to the tools.
		std::string_view GetShownName(std::string_view name)
		{
			const std::string_view shown = name.substr(0, name.find("##"));
			return shown.empty() ? name : shown;
		}

		// The window of @p context that has the name @p name, or null.
		const ImGuiWindow* FindWindow(const ImGuiContext& context, std::string_view name)
		{
			return (const ImGuiWindow*)context.WindowsById.GetVoidPtr(ImHashStr(name.data(), name.size()));
		}

		// An item as list_ui_items describes it.
		Json DescribeItem(const ImGuiItem& item)
		{
			Json json;
			json["label"] = item.Label;
			json["text"] = std::string(item.GetText());
			json["window"] = std::string(GetShownName(item.Window));
			json["rect"] = Json::array({ JsonUtils::FromFloat(item.Min.x), JsonUtils::FromFloat(item.Min.y),
				JsonUtils::FromFloat(item.Max.x - item.Min.x), JsonUtils::FromFloat(item.Max.y - item.Min.y) });
			json["visible"] = item.IsVisible();
			json["hovered"] = (item.StatusFlags & ImGuiItemStatusFlags_HoveredRect) != 0;
			if (item.StatusFlags & ImGuiItemStatusFlags_Checkable)
				json["checked"] = (item.StatusFlags & ImGuiItemStatusFlags_Checked) != 0;
			if (item.StatusFlags & ImGuiItemStatusFlags_Openable)
				json["open"] = (item.StatusFlags & ImGuiItemStatusFlags_Opened) != 0;
			if (item.ItemFlags & ImGuiItemFlags_Disabled)
				json["disabled"] = true;
			return json;
		}

		McpToolResult ListItems(EditorLayer& editor, const Json& arguments)
		{
			const std::string window = arguments.value("window", std::string());
			const std::string contains = ToLower(arguments.value("contains", std::string()));
			const size_t offset = (size_t)arguments.value("offset", (uint64_t)0);
			const size_t limit = (size_t)arguments.value("limit", (uint64_t)100);

			Json items = Json::array();
			size_t total = 0;
			for (const ImGuiItem& item : editor.GetImGuiLayer().GetItems())
			{
				// Items that ImGui names nothing cannot be found again.
				if (item.Label.empty())
					continue;
				if (!window.empty() && item.Window != window && item.GetWindowText() != window)
					continue;
				if (!contains.empty() && ToLower(item.Label).find(contains) == std::string::npos)
					continue;

				if (total >= offset && items.size() < limit)
					items.push_back(DescribeItem(item));
				total++;
			}

			Json result;
			result["items"] = std::move(items);
			result["total"] = total;
			result["next_offset"] = offset < total && total - offset > limit ? Json(offset + limit) : Json(nullptr);
			return EditorAutomation::JsonResult(result);
		}

		// Frames of the length of those that hands take, while the application runs and its
		// window is not minimized: a minimized window updates no layers, and ImGui would take
		// the events only once it is restored. What the events press and do not let go, as
		// when the frames stop early, goes up once the frames are done with, so that nothing
		// stays down.
		class InputFrames
		{
		public:
			InputFrames() = default;
			InputFrames(const InputFrames&) = delete;
			InputFrames& operator=(const InputFrames&) = delete;

			~InputFrames()
			{
				// Input takes the releases at once, and ImGui in the next frame that runs.
				Application& application = Application::Get();
				for (const KeyCode key : m_KeysDown)
				{
					KeyReleasedEvent event(key);
					application.OnEvent(event);
				}
				for (const MouseCode button : m_ButtonsDown)
				{
					MouseButtonReleasedEvent event(button);
					application.OnEvent(event);
				}
			}

			// Runs @p count frames, or fewer when the window gets minimized or the application
			// closes meanwhile. Whether all of them ran.
			bool Run(uint32_t count = 1)
			{
				Application& application = Application::Get();
				for (uint32_t i = 0; i < count; i++)
				{
					if (!CanRun())
						return false;
					application.RunFrame(Timestep(InterfaceTools::FrameTime));
					m_Count++;
				}
				return true;
			}

			// Sends @p event through the window, as the user's events come, and runs the frame
			// in which the user interface takes it. Whether that frame ran.
			bool Send(Event& event)
			{
				if (!CanRun())
					return false;
				Track(event);
				Application::Get().OnEvent(event);
				return Run();
			}

			// Types @p text through the window, many characters in a frame, as keyboards of other
			// languages give them, and runs the frame in which the user interface takes them.
			// Whether that frame ran.
			bool Type(std::string_view text)
			{
				if (!CanRun())
					return false;
				Application& application = Application::Get();
				for (const char32_t codepoint : Utf8::Decode(text))
				{
					KeyTypedEvent event((uint32_t)codepoint);
					application.OnEvent(event);
				}
				return Run();
			}

			// Runs the frames that show what the input did: one, and more while the user
			// interface of @p layer still moves, as it does when a window appears, which ImGui
			// measures in a frame before it shows it, or when a dialog opens a frame after it
			// was asked for. They stop once two frames in a row draw the same items in the same
			// places, after InterfaceTools::MaxSettleFrames at most.
			void Settle(const ImGuiLayer& layer)
			{
				std::vector<ImGuiItem> before(layer.GetItems().begin(), layer.GetItems().end());
				for (uint32_t i = 0; i < InterfaceTools::MaxSettleFrames && Run(); i++)
				{
					const std::span<const ImGuiItem> after = layer.GetItems();
					if (std::equal(before.begin(), before.end(), after.begin(), after.end(), IsInSamePlace))
						return;
					before.assign(after.begin(), after.end());
				}
			}

			uint32_t GetCount() const { return m_Count; }
		private:
			static bool CanRun()
			{
				const Application& application = Application::Get();
				return application.IsRunning() && !application.IsMinimized();
			}

			static bool IsInSamePlace(const ImGuiItem& a, const ImGuiItem& b)
			{
				return a.ID == b.ID && a.Window == b.Window && a.Min == b.Min && a.Max == b.Max
					&& a.VisibleMin == b.VisibleMin && a.VisibleMax == b.VisibleMax;
			}

			// Keeps what @p event presses and lets go of.
			void Track(Event& event)
			{
				EventDispatcher dispatcher(event);
				dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent& e) { m_KeysDown.insert(e.GetKeyCode()); return false; });
				dispatcher.Dispatch<KeyReleasedEvent>([this](KeyReleasedEvent& e) { m_KeysDown.erase(e.GetKeyCode()); return false; });
				dispatcher.Dispatch<MouseButtonPressedEvent>([this](MouseButtonPressedEvent& e) { m_ButtonsDown.insert(e.GetMouseButton()); return false; });
				dispatcher.Dispatch<MouseButtonReleasedEvent>([this](MouseButtonReleasedEvent& e) { m_ButtonsDown.erase(e.GetMouseButton()); return false; });
			}
		private:
			uint32_t m_Count = 0;
			std::set<KeyCode> m_KeysDown;
			std::set<MouseCode> m_ButtonsDown;
		};

		// Whether @p window, a window that is no child of another, is @p popup or was begun
		// inside it, as ImGui tells the windows that a popup with the focus leaves alone.
		bool IsWithinPopup(const ImGuiWindow* window, const ImGuiWindow* popup)
		{
			if (window->RootWindow == popup)
				return true;
			for (; window; window = window->ParentWindowInBeginStack)
			{
				if (window == popup)
					return true;
			}
			return false;
		}

		McpToolResult GetDialogError(std::string_view text, const ImGuiWindow& dialog)
		{
			return McpToolResult::Error(fmt::format("The item '{0}' cannot be clicked while the dialog '{1}' waits for an answer: list_ui_items lists what the dialog holds.", text, GetShownName(dialog.Name)));
		}

		// Why a click of @p button at the middle of @p item, where a frame has moved the mouse,
		// would not reach it: another window covers it there, a dialog waits for an answer, or a
		// popup that it is no part of has the focus and keeps the button from it. No value when
		// it reaches it. @p text is what the agent named the item by.
		std::optional<McpToolResult> FindCover(const ImGuiContext& context, const ImGuiItem& item, MouseCode button, std::string_view text)
		{
			// ImGui gives the click to the items of the window under the mouse, which can be
			// one inside the window the item is recorded in. Windows docked together are
			// windows of their own, of which the dock shows one, and the window that holds the
			// dock has their tabs.
			const ImGuiWindow* hovered = context.HoveredWindow;
			const ImGuiWindow* window = FindWindow(context, item.Window);
			if (hovered && window && hovered->RootWindow == window)
			{
				// While a popup has the focus, as a menu that is open does, ImGui gives the items
				// of other windows nothing as a button goes down, except those that it marks to be
				// left alone, such as the items of the menu bar that the menu opened from. The left
				// button there only closes the popup and brings the window to the front, which is
				// all that a click on a window does. The right button closes the popup as it goes
				// down, and reaches the items that act on it going up, such as those that open a
				// context menu. The middle button does nothing. The popup is as the next frame finds
				// it.
				const ImGuiWindow* focused = context.NavWindow ? context.NavWindow->RootWindowDockTree : nullptr;
				const bool blocked = focused && focused->Active && (focused->Flags & ImGuiWindowFlags_Popup) && focused != hovered->RootWindowDockTree
					&& !IsWithinPopup(hovered->RootWindow, focused) && !(item.ItemFlags & ImGuiItemFlags_NoWindowHoverableCheck);
				const bool isWindow = item.ID == hovered->ID || item.ID == window->ID;
				if (!blocked || (button == Mouse::ButtonLeft && isWindow))
					return std::nullopt;
				if (focused->Flags & ImGuiWindowFlags_Modal)
					return GetDialogError(text, *focused);
				if (button == Mouse::ButtonRight)
					return std::nullopt;
				if (button == Mouse::ButtonMiddle)
					return McpToolResult::Error(fmt::format("The item '{0}' cannot be clicked with the middle button while the popup '{1}' is open, which keeps "
						"that button from the items of other windows and stays open: send_ui_input with key_down and key_up ESCAPE closes it.",
						text, GetShownName(focused->Name)));
				return McpToolResult::Error(fmt::format("The item '{0}' cannot be clicked while the popup '{1}' is open, as a click away from a menu, a list or "
					"another popup only closes it: click_ui_item on an item of '{1}' chooses it, and send_ui_input with key_down and key_up ESCAPE closes it.",
					text, GetShownName(focused->Name)));
			}

			if (hovered)
				return McpToolResult::Error(fmt::format("The item '{0}' is covered by the window '{1}', which would take the click: list_ui_items lists what that window holds.", text, GetShownName(hovered->RootWindow->Name)));

			// ImGui hovers no window behind a modal dialog.
			for (int i = context.OpenPopupStack.Size - 1; i >= 0; i--)
			{
				const ImGuiWindow* popup = context.OpenPopupStack[i].Window;
				if (popup && (popup->Flags & ImGuiWindowFlags_Modal))
					return GetDialogError(text, *popup);
			}
			return McpToolResult::Error(fmt::format("The item '{0}' cannot be clicked: no window of the user interface takes clicks at its middle.", text));
		}

		// The item of the last frame that click_ui_item names with @p text, in @p window when
		// that is not empty, or null after saying in @p error why a click reaches none or does
		// nothing to it.
		const ImGuiItem* FindClickedItem(const ImGuiLayer& imguiLayer, std::string_view text, std::string_view window, std::optional<McpToolResult>& error)
		{
			if (const ImGuiItem* found = imguiLayer.FindItem(text, window))
			{
				if (!(found->ItemFlags & ImGuiItemFlags_Disabled))
					return found;

				error = McpToolResult::Error(fmt::format("The item '{0}' is disabled: it takes no clicks while what it does cannot be done.", text));
				return nullptr;
			}

			// FindItem passes over items of which nothing is seen: those scrolled out of their
			// window, which some are recorded as, and those of windows that ImGui does not show.
			const std::span<const ImGuiItem> items = imguiLayer.GetItems();
			const auto unseen = std::find_if(items.begin(), items.end(), [&](const ImGuiItem& item)
			{
				const bool inWindow = window.empty() || item.Window == window || item.GetWindowText() == window;
				return (item.GetText() == text || item.Label == text) && inWindow;
			});
			if (unseen != items.end())
			{
				const ImGuiWindow* holder = FindWindow(*imguiLayer.GetContext(), unseen->Window);
				if (holder && holder->Hidden)
				{
					error = McpToolResult::Error(fmt::format("The window '{1}' that holds the item '{0}' is not shown. A docked window is not while another tab "
						"of its dock is in front of it: click_ui_item on '{1}' clicks its tab, which brings it to the front. A popup that opens, and a window "
						"that opens for the first time, can be shown a frame later: run_frames runs one.", text, GetShownName(unseen->Window)));
				}
				else
					error = McpToolResult::Error(fmt::format("The item '{0}' is out of sight, scrolled away in its window: send_ui_input scrolls the window first.", text));
				return nullptr;
			}

			if (window.empty())
				error = McpToolResult::Error(fmt::format("No item of the user interface shows '{0}': {1}", text, c_LookFurther));
			else
				error = McpToolResult::Error(fmt::format("No item of the window '{0}' shows '{1}': {2}", window, text, c_LookFurther));
			return nullptr;
		}

		McpToolResult ClickItem(EditorLayer& editor, const Json& arguments)
		{
			if (const Game* game = editor.GetGame(); game && editor.GetGamePanel().LocksCursor(*game))
			{
				return McpToolResult::Error("The game that plays has locked the cursor, and the user interface does not follow the mouse until Escape "
					"gives it back: send_ui_input presses Escape, which the game hears as well. run_frames gives the game its input.");
			}

			ImGuiLayer& imguiLayer = editor.GetImGuiLayer();
			const std::string& text = arguments.at("item").get_ref<const std::string&>();
			const std::string window = arguments.value("window", std::string());
			std::optional<McpToolResult> error;
			const ImGuiItem* found = FindClickedItem(imguiLayer, text, window, error);
			if (!found)
				return *error;

			const MouseCode button = GameTools::GetMouseButton(arguments.value("button", std::string("LEFT")));
			const int clicks = arguments.value("double", false) ? 2 : 1;
			if (std::optional<McpToolResult> minimized = EditorAutomation::RequireFrames())
				return *minimized;

			// A click at the button soon after another would make a double click with it. The
			// frames that wait for that can move the item, which is looked for again after them.
			InputFrames frames;
			const ImGuiContext& context = *imguiLayer.GetContext();
			const uint32_t longestWait = (uint32_t)std::ceil(context.IO.MouseDoubleClickTime / InterfaceTools::FrameTime) + 1;
			bool complete = true;
			for (uint32_t i = 0; complete && i < longestWait && context.Time - context.IO.MouseClickedTime[button] < context.IO.MouseDoubleClickTime; i++)
				complete = frames.Run();
			if (complete && frames.GetCount() > 0)
			{
				found = FindClickedItem(imguiLayer, text, window, error);
				if (!found)
					return *error;
			}

			// The mouse goes there first, and the button goes down only where it reaches the
			// item. The frames that follow record items of their own.
			std::optional<ImGuiItem> item;
			if (complete)
			{
				item = *found;
				const glm::vec2 center = item->GetVisibleCenter();
				MouseMovedEvent move(center.x, center.y);
				complete = frames.Send(move);
			}
			if (complete)
			{
				if (std::optional<McpToolResult> covered = FindCover(context, *item, button, text))
					return *covered;
			}
			for (int click = 0; click < clicks && complete; click++)
			{
				MouseButtonPressedEvent press(button);
				MouseButtonReleasedEvent release(button);
				complete = frames.Send(press) && frames.Send(release);
			}

			// What the click did shows in the frames after it. A call that a minimized window
			// cut short says so.
			if (complete)
				frames.Settle(imguiLayer);
			if (!complete)
			{
				if (std::optional<McpToolResult> minimized = EditorAutomation::RequireFrames(frames.GetCount()))
					return *minimized;
			}

			// The item as the click left it, unless the click took it away, as from a menu that
			// closed.
			Json clicked;
			if (item)
			{
				const std::span<const ImGuiItem> after = imguiLayer.GetItems();
				const auto again = std::find_if(after.begin(), after.end(), [&item](const ImGuiItem& other)
				{
					return other.ID == item->ID && other.Window == item->Window && !other.Label.empty();
				});
				if (again != after.end())
					clicked = DescribeItem(*again);
			}

			Json result;
			result["item"] = std::move(clicked);
			result["frames"] = frames.GetCount();
			return EditorAutomation::JsonResult(result);
		}

		// The actions of send_ui_input, or no value after saying in @p error why they cannot be
		// carried out.
		std::optional<std::vector<UIAction>> ReadActions(const Json& list, std::string& error)
		{
			static constexpr struct
			{
				const char* Name;
				UIAction::Kind Kind;
			} c_Kinds[] = {
				{ "move", UIAction::Kind::Move }, { "mouse_down", UIAction::Kind::MouseDown }, { "mouse_up", UIAction::Kind::MouseUp },
				{ "scroll", UIAction::Kind::Scroll }, { "key_down", UIAction::Kind::KeyDown }, { "key_up", UIAction::Kind::KeyUp },
				{ "type", UIAction::Kind::Type }, { "wait", UIAction::Kind::Wait }
			};

			std::vector<UIAction> actions;
			std::set<uint16_t> keysDown;
			std::set<uint16_t> buttonsDown;
			uint64_t frames = 0;
			for (size_t i = 0; i < list.size(); i++)
			{
				const Json& given = list[i];
				if (given.size() != 1)
				{
					error = fmt::format("'actions[{0}]' has {1} members, where each action has one, such as {{ \"key_down\": \"S\" }}.", i, given.size());
					return std::nullopt;
				}

				UIAction action;
				const auto member = given.items().begin();
				const std::string& name = member.key();
				const Json& value = member.value();
				for (const auto& kind : c_Kinds)
				{
					if (name == kind.Name)
						action.Type = kind.Kind;
				}

				switch (action.Type)
				{
					case UIAction::Kind::Move:
					case UIAction::Kind::Scroll:
					{
						// The schema keeps the numbers within MaxPosition and MaxScroll.
						const std::optional<glm::vec2> values = JsonUtils::ToVec2(value);
						ST_ASSERT(values, "The schema of send_ui_input let through '{0}'", value.dump());
						action.Values = values.value_or(glm::vec2(0.0f));
						break;
					}
					case UIAction::Kind::MouseDown:
					case UIAction::Kind::MouseUp:
					case UIAction::Kind::KeyDown:
					case UIAction::Kind::KeyUp:
					{
						const bool isKey = action.Type == UIAction::Kind::KeyDown || action.Type == UIAction::Kind::KeyUp;
						const bool down = action.Type == UIAction::Kind::KeyDown || action.Type == UIAction::Kind::MouseDown;
						const std::string& codeName = value.get_ref<const std::string&>();
						const std::optional<uint16_t> code = isKey ? GameTools::FindKey(fmt::format("actions[{0}].{1}", i, name), codeName, error)
							: GameTools::GetMouseButton(codeName);
						if (!code)
							return std::nullopt;

						// What an action presses, a later one lets go, so that nothing stays down.
						std::set<uint16_t>& held = isKey ? keysDown : buttonsDown;
						if (down && !held.insert(*code).second)
						{
							error = fmt::format("'actions[{0}]' presses '{1}', which is down already.", i, codeName);
							return std::nullopt;
						}
						if (!down && held.erase(*code) == 0)
						{
							error = fmt::format("'actions[{0}]' lets go of '{1}', which no action before it pressed.", i, codeName);
							return std::nullopt;
						}
						action.Code = *code;
						break;
					}
					case UIAction::Kind::Type:
						action.Text = value.get<std::string>();
						break;
					case UIAction::Kind::Wait:
						action.Frames = value.get<uint32_t>();
						break;
				}
				frames += action.Frames;
				actions.push_back(std::move(action));
			}

			if (!keysDown.empty() || !buttonsDown.empty())
			{
				const std::string_view held = keysDown.empty() ? InputNames::FindName(InputNames::GetMouseButtons(), *buttonsDown.begin())
					: InputNames::FindName(InputNames::GetKeys(), *keysDown.begin());
				error = fmt::format("'{0}' is pressed and never let go: a later action has to let go of it.", held);
				return std::nullopt;
			}
			// The frames that show what the input did count as many as there can be.
			if (frames + InterfaceTools::MaxSettleFrames > GameTools::MaxFrames)
			{
				error = fmt::format("The actions take {0} frames, and those that show what they did up to {1} more: more than the {2} that a call runs.",
					frames, InterfaceTools::MaxSettleFrames, GameTools::MaxFrames);
				return std::nullopt;
			}
			return actions;
		}

		McpToolResult SendInput(EditorLayer& editor, const Json& arguments)
		{
			std::string problem;
			const std::optional<std::vector<UIAction>> actions = ReadActions(arguments.at("actions"), problem);
			if (!actions)
				return McpToolResult::Error(problem);
			if (std::optional<McpToolResult> error = EditorAutomation::RequireFrames())
				return *error;

			InputFrames frames;
			bool complete = true;
			for (const UIAction& action : *actions)
			{
				switch (action.Type)
				{
					case UIAction::Kind::Move:
					{
						MouseMovedEvent event(action.Values.x, action.Values.y);
						complete = frames.Send(event);
						break;
					}
					case UIAction::Kind::MouseDown:
					{
						MouseButtonPressedEvent event(action.Code);
						complete = frames.Send(event);
						break;
					}
					case UIAction::Kind::MouseUp:
					{
						MouseButtonReleasedEvent event(action.Code);
						complete = frames.Send(event);
						break;
					}
					case UIAction::Kind::Scroll:
					{
						MouseScrolledEvent event(action.Values.x, action.Values.y);
						complete = frames.Send(event);
						break;
					}
					case UIAction::Kind::KeyDown:
					{
						KeyPressedEvent event(action.Code);
						complete = frames.Send(event);
						break;
					}
					case UIAction::Kind::KeyUp:
					{
						KeyReleasedEvent event(action.Code);
						complete = frames.Send(event);
						break;
					}
					case UIAction::Kind::Type:
						complete = frames.Type(action.Text);
						break;
					case UIAction::Kind::Wait:
						complete = frames.Run(action.Frames);
						break;
				}
				if (!complete)
					break;
			}

			// What the input did shows in the frames after it. A call that a minimized window
			// cut short says so, and what it pressed goes up all the same.
			if (complete)
				frames.Settle(editor.GetImGuiLayer());
			if (!complete)
			{
				if (std::optional<McpToolResult> error = EditorAutomation::RequireFrames(frames.GetCount()))
					return *error;
			}

			Json result;
			result["frames"] = frames.GetCount();
			return EditorAutomation::JsonResult(result);
		}

	}

	void InterfaceTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		automation.AddTool({
			.Name = "capture_editor",
			.Title = "Capture editor",
			.Description =
				"Gives back a picture of the whole editor as the user sees it, with its 'width' and 'height' in pixels: "
				"those of the positions of list_ui_items and send_ui_input. The picture is that of the last frame of "
				"the editor: a headless editor draws only in the frames that tools run, so run_frames draws what "
				"changed.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.ReadOnly = true,
			.Call = [&editor](const Json&)
			{
				if (std::optional<McpToolResult> error = RequireDrawnEditor(editor))
					return *error;

				Framebuffer& framebuffer = *editor.GetImGuiLayer().GetFramebuffer();
				Json result;
				result["width"] = framebuffer.GetWidth();
				result["height"] = framebuffer.GetHeight();
				return EditorAutomation::PictureResult(result, framebuffer);
			}
		});

		Json listSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"window": { "type": "string", "description": "Lists only the items of the window that has this name or shows it, as the 'window' of the items names it." },
				"contains": { "type": "string", "description": "Lists only the items whose label holds this text, whatever the case of its ASCII letters." },
				"offset": { "type": "integer", "minimum": 0, "description": "How many of the items that match to pass over: 0 without it." },
				"limit": { "type": "integer", "minimum": 1, "description": "The most items to list: 100 without it." }
			},
			"additionalProperties": false
		})json");
		listSchema["properties"]["limit"]["maximum"] = MaxListedItems;

		automation.AddTool({
			.Name = "list_ui_items",
			.Title = "List UI items",
			.Description =
				"Lists the items of the user interface that the last frame of the editor drew, in the order it drew "
				"them: windows, buttons, fields, menus, tabs, rows and the like, though no plain texts. A window is an "
				"item as large as itself, and the tab of a docked window, part of the window that holds the dock, comes "
				"before it: a click on the tab brings the window to the front. Each has the "
				"'label' it was given, whose part before '##' is the 'text' that it shows; the 'window' it is part of, "
				"by the part of its name that it shows, or by all of it when it shows none, as the main menu bar and "
				"popups do; its 'rect' [x, y, width, height] in pixels of the picture of capture_editor; whether some "
				"of it is 'visible' rather than scrolled out of its window or in a window that is not shown, as a "
				"docked window is not while another tab is in front of it, nor a popup in the frame it opens, nor a "
				"window that opens for the first time without a size of its own, which ImGui measures first, though "
				"another window may cover it, and most items that are wholly scrolled out are not listed at all; "
				"whether the mouse is within what is visible of it, 'hovered'; for those that can be checked or "
				"opened, whether they are 'checked' or 'open'; and 'disabled' for those that take no input while what "
				"they do cannot be done. Gives back the 'items', how many match in all as 'total', and the "
				"'next_offset' to list the next ones from, or null after the last. click_ui_item clicks them.",
			.InputSchema = std::move(listSchema),
			.ReadOnly = true,
			.Call = [&editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = RequireItems(editor))
					return *error;
				return ListItems(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "click_ui_item",
			.Title = "Click UI item",
			.Description =
				"Clicks an item of the user interface as a hand does: the item of the last frame that shows the text "
				"'item' or has it as its whole label (see list_ui_items), in the window 'window' when it is given, "
				"unless it is disabled. The mouse goes to the middle of what is visible of the item, and unless another "
				"window covers it there or a dialog waits for an answer, the button goes down and up, a frame each, once "
				"a click before can no longer make a double click with it. While a menu or another popup that the item "
				"is no part of is open, the left button would only close it and is refused, unless the item is a window, "
				"which comes to the front as the popup closes; the right button closes it as it goes down, and reaches "
				"the items that act on it going up, such as those that open a context menu; the middle button would do "
				"nothing and is refused, and so is every click while a game that plays has locked the cursor. The frames after it show what the click did: "
				"one, and more while the user interface still moves, as when a window appears, until two frames in a "
				"row draw the same items in the same places, ten in all at most. Every frame is 1/60 second long and "
				"moves a game that plays and is not paused on, as time passes for hands. Gives back the 'item' as "
				"list_ui_items describes it after the click, or null when the click took it away, as from a menu that "
				"closed, and how many 'frames' ran.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"item": { "type": "string", "minLength": 1, "description": "The text that the item shows, or its whole label." },
					"window": { "type": "string", "description": "The name of the window that the item is part of, or what the window shows of it." },
					"button": { "type": "string", "enum": [ "LEFT", "RIGHT", "MIDDLE" ], "description": "The button of the mouse that clicks: LEFT without it." },
					"double": { "type": "boolean", "description": "Whether to click twice, as a double click: false without it." }
				},
				"required": [ "item" ],
				"additionalProperties": false
			})json"),
			// What a click does can be what cannot be had back, such as deleting a file.
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = RequireItems(editor))
					return *error;
				if (std::optional<McpToolResult> error = automation.RequireNoQuestionForUser())
					return *error;
				return ClickItem(editor, arguments);
			}
		});

		Json action = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"move": { "type": "array", "items": { "type": "number" }, "minItems": 2, "maxItems": 2, "description": "Moves the mouse to [x, y], in pixels of the picture of capture_editor." },
				"scroll": { "type": "array", "items": { "type": "number" }, "minItems": 2, "maxItems": 2, "description": "Turns the wheels of the mouse by [horizontal, vertical]: [0, 1] is a notch up." },
				"type": { "type": "string", "minLength": 1, "description": "Types the text into the item that has the keyboard." },
				"wait": { "type": "integer", "minimum": 1, "description": "Runs that many frames without input." }
			},
			"additionalProperties": false
		})json");
		Json& actionProperties = action["properties"];
		actionProperties["move"]["items"]["minimum"] = -(int64_t)MaxPosition;
		actionProperties["move"]["items"]["maximum"] = (int64_t)MaxPosition;
		actionProperties["scroll"]["items"]["minimum"] = -(int64_t)MaxScroll;
		actionProperties["scroll"]["items"]["maximum"] = (int64_t)MaxScroll;
		actionProperties["mouse_down"] = GameTools::GetMouseButtonSchema("Presses the mouse button of that name in strata.MouseButton.");
		actionProperties["mouse_up"] = GameTools::GetMouseButtonSchema("Lets go of the mouse button of that name.");
		actionProperties["key_down"] = GameTools::GetKeySchema("Presses the key of that name in strata.Key, such as 'LEFT_CONTROL' or 'S'.");
		actionProperties["key_up"] = GameTools::GetKeySchema("Lets go of the key of that name.");
		actionProperties["type"]["maxLength"] = GameTools::MaxTextLength;
		actionProperties["wait"]["maximum"] = GameTools::MaxFrames - MaxSettleFrames;

		Json sendSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"actions": { "type": "array", "minItems": 1, "description": "What happens, in order, one action a frame." }
			},
			"required": [ "actions" ],
			"additionalProperties": false
		})json");
		sendSchema["properties"]["actions"]["items"] = std::move(action);
		sendSchema["properties"]["actions"]["maxItems"] = MaxActions;

		automation.AddTool({
			.Name = "send_ui_input",
			.Title = "Send UI input",
			.Description =
				"Gives the editor input as hands do, through its window, one action a frame: like the user's, it "
				"reaches the user interface, the shortcuts of the editor, and the game while its window has the "
				"focus. Each action is an object with one member: 'move' moves the mouse, 'mouse_down' and 'mouse_up' "
				"press a button of the mouse and let go of it, 'scroll' turns the wheels, 'key_down' and 'key_up' press "
				"a key and let go of it, 'type' types text, and 'wait' runs frames without input. What an action "
				"presses, a later one lets go: Ctrl+S is key_down LEFT_CONTROL, key_down S, key_up S, key_up "
				"LEFT_CONTROL, with LEFT_SUPER, the key Command, in the place of LEFT_CONTROL on macOS; a call that "
				"stops early lets go of what it pressed. The frames after the input show what it did, as those after "
				"a click of click_ui_item do. Every frame is 1/60 second long "
				"and moves a game that plays and is not paused on, as time passes for hands. Gives back how many "
				"'frames' ran.",
			.InputSchema = std::move(sendSchema),
			// What hands do can be what cannot be had back, such as deleting a file.
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = RequireInterface(editor))
					return *error;
				if (std::optional<McpToolResult> error = automation.RequireNoQuestionForUser())
					return *error;
				return SendInput(editor, arguments);
			}
		});
	}

}

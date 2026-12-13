#pragma once

#include <Strata/Core/Input.h>
#include <Strata/Events/Event.h>

#include <utility>

namespace Strata::Tests {

	/// Input that nothing has touched, while the object lives and after it: tests of the
	/// input start from it and leave it behind.
	class InputFixture
	{
	public:
		InputFixture()
		{
			Reset();
		}

		~InputFixture()
		{
			Reset();
		}

		InputFixture(const InputFixture&) = delete;
		InputFixture& operator=(const InputFixture&) = delete;

		/// Lets go of everything, and takes back what tests set up: an input that is turned
		/// off, the place and the size of the picture that the mouse is in, and the dead zone
		/// of gamepads.
		static void Reset()
		{
			Input::SetEnabled(true);
			Input::SetMouseTransform({ 0.0f, 0.0f }, { 1.0f, 1.0f });
			Input::SetGamepadDeadZone(Gamepad::DefaultDeadZone);
			Input::Reset();
		}

		/// Has the input hear of an event of the type @p T, made of @p args.
		template<typename T, typename... Args>
		static void Send(Args&&... args)
		{
			T event(std::forward<Args>(args)...);
			Input::OnEvent(event);
		}
	};

}

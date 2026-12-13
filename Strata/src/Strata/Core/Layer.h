#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Timestep.h"
#include "Strata/Events/Event.h"

#include <string>

namespace Strata {

	/// A slice of application behaviour that is updated every frame and receives events.
	///
	/// Layers are updated bottom to top and receive events top to bottom, so an overlay can
	/// consume input before the layers underneath see it.
	class Layer
	{
	public:
		Layer(const std::string& name = "Layer");
		virtual ~Layer() = default;

		/// Called once when the layer is pushed onto the application's layer stack.
		virtual void OnAttach() {}
		/// Called once when the layer is removed or the application shuts down.
		virtual void OnDetach() {}
		/// Called every frame, between Renderer::BeginFrame and Renderer::EndFrame: anything
		/// rendered here is submitted to the GPU when the frame ends.
		virtual void OnUpdate(Timestep ts) {}
		/// Called for every event until a layer marks it as handled.
		virtual void OnEvent(Event& event) {}
		/// Called every frame by the ImGuiLayer once every layer has updated, bottom to top:
		/// layers draw their user interface with ImGui here. Without an ImGuiLayer it is
		/// never called.
		virtual void OnImGuiRender() {}

		/// The name given to the constructor, which tells layers apart while debugging.
		const std::string& GetName() const { return m_DebugName; }
	protected:
		std::string m_DebugName;
	};

}

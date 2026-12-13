#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Layer.h"

#include <vector>

namespace Strata {

	/// Ordered collection of layers. Regular layers come first, overlays always sit on top.
	///
	/// The stack owns its layers: they are detached and deleted when the stack is destroyed.
	class LayerStack
	{
	public:
		LayerStack() = default;
		~LayerStack();

		LayerStack(const LayerStack&) = delete;
		LayerStack& operator=(const LayerStack&) = delete;

		/// Inserts @p layer above the existing regular layers but below all overlays.
		void PushLayer(Layer* layer);
		/// Inserts @p overlay on top of everything.
		void PushOverlay(Layer* overlay);
		/// Detaches and removes @p layer without deleting it: the caller takes ownership back.
		/// Returns false, and does nothing, when it is not one of the regular layers.
		bool PopLayer(Layer* layer);
		/// Detaches and removes @p overlay without deleting it: the caller takes ownership
		/// back. Returns false, and does nothing, when it is not one of the overlays.
		bool PopOverlay(Layer* overlay);
		/// Detaches and deletes every layer, top to bottom.
		void Clear();

		/// The bottom layer. Going forward visits the regular layers first and the overlays last,
		/// the order in which layers update.
		std::vector<Layer*>::iterator begin() { return m_Layers.begin(); }
		/// Past the top layer.
		std::vector<Layer*>::iterator end() { return m_Layers.end(); }
		/// The top layer, for going from top to bottom, the order in which events travel.
		std::vector<Layer*>::reverse_iterator rbegin() { return m_Layers.rbegin(); }
		/// Past the bottom layer, going from top to bottom.
		std::vector<Layer*>::reverse_iterator rend() { return m_Layers.rend(); }

		/// Like begin, for reading.
		std::vector<Layer*>::const_iterator begin() const { return m_Layers.begin(); }
		/// Like end, for reading.
		std::vector<Layer*>::const_iterator end() const { return m_Layers.end(); }
		/// Like rbegin, for reading.
		std::vector<Layer*>::const_reverse_iterator rbegin() const { return m_Layers.rbegin(); }
		/// Like rend, for reading.
		std::vector<Layer*>::const_reverse_iterator rend() const { return m_Layers.rend(); }

		/// The number of layers, overlays included.
		size_t Size() const { return m_Layers.size(); }
	private:
		std::vector<Layer*> m_Layers;
		unsigned int m_LayerInsertIndex = 0;
	};

}

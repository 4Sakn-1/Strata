#include "stpch.h"
#include "Strata/Core/LayerStack.h"

namespace Strata {

	LayerStack::~LayerStack()
	{
		Clear();
	}

	void LayerStack::Clear()
	{
		// Detach top-down so overlays go away before the layers they sit on.
		while (!m_Layers.empty())
		{
			Layer* layer = m_Layers.back();
			m_Layers.pop_back();

			layer->OnDetach();
			delete layer;
		}

		m_LayerInsertIndex = 0;
	}

	void LayerStack::PushLayer(Layer* layer)
	{
		m_Layers.emplace(m_Layers.begin() + m_LayerInsertIndex, layer);
		m_LayerInsertIndex++;
	}

	void LayerStack::PushOverlay(Layer* overlay)
	{
		m_Layers.emplace_back(overlay);
	}

	bool LayerStack::PopLayer(Layer* layer)
	{
		auto it = std::find(m_Layers.begin(), m_Layers.begin() + m_LayerInsertIndex, layer);
		if (it == m_Layers.begin() + m_LayerInsertIndex)
			return false;

		layer->OnDetach();
		m_Layers.erase(it);
		m_LayerInsertIndex--;
		return true;
	}

	bool LayerStack::PopOverlay(Layer* overlay)
	{
		auto it = std::find(m_Layers.begin() + m_LayerInsertIndex, m_Layers.end(), overlay);
		if (it == m_Layers.end())
			return false;

		overlay->OnDetach();
		m_Layers.erase(it);
		return true;
	}

}

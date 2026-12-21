#include "stpch.h"
#include "Strata/Simulation/MaterialTable.h"

#include "Strata/Core/Assert.h"

#include <algorithm>
#include <cmath>

namespace Strata {

	namespace {

		float LimitUnit(float value)
		{
			// A value that is not a number counts as 0, as clamping would keep it.
			return std::isnan(value) ? 0.0f : std::clamp(value, 0.0f, 1.0f);
		}

	}

	MaterialTable::MaterialTable()
	{
		MaterialDefinition empty;
		empty.Name = "Empty";
		empty.Kind = MaterialKind::Empty;
		empty.Density = 0.0f;
		empty.Color = { 0.0f, 0.0f, 0.0f, 0.0f };
		m_Materials.push_back(empty);
	}

	MaterialId MaterialTable::Add(const MaterialDefinition& definition)
	{
		ST_CORE_VERIFY(m_Materials.size() < MaxMaterials, "A material table holds at most {0} materials", MaxMaterials);
		const uint32_t kind = (uint32_t)definition.Kind;
		ST_CORE_VERIFY(kind >= (uint32_t)MaterialKind::Solid && kind <= (uint32_t)MaterialKind::Gas, "Material '{0}' has the kind {1}, which only the empty material has or which is no kind", definition.Name, kind);

		MaterialDefinition limited = definition;
		limited.Density = std::isfinite(definition.Density) ? definition.Density : 0.0f;
		limited.Color = { LimitUnit(definition.Color.r), LimitUnit(definition.Color.g), LimitUnit(definition.Color.b), LimitUnit(definition.Color.a) };
		limited.ColorVariation = LimitUnit(definition.ColorVariation);
		limited.Dispersion = std::min(definition.Dispersion, MaxDispersion);
		m_Materials.push_back(limited);
		return (MaterialId)(m_Materials.size() - 1);
	}

	const MaterialDefinition& MaterialTable::Get(MaterialId id) const
	{
		ST_CORE_VERIFY(id < m_Materials.size(), "There is no material {0} in a table of {1}", (uint32_t)id, m_Materials.size());
		// A failure handler that returns gets the last material rather than memory past the end.
		return m_Materials[std::min<size_t>(id, m_Materials.size() - 1)];
	}

}

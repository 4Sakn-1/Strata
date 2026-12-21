#include "stpch.h"
#include "Strata/Simulation/MaterialRules.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Strata {

	static_assert((MaterialCell::ShadeCount & (MaterialCell::ShadeCount - 1)) == 0, "Shades are picked with a mask");

	namespace {

		bool IsMover(MaterialKind kind)
		{
			return kind == MaterialKind::Powder || kind == MaterialKind::Liquid || kind == MaterialKind::Gas;
		}

		uint8_t ToByte(float value)
		{
			return (uint8_t)std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f);
		}

	}

	MaterialRules::MaterialRules(const MaterialTable& table)
	{
		const uint32_t count = table.GetCount();
		for (uint32_t id = 0; id < count; id++)
		{
			const MaterialDefinition& definition = table.Get((MaterialId)id);
			m_Kinds[id] = definition.Kind;
			m_Blocking[id] = definition.Kind == MaterialKind::Solid || definition.Kind == MaterialKind::Powder;
			m_Moving[id] = IsMover(definition.Kind);
			m_Rising[id] = definition.Kind == MaterialKind::Gas;
			const bool flows = definition.Kind == MaterialKind::Liquid || definition.Kind == MaterialKind::Gas;
			m_Dispersions[id] = (uint8_t)(flows ? definition.Dispersion : 0);
			m_MaxDispersion = std::max<uint32_t>(m_MaxDispersion, m_Dispersions[id]);
			m_Hardness[id] = (uint8_t)(definition.Kind == MaterialKind::Solid ? definition.Hardness : 0);
			m_BreaksInto[id] = (MaterialId)(table.Contains(definition.BreaksInto) ? definition.BreaksInto : 0);

			// Shades from darker to brighter around the colour, alpha as it is.
			for (uint32_t shade = 0; shade < MaterialCell::ShadeCount && id != 0; shade++)
			{
				const float offset = 2.0f * (float)shade / (float)(MaterialCell::ShadeCount - 1) - 1.0f;
				const float factor = 1.0f + definition.ColorVariation * offset;
				const uint8_t bytes[4] = {
					ToByte(definition.Color.r * factor),
					ToByte(definition.Color.g * factor),
					ToByte(definition.Color.b * factor),
					ToByte(definition.Color.a)
				};
				std::memcpy(&m_Palette[id * MaterialCell::ShadeCount + shade], bytes, sizeof(bytes));
			}
		}

		for (uint32_t mover = 0; mover < count; mover++)
		{
			const MaterialKind moverKind = m_Kinds[mover];
			if (!IsMover(moverKind))
				continue;
			const float moverDensity = table.Get((MaterialId)mover).Density;
			for (uint32_t target = 0; target < count; target++)
			{
				const MaterialKind targetKind = m_Kinds[target];
				bool displaces = targetKind == MaterialKind::Empty;
				if (IsMover(targetKind))
				{
					const float targetDensity = table.Get((MaterialId)target).Density;
					displaces = moverKind == MaterialKind::Gas ? targetDensity > moverDensity : targetDensity < moverDensity;
				}
				if (displaces)
					m_Displaces[mover][target >> 6] |= uint64_t(1) << (target & 63);
			}
		}
	}

}

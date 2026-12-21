#pragma once

#include "Strata/Simulation/MaterialCell.h"
#include "Strata/Simulation/MaterialTable.h"

#include <array>
#include <cstdint>

namespace Strata {

	/// The materials of a MaterialTable as the steps of a MaterialWorld look them up: what
	/// every material is and does in tables indexed by its number, so that the simulation of
	/// a cell needs no branches on the definition and no calls.
	class MaterialRules
	{
	public:
		/// Rules for the materials of @p table as it is now.
		explicit MaterialRules(const MaterialTable& table);

		MaterialKind GetKind(MaterialId id) const { return m_Kinds[id]; }
		/// Whether the cells of a material block characters and rays: solids and powders.
		bool IsBlocking(MaterialId id) const { return m_Blocking[id]; }
		/// Whether the cells of a material move: powders, liquids and gases.
		bool Moves(MaterialId id) const { return m_Moving[id]; }
		/// Whether the cells of a material rise rather than fall: gases.
		bool Rises(MaterialId id) const { return m_Rising[id]; }
		/// Whether a cell of @p mover can move into a cell of @p target, trading places with it:
		/// a powder or liquid into empty cells and lighter powders, liquids and gases, a gas into
		/// empty cells and heavier ones.
		bool Displaces(MaterialId mover, MaterialId target) const { return ((m_Displaces[mover][target >> 6] >> (target & 63)) & 1) != 0; }
		/// How far a cell of the material flows sideways in a step; 0 for solids and powders.
		uint32_t GetDispersion(MaterialId id) const { return m_Dispersions[id]; }
		/// The largest dispersion of all materials.
		uint32_t GetMaxDispersion() const { return m_MaxDispersion; }
		/// How much damage a cell of the material takes before it breaks; 0 when it does not.
		uint8_t GetHardness(MaterialId id) const { return m_Hardness[id]; }
		/// What a broken cell of the material turns into.
		MaterialId GetBreaksInto(MaterialId id) const { return m_BreaksInto[id]; }

		/// The colour of a cell as RGBA8 with straight alpha, its bytes in memory in the order
		/// red, green, blue, alpha. Empty cells are transparent black.
		uint32_t GetColor(const MaterialCell& cell) const { return m_Palette[(uint32_t)cell.Material * MaterialCell::ShadeCount + (cell.Shade & (MaterialCell::ShadeCount - 1))]; }

		/// A new cell of material @p id in shade @p shade: a breakable solid with all of its
		/// hardness, and no flags. Empty cells are all zero.
		MaterialCell MakeCell(MaterialId id, uint8_t shade) const
		{
			if (id == 0)
				return {};
			return { id, (uint8_t)(shade & (MaterialCell::ShadeCount - 1)), m_Hardness[id], 0 };
		}
	private:
		std::array<MaterialKind, MaterialTable::MaxMaterials> m_Kinds{};
		std::array<bool, MaterialTable::MaxMaterials> m_Blocking{};
		std::array<bool, MaterialTable::MaxMaterials> m_Moving{};
		std::array<bool, MaterialTable::MaxMaterials> m_Rising{};
		std::array<uint8_t, MaterialTable::MaxMaterials> m_Dispersions{};
		std::array<uint8_t, MaterialTable::MaxMaterials> m_Hardness{};
		std::array<MaterialId, MaterialTable::MaxMaterials> m_BreaksInto{};
		// One bit for every target material, in rows of the movers.
		std::array<std::array<uint64_t, MaterialTable::MaxMaterials / 64>, MaterialTable::MaxMaterials> m_Displaces{};
		std::array<uint32_t, MaterialTable::MaxMaterials * MaterialCell::ShadeCount> m_Palette{};
		uint32_t m_MaxDispersion = 0;
	};

}

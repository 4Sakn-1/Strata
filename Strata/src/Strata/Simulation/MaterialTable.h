#pragma once

#include "Strata/Core/Base.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Strata {

	/// The number of a material in a MaterialTable. 0 is always the empty material, air.
	using MaterialId = uint8_t;

	/// How the cells of a material behave in a MaterialWorld.
	enum class MaterialKind : uint8_t
	{
		Empty = 0, ///< Nothing: air. Only material 0 is empty.
		Solid,     ///< Stays where it is, such as rock or dirt. Can be broken by MaterialWorld::Damage.
		Powder,    ///< Falls, and slides down diagonally into piles, such as sand.
		Liquid,    ///< Falls, slides down diagonally and flows sideways, such as water.
		Gas        ///< Rises, slides up diagonally and flows sideways under ceilings, such as steam.
	};

	/// The bit of a kind in the masks that MaterialWorld::CountInRect takes.
	constexpr uint32_t MaterialKindBit(MaterialKind kind)
	{
		return 1u << (uint32_t)kind;
	}

	/// What a material is: how its cells move, how heavy they are, what they look like and how
	/// they break. Games fill these in from their data.
	///
	/// Values that the simulation cannot use are limited when the definition is added to a
	/// MaterialTable, without a word, as the physics does with its components: colours and
	/// the variation to [0, 1], the dispersion to MaterialTable::MaxDispersion, a density that
	/// is not finite to 0.
	struct MaterialDefinition
	{
		/// What the game calls it. The simulation does not use it.
		std::string Name;
		MaterialKind Kind = MaterialKind::Solid;
		/// How heavy a cell is. Powders and liquids sink through powders, liquids and gases that
		/// are lighter, and gases rise through those that are heavier, by trading places with
		/// them. Only the order of the densities matters; equal ones do not mix.
		float Density = 1.0f;
		/// The colour of the material, straight alpha.
		glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f };
		/// How much the brightness of single cells differs from Color, from 0 (not at all) to 1
		/// (from black to twice as bright). Every cell keeps the shade it was made with, so the
		/// look does not shimmer as cells move.
		float ColorVariation = 0.0f;
		/// How far a liquid flows sideways in a step, and a gas under a ceiling, in cells.
		/// Other kinds do not use it.
		uint32_t Dispersion = 0;
		/// For solids: how much damage a cell takes before it breaks (see MaterialWorld::Damage).
		/// 0 makes the material unbreakable. Other kinds do not use it.
		uint8_t Hardness = 0;
		/// What a broken solid turns into, such as the powder of dirt for a block of dirt. 0
		/// makes it vanish. An id that names no material of the table counts as 0.
		MaterialId BreaksInto = 0;
	};

	/// The materials that a MaterialWorld simulates. The table starts with the empty material,
	/// number 0, and every material added gets the next number.
	class MaterialTable
	{
	public:
		/// The most materials a table holds, the empty one included.
		static constexpr uint32_t MaxMaterials = 256;
		/// The farthest any liquid or gas flows sideways in a step: less than half a chunk of a
		/// MaterialWorld, which keeps the chunks that are simulated at once apart.
		static constexpr uint32_t MaxDispersion = 16;

		/// A table with the empty material alone.
		MaterialTable();

		/// Adds a material and returns its number. The table must not be full (GetCount below
		/// MaxMaterials), and the kind must not be MaterialKind::Empty, which is material 0's
		/// alone. Values the simulation cannot use are limited (see MaterialDefinition).
		MaterialId Add(const MaterialDefinition& definition);

		/// How many materials there are, the empty one included.
		uint32_t GetCount() const { return (uint32_t)m_Materials.size(); }
		/// The definition of material @p id, which has to be in the table.
		const MaterialDefinition& Get(MaterialId id) const;
		/// Whether @p id names a material of the table.
		bool Contains(uint32_t id) const { return id < m_Materials.size(); }
	private:
		std::vector<MaterialDefinition> m_Materials;
	};

}

#pragma once

#include <cstddef>

namespace Strata {

	class EditorAutomation;

	/// The tools that list, make, change and delete the entities of the scene that is open,
	/// and make prefabs of them and copies of prefabs: get_component_schemas, list_entities,
	/// get_entities, create_entity, update_entity, delete_entities, duplicate_entity,
	/// select_entity, instantiate_prefab and save_prefab.
	///
	/// Entities are named by their ids, which list_entities gives, and their components have
	/// the form that scene files give them (see ComponentSchemas). A tool that changes the
	/// scene makes one step of its history, and changes all that it is asked to or nothing:
	/// what cannot be used, by the schemas, the assets or the class of a script, is refused
	/// with the reasons.
	class EntityTools
	{
	public:
		/// How many entities list_entities gives back at most in one call.
		static constexpr size_t MaxListedEntities = 500;
		/// How many ids get_entities and delete_entities take at most.
		static constexpr size_t MaxIDs = 100;

		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}

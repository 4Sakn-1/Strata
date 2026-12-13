#pragma once

#include <Strata/Utils/Json.h>

#include <string>
#include <vector>

namespace Strata {

	/// The components of entities as scene files hold them (see
	/// SceneSerializer::SerializeComponents), described as JSON Schemas for agents: what the
	/// tools that create and change entities take, and what get_component_schemas gives back.
	/// The schemas say what each member is for, and JsonSchema checks values against them.
	class ComponentSchemas
	{
	public:
		/// The schema of an object with a member for every component that an entity can have,
		/// named after it (see ComponentName), whose value is an object of the members of the
		/// component. No member is required: what is left out keeps its value.
		static const Json& Get();
		/// The names of the optional components, which entities can be given and lose, in the
		/// order of OptionalComponents.
		static const std::vector<std::string>& GetOptionalNames();
	};

}

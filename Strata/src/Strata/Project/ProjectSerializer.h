#pragma once

#include "Strata/Project/Project.h"
#include "Strata/Utils/Json.h"

namespace Strata {

	/// The settings of projects as JSON values in the form of project files, for code that
	/// reads and writes them as such rather than as files (see Project::Serialize). Kept apart
	/// from Project so that what only plays games does not see the JSON library.
	class ProjectSerializer
	{
	public:
		/// The members of a project file that hold @p specification, without its version.
		static Json SerializeSpecification(const ProjectSpecification& specification);
		/// Reads the settings that @p json, in the form of a project file, has members for into
		/// @p specification, which keeps the others, as reading a project file does. A member
		/// that cannot be used keeps its value too, after a warning that the innermost
		/// JsonContext reports. Returns false, leaving @p specification as it was, when the
		/// asset directory that @p json names is none inside the project directory, which is
		/// for the caller to report.
		static bool DeserializeSpecification(const Json& json, ProjectSpecification& specification);
	};

}

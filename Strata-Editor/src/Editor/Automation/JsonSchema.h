#pragma once

#include <Strata/Utils/Json.h>

#include <optional>
#include <string>

namespace Strata {

	/// Checks JSON values against JSON Schemas, of which it knows the part that tools use to
	/// describe their arguments (see McpTool::InputSchema):
	/// - "type": one of "object", "array", "string", "number", "integer", "boolean" and
	///   "null", or a list of them. A number without a fractional part that a 64-bit integer
	///   holds is an integer, 2.0 included;
	/// - "properties", "required" and "additionalProperties", which is false or a schema;
	/// - "items", "minItems" and "maxItems";
	/// - "enum", "minimum", "maximum", "minLength" and "maxLength", which counts bytes;
	/// - "description", "title", "default", "examples" and "$schema", which say something
	///   and check nothing.
	class JsonSchema
	{
	public:
		/// Whether @p schema is one that Check knows all of, so that it checks everything that
		/// the schema says. Returns no value when it is, otherwise what is wrong with it.
		static std::optional<std::string> FindProblem(const Json& schema);

		/// Whether @p value fits @p schema, which has to be one that FindProblem finds nothing
		/// wrong with. Returns no value when it does, otherwise what is wrong with it, for
		/// whoever passed the value. Members are named by their path from the top,
		/// "'position[1]' has to be a number", and the value itself is "the value".
		static std::optional<std::string> Check(const Json& schema, const Json& value);
	};

}

#include "Editor/Automation/JsonSchema.h"

#include <cmath>
#include <cstdint>
#include <string_view>

namespace Strata {

	namespace {

		constexpr std::string_view c_Keywords[] = {
			"type", "properties", "required", "additionalProperties", "items", "minItems", "maxItems",
			"enum", "minimum", "maximum", "minLength", "maxLength", "description", "title", "default",
			"examples", "$schema"
		};

		constexpr std::string_view c_Types[] = { "object", "array", "string", "number", "integer", "boolean", "null" };

		template<typename List>
		bool Contains(const List& list, std::string_view value)
		{
			for (std::string_view entry : list)
			{
				if (entry == value)
					return true;
			}
			return false;
		}

		std::string Describe(const std::string& path)
		{
			return path.empty() ? std::string("The value") : "'" + path + "'";
		}

		std::string MemberPath(const std::string& path, const std::string& member)
		{
			return path.empty() ? member : path + "." + member;
		}

		std::string ItemPath(const std::string& path, size_t index)
		{
			return (path.empty() ? std::string("value") : path) + "[" + std::to_string(index) + "]";
		}

		bool IsWholeNumber(const Json& value)
		{
			if (value.is_number_integer())
				return true;
			if (!value.is_number_float())
				return false;

			// Tools read integers as 64-bit integers, which cannot hold every whole number of a
			// double: 1e300 is none for them.
			const double number = value.get<double>();
			return std::isfinite(number) && std::trunc(number) == number && number >= -9223372036854775808.0 && number < 9223372036854775808.0;
		}

		bool HasType(const Json& value, std::string_view type)
		{
			if (type == "object")
				return value.is_object();
			if (type == "array")
				return value.is_array();
			if (type == "string")
				return value.is_string();
			if (type == "number")
				return value.is_number();
			if (type == "integer")
				return IsWholeNumber(value);
			if (type == "boolean")
				return value.is_boolean();
			return value.is_null();
		}

		std::string NameType(std::string_view type)
		{
			if (type == "object")
				return "an object";
			if (type == "array")
				return "an array";
			if (type == "string")
				return "a string";
			if (type == "number")
				return "a number";
			if (type == "integer")
				return "a whole number";
			if (type == "boolean")
				return "true or false";
			return "null";
		}

		std::string NameTypeOf(const Json& value)
		{
			if (value.is_object())
				return "an object";
			if (value.is_array())
				return "an array";
			if (value.is_string())
				return "a string";
			if (value.is_boolean())
				return "a boolean";
			if (value.is_null())
				return "null";
			return "a number";
		}

		// A number as JSON writes it, where a whole one has no fraction: a limit of 100000.0,
		// which a schema made in code may have, reads as 100000.
		std::string FormatNumber(const Json& number)
		{
			if (number.is_number_float())
			{
				// Doubles of this size and below hold every whole number exactly.
				constexpr double c_LargestExact = 9007199254740992.0;
				const double value = number.get<double>();
				if (std::trunc(value) == value && std::abs(value) <= c_LargestExact)
					return Json((int64_t)value).dump();
			}
			return number.dump();
		}

		std::optional<std::string> CheckType(const Json& schema, const Json& value, const std::string& path)
		{
			const Json* type = nullptr;
			if (auto it = schema.find("type"); it != schema.end())
				type = &*it;
			if (!type)
				return std::nullopt;

			if (type->is_string())
			{
				const std::string name = type->get<std::string>();
				if (HasType(value, name))
					return std::nullopt;
				return Describe(path) + " has to be " + NameType(name) + ", not " + NameTypeOf(value);
			}

			std::string expected;
			for (size_t i = 0; i < type->size(); i++)
			{
				const std::string name = (*type)[i].get<std::string>();
				if (HasType(value, name))
					return std::nullopt;

				if (i > 0)
					expected += i + 1 == type->size() ? " or " : ", ";
				expected += NameType(name);
			}
			return Describe(path) + " has to be " + expected + ", not " + NameTypeOf(value);
		}

		std::optional<std::string> CheckValue(const Json& schema, const Json& value, const std::string& path);

		std::optional<std::string> CheckObject(const Json& schema, const Json& value, const std::string& path)
		{
			static const Json c_NoProperties = Json::object();
			const auto propertiesMember = schema.find("properties");
			const Json& properties = propertiesMember != schema.end() ? *propertiesMember : c_NoProperties;

			if (auto required = schema.find("required"); required != schema.end())
			{
				for (const Json& name : *required)
				{
					if (!value.contains(name.get<std::string>()))
						return "'" + MemberPath(path, name.get<std::string>()) + "' is missing";
				}
			}

			const auto additional = schema.find("additionalProperties");
			for (auto it = value.begin(); it != value.end(); ++it)
			{
				const std::string memberPath = MemberPath(path, it.key());
				if (auto property = properties.find(it.key()); property != properties.end())
				{
					if (std::optional<std::string> problem = CheckValue(*property, it.value(), memberPath))
						return problem;
					continue;
				}

				if (additional == schema.end())
					continue;

				if (additional->is_boolean())
				{
					if (additional->get<bool>())
						continue;

					std::string known;
					for (auto property = properties.begin(); property != properties.end(); ++property)
						known += (known.empty() ? "" : ", ") + property.key();
					if (known.empty())
						return Describe(path) + " takes no members, and so not '" + it.key() + "'";
					return "'" + memberPath + "' is unknown: " + (path.empty() ? std::string("the value") : "'" + path + "'") + " takes " + known;
				}

				if (std::optional<std::string> problem = CheckValue(*additional, it.value(), memberPath))
					return problem;
			}

			return std::nullopt;
		}

		std::optional<std::string> CheckArray(const Json& schema, const Json& value, const std::string& path)
		{
			if (auto minimum = schema.find("minItems"); minimum != schema.end() && value.size() < minimum->get<uint64_t>())
				return Describe(path) + " has to hold at least " + FormatNumber(*minimum) + (minimum->get<uint64_t>() == 1 ? " item" : " items");
			if (auto maximum = schema.find("maxItems"); maximum != schema.end() && value.size() > maximum->get<uint64_t>())
				return Describe(path) + " can hold at most " + FormatNumber(*maximum) + (maximum->get<uint64_t>() == 1 ? " item" : " items");

			if (auto items = schema.find("items"); items != schema.end())
			{
				for (size_t i = 0; i < value.size(); i++)
				{
					if (std::optional<std::string> problem = CheckValue(*items, value[i], ItemPath(path, i)))
						return problem;
				}
			}

			return std::nullopt;
		}

		std::optional<std::string> CheckValue(const Json& schema, const Json& value, const std::string& path)
		{
			if (std::optional<std::string> problem = CheckType(schema, value, path))
				return problem;

			if (auto choices = schema.find("enum"); choices != schema.end())
			{
				bool found = false;
				std::string list;
				for (const Json& choice : *choices)
				{
					found |= choice == value;
					list += (list.empty() ? "" : ", ") + (choice.is_string() ? choice.get<std::string>() : choice.dump());
				}
				if (!found)
					return Describe(path) + " has to be one of " + list;
			}

			if (value.is_number())
			{
				const double number = value.get<double>();
				if (auto minimum = schema.find("minimum"); minimum != schema.end() && number < minimum->get<double>())
					return Describe(path) + " has to be at least " + FormatNumber(*minimum);
				if (auto maximum = schema.find("maximum"); maximum != schema.end() && number > maximum->get<double>())
					return Describe(path) + " can be at most " + FormatNumber(*maximum);
			}

			if (value.is_string())
			{
				const size_t length = value.get_ref<const std::string&>().size();
				if (auto minimum = schema.find("minLength"); minimum != schema.end() && length < minimum->get<uint64_t>())
					return minimum->get<uint64_t>() == 1 ? Describe(path) + " cannot be empty" : Describe(path) + " has to be at least " + FormatNumber(*minimum) + " bytes long";
				if (auto maximum = schema.find("maxLength"); maximum != schema.end() && length > maximum->get<uint64_t>())
					return Describe(path) + " can be at most " + FormatNumber(*maximum) + " bytes long";
			}

			if (value.is_object())
				return CheckObject(schema, value, path);
			if (value.is_array())
				return CheckArray(schema, value, path);
			return std::nullopt;
		}

		std::optional<std::string> FindProblemAt(const Json& schema, const std::string& where)
		{
			if (!schema.is_object())
				return where + " is no object";

			for (auto it = schema.begin(); it != schema.end(); ++it)
			{
				if (!Contains(c_Keywords, it.key()))
					return where + " uses '" + it.key() + "', which is not checked";
			}

			if (auto type = schema.find("type"); type != schema.end())
			{
				if (type->is_string())
				{
					if (!Contains(c_Types, type->get<std::string>()))
						return where + " has the unknown type '" + type->get<std::string>() + "'";
				}
				else if (type->is_array() && !type->empty())
				{
					for (const Json& entry : *type)
					{
						if (!entry.is_string() || !Contains(c_Types, entry.get<std::string>()))
							return where + " has a list of types with an entry that is no type";
					}
				}
				else
				{
					return where + " has a 'type' that is neither a type nor a list of them";
				}
			}

			static const Json c_NoProperties = Json::object();
			const auto propertiesMember = schema.find("properties");
			if (propertiesMember != schema.end() && !propertiesMember->is_object())
				return where + " has 'properties' that are no object";
			const Json& properties = propertiesMember != schema.end() ? *propertiesMember : c_NoProperties;
			for (auto it = properties.begin(); it != properties.end(); ++it)
			{
				if (std::optional<std::string> problem = FindProblemAt(it.value(), where + "/properties/" + it.key()))
					return problem;
			}

			if (auto required = schema.find("required"); required != schema.end())
			{
				if (!required->is_array())
					return where + " has a 'required' that is no list";
				for (const Json& name : *required)
				{
					if (!name.is_string() || !properties.contains(name.get<std::string>()))
						return where + " requires a member that 'properties' does not describe";
				}
			}

			if (auto additional = schema.find("additionalProperties"); additional != schema.end() && !additional->is_boolean())
			{
				if (std::optional<std::string> problem = FindProblemAt(*additional, where + "/additionalProperties"))
					return problem;
			}

			if (auto items = schema.find("items"); items != schema.end())
			{
				if (std::optional<std::string> problem = FindProblemAt(*items, where + "/items"))
					return problem;
			}

			// Whole numbers have no sign in JSON: code that writes a schema may store one with
			// a sign, which is a count as long as it is not negative.
			for (std::string_view count : { "minItems", "maxItems", "minLength", "maxLength" })
			{
				const auto member = schema.find(std::string(count));
				if (member != schema.end() && !member->is_number_unsigned() && !(member->is_number_integer() && member->get<int64_t>() >= 0))
					return where + " has a '" + std::string(count) + "' that is no count";
			}

			for (std::string_view limit : { "minimum", "maximum" })
			{
				if (auto member = schema.find(std::string(limit)); member != schema.end() && !member->is_number())
					return where + " has a '" + std::string(limit) + "' that is no number";
			}

			if (auto choices = schema.find("enum"); choices != schema.end() && (!choices->is_array() || choices->empty()))
				return where + " has an 'enum' that is no list of choices";

			return std::nullopt;
		}

	}

	std::optional<std::string> JsonSchema::FindProblem(const Json& schema)
	{
		return FindProblemAt(schema, "The schema");
	}

	std::optional<std::string> JsonSchema::Check(const Json& schema, const Json& value)
	{
		return CheckValue(schema, value, {});
	}

}

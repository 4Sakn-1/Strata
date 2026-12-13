#pragma once

#include "Strata/Core/UUID.h"

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	/// The JSON value every file format of the engine is built from. Object members keep the
	/// order they were added in, so saved files are stable and pleasant to read and to diff.
	using Json = nlohmann::ordered_json;

	/// Names what is being read for as long as it lives, usually a file. The warnings
	/// JsonUtils logs about members it cannot use start with that name. Contexts nest; the
	/// innermost one counts. A context belongs to the thread that made it.
	///
	/// A context can collect those problems instead, for a reader that refuses what it cannot
	/// use rather than taking defaults: what is reported while it is the innermost context,
	/// or one inside it that does not collect itself, is kept in it and not logged.
	class JsonContext
	{
	public:
		/// What becomes of the members that cannot be used.
		enum class Problems
		{
			Log = 0, ///< They are logged as warnings, unless a context around this one collects them.
			Collect  ///< They are kept in the context (see GetProblems).
		};

		/// Makes the context called @p name, usually the path of a file, the innermost of the
		/// thread until it is destroyed. With Problems::Collect it keeps what is reported
		/// meanwhile. Contexts end in the reverse order of their making, as scopes do.
		explicit JsonContext(std::string_view name, Problems problems = Problems::Log);
		~JsonContext();

		JsonContext(const JsonContext&) = delete;
		JsonContext& operator=(const JsonContext&) = delete;

		/// What the context collected, in the order it was reported: a sentence for every
		/// member that could not be used, which starts with the name of the innermost context
		/// at the time. Empty for a context that logs.
		const std::vector<std::string>& GetProblems() const { return m_Problems; }
	private:
		// Collects or logs @p problem, which says of a member that it cannot be used, as the
		// innermost context of the thread has it.
		static void Report(std::string_view problem);
	private:
		std::string m_Name;
		JsonContext* m_Previous;
		// The context that keeps what is reported while this one is the innermost: this one,
		// one around it, or none.
		JsonContext* m_Collector;
		// Collected also while the context is const, as contexts in place usually are.
		mutable std::vector<std::string> m_Problems;

		friend class JsonUtils;
	};

	/// Reading and writing JSON without surprises.
	///
	/// Files are edited by people, tools and other versions of the engine, so reading is
	/// forgiving: the getters return the fallback for a member that is missing, and for one
	/// that has the wrong type they report a warning through the innermost JsonContext, which
	/// logs or collects it, and return the fallback as well. They never throw.
	class JsonUtils
	{
	public:
		/// How deep objects and arrays may be nested in text that Parse accepts. Far more than
		/// any file of the engine needs, and little enough for a value to be handled by
		/// functions that call themselves.
		static constexpr int MaxDepth = 64;

		/// Parses UTF-8 JSON text. Returns false and describes the problem in @p error when
		/// the text is not valid JSON or is nested more than MaxDepth levels deep.
		static bool Parse(std::string_view text, Json& result, std::string& error);

		/// Parses the text of a file the engine saves: an object with a "Version" member.
		/// @p kind says what the file is in the messages, "scene" for example, and @p name
		/// which one. Returns false and logs an error when the text is not such an object,
		/// or when it has a version that @p newestVersion and the versions before it are not:
		/// a file from a newer build is refused rather than read wrongly. A file without a
		/// version is taken to have the newest.
		static bool ParseFile(std::string_view text, std::string_view kind, std::string_view name, int newestVersion, Json& root);

		/// Formats a value as indented text that ends with a newline. Arrays of plain values,
		/// which is what vectors and colors are, take one line. Invalid UTF-8 inside strings
		/// is replaced rather than reported.
		static std::string ToString(const Json& value);

		/// The member @p key of @p object, or null when @p object is not an object or has no
		/// such member.
		static const Json* Find(const Json& object, std::string_view key);
		/// Like Find, for a member that has to be an object itself.
		static const Json* FindObject(const Json& object, std::string_view key);
		/// Like Find, for a member that has to be an array.
		static const Json* FindArray(const Json& object, std::string_view key);

		/// The member @p key when it is true or false, else @p fallback. Numbers are not booleans.
		static bool GetBool(const Json& object, std::string_view key, bool fallback);
		/// Numbers with a fraction and numbers an int cannot hold are not integers.
		static int GetInt(const Json& object, std::string_view key, int fallback);
		/// Like GetInt, for a number that has to be between @p minimum and @p maximum.
		static int GetInt(const Json& object, std::string_view key, int fallback, int minimum, int maximum);
		/// A whole number from 0 to 4294967295, as the bits of a mask are written.
		static uint32_t GetUInt32(const Json& object, std::string_view key, uint32_t fallback);
		/// Numbers a float cannot hold are refused rather than turned into infinity.
		static float GetFloat(const Json& object, std::string_view key, float fallback);
		/// Like GetFloat, for a number that has to be between @p minimum and @p maximum.
		static float GetFloat(const Json& object, std::string_view key, float fallback, float minimum, float maximum);
		/// The member @p key when it is text, else @p fallback.
		static std::string GetString(const Json& object, std::string_view key, std::string_view fallback = {});
		/// The member @p key when it is a vector as FromVec2 writes it (see ToVec2), else
		/// @p fallback.
		static glm::vec2 GetVec2(const Json& object, std::string_view key, const glm::vec2& fallback);
		/// Like GetVec2, for a vector of 3 numbers.
		static glm::vec3 GetVec3(const Json& object, std::string_view key, const glm::vec3& fallback);
		/// Like GetVec2, for a vector of 4 numbers, as colors are written.
		static glm::vec4 GetVec4(const Json& object, std::string_view key, const glm::vec4& fallback);
		/// Identifiers are written as strings: many JSON tools cannot represent 64-bit numbers.
		/// Returns the null identifier when the member is missing or not an identifier.
		static UUID GetUUID(const Json& object, std::string_view key);

		/// Reports what the getters report about a member they cannot use (see JsonContext), for
		/// a reader that asks more of a value than its type. @p expected says what the value has
		/// to be: "a number greater than 0". Does nothing when @p object has no such member.
		static void WarnUnusable(const Json& object, std::string_view key, std::string_view expected);

		/// Reads an enumeration written by FromEnum. @p names lists the name of every value;
		/// their case does not matter when reading.
		template<typename T, size_t N>
		static T GetEnum(const Json& object, std::string_view key, const std::pair<T, std::string_view> (&names)[N], T fallback)
		{
			const Json* member = Find(object, key);
			if (!member)
				return fallback;

			if (const std::optional<T> value = ToEnum(*member, names))
				return *value;

			std::string expected = "one of";
			for (size_t i = 0; i < N; i++)
			{
				expected += i == 0 ? " " : ", ";
				expected += names[i].second;
			}

			ReportUnusable(key, *member, expected);
			return fallback;
		}

		/// The enumeration value that @p value names, read as GetEnum reads it, or no value
		/// when it names none of @p names. Logs nothing.
		template<typename T, size_t N>
		static std::optional<T> ToEnum(const Json& value, const std::pair<T, std::string_view> (&names)[N])
		{
			if (!value.is_string())
				return std::nullopt;

			for (const auto& [candidate, name] : names)
			{
				if (EqualsIgnoreCase(value.get_ref<const std::string&>(), name))
					return candidate;
			}

			return std::nullopt;
		}

		/// A float as the shortest decimal number that reads back as the same float: 0.1f is
		/// written as 0.1, not as 0.10000000149011612. Values that JSON cannot express (NaN,
		/// infinity) become null, which reads back as the fallback.
		static Json FromFloat(float value);
		/// An array of the 2 parts, each written as FromFloat writes it.
		static Json FromVec2(const glm::vec2& value);
		/// An array of the 3 parts, each written as FromFloat writes it.
		static Json FromVec3(const glm::vec3& value);
		/// An array of the 4 parts, each written as FromFloat writes it.
		static Json FromVec4(const glm::vec4& value);
		/// The identifier as a string of decimal digits, which GetUUID and ToUUID read.
		static Json FromUUID(UUID value);
		/// Reads an identifier written by FromUUID. Returns the null identifier for anything
		/// else.
		static UUID ToUUID(const Json& value);
		/// Reads a vector written by FromVec2 and the others: an array of as many numbers as
		/// the vector has parts, each of which a float holds. Returns no value for anything
		/// else, and logs nothing.
		static std::optional<glm::vec2> ToVec2(const Json& value);
		/// Like ToVec2, for 3 numbers.
		static std::optional<glm::vec3> ToVec3(const Json& value);
		/// Like ToVec2, for 4 numbers.
		static std::optional<glm::vec4> ToVec4(const Json& value);

		/// The name of an enumeration value, or null when @p names does not list it.
		template<typename T, size_t N>
		static Json FromEnum(T value, const std::pair<T, std::string_view> (&names)[N])
		{
			for (const auto& [candidate, name] : names)
			{
				if (candidate == value)
					return std::string(name);
			}

			return nullptr;
		}
	private:
		static bool EqualsIgnoreCase(std::string_view a, std::string_view b);
		static void ReportUnusable(std::string_view key, const Json& value, std::string_view expected);
	};

}

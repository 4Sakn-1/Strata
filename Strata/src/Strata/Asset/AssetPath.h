#pragma once

#include <string>
#include <string_view>

namespace Strata {

	/// Asset paths name the files of a project: "Textures/Player.png".
	///
	/// They are relative to the project's asset directory, use forward slashes and compare
	/// without regard to the case of ASCII letters. That makes a project behave the same on
	/// case-sensitive and case-insensitive file systems, and inside an asset pack.
	class AssetPath
	{
	public:
		/// Cleans up a path: converts backslashes, resolves "." and ".." and removes repeated
		/// and trailing slashes. Returns an empty string for anything that is not a valid asset
		/// path: an empty or absolute path, one that leaves the asset directory through "..",
		/// or one with a name some platform cannot store. Those are names with the characters
		/// < > : " | ? * or control characters, names that end in a dot or a space, and the
		/// device names of Windows such as "NUL" and "con.txt".
		static std::string Normalize(std::string_view path);

		/// The string two paths are compared by: normalized, with ASCII letters in lower case.
		/// Empty for invalid paths.
		static std::string ToKey(std::string_view path);

		/// What the keys of all files inside @p directory start with: "textures/" for
		/// "Textures", and nothing for the asset directory itself, which is written as an
		/// empty path or ".". Returns false when @p directory is not a valid path.
		static bool ToKeyPrefix(std::string_view directory, std::string& prefix);

		/// Whether two paths name the same asset. Invalid paths equal nothing.
		static bool Equals(std::string_view a, std::string_view b);

		/// Where @p path leads once the folder or file at @p from is at @p to: to @p to from
		/// @p from itself, and from a path inside the folder @p from to the same path inside
		/// @p to ("Art/Ship.png" from "Textures/Ship.png" when "Textures" became "Art"). The
		/// paths are normalized. Returns an empty string for a path that the move does not
		/// touch, and when one of the three is not a valid path.
		static std::string Follow(std::string_view path, std::string_view from, std::string_view to);

		/// The lower-case extension including the dot (".png"), or an empty string.
		static std::string GetExtension(std::string_view path);
		/// The part after the last slash ("Player.png").
		static std::string GetFileName(std::string_view path);
		/// The file name without its extension ("Player").
		static std::string GetStem(std::string_view path);
		/// The part before the last slash ("Textures"), or an empty string.
		static std::string GetDirectory(std::string_view path);
	};

}

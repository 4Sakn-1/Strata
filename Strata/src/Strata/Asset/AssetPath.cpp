#include "stpch.h"
#include "Strata/Asset/AssetPath.h"

namespace Strata {

	namespace {

		bool IsForbiddenCharacter(char character)
		{
			switch (character)
			{
				case '<':
				case '>':
				case ':':
				case '"':
				case '|':
				case '?':
				case '*':
					return true;
			}

			return (unsigned char)character < 0x20 || character == 0x7F;
		}

		char ToLowerAscii(char character)
		{
			return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
		}

		void ToLowerAscii(std::string& text)
		{
			for (char& character : text)
				character = ToLowerAscii(character);
		}

		// Windows reserves these names for devices, whatever follows the first dot: "NUL",
		// "con.txt" and "aux.tar.gz" cannot be files there. In the numbered ones it takes the
		// superscript digits one, two and three for digits as well.
		bool IsDeviceName(std::string_view name)
		{
			std::string stem(name.substr(0, name.find('.')));
			ToLowerAscii(stem);

			if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul")
				return true;

			if (!stem.starts_with("com") && !stem.starts_with("lpt"))
				return false;

			const std::string_view number = std::string_view(stem).substr(3);
			if (number.size() == 1)
				return number[0] >= '0' && number[0] <= '9';

			return number == "\xC2\xB9" || number == "\xC2\xB2" || number == "\xC2\xB3";
		}

		// Cleans up a path that is relative to the asset directory. An empty result names the
		// asset directory itself. Returns false for a path that is not valid.
		bool Resolve(std::string_view path, std::string& result)
		{
			result.clear();

			if (!path.empty() && (path.front() == '/' || path.front() == '\\'))
				return false;

			std::vector<std::string_view> segments;
			size_t start = 0;
			while (start < path.size())
			{
				size_t end = path.find_first_of("/\\", start);
				if (end == std::string_view::npos)
					end = path.size();

				const std::string_view segment = path.substr(start, end - start);
				start = end + 1;

				if (segment.empty() || segment == ".")
					continue;

				if (segment == "..")
				{
					if (segments.empty())
						return false;

					segments.pop_back();
					continue;
				}

				for (const char character : segment)
				{
					if (IsForbiddenCharacter(character))
						return false;
				}

				// Windows silently drops trailing dots and spaces, which would make two different
				// asset paths name the same file.
				if (segment.back() == '.' || segment.back() == ' ')
					return false;

				if (IsDeviceName(segment))
					return false;

				segments.push_back(segment);
			}

			for (const std::string_view segment : segments)
			{
				if (!result.empty())
					result += '/';
				result += segment;
			}

			return true;
		}

	}

	std::string AssetPath::Normalize(std::string_view path)
	{
		// The asset directory itself resolves to an empty path too: it is not an asset.
		std::string result;
		Resolve(path, result);
		return result;
	}

	std::string AssetPath::ToKey(std::string_view path)
	{
		std::string key = Normalize(path);
		ToLowerAscii(key);
		return key;
	}

	bool AssetPath::ToKeyPrefix(std::string_view directory, std::string& prefix)
	{
		if (!Resolve(directory, prefix))
			return false;

		ToLowerAscii(prefix);
		if (!prefix.empty())
			prefix += '/';

		return true;
	}

	bool AssetPath::Equals(std::string_view a, std::string_view b)
	{
		const std::string keyA = ToKey(a);
		return !keyA.empty() && keyA == ToKey(b);
	}

	std::string AssetPath::Follow(std::string_view path, std::string_view from, std::string_view to)
	{
		const std::string normalized = Normalize(path);
		const std::string fromKey = ToKey(from);
		const std::string target = Normalize(to);
		if (normalized.empty() || fromKey.empty() || target.empty())
			return {};

		// Keys are as long as the paths they are made of, as only ASCII letters change.
		std::string key = normalized;
		ToLowerAscii(key);
		if (key == fromKey)
			return target;
		if (key.size() > fromKey.size() && key[fromKey.size()] == '/' && key.starts_with(fromKey))
			return target + normalized.substr(fromKey.size());
		return {};
	}

	std::string AssetPath::GetExtension(std::string_view path)
	{
		const std::string fileName = GetFileName(path);
		const size_t dot = fileName.rfind('.');
		if (dot == std::string::npos || dot == 0)
			return {};

		std::string extension = fileName.substr(dot);
		ToLowerAscii(extension);
		return extension;
	}

	std::string AssetPath::GetFileName(std::string_view path)
	{
		const size_t slash = path.find_last_of("/\\");
		return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
	}

	std::string AssetPath::GetStem(std::string_view path)
	{
		const std::string fileName = GetFileName(path);
		const size_t dot = fileName.rfind('.');
		if (dot == std::string::npos || dot == 0)
			return fileName;

		return fileName.substr(0, dot);
	}

	std::string AssetPath::GetDirectory(std::string_view path)
	{
		const size_t slash = path.find_last_of("/\\");
		return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
	}

}

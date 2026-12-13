#include <Strata/Asset/AssetPath.h>

#include <catch2/catch_test_macros.hpp>

using namespace Strata;

TEST_CASE("Asset paths are normalized", "[asset][assetpath]")
{
	CHECK(AssetPath::Normalize("Textures/Player.png") == "Textures/Player.png");
	CHECK(AssetPath::Normalize("Textures\\Player.png") == "Textures/Player.png");
	CHECK(AssetPath::Normalize("Textures//Enemies///Bat.png") == "Textures/Enemies/Bat.png");
	CHECK(AssetPath::Normalize("./Textures/./Player.png") == "Textures/Player.png");
	CHECK(AssetPath::Normalize("Textures/Enemies/../Player.png") == "Textures/Player.png");
	CHECK(AssetPath::Normalize("Textures/") == "Textures");
	CHECK(AssetPath::Normalize("Player.png") == "Player.png");

	SECTION("names keep their case and may contain spaces and non-ASCII characters")
	{
		CHECK(AssetPath::Normalize("Mes Textures/H\xC3\xA9ros.png") == "Mes Textures/H\xC3\xA9ros.png");
		CHECK(AssetPath::Normalize("a.b/c.d.e") == "a.b/c.d.e");
		CHECK(AssetPath::Normalize(".hidden/file") == ".hidden/file");
	}
}

TEST_CASE("Invalid asset paths are rejected", "[asset][assetpath]")
{
	SECTION("empty paths")
	{
		CHECK(AssetPath::Normalize("").empty());
		CHECK(AssetPath::Normalize(".").empty());
		CHECK(AssetPath::Normalize("a/..").empty());
	}

	SECTION("absolute paths")
	{
		CHECK(AssetPath::Normalize("/Textures/Player.png").empty());
		CHECK(AssetPath::Normalize("\\Textures\\Player.png").empty());
		CHECK(AssetPath::Normalize("C:/Textures/Player.png").empty());
		CHECK(AssetPath::Normalize("C:\\Textures\\Player.png").empty());
		CHECK(AssetPath::Normalize("\\\\server\\share\\Player.png").empty());
	}

	SECTION("paths that leave the asset directory")
	{
		CHECK(AssetPath::Normalize("..").empty());
		CHECK(AssetPath::Normalize("../Player.png").empty());
		CHECK(AssetPath::Normalize("Textures/../../Player.png").empty());
		CHECK(AssetPath::Normalize("Textures\\..\\..\\Player.png").empty());
	}

	SECTION("names that do not work on every platform")
	{
		CHECK(AssetPath::Normalize("Textures/Pla*yer.png").empty());
		CHECK(AssetPath::Normalize("Textures/Player?.png").empty());
		CHECK(AssetPath::Normalize("Textures/<Player>.png").empty());
		CHECK(AssetPath::Normalize("Textures/Pl\"ayer.png").empty());
		CHECK(AssetPath::Normalize("Textures/Pl|ayer.png").empty());
		CHECK(AssetPath::Normalize("Textures/Player.png:stream").empty());
		CHECK(AssetPath::Normalize(std::string_view("Textures/Pl\0ayer.png", 20)).empty());
		CHECK(AssetPath::Normalize("Textures/Pl\tayer.png").empty());
		CHECK(AssetPath::Normalize("Textures/Player.png.").empty());
		CHECK(AssetPath::Normalize("Textures/Player.png ").empty());
		CHECK(AssetPath::Normalize("Textures /Player.png").empty());
		CHECK(AssetPath::Normalize("Textures/.../Player.png").empty());
	}
}

TEST_CASE("Asset paths cannot use the device names of Windows", "[asset][assetpath]")
{
	// On Windows these names open a device instead of a file, whatever their extension.
	for (const char* path : { "NUL", "nul", "con.png", "Textures/PRN.txt", "aux.tar.gz", "Audio/Com1", "LPT9.wav", "com0/Player.png", "Aux/Player.png" })
	{
		CAPTURE(path);
		CHECK(AssetPath::Normalize(path).empty());
	}

	// The numbered ones also count with a superscript one, two or three.
	for (const char* path : { "COM\xC2\xB9", "lpt\xC2\xB2.txt", "Audio/Com\xC2\xB3.wav" })
	{
		CAPTURE(path);
		CHECK(AssetPath::Normalize(path).empty());
	}

	// Names that merely contain one are fine.
	for (const char* path : { "console.png", "Icons/icon.png", "nul_file.txt", "com10.txt", "comx.txt", "com.txt", "lpt.txt", "my.nul", "Textures/auxiliary/Player.png", "com\xE2\x81\xB4.txt", "com\xC2\xB9\xC2\xB2.txt" })
	{
		CAPTURE(path);
		CHECK(AssetPath::Normalize(path) == path);
	}
}

TEST_CASE("Asset directories turn into key prefixes", "[asset][assetpath]")
{
	std::string prefix = "stale";

	SECTION("directories")
	{
		REQUIRE(AssetPath::ToKeyPrefix("Textures", prefix));
		CHECK(prefix == "textures/");

		REQUIRE(AssetPath::ToKeyPrefix("Textures\\Enemies/", prefix));
		CHECK(prefix == "textures/enemies/");

		REQUIRE(AssetPath::ToKeyPrefix("./Textures/Enemies/..", prefix));
		CHECK(prefix == "textures/");
	}

	SECTION("the asset directory itself has no prefix")
	{
		for (const char* directory : { "", ".", "./", "Textures/.." })
		{
			CAPTURE(directory);
			prefix = "stale";
			REQUIRE(AssetPath::ToKeyPrefix(directory, prefix));
			CHECK(prefix.empty());
		}
	}

	SECTION("invalid directories")
	{
		for (const char* directory : { "..", "../Textures", "/Textures", "\\Textures", "Text*", "C:/Textures", "nul" })
		{
			CAPTURE(directory);
			CHECK_FALSE(AssetPath::ToKeyPrefix(directory, prefix));
		}
	}
}

TEST_CASE("Asset paths compare without regard to case", "[asset][assetpath]")
{
	CHECK(AssetPath::ToKey("Textures\\Player.PNG") == "textures/player.png");
	CHECK(AssetPath::ToKey("../Player.png").empty());

	CHECK(AssetPath::Equals("Textures/Player.png", "textures\\PLAYER.png"));
	CHECK(AssetPath::Equals("./Textures/Player.png", "Textures/Sub/../Player.png"));
	CHECK_FALSE(AssetPath::Equals("Textures/Player.png", "Textures/Player2.png"));

	// Invalid paths are equal to nothing, not even to each other.
	CHECK_FALSE(AssetPath::Equals("", ""));
	CHECK_FALSE(AssetPath::Equals("../a", "../a"));

	// Only ASCII letters are folded: the result must not depend on the platform's locale.
	CHECK(AssetPath::ToKey("H\xC3\x89ROS.png") == "h\xC3\x89ros.png");
}

TEST_CASE("Asset paths follow the folders and files that move", "[asset][assetpath]")
{
	// The file itself, and what is in a folder.
	CHECK(AssetPath::Follow("Textures/Ship.png", "Textures/Ship.png", "Art/Hero.png") == "Art/Hero.png");
	CHECK(AssetPath::Follow("Textures/Ships/Big.png", "Textures", "Art/Pictures") == "Art/Pictures/Ships/Big.png");
	CHECK(AssetPath::Follow("Textures", "Textures", "Art") == "Art");

	// Paths compare without regard to case, and the part below the folder keeps its spelling.
	CHECK(AssetPath::Follow("textures/Ships/BIG.png", "TEXTURES", "Art") == "Art/Ships/BIG.png");
	CHECK(AssetPath::Follow("Textures\\Ships\\.\\Big.png", "./Textures/", "Art//Pictures/") == "Art/Pictures/Ships/Big.png");
	CHECK(AssetPath::Follow("\xC3\x84pfel/Rot.png", "\xC3\x84PFEL", "Obst") == "Obst/Rot.png");

	// What the move does not touch: other folders, the folder a file is in, and files and
	// folders whose names begin alike.
	CHECK(AssetPath::Follow("Sounds/Ship.ogg", "Textures", "Art").empty());
	CHECK(AssetPath::Follow("Textures", "Textures/Ship.png", "Art").empty());
	CHECK(AssetPath::Follow("Textures2/Ship.png", "Textures", "Art").empty());
	CHECK(AssetPath::Follow("Textures/Ship.png.meta", "Textures/Ship.png", "Art/Ship.png").empty());
	// Only ASCII letters are folded, as in keys.
	CHECK(AssetPath::Follow("\xC3\x84pfel/Rot.png", "\xC3\xA4pfel", "Obst").empty());

	// Invalid paths, and the asset directory itself, which cannot move.
	CHECK(AssetPath::Follow("", "Textures", "Art").empty());
	CHECK(AssetPath::Follow("../Ship.png", "..", "Art").empty());
	CHECK(AssetPath::Follow("Textures/Ship.png", "", "Art").empty());
	CHECK(AssetPath::Follow("Textures/Ship.png", ".", "Art").empty());
	CHECK(AssetPath::Follow("Textures/Ship.png", "Textures", "").empty());
	CHECK(AssetPath::Follow("Textures/Ship.png", "Textures", "../Art").empty());
	CHECK(AssetPath::Follow("Textures/Ship.png", "Textures", "Art?").empty());
}

TEST_CASE("Asset paths are taken apart", "[asset][assetpath]")
{
	CHECK(AssetPath::GetExtension("Textures/Player.PNG") == ".png");
	CHECK(AssetPath::GetExtension("Scenes/Main.stscene") == ".stscene");
	CHECK(AssetPath::GetExtension("Archive.tar.gz") == ".gz");
	CHECK(AssetPath::GetExtension("Textures/Player").empty());
	CHECK(AssetPath::GetExtension("Textures.old/Player").empty());
	CHECK(AssetPath::GetExtension(".gitignore").empty());
	CHECK(AssetPath::GetExtension("").empty());

	CHECK(AssetPath::GetFileName("Textures/Enemies/Bat.png") == "Bat.png");
	CHECK(AssetPath::GetFileName("Textures\\Bat.png") == "Bat.png");
	CHECK(AssetPath::GetFileName("Bat.png") == "Bat.png");
	CHECK(AssetPath::GetFileName("").empty());

	CHECK(AssetPath::GetStem("Textures/Enemies/Bat.png") == "Bat");
	CHECK(AssetPath::GetStem("Archive.tar.gz") == "Archive.tar");
	CHECK(AssetPath::GetStem("Textures/Player") == "Player");
	CHECK(AssetPath::GetStem(".gitignore") == ".gitignore");

	CHECK(AssetPath::GetDirectory("Textures/Enemies/Bat.png") == "Textures/Enemies");
	CHECK(AssetPath::GetDirectory("Textures\\Bat.png") == "Textures");
	CHECK(AssetPath::GetDirectory("Bat.png").empty());
}

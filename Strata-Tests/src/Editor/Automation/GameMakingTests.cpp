#include "Editor/Automation/AutomationTestUtils.h"
#include "GraphicsTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	// A game of falling blocks as an agent writes it. The well has 6 columns and 10 rows,
	// deals its pieces in a fixed order and lets them fall a row every half second. Left and
	// Right move a piece, Up turns it, Down lets it fall faster and Space drops it. Full rows
	// go away and score a point each, and the game ends when a piece finds no room at the top.
	constexpr std::string_view c_WellScript = R"py(
		import strata
		from strata import Entity, Input, Key, Log, Script, Text

		# The pieces in the order the well deals them, by the cells they cover: (column, row),
		# rows counted up from the bottom of the piece.
		PIECES = [
			[(0, 0)],
			[(0, 0), (1, 0), (0, 1), (1, 1)],
			[(0, 0), (1, 0), (2, 0)],
			[(0, 0), (1, 0), (0, 1)],
		]

		class Well(Script):
			columns: int = 6
			rows: int = 10
			fall_interval: float = 0.5
			block: str = "Prefabs/Block.stprefab"
			score_text: Entity | None = None

			def on_create(self):
				self.landed = {}
				self.score = 0
				self.dealt = 0
				self.show_score()
				self.deal()

			def on_update(self, timestep):
				if self.piece is None:
					return
				if Input.is_key_just_pressed(Key.LEFT):
					self.shift(-1, 0)
				if Input.is_key_just_pressed(Key.RIGHT):
					self.shift(1, 0)
				if Input.is_key_just_pressed(Key.UP):
					self.turn()
				if Input.is_key_just_pressed(Key.SPACE):
					while self.shift(0, -1):
						pass
					self.land()
					return
				interval = self.fall_interval / 10 if Input.is_key_pressed(Key.DOWN) else self.fall_interval
				self.time += timestep
				while self.piece is not None and self.time >= interval:
					self.time -= interval
					if not self.shift(0, -1):
						self.land()

			def deal(self):
				cells = PIECES[self.dealt % len(PIECES)]
				self.dealt += 1
				width = max(column for column, row in cells) + 1
				height = max(row for column, row in cells) + 1
				origin = ((self.columns - width) // 2, self.rows - height)
				self.piece = None
				if not self.fits(cells, origin):
					Log.info(f"Game over with a score of {self.score}")
					strata.quit()
					return
				self.piece = cells
				self.origin = origin
				self.blocks = [self.scene.instantiate(self.block, self.entity) for _ in cells]
				self.time = 0.0
				self.place()

			def fits(self, cells, origin):
				for column, row in cells:
					column += origin[0]
					row += origin[1]
					if not (0 <= column < self.columns and 0 <= row < self.rows) or (column, row) in self.landed:
						return False
				return True

			def place(self):
				for block, (column, row) in zip(self.blocks, self.piece):
					block.transform.position = (self.origin[0] + column + 0.5, self.origin[1] + row + 0.5)

			def shift(self, columns, rows):
				origin = (self.origin[0] + columns, self.origin[1] + rows)
				if not self.fits(self.piece, origin):
					return False
				self.origin = origin
				self.place()
				return True

			def turn(self):
				# A quarter turn clockwise, in the corner where the piece is.
				width = max(column for column, row in self.piece) + 1
				turned = [(row, width - 1 - column) for column, row in self.piece]
				if self.fits(turned, self.origin):
					self.piece = turned
					self.place()

			def land(self):
				for block, (column, row) in zip(self.blocks, self.piece):
					self.landed[(self.origin[0] + column, self.origin[1] + row)] = block
				self.clear_rows()
				self.deal()

			def clear_rows(self):
				# The rows above a full one move down by as many rows as went away below them.
				cleared = 0
				for row in range(self.rows):
					if all((column, row) in self.landed for column in range(self.columns)):
						for column in range(self.columns):
							self.landed.pop((column, row)).destroy()
						cleared += 1
					elif cleared:
						for column in range(self.columns):
							block = self.landed.pop((column, row), None)
							if block is not None:
								self.landed[(column, row - cleared)] = block
								block.transform.position = (column + 0.5, row - cleared + 0.5)
				if cleared:
					self.score += cleared
					self.show_score()

			def show_score(self):
				if self.score_text:
					self.score_text.get_component(Text).text = f"Score {self.score}"
	)py";

	using Cells = std::set<std::pair<int, int>>;

	constexpr glm::ivec4 c_BlockColor = { 224, 160, 48, 255 };
	constexpr glm::ivec4 c_WellColor = { 0, 0, 102, 255 };
	constexpr glm::ivec4 c_Black = { 0, 0, 0, 255 };

	// The cells of the well that the blocks of the game that plays are in: (column, row).
	Cells GetBlocks(AutomationFixture& fixture)
	{
		const Json listed = fixture.CallForJson("list_entities", ParseJson(R"json({ "name": "Block", "game": true })json"));
		Json arguments;
		arguments["ids"] = Json::array();
		for (const Json& entity : listed.at("entities"))
			arguments["ids"].push_back(entity.at("id"));
		if (arguments["ids"].empty())
			return {};

		arguments["game"] = true;
		const Json entities = fixture.CallForJson("get_entities", arguments);
		Cells cells;
		for (const Json& entity : entities.at("entities"))
		{
			const Json& translation = entity.at("components").at("Transform").at("Translation");
			cells.emplace((int)std::floor(translation.at(0).get<float>()), (int)std::floor(translation.at(1).get<float>()));
		}
		// No two blocks share a cell.
		CHECK(cells.size() == arguments["ids"].size());
		return cells;
	}

	// Runs a frame of the editor in which the game hears @p key go down.
	Cells Press(AutomationFixture& fixture, const std::string& key)
	{
		Json arguments;
		arguments["keys"] = Json::array({ key });
		CHECK(fixture.CallForJson("run_frames", arguments).at("frames") == 1);
		return GetBlocks(fixture);
	}

	// The pixel in the middle of the cell (@p column, @p row) of the well in a picture of the
	// game: the camera shows 13 units of height around the origin, and the well reaches from
	// -3 to 3 in x and from -5 to 5 in y.
	glm::ivec4 GetCellPixel(const Image& picture, int column, int row)
	{
		const float unit = picture.GetHeight() / 13.0f;
		const glm::vec2 world = { column - 2.5f, row - 4.5f };
		const uint32_t x = (uint32_t)(picture.GetWidth() / 2.0f + world.x * unit);
		const uint32_t y = (uint32_t)(picture.GetHeight() / 2.0f - world.y * unit);
		return glm::ivec4(picture.GetPixel(x, y));
	}

}

TEST_CASE("Agents make a game with the tools alone, play it and export it", "[editor][automation][e2e]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Automation-Falling-Blocks");
	AutomationFixture fixture;

	// A project of its own, whose game starts with the scene that comes with it.
	Json arguments;
	arguments["directory"] = FileSystem::ToString(directory / "Project");
	arguments["name"] = "Falling Blocks";
	CHECK(fixture.CallForJson("new_project", arguments).at("project").at("start_scene") == "Scenes/Main.stscene");

	// What the scripts and the components can be, as an agent reads it first.
	CHECK_THAT(fixture.CallForText("get_scripting_api"), ContainsSubstring("class Script:"));
	const Json schemas = fixture.CallForJson("get_component_schemas");
	CHECK(schemas.at("properties").contains("Script"));
	CHECK(schemas.at("properties").contains("Text"));

	// A block with a lighter edge, as pixel art, and a prefab of it that the script deals.
	const Json image = fixture.CallForJson("create_image", ParseJson(R"json({
		"path": "Textures/Block.png",
		"rows": [ "oooooooo", "o######o", "o######o", "o######o", "o######o", "o######o", "o######o", "oooooooo" ],
		"palette": { "o": "#F0D080", "#": "#E0A030" },
		"filter": "Nearest"
	})json"));
	CHECK(image.at("width") == 8);
	CHECK(image.at("height") == 8);
	arguments = Json::object();
	arguments["path"] = "Scripts/Well.py";
	arguments["text"] = Dedent(c_WellScript);
	CHECK(fixture.CallForJson("write_file", arguments).at("path") == "Scripts/Well.py");
	const Json block = fixture.CallForJson("create_entity", ParseJson(R"json({
		"name": "Block",
		"components": { "SpriteRenderer": { "Texture": "Textures/Block.png", "OrderInLayer": 1 } }
	})json"));
	arguments = Json::object();
	arguments["id"] = block.at("id");
	arguments["path"] = "Prefabs/Block.stprefab";
	CHECK(fixture.CallForJson("save_prefab", arguments).at("entities") == 1);
	arguments = Json::object();
	arguments["ids"] = Json::array({ block.at("id") });
	CHECK(fixture.CallForJson("delete_entities", arguments).at("deleted") == 1);

	// The score over the well, which the script names in a field, the well with its
	// background, and a camera that sees all of it.
	const Json score = fixture.CallForJson("create_entity", ParseJson(R"json({
		"name": "Score",
		"components": {
			"Transform": { "Translation": [0, 5.6, 0], "Scale": [0.6, 0.6] },
			"Text": { "Text": "Score 0", "Alignment": "Center" }
		}
	})json"));
	arguments = ParseJson(R"json({
		"name": "Well",
		"components": {
			"Transform": { "Translation": [-3, -5, 0] },
			"Script": { "File": "Scripts/Well.py", "Class": "Well", "Fields": { "score_text": { "Type": "Entity", "Value": null } } }
		}
	})json");
	arguments["components"]["Script"]["Fields"]["score_text"]["Value"] = score.at("id");
	const Json well = fixture.CallForJson("create_entity", arguments);
	arguments = ParseJson(R"json({
		"name": "Background",
		"components": {
			"Transform": { "Translation": [3, 5, 0], "Scale": [6, 10] },
			"SpriteRenderer": { "Color": [0, 0, 0.4, 1] }
		}
	})json");
	arguments["parent"] = well.at("id");
	fixture.CallForJson("create_entity", arguments);
	const Json cameras = fixture.CallForJson("list_entities", ParseJson(R"json({ "component": "Camera" })json"));
	REQUIRE(cameras.at("total") == 1);
	arguments = ParseJson(R"json({ "components": { "Camera": { "OrthographicSize": 13, "BackgroundColor": [0, 0, 0, 1] } } })json");
	arguments["id"] = cameras.at("entities").at(0).at("id");
	fixture.CallForJson("update_entity", arguments);
	CHECK(fixture.CallForJson("save_scene").at("scene").at("unsaved_changes") == false);

	// The scene as the game starts with it: the well around the middle, on the background of
	// the camera. A unit is 20 pixels.
	{
		const ToolResult rendered = fixture.Call("render_scene", ParseJson(R"json({ "width": 260, "height": 260 })json"));
		REQUIRE_FALSE(rendered.IsError);
		REQUIRE(rendered.Images.size() == 1);
		const Image picture = Image::Decode(rendered.Images[0].Bytes, "render_scene");
		REQUIRE(picture);
		CHECK(ColorsMatch(glm::ivec4(picture.GetPixel(130, 130)), c_WellColor));
		CHECK(ColorsMatch(glm::ivec4(picture.GetPixel(30, 130)), c_Black));
	}

	// The game deals its first piece, a block in the middle of the top row, as it starts.
	const Json started = fixture.CallForJson("get_editor_state").at("log");
	CHECK(fixture.CallForJson("play_game").at("game").at("playing") == true);
	CHECK(GetBlocks(fixture) == Cells{ { 2, 9 } });

	// The block goes to the right wall and drops, and the square comes next.
	CHECK(Press(fixture, "RIGHT") == Cells{ { 3, 9 } });
	CHECK(Press(fixture, "RIGHT") == Cells{ { 4, 9 } });
	CHECK(Press(fixture, "RIGHT") == Cells{ { 5, 9 } });
	CHECK(Press(fixture, "RIGHT") == Cells{ { 5, 9 } });
	CHECK(Press(fixture, "SPACE") == Cells{ { 5, 0 }, { 2, 8 }, { 3, 8 }, { 2, 9 }, { 3, 9 } });

	// The square goes to the left wall, and the line comes next.
	CHECK(Press(fixture, "LEFT") == Cells{ { 5, 0 }, { 1, 8 }, { 2, 8 }, { 1, 9 }, { 2, 9 } });
	CHECK(Press(fixture, "LEFT") == Cells{ { 5, 0 }, { 0, 8 }, { 1, 8 }, { 0, 9 }, { 1, 9 } });
	CHECK(Press(fixture, "SPACE") == Cells{ { 5, 0 }, { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, 9 }, { 2, 9 }, { 3, 9 } });

	// The line has no room to turn at the top. It fills the bottom row, which goes away and
	// scores, and the corner comes next.
	CHECK(Press(fixture, "UP") == Cells{ { 5, 0 }, { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 }, { 1, 9 }, { 2, 9 }, { 3, 9 } });
	CHECK(Press(fixture, "RIGHT") == Cells{ { 5, 0 }, { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 }, { 2, 9 }, { 3, 9 }, { 4, 9 } });
	CHECK(Press(fixture, "SPACE") == Cells{ { 0, 0 }, { 1, 0 }, { 2, 8 }, { 3, 8 }, { 2, 9 } });
	arguments = Json::object();
	arguments["ids"] = Json::array({ score.at("id") });
	arguments["game"] = true;
	CHECK(fixture.CallForJson("get_entities", arguments).at("entities").at(0).at("components").at("Text").at("Text") == "Score 1");

	// The corner turns, and falls a row in half a second.
	CHECK(Press(fixture, "UP") == Cells{ { 0, 0 }, { 1, 0 }, { 2, 8 }, { 2, 9 }, { 3, 9 } });
	CHECK(fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2, "frame_time": 0.25 })json")).at("frames") == 2);
	CHECK(GetBlocks(fixture) == Cells{ { 0, 0 }, { 1, 0 }, { 2, 7 }, { 2, 8 }, { 3, 8 } });

	// The picture shows the blocks where they are, and the well where the row went away.
	{
		const ToolResult captured = fixture.Call("capture_game");
		INFO("capture_game gave back: " << (captured.Texts.empty() ? std::string() : captured.Texts[0]));
		REQUIRE_FALSE(captured.IsError);
		REQUIRE(captured.Images.size() == 1);
		const Image picture = Image::Decode(captured.Images[0].Bytes, "capture_game");
		REQUIRE(picture);
		CHECK(ColorsMatch(GetCellPixel(picture, 0, 0), c_BlockColor));
		CHECK(ColorsMatch(GetCellPixel(picture, 1, 0), c_BlockColor));
		CHECK(ColorsMatch(GetCellPixel(picture, 5, 0), c_WellColor));
		CHECK(ColorsMatch(GetCellPixel(picture, 2, 7), c_BlockColor));
		CHECK(ColorsMatch(GetCellPixel(picture, 3, 7), c_WellColor));
		CHECK(ColorsMatch(GetCellPixel(picture, 3, 8), c_BlockColor));
	}

	// Pieces that drop where they are dealt pile up in the middle: the sixth finds no room
	// for the square after it, and the game ends.
	for (int drop = 1; drop <= 5; drop++)
	{
		INFO("Drop " << drop);
		Press(fixture, "SPACE");
		REQUIRE(fixture.CallForJson("get_editor_state").at("game").at("playing") == true);
	}
	CHECK(fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "SPACE" ], "frames": 10 })json")).at("frames") == 1);
	const Json ended = fixture.CallForJson("get_editor_state").at("game");
	CHECK(ended.at("playing") == false);
	CHECK(ended.at("exit_code") == 0);
	arguments = Json::object();
	arguments["since"] = started.at("next");
	const Json gameOver = ParseJson(R"json({ "level": "info", "source": "application", "text": "Game over with a score of 1" })json");
	const Json logged = fixture.CallForJson("get_log", arguments);
	CHECK(std::count(logged.at("messages").begin(), logged.at("messages").end(), gameOver) == 1);

	// The game as it is saved goes to players, and plays without them until it ends.
	arguments = Json::object();
	arguments["directory"] = FileSystem::ToString(directory / "Game");
	const Json exported = fixture.CallForJson("export_game", arguments);
	CHECK(exported.at("unsaved_changes_left_out") == false);
	const std::filesystem::path log = directory / "Game.log";
	const ProcessResult result = RunProcess(FileSystem::ToPath(exported.at("executable").get<std::string>()), {
		"--headless", "--fixed-timestep", "0.125", "--frames", "2000", "--log", FileSystem::ToString(log) });
	REQUIRE(result.Started);
	INFO("The game wrote:\n" << result.Output);
	CHECK(result.ExitCode == 0);
	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, ContainsSubstring("[info] APP: Game over with a score of 0"));
	CHECK_THAT(*text, !ContainsSubstring("] [error] "));
}

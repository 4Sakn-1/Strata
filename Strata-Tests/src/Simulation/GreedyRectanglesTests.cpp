#include <Strata/Simulation/GreedyRectangles.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

using namespace Strata;

TEST_CASE("Greedy rectangles merge runs with the rows below them that have the same run", "[simulation][greedy-rectangles]")
{
	// .XX.
	// .XX.
	// XXXX: a longer run, which stays whole.
	std::array<uint64_t, 3> rows = { 0b0110, 0b0110, 0b1111 };
	std::vector<CellRect> rects;
	GreedyRectangles::Cover(rows, 10, 20, rects);
	REQUIRE(rects.size() == 2);
	CHECK(rects[0] == CellRect{ 11, 20, 2, 2 });
	CHECK(rects[1] == CellRect{ 10, 22, 4, 1 });
	CHECK(rows == std::array<uint64_t, 3>{ 0, 0, 0 });

	// A slope: every row one cell wider than the one above is a rectangle of its own.
	std::array<uint64_t, 4> slope = { 0b1, 0b11, 0b111, 0b1111 };
	rects.clear();
	GreedyRectangles::Cover(slope, 0, 0, rects);
	REQUIRE(rects.size() == 4);
	for (int32_t y = 0; y < 4; y++)
		CHECK(rects[(size_t)y] == CellRect{ 0, y, y + 1, 1 });
}

TEST_CASE("Greedy rectangles cover rows of 64 cells and runs apart", "[simulation][greedy-rectangles]")
{
	// A full row over two rows, then two runs at the edges of the row.
	std::array<uint64_t, 3> rows = { ~uint64_t(0), ~uint64_t(0), (uint64_t(1) << 63) | 0b11 };
	std::vector<CellRect> rects = { CellRect{ 1, 2, 3, 4 } };
	GreedyRectangles::Cover(rows, 0, 0, rects);
	REQUIRE(rects.size() == 4);
	CHECK(rects[0] == CellRect{ 1, 2, 3, 4 });
	CHECK(rects[1] == CellRect{ 0, 0, 64, 2 });
	CHECK(rects[2] == CellRect{ 0, 2, 2, 1 });
	CHECK(rects[3] == CellRect{ 63, 2, 1, 1 });
}

TEST_CASE("Greedy rectangles of nothing are none", "[simulation][greedy-rectangles]")
{
	std::array<uint64_t, 64> rows{};
	std::vector<CellRect> rects;
	GreedyRectangles::Cover(rows, 0, 0, rects);
	CHECK(rects.empty());
	GreedyRectangles::Cover({}, 0, 0, rects);
	CHECK(rects.empty());
}

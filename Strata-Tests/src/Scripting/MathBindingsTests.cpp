#include "ScriptTestUtils.h"

#include <catch2/catch_test_macros.hpp>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("Vectors are made of numbers, of sequences of numbers and of other vectors", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from fractions import Fraction
		from strata import Vec2, Vec3, Vec4

		assert Vec2() == Vec2(0, 0) and Vec3() == Vec3(0, 0, 0) and Vec4() == Vec4(0, 0, 0, 0)
		assert Vec2(1.5) == Vec2(1.5, 0)
		assert Vec3(y=2) == Vec3(0, 2, 0)
		assert Vec4(1, 2, 3, 4) == Vec4(x=1, y=2, z=3, w=4)

		assert Vec2((1, 2)) == Vec2(1, 2)
		assert Vec3([1, 2, 3]) == Vec3(1, 2, 3)
		assert Vec4(range(4)) == Vec4(0, 1, 2, 3)
		assert Vec2(Vec2(3, 4)) == Vec2(3, 4)
		assert Vec2(Vec3(1, 2, 3).xy) == Vec2(1, 2)

		# Anything that Python turns into a float, which the parts are.
		assert Vec2(True, Fraction(1, 4)) == Vec2(1, 0.25)
		assert type(Vec2(1, 2).x) is float
		assert Vec2(0.1, 0).x == 0.10000000149011612
	)py"));
}

TEST_CASE("Vectors are not made of what is not numbers", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from strata import Vec2, Vec3, Vec4
		from strata_tests import check_raises

		check_raises(ValueError, "a Vec2 is made of 2 numbers, not of 3", Vec2, (1, 2, 3))
		check_raises(ValueError, "a Vec4 is made of 4 numbers, not of 0", Vec4, [])
		check_raises(ValueError, "a Vec3 is made of 3 numbers, not of 2", Vec3, Vec2(1, 2))
		check_raises(TypeError, "a Vec2 is made of numbers, not of 'a'", Vec2, [1, "a"])
		check_raises(TypeError, "a Vec3 is made of numbers, not of None", Vec3, (1, 2, None))
		check_raises(TypeError, "a Vec2 is made of numbers, not of text", Vec2, "12")
		check_raises(TypeError, "a Vec2 is made of numbers, not of text", Vec2, b"12")
		check_raises(TypeError, None, Vec2, "1", 2)
		check_raises(TypeError, None, Vec3, 1, 2, 3, 4)
		check_raises(TypeError, None, Vec2, {"x": 1, "y": 2})
	)py"));
}

TEST_CASE("Vectors do not change", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from strata import Vec2, Vec3, Vec4
		from strata_tests import check_raises

		vector = Vec4(1, 2, 3, 4)
		for part in "xyzw":
			check_raises(AttributeError, f"Vec4.{part} cannot be set: vectors do not change. Make a new one, as with_{part}(value) does",
				setattr, vector, part, 5)
		check_raises(AttributeError, None, setattr, vector, "color", 5)
		assert vector == Vec4(1, 2, 3, 4)

		assert vector.with_x(5) == Vec4(5, 2, 3, 4) and vector.with_w(0) == Vec4(1, 2, 3, 0)
		assert Vec2(1, 2).with_y(-1) == Vec2(1, -1)
		assert Vec3(1, 2, 3).with_z(9) == Vec3(1, 2, 9)

		# Nor are there classes derived from them, whose vectors could.
		def derive():
			class Changing(Vec2):
				pass
		check_raises(TypeError, None, derive)
	)py"));
}

TEST_CASE("Vectors compare, hash and unpack as tuples of their parts do", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		import copy
		import pickle
		from strata import Vec2, Vec3, Vec4
		from strata_tests import check_raises

		assert Vec2(1, 2) == Vec2(1.0, 2.0) and Vec2(1, 2) != Vec2(2, 1)
		assert Vec2(-0.0, 0) == Vec2(0, 0) and hash(Vec2(-0.0, 0)) == hash(Vec2(0, 0))
		assert Vec2(float("nan"), 0) != Vec2(float("nan"), 0)
		# Vectors of other sizes, and the sequences vectors are made of, are other values.
		assert Vec2(0, 0) != Vec3(0, 0, 0) and Vec2(1, 2) != (1, 2) and (1, 2) != Vec2(1, 2)

		assert hash(Vec3(1, 2, 3)) == hash((1.0, 2.0, 3.0))
		assert len({Vec2(1, 2), Vec2(1.0, 2.0), Vec2(2, 1)}) == 2

		assert len(Vec2()) == 2 and len(Vec3()) == 3 and len(Vec4()) == 4
		assert list(Vec3(1, 2, 3)) == [1.0, 2.0, 3.0]
		x, y = Vec2(3, 4)
		assert (x, y) == (3.0, 4.0)
		assert Vec3(1, 2, 3)[0] == 1 and Vec3(1, 2, 3)[2] == 3 and Vec3(1, 2, 3)[-1] == 3 and Vec3(1, 2, 3)[-3] == 1
		check_raises(IndexError, "Vec3 has no part 3", Vec3(1, 2, 3).__getitem__, 3)
		check_raises(IndexError, "Vec3 has no part -4", Vec3(1, 2, 3).__getitem__, -4)

		# Values that do not change are their own copies.
		vector = Vec3(1, 2, 3)
		assert copy.copy(vector) is vector and copy.deepcopy([vector])[0] is vector
		for value in (Vec2(1, -2), vector, Vec4(0.1, 0.2, 0.3, 0.4)):
			restored = pickle.loads(pickle.dumps(value))
			assert type(restored) is type(value) and restored == value, restored
	)py"));
}

TEST_CASE("Vectors show the shortest numbers that are their parts", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from strata import Vec2, Vec3, Vec4

		assert repr(Vec2(1, 2.5)) == "Vec2(1, 2.5)", repr(Vec2(1, 2.5))
		assert repr(Vec3(0.1, -0.0, 1e20)) == "Vec3(0.1, -0, 1e+20)", repr(Vec3(0.1, -0.0, 1e20))
		inf = float("inf")
		assert repr(Vec4(float("nan"), inf, -inf, 3)) == "Vec4(nan, inf, -inf, 3)", repr(Vec4(float("nan"), inf, -inf, 3))
		assert str(Vec2(1, 2)) == "Vec2(1, 2)"
		assert eval(repr(Vec3(0.1, 0.2, 0.3))) == Vec3(0.1, 0.2, 0.3)
	)py"));
}

TEST_CASE("Vectors add, subtract, multiply and divide part by part", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from strata import Vec2, Vec3, Vec4
		from strata_tests import check_raises

		a, b = Vec2(1, 2), Vec2(3, 5)
		assert a + b == Vec2(4, 7) and b - a == Vec2(2, 3) and -a == Vec2(-1, -2)
		assert a * 2 == Vec2(2, 4) and 2 * a == Vec2(2, 4) and a * b == Vec2(3, 10)
		assert b / 2 == Vec2(1.5, 2.5) and b / Vec2(3, 5) == Vec2(1, 1)
		assert Vec4(1, 2, 3, 4) * 0.5 == Vec4(0.5, 1, 1.5, 2)
		assert Vec3(1, 2, 3) - Vec3.ONE == Vec3(0, 1, 2)

		# Sequences do where vectors are expected.
		assert a + (1, 1) == Vec2(2, 3) and a * [2, 3] == Vec2(2, 6)

		check_raises(ZeroDivisionError, "division of a vector by zero", lambda: a / 0)
		check_raises(ZeroDivisionError, "division of a vector by one with a part of zero", lambda: a / Vec2(1, 0))
		check_raises(TypeError, None, lambda: a + Vec3(1, 2, 3))
		check_raises(TypeError, None, lambda: a + 1)
		check_raises(TypeError, None, lambda: a * "x")
	)py"));
}

TEST_CASE("Vectors have lengths, directions and products", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		import math
		from strata import Vec2, Vec3, Vec4

		assert Vec2(3, 4).length() == 5 and Vec2(3, 4).length_squared() == 25
		assert Vec4(1, 1, 1, 1).length() == 2
		assert Vec2(3, 4).normalized() == Vec2(0.6, 0.8)
		assert Vec3(0, 0, -2).normalized() == Vec3(0, 0, -1)

		# Zero has no direction, nor has a vector with a part that is not finite. Vectors
		# whose length no float holds have one.
		assert Vec2().normalized() == Vec2.ZERO
		assert Vec3(float("inf"), 0, 0).normalized() == Vec3.ZERO
		assert Vec2(float("nan"), 1).normalized() == Vec2.ZERO
		huge = Vec2(3e38, 3e38).normalized()
		assert math.isclose(huge.x, math.sqrt(0.5), rel_tol=1e-6) and huge.x == huge.y, huge

		assert Vec2(1, 2).dot(Vec2(3, 4)) == 11 and Vec2(1, 2).dot((3, 4)) == 11
		assert Vec2(1, 1).distance(Vec2(4, 5)) == 5
		assert Vec2(0, 0).lerp(Vec2(10, 20), 0.25) == Vec2(2.5, 5)
		assert Vec3(1, 2, 3).lerp(Vec3(3, 2, 1), 0) == Vec3(1, 2, 3) and Vec3(1, 2, 3).lerp(Vec3(3, 2, 1), 1) == Vec3(3, 2, 1)

		# Angles are floats as well: pi is a little more than math.pi.
		assert Vec2(1, 0).angle() == 0 and math.isclose(Vec2(-1, 0).angle(), math.pi, rel_tol=1e-7)
		assert math.isclose(Vec2(0, 1).angle(), math.pi / 2, rel_tol=1e-7) and math.isclose(Vec2(0, -1).angle(), -math.pi / 2, rel_tol=1e-7)
		turned = Vec2(1, 0).rotated(math.pi / 2)
		assert abs(turned.x) < 1e-7 and turned.y == 1, turned
		turned = Vec2(2, 1).rotated(math.pi)
		assert math.isclose(turned.x, -2, rel_tol=1e-6) and math.isclose(turned.y, -1, rel_tol=1e-6), turned

		assert Vec3(1, 0, 0).cross(Vec3(0, 1, 0)) == Vec3(0, 0, 1) and Vec3(0, 1, 0).cross(Vec3(1, 0, 0)) == Vec3(0, 0, -1)
		assert Vec3(1, 2, 3).xy == Vec2(1, 2) and Vec4(1, 2, 3, 4).xyz == Vec3(1, 2, 3)
	)py"));
}

TEST_CASE("Vectors have names for the most common of them", "[scripting][math]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from strata import Vec2, Vec3, Vec4

		assert Vec2.ZERO == Vec2(0, 0) and Vec2.ONE == Vec2(1, 1)
		assert Vec3.ZERO == Vec3(0, 0, 0) and Vec3.ONE == Vec3(1, 1, 1)
		assert Vec4.ZERO == Vec4(0, 0, 0, 0) and Vec4.ONE == Vec4(1, 1, 1, 1)
		assert Vec2.UP == Vec2(0, 1) and Vec2.DOWN == Vec2(0, -1) and Vec2.LEFT == Vec2(-1, 0) and Vec2.RIGHT == Vec2(1, 0)
	)py"));
}

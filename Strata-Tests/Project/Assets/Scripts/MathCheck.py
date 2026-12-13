"""Checks the vectors of scripts."""

import math

from strata import Vec2, Vec3, Vec4

from Scripts.Checks import Check, close, raises


class MathCheck(Check):
    def on_create(self):
        self.check_vec2()
        self.check_vec3()
        self.check_vec4()
        self.finish()

    def check_vec2(self):
        v = Vec2(3, 4)
        assert (v.x, v.y) == (3, 4)
        assert Vec2() == Vec2.ZERO == Vec2(0, 0) and Vec2.ONE == Vec2(1, 1)
        assert Vec2.UP == Vec2(0, 1) and Vec2.DOWN == Vec2(0, -1)
        assert Vec2.LEFT == Vec2(-1, 0) and Vec2.RIGHT == Vec2(1, 0)
        assert Vec2(v) == v and Vec2([3, 4]) == v and Vec2((3.0, 4.0)) == v
        assert v.with_x(1) == Vec2(1, 4) and v.with_y(1) == Vec2(3, 1)
        assert v.length() == 5 and v.length_squared() == 25
        assert close(v.normalized(), (0.6, 0.8)) and Vec2.ZERO.normalized() == Vec2.ZERO
        assert v.dot((2, 1)) == 10 and v.distance(Vec2.ZERO) == 5
        assert v.lerp((5, 8), 0.5) == Vec2(4, 6)
        assert close(Vec2.UP.angle(), math.pi / 2)
        assert close(Vec2.RIGHT.rotated(math.pi / 2), Vec2.UP)
        assert v + (1, 1) == Vec2(4, 5) and v - Vec2(1, 1) == Vec2(2, 3)
        assert v * 2 == Vec2(6, 8) and 2 * v == Vec2(6, 8) and v * Vec2(2, 3) == Vec2(6, 12)
        assert v / 2 == Vec2(1.5, 2) and v / Vec2(3, 2) == Vec2(1, 2) and -v == Vec2(-3, -4)
        assert len(v) == 2 and v[0] == 3 and v[1] == 4 and tuple(v) == (3, 4)
        # Vectors do not change, and so they can be keys.
        assert all(raises(AttributeError, setattr, v, name, 1) for name in "xy")
        assert {v: "here"}[Vec2(3, 4)] == "here"
        assert raises(ZeroDivisionError, lambda: v / 0)
        assert raises(ValueError, Vec2, [1, 2, 3]) and raises(TypeError, Vec2, "12")

    def check_vec3(self):
        v = Vec3(1, 2, 2)
        assert (v.x, v.y, v.z) == (1, 2, 2) and v.xy == Vec2(1, 2)
        assert Vec3() == Vec3.ZERO == Vec3(0, 0, 0) and Vec3.ONE == Vec3(1, 1, 1)
        assert Vec3(v) == v and Vec3([1, 2, 2]) == v
        assert v.with_x(5) == Vec3(5, 2, 2) and v.with_y(5) == Vec3(1, 5, 2) and v.with_z(5) == Vec3(1, 2, 5)
        assert v.length() == 3 and v.length_squared() == 9
        assert close(v.normalized(), (1 / 3, 2 / 3, 2 / 3)) and Vec3.ZERO.normalized() == Vec3.ZERO
        assert v.dot((1, 1, 1)) == 5 and v.distance((1, 2, 0)) == 2
        assert v.lerp((3, 4, 6), 0.5) == Vec3(2, 3, 4)
        assert Vec3(1, 0, 0).cross((0, 1, 0)) == Vec3(0, 0, 1)
        assert v + (1, 1, 1) == Vec3(2, 3, 3) and v - Vec3(1, 1, 1) == Vec3(0, 1, 1)
        assert v * 2 == Vec3(2, 4, 4) and 2 * v == Vec3(2, 4, 4) and v * Vec3(1, 2, 3) == Vec3(1, 4, 6)
        assert v / 2 == Vec3(0.5, 1, 1) and v / Vec3(1, 2, 4) == Vec3(1, 1, 0.5) and -v == Vec3(-1, -2, -2)
        assert len(v) == 3 and v[2] == 2 and list(v) == [1, 2, 2]
        assert all(raises(AttributeError, setattr, v, name, 1) for name in "xyz") and {v: "here"}[Vec3(1, 2, 2)] == "here"

    def check_vec4(self):
        v = Vec4(1, 2, 2, 4)
        assert (v.x, v.y, v.z, v.w) == (1, 2, 2, 4) and v.xyz == Vec3(1, 2, 2)
        assert Vec4() == Vec4.ZERO == Vec4(0, 0, 0, 0) and Vec4.ONE == Vec4(1, 1, 1, 1)
        assert Vec4(v) == v and Vec4([1, 2, 2, 4]) == v
        assert v.with_x(5) == Vec4(5, 2, 2, 4) and v.with_y(5) == Vec4(1, 5, 2, 4)
        assert v.with_z(5) == Vec4(1, 2, 5, 4) and v.with_w(5) == Vec4(1, 2, 2, 5)
        assert v.length() == 5 and v.length_squared() == 25
        assert close(v.normalized(), (0.2, 0.4, 0.4, 0.8)) and Vec4.ZERO.normalized() == Vec4.ZERO
        assert v.dot((1, 1, 1, 1)) == 9 and v.distance((1, 2, 2, 0)) == 4
        assert v.lerp((3, 4, 6, 8), 0.5) == Vec4(2, 3, 4, 6)
        assert v + (1, 1, 1, 1) == Vec4(2, 3, 3, 5) and v - Vec4(1, 1, 1, 1) == Vec4(0, 1, 1, 3)
        assert v * 2 == Vec4(2, 4, 4, 8) and 2 * v == Vec4(2, 4, 4, 8) and v * Vec4(1, 2, 3, 4) == Vec4(1, 4, 6, 16)
        assert v / 2 == Vec4(0.5, 1, 1, 2) and v / Vec4(1, 2, 4, 8) == Vec4(1, 1, 0.5, 0.5)
        assert -v == Vec4(-1, -2, -2, -4)
        assert len(v) == 4 and v[3] == 4 and tuple(v) == (1, 2, 2, 4)
        assert all(raises(AttributeError, setattr, v, name, 1) for name in "xyzw") and {v: "here"}[Vec4(1, 2, 2, 4)] == "here"

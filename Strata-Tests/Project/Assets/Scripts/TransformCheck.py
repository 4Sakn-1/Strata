"""Checks the transforms of entities, relative to their parents and in the world."""

import math

from strata import Vec2, Vec3

from Scripts.Checks import Check, close, raises


class TransformCheck(Check):
    def on_create(self):
        parent = self.scene.create_entity("Transform parent")
        child = self.scene.create_entity("Transform child", parent)
        outer = parent.transform
        inner = child.transform
        assert outer.entity == parent and inner.entity == child
        assert outer.position == Vec3.ZERO and outer.rotation == 0 and outer.scale == Vec2.ONE

        # A Vec2 keeps the depth.
        outer.position = (1, 2, 3)
        assert outer.position == Vec3(1, 2, 3)
        outer.position = Vec2(4, 5)
        assert outer.position == Vec3(4, 5, 3)

        # The child is a unit along the x axis of its parent, which points up there and is
        # twice as long.
        outer.rotation = math.pi / 2
        outer.scale = (2, 2)
        inner.position = (1, 0)
        assert close(inner.world_position, (4, 7, 3))
        assert close(inner.world_rotation, math.pi / 2) and close(inner.world_scale, (2, 2))
        assert close(outer.world_position, outer.position) and close(outer.world_scale, outer.scale)

        # Where it is put in the world, it is as seen from its parent.
        inner.world_position = (4, 5, 0)
        assert close(inner.position, (0, 0, -3))
        inner.world_position = Vec2(6, 5)
        assert close(inner.position, (0, -1, -3)) and close(inner.world_position, (6, 5, 0))

        inner.rotation = 0.5
        inner.scale = (0.5, 3)
        assert close(inner.world_rotation, math.pi / 2 + 0.5) and close(inner.world_scale, (1, 6))

        # Numbers that are not finite are refused, and a place in the world needs a parent
        # with a size.
        assert raises(ValueError, setattr, outer, "rotation", math.inf)
        assert raises(ValueError, setattr, outer, "position", (math.nan, 0, 0))
        assert raises(TypeError, setattr, outer, "position", "here")
        outer.scale = (0, 1)
        assert raises(ValueError, setattr, inner, "world_position", (1, 1))

        parent.destroy()
        self.finish()

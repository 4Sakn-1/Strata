"""Checks the worlds of material cells: what falls, flows, rises and breaks in them."""

import math

from strata import Material, MaterialKind, MaterialWorld, PixelTexture, SpriteRenderer, Vec2, Vec4

from Scripts.Checks import Check, close, raises

# The numbers of the materials of the worlds below, in the order they are made with them.
ROCK, DIRT, SAND, WATER, STEAM = range(1, 6)


def make_materials():
    """The materials of a small game: dirt breaks into sand, water flows farther than steam."""
    return [
        Material("Rock", MaterialKind.SOLID, density=3, color=(0.4, 0.4, 0.45, 1)),
        Material("Dirt", MaterialKind.SOLID, density=2, color=(0.45, 0.3, 0.15, 1), color_variation=0.2, hardness=10, breaks_into=SAND),
        Material("Sand", MaterialKind.POWDER, density=1.5, color=(0.9, 0.8, 0.5, 1), color_variation=0.25),
        Material("Water", MaterialKind.LIQUID, color=(0.2, 0.4, 0.9, 0.75), dispersion=5),
        Material("Steam", MaterialKind.GAS, density=0.01, color=(0.9, 0.9, 0.9, 0.5), dispersion=3),
    ]


def settle(world):
    """Steps a world until nothing in it moves."""
    for _ in range(3000):
        world.step()
        if world.simulated_cells == 0:
            return
    assert False, "The world still moves after 3000 steps"


class SimulationCheck(Check):
    """Makes worlds of rock, dirt, sand, water and steam, and reads what their cells do."""

    def on_create(self):
        self.check_materials()
        self.check_cells()
        self.check_steps()
        self.check_damage()
        self.check_queries()
        self.check_drawing()
        self.finish()

    def check_materials(self):
        dirt = make_materials()[DIRT - 1]
        assert dirt.name == "Dirt" and dirt.kind == MaterialKind.SOLID and dirt.density == 2
        assert close(dirt.color, (0.45, 0.3, 0.15, 1)) and close(dirt.color_variation, 0.2)
        assert dirt.dispersion == 0 and dirt.hardness == 10 and dirt.breaks_into == SAND

        # What is not said about a material: it is as heavy as water, white, and neither flows nor breaks.
        fog = Material("Fog", MaterialKind.GAS)
        assert fog.density == 1 and fog.color == Vec4.ONE and fog.color_variation == 0
        assert fog.dispersion == 0 and fog.hardness == 0 and fog.breaks_into == 0
        assert [material.kind for material in make_materials()[SAND - 1:]] == [MaterialKind.POWDER, MaterialKind.LIQUID, MaterialKind.GAS]

        assert raises(ValueError, lambda: Material("Fog", MaterialKind.GAS, dispersion=17))
        assert raises(ValueError, lambda: Material("Fog", MaterialKind.GAS, color=(0, 0, 0, 2)))
        assert raises(ValueError, lambda: Material("Fog", MaterialKind.GAS, density=math.inf))
        assert raises(TypeError, Material, "Fog", MaterialKind.GAS, 0.5)
        assert raises(AttributeError, setattr, fog, "hardness", 3)

    def check_cells(self):
        world = MaterialWorld(96, 64, make_materials(), seed=7)
        assert (world.width, world.height, world.seed, world.material_count) == (96, 64, 7, 6)
        assert world.step_count == 0 and 1 <= world.threads <= 8
        world.threads = 2
        assert world.threads == 2

        # Cells are written one by one, by rectangles and by circles: 0, 0 is the top left one.
        world.set_material(3, 2, SAND)
        world.fill_rect(0, 60, 96, 4, ROCK)
        world.fill_circle(48, 30, 2, WATER)
        assert world.get_material(3, 2) == SAND and world.get_material(95, 63) == ROCK
        assert world.get_material(50, 30) == WATER and world.get_material(51, 30) == 0

        # Outside of the world there is nothing to read, and nothing is written.
        world.set_material(-1, 0, SAND)
        world.fill_rect(-10, -10, 5, 5, SAND)
        assert world.get_material(-1, 0) == 0 and world.get_material(96, 0) == 0

        # A byte a cell, row by row.
        assert world.get_materials(46, 30, 5, 1) == bytes([WATER] * 5)
        assert world.get_materials(-1, 59, 3, 2) == bytes([0, 0, 0, 0, ROCK, ROCK])
        world.set_materials(10, 10, 3, 2, bytes([SAND, 0, DIRT, DIRT, DIRT, DIRT]))
        assert world.get_materials(10, 10, 3, 2) == bytes([SAND, 0, DIRT, DIRT, DIRT, DIRT])
        cells = world.get_materials(0, 0, 96, 64)
        copy = MaterialWorld(96, 64, make_materials())
        copy.set_materials(0, 0, 96, 64, bytearray(cells))
        assert copy.get_materials(0, 0, 96, 64) == cells and cells.count(ROCK) == 96 * 4

        assert raises(ValueError, world.set_material, 0, 0, 6)
        assert raises(ValueError, world.fill_circle, 0, 0, -1, SAND)
        assert raises(ValueError, world.set_materials, 0, 0, 2, 2, bytes(3))
        assert raises(ValueError, world.set_materials, 0, 0, 1, 1, bytes([6]))
        assert raises(TypeError, world.set_materials, 0, 0, 1, 1, [SAND])
        assert raises(ValueError, setattr, world, "threads", 0)
        assert raises(ValueError, MaterialWorld, 0, 64, make_materials())
        assert raises(ValueError, MaterialWorld, 8, 8, [Material("Glass", MaterialKind.SOLID, hardness=1, breaks_into=2)])

    def check_steps(self):
        # A basin of rock that is six cells wide inside.
        world = MaterialWorld(8, 16, make_materials(), seed=3, threads=1)
        world.fill_rect(0, 15, 8, 1, ROCK)
        world.fill_rect(0, 0, 1, 16, ROCK)
        world.fill_rect(7, 0, 1, 16, ROCK)

        # A grain of sand falls one cell a step, and comes to lie on the floor.
        world.set_material(3, 2, SAND)
        for _ in range(5):
            world.step()
        assert world.get_material(3, 7) == SAND and world.get_material(3, 2) == 0
        assert world.step_count == 5 and world.simulated_cells > 0 and world.step_milliseconds >= 0
        settle(world)
        assert world.get_material(3, 14) == SAND and world.simulated_cells == 0

        # Water levels out: twelve cells of it are two in each of the six columns.
        world.set_material(3, 14, 0)
        world.fill_rect(1, 2, 1, 12, WATER)
        settle(world)
        assert world.get_materials(1, 13, 6, 2) == bytes([WATER] * 12)
        assert world.get_materials(1, 0, 6, 13) == bytes(6 * 13)

        # Sand sinks through it, and steam rises to the top of the world.
        world.set_material(2, 5, SAND)
        world.set_material(5, 10, STEAM)
        world.step()
        assert world.get_material(2, 6) == SAND and world.get_material(5, 9) == STEAM
        for _ in range(40):
            world.step()
        assert world.get_material(2, 14) == SAND
        assert STEAM in world.get_materials(1, 0, 6, 1)
        cells = world.get_materials(0, 0, 8, 16)
        assert (cells.count(WATER), cells.count(SAND), cells.count(STEAM)) == (12, 1, 1)

    def check_damage(self):
        world = MaterialWorld(32, 32, make_materials())
        world.fill_rect(8, 8, 16, 16, DIRT)
        world.fill_rect(0, 30, 32, 2, ROCK)

        # Dirt takes ten before it breaks into sand: six leave four, which the next six take.
        assert world.damage(16, 16, 2, 6) == 0 and world.get_material(16, 16) == DIRT
        assert world.damage(16, 16, 2, 6) == 13
        assert world.get_material(16, 16) == SAND and world.get_material(18, 16) == SAND and world.get_material(19, 16) == DIRT

        # A block of cells breaks as one. Sand and rock do not break.
        assert world.damage_rect(8, 8, 16, 4, 10) == 64 and world.get_material(8, 8) == SAND
        assert world.damage_rect(8, 8, 16, 4, 255) == 0 and world.damage_rect(0, 30, 32, 2, 255) == 0
        assert raises(ValueError, world.damage, 0, 0, 1, 256)
        assert raises(ValueError, world.damage_rect, 0, 0, 1, 1, -1)

    def check_queries(self):
        # A floor of rock with a pillar of dirt on it, a puddle and a wisp of steam.
        world = MaterialWorld(96, 64, make_materials())
        world.fill_rect(0, 60, 96, 4, ROCK)
        world.fill_rect(40, 50, 4, 10, DIRT)
        world.fill_rect(10, 59, 5, 1, WATER)
        world.set_material(72, 59, STEAM)

        # Solids and powders block; liquids, gases and what lies outside of the world do not.
        assert world.is_blocking(0, 60) and world.is_blocking(40, 50)
        assert not world.is_blocking(10, 59) and not world.is_blocking(72, 59) and not world.is_blocking(-1, 60)
        assert world.any_blocking(38, 48, 4, 4) and not world.any_blocking(0, 0, 40, 50) and not world.any_blocking(10, 59, 5, 1)

        # Rays stop at the side of the pillar and at the top of the floor.
        hit = world.raycast((10.5, 55.5), (60.5, 55.5))
        assert (hit.x, hit.y) == (40, 55) and hit.point == Vec2(40, 55.5) and hit.normal == Vec2(-1, 0) and close(hit.distance, 29.5)
        hit = world.raycast(Vec2(20.5, 10.5), Vec2(20.5, 70.5))
        assert (hit.x, hit.y) == (20, 60) and hit.normal == Vec2(0, -1) and close(hit.distance, 49.5)
        assert world.raycast((0, 0), (90, 40)) is None and world.raycast((9.5, 59.5), (16.5, 59.5)) is None
        assert raises(ValueError, world.raycast, (math.nan, 0), (1, 1))

        # Few rectangles cover what blocks: the floor of each chunk of 64 cells, and the pillar.
        assert sorted(world.collision_rects(0, 0, 96, 64)) == [(0, 60, 64, 4), (40, 50, 4, 10), (64, 60, 32, 4)]
        assert sorted(world.collision_rects(38, 48, 8, 14)) == [(38, 60, 8, 2), (40, 50, 4, 10)]
        assert world.collision_rects(0, 0, 40, 50) == []

    def check_drawing(self):
        # The world as a picture, one texel a cell, on a sprite of its own.
        world = MaterialWorld(96, 64, make_materials())
        world.fill_rect(0, 60, 96, 4, ROCK)
        world.fill_rect(30, 10, 20, 10, SAND)
        texture = PixelTexture(96, 64)
        world.draw(texture)

        entity = self.scene.create_entity("Cells")
        sprite = entity.add_component(SpriteRenderer)
        sprite.texture = texture
        sprite.pixels_per_unit = 16
        assert sprite.texture is texture and sprite.size == Vec2(6, 4)

        # Every draw after the first costs what changed since, and another part of the world all of it.
        world.step()
        world.draw(texture)
        world.draw(texture, 16, -8)
        assert raises(TypeError, world.draw, None)
        assert raises(ValueError, world.draw, texture, 40000, 0)
        entity.destroy()

"""Checks what draws and lights the scene: sprites, circles, texts, cameras and lights."""

import math

from strata import Camera, CircleRenderer, Entity, Light2D, LightType, PixelTexture, SpriteRenderer, Text, TextAlignment, TextVerticalAlignment, Vec2, Vec3, Vec4

from Scripts.Checks import Check, close, raises


class RenderingCheck(Check):
    """Reads what the scene gave the entities that draw, and changes everything about
    entities of its own."""

    crate: Entity | None = None
    ring: Entity | None = None
    title: Entity | None = None
    camera: Entity | None = None
    spot: Entity | None = None
    sheet: Entity | None = None

    def on_create(self):
        self.check_sprite()
        self.check_pixel_texture()
        self.check_circle()
        self.check_text()
        self.check_camera()
        self.check_light()
        self.finish()

    def check_sprite(self):
        # The crate of the scene: sixteen texels to a unit make its texture one unit wide.
        sprite = self.crate.get_component(SpriteRenderer)
        assert sprite.entity == self.crate
        assert sprite.texture == "Textures/Crate.png" and sprite.normal_map == "Textures/CrateNormal.png"
        assert sprite.pixels_per_unit == 16 and sprite.size == Vec2.ONE and sprite.lit and sprite.visible

        # The sheet of the scene, 32 by 16 texels, at sixteen to a unit. Where nothing can be
        # drawn there are no textures, and a sprite is one unit wide and high.
        sheet = self.sheet.get_component(SpriteRenderer)
        textures = sheet.size == Vec2(2, 1)
        assert textures or sheet.size == Vec2.ONE

        entity = self.scene.create_entity("Sprite")
        sprite = entity.add_component(SpriteRenderer)
        assert sprite.color == Vec4.ONE and sprite.texture == "" and sprite.normal_map == ""
        assert sprite.uv_min == Vec2.ZERO and sprite.uv_max == Vec2.ONE and sprite.tiling == Vec2.ONE
        assert sprite.pixels_per_unit == 0 and sprite.size == Vec2.ONE
        assert not sprite.flip_x and not sprite.flip_y and sprite.lit and sprite.visible
        assert sprite.sorting_layer == 0 and sprite.order_in_layer == 0

        sprite.color = (1, 0.5, 0.25, 0.75)
        sprite.texture = "Textures/Tiles.png"
        sprite.normal_map = "Textures/CrateNormal.png"
        sprite.uv_min = (0.5, 0)
        sprite.uv_max = Vec2(1, 1)
        sprite.tiling = (2, 3)
        sprite.pixels_per_unit = 8
        sprite.flip_x = True
        sprite.flip_y = True
        sprite.lit = False
        sprite.visible = False
        sprite.sorting_layer = -2
        sprite.order_in_layer = 7
        assert sprite.color == Vec4(1, 0.5, 0.25, 0.75)
        assert sprite.texture == "Textures/Tiles.png" and sprite.normal_map == "Textures/CrateNormal.png"
        assert sprite.uv_min == Vec2(0.5, 0) and sprite.uv_max == Vec2.ONE and sprite.tiling == Vec2(2, 3)
        assert sprite.pixels_per_unit == 8 and sprite.flip_x and sprite.flip_y and not sprite.lit and not sprite.visible
        assert sprite.sorting_layer == -2 and sprite.order_in_layer == 7
        # The right half of the sheet, at eight texels to a unit.
        assert sprite.size == (Vec2(2, 2) if textures else Vec2.ONE)

        sprite.texture = None
        sprite.normal_map = ""
        assert sprite.texture == "" and sprite.normal_map == "" and sprite.size == Vec2.ONE
        assert raises(TypeError, setattr, sprite, "texture", 5)
        assert raises(ValueError, setattr, sprite, "texture", "../Outside.png")
        assert raises(ValueError, setattr, sprite, "sorting_layer", 1 << 31)
        assert raises(ValueError, setattr, sprite, "color", (math.nan, 0, 0, 1))
        entity.destroy()

    def check_pixel_texture(self):
        # A texture that the script draws itself, four by two texels, on a sprite of its own.
        texture = PixelTexture(4, 2)
        assert (texture.width, texture.height) == (4, 2) and 4096 <= PixelTexture.max_size() <= 16384
        texture.fill((0, 0, 0, 1))
        texture.set_pixels(1, 0, 2, 2, bytes([255, 128, 0, 255] * 4))

        entity = self.scene.create_entity("Pixels")
        sprite = entity.add_component(SpriteRenderer)
        sprite.texture = texture
        sprite.pixels_per_unit = 4
        assert sprite.texture is texture and sprite.size == Vec2(1, 0.5)
        assert raises(ValueError, texture.set_pixels, 3, 0, 2, 1, bytes(8))
        assert raises(ValueError, texture.set_pixels, 0, 0, 1, 1, bytes(3))
        assert raises(TypeError, texture.set_pixels, 0, 0, 1, 1, [0, 0, 0, 0])
        assert raises(ValueError, texture.fill, (0, 0, 0, 2))
        assert raises(ValueError, PixelTexture, 0, 1)
        sprite.texture = ""
        assert sprite.texture == ""
        entity.destroy()

    def check_circle(self):
        # The ring of the scene.
        circle = self.ring.get_component(CircleRenderer)
        assert circle.entity == self.ring and close(circle.thickness, 0.3) and close(circle.fade, 0.1) and circle.lit

        entity = self.scene.create_entity("Circle")
        circle = entity.add_component(CircleRenderer)
        assert circle.color == Vec4.ONE and circle.thickness == 1 and close(circle.fade, 0.005)
        assert not circle.lit and circle.visible and circle.sorting_layer == 0 and circle.order_in_layer == 0
        circle.color = (0.25, 0.5, 0.75, 1)
        circle.thickness = 0.5
        circle.fade = 0.25
        circle.lit = True
        circle.visible = False
        circle.sorting_layer = 3
        circle.order_in_layer = -4
        assert circle.color == Vec4(0.25, 0.5, 0.75, 1) and circle.thickness == 0.5 and circle.fade == 0.25
        assert circle.lit and not circle.visible and circle.sorting_layer == 3 and circle.order_in_layer == -4
        assert raises(ValueError, setattr, circle, "thickness", math.inf)
        entity.destroy()

    def check_text(self):
        # The title of the scene, set in the font file of the project.
        text = self.title.get_component(Text)
        assert text.entity == self.title and text.text == "Strata" and text.font == "Fonts/Roboto-Medium.ttf"
        assert text.alignment == TextAlignment.CENTER
        assert text.vertical_alignment == TextVerticalAlignment.CENTER

        entity = self.scene.create_entity("Text")
        text = entity.add_component(Text)
        assert text.text == "" and text.font == "" and text.color == Vec4.ONE
        assert text.kerning == 0 and text.line_spacing == 0 and text.alignment == TextAlignment.LEFT
        assert text.visible and text.sorting_layer == 0 and text.order_in_layer == 0
        text.text = "Two\nlines"
        text.font = "Fonts/Roboto-Medium.ttf"
        text.color = (1, 1, 0, 0.5)
        text.kerning = 0.125
        text.line_spacing = 0.25
        text.visible = False
        text.sorting_layer = 5
        text.order_in_layer = 6
        assert text.text == "Two\nlines" and text.font == "Fonts/Roboto-Medium.ttf" and text.color == Vec4(1, 1, 0, 0.5)
        assert text.kerning == 0.125 and text.line_spacing == 0.25 and not text.visible
        assert text.sorting_layer == 5 and text.order_in_layer == 6
        for alignment in TextAlignment:
            text.alignment = alignment
            assert text.alignment == alignment
        assert text.vertical_alignment == TextVerticalAlignment.CENTER
        for alignment in TextVerticalAlignment:
            text.vertical_alignment = alignment
            assert text.vertical_alignment == alignment
        assert raises(TypeError, setattr, text, "vertical_alignment", TextAlignment.LEFT)
        text.font = None
        assert text.font == ""
        assert raises(TypeError, setattr, text, "alignment", 1)
        entity.destroy()

    def check_camera(self):
        # The camera of the scene, which the game is seen through.
        camera = self.camera.get_component(Camera)
        assert camera.entity == self.camera and camera.primary and camera.orthographic_size == 10
        assert self.scene.primary_camera == self.camera
        # The shape of what the camera shows is that of the picture, which the viewport
        # gives it: scripts only read it.
        assert camera.aspect_ratio > 0 and raises(AttributeError, setattr, camera, "aspect_ratio", 1)
        # So is its size in pixels. The middle of the view of the game is where the camera is.
        size = camera.viewport_size
        assert size.x > 0 and close(size.x / size.y, camera.aspect_ratio)
        assert raises(AttributeError, setattr, camera, "viewport_size", (1, 1))
        middle = camera.viewport_to_world(size / 2)
        assert close(middle, self.camera.transform.world_position.xy)
        assert close(camera.world_to_viewport(middle), size / 2, 1e-2)

        # Another camera, which is not primary, changes nothing about that.
        entity = self.scene.create_entity("Camera")
        camera = entity.add_component(Camera)
        camera.primary = False
        assert not camera.primary and self.scene.primary_camera == self.camera
        assert close(camera.background_color, (0.1, 0.1, 0.1, 1)) and (camera.near_clip, camera.far_clip) == (-1000, 1000)
        # Nothing has been drawn through it, so its view is 1280 by 720 pixels, 72 to a unit
        # of the ten units it shows. Turned a quarter to the left, the right of its view is up.
        entity.transform.position = (3, -2, 0)
        entity.transform.rotation = math.pi / 2
        assert camera.viewport_size == Vec2(1280, 720)
        assert close(camera.viewport_to_world((640, 360)), (3, -2))
        assert close(camera.viewport_to_world((712, 360)), (3, -1))
        assert close(camera.world_to_viewport((3, -1)), (712, 360), 1e-2)
        assert raises(ValueError, camera.viewport_to_world, (math.nan, 0))
        assert raises(TypeError, camera.world_to_viewport, "middle")
        camera.background_color = (0, 0.25, 0.5, 1)
        camera.orthographic_size = 4
        camera.set_clip(-5, 20)
        assert camera.background_color == Vec4(0, 0.25, 0.5, 1) and camera.orthographic_size == 4
        assert (camera.near_clip, camera.far_clip) == (-5, 20)
        assert raises(ValueError, setattr, camera, "orthographic_size", 0)
        assert raises(ValueError, camera.set_clip, 1, 1)
        assert raises(AttributeError, setattr, camera, "near_clip", 0)
        entity.destroy()

    def check_light(self):
        # The spot light of the scene.
        light = self.spot.get_component(Light2D)
        assert light.entity == self.spot and light.type == LightType.SPOT and light.enabled
        assert light.inner_angle < light.outer_angle

        entity = self.scene.create_entity("Light")
        light = entity.add_component(Light2D)
        assert light.type == LightType.POINT and light.color == Vec3.ONE and light.intensity == 1
        assert (light.radius, light.falloff, light.height) == (5, 1, 1) and light.enabled
        assert close((light.inner_angle, light.outer_angle, light.elevation), (math.radians(20), math.radians(30), math.radians(45)))
        for kind in LightType:
            light.type = kind
            assert light.type == kind
        light.color = (1, 0.5, 0)
        light.intensity = 2
        light.radius = 3
        light.falloff = 0.5
        light.height = 0.25
        light.inner_angle = 0.5
        light.outer_angle = 0.75
        light.elevation = 1.5
        light.enabled = False
        assert light.color == Vec3(1, 0.5, 0) and (light.intensity, light.radius, light.falloff, light.height) == (2, 3, 0.5, 0.25)
        assert (light.inner_angle, light.outer_angle, light.elevation) == (0.5, 0.75, 1.5) and not light.enabled
        assert raises(ValueError, setattr, light, "intensity", math.nan)
        entity.destroy()

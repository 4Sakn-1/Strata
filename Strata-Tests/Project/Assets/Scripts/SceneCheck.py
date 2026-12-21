"""Checks what scripts do with their scene: its entities, its prefabs, its light, its
gravity, its sounds, its time and the files of its assets."""

import json

import strata
from strata import Camera, CircleRenderer, Entity, Scene, Transform, Vec2, Vec3

from Scripts.Checks import Check, close, raises
from Scripts.Spark import Spark


class SceneCheck(Check):
    prefab: str = "Prefabs/Spark.stprefab"
    clip: str = "Audio/Tone.wav"
    camera: Entity | None = None
    spare: Entity | None = None
    ears: Entity | None = None

    def on_create(self):
        scene = self.scene
        assert isinstance(scene, Scene) and strata.scenes() == [scene] and self.entity.scene == scene
        assert scene.time == 0
        self.elapsed = 0.0

        self.check_entities(scene)
        self.check_settings(scene)

        # A scene that cannot be loaded changes nothing; the log says why.
        assert strata.load_scene("Scenes/Missing.stscene") is False

        self.check_asset_files()

        # Two sparks, which play their script until they go out.
        self.sparks = [scene.instantiate(self.prefab), scene.instantiate(self.prefab, self.entity)]
        root, child = self.sparks
        assert root.name == "Spark" and root.parent is None and scene.root_entities[-1] == root
        assert child.parent == self.entity and child != root and child.id != root.id
        assert root.has_component(CircleRenderer) and [glow.name for glow in root.children] == ["Glow"]
        assert isinstance(root.script, Spark) and root.script.speed == 2.0 and Spark.heard == []

    def on_update(self, timestep):
        # This scene goes on, and its time is that of its frames.
        assert strata.scenes() == [self.scene]
        self.elapsed += timestep
        assert close(self.scene.time, self.elapsed, 1e-9)
        if self.finished or any(spark.is_valid for spark in self.sparks):
            return

        assert Spark.heard == ["create", "create", "destroy", "destroy"]
        assert self.scene.find_entity_by_name("Spark") is None
        self.finish()

    def check_entities(self, scene):
        count = scene.entity_count
        assert count == len(scene.entities) and scene.entities[0] == scene.root_entities[0]
        entity = scene.create_entity()
        assert entity.name == "Entity" and entity.parent is None
        assert scene.root_entities[-1] == entity and scene.entities[-1] == entity and scene.entity_count == count + 1
        leaf = scene.create_entity("Leaf", entity)
        assert scene.entities[-2:] == [entity, leaf] and scene.root_entities[-1] == entity
        assert scene.find_entity(leaf.id) == leaf and scene.find_entity(-1) is None
        assert scene.find_entity_by_name("Leaf") == leaf and scene.find_entity_by_name("No such entity") is None

        # A copy comes right after what it copies, with everything below it.
        leaf.add_component(CircleRenderer).thickness = 0.5
        copy = scene.duplicate_entity(entity)
        assert copy != entity and copy.id != entity.id and copy.name == "Entity"
        assert scene.root_entities[-2:] == [entity, copy] and scene.entity_count == count + 4
        assert [below.name for below in copy.children] == ["Leaf"]
        assert copy.children[0].get_component(CircleRenderer).thickness == 0.5

        # Entities are found by what they have.
        assert scene.entities_with(Transform) == scene.entities
        # The game is seen through the first camera that is primary.
        assert scene.entities_with(Camera)[:2] == [self.camera, self.spare]
        assert not self.spare.get_component(Camera).primary and scene.primary_camera == self.camera
        assert scene.entities_with(CircleRenderer, Transform)[-2:] == [leaf, copy.children[0]]
        assert raises(TypeError, scene.entities_with, int)
        assert scene.audio_listener == self.ears

        entity.destroy()
        copy.destroy()

    def check_settings(self, scene):
        # The light that the file of the scene gives it.
        ambient = scene.ambient_color
        assert close(ambient, (0.35, 0.35, 0.45))
        scene.ambient_color = (0.5, 0.25, 1)
        assert scene.ambient_color == Vec3(0.5, 0.25, 1)
        scene.ambient_color = ambient

        # The physics that the project gives its scenes.
        assert scene.gravity == Vec2(0, -10) and close(scene.fixed_timestep, 1 / 50, 1e-9)
        scene.gravity = (1, -5)
        assert scene.gravity == Vec2(1, -5)
        scene.gravity = Vec2(0, -10)

        # Sounds that play once, whatever they are heard from.
        scene.play_one_shot(self.clip)
        scene.play_one_shot(self.clip, 0.5, 2)
        assert raises(ValueError, scene.play_one_shot, self.clip, -1)
        assert raises(ValueError, scene.play_one_shot, self.clip, 1, 0)

    def check_asset_files(self):
        # The files of the assets, from the directory of the project or from the pack of the
        # exported game: the scene that comes last, as its file holds it, and a picture.
        finale = json.loads(strata.read_asset_text("Scenes/Finale.stscene"))
        assert finale["Version"] == 1 and isinstance(finale["Entities"], list)
        assert strata.read_asset_bytes("textures\\CHECKER.png").startswith(b"\x89PNG\r\n\x1a\n")
        assert strata.asset_exists("Scenes/Finale.stscene") and not strata.asset_exists("Scenes")
        assert not strata.asset_exists("Scenes/Missing.stscene")
        assert raises(FileNotFoundError, strata.read_asset_text, "Scenes/Missing.stscene")
        assert raises(ValueError, strata.read_asset_bytes, "../Features.stproj")
        assert raises(TypeError, strata.asset_exists, 1)

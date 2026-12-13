"""Checks the entities of scripts: their names, their places in the hierarchy, their
components, and how they end."""

from strata import (AudioListener, AudioSource, BoxCollider2D, Camera, CapsuleCollider2D, CircleCollider2D, CircleRenderer,
    Entity, Light2D, Rigidbody2D, Script, SpriteRenderer, Text, Transform)

from Scripts.Checks import Check, raises

# The components that entities can be given and can lose.
OPTIONAL = (SpriteRenderer, CircleRenderer, Text, Camera, Light2D, Rigidbody2D, BoxCollider2D, CircleCollider2D,
    CapsuleCollider2D, AudioSource, AudioListener)


class Witness(Script):
    """Tells, frame by frame, whether the entity that it watches was there."""

    watched: Entity | None = None

    def on_create(self):
        self.found = []

    def on_update(self, timestep):
        watched = self.watched
        self.found.append(watched.is_valid and self.scene.find_entity_by_name(watched.name) == watched)


class EntityCheck(Check):
    def on_create(self):
        self.frames = 0
        self.scratch = self.scene.create_entity("Scratch")
        self.check_identity(self.scratch)
        self.check_hierarchy(self.scratch)
        self.check_components(self.scratch)

        # The scratch entity goes with everything below it once every script has had its
        # on_create: it is still there for now.
        self.below = self.scratch.children
        assert len(self.below) == 2
        self.scratch.destroy()
        assert self.scratch.is_valid and self.scratch.name == "Renamed"

    def on_update(self, timestep):
        if self.finished:
            return

        frame = self.frames
        self.frames += 1
        if frame == 0:
            for entity in (self.scratch, *self.below):
                assert isinstance(entity, Entity) and not entity.is_valid and not entity
                assert raises(RuntimeError, lambda: entity.name)
            assert self.scene.find_entity_by_name("Renamed") is None

            # A script that is made now hears of every frame after this one does.
            self.doomed = self.scene.create_entity("Doomed")
            self.witness = self.scene.create_entity("Witness").add_script(Witness)
            self.witness.watched = self.doomed
        elif frame == 1:
            self.doomed.destroy()
        else:
            # What is destroyed in a frame is there until every script has heard of the frame,
            # whatever their order: the witness still found it, and now it is gone.
            assert self.witness.found == [True] and not self.doomed.is_valid
            self.witness.entity.destroy()
            self.finish()

    def check_identity(self, entity):
        assert entity.id > 0 and self.scene.find_entity(entity.id) == entity
        assert entity.scene == self.scene and entity != self.entity
        assert entity.name == "Scratch" and self.scene.find_entity_by_name("Scratch") == entity
        entity.name = "Renamed"
        assert entity.name == "Renamed" and self.scene.find_entity_by_name("Scratch") is None
        assert entity.is_valid and entity

    def check_hierarchy(self, entity):
        scene = self.scene
        child = scene.create_entity("Child", entity)
        assert child.parent == entity and entity.children == [child] and entity.parent is None
        assert entity in scene.root_entities and child not in scene.root_entities

        # An entity is off below one that is off.
        assert entity.active and child.active and child.active_in_hierarchy
        entity.active = False
        assert not entity.active and child.active and not child.active_in_hierarchy
        entity.active = True
        assert child.active_in_hierarchy

        # Entities move between parents and among their siblings.
        other = scene.create_entity("Other", entity)
        assert [sibling.name for sibling in entity.children] == ["Child", "Other"]
        assert child.sibling_index == 0 and other.sibling_index == 1
        other.sibling_index = 0
        assert entity.children == [other, child] and child.sibling_index == 1
        child.set_parent(other)
        assert child.parent == other and entity.children == [other] and other.children == [child]
        child.parent = None
        assert child.parent is None and scene.root_entities[-1] == child
        child.set_parent(entity, False)
        assert entity.children == [other, child]
        assert raises(ValueError, entity.set_parent, child) and raises(ValueError, entity.set_parent, entity)
        assert raises(ValueError, setattr, child, "sibling_index", -1)

    def check_components(self, entity):
        assert entity.has_component(Transform) and isinstance(entity.transform, Transform)
        assert entity.get_component(Transform).entity == entity
        assert raises(ValueError, entity.add_component, Transform) and raises(ValueError, entity.remove_component, Transform)
        assert raises(TypeError, entity.has_component, int)

        for kind in OPTIONAL:
            assert not entity.has_component(kind) and entity.get_component(kind) is None
            assert raises(ValueError, entity.remove_component, kind)
            component = entity.add_component(kind)
            assert isinstance(component, kind) and component.entity == entity
            assert entity.has_component(kind) and isinstance(entity.get_component(kind), kind)
            assert raises(ValueError, entity.add_component, kind)
            entity.remove_component(kind)
            assert not entity.has_component(kind)

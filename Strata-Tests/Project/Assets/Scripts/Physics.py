"""Checks the physics: bodies and what moves them, colliders, contacts, triggers and
queries."""

import math

import strata
from strata import (BoxCollider2D, CapsuleCollider2D, CircleCollider2D, Contact, Entity, RaycastHit, Rigidbody2D,
    RigidbodyType, Vec2)

from Scripts.Checks import Check, close, raises


def top_of(entity):
    """How high the box collider of an entity that is not turned reaches."""
    transform = entity.transform
    box = entity.get_component(BoxCollider2D)
    return transform.world_position.y + (box.offset.y + box.size.y / 2) * transform.world_scale.y


class FallCheck(Check):
    """On a crate above the ground: it falls as gravity says, lands, and leaves the ground
    again when it is kicked."""

    ground: Entity | None = None
    kick: float = 4.0

    def on_create(self):
        self.body = self.entity.get_component(Rigidbody2D)
        self.steps = 0
        self.landed_at = None
        self.kicked = False
        self.heard = []
        assert self.body.type == RigidbodyType.DYNAMIC and self.body.gravity_scale == 1
        # A box one unit across with a density of 2.
        assert close(self.body.mass, 2)

    def on_fixed_update(self, timestep):
        assert timestep == self.scene.fixed_timestep
        body = self.body
        # How far the crate falls in a step at the speed it has now: further than it fell in
        # the step before, while it falls.
        self.fall = abs(body.linear_velocity.y) * timestep
        if self.landed_at is None:
            # Nothing but gravity so far, which adds its part to the velocity in every step.
            assert close(body.linear_velocity, self.scene.gravity * (self.steps * timestep), 1e-3)
        elif not self.kicked and self.steps >= self.landed_at + 30:
            # At rest by now. An impulse changes the velocity at once, by itself divided by
            # the mass.
            assert close(body.linear_velocity, (0, 0), 0.05)
            before = body.linear_velocity
            body.apply_impulse((0, self.kick * body.mass))
            assert close(body.linear_velocity, before + (0, self.kick))
            self.kicked = True

        self.steps += 1

    def on_collision_begin(self, contact):
        assert isinstance(contact, Contact)
        assert contact.entity == self.ground and contact.body == self.ground
        # The crate touches the top of the ground with its underside, and the ground is
        # below it. Box2D finds out that they touch at the start of a step: the crate may
        # have sunk into the ground by then, by as much as it fell in the step before. The
        # point lies halfway between them.
        position = self.entity.transform.world_position
        assert close(contact.normal, (0, -1), 1e-3)
        assert abs(contact.point.x - position.x) <= 0.51 and abs(contact.point.y - top_of(self.ground)) < self.fall / 2
        self.heard.append("begin")
        if self.landed_at is None:
            self.landed_at = self.steps

    def on_collision_end(self, contact):
        assert contact.entity == self.ground and contact.body == self.ground
        assert contact.point == Vec2.ZERO and contact.normal == Vec2.ZERO
        self.heard.append("end")
        if not self.finished:
            assert self.kicked and self.heard == ["begin", "end"]
            self.finish()


class PushCheck(Check):
    """On a box that gravity leaves alone: forces, impulses and torques move it as its mass
    says, and so do the velocities that it is given, which damping takes away."""

    def on_create(self):
        self.body = self.entity.get_component(Rigidbody2D)
        self.steps = 0
        self.before = None
        # Two by one with a density of one: a mass of 2, and a rotational inertia of
        # 2 * (4 + 1) / 12.
        self.inertia = 2 * 5 / 12
        assert close(self.body.mass, 2) and self.body.gravity_scale == 0

    def on_fixed_update(self, timestep):
        body = self.body
        center = self.entity.transform.world_position.xy
        step = self.steps
        self.steps += 1
        if step == 0:
            # A force pushes during the next step, and no longer.
            assert body.linear_velocity == Vec2.ZERO and body.angular_velocity == 0
            body.apply_force((2 / timestep, 0))
            assert body.linear_velocity == Vec2.ZERO
        elif step == 1:
            assert close(body.linear_velocity, (1, 0), 1e-5)
        elif step == 2:
            assert close(body.linear_velocity, (1, 0), 1e-5)
            # An impulse changes the velocity at once, and a torque turns the body for a step.
            body.apply_impulse((-2, 0))
            assert close(body.linear_velocity, (0, 0), 1e-5)
            body.apply_torque(self.inertia / timestep)
        elif step == 3:
            assert close(body.angular_velocity, 1, 1e-4)
            body.apply_angular_impulse(-self.inertia)
            assert close(body.angular_velocity, 0, 1e-4)
            # Off the center of mass, a push turns the body as well.
            body.apply_impulse((0, 1), center + (1, 0))
            assert close(body.linear_velocity, (0, 0.5), 1e-5) and close(body.angular_velocity, 1 / self.inertia, 1e-4)
            body.apply_angular_impulse(-1)
            body.apply_force((0, -1 / timestep), center - (1, 0))
        elif step == 4:
            assert close(body.linear_velocity, (0, 0), 1e-5) and close(body.angular_velocity, 1 / self.inertia, 1e-4)
            # Velocities that the body is given move it from the next step on.
            body.angular_velocity = 0
            body.linear_velocity = (0, 3)
            self.before = center
        elif step == 5:
            assert close(center, self.before + (0, 3 * timestep), 1e-5)
            body.linear_velocity = (1, 0)
            body.angular_velocity = 1
            body.linear_damping = 0.5
            body.angular_damping = 1
            assert (body.linear_damping, body.angular_damping) == (0.5, 1)
        elif step == 6:
            # Damping slows the body down by itself, in every part of a step by as large a
            # fraction as the damping times the length of the part: by e^(-damping * step)
            # over the step, but for less than a part in ten thousand.
            assert close(body.linear_velocity, (math.exp(-0.5 * timestep), 0)) and close(body.angular_velocity, math.exp(-timestep))
            body.linear_damping = 0
            body.angular_damping = 0
            body.linear_velocity = Vec2.ZERO
            body.angular_velocity = 0

            # A body that keeps from turning goes on straight where a push off its center
            # would turn it.
            body.fixed_rotation = True
            assert body.fixed_rotation
            body.apply_impulse((0, 1), center + (1, 0))
            assert close(body.linear_velocity, (0, 0.5), 1e-5) and body.angular_velocity == 0
            body.fixed_rotation = False
            body.linear_velocity = Vec2.ZERO
            self.check_properties(body)
            self.finish()

    def check_properties(self, body):
        # Only dynamic bodies weigh anything.
        for kind in (RigidbodyType.STATIC, RigidbodyType.KINEMATIC):
            body.type = kind
            assert body.type == kind and body.mass == 0
        body.type = RigidbodyType.DYNAMIC
        assert body.type == RigidbodyType.DYNAMIC and close(body.mass, 2)
        assert list(RigidbodyType) == [RigidbodyType.STATIC, RigidbodyType.KINEMATIC, RigidbodyType.DYNAMIC]

        assert raises(ValueError, setattr, body, "linear_velocity", (math.nan, 0))
        assert raises(ValueError, body.apply_force, (math.inf, 0))
        assert raises(ValueError, body.apply_impulse, (0, 1), (1e30, 0))
        assert raises(ValueError, body.apply_torque, math.nan)
        assert raises(ValueError, body.apply_angular_impulse, math.inf)


class KinematicCheck(Check):
    """On a kinematic platform: it moves at the velocity it has, whatever pushes it, and
    turns back when its script says so."""

    turn_after: float = 2.0

    def on_create(self):
        self.body = self.entity.get_component(Rigidbody2D)
        self.steps = 0
        self.since_turn = 0.0
        self.start = self.entity.transform.world_position.xy
        assert self.body.type == RigidbodyType.KINEMATIC and self.body.mass == 0

    def on_fixed_update(self, timestep):
        body = self.body
        velocity = body.linear_velocity
        if not self.finished:
            position = self.entity.transform.world_position.xy
            assert close(position, self.start + velocity * (self.steps * timestep), 1e-4)
            self.steps += 1
            if self.steps == 30:
                # Nothing pushes it: not gravity, and not a force or an impulse, as the step
                # after them shows.
                body.apply_force((100, 100))
                body.apply_impulse((100, 100))
                assert body.linear_velocity == velocity
            elif self.steps == 31:
                self.finish()

        self.since_turn += timestep
        if self.since_turn >= self.turn_after:
            self.since_turn = 0.0
            body.linear_velocity = -velocity


class TriggerCheck(Check):
    """On a trigger: it hears what enters it and what leaves it, and stops nothing."""

    visitor: Entity | None = None

    def on_create(self):
        self.heard = []
        assert self.entity.get_component(BoxCollider2D).is_trigger

    def on_trigger_enter(self, contact):
        if self.finished:
            return

        # The collider that came in is that of the entity below the body of the visitor.
        assert isinstance(contact, Contact)
        assert contact.body == self.visitor and contact.entity == self.visitor.children[0]
        assert contact.point == Vec2.ZERO and contact.normal == Vec2.ZERO
        self.heard.append("enter")

    def on_trigger_exit(self, contact):
        if self.finished:
            return

        assert contact.body == self.visitor and contact.entity == self.visitor.children[0]
        self.heard.append("exit")
        assert self.heard == ["enter", "exit"]
        self.finish()


class VisitorCheck(Check):
    """On a ball that falls through a trigger onto the ground, and bounces: it hears of the
    trigger as the trigger hears of it, and of the ground through the collider below it,
    once the ground has bounced it."""

    zone: Entity | None = None
    ground: Entity | None = None

    def on_create(self):
        self.heard = []
        self.collider = self.entity.children[0]
        self.impact = None
        assert self.collider.get_component(CircleCollider2D).restitution == 0.5

    def on_fixed_update(self, timestep):
        # How fast the ball falls just before it hits the ground.
        if "ground" not in self.heard:
            self.impact = self.entity.get_component(Rigidbody2D).linear_velocity.y

    def on_trigger_enter(self, contact):
        if not self.finished:
            assert contact.entity == self.zone and contact.body == self.zone
            self.heard.append("enter")

    def on_trigger_exit(self, contact):
        if not self.finished:
            assert contact.entity == self.zone and contact.body == self.zone
            self.heard.append("exit")

    def on_collision_begin(self, contact):
        if self.finished:
            return

        # The collider of the ball belongs to the entity below the body, which hears of it.
        assert contact.entity == self.ground and contact.body == self.ground
        assert close(contact.normal, (0, -1), 1e-3)
        self.heard.append("ground")
        assert self.heard == ["enter", "exit", "ground"]

        # The step in which they began to touch has bounced the ball: it goes back up half
        # as fast as it came down, as its restitution says.
        velocity = self.entity.get_component(Rigidbody2D).linear_velocity.y
        assert close(velocity, -0.5 * self.impact, 1e-3)
        self.finish()


class QueryCheck(Check):
    """Checks the questions that scripts ask the physics: rays and overlaps."""

    ground: Entity | None = None
    zone: Entity | None = None
    ghost: Entity | None = None
    pillar: Entity | None = None

    def on_create(self):
        self.stepped = False

    def on_fixed_update(self, timestep):
        self.stepped = True

    def on_update(self, timestep):
        # The questions are about the world as the last step left it: there has to have
        # been one.
        if self.finished or not self.stepped:
            return

        self.check_rays()
        self.check_overlaps()
        self.check_arguments()
        self.finish()

    def check_rays(self):
        scene = self.scene
        ground, ghost = self.ground, self.ghost
        top = top_of(ground)
        x = ghost.transform.world_position.x
        above = Vec2(x, top_of(ghost) + 1)
        assert strata.ALL_LAYERS == 0xFFFFFFFF

        # Straight down, the ghost comes first: it is in the second layer, and the ground in
        # the first.
        hit = scene.raycast(above, (0, -10))
        assert isinstance(hit, RaycastHit) and hit.entity == ghost and hit.body == ghost
        assert close(hit.point, (x, top_of(ghost))) and close(hit.normal, (0, 1)) and close(hit.distance, 1)
        assert scene.raycast(above, (0, -10), 2).entity == ghost
        hit = scene.raycast(above, (0, -10), 1)
        assert hit.entity == ground and close(hit.point, (x, top)) and close(hit.distance, above.y - top)
        assert scene.raycast(above, (0, -10), layers=4) is None

        # A ray finds nothing beyond its end, nor when it has no length.
        assert scene.raycast(above, (0, -0.5)) is None and scene.raycast(above, (0, 0)) is None

        # Triggers are found only when they are asked for. The ray ends inside the zone,
        # short of what falls through its middle.
        zone = self.zone
        width = zone.get_component(BoxCollider2D).size.x * zone.transform.world_scale.x
        beside = zone.transform.world_position.xy - (width / 2 + 1, 0)
        assert scene.raycast(beside, (1 + width / 4, 0)) is None
        hit = scene.raycast(beside, (1 + width / 4, 0), include_triggers=True)
        assert hit.entity == zone and hit.body == zone and close(hit.normal, (-1, 0)) and close(hit.distance, 1)

        # The body of a collider is the nearest entity above it that has one. The ray comes
        # down on the round end of the capsule.
        pillar = self.pillar
        hit = scene.raycast(pillar.transform.world_position.xy + (0, 2), (0, -2))
        assert hit.entity == pillar and hit.body == pillar.parent
        assert hit.body.has_component(Rigidbody2D) and not pillar.has_component(Rigidbody2D)
        capsule = pillar.get_component(CapsuleCollider2D)
        assert close(hit.distance, 2 - (capsule.offset.y + capsule.size.y / 2))

    def check_overlaps(self):
        scene = self.scene
        ghost, zone = self.ghost, self.zone
        place = ghost.transform.world_position.xy
        assert scene.overlap_point(place) == [ghost] and scene.overlap_point(place, 1) == []
        assert scene.overlap_point(place + (0, 5)) == []
        inside = zone.transform.world_position.xy
        assert zone not in scene.overlap_point(inside)
        assert zone in scene.overlap_point(inside, include_triggers=True)

        # A circle that reaches the ghost and the ground below it.
        found = scene.overlap_circle(place, 2)
        assert set(found) == {ghost, self.ground} and len(found) == 2
        assert scene.overlap_circle(place, 2, 2) == [ghost]
        assert scene.overlap_circle(place + (0, 5), 0.5) == []

        # A long box beside the ghost reaches it only when it is turned towards it.
        center = place + (1, 1)
        assert scene.overlap_box(center, (3, 0.1)) == []
        assert scene.overlap_box(center, (3, 0.1), math.pi / 4) == [ghost]
        assert scene.overlap_box(center, (3, 0.1), math.pi / 4, 1) == []
        assert zone in scene.overlap_box(inside, (0.1, 0.1), 0, strata.ALL_LAYERS, True)

    def check_arguments(self):
        scene = self.scene
        assert raises(ValueError, scene.raycast, (math.inf, 0), (0, -1))
        assert raises(ValueError, scene.raycast, (0, 0), (0, math.nan))
        assert raises(ValueError, scene.raycast, (0, 0), (0, -1), -1)
        assert raises(ValueError, scene.overlap_point, (1e30, 0))
        assert raises(ValueError, scene.overlap_circle, (0, 0), -1)
        assert raises(ValueError, scene.overlap_box, (0, 0), (-1, 1))
        assert raises(ValueError, scene.overlap_box, (0, 0), (1, 1), math.inf)
        assert raises(TypeError, scene.raycast, "here", (0, -1))


class ColliderCheck(Check):
    """Checks the three kinds of collider, and what colliders weigh."""

    def on_create(self):
        entity = self.scene.create_entity("Colliders")
        body = entity.add_component(Rigidbody2D)
        assert body.type == RigidbodyType.DYNAMIC and body.mass == 1

        box = entity.add_component(BoxCollider2D)
        assert box.size == Vec2.ONE and box.offset == Vec2.ZERO and not box.is_trigger
        box.size = (2, 3)
        box.density = 0.5
        assert box.size == Vec2(2, 3) and close(body.mass, 3)

        circle = entity.add_component(CircleCollider2D)
        assert circle.radius == 0.5
        circle.radius = 1
        circle.density = 2
        assert close(body.mass, 3 + 2 * math.pi)

        # The caps of a capsule make a circle, and what is between them a box.
        capsule = entity.add_component(CapsuleCollider2D)
        capsule.size = (1, 3)
        capsule.density = 4
        assert capsule.size == Vec2(1, 3) and close(body.mass, 3 + 2 * math.pi + 4 * (2 + math.pi / 4), 1e-3)

        # Triggers weigh nothing.
        capsule.is_trigger = True
        assert capsule.is_trigger and close(body.mass, 3 + 2 * math.pi)

        for collider in (box, circle, capsule):
            collider.offset = (0.5, -0.5)
            collider.friction = 0.25
            collider.restitution = 0.75
            collider.collision_layers = 6
            collider.collision_mask = strata.ALL_LAYERS
            assert collider.offset == Vec2(0.5, -0.5) and (collider.friction, collider.restitution) == (0.25, 0.75)
            assert (collider.collision_layers, collider.collision_mask) == (6, 0xFFFFFFFF)
            assert raises(ValueError, setattr, collider, "collision_layers", -1)
            assert raises(ValueError, setattr, collider, "collision_mask", 1 << 32)
            assert raises(ValueError, setattr, collider, "density", math.nan)
            collider.density = 1.5
            collider.is_trigger = True
            assert collider.density == 1.5 and collider.is_trigger
            collider.is_trigger = False
            assert not collider.is_trigger and collider.entity == entity

        entity.destroy()
        self.finish()


class BodyCheck(Check):
    """Makes bodies of its own, high above the others, and watches what the settings of
    bodies and colliders do: friction, the layers that colliders collide with, sleep and
    bullets."""

    def on_create(self):
        self.steps = 0
        self.made = []

        # A floor with two boxes on it, which slide along it as fast as each other: one of
        # them on ice.
        self.floor = self.make_box("Floor", (0, 50), (20, 1), RigidbodyType.STATIC)
        self.rough = self.make_box("Rough", (-4, 51), (1, 1))
        self.ice = self.make_box("Ice", (2, 51), (1, 1))
        self.floor.get_component(BoxCollider2D).friction = 0.5
        self.rough.get_component(BoxCollider2D).friction = 0.5
        self.ice.get_component(BoxCollider2D).friction = 0
        for box in (self.rough, self.ice):
            box.get_component(Rigidbody2D).linear_velocity = (2, 0)
        self.start = self.rough.transform.world_position.x

        # A box above the floor whose collider collides with everything but the layer of the
        # floor.
        self.phantom = self.make_box("Phantom", (-8, 52), (1, 1))
        layers = self.floor.get_component(BoxCollider2D).collision_layers
        self.phantom.get_component(BoxCollider2D).collision_mask = strata.ALL_LAYERS & ~layers

        # Two boxes that drift so slowly that they rest, by the measure of the physics. One of
        # them may sleep.
        self.sleeper = self.make_box("Sleeper", (-3, 56), (1, 1), gravity_scale=0)
        self.waker = self.make_box("Waker", (0, 56), (1, 1), gravity_scale=0)
        self.waker.get_component(Rigidbody2D).allow_sleep = False
        for box in (self.sleeper, self.waker):
            body = box.get_component(Rigidbody2D)
            assert body.allow_sleep is (box == self.sleeper) and not body.bullet
            body.linear_velocity = (0.01, 0)

        # Two balls that fly at walls, much further in a step than the walls are thick. One of
        # them is a bullet.
        self.shots = []
        for name, height, bullet in (("Bullet", 60, True), ("Shot", 63, False)):
            wall = self.make_box(f"Wall of the {name.lower()}", (0, height), (0.1, 2), gravity_scale=0)
            ball = self.scene.create_entity(name)
            ball.transform.position = (-2, height)
            body = ball.add_component(Rigidbody2D)
            body.gravity_scale = 0
            body.bullet = bullet
            body.linear_velocity = (150, 0)
            ball.add_component(CircleCollider2D).radius = 0.1
            self.made.append(ball)
            self.shots.append((ball, wall))

    def make_box(self, name, place, size, kind=RigidbodyType.DYNAMIC, gravity_scale=1):
        entity = self.scene.create_entity(name)
        entity.transform.position = place
        body = entity.add_component(Rigidbody2D)
        body.type = kind
        body.gravity_scale = gravity_scale
        entity.add_component(BoxCollider2D).size = size
        self.made.append(entity)
        return entity

    def on_fixed_update(self, timestep):
        if self.finished:
            return

        step = self.steps
        self.steps += 1
        if step == 1:
            self.check_bullets(timestep)
        elif step == 30:
            self.sleeper_at = self.sleeper.transform.world_position.x
            self.waker_at = self.waker.transform.world_position.x
        elif step == 40:
            self.check_friction()
            self.check_layers(timestep)
            self.check_sleep(timestep)
            for entity in self.made:
                if entity.is_valid:
                    entity.destroy()
            self.finish()

    def check_bullets(self, timestep):
        # A step has gone by. The bullet stopped at its wall; the other ball, which only
        # stops at what does not move, went on through its wall as if it were not there.
        (bullet, bullet_wall), (shot, shot_wall) = self.shots
        assert bullet.transform.world_position.x < bullet_wall.transform.world_position.x - 0.05
        assert close(shot.transform.world_position.xy, (-2 + 150 * timestep, 63))
        assert shot_wall.get_component(Rigidbody2D).linear_velocity == Vec2.ZERO
        for ball, wall in self.shots:
            ball.destroy()
            wall.destroy()

    def check_friction(self):
        # Nothing slows the box on ice down. Friction stops the other one, by the friction of
        # the two times gravity, 5 units a second each second: it slid 0.4 units in 0.4
        # seconds, but for what the parts of the steps leave out, less than a hundredth.
        assert self.ice.get_component(Rigidbody2D).linear_velocity.x == 2
        assert close(self.rough.get_component(Rigidbody2D).linear_velocity.x, 0, 1e-3)
        assert close(self.rough.transform.world_position.x - self.start, 0.4, 0.01)

    def check_layers(self, timestep):
        # The phantom fell through the floor as if it were not there.
        body = self.phantom.get_component(Rigidbody2D)
        assert close(body.linear_velocity, self.scene.gravity * (40 * timestep), 1e-3)
        assert self.phantom.transform.world_position.y + 0.5 < top_of(self.floor) - 1

    def check_sleep(self, timestep):
        # Bodies sleep once they have rested for half a second, and then stand still: since
        # step 30 only the box that may not sleep has moved on.
        assert self.sleeper.transform.world_position.x == self.sleeper_at
        assert close(self.waker.transform.world_position.x - self.waker_at, 0.01 * 10 * timestep, 1e-6)

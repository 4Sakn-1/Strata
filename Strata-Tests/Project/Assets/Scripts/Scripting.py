"""Checks what scripts are themselves: their fields, their lives and their log."""

from strata import Entity, Log, Script, Vec2, Vec3, Vec4

from Scripts.Checks import Check, raises


class LogCheck(Check):
    """Logs a message of every level. The error and the critical message are no faults of
    the project: they show what such messages look like."""

    def on_create(self):
        Log.trace("The feature project logs a trace, which exported games leave out")
        Log.info("The feature project logs a message")
        Log.warn("The feature project logs this warning to show one")
        Log.error("The feature project logs this error to show one")
        Log.critical("The feature project logs this critical message to show one")
        # Anything can be logged, as its text, and what scripts print is logged as well.
        Log.info(Vec2(1, 2))
        print("The feature project prints a line")
        self.finish()


class Holder(Script):
    """Holds two fields for FieldsCheck to copy: one of them names the entity below its own."""

    partner: Entity | None = None
    count: int = 0


class FieldsCheck(Check):
    """Has a field of every kind. The scene gives them values of its own, but for those
    whose names say otherwise."""

    flag: bool = False
    count: int = 0
    ratio: float = 0.0
    whole: float = 0.0
    label: str = ""
    offset: Vec2 = Vec2.ZERO
    place: Vec3 = Vec3.ZERO
    tint: Vec4 = Vec4.ONE
    holder: Entity | None = None
    nobody: Entity | None = None
    default_count: int = 7
    default_label: str = "as the class says"
    # No fields: one starts with an underscore, and the other is not annotated.
    _hidden: int = 1
    plain = "no field"

    def on_create(self):
        assert self.flag is True and self.count == 42 and self.ratio == 0.5 and self.label == "Strata"
        # A whole number of the scene does for a float.
        assert self.whole == 3 and isinstance(self.whole, float)
        assert self.offset == Vec2(1, 2) and self.place == Vec3(1, 2, 3) and self.tint == Vec4(0.25, 0.5, 0.75, 1)
        assert self.holder == self.scene.find_entity_by_name("Holder") and self.nobody is None
        assert self.default_count == 7 and self.default_label == "as the class says"
        assert self.entity.script is self and self.scene == self.entity.scene

        # The script of the holder has its fields from the scene as well, and a copy of the
        # holder has them too: the copy of the partner in place of the partner.
        holder = self.holder.script
        assert isinstance(holder, Holder) and holder.count == 5 and holder.partner == self.holder.children[0]
        copy = self.scene.duplicate_entity(self.holder)
        assert copy.script is not holder and copy.script.count == 5
        assert copy.script.partner == copy.children[0] != holder.partner
        copy.destroy()
        self.finish()


class Sleeper(Script):
    """On an entity that the scene has switched off: it tells what it heard of."""

    def __init__(self):
        self.heard = ["init"]

    def on_create(self):
        self.heard.append("create")

    def on_update(self, timestep):
        self.heard.append("update")

    def on_destroy(self):
        self.heard.append("destroy")


class Faulty(Script):
    """Raises in its first frame. That is no fault of the project: it shows that a script
    which fails stops alone."""

    def on_update(self, timestep):
        raise RuntimeError("The feature project raises this to show that a script which fails stops, and the others go on")


class LifecycleCheck(Check):
    """Checks when scripts are made, what they hear of while their entities are switched on
    and off, and how they end."""

    sleeper: Entity | None = None
    faulty: Entity | None = None

    def on_create(self):
        self.frames = 0
        # The entity is switched off: its script is made when it is asked for, and hears of
        # nothing yet.
        sleeper = self.sleeper
        assert not sleeper.active and not sleeper.active_in_hierarchy
        self.instance = sleeper.script
        assert isinstance(self.instance, Sleeper) and self.instance.entity == sleeper and self.instance.heard == ["init"]
        assert isinstance(self.faulty.script, Faulty)

    def on_update(self, timestep):
        sleeper, instance = self.sleeper, self.instance
        frame = self.frames
        self.frames += 1
        if frame == 0:
            assert instance.heard == ["init"]
            sleeper.active = True
        elif frame == 1:
            # on_create came at the start of this frame. The scripts that were there before
            # hear of the frame first.
            assert instance.heard == ["init", "create"]
        elif frame == 2:
            assert instance.heard == ["init", "create", "update"]
            sleeper.active = False
        elif frame == 3:
            # Switched off, it heard of no frame, but it hears of its end.
            assert instance.heard == ["init", "create", "update"] and sleeper.script is instance
            sleeper.remove_script()
            assert instance.heard == ["init", "create", "update", "destroy"] and sleeper.script is None
            assert raises(ValueError, sleeper.remove_script)

            # A script that is given takes the place of the one before it, which was never
            # created, and so hears of no end.
            first = sleeper.add_script(Sleeper)
            assert isinstance(first, Sleeper) and first is not instance and sleeper.script is first
            second = sleeper.add_script(Sleeper)
            assert sleeper.script is second and first.heard == ["init"]
            assert raises(TypeError, sleeper.add_script, int)
            assert raises(ValueError, sleeper.add_script, Script)

            # The script that raised has stopped, and its entity is still there.
            assert self.faulty.is_valid and self.faulty.script is None
            self.finish()

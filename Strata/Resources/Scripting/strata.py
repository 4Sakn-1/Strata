"""Strata: the engine as the scripts of games see it.

A script is a class derived from Script that is defined at the top of a Python file among
the assets of the game. The ScriptComponent of an entity names the file and the class, and
while the scene runs, the entity has an instance of the class that hears of the frames of
the scene (see Script).

The modules of the game are the Python files among its assets: "Scripts/Player.py" is the
module Scripts.Player, spelled exactly as the file is. They are imported anew whenever a
scene starts running while no other one runs.

Vectors (Vec2, Vec3, Vec4) are values that do not change: properties change by assigning
new ones, as in ``transform.position = transform.position + Vec3(1, 0, 0)``.
"""

import annotationlib as _annotationlib
import importlib.abc as _importlib_abc
import importlib.machinery as _importlib_machinery
import importlib.util as _importlib_util
import io as _io
import linecache as _linecache
import sys as _sys
import types as _types
import typing as _typing
import warnings as _warnings

# The levels of _log, as LogLevel numbers them.
_TRACE, _INFO, _WARN, _ERROR, _CRITICAL = range(5)


class Script:
    """The base class of the scripts of entities.

    While a scene runs, every active entity whose ScriptComponent names a script class has
    an instance of it. Before ``__init__`` runs, which takes no arguments, the instance has
    its entity and its fields. Fields are the attributes of the class whose annotations are
    bool, int, float, str, Vec2, Vec3, Vec4 or Entity (or ``Entity | None``), and their
    names do not start with an underscore. They start out with the values the
    ScriptComponent gives them or else with those of the class.

    Then the engine calls the methods of the class that it defines:

    ``on_create()``
        Once, before any other: when the scene starts, once every script it starts with has
        been made. Scripts that come later, as entities appear, get a script or become
        active, hear of it at the start of the next frame, or before their first contact if
        that comes sooner.
    ``on_fixed_update(timestep)``
        Before every step of the physics, which moves on in steps of a fixed length.
    ``on_collision_begin(contact)``, ``on_collision_end(contact)``
        After a step in which a collider of the entity, or of its body, started or stopped
        touching another one (see Contact).
    ``on_trigger_enter(contact)``, ``on_trigger_exit(contact)``
        The same for triggers: for the trigger and for what entered or left it.
    ``on_update(timestep)``
        Once in every frame, after the physics. A scene is updated once before it is drawn
        for the first time, also one that load_scene starts.
    ``on_destroy()``
        When the entity is destroyed, the script is removed or the scene stops.

    Scripts hear of frames only while their entities are active. A method that raises an
    exception stops the script: the exception goes into the log with its traceback, and
    the script hears of nothing more.
    """

    @property
    def entity(self) -> "Entity":
        """The entity of the script."""
        try:
            return self._strata_entity
        except AttributeError:
            raise RuntimeError(
                "only scripts that the engine made have an entity: give an entity the "
                "script with Entity.add_script") from None

    @property
    def scene(self) -> "Scene":
        """The scene of the entity of the script."""
        return self.entity.scene


# The kinds of field, by the types that annotate them. The names are those of
# ScriptFieldType.
_FIELD_KINDS = (
    (bool, "Bool"),
    (int, "Int"),
    (float, "Float"),
    (str, "String"),
    (Vec2, "Vec2"),
    (Vec3, "Vec3"),
    (Vec4, "Vec4"),
    (Entity, "Entity"),
)

# The names that Script uses itself.
_RESERVED_NAMES = frozenset(("entity", "scene"))

# The value of a field that its class does not give one.
_MISSING = object()

# What strata.game_data gives, and the run of the game that it belongs to (Game::GetRunID).
_game_data = None
_game_data_run = None


def _field_kind(annotation):
    """The kind of field an annotation declares, or None for one that declares none."""
    for type_, kind in _FIELD_KINDS:
        if annotation is type_:
            return kind

    if _typing.get_origin(annotation) in (_typing.Union, _types.UnionType):
        arguments = _typing.get_args(annotation)
        if len(arguments) == 2 and Entity in arguments and type(None) in arguments:
            return "Entity"

    return None


def _annotations(klass):
    """The annotations a class declares itself. Those that name what is not defined, and
    those of modules that keep annotations as text and cannot be evaluated, stay what they
    are: they declare no field."""
    annotations = _annotationlib.get_annotations(klass, format=_annotationlib.Format.FORWARDREF)
    module = _sys.modules.get(getattr(klass, "__module__", None))
    globals_ = getattr(module, "__dict__", {})
    for name, annotation in annotations.items():
        if isinstance(annotation, str):
            try:
                annotations[name] = eval(annotation, globals_, dict(vars(klass)))
            except Exception:
                pass

    return annotations


def _fields(klass):
    """The fields of a script class, as a list of (name, kind, value): those of its base
    classes first, each class's in the order it declares them. The value is that of the
    class, or _MISSING."""
    kinds = {}
    for base in reversed(klass.__mro__):
        if base is object or base is Script:
            continue

        for name, annotation in _annotations(base).items():
            kind = _field_kind(annotation)
            if kind is None or name.startswith("_") or name in _RESERVED_NAMES:
                kinds.pop(name, None)
            else:
                kinds[name] = kind

    return [(name, kind, getattr(klass, name, _MISSING)) for name, kind in kinds.items()]


class _AssetLoader(_importlib_abc.ExecutionLoader):
    """Loads a module of the game from its assets. ``path`` is the asset path of its file,
    or None for a directory without __init__.py, which is an empty package."""

    def __init__(self, name, path, is_package):
        self.name = name
        self.path = path
        self._is_package = is_package

    def is_package(self, fullname):
        return self._is_package

    def get_filename(self, fullname):
        if self.path is None:
            raise ImportError(f"the package {fullname!r} is a directory without a file", name=fullname)
        return self.path

    def get_source(self, fullname):
        if self.path is None:
            return ""
        return _importlib_util.decode_source(_read_script(self.path))

    def get_code(self, fullname):
        source = self.get_source(fullname)
        if self.path is None:
            return compile(source, f"<{fullname}>", "exec", dont_inherit=True)

        # Tracebacks show the lines of the source the module was made of, read from the
        # assets: the path of the file means nothing to the file system.
        _linecache.cache[self.path] = (len(source), None, source.splitlines(True), self.path)
        return compile(source, self.path, "exec", dont_inherit=True)


class _AssetFinder:
    """Finds the modules of the game among its assets, after the standard library."""

    @classmethod
    def find_spec(cls, fullname, path=None, target=None):
        found = _find_script(fullname)
        if found is None:
            return None

        origin, is_package = found
        loader = _AssetLoader(fullname, origin, is_package)
        spec = _importlib_machinery.ModuleSpec(fullname, loader, origin=origin, is_package=is_package)
        spec.has_location = origin is not None
        return spec

    @classmethod
    def invalidate_caches(cls):
        pass


def _purge():
    """Forgets the modules of the game, so that they are imported anew."""
    for name, module in list(_sys.modules.items()):
        spec = getattr(module, "__spec__", None)
        if isinstance(getattr(spec, "loader", None), _AssetLoader):
            del _sys.modules[name]
            if spec.origin is not None:
                _linecache.cache.pop(spec.origin, None)


def _remember_source(name, source):
    """Has tracebacks show the lines of code that runs under a name of its own."""
    _linecache.cache[name] = (len(source), None, source.splitlines(True), name)


class _LogStream(_io.TextIOBase):
    """Puts what is written to it into the log, a line at a time."""

    def __init__(self, level, name):
        super().__init__()
        self._level = level
        self._name = name
        self._pending = ""

    @property
    def name(self):
        return self._name

    @property
    def encoding(self):
        return "utf-8"

    @property
    def errors(self):
        return "strict"

    def writable(self):
        return True

    def write(self, text):
        if self.closed:
            raise ValueError("I/O operation on closed file.")
        if not isinstance(text, str):
            raise TypeError(f"write() argument must be str, not {type(text).__name__}")

        lines = (self._pending + text).split("\n")
        self._pending = lines.pop()
        for line in lines:
            _log(self._level, line.removesuffix("\r"))

        return len(text)

    def flush(self):
        if self._pending:
            _log(self._level, self._pending.removesuffix("\r"))
            self._pending = ""


def _show_warning(message, category, filename, lineno, file=None, line=None):
    text = _warnings.formatwarning(message, category, filename, lineno, line)
    if file is not None:
        file.write(text)
    else:
        _log(_WARN, text.rstrip("\n"))


def _start():
    """Has the interpreter work for the engine: called once, after the module is made."""
    _sys.stdin = None
    _sys.stdout = _LogStream(_INFO, "<stdout>")
    _sys.stderr = _LogStream(_ERROR, "<stderr>")
    _warnings.showwarning = _show_warning
    _sys.meta_path.append(_AssetFinder)


def _flush():
    """Puts what is left of the lines that scripts printed into the log."""
    for stream in (_sys.stdout, _sys.stderr):
        if isinstance(stream, _LogStream):
            stream.flush()


def _stop():
    """Puts back what _start changed, after what is left of lines has gone into the log."""
    _flush()
    _sys.stdout = _sys.__stdout__
    _sys.stderr = _sys.__stderr__
    _sys.meta_path[:] = [finder for finder in _sys.meta_path if finder is not _AssetFinder]
    _purge()
    global _game_data, _game_data_run
    _game_data = _game_data_run = None


__all__ = sorted(name for name in globals() if not name.startswith("_"))

# The types of the module strata, which the engine has built in, for editors and type
# checkers. A test of the engine checks that it describes the module as it is.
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

import enum
from collections.abc import Buffer, Iterator, Sequence
from typing import Any, ClassVar, final, overload

_Vec2Like = Vec2 | tuple[float, float] | list[float]
_Vec3Like = Vec3 | tuple[float, float, float] | list[float]
_Vec4Like = Vec4 | tuple[float, float, float, float] | list[float]
_Component = (Transform | SpriteRenderer | CircleRenderer | Text | Camera | Light2D | Rigidbody2D | BoxCollider2D
    | CircleCollider2D | CapsuleCollider2D | AudioSource | AudioListener)

ALL_LAYERS: int

def scenes() -> list[Scene]:
    """The scenes that run, in the order they started."""

def load_scene(path: str) -> bool:
    """Has the game go on with the scene of a file, named by its asset path, once the update of the current frame is over: the scene that runs stops, and the new one starts and has its first update in the same frame, before it is drawn. What the new scene asks for in that update happens at the end of the next frame. A later call takes the place of an earlier one. Returns False when the scene cannot be loaded, and the log says why; nothing changes then."""

def quit(exit_code: int = 0) -> None:
    """Ends the game once the update of the current frame is over, without the change of scene that load_scene may have asked for. An exported game then exits with exit_code, from 0 to 255: the exit codes that every system passes on as they are."""

def set_cursor_mode(mode: CursorMode) -> None:
    """Has the mouse cursor behave as mode says over the picture of the game, until the game ends or asks for another mode. A game starts with CursorMode.NORMAL. In the editor, the cursor behaves so only while the window Game has the focus, and Escape gives back a locked cursor until the picture is clicked."""

def cursor_mode() -> CursorMode:
    """How the game has the mouse cursor behave, as set_cursor_mode asked for it last."""

def set_fullscreen(on: bool) -> None:
    """Has the game fill the screen, or play in its window, from the end of the frame on. Players switch with F11 or Alt+Enter. In the editor, the game stays in its window Game."""

def game_data() -> dict[Any, Any]:
    """A dict that lives as long as the game: what scripts put into it is there for the scenes that load_scene starts later, whose modules are imported anew, until the game stops. A game that starts begins with an empty one. Keep plain values in it, such as numbers, strings, lists and dicts: an object of a class of the game keeps the class of the scene that made it."""

def data_directory() -> str | None:
    """The directory where the game keeps the files of its players, such as saved games and settings: the one named after the game in the data directory of the user, where its log also goes. It is the same directory when the game plays in the editor. It may not exist yet, so create it before writing into it, with os.makedirs(strata.data_directory(), exist_ok=True). None when the user has no data directory, or the game no project to be named after."""

def read_asset_text(path: str) -> str:
    """The text of an asset file, named by its asset path, such as the JSON of the data of a game. The file is read as it is when the function is called: while the game is made, a file that the editor or another program saved after the game started is read with what it holds now, and an exported game reads its asset pack. A byte order mark at the start is left out, and line breaks stay as the file has them. Raises ValueError for a path that is not an asset path and for a file that is not UTF-8 text, FileNotFoundError when there is no such file, and OSError when it cannot be read, which the log says why."""

def read_asset_bytes(path: str) -> bytes:
    """The bytes of an asset file, named by its asset path, read as read_asset_text reads text. Raises ValueError for a path that is not an asset path, FileNotFoundError when there is no such file, and OSError when it cannot be read, which the log says why."""

def asset_exists(path: str) -> bool:
    """Whether there is an asset file at an asset path, as read_asset_text and read_asset_bytes find files: one that was saved after the game started included. A directory is no asset file. Raises ValueError for a path that is not an asset path."""

def is_fullscreen() -> bool:
    """Whether the game fills the screen, or would where it could: as the project setting Fullscreen says when the game starts, until set_fullscreen or the player changes it."""


class CursorMode(enum.Enum):
    """How the mouse cursor behaves over the picture of the game."""
    NORMAL = 0
    HIDDEN = 1
    LOCKED = 2


@final
class Vec2:
    """A 2D vector of floats, which does not change. Tuples and lists of 2 numbers do where one is expected."""
    ZERO: ClassVar[Vec2]
    ONE: ClassVar[Vec2]
    UP: ClassVar[Vec2]
    DOWN: ClassVar[Vec2]
    LEFT: ClassVar[Vec2]
    RIGHT: ClassVar[Vec2]
    @overload
    def __init__(self, x: float = 0, y: float = 0) -> None: ...
    @overload
    def __init__(self, other: Vec2) -> None: ...
    @overload
    def __init__(self, values: Sequence[float]) -> None:
        """Makes a vector of a sequence of as many numbers as it has parts."""
    @property
    def x(self) -> float: ...
    @property
    def y(self) -> float: ...
    def with_x(self, value: float) -> Vec2:
        """A copy of the vector with another value of this part."""
    def with_y(self, value: float) -> Vec2:
        """A copy of the vector with another value of this part."""
    def length(self) -> float:
        """The length of the vector."""
    def length_squared(self) -> float:
        """The square of the length, which takes less work: for comparing lengths."""
    def normalized(self) -> Vec2:
        """The vector of length 1 in the same direction, or zero when there is none: for zero, and for vectors with a part that is not finite."""
    def dot(self, other: _Vec2Like) -> float:
        """The dot product."""
    def distance(self, other: _Vec2Like) -> float:
        """The distance between the points that the vectors lead to."""
    def lerp(self, other: _Vec2Like, t: float) -> Vec2:
        """The vector a fraction t of the way to another one: itself for 0, the other for 1."""
    def angle(self) -> float:
        """The angle from the x axis to the vector, in radians, counterclockwise: from -pi to pi."""
    def rotated(self, angle: float) -> Vec2:
        """The vector turned by an angle in radians, counterclockwise."""
    def __add__(self, other: _Vec2Like) -> Vec2: ...
    def __sub__(self, other: _Vec2Like) -> Vec2: ...
    def __mul__(self, other: float | _Vec2Like) -> Vec2: ...
    def __rmul__(self, other: float) -> Vec2: ...
    def __truediv__(self, other: float | _Vec2Like) -> Vec2: ...
    def __neg__(self) -> Vec2: ...
    def __len__(self) -> int: ...
    def __getitem__(self, index: int) -> float: ...
    def __iter__(self) -> Iterator[float]: ...


@final
class Vec3:
    """A 3D vector of floats, which does not change. Tuples and lists of 3 numbers do where one is expected."""
    ZERO: ClassVar[Vec3]
    ONE: ClassVar[Vec3]
    @overload
    def __init__(self, x: float = 0, y: float = 0, z: float = 0) -> None: ...
    @overload
    def __init__(self, other: Vec3) -> None: ...
    @overload
    def __init__(self, values: Sequence[float]) -> None:
        """Makes a vector of a sequence of as many numbers as it has parts."""
    @property
    def x(self) -> float: ...
    @property
    def y(self) -> float: ...
    @property
    def z(self) -> float: ...
    @property
    def xy(self) -> Vec2:
        """The x and y parts."""
    def with_x(self, value: float) -> Vec3:
        """A copy of the vector with another value of this part."""
    def with_y(self, value: float) -> Vec3:
        """A copy of the vector with another value of this part."""
    def with_z(self, value: float) -> Vec3:
        """A copy of the vector with another value of this part."""
    def length(self) -> float:
        """The length of the vector."""
    def length_squared(self) -> float:
        """The square of the length, which takes less work: for comparing lengths."""
    def normalized(self) -> Vec3:
        """The vector of length 1 in the same direction, or zero when there is none: for zero, and for vectors with a part that is not finite."""
    def dot(self, other: _Vec3Like) -> float:
        """The dot product."""
    def distance(self, other: _Vec3Like) -> float:
        """The distance between the points that the vectors lead to."""
    def lerp(self, other: _Vec3Like, t: float) -> Vec3:
        """The vector a fraction t of the way to another one: itself for 0, the other for 1."""
    def cross(self, other: _Vec3Like) -> Vec3:
        """The cross product."""
    def __add__(self, other: _Vec3Like) -> Vec3: ...
    def __sub__(self, other: _Vec3Like) -> Vec3: ...
    def __mul__(self, other: float | _Vec3Like) -> Vec3: ...
    def __rmul__(self, other: float) -> Vec3: ...
    def __truediv__(self, other: float | _Vec3Like) -> Vec3: ...
    def __neg__(self) -> Vec3: ...
    def __len__(self) -> int: ...
    def __getitem__(self, index: int) -> float: ...
    def __iter__(self) -> Iterator[float]: ...


@final
class Vec4:
    """A 4D vector of floats, which does not change; colors are Vec4s of red, green, blue and alpha. Tuples and lists of 4 numbers do where one is expected."""
    ZERO: ClassVar[Vec4]
    ONE: ClassVar[Vec4]
    @overload
    def __init__(self, x: float = 0, y: float = 0, z: float = 0, w: float = 0) -> None: ...
    @overload
    def __init__(self, other: Vec4) -> None: ...
    @overload
    def __init__(self, values: Sequence[float]) -> None:
        """Makes a vector of a sequence of as many numbers as it has parts."""
    @property
    def x(self) -> float: ...
    @property
    def y(self) -> float: ...
    @property
    def z(self) -> float: ...
    @property
    def w(self) -> float: ...
    @property
    def xyz(self) -> Vec3:
        """The x, y and z parts."""
    def with_x(self, value: float) -> Vec4:
        """A copy of the vector with another value of this part."""
    def with_y(self, value: float) -> Vec4:
        """A copy of the vector with another value of this part."""
    def with_z(self, value: float) -> Vec4:
        """A copy of the vector with another value of this part."""
    def with_w(self, value: float) -> Vec4:
        """A copy of the vector with another value of this part."""
    def length(self) -> float:
        """The length of the vector."""
    def length_squared(self) -> float:
        """The square of the length, which takes less work: for comparing lengths."""
    def normalized(self) -> Vec4:
        """The vector of length 1 in the same direction, or zero when there is none: for zero, and for vectors with a part that is not finite."""
    def dot(self, other: _Vec4Like) -> float:
        """The dot product."""
    def distance(self, other: _Vec4Like) -> float:
        """The distance between the points that the vectors lead to."""
    def lerp(self, other: _Vec4Like, t: float) -> Vec4:
        """The vector a fraction t of the way to another one: itself for 0, the other for 1."""
    def __add__(self, other: _Vec4Like) -> Vec4: ...
    def __sub__(self, other: _Vec4Like) -> Vec4: ...
    def __mul__(self, other: float | _Vec4Like) -> Vec4: ...
    def __rmul__(self, other: float) -> Vec4: ...
    def __truediv__(self, other: float | _Vec4Like) -> Vec4: ...
    def __neg__(self) -> Vec4: ...
    def __len__(self) -> int: ...
    def __getitem__(self, index: int) -> float: ...
    def __iter__(self) -> Iterator[float]: ...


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
    def entity(self) -> Entity:
        """The entity of the script."""
    @property
    def scene(self) -> Scene:
        """The scene of the entity of the script."""


@final
class Entity:
    """An entity of a running scene. It stays a valid Python object after the entity is destroyed or its scene stops, when using it raises RuntimeError: is_valid says whether it may be used."""
    @property
    def id(self) -> int:
        """The identifier of the entity, which scene files name it by."""
    @property
    def name(self) -> str:
        """The name of the entity."""
    @name.setter
    def name(self, value: str) -> None: ...
    @property
    def active(self) -> bool:
        """Whether the entity itself is switched on. Entities that are off, or below one that is, are not drawn, simulated or heard, and their scripts hear of no frames."""
    @active.setter
    def active(self, value: bool) -> None: ...
    @property
    def active_in_hierarchy(self) -> bool:
        """Whether the entity and every entity above it are switched on."""
    @property
    def is_valid(self) -> bool:
        """Whether the entity still exists: it was not destroyed, and its scene still runs."""
    def __bool__(self) -> bool: ...
    @property
    def parent(self) -> Entity | None:
        """The entity this one is a child of, or None. Setting it keeps the entity where it is in the world, as set_parent does."""
    @parent.setter
    def parent(self, value: Entity | None) -> None: ...
    def set_parent(self, parent: Entity | None, keep_world_transform: bool = True) -> None:
        """Makes the entity the last child of another one of its scene, or the last root for None. With keep_world_transform it stays where it is in the world; without, it keeps its transform and moves with its parent."""
    @property
    def children(self) -> list[Entity]:
        """The children of the entity, in their order."""
    @property
    def sibling_index(self) -> int:
        """The place of the entity among the children of its parent, or among the roots. Places past the end are the end."""
    @sibling_index.setter
    def sibling_index(self, value: int) -> None: ...
    @property
    def scene(self) -> Scene:
        """The scene of the entity."""
    @property
    def transform(self) -> Transform:
        """The transform of the entity, which every entity has."""
    def has_component(self, type: type[_Component]) -> bool:
        """Whether the entity has a component of a class of strata, such as strata.SpriteRenderer."""
    def get_component[C: _Component](self, type: type[C]) -> C | None:
        """The component of a class of strata that the entity has, or None."""
    def add_component[C: _Component](self, type: type[C]) -> C:
        """Gives the entity a new component of a class of strata, which it must not have, and returns it."""
    def remove_component(self, type: type[_Component]) -> None:
        """Removes a component of a class of strata that the entity has."""
    @property
    def script(self) -> Script | None:
        """The instance of the script of the entity, made now when it has none yet. None without a script, and for a script that failed."""
    def add_script[S: Script](self, script_class: type[S]) -> S | None:
        """Gives the entity a script, in place of the one it has, which hears of its end first. The class has to be defined at the top of a script file of the game. Returns the instance, or None when its __init__ failed."""
    def remove_script(self) -> None:
        """Removes the script of the entity, which hears of its end first."""
    def destroy(self) -> None:
        """Destroys the entity and everything below it once every script has had the call that the engine is making, such as on_update of the frame: they are valid until then. Their scripts hear of it first."""


@final
class Scene:
    """A running scene, the scene of an entity (Entity.scene) or one of strata.scenes()."""
    def create_entity(self, name: str = "Entity", parent: Entity | None = None) -> Entity:
        """Creates an entity, the last root or the last child of a parent, at the place of the parent."""
    def duplicate_entity(self, entity: Entity) -> Entity:
        """Copies an entity with everything below it, scripts with the values of their fields included, and returns the copy, which comes right after it. Fields that name entities that were copied along name the copies."""
    def instantiate(self, prefab: str, parent: Entity | None = None) -> Entity | None:
        """Puts a copy of a prefab, named by its asset path, into the scene, as the last root or the last child of a parent, and returns the entity at its top. Returns None when the prefab cannot be loaded, and the log says why."""
    def find_entity(self, id: int) -> Entity | None:
        """The entity with an identifier, or None."""
    def find_entity_by_name(self, name: str) -> Entity | None:
        """The first entity of the hierarchy with a name, or None."""
    def entities_with(self, *types: type[_Component]) -> list[Entity]:
        """The entities that have a component of each of the given classes, in the order of the hierarchy."""
    @property
    def root_entities(self) -> list[Entity]:
        """The entities without a parent, in their order."""
    @property
    def entities(self) -> list[Entity]:
        """Every entity in the order of the hierarchy: each root followed by everything below it."""
    @property
    def entity_count(self) -> int:
        """How many entities the scene has."""
    @property
    def primary_camera(self) -> Entity | None:
        """The entity whose camera the scene is seen through, or None."""
    @property
    def audio_listener(self) -> Entity | None:
        """The entity the scene is heard from, or None."""
    @property
    def ambient_color(self) -> Vec3:
        """The light that reaches every lit sprite: red, green and blue from 0 to 1."""
    @ambient_color.setter
    def ambient_color(self, value: _Vec3Like) -> None: ...
    @property
    def time(self) -> float:
        """How long the scene has run, in seconds."""
    @property
    def gravity(self) -> Vec2:
        """The acceleration of gravity, in units per second squared."""
    @gravity.setter
    def gravity(self, value: _Vec2Like) -> None: ...
    @property
    def fixed_timestep(self) -> float:
        """The length of a step of the physics, in seconds."""
    def raycast(self, origin: _Vec2Like, translation: _Vec2Like, layers: int = ALL_LAYERS,
        include_triggers: bool = False) -> RaycastHit | None:
        """The first collider on the layers that a ray from origin to origin + translation hits, as the world was after the last step of the physics, or None."""
    def overlap_point(self, point: _Vec2Like, layers: int = ALL_LAYERS, include_triggers: bool = False) -> list[Entity]:
        """The entities of the colliders on the layers that contain a point."""
    def overlap_circle(self, center: _Vec2Like, radius: float, layers: int = ALL_LAYERS,
        include_triggers: bool = False) -> list[Entity]:
        """The entities of the colliders on the layers that overlap a circle."""
    def overlap_box(self, center: _Vec2Like, size: _Vec2Like, rotation: float = 0, layers: int = ALL_LAYERS,
        include_triggers: bool = False) -> list[Entity]:
        """The entities of the colliders on the layers that overlap a box, turned by rotation in radians."""
    def play_one_shot(self, clip: str, volume: float = 1, pitch: float = 1) -> None:
        """Plays a sound file, named by its asset path, once, as loud as volume and as fast as pitch. Plays nothing when the file cannot be loaded, and the log says why."""


@final
class Contact:
    """What a script hears of a contact of a collider of its entity with another one."""
    @property
    def entity(self) -> Entity | None:
        """The entity of the other collider, or None when it no longer exists."""
    @property
    def body(self) -> Entity | None:
        """The entity of the body of the other collider, as for RaycastHit.body, or None when it no longer exists."""
    @property
    def point(self) -> Vec2:
        """Where two colliders started touching; zero for the other contacts."""
    @property
    def normal(self) -> Vec2:
        """The direction from the collider of the script to the other one where they started touching; zero for the other contacts."""


@final
class RaycastHit:
    """Where a ray hit a collider (see Scene.raycast)."""
    @property
    def entity(self) -> Entity:
        """The entity of the collider that was hit."""
    @property
    def body(self) -> Entity:
        """The entity of the body of the collider: the nearest entity at or above it with a Rigidbody2D, or that of the collider when there is none."""
    @property
    def point(self) -> Vec2:
        """Where the ray hit."""
    @property
    def normal(self) -> Vec2:
        """The direction straight out of the collider where the ray hit."""
    @property
    def distance(self) -> float:
        """How far the ray went to the point."""


@final
class PixelTexture:
    """A texture whose pixels scripts change while the game runs, such as a world drawn one texel a cell. A SpriteRenderer whose texture is set to it shows it; nothing of it is saved with the scene. The changes of a frame reach the GPU together, when the texture is drawn next."""
    def __init__(self, width: int, height: int) -> None:
        """Makes a texture of width by height texels, each from 1 to max_size(), that is transparent black everywhere. It is drawn with sharp texels, which are not smoothed into one another. Raises RuntimeError when the GPU cannot make it, and the log says why."""
    @staticmethod
    def max_size() -> int:
        """The most texels a texture can have across and down: what the GPU supports, up to 16384."""
    @property
    def width(self) -> int:
        """The width in texels."""
    @property
    def height(self) -> int:
        """The height in texels."""
    def set_pixels(self, x: int, y: int, width: int, height: int, pixels: Buffer) -> None:
        """Replaces the texels of the rectangle at x, y of width by height texels, which has to lie within the texture; 0, 0 is the top left texel. pixels is bytes, a bytearray, a memoryview, an array or another object with the buffer protocol that holds four bytes for every texel, red, green, blue and alpha from 0 to 255, row by row from the top. Alpha is straight: the color is not multiplied by it. Raises ValueError when the rectangle is not within the texture, when pixels does not hold four bytes for every texel or its bytes are not in one piece, and the error of pixels itself when it does not lend its bytes."""
    def fill(self, color: _Vec4Like) -> None:
        """Gives every texel a color: red, green, blue and alpha from 0 to 1."""


class MaterialKind(enum.Enum):
    """How the cells of a material behave in a MaterialWorld."""
    SOLID = 1
    POWDER = 2
    LIQUID = 3
    GAS = 4


@final
class Material:
    """What a material of a MaterialWorld is: how its cells move, how heavy they are, what they look like and how they break. Games make theirs from their data, and a world keeps a copy of those it is made with."""
    def __init__(self, name: str, kind: MaterialKind, *, density: float = 1, color: _Vec4Like = (1, 1, 1, 1), color_variation: float = 0,
        dispersion: int = 0, hardness: int = 0, breaks_into: int = 0) -> None:
        """Describes a material. Raises ValueError for a value that is not finite, or outside of what its property says."""
    @property
    def name(self) -> str:
        """What the game calls the material. The simulation does not use it."""
    @property
    def kind(self) -> MaterialKind:
        """How its cells behave."""
    @property
    def density(self) -> float:
        """How heavy a cell is. Powders and liquids sink through powders, liquids and gases that are lighter, and gases rise through those that are heavier, by trading places with them. Only the order of the densities matters; equal ones do not mix."""
    @property
    def color(self) -> Vec4:
        """The color of the material: red, green, blue and alpha from 0 to 1, with straight alpha."""
    @property
    def color_variation(self) -> float:
        """How much the brightness of single cells differs from color, from 0 (not at all) to 1 (from black to twice as bright). Every cell keeps the shade it was made with."""
    @property
    def dispersion(self) -> int:
        """How far a liquid flows sideways in a step, and a gas under a ceiling, in cells: from 0 to 16. Other kinds do not use it."""
    @property
    def hardness(self) -> int:
        """For solids: how much damage a cell takes before it breaks (see MaterialWorld.damage), from 0 to 255. 0 makes the material unbreakable. Other kinds do not use it."""
    @property
    def breaks_into(self) -> int:
        """The number of the material that a broken solid turns into, from 0 to 255, such as the powder of dirt for a block of dirt. 0 makes it vanish."""


@final
class MaterialRaycastHit:
    """Where a ray met a blocking cell of a MaterialWorld (see MaterialWorld.raycast)."""
    @property
    def x(self) -> int:
        """The column of the cell that was hit."""
    @property
    def y(self) -> int:
        """The row of the cell that was hit."""
    @property
    def point(self) -> Vec2:
        """Where the ray entered the cell, in cells."""
    @property
    def normal(self) -> Vec2:
        """The direction straight out of the side of the cell that the ray entered through: (0, -1) for its top, as rows count down. Zero when the ray began in the cell."""
    @property
    def distance(self) -> float:
        """How far the ray went before it entered the cell, in cells."""


@final
class MaterialWorld:
    """A world of material cells seen from the side, in which sand falls and piles up, water flows and levels out, gas rises, and rock stays where it is until it is broken: a falling-sand simulation. Cells are named by their column x, from 0 at the left, and their row y, from 0 at the top down, as the texels of a PixelTexture are. The edges of the world are walls. Material 0 is empty, air, and the materials that the world is made with are numbered from 1 on. Cells outside of the world are empty to those who read them, and writing them changes nothing. Columns and rows are from -2147483648 to 2147483647, and widths and heights of rectangles from 0 to 2147483647 where a method names no other range: other numbers raise ValueError, and those beyond -2**63 to 2**63 - 1 TypeError. Empty parts of the world take no memory, and parts in which nothing moves take no time."""
    def __init__(self, width: int, height: int, materials: Sequence[Material], seed: int = 0, threads: int = 0) -> None:
        """Makes a world of empty cells that is width cells wide and height cells high, each from 1 to 32768, with up to 255 materials: the first of materials is material 1. Raises ValueError when a material breaks into a material that the world does not have. Worlds with the same seed that are given the same changes look the same after the same steps, on any number of threads. Any whole number is a seed, of which the lowest 64 bits count: -1 is the seed 2**64 - 1. threads says how many threads simulate the steps, from 1 to 64, or 0 for as many as suit the processor."""
    @property
    def width(self) -> int:
        """How many cells wide the world is."""
    @property
    def height(self) -> int:
        """How many cells high the world is."""
    @property
    def seed(self) -> int:
        """The lowest 64 bits of the seed that the world was made with: the seed modulo 2**64, from 0 to 2**64 - 1."""
    @property
    def material_count(self) -> int:
        """How many materials the world has, the empty one included: one more than the number of its last material."""
    @property
    def threads(self) -> int:
        """How many threads simulate the steps, from 1 to 64. The outcome of a step is the same with any number of them."""
    @threads.setter
    def threads(self, value: int) -> None: ...
    @property
    def step_count(self) -> int:
        """How many steps have been simulated."""
    @property
    def simulated_cells(self) -> int:
        """How many cells the last step looked at: those around the cells that changed. 0 in a world in which nothing moves."""
    @property
    def step_milliseconds(self) -> float:
        """How long the last step took, in milliseconds."""
    def get_material(self, x: int, y: int) -> int:
        """The number of the material of the cell at x, y; 0 outside of the world."""
    def set_material(self, x: int, y: int, material: int) -> None:
        """Makes the cell at x, y a new cell of a material, 0 to empty it."""
    def fill_rect(self, x: int, y: int, width: int, height: int, material: int) -> None:
        """Makes every cell of the rectangle at x, y of width by height cells a new cell of a material."""
    def fill_circle(self, x: int, y: int, radius: int, material: int) -> None:
        """Makes every cell whose distance from the cell at x, y is at most radius cells, from 0 to 32768, a new cell of a material: a single cell for a radius of 0."""
    def get_materials(self, x: int, y: int, width: int, height: int) -> bytes:
        """The numbers of the materials of the cells of the rectangle at x, y of width by height cells, each up to 32768: one byte a cell, row by row from the top."""
    def set_materials(self, x: int, y: int, width: int, height: int, materials: Buffer) -> None:
        """Makes every cell of the rectangle at x, y of width by height cells, each up to 32768, a new cell of the material that materials names for it: bytes, a bytearray, a memoryview, an array or another object with the buffer protocol that holds one byte for every cell, row by row from the top, as get_materials gives them. Nothing is written when a byte names no material of the world. Raises ValueError when a byte names no material of the world, when materials does not hold one byte for every cell or its bytes are not in one piece, and the error of materials itself when it does not lend its bytes."""
    def damage(self, x: int, y: int, radius: int, amount: int) -> int:
        """Wears down the breakable solids whose distance from the cell at x, y is at most radius cells, from 0 to 32768, by amount each, from 0 to 255. A cell that has taken as much damage as the hardness of its material turns into what the material breaks into, in the same shade. Returns how many cells broke."""
    def damage_rect(self, x: int, y: int, width: int, height: int, amount: int) -> int:
        """Wears down the breakable solids of the rectangle at x, y of width by height cells by amount each, as damage does those of a circle. Returns how many cells broke."""
    def step(self) -> None:
        """Moves every cell that can move by one step."""
    def is_blocking(self, x: int, y: int) -> bool:
        """Whether the cell at x, y blocks characters and rays: a solid or a powder, moving or not. Liquids, gases and empty cells do not, and neither do cells outside of the world."""
    def any_blocking(self, x: int, y: int, width: int, height: int) -> bool:
        """Whether any cell of the rectangle at x, y of width by height cells is blocking, as for is_blocking."""
    def raycast(self, start: _Vec2Like, end: _Vec2Like) -> MaterialRaycastHit | None:
        """The first blocking cell on the way from start to end, both in cells, where the cell x, y covers the points from (x, y) up to but not including (x + 1, y + 1), so a ray that starts on the right or bottom edge of the world and points away from it hits nothing, or None. Raises ValueError for a point that is not finite."""
    def collision_rects(self, x: int, y: int, width: int, height: int) -> list[tuple[int, int, int, int]]:
        """Rectangles, each as (x, y, width, height), that together cover exactly the blocking cells of the rectangle at x, y of width by height cells, without overlapping: few of them, for colliders. Those of a part of the world are made again only when its blocking cells changed."""
    def draw(self, texture: PixelTexture, x: int = 0, y: int = 0) -> None:
        """Draws the cells of the world from x, y on, each from -32768 to 32768, into a PixelTexture, one texel a cell: all that the texture shows the first time and for another texture, x or y than the last time, and otherwise only the parts of the world that changed since, which are then all that the texture uploads. Texels beyond the edges of the world are transparent. What else was drawn into the texture stays where the world does not change."""


class RigidbodyType(enum.Enum):
    """How the physics moves a body."""
    STATIC = 0
    KINEMATIC = 1
    DYNAMIC = 2


class LightType(enum.Enum):
    """The kinds of light."""
    POINT = 0
    SPOT = 1
    DIRECTIONAL = 2


class TextAlignment(enum.Enum):
    """How the lines of a text line up with its position."""
    LEFT = 0
    CENTER = 1
    RIGHT = 2


class TextVerticalAlignment(enum.Enum):
    """Where the block of lines of a text is, from its position."""
    TOP = 0
    CENTER = 1
    BOTTOM = 2


@final
class Transform:
    """Where an entity is, relative to its parent: every entity has one. Rotations are in radians, counterclockwise."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def position(self) -> Vec3:
        """The position relative to the parent. A Vec2 sets x and y and keeps z."""
    @position.setter
    def position(self, value: _Vec2Like | _Vec3Like) -> None: ...
    @property
    def rotation(self) -> float:
        """The rotation relative to the parent, in radians."""
    @rotation.setter
    def rotation(self, value: float) -> None: ...
    @property
    def scale(self) -> Vec2:
        """The scale relative to the parent."""
    @scale.setter
    def scale(self, value: _Vec2Like) -> None: ...
    @property
    def world_position(self) -> Vec3:
        """The position in the world. A Vec2 sets x and y and keeps z."""
    @world_position.setter
    def world_position(self, value: _Vec2Like | _Vec3Like) -> None: ...
    @property
    def world_rotation(self) -> float:
        """The rotation in the world, in radians."""
    @property
    def world_scale(self) -> Vec2:
        """The scale in the world."""


@final
class SpriteRenderer:
    """Draws a texture, or a rectangle of a color, where the entity is."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def color(self) -> Vec4:
        """The color the texture is multiplied with: red, green, blue and alpha from 0 to 1."""
    @color.setter
    def color(self, value: _Vec4Like) -> None: ...
    @property
    def texture(self) -> str | PixelTexture:
        """The asset path of the texture, the PixelTexture to draw, or "" for a plain rectangle."""
    @texture.setter
    def texture(self, value: str | PixelTexture | None) -> None: ...
    @property
    def normal_map(self) -> str | PixelTexture:
        """The asset path of the normal map that lights use, a PixelTexture that holds one, or "" for none."""
    @normal_map.setter
    def normal_map(self, value: str | PixelTexture | None) -> None: ...
    @property
    def uv_min(self) -> Vec2:
        """The top left of the part of the texture to draw, from 0 to 1."""
    @uv_min.setter
    def uv_min(self, value: _Vec2Like) -> None: ...
    @property
    def uv_max(self) -> Vec2:
        """The bottom right of the part of the texture to draw, from 0 to 1."""
    @uv_max.setter
    def uv_max(self, value: _Vec2Like) -> None: ...
    @property
    def tiling(self) -> Vec2:
        """How often the texture repeats across the sprite."""
    @tiling.setter
    def tiling(self, value: _Vec2Like) -> None: ...
    @property
    def pixels_per_unit(self) -> float:
        """How many texels make one unit of the world, which sizes the sprite after its texture; 0 for a sprite of one unit."""
    @pixels_per_unit.setter
    def pixels_per_unit(self, value: float) -> None: ...
    @property
    def flip_x(self) -> bool:
        """Whether the texture is mirrored left to right."""
    @flip_x.setter
    def flip_x(self, value: bool) -> None: ...
    @property
    def flip_y(self) -> bool:
        """Whether the texture is mirrored top to bottom."""
    @flip_y.setter
    def flip_y(self, value: bool) -> None: ...
    @property
    def lit(self) -> bool:
        """Whether lights and the ambient color of the scene light the sprite."""
    @lit.setter
    def lit(self, value: bool) -> None: ...
    @property
    def visible(self) -> bool:
        """Whether the sprite is drawn."""
    @visible.setter
    def visible(self, value: bool) -> None: ...
    @property
    def sorting_layer(self) -> int:
        """Layers with higher numbers are drawn over those with lower ones."""
    @sorting_layer.setter
    def sorting_layer(self, value: int) -> None: ...
    @property
    def order_in_layer(self) -> int:
        """Within a layer, higher numbers are drawn over lower ones."""
    @order_in_layer.setter
    def order_in_layer(self, value: int) -> None: ...
    @property
    def size(self) -> Vec2:
        """The size of the sprite before the transform scales it."""


@final
class CircleRenderer:
    """Draws a circle, or a ring, of a color where the entity is."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def color(self) -> Vec4:
        """Red, green, blue and alpha from 0 to 1."""
    @color.setter
    def color(self, value: _Vec4Like) -> None: ...
    @property
    def thickness(self) -> float:
        """How much of the radius is filled, from the edge in: 1 for a disc."""
    @thickness.setter
    def thickness(self, value: float) -> None: ...
    @property
    def fade(self) -> float:
        """How soft the edges are, as a part of the radius."""
    @fade.setter
    def fade(self, value: float) -> None: ...
    @property
    def lit(self) -> bool:
        """Whether lights and the ambient color of the scene light the circle."""
    @lit.setter
    def lit(self, value: bool) -> None: ...
    @property
    def visible(self) -> bool:
        """Whether the circle is drawn."""
    @visible.setter
    def visible(self, value: bool) -> None: ...
    @property
    def sorting_layer(self) -> int:
        """Layers with higher numbers are drawn over those with lower ones."""
    @sorting_layer.setter
    def sorting_layer(self, value: int) -> None: ...
    @property
    def order_in_layer(self) -> int:
        """Within a layer, higher numbers are drawn over lower ones."""
    @order_in_layer.setter
    def order_in_layer(self, value: int) -> None: ...


@final
class Text:
    """Draws text where the entity is."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def text(self) -> str:
        """The text to draw."""
    @text.setter
    def text(self, value: str) -> None: ...
    @property
    def font(self) -> str:
        """The asset path of the font, or "" for the font of the engine."""
    @font.setter
    def font(self, value: str | None) -> None: ...
    @property
    def color(self) -> Vec4:
        """Red, green, blue and alpha from 0 to 1."""
    @color.setter
    def color(self, value: _Vec4Like) -> None: ...
    @property
    def kerning(self) -> float:
        """Extra space between characters, in units of the font size."""
    @kerning.setter
    def kerning(self, value: float) -> None: ...
    @property
    def line_spacing(self) -> float:
        """Extra space between lines, in units of the font size."""
    @line_spacing.setter
    def line_spacing(self, value: float) -> None: ...
    @property
    def alignment(self) -> TextAlignment:
        """How lines line up with the position of the entity."""
    @alignment.setter
    def alignment(self, value: TextAlignment) -> None: ...
    @property
    def vertical_alignment(self) -> TextVerticalAlignment:
        """Where the block of lines is: below the position of the entity, centered on it or above it."""
    @vertical_alignment.setter
    def vertical_alignment(self, value: TextVerticalAlignment) -> None: ...
    @property
    def visible(self) -> bool:
        """Whether the text is drawn."""
    @visible.setter
    def visible(self, value: bool) -> None: ...
    @property
    def sorting_layer(self) -> int:
        """Layers with higher numbers are drawn over those with lower ones."""
    @sorting_layer.setter
    def sorting_layer(self, value: int) -> None: ...
    @property
    def order_in_layer(self) -> int:
        """Within a layer, higher numbers are drawn over lower ones."""
    @order_in_layer.setter
    def order_in_layer(self, value: int) -> None: ...


@final
class Camera:
    """Shows the scene: the primary camera of the scene is what the game shows."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def primary(self) -> bool:
        """Whether the scene may be seen through this camera."""
    @primary.setter
    def primary(self, value: bool) -> None: ...
    @property
    def background_color(self) -> Vec4:
        """The color behind everything: red, green, blue and alpha from 0 to 1."""
    @background_color.setter
    def background_color(self, value: _Vec4Like) -> None: ...
    @property
    def orthographic_size(self) -> float:
        """How much of the world the camera shows from top to bottom, in units."""
    @orthographic_size.setter
    def orthographic_size(self, value: float) -> None: ...
    @property
    def near_clip(self) -> float:
        """The depth below which nothing is shown; set_clip changes it."""
    @property
    def far_clip(self) -> float:
        """The depth above which nothing is shown; set_clip changes it."""
    @property
    def aspect_ratio(self) -> float:
        """The width of what the camera shows divided by its height, which the viewport sets."""
    @property
    def viewport_size(self) -> Vec2:
        """The size of the view of the game in pixels, as of the last time it was drawn through the camera: 1280 by 720 before then."""
    def set_clip(self, near: float, far: float) -> None:
        """Sets the depths between which the camera shows things."""
    def viewport_to_world(self, point: _Vec2Like) -> Vec2:
        """The point of the world that the camera shows at a point of the view of the game, given in pixels from its top left corner as Input.mouse_position gives them, in a view of viewport_size."""
    def world_to_viewport(self, point: _Vec2Like) -> Vec2:
        """The point of the view of the game, in pixels from its top left corner, at which the camera shows a point of the world, in a view of viewport_size."""


@final
class Light2D:
    """Lights the lit sprites and circles around the entity."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def type(self) -> LightType:
        """Whether the light is a point, a spot or a directional light."""
    @type.setter
    def type(self, value: LightType) -> None: ...
    @property
    def color(self) -> Vec3:
        """Red, green and blue from 0 to 1."""
    @color.setter
    def color(self, value: _Vec3Like) -> None: ...
    @property
    def intensity(self) -> float:
        """How bright the light is."""
    @intensity.setter
    def intensity(self, value: float) -> None: ...
    @property
    def radius(self) -> float:
        """How far a point or spot light reaches, in units."""
    @radius.setter
    def radius(self, value: float) -> None: ...
    @property
    def falloff(self) -> float:
        """How quickly the light fades towards its radius."""
    @falloff.setter
    def falloff(self, value: float) -> None: ...
    @property
    def height(self) -> float:
        """How far above the sprites the light is, for normal maps."""
    @height.setter
    def height(self, value: float) -> None: ...
    @property
    def inner_angle(self) -> float:
        """Half the angle of the full light of a spot, in radians."""
    @inner_angle.setter
    def inner_angle(self, value: float) -> None: ...
    @property
    def outer_angle(self) -> float:
        """Half the angle a spot reaches, in radians."""
    @outer_angle.setter
    def outer_angle(self, value: float) -> None: ...
    @property
    def elevation(self) -> float:
        """The angle of a directional light above the sprites, in radians."""
    @elevation.setter
    def elevation(self, value: float) -> None: ...
    @property
    def enabled(self) -> bool:
        """Whether the light shines."""
    @enabled.setter
    def enabled(self, value: bool) -> None: ...


@final
class Rigidbody2D:
    """Lets the physics move the entity, which its colliders and those of the entities below it shape."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def type(self) -> RigidbodyType:
        """Whether the body is static, kinematic or dynamic."""
    @type.setter
    def type(self, value: RigidbodyType) -> None: ...
    @property
    def linear_velocity(self) -> Vec2:
        """The velocity in units per second."""
    @linear_velocity.setter
    def linear_velocity(self, value: _Vec2Like) -> None: ...
    @property
    def angular_velocity(self) -> float:
        """The angular velocity in radians per second, counterclockwise."""
    @angular_velocity.setter
    def angular_velocity(self, value: float) -> None: ...
    @property
    def gravity_scale(self) -> float:
        """How strongly gravity pulls the body: 0 for not at all."""
    @gravity_scale.setter
    def gravity_scale(self, value: float) -> None: ...
    @property
    def linear_damping(self) -> float:
        """How quickly the body slows down by itself."""
    @linear_damping.setter
    def linear_damping(self, value: float) -> None: ...
    @property
    def angular_damping(self) -> float:
        """How quickly the body stops turning by itself."""
    @angular_damping.setter
    def angular_damping(self, value: float) -> None: ...
    @property
    def fixed_rotation(self) -> bool:
        """Whether the body keeps from turning."""
    @fixed_rotation.setter
    def fixed_rotation(self, value: bool) -> None: ...
    @property
    def bullet(self) -> bool:
        """Whether the body is kept from passing through others at high speed."""
    @bullet.setter
    def bullet(self, value: bool) -> None: ...
    @property
    def allow_sleep(self) -> bool:
        """Whether the physics may stop simulating the body while it rests."""
    @allow_sleep.setter
    def allow_sleep(self, value: bool) -> None: ...
    @property
    def mass(self) -> float:
        """The mass of a dynamic body in kilograms, from the density and size of its colliders; 0 for other bodies."""
    def apply_force(self, force: _Vec2Like, point: _Vec2Like | None = None) -> None:
        """Pushes a dynamic body during the next step, in newtons: at its center of mass, or at a point of the world, which turns it as well."""
    def apply_impulse(self, impulse: _Vec2Like, point: _Vec2Like | None = None) -> None:
        """Changes the velocity of a dynamic body at once, in newton seconds: at its center of mass, or at a point of the world."""
    def apply_torque(self, torque: float) -> None:
        """Turns a dynamic body during the next step, in newton meters, counterclockwise."""
    def apply_angular_impulse(self, impulse: float) -> None:
        """Changes the angular velocity of a dynamic body at once, counterclockwise."""


@final
class BoxCollider2D:
    """A rectangle that collides, for the body of the entity or of one above it."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def offset(self) -> Vec2:
        """Where the center is, relative to the entity."""
    @offset.setter
    def offset(self, value: _Vec2Like) -> None: ...
    @property
    def size(self) -> Vec2:
        """The width and height before the transform scales them."""
    @size.setter
    def size(self, value: _Vec2Like) -> None: ...
    @property
    def density(self) -> float:
        """The mass of a square unit, in kilograms."""
    @density.setter
    def density(self, value: float) -> None: ...
    @property
    def friction(self) -> float:
        """How much the collider resists sliding along others: 0 for ice."""
    @friction.setter
    def friction(self, value: float) -> None: ...
    @property
    def restitution(self) -> float:
        """How much of its speed a collision gives back: 0 for none, 1 for all."""
    @restitution.setter
    def restitution(self, value: float) -> None: ...
    @property
    def is_trigger(self) -> bool:
        """Whether the collider only notices what enters it instead of colliding."""
    @is_trigger.setter
    def is_trigger(self, value: bool) -> None: ...
    @property
    def collision_layers(self) -> int:
        """The layers the collider is on, one bit each."""
    @collision_layers.setter
    def collision_layers(self, value: int) -> None: ...
    @property
    def collision_mask(self) -> int:
        """The layers the collider collides with, one bit each."""
    @collision_mask.setter
    def collision_mask(self, value: int) -> None: ...


@final
class CircleCollider2D:
    """A circle that collides, for the body of the entity or of one above it."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def offset(self) -> Vec2:
        """Where the center is, relative to the entity."""
    @offset.setter
    def offset(self, value: _Vec2Like) -> None: ...
    @property
    def radius(self) -> float:
        """The radius before the transform scales it."""
    @radius.setter
    def radius(self, value: float) -> None: ...
    @property
    def density(self) -> float:
        """The mass of a square unit, in kilograms."""
    @density.setter
    def density(self, value: float) -> None: ...
    @property
    def friction(self) -> float:
        """How much the collider resists sliding along others: 0 for ice."""
    @friction.setter
    def friction(self, value: float) -> None: ...
    @property
    def restitution(self) -> float:
        """How much of its speed a collision gives back: 0 for none, 1 for all."""
    @restitution.setter
    def restitution(self, value: float) -> None: ...
    @property
    def is_trigger(self) -> bool:
        """Whether the collider only notices what enters it instead of colliding."""
    @is_trigger.setter
    def is_trigger(self, value: bool) -> None: ...
    @property
    def collision_layers(self) -> int:
        """The layers the collider is on, one bit each."""
    @collision_layers.setter
    def collision_layers(self, value: int) -> None: ...
    @property
    def collision_mask(self) -> int:
        """The layers the collider collides with, one bit each."""
    @collision_mask.setter
    def collision_mask(self, value: int) -> None: ...


@final
class CapsuleCollider2D:
    """An upright capsule that collides, for the body of the entity or of one above it."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def offset(self) -> Vec2:
        """Where the center is, relative to the entity."""
    @offset.setter
    def offset(self, value: _Vec2Like) -> None: ...
    @property
    def size(self) -> Vec2:
        """The width and the height, caps included, before the transform scales them."""
    @size.setter
    def size(self, value: _Vec2Like) -> None: ...
    @property
    def density(self) -> float:
        """The mass of a square unit, in kilograms."""
    @density.setter
    def density(self, value: float) -> None: ...
    @property
    def friction(self) -> float:
        """How much the collider resists sliding along others: 0 for ice."""
    @friction.setter
    def friction(self, value: float) -> None: ...
    @property
    def restitution(self) -> float:
        """How much of its speed a collision gives back: 0 for none, 1 for all."""
    @restitution.setter
    def restitution(self, value: float) -> None: ...
    @property
    def is_trigger(self) -> bool:
        """Whether the collider only notices what enters it instead of colliding."""
    @is_trigger.setter
    def is_trigger(self, value: bool) -> None: ...
    @property
    def collision_layers(self) -> int:
        """The layers the collider is on, one bit each."""
    @collision_layers.setter
    def collision_layers(self, value: int) -> None: ...
    @property
    def collision_mask(self) -> int:
        """The layers the collider collides with, one bit each."""
    @collision_mask.setter
    def collision_mask(self, value: int) -> None: ...


@final
class AudioSource:
    """Plays a sound where the entity is."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def clip(self) -> str:
        """The asset path of the sound file, or "" for none."""
    @clip.setter
    def clip(self, value: str | None) -> None: ...
    @property
    def volume(self) -> float:
        """How loud the sound is: 0 is silent, 1 as loud as its file."""
    @volume.setter
    def volume(self, value: float) -> None: ...
    @property
    def pitch(self) -> float:
        """How fast the sound plays: 2 is twice as fast and an octave higher."""
    @pitch.setter
    def pitch(self, value: float) -> None: ...
    @property
    def loop(self) -> bool:
        """Whether the sound starts over when it ends."""
    @loop.setter
    def loop(self, value: bool) -> None: ...
    @property
    def play_on_start(self) -> bool:
        """Whether the sound plays when the scene starts."""
    @play_on_start.setter
    def play_on_start(self, value: bool) -> None: ...
    @property
    def spatial(self) -> bool:
        """Whether the sound comes from where the entity is, heard from the listener."""
    @spatial.setter
    def spatial(self, value: bool) -> None: ...
    @property
    def min_distance(self) -> float:
        """Up to this distance a spatial sound is heard at full volume."""
    @min_distance.setter
    def min_distance(self, value: float) -> None: ...
    @property
    def max_distance(self) -> float:
        """From this distance on a spatial sound is not heard at all."""
    @max_distance.setter
    def max_distance(self, value: float) -> None: ...
    def play(self) -> None:
        """Plays the sound from its start."""
    def pause(self) -> None:
        """Pauses the sound where it is."""
    def resume(self) -> None:
        """Plays a paused sound on from where it was paused."""
    def stop(self) -> None:
        """Stops the sound."""
    @property
    def is_playing(self) -> bool:
        """Whether the sound plays."""
    @property
    def is_paused(self) -> bool:
        """Whether the sound is paused."""


@final
class AudioListener:
    """Where the scene is heard from, in place of its primary camera."""
    @property
    def entity(self) -> Entity:
        """The entity of the component."""
    @property
    def pan_distance(self) -> float:
        """How far to the side a spatial sound has to be to come from one side alone."""
    @pan_distance.setter
    def pan_distance(self, value: float) -> None: ...


class Key(enum.IntEnum):
    """The keys of the keyboard, named as on a US layout."""
    SPACE = 32
    APOSTROPHE = 39
    COMMA = 44
    MINUS = 45
    PERIOD = 46
    SLASH = 47
    D0 = 48
    D1 = 49
    D2 = 50
    D3 = 51
    D4 = 52
    D5 = 53
    D6 = 54
    D7 = 55
    D8 = 56
    D9 = 57
    SEMICOLON = 59
    EQUAL = 61
    A = 65
    B = 66
    C = 67
    D = 68
    E = 69
    F = 70
    G = 71
    H = 72
    I = 73
    J = 74
    K = 75
    L = 76
    M = 77
    N = 78
    O = 79
    P = 80
    Q = 81
    R = 82
    S = 83
    T = 84
    U = 85
    V = 86
    W = 87
    X = 88
    Y = 89
    Z = 90
    LEFT_BRACKET = 91
    BACKSLASH = 92
    RIGHT_BRACKET = 93
    GRAVE_ACCENT = 96
    WORLD_1 = 161
    WORLD_2 = 162
    ESCAPE = 256
    ENTER = 257
    TAB = 258
    BACKSPACE = 259
    INSERT = 260
    DELETE = 261
    RIGHT = 262
    LEFT = 263
    DOWN = 264
    UP = 265
    PAGE_UP = 266
    PAGE_DOWN = 267
    HOME = 268
    END = 269
    CAPS_LOCK = 280
    SCROLL_LOCK = 281
    NUM_LOCK = 282
    PRINT_SCREEN = 283
    PAUSE = 284
    F1 = 290
    F2 = 291
    F3 = 292
    F4 = 293
    F5 = 294
    F6 = 295
    F7 = 296
    F8 = 297
    F9 = 298
    F10 = 299
    F11 = 300
    F12 = 301
    F13 = 302
    F14 = 303
    F15 = 304
    F16 = 305
    F17 = 306
    F18 = 307
    F19 = 308
    F20 = 309
    F21 = 310
    F22 = 311
    F23 = 312
    F24 = 313
    F25 = 314
    KP_0 = 320
    KP_1 = 321
    KP_2 = 322
    KP_3 = 323
    KP_4 = 324
    KP_5 = 325
    KP_6 = 326
    KP_7 = 327
    KP_8 = 328
    KP_9 = 329
    KP_DECIMAL = 330
    KP_DIVIDE = 331
    KP_MULTIPLY = 332
    KP_SUBTRACT = 333
    KP_ADD = 334
    KP_ENTER = 335
    KP_EQUAL = 336
    LEFT_SHIFT = 340
    LEFT_CONTROL = 341
    LEFT_ALT = 342
    LEFT_SUPER = 343
    RIGHT_SHIFT = 344
    RIGHT_CONTROL = 345
    RIGHT_ALT = 346
    RIGHT_SUPER = 347
    MENU = 348


class MouseButton(enum.IntEnum):
    """The buttons of the mouse."""
    LEFT = 0
    RIGHT = 1
    MIDDLE = 2
    BUTTON_3 = 3
    BUTTON_4 = 4
    BUTTON_5 = 5
    BUTTON_6 = 6
    BUTTON_7 = 7


class GamepadButton(enum.IntEnum):
    """The buttons of a gamepad, laid out as on an Xbox controller."""
    A = 0
    B = 1
    X = 2
    Y = 3
    LEFT_BUMPER = 4
    RIGHT_BUMPER = 5
    BACK = 6
    START = 7
    GUIDE = 8
    LEFT_THUMB = 9
    RIGHT_THUMB = 10
    DPAD_UP = 11
    DPAD_RIGHT = 12
    DPAD_DOWN = 13
    DPAD_LEFT = 14


class GamepadAxis(enum.IntEnum):
    """The axes of a gamepad: sticks from -1 to 1, with y positive downwards, and triggers from -1, released, to 1."""
    LEFT_X = 0
    LEFT_Y = 1
    RIGHT_X = 2
    RIGHT_Y = 3
    LEFT_TRIGGER = 4
    RIGHT_TRIGGER = 5


@final
class Input:
    """The keyboard, the mouse and the gamepads as they are in the current frame. "Just" pressed or released holds for the one frame in which it happened."""
    MAX_GAMEPADS: ClassVar[int]
    @staticmethod
    def is_key_pressed(key: Key | int) -> bool:
        """Whether a key is held down."""
    @staticmethod
    def is_key_just_pressed(key: Key | int) -> bool:
        """Whether a key went down in this frame."""
    @staticmethod
    def is_key_just_released(key: Key | int) -> bool:
        """Whether a key was released in this frame."""
    @staticmethod
    def is_mouse_button_pressed(button: MouseButton | int) -> bool:
        """Whether a mouse button is held down."""
    @staticmethod
    def is_mouse_button_just_pressed(button: MouseButton | int) -> bool:
        """Whether a mouse button went down in this frame."""
    @staticmethod
    def is_mouse_button_just_released(button: MouseButton | int) -> bool:
        """Whether a mouse button was released in this frame."""
    @staticmethod
    def mouse_position() -> Vec2:
        """Where the cursor is, in pixels from the top left corner of the view of the game."""
    @staticmethod
    def mouse_delta() -> Vec2:
        """How far the cursor moved since the last frame, in pixels."""
    @staticmethod
    def mouse_scroll() -> Vec2:
        """How far the wheels of the mouse turned in this frame."""
    @staticmethod
    def typed_text() -> str:
        """The text typed in this frame."""
    @staticmethod
    def is_gamepad_connected(gamepad: int = 0) -> bool:
        """Whether a gamepad, numbered from 0, is connected. The first gamepad that connects is 0, the next the lowest number that is free, and a gamepad keeps its number while it stays connected."""
    @staticmethod
    def gamepad_name(gamepad: int = 0) -> str:
        """What the system calls a gamepad, such as the name of its model, while it is connected; an empty text otherwise."""
    @staticmethod
    def is_gamepad_button_pressed(button: GamepadButton | int, gamepad: int = 0) -> bool:
        """Whether a button of a gamepad is held down."""
    @staticmethod
    def is_gamepad_button_just_pressed(button: GamepadButton | int, gamepad: int = 0) -> bool:
        """Whether a button of a gamepad went down in this frame."""
    @staticmethod
    def is_gamepad_button_just_released(button: GamepadButton | int, gamepad: int = 0) -> bool:
        """Whether a button of a gamepad was released in this frame."""
    @staticmethod
    def gamepad_axis(axis: GamepadAxis | int, gamepad: int = 0) -> float:
        """Where an axis of a gamepad is. A stick reports 0 on both axes near its middle, within its dead zone, and beyond it how far it is towards its rim, from 0 without a jump and never further than 1 from the middle."""


@final
class Log:
    """Puts messages into the log of the game, next to what scripts print, which goes in as info."""
    @staticmethod
    def trace(message: object) -> None:
        """Logs a message that only matters while a game is being worked on: exported games leave it out."""
    @staticmethod
    def info(message: object) -> None:
        """Logs a message."""
    @staticmethod
    def warn(message: object) -> None:
        """Logs a message about something that may be wrong."""
    @staticmethod
    def error(message: object) -> None:
        """Logs a message about something that is wrong."""
    @staticmethod
    def critical(message: object) -> None:
        """Logs a message about something that keeps the game from going on."""

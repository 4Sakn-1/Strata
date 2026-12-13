# Strata

Strata is a 2D game engine for Windows, macOS and Linux (Ubuntu 24 and newer), written in
C++20. Games are made in its editor, by hand or by an AI agent that drives the editor through
its tools, scripted in Python and exported as programs that players start.

- **Rendering** with Vulkan through nvrhi: sprites with normal maps, 2D lights, circles and
  text, sorted in layers and batched.
- **Physics** with Box2D: bodies, box, circle and capsule colliders, triggers, contact
  events, raycasts and overlap queries.
- **Audio** with miniaudio: sounds in the world that are heard from a listener, music and
  one-shots, from WAV, FLAC, MP3 and Ogg Vorbis files.
- **Scripting** in Python, which comes with the engine: scripts are classes with fields
  that the editor shows, and reach the engine through the module `strata`.
- **Scenes** of entities and components in JSON files, with a hierarchy, and prefabs.
- **An editor** with the hierarchy of the scene, the properties of its entities, a view
  with handles that move, turn and scale them, the files of the project, undo and redo,
  and a play mode that plays the game inside it.
- **Export**: a directory with an executable named after the game, its assets in a pack
  and the Python that its scripts run on. Players need a graphics driver with Vulkan 1.3;
  on Windows nothing else has to be installed.
- **Automation**: the editor is a server of the Model Context Protocol, whose tools do
  what its user interface does. An agent can make a whole game with them, look at it,
  play it with the keyboard and the mouse, and export it.

## Building

Strata needs CMake 3.28 or newer, a C++20 compiler (Visual Studio 2022 or newer, GCC 13 or
newer, Clang 17 or newer) and a Vulkan 1.3 driver. CMake downloads everything else when it
configures, pinned and verified. On Linux, GLFW is built against the development packages
of X11 and Wayland, which on Ubuntu are `xorg-dev`, `libwayland-dev` and `libxkbcommon-dev`.
The tools in `scripts/`, such as the style check and the launcher that serves the editor to
AI agents, run on a Python 3 of your own; games bring along the Python that they need. With
the validation layer of Vulkan (the Vulkan SDK of LunarG, or `vulkan-validationlayers` on
Ubuntu), Debug builds and the tests check every use of the GPU.

```sh
cmake -S . -B build
cmake --build build --config Release
```

Generators with one configuration, such as Ninja and Makefiles, take
`-DCMAKE_BUILD_TYPE=Release` when they configure instead of `--config`. There are three
configurations: `Debug` checks the most and is slow, `Release` is for day-to-day work, and
`Dist` is what games for players are made of. `CMakePresets.json` has a preset for each:
`cmake --preset release`, then `cmake --build --preset release`.

Makefiles build one file at a time unless `--parallel 4` asks for more. Some files of Strata
need much memory to compile, so ask for no more than one job for every 2 GB of memory:
`--parallel` without a number has Makefiles start every job at once, which can use up the
memory of a laptop.

The programs are in `build/bin/<configuration>/`:

| Program | What it is |
| --- | --- |
| `StrataEditor` | The editor. `--project Game.stproj` opens a project. |
| `Runtime/StrataRuntime` | Plays a game: `--project Game.stproj`, or the pack next to it. Exported games are copies of it. |
| `StrataTests` | The tests. |

## Making a game

Start `StrataEditor` and make a project (File, New Project). A project is a project file
(`.stproj`) with a directory of assets next to it: pictures, sounds, fonts, scripts,
scenes and prefabs. Build the scene from entities and their components, press Play to
try it, and export it with Project, Export Game.

A script is a class derived from `strata.Script` in a Python file among the assets:

```python
from strata import Input, Key, Rigidbody2D, Script


class Player(Script):
    speed: float = 6.0
    jump: float = 9.0

    def on_create(self):
        self.body = self.entity.get_component(Rigidbody2D)

    def on_update(self, timestep):
        direction = Input.is_key_pressed(Key.RIGHT) - Input.is_key_pressed(Key.LEFT)
        self.body.linear_velocity = (direction * self.speed, self.body.linear_velocity.y)
        if Input.is_key_just_pressed(Key.SPACE):
            self.body.apply_impulse((0, self.jump * self.body.mass))

    def on_collision_begin(self, contact):
        if contact.entity is not None and contact.entity.name == "Spikes":
            self.entity.destroy()
```

`speed` and `jump` are fields: the editor shows them with the script of an entity, and the
scene keeps their values. `Strata/Resources/Scripting/strata.pyi` describes the whole module
for editors and type checkers, and the feature project in `Strata-Tests/Project` uses all
of it.

## Making a game with an AI agent

`StrataEditor --mcp` serves an agent on its standard input and output, and
`--headless` runs it without a window. For Claude Code the repository is set up already:
`.mcp.json` starts the editor that was built last as the server `strata`, through
`scripts/strata_mcp.py`, and the editor tells the agent what its tools do, from an empty
project to the exported game. Start Claude Code in the root of the repository, approve the
server, and ask for a game.

The launcher runs on the Python 3 that the command `python` starts. Where the command has
another name, such as `python3` on many Linux and macOS systems, the environment variable
`STRATA_PYTHON` names it: `STRATA_PYTHON=python3` where Claude Code is started.

Claude Code can also work with you in the editor you have open. The window Terminal, a tab
behind the console, runs your shell in the directory of the project. Start Claude Code in its
menu under the right mouse button starts `claude` in a window Claude Code next to it,
connected to this editor, so that it sees and changes what you do; Continue Claude Code goes
on with the last conversation, as after the editor closed. Claude Code has to be installed
and on the `PATH`. While the scene has changes that are not saved, it does not replace the
scene or the project: it saves first or asks you.

## Developing Strata

Every change comes with tests, and the whole suite passes in Debug, Release and Dist before
it is committed. The code style follows [Hazel](https://github.com/TheCherno/Hazel), and
`scripts/check_style.py` checks its mechanical rules.

```sh
cmake --build build --config Debug --target StrataTests
build/bin/Debug/StrataTests                               # every test
ctest --test-dir build -C Debug --output-on-failure -j 4  # one process a test
python scripts/check_style.py                             # the mechanical style rules
cmake --build build --target docs                         # the reference, with Doxygen
```

Tests that draw need a Vulkan device and skip themselves without one;
`STRATA_REQUIRE_GPU=1` turns those skips into failures.

The reference, which `docs` writes into `build/docs/html/index.html`, starts with this page
and describes every class of the engine and the editor, and the module `strata` that games
are scripted with.

## Platforms

Strata is developed and tested on Windows. The code for macOS and Linux is written against
the same interfaces and built by the same CMake files, but has not been built or tested on
those systems yet. On macOS, Vulkan is MoltenVK, which Strata does not bring along: it needs
the Vulkan loader where macOS finds a library by its name, in `/usr/local/lib`, where the
system-wide install of the Vulkan SDK of LunarG puts it.

## Third-party components

Strata is built on GLFW, nvrhi, glm, Box2D, miniaudio, EnTT, CPython, pybind11, Dear ImGui
and others. [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists them with their
licenses, and every exported game carries the notices of the components that are part of
it.

## License

Strata is available under the MIT license (see [LICENSE](LICENSE)). Games made with it may
be sold and passed on freely; each carries the notice of Strata along with those of the
components above, which the export puts next to it.

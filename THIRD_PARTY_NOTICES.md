# Third-party notices

Strata is built on the open-source components listed here. All of them are downloaded by
CMake at configure time, pinned to an exact version and verified by hash (see
`cmake/StrataDependencies.cmake` and `cmake/StrataPython.cmake`), and so is the list of the
software that CPython incorporates, its `Doc/license.rst`. The only third-party file stored
in this repository is the Roboto font: among the resources of the engine, and once more
among the assets of the feature project of the tests (`Strata-Tests/Project/Assets/Fonts/`),
with its license next to it in both places.

The full license text of each component is part of its source archive, which CMake unpacks
to `build/_deps/<name>-src/`. Every exported game carries the licenses of the components
below in `THIRD_PARTY_NOTICES.txt`, which `cmake/StrataNotices.cmake` puts together from
those files. A test checks that the file names every component of the table with its
version, so a component that is added here is added there too.

## Components that become part of games

These are compiled into the engine or shipped next to it, so every game made with Strata
contains them. Their licenses ask for the copyright notice and license text to be included
with distributed binaries.

| Component | Version | License | Used for |
| --- | --- | --- | --- |
| [GLFW](https://www.glfw.org) | 3.5.1 | Zlib | Windows and input |
| [glm](https://github.com/g-truc/glm) | 1.0.3 | MIT (or The Happy Bunny License) | Math |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | 1.4.352 | Apache-2.0 OR MIT | Vulkan API definitions |
| [nvrhi](https://github.com/NVIDIA-RTX/NVRHI) | commit 648f745 | MIT | Rendering hardware interface |
| [Box2D](https://box2d.org) | 3.2.0 | MIT | 2D physics |
| [spdlog](https://github.com/gabime/spdlog) (bundles [fmt](https://github.com/fmtlib/fmt)) | 1.17.0 | MIT | Logging and text formatting |
| [EnTT](https://github.com/skypjack/entt) | 4.0.0 | MIT | Entity component system |
| [JSON for Modern C++](https://github.com/nlohmann/json) | 3.12.0 | MIT | Scene, prefab and project files |
| [pybind11](https://github.com/pybind/pybind11) | 3.1.0 | BSD-3-Clause | C++/Python bindings |
| [CPython](https://www.python.org), as built by [python-build-standalone](https://github.com/astral-sh/python-build-standalone) | 3.14.10 (20261201) | PSF-2.0; the software it incorporates under its own licenses, as the `LICENSE.txt` of the distribution and CPython's `Doc/license.rst` list them | Scripting runtime |
| [miniaudio](https://miniaud.io) (bundles dr_wav, dr_flac and dr_mp3) | 0.11.26 | MIT-0 OR Unlicense (public domain) | Audio playback; WAV, FLAC and MP3 decoding |
| [stb_vorbis](https://github.com/nothings/stb), as bundled with miniaudio in `extras/` | 1.22 | MIT OR Unlicense (public domain) | Ogg Vorbis decoding |
| [stb](https://github.com/nothings/stb) (image, image_write, truetype, rect_pack) | commit 6b5799b | MIT OR Unlicense (public domain) | Image files, font rasterization, atlas packing |
| [Roboto](https://fonts.google.com/specimen/Roboto) | Medium | Apache-2.0, see `Strata/Resources/Fonts/Roboto-LICENSE.txt` | Default font |

On Linux and macOS, python-build-standalone may link libraries into Python that neither of
those two lists names, such as libedit, ncurses and libuuid. The notices of games do not
hold their licenses yet: check the licenses that python-build-standalone documents for its
builds before shipping a game on those systems.

## Components of the editor

These are part of the tools that games are made with and never of a game: the runtime does
not link them, which a test checks. The editor carries their licenses, and those of the
components of games, in the `THIRD_PARTY_NOTICES.txt` next to it, which
`cmake/StrataNotices.cmake` puts together like that of games.

| Component | Version | License | Used for |
| --- | --- | --- | --- |
| [Dear ImGui](https://github.com/ocornut/imgui) (bundles stb_rect_pack, stb_textedit and stb_truetype) | 1.93.1, docking branch (commit 144727f) | MIT; the bundled stb files MIT OR Unlicense (public domain) | User interface of the editor |
| [libvterm](https://www.leonerd.org.uk/code/libvterm/) | 0.3.3 | MIT | Terminal emulation of the Terminal of the editor |
| [DejaVu fonts](https://dejavu-fonts.github.io) (DejaVu Sans Mono, regular and bold) | 2.37 | Bitstream Vera Fonts license; the changes of DejaVu in the public domain | Text of the Terminal of the editor |
| [Noto Sans Symbols 2](https://github.com/notofonts/symbols) | 2.008 | OFL-1.1 | Symbols of the Terminal of the editor |

## Components used only to build and test

These never end up in a game.

| Component | Version | License | Used for |
| --- | --- | --- | --- |
| [glslang](https://github.com/KhronosGroup/glslang) | 16.7.0 | BSD-3-Clause and others, see its `LICENSE.txt` | Compiling GLSL shaders to SPIR-V at build time |
| [Catch2](https://github.com/catchorg/Catch2) | 3.16.1 | BSL-1.0 | Unit tests |

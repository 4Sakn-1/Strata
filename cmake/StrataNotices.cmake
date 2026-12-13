# The notices that ship with every exported game, and with the editor.
#
# The components of games are Strata itself, under the license in LICENSE, the ones
# THIRD_PARTY_NOTICES.md names as becoming part of games, and the software that CPython
# incorporates; the editor has those and the components of the editor besides. Their licenses
# ask for the copyright notice and the license text to come with the binaries, so a file holds
# each license as the sources of the component have it. Tests check that every component of
# the sections of THIRD_PARTY_NOTICES.md is in the file, with its version, and that Strata
# comes first with its license.

# _strata_game_components(<variable>)
#
# Sets <variable> to the components of games: name | version | website | license | the file
# the license text is in | the text the license starts with | the text after its end. Without
# the last two the license is the whole file, and without the last one it goes on to the end
# of the file. No field may hold a semicolon.
function(_strata_game_components variable)
	if(CMAKE_HOST_WIN32)
		set(_python_license "${STRATA_PYTHON_ROOT}/LICENSE.txt")
	else()
		set(_python_license "${STRATA_PYTHON_ROOT}/lib/python${STRATA_PYTHON_VERSION_SHORT}/LICENSE.txt")
	endif()

	set(_components
		"Strata|${PROJECT_VERSION}|not published|MIT|${Strata_SOURCE_DIR}/LICENSE"
		"GLFW|3.5.1|https://www.glfw.org|Zlib|${glfw_SOURCE_DIR}/LICENSE.md"
		"glm|1.0.3|https://github.com/g-truc/glm|MIT (or The Happy Bunny License)|${glm_SOURCE_DIR}/copying.txt"
		"Vulkan-Headers|1.4.352|https://github.com/KhronosGroup/Vulkan-Headers|Apache-2.0 OR MIT, used under MIT|${vulkan_headers_SOURCE_DIR}/LICENSES/MIT.txt"
		"nvrhi|commit 648f745|https://github.com/NVIDIA-RTX/NVRHI|MIT|${nvrhi_SOURCE_DIR}/LICENSE.txt"
		"Box2D|3.2.0|https://box2d.org|MIT|${box2d_SOURCE_DIR}/LICENSE"
		"spdlog|1.17.0|https://github.com/gabime/spdlog|MIT|${spdlog_SOURCE_DIR}/LICENSE"
		"fmt, as bundled with spdlog|12.1.0|https://github.com/fmtlib/fmt|MIT|${spdlog_SOURCE_DIR}/include/spdlog/fmt/bundled/fmt.license.rst"
		"EnTT|4.0.0|https://github.com/skypjack/entt|MIT|${entt_SOURCE_DIR}/LICENSE"
		"JSON for Modern C++|3.12.0|https://github.com/nlohmann/json|MIT|${nlohmann_json_SOURCE_DIR}/LICENSE.MIT"
		"pybind11|3.1.0|https://github.com/pybind/pybind11|BSD-3-Clause|${pybind11_SOURCE_DIR}/LICENSE"
		"CPython, as built by python-build-standalone|${STRATA_PYTHON_VERSION} (${STRATA_PYTHON_RELEASE})|https://www.python.org|PSF-2.0, with the software of the distribution under its own licenses|${_python_license}"
		"Software incorporated in CPython: OpenSSL, expat, libffi, zlib, libmpdec, mimalloc and more|as listed for CPython ${STRATA_PYTHON_VERSION}|https://docs.python.org/${STRATA_PYTHON_VERSION_SHORT}/license.html|Each under its own license, as below|${STRATA_PYTHON_LICENSES}|Licenses and Acknowledgements for Incorporated Software"
		"miniaudio, with dr_wav, dr_flac and dr_mp3|0.11.26|https://miniaud.io|MIT-0 OR Unlicense (public domain)|${miniaudio_SOURCE_DIR}/LICENSE"
		"stb_vorbis, as bundled with miniaudio|1.22|https://github.com/nothings/stb|MIT OR Unlicense (public domain)|${miniaudio_SOURCE_DIR}/extras/stb_vorbis.c|This software is available under 2 licenses|*/"
		"stb (image, image_write, truetype, rect_pack)|commit 6b5799b|https://github.com/nothings/stb|MIT OR Unlicense (public domain)|${stb_SOURCE_DIR}/LICENSE"
		"Roboto|Medium|https://fonts.google.com/specimen/Roboto|Apache-2.0|${Strata_SOURCE_DIR}/Strata/Resources/Fonts/Roboto-LICENSE.txt"
	)
	set(${variable} "${_components}" PARENT_SCOPE)
endfunction()

# strata_write_game_notices(<file>)
#
# Writes the notices of games into <file> at configure time.
function(strata_write_game_notices file)
	_strata_game_components(_components)
	_strata_write_notices("${file}" "This game is made with Strata, an engine that is built on the open-source components\nbelow it. Their licenses, and that of Strata, ask for their notices to be passed on with\nthe game: here they are, each component with its license." ${_components})
endfunction()

# strata_write_editor_notices(<file>)
#
# Writes the notices of the editor into <file> at configure time: those of games, and of the
# components of the editor.
function(strata_write_editor_notices file)
	_strata_game_components(_components)
	list(APPEND _components
		"Dear ImGui, with stb_rect_pack, stb_textedit and stb_truetype|1.93.1, docking branch (commit 144727f)|https://github.com/ocornut/imgui|MIT, the stb files MIT OR Unlicense (public domain)|${imgui_SOURCE_DIR}/LICENSE.txt"
		"libvterm|0.3.3|https://www.leonerd.org.uk/code/libvterm/|MIT|${libvterm_SOURCE_DIR}/LICENSE"
		"DejaVu fonts (DejaVu Sans Mono)|2.37|https://dejavu-fonts.github.io|Bitstream Vera Fonts license, with the changes of DejaVu in the public domain|${dejavu_fonts_SOURCE_DIR}/LICENSE"
		"Noto Sans Symbols 2|2.008|https://github.com/notofonts/symbols|OFL-1.1|${noto_symbols_SOURCE_DIR}/OFL.txt"
	)
	_strata_write_notices("${file}" "Strata Editor is built on the open-source components below it. Their licenses, and that\nof Strata, ask for their notices to be passed on with the editor: here they are, each\ncomponent with its license." ${_components})
endfunction()

# _strata_write_notices(<file> <introduction> <component>...)
function(_strata_write_notices file introduction)
	set(_rule "================================================================================")
	set(_text "Third-party notices\n\n${introduction}\n")
	foreach(_component IN LISTS ARGN)
		string(REPLACE "|" ";" _fields "${_component}")
		list(LENGTH _fields _field_count)
		list(GET _fields 0 _name)
		list(GET _fields 1 _version)
		list(GET _fields 2 _website)
		list(GET _fields 3 _license)
		list(GET _fields 4 _license_file)

		if(NOT EXISTS "${_license_file}")
			message(FATAL_ERROR "The license of ${_name} is missing: '${_license_file}' does not exist.")
		endif()
		file(READ "${_license_file}" _license_text)
		string(REPLACE "\r\n" "\n" _license_text "${_license_text}")

		if(_field_count GREATER 5)
			list(GET _fields 5 _start)
			string(FIND "${_license_text}" "${_start}" _start_index)
			if(_start_index EQUAL -1)
				message(FATAL_ERROR "The license of ${_name} cannot be found: '${_license_file}' does not hold '${_start}'.")
			endif()
			string(SUBSTRING "${_license_text}" ${_start_index} -1 _license_text)

			if(_field_count GREATER 6)
				list(GET _fields 6 _end)
				string(FIND "${_license_text}" "${_end}" _end_index)
				if(_end_index EQUAL -1)
					message(FATAL_ERROR "The license of ${_name} cannot be found: '${_license_file}' does not hold '${_end}' after '${_start}'.")
				endif()
				string(SUBSTRING "${_license_text}" 0 ${_end_index} _license_text)
			endif()
		endif()

		# Directives of reStructuredText are markup, not part of what a license says.
		string(REGEX REPLACE "\n\\.\\. [^\n]*" "" _license_text "${_license_text}")
		string(STRIP "${_license_text}" _license_text)

		string(APPEND _text "\n${_rule}\n${_name}\nVersion: ${_version}\nWebsite: ${_website}\nLicense: ${_license}\n${_rule}\n\n${_license_text}\n")
	endforeach()

	# Written only when it changes, so that what is copied from it is not copied again.
	# file(WRITE) writes text, with CRLF line endings on Windows, which the comparison does
	# not count.
	set(_existing "")
	if(EXISTS "${file}")
		file(READ "${file}" _existing)
		string(REPLACE "\r\n" "\n" _existing "${_existing}")
	endif()
	if(NOT _existing STREQUAL _text)
		file(WRITE "${file}" "${_text}")
	endif()
endfunction()

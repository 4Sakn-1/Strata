# Third-party dependencies.
#
# Every dependency is fetched as a source archive pinned to an exact commit and verified with a
# SHA-256 hash, so a build is reproducible and never depends on software installed on the machine.
# To upgrade a dependency change its URL (commit) and hash together, then run the full test suite.

include(FetchContent)

# Honour normal variables for option() calls in dependencies that predate CMake 3.13.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

# strata_fetch(<name> <url> <sha256> [NO_BUILD])
#
# Declares and populates a dependency. NO_BUILD only downloads the sources; the caller is
# responsible for creating targets (used for libraries without a suitable CMake project).
function(strata_fetch name url hash)
	cmake_parse_arguments(PARSE_ARGV 3 ARG "NO_BUILD" "" "")

	set(_extra_args)
	if(ARG_NO_BUILD)
		# Point add_subdirectory() at a directory without a CMakeLists.txt so nothing is configured.
		list(APPEND _extra_args SOURCE_SUBDIR "_strata_no_build")
	endif()

	FetchContent_Declare(${name}
		URL "${url}"
		URL_HASH "SHA256=${hash}"
		DOWNLOAD_EXTRACT_TIMESTAMP FALSE
		SYSTEM
		EXCLUDE_FROM_ALL
		${_extra_args}
	)
	FetchContent_MakeAvailable(${name})

	# FetchContent sets <name>_SOURCE_DIR in this function's scope; hand it on to the caller.
	set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
	set(${name}_BINARY_DIR "${${name}_BINARY_DIR}" PARENT_SCOPE)
endfunction()

# Puts the targets created by a dependency into a "Dependencies" IDE folder.
function(strata_dependency_folder)
	foreach(_target IN LISTS ARGN)
		if(TARGET ${_target})
			get_target_property(_aliased ${_target} ALIASED_TARGET)
			if(NOT _aliased)
				get_target_property(_type ${_target} TYPE)
				if(NOT _type STREQUAL "INTERFACE_LIBRARY")
					set_target_properties(${_target} PROPERTIES FOLDER "Dependencies")
				endif()
			endif()
		endif()
	endforeach()
endfunction()

# ---------------------------------------------------------------------------------------------
# GLFW 3.5.1 - windowing and input
# ---------------------------------------------------------------------------------------------
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
strata_fetch(glfw
	"https://github.com/glfw/glfw/archive/d9d6f0f1f967807ffade6598ea9a631ebaf37a56.tar.gz"
	"96722514789b1aa1ad9c4debd874450156ea457aea691e546ffaf5b53892d5a3"
)

# ---------------------------------------------------------------------------------------------
# glm 1.0.3 - math (header only)
# ---------------------------------------------------------------------------------------------
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
strata_fetch(glm
	"https://github.com/g-truc/glm/archive/8d1fd52e5ab5590e2c81768ace50c72bae28f2ed.tar.gz"
	"36eefbae41503e6822e8d9e1b4cc85c6a6621f17676f6258aaf0a64c2de0a09c"
)

# ---------------------------------------------------------------------------------------------
# Vulkan-Headers 1.4.352 - the version nvrhi is developed against
# ---------------------------------------------------------------------------------------------
set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
strata_fetch(vulkan_headers
	"https://github.com/KhronosGroup/Vulkan-Headers/archive/015e25c3c91b70eb1a754d36fb14c4ba6ad9b0b9.tar.gz"
	"666700236101d288dea8bb080c6f8039467cb1d29ea1e1aae6f93a819f4f9029"
)

# ---------------------------------------------------------------------------------------------
# nvrhi (commit 648f745, 2026-11) - rendering hardware interface, Vulkan backend only
# ---------------------------------------------------------------------------------------------
set(NVRHI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(NVRHI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_VALIDATION ON CACHE BOOL "" FORCE)
set(NVRHI_WITH_VULKAN ON CACHE BOOL "" FORCE)
set(NVRHI_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_NVAPI OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_RTXMU OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_AFTERMATH OFF CACHE BOOL "" FORCE)
set(NVRHI_FETCH_VULKAN_HEADERS OFF CACHE BOOL "" FORCE)
strata_fetch(nvrhi
	"https://github.com/NVIDIA-RTX/nvrhi/archive/648f745142a929a1a61c91799a3be1f6969bbcf8.tar.gz"
	"acde87c5a72199eae1335df8c2e421c3ca59cebbf240dd86282274d0e758a9ce"
)
# The Vulkan backend uses the common code of nvrhi without saying so. Linkers that read
# libraries once, in the order given, as that of GNU does, need to have it after the backend.
target_link_libraries(nvrhi_vk PUBLIC nvrhi)

# ---------------------------------------------------------------------------------------------
# Box2D 3.2.0 - 2D physics
# ---------------------------------------------------------------------------------------------
set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
set(BOX2D_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)
set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_PROFILE OFF CACHE BOOL "" FORCE)
# The checks of every internal structure after every change take most of the time of a Debug
# build; the asserts of Box2D stay on there.
set(BOX2D_VALIDATE OFF CACHE BOOL "" FORCE)
# Positions are floats everywhere in the engine.
set(BOX2D_DOUBLE_PRECISION OFF CACHE BOOL "" FORCE)
strata_fetch(box2d
	"https://github.com/erincatto/box2d/archive/178495ba35695aefe9c321e569d2277f06db3b90.tar.gz"
	"f226d0684c46d06ddbc947c2ab33758cb220eca6624549778250e94f845097c9"
)

# ---------------------------------------------------------------------------------------------
# spdlog 1.17.0 - logging
# ---------------------------------------------------------------------------------------------
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
if(WIN32)
	# Log file paths and console output are UTF-8 everywhere else; make Windows match.
	set(SPDLOG_WCHAR_FILENAMES ON CACHE BOOL "" FORCE)
	set(SPDLOG_WCHAR_CONSOLE ON CACHE BOOL "" FORCE)
endif()
strata_fetch(spdlog
	"https://github.com/gabime/spdlog/archive/79524ddd08a4ec981b7fea76afd08ee05f83755d.tar.gz"
	"c6dee844e35a54cc80e3ab76aae2310763e0b49c7397549dfa4d4657d9737138"
)

# ---------------------------------------------------------------------------------------------
# EnTT 4.0.0 - entity component system (header only)
# ---------------------------------------------------------------------------------------------
strata_fetch(entt
	"https://github.com/skypjack/entt/archive/85c6bba014049b5de8fad49d25424df2f1f6a8c1.tar.gz"
	"1160aaa50e9f28dc0e250079d6bc507e1566a9ee6db5f4f968a29d357ef17a00"
)

# ---------------------------------------------------------------------------------------------
# nlohmann/json 3.12.0 - scene, prefab and project serialization (header only)
# ---------------------------------------------------------------------------------------------
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
strata_fetch(nlohmann_json
	"https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz"
	"42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa"
)

# ---------------------------------------------------------------------------------------------
# pybind11 3.1.0 - C++/Python bindings (header only; Python itself comes from StrataPython.cmake)
# ---------------------------------------------------------------------------------------------
set(PYBIND11_NOPYTHON ON CACHE BOOL "" FORCE)
set(PYBIND11_INSTALL OFF CACHE BOOL "" FORCE)
set(PYBIND11_TEST OFF CACHE BOOL "" FORCE)
strata_fetch(pybind11
	"https://github.com/pybind/pybind11/archive/97bf890db679505a14dfe547a5e77bb2bd05dc90.tar.gz"
	"6368877d3f241f283e010d858af27a6934ac45f7cbb5c68d2518b11bf64a113f"
)

# ---------------------------------------------------------------------------------------------
# miniaudio 0.11.26 - audio playback and decoding (compiled by Strata, see Strata/CMakeLists.txt)
# ---------------------------------------------------------------------------------------------
strata_fetch(miniaudio
	"https://github.com/mackron/miniaudio/archive/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6.tar.gz"
	"b142cefa199ec27cfe77c5da7514d4a82fdc208444dd0abef947efeada14b60d"
	NO_BUILD
)

# ---------------------------------------------------------------------------------------------
# stb (commit 6b5799b) - image loading/writing, font rasterisation, rectangle packing
# ---------------------------------------------------------------------------------------------
strata_fetch(stb
	"https://github.com/nothings/stb/archive/6b5799bae8a1fe3792691ef4b72ae26434c3e799.tar.gz"
	"87e9ecd2d2e0cb8fa35bf5a93ea6ca3999595ea4f0a4738ed1aac0a34cbd4da9"
	NO_BUILD
)

# ---------------------------------------------------------------------------------------------
# Dear ImGui 1.93.1, docking branch (commit 144727f) - the user interface of the editor
# ---------------------------------------------------------------------------------------------
strata_fetch(imgui
	"https://github.com/ocornut/imgui/archive/144727fad6ded3055d388dadc4072c9c25ee1891.tar.gz"
	"030bb83d923df2e51ab9ec0b899675ec677b7644caf93851f13994a0723b3ce5"
	NO_BUILD
)

# ---------------------------------------------------------------------------------------------
# libvterm 0.3.3 - the terminal emulation of the editor (compiled by Strata-Editor/CMakeLists.txt)
# ---------------------------------------------------------------------------------------------
strata_fetch(libvterm
	"https://www.leonerd.org.uk/code/libvterm/libvterm-0.3.3.tar.gz"
	"09156f43dd2128bd347cbeebe50d9a571d32c64e0cf18d211197946aff7226e0"
	NO_BUILD
)

# ---------------------------------------------------------------------------------------------
# DejaVu fonts 2.37 and Noto Sans Symbols 2 2.008 - the text of the terminal of the editor
# ---------------------------------------------------------------------------------------------
strata_fetch(dejavu_fonts
	"https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2"
	"fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7"
	NO_BUILD
)
strata_fetch(noto_symbols
	"https://github.com/notofonts/symbols/releases/download/NotoSansSymbols2-v2.008/NotoSansSymbols2-v2.008.zip"
	"346c930bbe8eb946701a05c54e9c11a2094dee1d93c387bf1771c0a3e335688f"
	NO_BUILD
)

# ---------------------------------------------------------------------------------------------
# glslang 16.7.0 - build-time GLSL to SPIR-V compiler (host tool only, never linked)
# ---------------------------------------------------------------------------------------------
# glslang generates a header with Python at build time; use the hermetic interpreter for that
# instead of whatever Python is installed on the machine.
set(Python3_EXECUTABLE "${STRATA_PYTHON_EXECUTABLE}" CACHE FILEPATH "Python interpreter used by dependency build scripts" FORCE)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_JS OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
strata_fetch(glslang
	"https://github.com/KhronosGroup/glslang/archive/d1af4663be4afac702c852479b233a93272165b9.tar.gz"
	"74806a9792383a064bff66be49fa205aaef241a13b4fb517ccb3a41b0a089413"
)

# ---------------------------------------------------------------------------------------------
# Catch2 3.16.1 - unit test framework
# ---------------------------------------------------------------------------------------------
if(STRATA_BUILD_TESTS)
	set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
	set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
	# Crashes of tests are reported by the crash handler of the engine, with a stack trace and
	# the name of the test. Catch2 would report them first, which is not safe while the main
	# thread reports too: a crash on another thread then fails an assert of Catch2, which ends
	# the process before anything says where it crashed.
	set(CATCH_CONFIG_NO_WINDOWS_SEH ON CACHE BOOL "" FORCE)
	set(CATCH_CONFIG_NO_POSIX_SIGNALS ON CACHE BOOL "" FORCE)
	strata_fetch(catch2
		"https://github.com/catchorg/Catch2/archive/08092139210881f01a34e60c5f2fd6afa0ea4024.tar.gz"
		"c66daf9f31712f673ebdffb074c90b5d7e61ea50adc6a1d2db95e798af027940"
	)
	list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endif()

strata_dependency_folder(
	glfw box2d spdlog nvrhi nvrhi_vk Catch2 Catch2WithMain
	glslang glslang-standalone SPIRV GenericCodeGen MachineIndependent OSDependent
	glslang-default-resource-limits
)

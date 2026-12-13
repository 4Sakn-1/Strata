# Strata - the core engine static library.

file(GLOB_RECURSE STRATA_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

# Only compile the platform layer of the target operating system.
if(NOT WIN32)
	list(FILTER STRATA_SOURCES EXCLUDE REGEX "/src/Platform/Windows/")
endif()
if(NOT APPLE)
	list(FILTER STRATA_SOURCES EXCLUDE REGEX "/src/Platform/MacOS/")
endif()
if(NOT (UNIX AND NOT APPLE))
	list(FILTER STRATA_SOURCES EXCLUDE REGEX "/src/Platform/Linux/")
endif()

add_library(Strata STATIC ${STRATA_SOURCES})
add_library(Strata::Strata ALIAS Strata)

strata_configure_target(Strata)
strata_source_group(Strata "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_include_directories(Strata PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_precompile_headers(Strata PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/stpch.h")

target_compile_definitions(Strata
	PUBLIC
		$<$<CONFIG:Debug>:ST_DEBUG>
		$<$<CONFIG:Release>:ST_RELEASE>
		$<$<CONFIG:Dist>:ST_DIST>
		STRATA_VERSION="${PROJECT_VERSION}"
		GLM_FORCE_DEPTH_ZERO_TO_ONE
		GLM_ENABLE_EXPERIMENTAL
		$<$<BOOL:${STRATA_ENABLE_PROFILING}>:ST_PROFILE=1>
	PRIVATE
		GLFW_INCLUDE_NONE
		STRATA_PYTHON_VERSION_SHORT="${STRATA_PYTHON_VERSION_SHORT}"
		STRATA_PYTHON_VERSION_NODOT="${STRATA_PYTHON_VERSION_NODOT}"
)

# ---------------------------------------------------------------------------------------------
# Third-party implementation units (single-header libraries) are compiled in their own
# library so they are built once, without Strata's warning level or precompiled header.
# ---------------------------------------------------------------------------------------------

add_library(StrataVendor STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/vendor/stb/stb_impl.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/vendor/miniaudio/miniaudio_impl.c"
)
target_include_directories(StrataVendor SYSTEM PUBLIC
	"${stb_SOURCE_DIR}"
	"${miniaudio_SOURCE_DIR}"
)
# Sound files reach miniaudio through the asset sources of the engine, and nothing is ever
# encoded: its resource manager, which loads files on a thread of its own, and its encoders
# are left out. The definitions change miniaudio's structures, so every file that includes
# it sees them.
target_compile_definitions(StrataVendor PUBLIC MA_NO_RESOURCE_MANAGER MA_NO_ENCODING)
set_target_properties(StrataVendor PROPERTIES FOLDER "Dependencies")
if(MSVC)
	target_compile_options(StrataVendor PRIVATE /W0)
else()
	target_compile_options(StrataVendor PRIVATE -w)
endif()
if(APPLE)
	target_link_libraries(StrataVendor PUBLIC
		"-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox"
	)
elseif(UNIX)
	find_package(Threads REQUIRED)
	target_link_libraries(StrataVendor PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

# ---------------------------------------------------------------------------------------------
# Dear ImGui, the user interface of the editor (see Strata/ImGui). Games make no use of it, so
# none of it is linked into the runtime.
# ---------------------------------------------------------------------------------------------

add_library(StrataImGui STATIC
	"${imgui_SOURCE_DIR}/imgui.cpp"
	"${imgui_SOURCE_DIR}/imgui_draw.cpp"
	"${imgui_SOURCE_DIR}/imgui_tables.cpp"
	"${imgui_SOURCE_DIR}/imgui_widgets.cpp"
	"${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui/imgui_config.cpp"
)
# imgui_stdlib lets text fields edit std::string.
target_include_directories(StrataImGui SYSTEM PUBLIC
	"${imgui_SOURCE_DIR}"
	"${imgui_SOURCE_DIR}/misc/cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui"
)
target_link_libraries(StrataImGui PUBLIC glm::glm-header-only)
# Text is UTF-8 with every character of Unicode. ImGui gets the clipboard of the window from
# the engine and nothing else of the system: no shell to open links with, no input methods of
# Windows. imgui_config.h reports failed checks of ImGui to the engine. The definitions change
# ImGui's types, so every file that includes it sees them.
target_compile_definitions(StrataImGui PUBLIC
	IMGUI_USER_CONFIG="imgui_config.h"
	IMGUI_DISABLE_OBSOLETE_FUNCTIONS
	IMGUI_USE_WCHAR32
	IMGUI_DISABLE_WIN32_FUNCTIONS
	IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
)
set_target_properties(StrataImGui PROPERTIES FOLDER "Dependencies")
if(MSVC)
	target_compile_options(StrataImGui PRIVATE /W0)
else()
	target_compile_options(StrataImGui PRIVATE -w)
endif()

# ---------------------------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------------------------

target_link_libraries(Strata
	PUBLIC
		glm::glm-header-only
		spdlog::spdlog
		EnTT::EnTT
		nvrhi
		StrataImGui
	PRIVATE
		glfw
		nvrhi_vk
		Vulkan::Headers
		box2d::box2d
		nlohmann_json::nlohmann_json
		pybind11::headers
		Strata::Python
		StrataVendor
)

if(WIN32)
	# Stack traces in crash reports (Debug/CrashHandler.cpp), the directories of the user
	# (Core/FileSystem.cpp) and the command line in UTF-16 (Core/CommandLine.cpp).
	target_link_libraries(Strata PRIVATE dbghelp shell32 ole32)
endif()

# ---------------------------------------------------------------------------------------------
# Shaders and built-in resources
# ---------------------------------------------------------------------------------------------

file(GLOB STRATA_SHADER_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/Resources/Shaders/*.vert"
	"${CMAKE_CURRENT_SOURCE_DIR}/Resources/Shaders/*.frag"
)
strata_compile_shaders(STRATA_SHADER_BINARIES
	SOURCES ${STRATA_SHADER_SOURCES}
	INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Shaders"
)

set(STRATA_EMBEDDED_RESOURCES)
foreach(_shader IN LISTS STRATA_SHADER_BINARIES)
	get_filename_component(_name "${_shader}" NAME)
	list(APPEND STRATA_EMBEDDED_RESOURCES "Shaders/${_name}" "${_shader}")
endforeach()
list(APPEND STRATA_EMBEDDED_RESOURCES
	"Fonts/Roboto-Medium.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Fonts/Roboto-Medium.ttf"
	"Scripting/strata.py" "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Scripting/strata.py"
	"Scripting/strata.pyi" "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Scripting/strata.pyi"
)
strata_embed_resources(Strata ${STRATA_EMBEDDED_RESOURCES})

# Strata-Runtime - the executable that exported games are made of.
#
# StrataRuntime is built into a directory of its own, "Runtime" next to the other executables,
# together with everything it needs to run: the Python runtime, the runtime libraries of the
# compiler where a game cannot expect to find them, and the third-party notices. That
# directory is what GameExporter copies into every exported game.

include(StrataNotices)

file(GLOB_RECURSE STRATA_RUNTIME_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_executable(StrataRuntime ${STRATA_RUNTIME_SOURCES})

strata_configure_executable(StrataRuntime)
strata_source_group(StrataRuntime "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(StrataRuntime PRIVATE Strata::Strata)

set_target_properties(StrataRuntime PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/Runtime"
	# Debug information stays with the build, where crash reports of the runtime find it.
	PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
)

if(MSVC)
	# Incremental linking would leave its database next to the executable. Dist builds are
	# programs of the desktop, which open no console window; main() stays their entry point.
	target_link_options(StrataRuntime PRIVATE
		$<$<CONFIG:Debug>:/INCREMENTAL:NO>
		$<$<CONFIG:Dist>:/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup>
	)
elseif(APPLE)
	# The Python library is found next to the executable, wherever the game is.
	set_target_properties(StrataRuntime PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@executable_path")
else()
	set_target_properties(StrataRuntime PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
endif()

strata_deploy_python(StrataRuntime)

if(MSVC)
	# The runtime libraries of Visual Studio come along, app-local as Microsoft allows for
	# them, so that games start where they have not been installed. They come after the
	# Python runtime and take the place of the older copies it brings. Debug builds use the
	# debug libraries, which only machines with Visual Studio have: they are not passed on.
	set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP ON)
	set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
	include(InstallRequiredSystemLibraries)
	if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
		message(FATAL_ERROR "The redistributable runtime libraries of Visual Studio cannot be found.")
	endif()

	add_custom_command(TARGET StrataRuntime POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} "$<TARGET_FILE_DIR:StrataRuntime>"
		COMMENT "Deploying the runtime libraries of Visual Studio for StrataRuntime"
		VERBATIM
	)
endif()

set(STRATA_GAME_NOTICES "${CMAKE_BINARY_DIR}/notices/THIRD_PARTY_NOTICES.txt")
strata_write_game_notices("${STRATA_GAME_NOTICES}")
add_custom_command(TARGET StrataRuntime POST_BUILD
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${STRATA_GAME_NOTICES}" "$<TARGET_FILE_DIR:StrataRuntime>"
	COMMENT "Deploying the third-party notices for StrataRuntime"
	VERBATIM
)

cmake_minimum_required(VERSION 3.28)

project(Strata
	VERSION 0.1.0
	DESCRIPTION "Strata - a production-grade 2D game engine"
	LANGUAGES C CXX
)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# ---------------------------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------------------------

option(STRATA_BUILD_RUNTIME "Build StrataRuntime, the executable that exported games are made of" ON)
option(STRATA_BUILD_EDITOR "Build the Strata Editor, which games are made with" ON)
option(STRATA_BUILD_TESTS "Build the Strata unit and integration tests" ON)
option(STRATA_ENABLE_PROFILING "Compile in the instrumentation profiler (ST_PROFILE_* macros)" OFF)
if(MSVC)
	set(STRATA_WARNINGS_AS_ERRORS_DEFAULT ON)
else()
	set(STRATA_WARNINGS_AS_ERRORS_DEFAULT OFF)
endif()
option(STRATA_WARNINGS_AS_ERRORS "Treat compiler warnings in Strata code as errors" ${STRATA_WARNINGS_AS_ERRORS_DEFAULT})

# ---------------------------------------------------------------------------------------------
# Build configurations: Debug, Release and Dist (see cmake/StrataConfigurations.cmake)
# ---------------------------------------------------------------------------------------------

include(StrataConfigurations)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Every binary of a configuration lands in one directory, so executables find the shared
# Python runtime and each other.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")

# ---------------------------------------------------------------------------------------------
# Dependencies and helper modules
# ---------------------------------------------------------------------------------------------

include(StrataCompilerOptions)
include(StrataPython)       # before the dependencies: some of their build scripts need a Python
include(StrataDependencies)
include(StrataResources)
include(StrataDocs)

# ---------------------------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------------------------

add_subdirectory(Strata)

if(STRATA_BUILD_RUNTIME)
	add_subdirectory(Strata-Runtime)
endif()
if(STRATA_BUILD_EDITOR)
	add_subdirectory(Strata-Editor)
endif()

if(STRATA_BUILD_TESTS)
	if(NOT STRATA_BUILD_RUNTIME)
		message(FATAL_ERROR "The tests export games and play them: STRATA_BUILD_TESTS needs STRATA_BUILD_RUNTIME.")
	endif()
	if(NOT STRATA_BUILD_EDITOR)
		message(FATAL_ERROR "The tests test the editor as well: STRATA_BUILD_TESTS needs STRATA_BUILD_EDITOR.")
	endif()
	enable_testing()
	add_subdirectory(Strata-Tests)
endif()

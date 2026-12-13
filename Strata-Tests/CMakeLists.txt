# Strata-Tests - unit and integration tests for the engine.

file(GLOB_RECURSE STRATA_TEST_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_executable(StrataTests ${STRATA_TEST_SOURCES})

strata_configure_executable(StrataTests)
strata_source_group(StrataTests "${CMAKE_CURRENT_SOURCE_DIR}/src")
strata_deploy_python(StrataTests)

# Tests export games, which are made of the runtime, and play them, and they run the editor.
add_dependencies(StrataTests StrataRuntime StrataEditor)

target_include_directories(StrataTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(StrataTests PRIVATE
	STRATA_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Data"
	STRATA_TEST_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Project"
	STRATA_TEST_OUTPUT_DIR="${CMAKE_BINARY_DIR}/test-output"
	STRATA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
	# The interpreter that runs the development tools of scripts/ in tests.
	STRATA_PYTHON_EXECUTABLE="${STRATA_PYTHON_EXECUTABLE}"
	# Sounds in the public domain that come with miniaudio: real files of the formats that
	# tests cannot make themselves.
	STRATA_AUDIO_SAMPLE_DIR="${miniaudio_SOURCE_DIR}/data"
)

target_link_libraries(StrataTests PRIVATE
	Strata::Strata
	Strata::Editor
	Catch2::Catch2
	nlohmann_json::nlohmann_json
)

# The mechanical rules of the code style are checked like any other test, by a Python that
# writes nothing of its own next to the modules that it imports.
add_test(NAME CodeStyle
	COMMAND "${STRATA_PYTHON_EXECUTABLE}" -I -B "${CMAKE_SOURCE_DIR}/scripts/check_style.py"
)

# So are the presets: CMake lists them when it can use the file, and the test looks for one
# of every kind for every configuration.
add_test(NAME Presets
	COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_SOURCE_DIR}" --list-presets=all
)
set_tests_properties(Presets PROPERTIES
	PASS_REGULAR_EXPRESSION "configure presets:.*\"debug\".*\"release\".*\"dist\".*build presets:.*\"debug\".*\"release\".*\"dist\".*test presets:.*\"debug\".*\"release\".*\"dist\""
)

# And the reference, where there is Doxygen to make it (see cmake/StrataDocs.cmake): a comment
# that Doxygen cannot use fails the test, which makes the reference below the output of the
# tests. Its configuration stays in the build tree, so that the output can be deleted, and
# the directory that the reference goes into is made before it runs.
if(TARGET docs)
	set(STRATA_DOCS_DIR "${CMAKE_BINARY_DIR}/test-output/Reference")
	set(STRATA_DOCS_CONFIGURATION "${CMAKE_CURRENT_BINARY_DIR}/Reference")
	configure_file("${CMAKE_SOURCE_DIR}/cmake/Doxyfile.in" "${STRATA_DOCS_CONFIGURATION}/Doxyfile" @ONLY)
	add_test(NAME ReferenceDirectory
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${STRATA_DOCS_DIR}"
	)
	add_test(NAME Reference
		COMMAND "${DOXYGEN_EXECUTABLE}" "${STRATA_DOCS_CONFIGURATION}/Doxyfile"
		WORKING_DIRECTORY "${STRATA_DOCS_CONFIGURATION}"
	)
	set_tests_properties(ReferenceDirectory PROPERTIES FIXTURES_SETUP Reference)
	set_tests_properties(Reference PROPERTIES FIXTURES_REQUIRED Reference)
endif()

# Tests are discovered when ctest runs, after the Python runtime has been deployed next to
# the executable (it cannot start without the Python shared library).
include(Catch)
catch_discover_tests(StrataTests
	DISCOVERY_MODE PRE_TEST
	WORKING_DIRECTORY "$<TARGET_FILE_DIR:StrataTests>"
	PROPERTIES TIMEOUT 300
)

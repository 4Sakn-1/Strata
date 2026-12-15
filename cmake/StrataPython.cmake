# Hermetic CPython for the scripting engine.
#
# Strata embeds CPython. Rather than depending on whichever Python happens to be installed on the
# build machine, a pinned, relocatable distribution from the python-build-standalone project is
# downloaded and verified. The same distribution provides:
#
#   * the headers and import library the engine links against (target Strata::Python),
#   * the runtime (shared library + standard library) deployed next to every executable,
#   * the interpreter used by build-time and test tooling (STRATA_PYTHON_EXECUTABLE).

include(FetchContent)

set(STRATA_PYTHON_VERSION "3.14.10")
set(STRATA_PYTHON_VERSION_SHORT "3.14")
set(STRATA_PYTHON_VERSION_NODOT "314")
set(STRATA_PYTHON_RELEASE "20261201")

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
	if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
		message(FATAL_ERROR "Strata only supports 64-bit Windows.")
	endif()
	set(_strata_python_triple "x86_64-pc-windows-msvc")
	set(_strata_python_hash "f47ace812a8d49a9a81e833e1b53c7115bc64d9202c71ac8a72fb20e49a68517")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
		set(_strata_python_triple "aarch64-unknown-linux-gnu")
		set(_strata_python_hash "f413a2ffa1d4eedac2e2a8bff20a9940fc1a7f8e7710a9519fee6268180de8ec")
	else()
		set(_strata_python_triple "x86_64-unknown-linux-gnu")
		set(_strata_python_hash "aba74de36483922c75f15c424def465a0024885e5b01bf53cb56e465329af83c")
	endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
	if(CMAKE_OSX_ARCHITECTURES)
		set(_strata_python_arch "${CMAKE_OSX_ARCHITECTURES}")
	else()
		set(_strata_python_arch "${CMAKE_SYSTEM_PROCESSOR}")
	endif()
	if(_strata_python_arch MATCHES "^(aarch64|arm64)$")
		set(_strata_python_triple "aarch64-apple-darwin")
		set(_strata_python_hash "ade4bddbbe48904b26c1ac6fd2f54e68e6a33c90ff8dc3f2d45e441a8a950937")
	else()
		set(_strata_python_triple "x86_64-apple-darwin")
		set(_strata_python_hash "a64526ad7a225fc47b48b299f537f9abccbc615709c6fa4eb0c4d97d4543af03")
	endif()
else()
	message(FATAL_ERROR "Strata does not provide a Python runtime for ${CMAKE_SYSTEM_NAME}.")
endif()

FetchContent_Declare(strata_python
	URL "https://github.com/astral-sh/python-build-standalone/releases/download/${STRATA_PYTHON_RELEASE}/cpython-${STRATA_PYTHON_VERSION}%2B${STRATA_PYTHON_RELEASE}-${_strata_python_triple}-install_only.tar.gz"
	URL_HASH "SHA256=${_strata_python_hash}"
	DOWNLOAD_EXTRACT_TIMESTAMP FALSE
	SOURCE_SUBDIR "_strata_no_build"
)
FetchContent_MakeAvailable(strata_python)

set(STRATA_PYTHON_ROOT "${strata_python_SOURCE_DIR}")

# The licenses of the software that CPython incorporates, such as OpenSSL, expat, libffi and
# zlib, are listed in its documentation and not in the license file of the distribution.
# Games pass them on with their notices (see StrataNotices.cmake).
set(STRATA_PYTHON_LICENSES "${CMAKE_BINARY_DIR}/_deps/strata_python_licenses/license.rst")
set(_strata_python_licenses_hash "8a7329b25131f64b2bea284155f0824876b1af9f4a2f970e6335751d97dfa6dd")
set(_strata_python_licenses_hash_found "")
if(EXISTS "${STRATA_PYTHON_LICENSES}")
	file(SHA256 "${STRATA_PYTHON_LICENSES}" _strata_python_licenses_hash_found)
endif()
if(NOT _strata_python_licenses_hash_found STREQUAL _strata_python_licenses_hash)
	file(DOWNLOAD
		"https://raw.githubusercontent.com/python/cpython/v${STRATA_PYTHON_VERSION}/Doc/license.rst"
		"${STRATA_PYTHON_LICENSES}"
		EXPECTED_HASH "SHA256=${_strata_python_licenses_hash}"
		TLS_VERIFY ON
		STATUS _strata_python_licenses_status
	)
	list(GET _strata_python_licenses_status 0 _strata_python_licenses_code)
	if(NOT _strata_python_licenses_code EQUAL 0)
		list(GET _strata_python_licenses_status 1 _strata_python_licenses_message)
		message(FATAL_ERROR "The licenses of the software in CPython could not be downloaded: ${_strata_python_licenses_message}")
	endif()
endif()

add_library(StrataPython SHARED IMPORTED GLOBAL)
add_library(Strata::Python ALIAS StrataPython)

if(WIN32)
	set(STRATA_PYTHON_EXECUTABLE "${STRATA_PYTHON_ROOT}/python.exe")
	set(STRATA_PYTHON_INCLUDE_DIR "${STRATA_PYTHON_ROOT}/include")
	set(STRATA_PYTHON_LIBRARY "${STRATA_PYTHON_ROOT}/python${STRATA_PYTHON_VERSION_NODOT}.dll")
	set_target_properties(StrataPython PROPERTIES
		IMPORTED_LOCATION "${STRATA_PYTHON_LIBRARY}"
		IMPORTED_IMPLIB "${STRATA_PYTHON_ROOT}/libs/python${STRATA_PYTHON_VERSION_NODOT}.lib"
	)
else()
	set(STRATA_PYTHON_EXECUTABLE "${STRATA_PYTHON_ROOT}/bin/python3")
	set(STRATA_PYTHON_INCLUDE_DIR "${STRATA_PYTHON_ROOT}/include/python${STRATA_PYTHON_VERSION_SHORT}")
	if(APPLE)
		set(STRATA_PYTHON_LIBRARY "${STRATA_PYTHON_ROOT}/lib/libpython${STRATA_PYTHON_VERSION_SHORT}.dylib")
	else()
		set(STRATA_PYTHON_LIBRARY "${STRATA_PYTHON_ROOT}/lib/libpython${STRATA_PYTHON_VERSION_SHORT}.so.1.0")
		set_target_properties(StrataPython PROPERTIES
			IMPORTED_SONAME "libpython${STRATA_PYTHON_VERSION_SHORT}.so.1.0"
		)
	endif()
	set_target_properties(StrataPython PROPERTIES IMPORTED_LOCATION "${STRATA_PYTHON_LIBRARY}")
endif()

foreach(_strata_python_file "${STRATA_PYTHON_EXECUTABLE}" "${STRATA_PYTHON_LIBRARY}" "${STRATA_PYTHON_INCLUDE_DIR}/Python.h")
	if(NOT EXISTS "${_strata_python_file}")
		message(FATAL_ERROR "The Python distribution is incomplete: '${_strata_python_file}' is missing.")
	endif()
endforeach()

target_include_directories(StrataPython SYSTEM INTERFACE "${STRATA_PYTHON_INCLUDE_DIR}")

# The runtime shipped next to executables: <bin>/python/ mirrors the layout CPython expects for
# its "home" directory. Tests, GUI toolkits and packaging tools are left out.
set(STRATA_PYTHON_RUNTIME_DIR "${CMAKE_BINARY_DIR}/python-runtime")
set(_strata_python_stamp "${STRATA_PYTHON_RUNTIME_DIR}/.strata-python-${STRATA_PYTHON_VERSION}-${STRATA_PYTHON_RELEASE}")

add_custom_command(
	OUTPUT "${_strata_python_stamp}"
	COMMAND "${CMAKE_COMMAND}"
		"-DSTRATA_PYTHON_ROOT=${STRATA_PYTHON_ROOT}"
		"-DSTRATA_PYTHON_LIBRARY=${STRATA_PYTHON_LIBRARY}"
		"-DSTRATA_PYTHON_RUNTIME_DIR=${STRATA_PYTHON_RUNTIME_DIR}"
		"-DSTRATA_PYTHON_VERSION_SHORT=${STRATA_PYTHON_VERSION_SHORT}"
		"-DSTRATA_PYTHON_STAMP=${_strata_python_stamp}"
		-P "${CMAKE_CURRENT_LIST_DIR}/StrataPythonRuntime.cmake"
	DEPENDS "${CMAKE_CURRENT_LIST_DIR}/StrataPythonRuntime.cmake"
	COMMENT "Preparing the embedded Python ${STRATA_PYTHON_VERSION} runtime"
	VERBATIM
)
add_custom_target(StrataPythonRuntime DEPENDS "${_strata_python_stamp}")
set_target_properties(StrataPythonRuntime PROPERTIES FOLDER "Tools")

# strata_deploy_python(<executable-target>)
#
# Copies the Python runtime next to an executable after it is built.
function(strata_deploy_python target)
	add_dependencies(${target} StrataPythonRuntime)
	add_custom_command(TARGET ${target} POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
			"${STRATA_PYTHON_RUNTIME_DIR}/root" "$<TARGET_FILE_DIR:${target}>"
		COMMENT "Deploying the Python runtime for ${target}"
		VERBATIM
	)
endfunction()

unset(_strata_python_triple)
unset(_strata_python_hash)
unset(_strata_python_licenses_hash)
unset(_strata_python_licenses_hash_found)
unset(_strata_python_licenses_status)
unset(_strata_python_licenses_code)
unset(_strata_python_licenses_message)
unset(_strata_python_arch)
unset(_strata_python_file)
unset(_strata_python_stamp)

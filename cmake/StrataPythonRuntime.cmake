# Script (cmake -P) that assembles the deployable Python runtime from the downloaded distribution.
#
# Inputs: STRATA_PYTHON_ROOT, STRATA_PYTHON_LIBRARY, STRATA_PYTHON_RUNTIME_DIR,
#         STRATA_PYTHON_VERSION_SHORT, STRATA_PYTHON_STAMP
#
# Output layout (mirrors the directory of an executable):
#
#   root/python314.dll, vcruntime140*.dll           Windows
#   root/libpython3.14.so.1.0 | .dylib              Linux | macOS
#   root/python/Lib, root/python/DLLs               Windows standard library + extension modules
#   root/python/lib/python3.14                      POSIX standard library + lib-dynload

foreach(_var STRATA_PYTHON_ROOT STRATA_PYTHON_LIBRARY STRATA_PYTHON_RUNTIME_DIR STRATA_PYTHON_VERSION_SHORT STRATA_PYTHON_STAMP)
	if(NOT DEFINED ${_var})
		message(FATAL_ERROR "${_var} must be defined")
	endif()
endforeach()

set(_root "${STRATA_PYTHON_RUNTIME_DIR}/root")
file(REMOVE_RECURSE "${STRATA_PYTHON_RUNTIME_DIR}")
file(MAKE_DIRECTORY "${_root}/python")

# Parts of the standard library that a game never needs: the CPython test suite, GUI toolkits,
# packaging tools and bytecode caches produced on the build machine.
#
# Where file systems ignore case (Windows and macOS), file(COPY) matches the expressions below
# against the paths in lower case, so they are written in lower case throughout.
set(_excluded_packages "test|idlelib|tkinter|turtledemo|ensurepip|venv|pydoc_data|__phello__")

if(CMAKE_HOST_WIN32)
	file(GLOB _dlls "${STRATA_PYTHON_ROOT}/python3*.dll" "${STRATA_PYTHON_ROOT}/vcruntime*.dll")
	file(COPY ${_dlls} DESTINATION "${_root}")

	file(COPY "${STRATA_PYTHON_ROOT}/Lib" DESTINATION "${_root}/python"
		PATTERN "__pycache__" EXCLUDE
		REGEX "/lib/(${_excluded_packages})$" EXCLUDE
		REGEX "/lib/site-packages/.+" EXCLUDE
		REGEX "/lib/turtle\\.py$" EXCLUDE
	)
	# Tcl and Tk go with tkinter, and so do the zlib and libtommath that only they use.
	file(COPY "${STRATA_PYTHON_ROOT}/DLLs" DESTINATION "${_root}/python"
		REGEX "/dlls/(_tkinter|_test[a-z_]*|_ctypes_test|xxlimited[a-z0-9_]*|tcl[0-9a-z]*|tk[0-9a-z]*|zlib1|libtommath)\\.(pyd|dll)$" EXCLUDE
		REGEX "\\.(lib|pdb|ico)$" EXCLUDE
	)
else()
	set(_lib_name "python${STRATA_PYTHON_VERSION_SHORT}")

	# Only the library that executables load, under the name they load it by. The distribution
	# also has links to it under other names, for linking, which copying the runtime next to an
	# executable would turn into copies of the whole library.
	get_filename_component(_library_name "${STRATA_PYTHON_LIBRARY}" NAME)
	file(COPY_FILE "${STRATA_PYTHON_LIBRARY}" "${_root}/${_library_name}")

	file(COPY "${STRATA_PYTHON_ROOT}/lib/${_lib_name}" DESTINATION "${_root}/python/lib"
		PATTERN "__pycache__" EXCLUDE
		REGEX "/${_lib_name}/(${_excluded_packages})$" EXCLUDE
		REGEX "/${_lib_name}/config-[^/]+$" EXCLUDE
		REGEX "/${_lib_name}/site-packages/.+" EXCLUDE
		REGEX "/${_lib_name}/turtle\\.py$" EXCLUDE
		# Games have no use for terminals, line editing or dbm databases either.
		REGEX "/lib-dynload/(_tkinter|_test[a-z_]*|_ctypes_test|xxlimited[a-z0-9_]*|_curses|_curses_panel|readline|_dbm|_gdbm)\\.[^/]+$" EXCLUDE
	)
endif()

file(WRITE "${STRATA_PYTHON_STAMP}" "Python runtime prepared from ${STRATA_PYTHON_ROOT}\n")

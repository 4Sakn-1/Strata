# The reference of Strata: what Doxygen makes of the comments in the headers of the engine and
# the editor, and of the stub of the module that scripts use.
#
#   cmake --build build --target docs
#
# writes it into build/docs/html. The build does not need Doxygen: without it there is no
# such target. A comment that Doxygen cannot use fails the target (see Doxyfile.in), and with
# it the test Reference of CTest, which makes the reference as the target does.

find_package(Doxygen QUIET)
if(NOT DOXYGEN_FOUND)
	message(STATUS "Doxygen was not found: the target 'docs', which writes the reference of Strata, is left out")
	return()
endif()

# The documents that the reference has besides the headers. Copies of the repository may leave
# out those other than the README, the first page, and Doxygen refuses inputs that are not
# there.
set(STRATA_DOCS_DOCUMENTS "")
foreach(document README.md AGENTS.md THIRD_PARTY_NOTICES.md docs)
	if(EXISTS "${CMAKE_SOURCE_DIR}/${document}")
		string(APPEND STRATA_DOCS_DOCUMENTS " \"${CMAKE_SOURCE_DIR}/${document}\"")
	endif()
endforeach()
string(STRIP "${STRATA_DOCS_DOCUMENTS}" STRATA_DOCS_DOCUMENTS)

set(STRATA_DOCS_DIR "${CMAKE_BINARY_DIR}/docs")
configure_file("${CMAKE_CURRENT_LIST_DIR}/Doxyfile.in" "${STRATA_DOCS_DIR}/Doxyfile" @ONLY)

add_custom_target(docs
	COMMAND "${DOXYGEN_EXECUTABLE}" "${STRATA_DOCS_DIR}/Doxyfile"
	WORKING_DIRECTORY "${STRATA_DOCS_DIR}"
	COMMENT "Writing the reference of Strata into ${STRATA_DOCS_DIR}/html"
	VERBATIM
)
set_target_properties(docs PROPERTIES FOLDER "Tools")

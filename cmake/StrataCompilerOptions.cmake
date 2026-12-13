# Compiler settings shared by Strata targets.

if(MSVC)
	# Applied to third-party code as well: build with all cores and treat sources as UTF-8.
	add_compile_options(/MP /utf-8)
endif()

# Applies warning levels and language settings to a first-party target.
# Third-party targets are deliberately left untouched.
function(strata_configure_target target)
	if(MSVC)
		target_compile_options(${target} PRIVATE
			/W4 /permissive- /Zc:preprocessor
			/wd4100 # unreferenced formal parameter (virtual functions with empty default bodies)
			/w44062 # enumerator in switch of enum is not handled
			/w44265 # class has virtual functions, but destructor is not virtual
			/w45038 # data member will be initialized after another data member
		)
		target_compile_definitions(${target} PRIVATE
			_CRT_SECURE_NO_WARNINGS
			NOMINMAX
			WIN32_LEAN_AND_MEAN
		)
		if(STRATA_WARNINGS_AS_ERRORS)
			target_compile_options(${target} PRIVATE /WX)
		endif()

		# Debug information in every configuration. It lives in .pdb files, which are not
		# shipped with exported games: they are what turns the addresses in a crash report
		# from the field back into function names and line numbers.
		set_target_properties(${target} PROPERTIES MSVC_DEBUG_INFORMATION_FORMAT "ProgramDatabase")
	else()
		target_compile_options(${target} PRIVATE
			-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual
			-Wno-unused-parameter
		)
		if(STRATA_WARNINGS_AS_ERRORS)
			target_compile_options(${target} PRIVATE -Werror)
		endif()
	endif()

	set_target_properties(${target} PROPERTIES
		CXX_STANDARD 20
		CXX_STANDARD_REQUIRED ON
		CXX_EXTENSIONS OFF
	)
endfunction()

# Applies the first-party settings to an executable target.
function(strata_configure_executable target)
	strata_configure_target(${target})
	if(MSVC)
		# /DEBUG writes the .pdb. It also turns off the removal of unused and duplicate code,
		# which optimized builds want back.
		target_link_options(${target} PRIVATE
			$<$<NOT:$<CONFIG:Debug>>:/DEBUG /OPT:REF /OPT:ICF /INCREMENTAL:NO>
		)
	endif()
	if(UNIX)
		# Export the executable's symbols so the stack traces in crash reports can name its
		# functions (backtrace_symbols only sees exported symbols).
		set_target_properties(${target} PROPERTIES ENABLE_EXPORTS ON)
	endif()
endfunction()

# Groups a target's sources in IDEs so the tree mirrors the directory layout.
function(strata_source_group target root)
	get_target_property(_sources ${target} SOURCES)
	source_group(TREE "${root}" FILES ${_sources})
endfunction()

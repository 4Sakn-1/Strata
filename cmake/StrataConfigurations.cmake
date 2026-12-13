# Strata build configurations.
#
#   Debug    - no optimisation, asserts enabled, GPU validation on by default.
#   Release  - optimised, asserts disabled. Used for day-to-day editor work.
#   Dist     - optimised, asserts disabled, trace logging filtered out. This is what exported
#              games ship with.
#
# Dist inherits every compiler and linker flag from Release; the behavioural differences are
# driven by the ST_DEBUG / ST_RELEASE / ST_DIST definitions set on the Strata target.

get_property(STRATA_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)

if(STRATA_IS_MULTI_CONFIG)
	set(CMAKE_CONFIGURATION_TYPES "Debug;Release;Dist" CACHE STRING "Available build configurations" FORCE)
else()
	if(NOT CMAKE_BUILD_TYPE)
		set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build configuration (Debug, Release or Dist)" FORCE)
	endif()
	set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "Dist")
	if(NOT CMAKE_BUILD_TYPE MATCHES "^(Debug|Release|Dist)$")
		message(FATAL_ERROR "Unsupported CMAKE_BUILD_TYPE '${CMAKE_BUILD_TYPE}'. Use Debug, Release or Dist.")
	endif()
endif()

foreach(_strata_lang C CXX)
	set(CMAKE_${_strata_lang}_FLAGS_DIST "${CMAKE_${_strata_lang}_FLAGS_RELEASE}"
		CACHE STRING "Flags used by the ${_strata_lang} compiler during Dist builds.")
endforeach()

foreach(_strata_kind EXE SHARED MODULE STATIC)
	set(CMAKE_${_strata_kind}_LINKER_FLAGS_DIST "${CMAKE_${_strata_kind}_LINKER_FLAGS_RELEASE}"
		CACHE STRING "Flags used by the linker for ${_strata_kind} targets during Dist builds.")
endforeach()

mark_as_advanced(
	CMAKE_C_FLAGS_DIST CMAKE_CXX_FLAGS_DIST
	CMAKE_EXE_LINKER_FLAGS_DIST CMAKE_SHARED_LINKER_FLAGS_DIST
	CMAKE_MODULE_LINKER_FLAGS_DIST CMAKE_STATIC_LINKER_FLAGS_DIST
)

# Imported targets know nothing about Dist. Use their configuration-less location when they have
# one (the empty list element) and their Release configuration otherwise.
set(CMAKE_MAP_IMPORTED_CONFIG_DIST "" "Release")

unset(_strata_lang)
unset(_strata_kind)

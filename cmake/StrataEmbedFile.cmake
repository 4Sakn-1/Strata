# Script (cmake -P) that converts a binary file into a C++ byte array.
#
# Inputs: INPUT (file to embed), OUTPUT (generated .cpp), SYMBOL (array name)

foreach(_var INPUT OUTPUT SYMBOL)
	if(NOT DEFINED ${_var})
		message(FATAL_ERROR "${_var} must be defined")
	endif()
endforeach()

if(NOT EXISTS "${INPUT}")
	message(FATAL_ERROR "Cannot embed '${INPUT}': file does not exist")
endif()

file(READ "${INPUT}" _hex HEX)
string(LENGTH "${_hex}" _hex_length)
math(EXPR _size "${_hex_length} / 2")

if(_size EQUAL 0)
	# Zero-length arrays are ill-formed; keep one byte and report a size of zero.
	set(_bytes "0x00,")
else()
	string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
	# Break the initializer into lines of 24 bytes so no compiler line-length limit is hit.
	string(REPEAT "0x[0-9a-f][0-9a-f]," 24 _line_pattern)
	string(REGEX REPLACE "(${_line_pattern})" "\\1\n\t" _bytes "${_bytes}")
endif()

file(WRITE "${OUTPUT}"
"// Generated from ${INPUT} - do not edit.
extern const unsigned char ${SYMBOL}[] = {
	${_bytes}
};
extern const unsigned long long ${SYMBOL}_Size = ${_size}ull;
")

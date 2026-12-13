# Strata-Editor - the editor that games are made with.
#
# The editor is a library, which the tests link as well, and StrataEditor, the executable that
# runs it. It draws its user interface with Dear ImGui and is never part of a game.

file(GLOB_RECURSE STRATA_EDITOR_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Editor/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Editor/*.cpp"
)

# libvterm, which interprets what programs write to the terminal of the editor (see
# Editor/Terminal/TerminalScreen.h). Only TerminalScreen.cpp includes it.
add_library(StrataVTerm STATIC
	"${libvterm_SOURCE_DIR}/src/encoding.c"
	"${libvterm_SOURCE_DIR}/src/keyboard.c"
	"${libvterm_SOURCE_DIR}/src/mouse.c"
	"${libvterm_SOURCE_DIR}/src/parser.c"
	"${libvterm_SOURCE_DIR}/src/pen.c"
	"${libvterm_SOURCE_DIR}/src/screen.c"
	"${libvterm_SOURCE_DIR}/src/state.c"
	"${libvterm_SOURCE_DIR}/src/unicode.c"
	"${libvterm_SOURCE_DIR}/src/vterm.c"
)
target_include_directories(StrataVTerm SYSTEM PUBLIC "${libvterm_SOURCE_DIR}/include")
set_target_properties(StrataVTerm PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON FOLDER "Dependencies")
if(MSVC)
	target_compile_options(StrataVTerm PRIVATE /W0)
else()
	target_compile_options(StrataVTerm PRIVATE -w)
endif()

add_library(StrataEditorLibrary STATIC ${STRATA_EDITOR_SOURCES})
add_library(Strata::Editor ALIAS StrataEditorLibrary)

strata_configure_target(StrataEditorLibrary)
strata_source_group(StrataEditorLibrary "${CMAKE_CURRENT_SOURCE_DIR}/src")
# The fonts of the terminal, which no game needs.
strata_embed_resources(StrataEditorLibrary TABLE GetEditorResourceTable
	"Fonts/DejaVuSansMono.ttf" "${dejavu_fonts_SOURCE_DIR}/ttf/DejaVuSansMono.ttf"
	"Fonts/DejaVuSansMono-Bold.ttf" "${dejavu_fonts_SOURCE_DIR}/ttf/DejaVuSansMono-Bold.ttf"
	"Fonts/NotoSansSymbols2-Regular.ttf" "${noto_symbols_SOURCE_DIR}/NotoSansSymbols2/unhinted/ttf/NotoSansSymbols2-Regular.ttf"
)

target_include_directories(StrataEditorLibrary PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
# The import settings of assets (Strata/Asset/AssetMetadata.h), which the editor moves and
# edits, are JSON, and so are the messages of AI agents and the arguments of the tools that
# the headers of Editor/Automation declare. The engine links the JSON library privately.
target_link_libraries(StrataEditorLibrary PUBLIC Strata::Strata nlohmann_json::nlohmann_json PRIVATE StrataVTerm)
if(WIN32)
	# The sockets of the endpoint of agents, and the random numbers of its token.
	target_link_libraries(StrataEditorLibrary PRIVATE ws2_32 bcrypt)
endif()

add_executable(StrataEditor "${CMAKE_CURRENT_SOURCE_DIR}/src/EditorApp.cpp")

strata_configure_executable(StrataEditor)
strata_source_group(StrataEditor "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(StrataEditor PRIVATE Strata::Editor)

if(MSVC)
	# Dist builds are programs of the desktop, which open no console window; main() stays
	# their entry point.
	target_link_options(StrataEditor PRIVATE $<$<CONFIG:Dist>:/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup>)
elseif(APPLE)
	# The Python library is found next to the executable, wherever the editor is.
	set_target_properties(StrataEditor PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@executable_path")
else()
	set_target_properties(StrataEditor PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
endif()

strata_deploy_python(StrataEditor)

set(STRATA_EDITOR_NOTICES "${CMAKE_BINARY_DIR}/notices/editor/THIRD_PARTY_NOTICES.txt")
strata_write_editor_notices("${STRATA_EDITOR_NOTICES}")
add_custom_command(TARGET StrataEditor POST_BUILD
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${STRATA_EDITOR_NOTICES}" "$<TARGET_FILE_DIR:StrataEditor>"
	COMMENT "Deploying the third-party notices for StrataEditor"
	VERBATIM
)

# The editor makes games of the runtime (GameExporter), which it looks for in "Runtime" next
# to itself: whoever builds the editor has the runtime there as well.
if(STRATA_BUILD_RUNTIME)
	add_dependencies(StrataEditor StrataRuntime)
endif()

cmake_minimum_required(VERSION 3.14)
if(POLICY CMP0177)
    cmake_policy(SET CMP0177 NEW)
endif()
# Release version: the one line of version.txt (MAJOR.MINOR.PATCH). Release
# tags vMAJOR.MINOR.PATCH must match it (checked by the uvim_version test and
# the release scripts; scripts/release.sh --bump updates it). The
# auto-incremented build number below is separate (4th version component).
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" UVIM_RELEASE_VERSION)
string(STRIP "${UVIM_RELEASE_VERSION}" UVIM_RELEASE_VERSION)
if(NOT UVIM_RELEASE_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
    message(FATAL_ERROR
        "version.txt must hold MAJOR.MINOR.PATCH, found '${UVIM_RELEASE_VERSION}'")
endif()
set(UVIM_VERSION_MAJOR ${CMAKE_MATCH_1})
set(UVIM_VERSION_MINOR ${CMAKE_MATCH_2})
set(UVIM_VERSION_PATCH ${CMAKE_MATCH_3})
# Editing version.txt re-runs the configure step.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             "${CMAKE_CURRENT_SOURCE_DIR}/version.txt")
set(UVIM_DISPLAY_VERSION "${UVIM_RELEASE_VERSION}")
option(UVIM_AUTO_INCREMENT_BUILD "Auto-increment build number on each CMake configure" ON)
set(UVIM_VERSION_BUILD 0 CACHE STRING "Build number")
set(UVIM_BUILD_NUMBER_FILE "${CMAKE_BINARY_DIR}/.uvim_build_number" CACHE FILEPATH
    "Path to persisted auto-increment build number")

if(UVIM_AUTO_INCREMENT_BUILD)
    set(_uvim_seed "${UVIM_VERSION_BUILD}")
    if(EXISTS "${UVIM_BUILD_NUMBER_FILE}")
        file(READ "${UVIM_BUILD_NUMBER_FILE}" _uvim_build_raw)
        string(STRIP "${_uvim_build_raw}" _uvim_build_raw)
        if(_uvim_build_raw MATCHES "^[0-9]+$")
            set(_uvim_seed "${_uvim_build_raw}")
        endif()
    endif()

    if(NOT _uvim_seed MATCHES "^[0-9]+$")
        set(_uvim_seed 0)
    endif()

    math(EXPR UVIM_VERSION_BUILD "${_uvim_seed} + 1")
    set(UVIM_VERSION_BUILD "${UVIM_VERSION_BUILD}" CACHE STRING "Build number" FORCE)
    file(WRITE "${UVIM_BUILD_NUMBER_FILE}" "${UVIM_VERSION_BUILD}\n")
endif()

project(uvim VERSION ${UVIM_RELEASE_VERSION}.${UVIM_VERSION_BUILD})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Source files contain UTF-8 UI glyphs. MSVC otherwise interprets source text
# using the active Windows code page, which corrupts box-drawing characters.
if(MSVC)
    add_compile_options(/utf-8)
endif()

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

# Build options
option(UVIM_MINIMAL "Build a vi-style minimal uvim: no optional popups, LSP, git, fzf/rg search, help, or external integrations; browser tools remain controlled separately" OFF)
option(UVIM_EMBEDDED_COLORS "White text on dark blue status and tab bars" OFF)
option(UVIM_EMBEDDED_UI "Use a selection marker gutter instead of line numbers" OFF)
option(UVIM_ENABLE_BROWSER_TOOLS "Build file and buffer browser views" ON)
option(UVIM_ENABLE_AUXILIARY_VIEWS "Build auxiliary views and popup tools such as help, loc, lspinfo, glyph select, references, and command output" ON)
option(UVIM_ENABLE_CLANGD_LSP "Build uvim with clangd LSP support" OFF)
option(UVIM_ENABLE_ROBOT_LSP "Build uvim with Robot Framework LSP support" OFF)
option(UVIM_ENABLE_PYTHON_LSP "Build uvim with Python LSP support" OFF)
option(UVIM_ENABLE_MLANG_LSP "Build uvim with Mlang LSP support" OFF)
option(UVIM_MLANG_SEMANTIC_TOKENS_DEFAULT "Enable Mlang LSP semantic token coloring by default" ON)
option(UVIM_ENABLE_HTML_LSP "Build uvim with HTML LSP support" OFF)
option(UVIM_ENABLE_CSS_LSP "Build uvim with CSS LSP support" OFF)
option(UVIM_ENABLE_JSON_LSP "Build uvim with JSON LSP support" OFF)
option(UVIM_ENABLE_TS_LSP "Build uvim with TypeScript/JavaScript LSP support" OFF)
option(UVIM_ENABLE_CSHARP_LSP "Build uvim with C# LSP support (csharp-ls or OmniSharp)" OFF)
option(UVIM_EXPORT_COMPILE_COMMANDS "Export compile_commands.json" ON)
option(UVIM_DEBUG_LOGGING "Enable general uvim debug logging" OFF)
option(UVIM_DEBUG_LSP "Enable uvim LSP logging" OFF)
option(UVIM_BUILD_TESTS "Build unit tests" ON)
set(_uvim_quiet_dependencies_default OFF)
if(DEFINED ENV{UVIM_SUPPRESS_DEPENDENCY_WARNINGS})
    set(_uvim_quiet_dependencies_default "$ENV{UVIM_SUPPRESS_DEPENDENCY_WARNINGS}")
endif()
option(UVIM_SUPPRESS_DEPENDENCY_WARNINGS
    "Suppress diagnostics from third-party targets and their headers"
    ${_uvim_quiet_dependencies_default})
option(UVIM_BOOTSTRAP_CONFIG_ONLY "Configure only uvim-config for bootstrap" OFF)
option(UVIM_ENABLE_SANITIZERS "Enable ASan+UBSan (AddressSanitizer + UndefinedBehaviorSanitizer)" OFF)
option(UVIM_ENABLE_DEBUGGER "Build the LLDB, GDB, and mladbg debugger (requires auxiliary views)" ON)
option(UVIM_ENABLE_ASM_VIEW "Build the :asm compiler and assembly browser (requires auxiliary views)" OFF)
option(UVIM_ENABLE_ASM_DOCS "Build uvim with assembly instruction gd documentation" ON)
option(UVIM_ENABLE_GIT_TOOLS "Build git views and git commands" ON)
option(UVIM_ENABLE_SEARCH_TOOLS "Build fuzzy, grep, and regex search views" ON)
option(UVIM_ENABLE_RG_CACHE "Build persistent project-local grep cache support under .rg" ON)
option(UVIM_ENABLE_FORMATTERS "Build external formatter integrations" ON)
option(UVIM_ENABLE_SYSTEM_CLIPBOARD "Build system clipboard integration hooks" ON)
option(UVIM_ENABLE_STRUCT_SIZE_POPUP "Build compiler-based struct/variable size popup support" ON)
option(UVIM_ENABLE_COLOR_TOOLS "Build ANSI color picker and RGB selector tools" ON)
option(UVIM_ENABLE_TERMINAL_COLORS "Build ANSI terminal coloring for UI and syntax highlighting" ON)
option(UVIM_ENABLE_MARKDOWN_RENDER "Build the rendered Markdown editing view" OFF)
if(UVIM_MINIMAL)
    set(_uvim_hex_editor_default OFF)
else()
    set(_uvim_hex_editor_default ON)
endif()
option(UVIM_ENABLE_HEX_EDITOR "Build the hex and binary bit editors" ${_uvim_hex_editor_default})
set(_uvim_sessions_default OFF)
if(NOT UVIM_MINIMAL AND (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    set(_uvim_sessions_default ON)
endif()
option(UVIM_ENABLE_SESSIONS "Build the named-session client and uvimserver" ${_uvim_sessions_default})
option(UVIM_ENABLE_MODERN_KEYBINDINGS "Build non-vi convenience keybindings such as leader buffer/split shortcuts and Ctrl-Shift-h/j/k/l pane focus" ON)
option(UVIM_ENABLE_MULTI_PANE_SPLITS "Build nested multi-pane split support instead of the older single split pair" ON)
option(UVIM_ENABLE_PER_PANE_LSP "Refresh and draw LSP diagnostics/semantic state for each visible split pane" ON)
option(UVIM_ENABLE_LTO "Enable link-time optimization / IPO for release builds" ON)
option(UVIM_ENABLE_GC_SECTIONS "Enable function/data sections and linker garbage collection where supported" ON)
option(UVIM_STRIP_BINARY "Strip uvim after linking when the platform supports it" OFF)
option(UVIM_STATIC_LINK "Request static runtime/library linking where supported by the platform toolchain" OFF)
set(UVIM_OPTIMIZATION_LEVEL "O2" CACHE STRING "Release optimization level: O0, O1, O2, O3, Os, Oz")
set_property(CACHE UVIM_OPTIMIZATION_LEVEL PROPERTY STRINGS O0 O1 O2 O3 Os Oz)
set(UVIM_INSTALL_BINDIR "bin" CACHE STRING "Directory where the uvim executable is installed")

if(UVIM_STATIC_LINK)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
endif()

if(UVIM_MINIMAL)
    set(UVIM_ENABLE_CLANGD_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_ROBOT_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_PYTHON_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_MLANG_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_HTML_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_CSS_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_JSON_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_TS_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_CSHARP_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_DEBUGGER OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_ASM_VIEW OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_ASM_DOCS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_GIT_TOOLS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_SEARCH_TOOLS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_RG_CACHE OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_FORMATTERS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_SYSTEM_CLIPBOARD OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_STRUCT_SIZE_POPUP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_COLOR_TOOLS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_TERMINAL_COLORS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_MODERN_KEYBINDINGS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_MULTI_PANE_SPLITS OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_PER_PANE_LSP OFF CACHE BOOL "" FORCE)
    set(UVIM_ENABLE_AUXILIARY_VIEWS OFF CACHE BOOL "" FORCE)
endif()
if(NOT UVIM_ENABLE_TERMINAL_COLORS)
    set(UVIM_ENABLE_MARKDOWN_RENDER OFF)
endif()
if(UVIM_ENABLE_DEBUGGER AND NOT UVIM_ENABLE_AUXILIARY_VIEWS)
    message(STATUS "Debugger disabled: UVIM_ENABLE_AUXILIARY_VIEWS is OFF")
    set(UVIM_ENABLE_DEBUGGER OFF)
endif()
if(UVIM_ENABLE_ASM_VIEW AND NOT UVIM_ENABLE_AUXILIARY_VIEWS)
    message(STATUS "Assembly browser disabled: UVIM_ENABLE_AUXILIARY_VIEWS is OFF")
    set(UVIM_ENABLE_ASM_VIEW OFF)
endif()
if(NOT UVIM_ENABLE_SEARCH_TOOLS)
    set(UVIM_ENABLE_RG_CACHE OFF CACHE BOOL "" FORCE)
endif()

set(UVIM_ENABLE_ANY_LSP OFF)
if(UVIM_ENABLE_CLANGD_LSP OR UVIM_ENABLE_ROBOT_LSP OR UVIM_ENABLE_PYTHON_LSP OR
   UVIM_ENABLE_MLANG_LSP OR UVIM_ENABLE_HTML_LSP OR UVIM_ENABLE_CSS_LSP OR
   UVIM_ENABLE_JSON_LSP OR UVIM_ENABLE_TS_LSP OR UVIM_ENABLE_CSHARP_LSP)
    set(UVIM_ENABLE_ANY_LSP ON)
endif()

if(UVIM_ENABLE_SANITIZERS)
    message(STATUS "UVIM_ENABLE_SANITIZERS=ON (ASan+UBSan)")
endif()

function(uvim_status_bool label value)
    if(${value})
        set(_uvim_status "ON")
    else()
        set(_uvim_status "OFF")
    endif()
    message(STATUS "  ${label}: ${_uvim_status}")
endfunction()

# Terminal backend selection (AUTO/POSIX/WIN32)
set(UVIM_TERMINAL_BACKEND "AUTO" CACHE STRING "Terminal backend: AUTO, POSIX, WIN32")
set_property(CACHE UVIM_TERMINAL_BACKEND PROPERTY STRINGS AUTO POSIX WIN32)

if(UVIM_EXPORT_COMPILE_COMMANDS)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
else()
    set(CMAKE_EXPORT_COMPILE_COMMANDS OFF)
endif()

# Include directories - make headers available to all targets
include_directories(${CMAKE_SOURCE_DIR}/src)

function(uvim_add_config_target)
    if(TARGET uvim-config)
        return()
    endif()

    add_executable(uvim-config src/uvim_configure.cpp src/uvim_config_deps.cpp)
    target_compile_definitions(uvim-config PRIVATE
        UVIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )

    if(MSVC)
        target_compile_options(uvim-config PRIVATE /W4 /permissive-)
        # Keep portable C APIs; Microsoft's replacement names are not portable.
        target_compile_definitions(uvim-config PRIVATE
            _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
    else()
        target_compile_options(uvim-config PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

if(UVIM_BOOTSTRAP_CONFIG_ONLY)
    uvim_add_config_target()
    return()
endif()

# Core editor sources
set(UVIM_CORE_SOURCES
    src/main.cpp
    src/terminal.cpp
    src/config_parser.cpp
    src/diagnostics_common.cpp
    src/window_command_pending.cpp
    src/editor.cpp
    src/editor_buffer_controller.cpp
    src/editor_command_controller.cpp
    src/editor_command_execution_controller.cpp
    src/editor_execution_buffer_delete_command.cpp
    src/editor_execution_buffer_delete_force_command.cpp
    src/editor_execution_buffer_list_command.cpp
    src/editor_execution_buffer_next_command.cpp
    src/editor_execution_buffer_previous_command.cpp
    src/editor_execution_buffer_select_command.cpp
    src/editor_execution_cd_command.cpp
    src/editor_execution_cd_root_command.cpp
    src/editor_execution_command_helpers.cpp
    src/editor_execution_commands.cpp
    src/editor_execution_edit_command.cpp
    src/editor_execution_line_jump_command.cpp
    src/editor_execution_substitute_command.cpp
    src/substitution_match_picker.cpp
    src/editor_execution_new_buffer_command.cpp
    src/editor_execution_no_buffer_only_command.cpp
    src/editor_execution_pwd_command.cpp
    src/editor_execution_quit_all_command.cpp
    src/editor_execution_quit_command.cpp
    src/editor_execution_quit_without_buffer_command.cpp
    src/editor_execution_reload_current_file_command.cpp
    src/editor_execution_requires_buffer_command.cpp
    src/editor_execution_search_command.cpp
    src/editor_execution_show_size_command.cpp
    src/editor_execution_set_command.cpp
    src/editor_execution_split_command.cpp
    src/editor_execution_tab_new_command.cpp
    src/editor_execution_tab_next_command.cpp
    src/editor_execution_tab_previous_command.cpp
    src/editor_execution_unknown_command.cpp
    src/editor_execution_write_all_command.cpp
    src/editor_execution_write_as_command.cpp
    src/editor_execution_write_command.cpp
    src/editor_execution_write_quit_all_command.cpp
    src/editor_execution_write_quit_command.cpp
    src/editor_cursor_controller.cpp
    src/editor_structure_navigation.cpp
    src/structural_navigation.cpp
    src/editor_definition_controller.cpp
    src/editor_definition_cpp.cpp
    src/editor_definition_mlang.cpp
    src/editor_definition_python.cpp
    src/editor_definition_robot.cpp
    src/editor_definition_web.cpp
    src/editor_drawing_controller.cpp
    src/editor_buffer_view.cpp
    src/editor_editing_controller.cpp
    src/editor_file_controller.cpp
    src/editor_file_type_controller.cpp
    src/editor_indent_controller.cpp
    src/editor_lsp_controller.cpp
    src/editor_lsp_clangd_controller.cpp
    src/editor_lsp_robot_controller.cpp
    src/editor_lsp_python_controller.cpp
    src/editor_lsp_mlang_controller.cpp
    src/editor_lsp_html_controller.cpp
    src/editor_lsp_css_controller.cpp
    src/editor_lsp_json_controller.cpp
    src/editor_lsp_ts_controller.cpp
    src/editor_lsp_csharp_controller.cpp
    src/csharp_lsp.cpp
    src/editor_mode_controller.cpp
    src/editor_size_probe_controller.cpp
    src/symbol_popup_layout.cpp
    src/cpp_size_probe_options.cpp
    src/cpp_type_layout_probe.cpp
    src/cursor_call.cpp
    src/debug_type_layout.cpp
    src/mlang_size_probe.cpp
    src/editor_operator_controller.cpp
    src/editor_path_utilities.cpp
    src/editor_settings_controller.cpp
    src/editor_split_controller.cpp
    src/editor_visual_controller.cpp
    src/editor_view_buffer_common.cpp
    src/editor_view_command.cpp
    src/editor_view_insert.cpp
    src/editor_message_bar_view.cpp
    src/editor_view_normal.cpp
    src/editor_view_operator_pending.cpp
    src/editor_view_replace.cpp
    src/editor_view_search_backward.cpp
    src/editor_view_search_forward.cpp
    src/editor_status_bar_view.cpp
    src/editor_view_visual.cpp
    src/editor_view_visual_block.cpp
    src/editor_view_visual_line.cpp
    src/editor_view_welcome.cpp
    src/editor_utils.cpp
    src/editor_mode_controller_handlers.cpp
    src/text_utils.cpp
    src/collection_indent.cpp
    src/text_operations.cpp
    src/search.cpp
    src/formatter.cpp
    src/syntax_highlighter.cpp
    src/undo_redo.cpp
    src/drawing.cpp
    src/cpp_navigation_utilities.cpp
    src/mlang_utilities.cpp
    src/robot_utilities.cpp
    src/symbol_popup_utilities.cpp
    src/cpp_constants.cpp
    src/stdlib_goto.cpp
    src/theme.cpp
    src/widgets/status_bar.cpp
    src/widgets/progress_bar.cpp
    src/widgets/picker_frame.cpp
    src/widgets/popup_base.cpp
    src/task_queue.cpp
    src/editor_tasks.cpp
)

if(UVIM_ENABLE_HEX_EDITOR)
    list(APPEND UVIM_CORE_SOURCES src/editor_hex.cpp)
endif()

if(NOT UVIM_MINIMAL)
    list(APPEND UVIM_CORE_SOURCES
        src/lsp_completion.cpp
        src/widgets/command_popup.cpp
        src/widgets/command_history_popup.cpp
    )
else()
    list(APPEND UVIM_CORE_SOURCES src/lsp_completion_stub.cpp)
endif()

if(UVIM_ENABLE_BROWSER_TOOLS)
    list(APPEND UVIM_CORE_SOURCES
        src/editor_execution_split_explorer_command.cpp
        src/editor_view_buffer_browser.cpp
        src/editor_execution_functions_command.cpp
        src/editor_view_file_browser.cpp
    )
endif()

if(UVIM_ENABLE_AUXILIARY_VIEWS)
    list(APPEND UVIM_CORE_SOURCES
        src/editor_execution_emoji_command.cpp
        src/editor_execution_glyph_select_command.cpp
        src/editor_execution_help_command.cpp
        src/editor_execution_loc_command.cpp
        src/editor_execution_loc_total_command.cpp
        src/editor_execution_lsp_info_command.cpp
        src/editor_execution_tool_info_command.cpp
        src/editor_execution_tasks_command.cpp
        src/editor_execution_palette_command.cpp
        src/command_palette.cpp
        src/executable_lookup.cpp
        src/editor_view_command_output.cpp
        src/editor_view_help.cpp
        src/editor_view_loc_list.cpp
        src/editor_view_lsp_info.cpp
        src/editor_view_tool_info.cpp
        src/editor_view_references.cpp
        src/editor_lsp_info.cpp
        src/editor_tool_info.cpp
        src/editor_references_controller.cpp
        src/clang_diagnostics.cpp
        src/mlang_format_errors.cpp
        src/widgets/completion_popup.cpp
    )
else()
    list(APPEND UVIM_CORE_SOURCES
        src/editor_references_controller_stub.cpp
    )
endif()

if(UVIM_ENABLE_ASM_DOCS OR UVIM_ENABLE_ASM_VIEW)
    list(APPEND UVIM_CORE_SOURCES src/editor_execution_emit_asm_command.cpp)
endif()

if(UVIM_ENABLE_FORMATTERS)
    list(APPEND UVIM_CORE_SOURCES
        src/editor_execution_format_command.cpp
        src/formatter_clang.cpp
        src/formatter_json_yaml.cpp
        src/formatter_mlang.cpp
        src/formatter_python.cpp
        src/formatter_robot.cpp
    )
endif()

# Mode state machine sources (refactored)
set(MODE_STATE_MACHINE_SOURCES
    src/mode_state_machine.cpp
    src/mode_context.cpp
    src/command_prompt.cpp
    src/comment_leader_pending.cpp
    src/comment_leader_pending_actions.cpp
    src/comment_leader_after_c.cpp
    src/comment_leader_after_ci.cpp
    src/comment_leader_after_ci_applied.cpp
    src/comment_leader_after_cii.cpp
    src/comment_leader_after_cii_applied.cpp
    src/comment_leader_after_cii_awaiting_suffix.cpp
    src/visual_text_object_pending.cpp
    src/normal_mode.cpp
    src/replace_mode.cpp
    src/welcome_mode.cpp
    src/insert_mode.cpp
    src/visual_mode.cpp
    src/visual_line_mode.cpp
    src/visual_block_mode.cpp
    src/command_mode.cpp
    src/search_forward_mode.cpp
    src/search_backward_mode.cpp
    src/operator_pending_mode.cpp
)

if(UVIM_ENABLE_BROWSER_TOOLS)
    list(APPEND MODE_STATE_MACHINE_SOURCES
        src/buffer_browser_mode.cpp
        src/function_browser_mode.cpp
        src/file_browser_mode.cpp
    )
endif()

if(UVIM_ENABLE_DEBUGGER)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/debugger_bridge.py" UVIM_DEBUGGER_BRIDGE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/debugger_bridge.py)
    configure_file(src/debugger_bridge.h.in generated/debugger_bridge.h @ONLY)
    include_directories("${CMAKE_CURRENT_BINARY_DIR}/generated")
    list(APPEND MODE_STATE_MACHINE_SOURCES
        src/debugger_mode.cpp
        src/debugger_process_picker.cpp
        src/editor_execution_debugger_command.cpp
    )
endif()
if(UVIM_ENABLE_AUXILIARY_VIEWS)
    list(APPEND MODE_STATE_MACHINE_SOURCES
        src/references_mode.cpp
        src/lsp_info_mode.cpp
        src/tool_info_mode.cpp
        src/task_list_mode.cpp
        src/command_palette_mode.cpp
        src/loc_mode.cpp
        src/mlang_format_errors_mode.cpp
        src/help_mode.cpp
        src/glyph_select_mode.cpp
        src/command_output_mode.cpp
    )
endif()
if(UVIM_ENABLE_ASM_VIEW OR UVIM_ENABLE_DEBUGGER)
    list(APPEND MODE_STATE_MACHINE_SOURCES src/assembly_instruction_help.cpp)
endif()
if(UVIM_ENABLE_ASM_VIEW)
    list(APPEND MODE_STATE_MACHINE_SOURCES
        src/assembly_mode.cpp
        src/assembly_compiler.cpp
        src/editor_execution_asm_command.cpp
    )
endif()

# Optional feature sources are shared by the main binary and the integration
# style unit tests so feature-disabled builds link the same stubs everywhere.
set(UVIM_OPTIONAL_FEATURE_SOURCES)

# LSP client only needed when any language-server integration is enabled.
if(UVIM_ENABLE_ANY_LSP)
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES
        src/lsp_client.cpp
    )
endif()

if(UVIM_ENABLE_GIT_TOOLS)
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES
        src/editor_git_controller.cpp
        src/editor_execution_git_add_command.cpp
        src/editor_execution_git_blame_command.cpp
        src/editor_execution_git_commit_command.cpp
        src/editor_execution_git_diff_command.cpp
        src/editor_execution_show_changes_command.cpp
        src/git_commit_rewrite.cpp
        src/editor_execution_git_fixup_command.cpp
        src/editor_execution_git_log_command.cpp
        src/editor_execution_git_pretty_log_command.cpp
        src/editor_execution_git_push_command.cpp
        src/editor_execution_git_stage_command.cpp
        src/editor_execution_git_stash_command.cpp
        src/editor_execution_git_stash_pop_command.cpp
        src/editor_view_git_commit.cpp
        src/editor_view_git_fixup.cpp
        src/editor_view_git_log.cpp
        src/editor_view_git_patch.cpp
        src/editor_view_git_show.cpp
        src/editor_view_git_stage.cpp
        src/git_show_mode.cpp
        src/git_log_mode.cpp
        src/git_stage_mode.cpp
        src/git_status_mode.cpp
        src/editor_execution_git_status_command.cpp
        src/git_commit_mode.cpp
        src/git_fixup_mode.cpp
        src/git_patch_mode.cpp
    )
else()
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES
        src/editor_git_controller_stub.cpp
        src/git_modes_stub.cpp
    )
endif()

if(UVIM_ENABLE_SEARCH_TOOLS)
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES
        src/editor_execution_refresh_file_search_command.cpp
        src/editor_view_fuzzy_find.cpp
        src/editor_view_grep_search.cpp
        src/fuzzy_find_mode.cpp
        src/grep_search_mode.cpp
        src/regex_search_mode.cpp
        src/search_match_colors.cpp
    )
else()
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES src/search_modes_stub.cpp)
endif()

if(UVIM_ENABLE_ASM_DOCS)
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES src/asm_documentation.cpp)
else()
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES src/asm_documentation_stub.cpp)
endif()

if(UVIM_ENABLE_COLOR_TOOLS)
    list(APPEND UVIM_OPTIONAL_FEATURE_SOURCES
        src/editor_execution_ansi_tools_command.cpp
        src/editor_execution_color_picker_command.cpp
        src/editor_execution_color_selector_command.cpp
        src/ansi_tools_mode.cpp
        src/color_picker_mode.cpp
        src/color_selector_mode.cpp
    )
endif()

# Combine all sources
set(UVIM_SOURCES
    ${UVIM_CORE_SOURCES}
    ${MODE_STATE_MACHINE_SOURCES}
    ${UVIM_OPTIONAL_FEATURE_SOURCES}
)

add_executable(uvim ${UVIM_SOURCES} src/session_client.cpp)
target_compile_definitions(uvim PRIVATE
    UVIM_VERSION="${UVIM_RELEASE_VERSION}"
    UVIM_BUILD_NUMBER="${UVIM_VERSION_BUILD}"
    UVIM_DISPLAY_VERSION="${UVIM_DISPLAY_VERSION}"
)
add_custom_command(TARGET uvim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E echo "Built uvim v${UVIM_RELEASE_VERSION} - build ${UVIM_VERSION_BUILD}"
)

if(UVIM_STATIC_LINK)
    if(APPLE)
        message(WARNING "UVIM_STATIC_LINK=ON requested, but fully static executables are not supported on macOS. The build will still link system libraries dynamically.")
    elseif(MSVC)
        set_property(TARGET uvim PROPERTY
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    elseif(MINGW)
        target_link_options(uvim PRIVATE -static -static-libgcc -static-libstdc++)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_link_options(uvim PRIVATE -static -static-libgcc -static-libstdc++)
        # musl gives threads 128 KiB of stack unless the executable asks for
        # more. Match glibc's usual 8 MiB; glibc ignores this for threads.
        target_link_options(uvim PRIVATE -Wl,-z,stack-size=8388608)
    else()
        message(WARNING "UVIM_STATIC_LINK=ON requested, but no static link flags are known for compiler '${CMAKE_CXX_COMPILER_ID}'.")
    endif()
endif()

uvim_add_config_target()

# ------------------------------------------------------------------------------
# Terminal backend selection -> compile definitions
# ------------------------------------------------------------------------------
set(_backend "${UVIM_TERMINAL_BACKEND}")
string(TOUPPER "${_backend}" _backend)
if(_backend STREQUAL "AUTO")
    if(WIN32 OR MSVC)
        set(_backend "WIN32")
    else()
        set(_backend "POSIX")
    endif()
endif()
if(_backend STREQUAL "POSIX" AND (WIN32 OR MSVC) AND NOT CYGWIN)
    message(FATAL_ERROR
        "UVIM_TERMINAL_BACKEND=POSIX needs termios.h, which Windows "
        "toolchains do not have. Use AUTO or WIN32.")
endif()

if(_backend STREQUAL "WIN32")
    target_compile_definitions(uvim PRIVATE UVIM_TERMINAL_WIN32=1)
elseif(_backend STREQUAL "POSIX")
    target_compile_definitions(uvim PRIVATE UVIM_TERMINAL_POSIX=1)
else()
    message(FATAL_ERROR "Invalid UVIM_TERMINAL_BACKEND='${UVIM_TERMINAL_BACKEND}'. Use AUTO, POSIX, or WIN32.")
endif()

# The server uses the same editor build and starts it inside a detached PTY.
if(UVIM_ENABLE_SESSIONS AND (NOT _backend STREQUAL "POSIX" OR
   NOT (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")))
    message(STATUS "Named sessions disabled: a macOS or Linux POSIX backend is required")
    set(UVIM_ENABLE_SESSIONS OFF)
endif()
if(UVIM_ENABLE_SESSIONS)
    target_sources(uvim PRIVATE src/session_server.cpp)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_SESSIONS=1)
endif()

message(STATUS "uvim terminal backend: ${_backend}")
message(STATUS "uvim compile configuration:")
message(STATUS "  build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  terminal backend: ${_backend}")
message(STATUS "  optimization: ${UVIM_OPTIMIZATION_LEVEL}")
uvim_status_bool("minimal vi-style build" UVIM_MINIMAL)
uvim_status_bool("tests" UVIM_BUILD_TESTS)
uvim_status_bool("compile_commands" UVIM_EXPORT_COMPILE_COMMANDS)
uvim_status_bool("auto increment build" UVIM_AUTO_INCREMENT_BUILD)
uvim_status_bool("LTO" UVIM_ENABLE_LTO)
uvim_status_bool("GC sections" UVIM_ENABLE_GC_SECTIONS)
uvim_status_bool("strip binary" UVIM_STRIP_BINARY)
uvim_status_bool("static link" UVIM_STATIC_LINK)
uvim_status_bool("sanitizers" UVIM_ENABLE_SANITIZERS)
uvim_status_bool("debug logging" UVIM_DEBUG_LOGGING)
uvim_status_bool("LSP debug logging" UVIM_DEBUG_LSP)
message(STATUS "uvim compiled features:")
uvim_status_bool("debugger" UVIM_ENABLE_DEBUGGER)
uvim_status_bool("assembly browser" UVIM_ENABLE_ASM_VIEW)
uvim_status_bool("asm docs" UVIM_ENABLE_ASM_DOCS)
uvim_status_bool("browser tools" UVIM_ENABLE_BROWSER_TOOLS)
uvim_status_bool("auxiliary views" UVIM_ENABLE_AUXILIARY_VIEWS)
uvim_status_bool("git tools" UVIM_ENABLE_GIT_TOOLS)
uvim_status_bool("search tools" UVIM_ENABLE_SEARCH_TOOLS)
uvim_status_bool("rg cache" UVIM_ENABLE_RG_CACHE)
uvim_status_bool("formatters" UVIM_ENABLE_FORMATTERS)
uvim_status_bool("system clipboard" UVIM_ENABLE_SYSTEM_CLIPBOARD)
uvim_status_bool("struct size popup" UVIM_ENABLE_STRUCT_SIZE_POPUP)
uvim_status_bool("color tools" UVIM_ENABLE_COLOR_TOOLS)
uvim_status_bool("terminal colors" UVIM_ENABLE_TERMINAL_COLORS)
uvim_status_bool("rendered Markdown" UVIM_ENABLE_MARKDOWN_RENDER)
uvim_status_bool("hex and bit editors" UVIM_ENABLE_HEX_EDITOR)
uvim_status_bool("named sessions" UVIM_ENABLE_SESSIONS)
uvim_status_bool("modern keybindings" UVIM_ENABLE_MODERN_KEYBINDINGS)
uvim_status_bool("multi-pane splits" UVIM_ENABLE_MULTI_PANE_SPLITS)
uvim_status_bool("per-pane LSP" UVIM_ENABLE_PER_PANE_LSP)
message(STATUS "uvim compiled LSP support:")
uvim_status_bool("any LSP client code" UVIM_ENABLE_ANY_LSP)
uvim_status_bool("clangd" UVIM_ENABLE_CLANGD_LSP)
uvim_status_bool("robot" UVIM_ENABLE_ROBOT_LSP)
uvim_status_bool("python" UVIM_ENABLE_PYTHON_LSP)
uvim_status_bool("mlang" UVIM_ENABLE_MLANG_LSP)
uvim_status_bool("mlang semantic token default" UVIM_MLANG_SEMANTIC_TOKENS_DEFAULT)
uvim_status_bool("html" UVIM_ENABLE_HTML_LSP)
uvim_status_bool("css" UVIM_ENABLE_CSS_LSP)
uvim_status_bool("json" UVIM_ENABLE_JSON_LSP)
uvim_status_bool("typescript/javascript" UVIM_ENABLE_TS_LSP)
uvim_status_bool("c#" UVIM_ENABLE_CSHARP_LSP)

# ------------------------------------------------------------------------------
# Compiler warnings / options (portable)
# ------------------------------------------------------------------------------
if(MSVC)
    target_compile_options(uvim PRIVATE /W4 /permissive-)
    target_compile_definitions(uvim PRIVATE
        _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
else()
    target_compile_options(uvim PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ------------------------------------------------------------------------------
# Sanitizers (ASan + UBSan) - behind a flag
# ------------------------------------------------------------------------------
function(uvim_enable_sanitizers target)
    if(NOT UVIM_ENABLE_SANITIZERS)
        return()
    endif()

    # MSVC does not support -fsanitize flags (unless using clang-cl in some setups).
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang")
        message(WARNING "UVIM_ENABLE_SANITIZERS=ON requested, but MSVC does not support ASan/UBSan via -fsanitize. Ignoring for target: ${target}")
        return()
    endif()

    set(_uvim_sanitize_flags "-fsanitize=address,undefined")

    target_compile_options(${target} PRIVATE
        ${_uvim_sanitize_flags}
        -fno-omit-frame-pointer
        -fno-sanitize-recover=all
    )
    target_link_options(${target} PRIVATE
        ${_uvim_sanitize_flags}
    )
endfunction()

# Apply sanitizers to main binary
uvim_enable_sanitizers(uvim)


# Release optimizations (portable)
target_compile_definitions(uvim PRIVATE
    $<$<CONFIG:Release>:NDEBUG>
    UVIM_MLANG_SEMANTIC_TOKENS_DEFAULT=$<IF:$<BOOL:${UVIM_MLANG_SEMANTIC_TOKENS_DEFAULT}>,1,0>
)

if(MSVC)
    set(_uvim_release_optimization /O2)
    if(UVIM_OPTIMIZATION_LEVEL MATCHES "^O[sz]$")
        set(_uvim_release_optimization /O1)
    endif()
    target_compile_options(uvim PRIVATE
        $<$<CONFIG:Release>:${_uvim_release_optimization}>
    )
    if(UVIM_ENABLE_GC_SECTIONS)
        target_compile_options(uvim PRIVATE $<$<CONFIG:Release>:/Gy> $<$<CONFIG:Release>:/Gw>)
        target_link_options(uvim PRIVATE $<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF>)
    endif()
else()
    if(NOT UVIM_OPTIMIZATION_LEVEL MATCHES "^(O0|O1|O2|O3|Os|Oz)$")
        message(FATAL_ERROR "Invalid UVIM_OPTIMIZATION_LEVEL='${UVIM_OPTIMIZATION_LEVEL}'. Use O0, O1, O2, O3, Os, or Oz.")
    endif()
    set(_uvim_release_optimization -${UVIM_OPTIMIZATION_LEVEL})
    if(UVIM_OPTIMIZATION_LEVEL STREQUAL "Oz")
        include(CheckCXXCompilerFlag)
        check_cxx_compiler_flag(-Oz UVIM_COMPILER_SUPPORTS_OZ)
        if(NOT UVIM_COMPILER_SUPPORTS_OZ)
            set(_uvim_release_optimization -Os)
            message(STATUS "Compiler does not support -Oz; using -Os")
        endif()
    endif()
    target_compile_options(uvim PRIVATE
        $<$<CONFIG:Release>:${_uvim_release_optimization}>
    )
    if(UVIM_ENABLE_GC_SECTIONS)
        target_compile_options(uvim PRIVATE
            $<$<CONFIG:Release>:-ffunction-sections>
            $<$<CONFIG:Release>:-fdata-sections>
        )
        if(APPLE)
            target_link_options(uvim PRIVATE
                $<$<CONFIG:Release>:-Wl,-dead_strip>
            )
        else()
            target_link_options(uvim PRIVATE
                $<$<CONFIG:Release>:-Wl,--gc-sections>
            )
        endif()
    endif()
endif()

# Enable LTO / IPO
if(UVIM_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
    if(ipo_supported)
        # uvim already exists, so the directory default alone does not enable IPO.
        set_property(TARGET uvim PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    else()
        message(WARNING "UVIM_ENABLE_LTO=ON requested, but IPO is not supported: ${ipo_error}")
    endif()
endif()

if(UVIM_STRIP_BINARY)
    if(CMAKE_STRIP AND NOT MSVC)
        if(APPLE)
            add_custom_command(TARGET uvim POST_BUILD
                COMMAND ${CMAKE_STRIP} -u -r $<TARGET_FILE:uvim>
                COMMENT "Stripping uvim binary"
            )
        else()
            add_custom_command(TARGET uvim POST_BUILD
                COMMAND ${CMAKE_STRIP} $<TARGET_FILE:uvim>
                COMMENT "Stripping uvim binary"
            )
        endif()
    else()
        message(WARNING "UVIM_STRIP_BINARY=ON requested, but no supported strip tool is available")
    endif()
endif()

if(UVIM_ENABLE_SESSIONS)
    if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(_uvim_server_byproduct BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/uvimserver")
    endif()
    add_custom_command(TARGET uvim POST_BUILD
        ${_uvim_server_byproduct}
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:uvim>"
                "$<TARGET_FILE_DIR:uvim>/uvimserver"
        COMMENT "Building uvimserver companion"
    )
elseif(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Remove the generated companion when reusing an enabled build directory.
    add_custom_command(TARGET uvim POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E remove -f "$<TARGET_FILE_DIR:uvim>/uvimserver"
    )
endif()

# yyjson (JSON parsing)
add_library(yyjson STATIC EXCLUDE_FROM_ALL third_party/yyjson/yyjson.c)
target_include_directories(yyjson PUBLIC ${CMAKE_SOURCE_DIR}/third_party/yyjson)

function(uvim_target_link_yyjson target_name)
    target_link_libraries(${target_name} PRIVATE yyjson)
endfunction()

if(NOT UVIM_MINIMAL)
    uvim_target_link_yyjson(uvim)
else()
    # Some shared utility declarations still include JSON headers, but no JSON
    # implementation is reachable in the minimal executable.
    target_include_directories(uvim PRIVATE ${CMAKE_SOURCE_DIR}/third_party/yyjson)
endif()

#fmt (formatting library)
if(NOT UVIM_MINIMAL OR UVIM_DEBUG_LOGGING OR UVIM_DEBUG_LSP OR UVIM_BUILD_TESTS)
include(FetchContent)
FetchContent_Declare(
  fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt.git
  GIT_TAG 12.1.0
  GIT_PROGRESS TRUE
)

FetchContent_GetProperties(fmt)

if(fmt_POPULATED)
    message(STATUS "Using cached fmt::format at: ${fmt_SOURCE_DIR}")
else()
    message(STATUS "Fetching fmt::format (v12.1.0) ...")
endif()

FetchContent_MakeAvailable(fmt)

if(NOT UVIM_MINIMAL OR UVIM_DEBUG_LOGGING OR UVIM_DEBUG_LSP)
    target_link_libraries(uvim PRIVATE fmt::fmt)
endif()
endif()

# Keep bundled libraries size-oriented too when building a small executable.
if(UVIM_OPTIMIZATION_LEVEL MATCHES "^O[sz]$")
    if(TARGET fmt)
        target_compile_options(fmt PRIVATE
            $<$<CONFIG:Release>:${_uvim_release_optimization}>)
    endif()
    # -Os is also accepted by older C compilers that do not implement -Oz.
    if(MSVC)
        target_compile_options(yyjson PRIVATE $<$<CONFIG:Release>:/O1>)
    else()
        target_compile_options(yyjson PRIVATE $<$<CONFIG:Release>:-Os>)
    endif()
endif()

# Background workers (progress-tracked operations, rg cache indexing) need
# threads regardless of which optional features are enabled.
find_package(Threads REQUIRED)
target_link_libraries(uvim PRIVATE Threads::Threads)

# LSP dependencies and compile gates. UVIM_ENABLE_CLANGD_LSP remains the
# shared client gate for older code paths; the per-server definitions gate
# individual integrations.
if(UVIM_ENABLE_ANY_LSP)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_CLANGD_LSP=1)
endif()

foreach(_uvim_lsp CLANGD ROBOT PYTHON MLANG HTML CSS JSON TS CSHARP)
    if(UVIM_ENABLE_${_uvim_lsp}_LSP)
        target_compile_definitions(uvim PRIVATE UVIM_ENABLE_${_uvim_lsp}_LSP=1)
    endif()
endforeach()
if(UVIM_ENABLE_CLANGD_LSP)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_CLANGD_SERVER_LSP=1)
endif()

# Debug logging
if(UVIM_DEBUG_LOGGING)
    target_compile_definitions(uvim PRIVATE UVIM_DEBUG_LOGGING=1)
endif()

# LSP debug logging
if(UVIM_DEBUG_LSP)
    target_compile_definitions(uvim PRIVATE UVIM_DEBUG_LSP=1)
endif()

if(UVIM_MINIMAL)
    target_compile_definitions(uvim PRIVATE UVIM_MINIMAL=1)
endif()
if(UVIM_EMBEDDED_COLORS)
    target_compile_definitions(uvim PRIVATE UVIM_EMBEDDED_COLORS=1)
endif()
if(UVIM_EMBEDDED_UI)
    target_compile_definitions(uvim PRIVATE UVIM_EMBEDDED_UI=1)
endif()
if(UVIM_ENABLE_BROWSER_TOOLS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_BROWSER_TOOLS=1)
endif()
if(UVIM_ENABLE_AUXILIARY_VIEWS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_AUXILIARY_VIEWS=1)
endif()

if(UVIM_ENABLE_DEBUGGER)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_DEBUGGER=1)
endif()
if(UVIM_ENABLE_ASM_VIEW)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_ASM_VIEW=1)
endif()

if(UVIM_ENABLE_ASM_DOCS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_ASM_DOCS=1)
endif()

if(UVIM_ENABLE_GIT_TOOLS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_GIT_TOOLS=1)
endif()

if(UVIM_ENABLE_SEARCH_TOOLS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_SEARCH_TOOLS=1)
endif()
if(UVIM_ENABLE_SEARCH_TOOLS AND UVIM_ENABLE_RG_CACHE)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_RG_CACHE=1)
endif()

if(UVIM_ENABLE_FORMATTERS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_FORMATTERS=1)
endif()

if(UVIM_ENABLE_SYSTEM_CLIPBOARD)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_SYSTEM_CLIPBOARD=1)
endif()

if(UVIM_ENABLE_STRUCT_SIZE_POPUP)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_STRUCT_SIZE_POPUP=1)
endif()
if(UVIM_ENABLE_COLOR_TOOLS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_COLOR_TOOLS=1)
endif()
if(UVIM_ENABLE_TERMINAL_COLORS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_TERMINAL_COLORS=1)
endif()
if(UVIM_ENABLE_MARKDOWN_RENDER)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_MARKDOWN_RENDER=1)
endif()
if(UVIM_ENABLE_HEX_EDITOR)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_HEX_EDITOR=1)
endif()
if(UVIM_ENABLE_MODERN_KEYBINDINGS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_MODERN_KEYBINDINGS=1)
endif()
if(UVIM_ENABLE_MULTI_PANE_SPLITS)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_MULTI_PANE_SPLITS=1)
endif()
if(UVIM_ENABLE_PER_PANE_LSP)
    target_compile_definitions(uvim PRIVATE UVIM_ENABLE_PER_PANE_LSP=1)
endif()

# ============================================================================
# Unit Tests
# ============================================================================

if(UVIM_BUILD_TESTS)
    enable_testing()

    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
    )

    if(MSVC)
        # Prevent overriding the parent project's compiler/linker settings
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    endif()

    FetchContent_MakeAvailable(googletest)

    add_executable(state_machine_tests
        tests/state_machine_test.cpp
        tests/text_utils_test.cpp
    )
    uvim_enable_sanitizers(state_machine_tests)
    target_link_libraries(state_machine_tests
        GTest::gtest_main
        GTest::gmock
        fmt::fmt
        yyjson
    )
    target_include_directories(state_machine_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

    add_executable(structural_navigation_tests
        tests/structural_navigation_test.cpp
        src/structural_navigation.cpp
    )
    uvim_enable_sanitizers(structural_navigation_tests)
    target_link_libraries(structural_navigation_tests PRIVATE GTest::gtest_main)

    add_executable(mode_state_machine_tests
        tests/mode_state_machine_test.cpp
    )
    uvim_enable_sanitizers(mode_state_machine_tests)
    target_link_libraries(mode_state_machine_tests
        GTest::gtest_main
        GTest::gmock
        fmt::fmt
        yyjson
    )
    target_include_directories(mode_state_machine_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

    add_executable(constants_tests
        tests/constants_test.cpp
        src/config_parser.cpp
    )
    uvim_enable_sanitizers(constants_tests)
    target_link_libraries(constants_tests
        GTest::gtest_main
        GTest::gmock
        fmt::fmt
        yyjson
    )
    target_include_directories(constants_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

    add_executable(task_queue_tests
        tests/task_queue_test.cpp
        src/task_queue.cpp
        src/widgets/progress_bar.cpp
        src/widgets/picker_frame.cpp
        src/terminal.cpp
        src/theme.cpp
        src/config_parser.cpp
    )
    uvim_enable_sanitizers(task_queue_tests)
    target_link_libraries(task_queue_tests
        GTest::gtest_main
        Threads::Threads
    )
    target_include_directories(task_queue_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

    add_executable(uvim_config_deps_tests
        tests/uvim_config_deps_test.cpp
        src/uvim_config_deps.cpp
    )
    uvim_enable_sanitizers(uvim_config_deps_tests)
    target_link_libraries(uvim_config_deps_tests GTest::gtest_main)
    target_include_directories(uvim_config_deps_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

    add_executable(logging_tests
        tests/logging_test.cpp
    )
    uvim_enable_sanitizers(logging_tests)
    target_link_libraries(logging_tests
        GTest::gtest_main
        fmt::fmt
    )
    target_include_directories(logging_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_compile_definitions(logging_tests PRIVATE UVIM_DEBUG_LSP=1)

    set(UVIM_TEST_SOURCES
        ${UVIM_CORE_SOURCES}
        ${MODE_STATE_MACHINE_SOURCES}
        ${UVIM_OPTIONAL_FEATURE_SOURCES}
    )
    list(REMOVE_ITEM UVIM_TEST_SOURCES src/main.cpp)

    set(UVIM_REAL_MODE_TEST_FILES
        tests/editor_alternate_file_test.cpp
        tests/real_mode_debugger_test.cpp
        tests/real_mode_assembly_test.cpp
        tests/real_mode_browser_test.cpp
        tests/real_mode_function_browser_test.cpp
        tests/real_mode_clipboard_paste_test.cpp
        tests/real_mode_comment_test.cpp
        tests/real_mode_completion_format_test.cpp
        tests/real_mode_insert_test.cpp
        tests/real_mode_lsp_rename_test.cpp
        tests/real_mode_search_test.cpp
        tests/real_mode_substitute_test.cpp
        tests/real_mode_structural_navigation_test.cpp
        tests/real_mode_struct_size_test.cpp
        tests/real_mode_tool_popup_test.cpp
        tests/real_mode_transitions_test.cpp
        tests/real_mode_undo_test.cpp
        tests/real_mode_visual_text_object_test.cpp
        tests/editor_filetype_test.cpp
        tests/syntax_highlighter_test.cpp
        tests/js_ts_resolution_test.cpp
        tests/loc_count_test.cpp
    )
    if(UVIM_MINIMAL)
        set(UVIM_REAL_MODE_TEST_FILES
            tests/editor_alternate_file_test.cpp
            tests/real_mode_comment_test.cpp
            tests/real_mode_insert_test.cpp
            tests/real_mode_substitute_test.cpp
            tests/real_mode_structural_navigation_test.cpp
            tests/real_mode_undo_test.cpp
            tests/real_mode_visual_text_object_test.cpp
            tests/editor_filetype_test.cpp
            tests/js_ts_resolution_test.cpp
            tests/loc_count_test.cpp
        )
    endif()
    list(APPEND UVIM_REAL_MODE_TEST_FILES tests/editor_file_save_test.cpp)
    if(UVIM_ENABLE_CLANGD_LSP)
        list(APPEND UVIM_REAL_MODE_TEST_FILES
            tests/lsp_clangd_integration_test.cpp
            tests/lsp_async_test.cpp
        )
        add_executable(fake_lsp_server tests/fake_lsp_server.cpp)
        target_include_directories(fake_lsp_server PRIVATE ${CMAKE_SOURCE_DIR}/src)
        target_link_libraries(fake_lsp_server PRIVATE yyjson Threads::Threads)
    endif()
    if(UVIM_EMBEDDED_UI)
        list(APPEND UVIM_REAL_MODE_TEST_FILES tests/embedded_ui_test.cpp)
    endif()
    if(UVIM_ENABLE_ASM_VIEW)
        list(APPEND UVIM_REAL_MODE_TEST_FILES tests/assembly_view_test.cpp)
        add_executable(fake_assembly_compiler tests/fake_assembly_compiler.cpp)
        target_link_libraries(fake_assembly_compiler PRIVATE Threads::Threads)
    endif()
    if(UVIM_ENABLE_CSHARP_LSP)
        list(APPEND UVIM_REAL_MODE_TEST_FILES
            tests/lsp_csharp_integration_test.cpp
        )
    endif()
    if(UVIM_ENABLE_GIT_TOOLS)
        list(APPEND UVIM_REAL_MODE_TEST_FILES
            tests/git_commit_view_test.cpp
            tests/git_log_view_test.cpp
            tests/git_stage_layout_test.cpp
        )
    endif()

    add_executable(real_mode_transitions_tests
        ${UVIM_REAL_MODE_TEST_FILES}
        ${UVIM_TEST_SOURCES}
    )
    # CTest also exercises the configurator's build profiles.
    add_dependencies(real_mode_transitions_tests uvim-config)
    uvim_enable_sanitizers(real_mode_transitions_tests)
    target_link_libraries(real_mode_transitions_tests PRIVATE
        GTest::gtest_main
        GTest::gmock
        fmt::fmt
        yyjson
    )
    target_include_directories(real_mode_transitions_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_TESTING=1)
    if(UVIM_ENABLE_DEBUGGER)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_DEBUGGER=1)
    endif()
    if(UVIM_ENABLE_ASM_VIEW)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_ASM_VIEW=1)
        add_dependencies(real_mode_transitions_tests fake_assembly_compiler)
        target_compile_definitions(real_mode_transitions_tests PRIVATE
            UVIM_TEST_ASSEMBLY_COMPILER="$<TARGET_FILE:fake_assembly_compiler>")
    endif()
    target_compile_definitions(real_mode_transitions_tests PRIVATE
        UVIM_MLANG_SEMANTIC_TOKENS_DEFAULT=$<IF:$<BOOL:${UVIM_MLANG_SEMANTIC_TOKENS_DEFAULT}>,1,0>
    )
    if(_backend STREQUAL "WIN32")
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_TERMINAL_WIN32=1)
    else()
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_TERMINAL_POSIX=1)
    endif()
    target_link_libraries(real_mode_transitions_tests PRIVATE Threads::Threads)
    if(UVIM_ENABLE_ANY_LSP)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_CLANGD_LSP=1)
    endif()
    if(UVIM_ENABLE_CLANGD_LSP)
        add_dependencies(real_mode_transitions_tests fake_lsp_server)
        target_compile_definitions(real_mode_transitions_tests PRIVATE
            UVIM_TEST_LSP_SERVER="$<TARGET_FILE:fake_lsp_server>")
    endif()
    foreach(_uvim_lsp CLANGD ROBOT PYTHON MLANG HTML CSS JSON TS CSHARP)
        if(UVIM_ENABLE_${_uvim_lsp}_LSP)
            target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_${_uvim_lsp}_LSP=1)
        endif()
    endforeach()
    if(UVIM_ENABLE_ASM_DOCS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_ASM_DOCS=1)
    endif()
    if(UVIM_MINIMAL)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_MINIMAL=1)
    endif()
    if(UVIM_EMBEDDED_COLORS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_EMBEDDED_COLORS=1)
    endif()
    if(UVIM_EMBEDDED_UI)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_EMBEDDED_UI=1)
    endif()
    if(UVIM_ENABLE_BROWSER_TOOLS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_BROWSER_TOOLS=1)
    endif()
    if(UVIM_ENABLE_AUXILIARY_VIEWS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_AUXILIARY_VIEWS=1)
    endif()
    if(UVIM_ENABLE_GIT_TOOLS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_GIT_TOOLS=1)
    endif()
    if(UVIM_ENABLE_SEARCH_TOOLS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_SEARCH_TOOLS=1)
    endif()
    if(UVIM_ENABLE_SEARCH_TOOLS AND UVIM_ENABLE_RG_CACHE)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_RG_CACHE=1)
    endif()
    if(UVIM_ENABLE_COLOR_TOOLS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_COLOR_TOOLS=1)
    endif()
    if(UVIM_ENABLE_TERMINAL_COLORS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_TERMINAL_COLORS=1)
    endif()
    if(UVIM_ENABLE_MARKDOWN_RENDER)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_MARKDOWN_RENDER=1)
    endif()
    if(UVIM_ENABLE_HEX_EDITOR)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_HEX_EDITOR=1)
    endif()
    if(UVIM_ENABLE_SESSIONS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_SESSIONS=1)
    endif()
    if(UVIM_ENABLE_MODERN_KEYBINDINGS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_MODERN_KEYBINDINGS=1)
    endif()
    if(UVIM_ENABLE_MULTI_PANE_SPLITS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_MULTI_PANE_SPLITS=1)
    endif()
    if(UVIM_ENABLE_PER_PANE_LSP)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_PER_PANE_LSP=1)
    endif()
    if(UVIM_ENABLE_FORMATTERS)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_FORMATTERS=1)
    endif()
    if(UVIM_ENABLE_SYSTEM_CLIPBOARD)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_SYSTEM_CLIPBOARD=1)
    endif()
    if(UVIM_ENABLE_STRUCT_SIZE_POPUP)
        target_compile_definitions(real_mode_transitions_tests PRIVATE UVIM_ENABLE_STRUCT_SIZE_POPUP=1)
    endif()

    include(GoogleTest)
    gtest_discover_tests(state_machine_tests)
    gtest_discover_tests(structural_navigation_tests)
    gtest_discover_tests(mode_state_machine_tests)
    gtest_discover_tests(constants_tests)
    gtest_discover_tests(logging_tests)
    gtest_discover_tests(task_queue_tests)
    gtest_discover_tests(uvim_config_deps_tests)
    gtest_discover_tests(real_mode_transitions_tests)

    add_test(NAME debugger_build_profiles
        COMMAND ${CMAKE_COMMAND}
            "-DUVIM_CONFIG=$<TARGET_FILE:uvim-config>"
            "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/debugger profiles"
            -P ${CMAKE_SOURCE_DIR}/tests/debugger_build_profiles_test.cmake)

    add_test(NAME compiler_build_profiles
        COMMAND ${CMAKE_COMMAND}
            "-DUVIM_CONFIG=$<TARGET_FILE:uvim-config>"
            "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/compiler profiles"
            -P ${CMAKE_SOURCE_DIR}/tests/compiler_build_profiles_test.cmake)

    add_test(NAME assembly_build_profiles
        COMMAND ${CMAKE_COMMAND}
            "-DUVIM_CONFIG=$<TARGET_FILE:uvim-config>"
            "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/assembly profiles"
            -P ${CMAKE_SOURCE_DIR}/tests/assembly_build_profiles_test.cmake)

    add_test(NAME markdown_build_profiles
        COMMAND ${CMAKE_COMMAND}
            "-DUVIM_CONFIG=$<TARGET_FILE:uvim-config>"
            "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/markdown profiles"
            -P ${CMAKE_SOURCE_DIR}/tests/markdown_build_profiles_test.cmake)

    add_test(NAME hex_editor_build_profiles
        COMMAND ${CMAKE_COMMAND}
            "-DUVIM_CONFIG=$<TARGET_FILE:uvim-config>"
            "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/hex editor profiles"
            -P ${CMAKE_SOURCE_DIR}/tests/hex_editor_build_profiles_test.cmake)

    add_test(NAME session_build_profiles
        COMMAND ${CMAKE_COMMAND}
            "-DUVIM_CONFIG=$<TARGET_FILE:uvim-config>"
            "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/session profiles"
            -P ${CMAKE_SOURCE_DIR}/tests/session_build_profiles_test.cmake)

    # `uvim --version` must print the release version; release tags
    # (vMAJOR.MINOR.PATCH) are checked against it by the release scripts.
    string(REPLACE "." "\\." _uvim_version_regex "${UVIM_RELEASE_VERSION}")
    add_test(NAME uvim_version COMMAND uvim --version)
    set_tests_properties(uvim_version PROPERTIES
        PASS_REGULAR_EXPRESSION "^uvim ${_uvim_version_regex} \\(build [0-9]+\\)")

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND AND UVIM_ENABLE_SESSIONS)
        add_test(NAME named_sessions
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/named_sessions_test.py"
                "$<TARGET_FILE:uvim>" "$<BOOL:${UVIM_ENABLE_SYSTEM_CLIPBOARD}>"
        )
        set_tests_properties(named_sessions PROPERTIES TIMEOUT 60)
    endif()
    if(Python3_Interpreter_FOUND AND NOT UVIM_MINIMAL)
        if(UNIX)
            add_test(NAME release_gate
                COMMAND ${CMAKE_COMMAND}
                    "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                    "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/release_gate_test.py"
                    -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake)
            add_test(NAME npm_package
                COMMAND ${CMAKE_COMMAND}
                    "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                    "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/npm_package_test.py"
                    -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake)
        endif()
        add_test(NAME third_party_notices
            COMMAND ${CMAKE_COMMAND}
                "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/third_party_notices_test.py"
                -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake)
        add_test(NAME debugger_examples
            COMMAND ${CMAKE_COMMAND}
                "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/debugger_examples_test.py"
                -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake)
        add_test(NAME debugger_bridge
            COMMAND ${CMAKE_COMMAND}
                "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/debugger_bridge_test.py"
                -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake)
        add_test(
            NAME ci_build_warning_gate
            COMMAND ${CMAKE_COMMAND}
                "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/ci_build_test.py"
                -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake
        )
        add_test(
            NAME python_test_launcher
            COMMAND ${CMAKE_COMMAND}
                "-DTEST_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/python launcher regression"
                -P ${CMAKE_SOURCE_DIR}/tests/python_test_launcher_test.cmake
        )
        add_test(
            NAME mlang_lsp_scaffold_integration
            COMMAND ${CMAKE_COMMAND}
                "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/mlang_lsp_integration_test.py"
                -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake
        )
        if(Python3_VERSION VERSION_GREATER_EQUAL "3.9")
            add_test(
                NAME csharp_environment
                COMMAND ${CMAKE_COMMAND}
                    "-DUVIM_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}"
                    -DUVIM_PYTHON_MIN_VERSION=3.9
                    "-DUVIM_PYTHON_TEST=${CMAKE_SOURCE_DIR}/tests/csharp_env_test.py"
                    -P ${CMAKE_SOURCE_DIR}/tests/run_python_test.cmake
            )
        endif()
    endif()

    add_custom_target(check
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
        DEPENDS uvim uvim-config state_machine_tests structural_navigation_tests mode_state_machine_tests constants_tests logging_tests real_mode_transitions_tests
    )
endif()

if(UVIM_SUPPRESS_DEPENDENCY_WARNINGS)
    foreach(uvim_dependency IN ITEMS yyjson fmt gtest gtest_main gmock gmock_main)
        if(NOT TARGET ${uvim_dependency})
            continue()
        endif()
        # Quiet the library's own translation units, without weakening uvim's
        # warning flags. SYSTEM usage requirements quiet dependency headers in
        # our translation units too (MSVC uses /external:I for those paths).
        if(MSVC)
            target_compile_options(${uvim_dependency} PRIVATE /w)
        else()
            target_compile_options(${uvim_dependency} PRIVATE -w)
        endif()
        get_target_property(uvim_dependency_includes ${uvim_dependency}
            INTERFACE_INCLUDE_DIRECTORIES)
        if(uvim_dependency_includes)
            set_property(TARGET ${uvim_dependency} APPEND PROPERTY
                INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${uvim_dependency_includes}")
        endif()
    endforeach()
    if(MSVC)
        get_property(uvim_warning_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
        foreach(uvim_warning_target IN LISTS uvim_warning_targets)
            get_target_property(uvim_warning_target_type ${uvim_warning_target} TYPE)
            if(uvim_warning_target_type STREQUAL "EXECUTABLE")
                target_compile_options(${uvim_warning_target} PRIVATE /external:W0)
            endif()
        endforeach()
    endif()
endif()

# ============================================================================
# Install (binary only)
# ============================================================================
install(CODE "message(STATUS \"Installing uvim v${UVIM_RELEASE_VERSION} - build ${UVIM_VERSION_BUILD}\")"
    COMPONENT uvim
)
install(TARGETS uvim
    RUNTIME DESTINATION "${UVIM_INSTALL_BINDIR}"
    COMPONENT uvim
)

if(UVIM_ENABLE_SESSIONS)
    install(PROGRAMS "$<TARGET_FILE_DIR:uvim>/uvimserver"
        DESTINATION "${UVIM_INSTALL_BINDIR}"
        COMPONENT uvim
    )
endif()

if(MSVC AND UVIM_BUILD_TESTS)
    # Apply the same portable CRT policy to our tests and helper executables.
    # Dependency targets retain their own compiler settings.
    get_property(uvim_local_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(uvim_local_target IN LISTS uvim_local_targets)
        if(uvim_local_target MATCHES "_tests$|^fake_")
            target_compile_definitions(${uvim_local_target} PRIVATE
                _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
        endif()
    endforeach()
endif()

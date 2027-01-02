cmake_minimum_required(VERSION 3.28...4.3)

# The oldest macOS for the processors of Apple (also in Info.plist). Without it, BadZX would need the version of the Mac that builds it
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project("BadZX" C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# The C runtime goes inside the exe (/MT, /MTd in Debug), so the user doesn't have to install the Visual C++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Release: raise inlining from /Ob2 to /Ob3 (avoids the D9025 "overriding" warning)
string(REPLACE "/Ob2" "/Ob3" CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")

# Whole-program optimization (/GL at compile time, /LTCG at link time) for Release
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_ok OUTPUT ipo_msg LANGUAGES C)
if(ipo_ok)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
else()
    message(WARNING "LTO not supported: ${ipo_msg}")
endif()

# Optional knobs, driven from CMakePresets.json
set(BADZX_PGO "OFF" CACHE STRING "Profile-guided optimization: OFF, GEN or USE")
set_property(CACHE BADZX_PGO PROPERTY STRINGS OFF GEN USE)
set(BADZX_PGO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/pgo" CACHE PATH "Folder for the profile: BadZX.pgd and .pgc files, or a gcc folder with .gcda files")

# The emulated machine and the file reading, shared by BadZX and the test runner
set(badzx_core_sources
    src/base/code_page.c
    src/base/paths.c
    src/base/random.c
    src/base/file.c
    src/base/file_type.c
    src/base/archive.c
    src/app/test_list.c
    src/libs/miniz/miniz.c
    src/spectrum/spectrum.c
    src/spectrum/history/rzx.c
    src/spectrum/history/rzx_file.c
    src/spectrum/pokes.c
    src/spectrum/snapshots/snapshot.c
    src/spectrum/history/machine_state.c
    src/spectrum/history/rewind.c
    src/spectrum/snapshots/snapshot_sna.c
    src/spectrum/snapshots/snapshot_sem.c
    src/spectrum/snapshots/snapshot_sp.c
    src/spectrum/snapshots/snapshot_szx.c
    src/spectrum/snapshots/snapshot_z80.c
    src/spectrum/core/models.c
    src/spectrum/core/ula.c
    src/spectrum/core/memory.c
    src/spectrum/core/io.c
    src/spectrum/core/z80.c
    src/spectrum/core/beeper.c
    src/spectrum/debugger/debugger.c
    src/spectrum/debugger/disassembler.c
    src/spectrum/debugger/listing.c
    src/spectrum/debugger/memory_search.c
    src/spectrum/debugger/rom_names.c
    src/spectrum/devices/sound/ay_3_8912.c
    src/spectrum/devices/sound/dac.c
    src/spectrum/devices/disk/wd_1793.c
    src/spectrum/devices/disk/u_pd_765_a.c
    src/spectrum/devices/disk/u_pd_765_a_dsk.c
    src/spectrum/devices/disk/floppy_sound.c
    src/spectrum/devices/disk/divmmc.c
    src/spectrum/devices/disk/folder_card.c
    src/spectrum/devices/disk/sd_card.c
    src/spectrum/devices/tape/tape.c
    src/spectrum/devices/tape/tape_player.c
    src/spectrum/devices/tape/tape_saver.c
    src/spectrum/devices/tape/tape_ear_tracker.c
    src/spectrum/devices/tape/tape_pulses.c
    src/spectrum/devices/tape/tape_csw.c
    src/spectrum/devices/tape/tape_pzx.c
    src/spectrum/devices/tape/tape_wav.c
    src/spectrum/devices/input/joystick.c
    src/spectrum/devices/input/kempston_mouse.c
    src/spectrum/devices/input/key_matrix.c
    src/spectrum/devices/printer/zx_printer.c
)

if(WIN32)
    list(APPEND badzx_core_sources src/platform/platform_windows.c)
    set(badzx_resources src/resources/resources.rc)

    # The resource compiler doesn't notice a change in these files by itself: the textures must match texture_atlas.h and texture_fonts_2x.h, and the shaders and snapshots the code
    file(GLOB badzx_shaders_and_snapshots CONFIGURE_DEPENDS src/resources/shaders/* src/resources/snapshots/*)
    set_property(SOURCE src/resources/resources.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/images/texture.png;${CMAKE_CURRENT_SOURCE_DIR}/src/resources/images/texture_2x.png;${CMAKE_CURRENT_SOURCE_DIR}/src/resources/images/icon/badzx.ico;${CMAKE_CURRENT_SOURCE_DIR}/src/resources/images/icon/badzx.png;${badzx_shaders_and_snapshots}")
else()
    list(APPEND badzx_core_sources src/platform/platform_posix.c)

    if(APPLE)
        # Dates, names of files, message box and sleep in platform_posix.c
        set(badzx_core_libraries "-framework CoreFoundation" "-framework IOKit")
    endif()

    # The files of resources.rc go in a C file, made again when one of them changes
    set(badzx_resources "${CMAKE_CURRENT_BINARY_DIR}/embedded_resources.c")
    set(badzx_rc_file "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/resources.rc")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${badzx_rc_file}")

    set(badzx_resource_files "")
    file(STRINGS "${badzx_rc_file}" lines REGEX "^IDR_")
    foreach(line IN LISTS lines)
        string(REGEX MATCH "\"([^\"]+)\"" quoted "${line}")
        list(APPEND badzx_resource_files "src/resources/${CMAKE_MATCH_1}")
    endforeach()
    list(REMOVE_DUPLICATES badzx_resource_files)

    add_custom_command(OUTPUT "${badzx_resources}"
        COMMAND ${CMAKE_COMMAND} "-DRC_FILE=${badzx_rc_file}" "-DOUTPUT=${badzx_resources}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_resources.cmake"
        DEPENDS cmake/embed_resources.cmake "${badzx_rc_file}" ${badzx_resource_files}
        VERBATIM
    )
endif()

# The windows, the OpenGL contexts, the keyboard and the mouse
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
# On Linux only X11, which also works in a Wayland session: Wayland doesn't tell nor change the position of the windows
set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
if(APPLE)
    enable_language(OBJC) # GLFW and window_macos.m
endif()
add_subdirectory(src/libs/glfw EXCLUDE_FROM_ALL)

if(WIN32)
    set(badzx_system_sources src/app/entry.c src/input/game_controller.c src/platform/window_windows.c src/platform/http_client_windows.c src/platform/local_socket_windows.c src/libs/hidapi/windows/hid.c)
else()
    set(badzx_system_sources src/app/entry_posix.c src/input/game_controller_glfw.c src/platform/local_socket_posix.c)
endif()

add_executable(BadZX
WIN32
    ${badzx_system_sources}
    src/app/main.c
    src/app/main_rzx.c
    src/app/settings.c
    src/app/app.c
    src/app/app_input.c
    src/app/pgo_train.c
    src/app/measure.c
    src/app/debug_server.c
    src/video/shaders.c
    src/video/textures.c
    src/video/display.c
    src/audio/audio.c
    src/input/keyboard.c
    src/app/shortcuts.c
    src/video/screenshot.c
    src/input/basic_keys.c
    src/app/jobs.c
    src/games/game_database.c
    src/games/game_lookup.c
    src/games/game_names.c
    src/base/md5.c
    src/libs/cJSON/cJSON.c
    src/libs/glad/src/gl.c
    src/libs/sqlite/sqlite3.c
    src/libs/stb/stb_image.h
    src/libs/miniaudio/miniaudio.c
    ${badzx_resources}
    src/ui/ui_main.c
    src/ui/widgets/ui_window.c
    src/ui/widgets/ui_rect.c
    src/ui/widgets/ui_text.c
    src/ui/widgets/ui_text_glyphs.c
    src/ui/widgets/ui_dropdown.c
    src/ui/widgets/ui_edit.c
    src/ui/widgets/ui_hex_edit.c
    src/ui/widgets/ui_focus.c
    src/ui/widgets/ui_game_pictures.c
    src/ui/ui_theme.c
    src/ui/widgets/ui_button.c
    src/ui/widgets/ui_check.c
    src/ui/widgets/ui_collapsible.c
    src/ui/widgets/ui_scrollbar.c
    src/ui/widgets/ui_table.c
    src/ui/widgets/ui_list.c
    src/ui/widgets/ui_line.c
    src/ui/ui_actions.c
    src/ui/ui_actions_files.c
    src/ui/widgets/ui_slider.c
    src/ui/windows/ui_window_top_menu.c
    src/ui/windows/ui_window_settings.c
    src/ui/settings/ui_settings_model.c
    src/ui/settings/ui_settings_divmmc.c
    src/ui/settings/ui_settings_display.c
    src/ui/settings/ui_settings_online.c
    src/ui/settings/ui_settings_quirks.c
    src/ui/settings/ui_settings_joystick.c
    src/ui/settings/ui_settings_shortcuts.c
    src/ui/windows/ui_window_optimal_refresh_rate.c
    src/ui/windows/ui_window_edit_model.c
    src/ui/windows/ui_window_error.c
    src/ui/windows/ui_window_card_manager.c
    src/ui/windows/ui_window_printer.c
    src/ui/windows/ui_window_choose_game.c
    src/ui/windows/ui_window_confirm.c
    src/ui/windows/ui_window_about.c
    src/ui/windows/ui_window_screenshot.c
    src/ui/windows/ui_window_keyboard.c
    src/ui/windows/ui_window_basic_keys.c
    src/ui/windows/ui_window_open_file.c
    src/ui/windows/ui_window_tape_manager.c
    src/ui/settings/ui_tape_options.c
    src/ui/windows/ui_window_notification.c
    src/ui/windows/ui_window_context_menu.c
    src/ui/windows/ui_debugger_memory.c
    src/ui/windows/ui_window_debugger.c
    src/ui/windows/ui_window_memory_search.c
    src/ui/windows/ui_window_disk_manager.c
    src/ui/windows/ui_window_sound_manager.c
    src/ui/settings/ui_sound_options.c
    src/ui/windows/ui_window_rzx_manager.c
    src/ui/windows/ui_window_rewind.c
    src/ui/widgets/ui_pictures.c
    src/ui/windows/ui_window_pokes.c
    ${badzx_core_sources}
)

set(badzx_include_directories
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}/src/base
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/src/video
    ${CMAKE_CURRENT_SOURCE_DIR}/src/audio
    ${CMAKE_CURRENT_SOURCE_DIR}/src/input
    ${CMAKE_CURRENT_SOURCE_DIR}/src/games
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/widgets
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/windows
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/settings
    ${CMAKE_CURRENT_SOURCE_DIR}/src/resources
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/hidapi
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/hidapi/windows
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/cJSON
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/glad/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/stb
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/miniaudio
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/miniz
    ${CMAKE_CURRENT_SOURCE_DIR}/src/libs/sqlite
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/snapshots
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/history
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/debugger
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/devices/tape
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/devices/disk
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/devices/sound
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/devices/input
    ${CMAKE_CURRENT_SOURCE_DIR}/src/spectrum/devices/printer
)

target_include_directories(BadZX PRIVATE ${badzx_include_directories})

if(MSVC)
    get_target_property(badzx_sources BadZX SOURCES)
    list(FILTER badzx_sources INCLUDE REGEX "\\.c$")

    # /W4 for BadZX's own code; the bundled libraries in src/libs keep the compiler default.
    set(badzx_own_sources ${badzx_sources})
    list(FILTER badzx_own_sources EXCLUDE REGEX "^src/libs/")
    set_source_files_properties(${badzx_own_sources} PROPERTIES COMPILE_OPTIONS "/W4")

    # AVX2 is the minimum CPU for every file except entry.c: it holds main and checks the CPU at startup,
    # so it must run on any x64 CPU to show an error message instead of crashing.
    list(FILTER badzx_sources EXCLUDE REGEX "^src/app/entry\\.c$")
    set_property(SOURCE ${badzx_sources} APPEND PROPERTY COMPILE_OPTIONS "/arch:AVX2")

    # SQLite: flexible array members without elements, on purpose
    set_property(SOURCE src/libs/sqlite/sqlite3.c APPEND PROPERTY COMPILE_OPTIONS "/wd4815")
endif()

set(badzx_compile_definitions
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS     # standard C fopen/strcpy on purpose
    MINIZ_NO_ZLIB_APIS          # the tinfl and tdefl functions are enough (zip reading, RZX packing)
    $<$<AND:$<CONFIG:Debug>,$<C_COMPILER_ID:MSVC>>:_CRTDBG_MAP_ALLOC>
)

target_compile_definitions(BadZX PRIVATE ${badzx_compile_definitions})

# The options that SQLite recommends, without what BadZX doesn't use. No temporary files, and each connection is only used by one thread at a time
set_property(SOURCE src/libs/sqlite/sqlite3.c APPEND PROPERTY COMPILE_DEFINITIONS
    SQLITE_THREADSAFE=2
    SQLITE_TEMP_STORE=3
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_DQS=0
    SQLITE_MAX_EXPR_DEPTH=0
    SQLITE_LIKE_DOESNT_MATCH_BLOBS
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_OMIT_SHARED_CACHE
)

if(MSVC)
    target_compile_options(BadZX PRIVATE
        $<$<CONFIG:Release>:/Gy>   # function-level linking
        $<$<CONFIG:Release>:/Gw>   # global data optimization
    )

    if(BADZX_PGO STREQUAL "GEN")
        file(MAKE_DIRECTORY "${BADZX_PGO_DIR}")
        target_link_options(BadZX PRIVATE
            $<$<CONFIG:Release>:/GENPROFILE:PGD=${BADZX_PGO_DIR}/BadZX.pgd>)
    elseif(BADZX_PGO STREQUAL "USE")
        target_link_options(BadZX PRIVATE
            $<$<CONFIG:Release>:/USEPROFILE:PGD=${BADZX_PGO_DIR}/BadZX.pgd>)
    endif()
endif()

# The one of macOS, with Clang, is trained on Linux (tools/pgo_macos.sh): its profile follows the source, not the processor, and it's in the repository
if(CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT BADZX_PGO STREQUAL "OFF")
    set(badzx_profile_file "${CMAKE_CURRENT_SOURCE_DIR}/tools/pgo_macos.profdata")

    if(BADZX_PGO STREQUAL "GEN")
        # The name of the files with the counters comes from LLVM_PROFILE_FILE
        set(badzx_pgo_options -fprofile-instr-generate -fprofile-update=atomic)
    else()
        # The functions that changed after the training are optimized without it
        set(badzx_pgo_options "-fprofile-instr-use=${badzx_profile_file}" -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${badzx_profile_file}")
    endif()

    target_compile_options(BadZX PRIVATE "$<$<COMPILE_LANGUAGE:C>:${badzx_pgo_options}>")
    target_link_options(BadZX PRIVATE ${badzx_pgo_options})
endif()

# The one of Linux, with GCC (tools/pgo_linux.sh)
if(NOT MSVC AND NOT CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT BADZX_PGO STREQUAL "OFF")
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")
        message(FATAL_ERROR "BADZX_PGO needs MSVC, GCC or Clang")
    endif()

    # The names of the files of the profile have the path of the object files, without the build folder: it's different in GEN and USE
    set(badzx_profile_dir "${BADZX_PGO_DIR}/gcc")
    set(badzx_pgo_options "-fprofile-prefix-path=${CMAKE_BINARY_DIR}")

    if(BADZX_PGO STREQUAL "GEN")
        # Atomic: there are several threads
        list(APPEND badzx_pgo_options "-fprofile-generate=${badzx_profile_dir}" -fprofile-update=prefer-atomic)
    else()
        # Without the profile, GCC would only warn
        file(GLOB badzx_profile_files "${badzx_profile_dir}/*.gcda")
        if(NOT badzx_profile_files)
            message(FATAL_ERROR "There is no profile in ${badzx_profile_dir}: train the GEN build first")
        endif()
        list(APPEND badzx_pgo_options "-fprofile-use=${badzx_profile_dir}")
    endif()

    target_compile_options(BadZX PRIVATE ${badzx_pgo_options})
    target_link_options(BadZX PRIVATE ${badzx_pgo_options})
endif()

if(WIN32)
    target_link_libraries(BadZX PRIVATE glfw XInput cfgmgr32 winhttp ws2_32)
    # The C runtime calls main, as on the other systems, instead of the WinMain of the programs without a console
    target_link_options(BadZX PRIVATE /ENTRY:mainCRTStartup)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(BadZX PRIVATE glfw Threads::Threads ${CMAKE_DL_LIBS} m ${badzx_core_libraries})

    if(APPLE)
        target_sources(BadZX PRIVATE src/platform/window_macos.m src/platform/http_client_macos.m)
        set_source_files_properties(src/platform/window_macos.m src/platform/http_client_macos.m PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
        target_link_libraries(BadZX PRIVATE "-framework Cocoa" "-framework OpenGL")
    else()
        find_package(X11 REQUIRED)
        target_sources(BadZX PRIVATE src/platform/window_x11.c src/platform/http_client_linux.c)
        target_link_libraries(BadZX PRIVATE X11::X11)
    endif()

    # The TZX blocks and the states that need nothing aren't in the switches, and the windows leave out their last fields
    get_target_property(badzx_own_sources BadZX SOURCES)
    list(FILTER badzx_own_sources INCLUDE REGEX "^src/.*\\.c$")
    list(FILTER badzx_own_sources EXCLUDE REGEX "^src/libs/")
    set_source_files_properties(${badzx_own_sources} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wno-switch;-Wno-missing-field-initializers")

    # Without the warnings of stb_image.h, which is all in a header
    target_include_directories(BadZX SYSTEM PRIVATE src/libs/stb)

    # POSIX functions with -std=c17
    target_compile_definitions(BadZX PRIVATE _DEFAULT_SOURCE)

    # Required on x64, as in Windows. Not in entry_posix.c, which checks it, nor to train for the Mac, which has the code in plain C of ula.c
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64" AND NOT (CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT BADZX_PGO STREQUAL "OFF"))
        get_target_property(badzx_avx2_sources BadZX SOURCES)
        list(FILTER badzx_avx2_sources INCLUDE REGEX "\\.c$")
        list(FILTER badzx_avx2_sources EXCLUDE REGEX "^src/app/entry_posix\\.c$")
        set_property(SOURCE ${badzx_avx2_sources} APPEND PROPERTY COMPILE_OPTIONS "-mavx2")
    endif()
endif()

# The manual goes next to the exe, where the Help command looks for it
add_custom_target(manual
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/docs/manual.html" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/docs/images" "${CMAKE_CURRENT_BINARY_DIR}/images"
    VERBATIM
)
add_dependencies(BadZX manual)

# Headless test runner (tools/test_runner): only built on request, with --target test_runner
add_executable(test_runner EXCLUDE_FROM_ALL
    tools/test_runner/test_runner.c
    ${badzx_resources}
    ${badzx_core_sources}
)

target_include_directories(test_runner PRIVATE ${badzx_include_directories})
target_compile_definitions(test_runner PRIVATE ${badzx_compile_definitions})

if(MSVC)
    set_property(SOURCE tools/test_runner/test_runner.c APPEND PROPERTY COMPILE_OPTIONS "/W4" "/arch:AVX2")
else()
    # The TZX blocks and the states that need nothing aren't in the switches
    set(badzx_core_own_sources ${badzx_core_sources} tools/test_runner/test_runner.c)
    list(FILTER badzx_core_own_sources EXCLUDE REGEX "^src/libs/")
    set_property(SOURCE ${badzx_core_own_sources} APPEND PROPERTY COMPILE_OPTIONS "-Wall;-Wextra;-Wno-switch")

    # Required on x64, as in Windows
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
        target_compile_options(test_runner PRIVATE -mavx2)
    endif()

    # POSIX functions with -std=c17
    target_compile_definitions(test_runner PRIVATE _DEFAULT_SOURCE)

    find_package(Threads REQUIRED)
    target_link_libraries(test_runner PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m ${badzx_core_libraries})
endif()

# A few tests with files of the repository, whose screens must be the same on every system
add_custom_target(quick_check
    COMMAND ${CMAKE_COMMAND} "-DRUNNER=$<TARGET_FILE:test_runner>" "-DRESOURCES=${CMAKE_CURRENT_SOURCE_DIR}/src/resources" "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/quick_check" -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_runner/quick_check.cmake"
    USES_TERMINAL
    VERBATIM
)
add_dependencies(quick_check test_runner)

# Atlas builder (tools/atlas_builder): --target texture_atlas makes the two textures and their headers from src/resources/images/atlas and src/resources/fonts
add_executable(atlas_builder EXCLUDE_FROM_ALL
    tools/atlas_builder/atlas_builder.c
    src/libs/miniz/miniz.c
)

target_include_directories(atlas_builder PRIVATE ${badzx_include_directories})
target_compile_definitions(atlas_builder PRIVATE ${badzx_compile_definitions})

if(MSVC)
    set_property(SOURCE tools/atlas_builder/atlas_builder.c APPEND PROPERTY COMPILE_OPTIONS "/W4")
endif()

add_custom_target(texture_atlas
    COMMAND atlas_builder "${CMAKE_CURRENT_SOURCE_DIR}/src/resources"
    VERBATIM
)

# Linux: the launcher's window, input, renderer and screens (docs/linux-port.md, phase 3), built
# from the same src/app and src/ui sources as Windows. Their Windows surface (src/linux/win32) is
# implemented by real ports: Direct2D and DirectWrite on Impeller (GPU: Vulkan, else OpenGL),
# WIC on image_codec (src/linux/gfx) and the window manager on SDL3 (src/linux/window).
include(cmake/Sources.cmake)

# Impeller (the renderer, text included), Clipper2 (path booleans), fontconfig and FreeType (fonts).
pkg_check_modules(LAUNCHME_FONT_DEPS REQUIRED IMPORTED_TARGET fontconfig freetype2)

set(LAUNCHME_WIN32_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/src/linux/win32" "${CMAKE_CURRENT_SOURCE_DIR}/src/linux/win32/lower")

# Direct2D, DirectWrite, WIC and COM's basics.
file(GLOB LAUNCHME_GFX_SOURCES CONFIGURE_DEPENDS
    src/linux/gfx/d2d_*.cpp src/linux/gfx/dwrite_*.cpp src/linux/gfx/wic_*.cpp src/linux/gfx/com_*.cpp)
add_library(launchme_gfx STATIC ${LAUNCHME_GFX_SOURCES})
launchme_target_defaults(launchme_gfx)
target_include_directories(launchme_gfx PUBLIC ${LAUNCHME_WIN32_INCLUDES})
target_link_libraries(launchme_gfx PUBLIC launchme_core)
if(APPLE)
    include(cmake/MacRender.cmake)
else()
    include(cmake/Impeller.cmake)
endif()

# The window manager, input, clipboard, timers and the shell calls, on SDL3.
file(GLOB LAUNCHME_WINDOW_SOURCES CONFIGURE_DEPENDS src/linux/window/*.cpp)
if(APPLE) # Metal layers in place of Vulkan and OpenGL.
    list(FILTER LAUNCHME_WINDOW_SOURCES EXCLUDE REGEX "/gpu\\.cpp$")
    list(APPEND LAUNCHME_WINDOW_SOURCES src/mac/window/gpu_mac.cpp)
endif()
add_library(launchme_window STATIC ${LAUNCHME_WINDOW_SOURCES})
launchme_target_defaults(launchme_window)
target_include_directories(launchme_window PUBLIC ${LAUNCHME_WIN32_INCLUDES})
target_include_directories(launchme_window PRIVATE "${SDL3_INCLUDE_DIR}")
target_link_libraries(launchme_window PUBLIC launchme_gfx "${SDL3_LIBRARY}")

# Every app and UI source the Windows build compiles, but the Windows-only ones, which have Linux
# counterparts listed after them.
set(LAUNCHME_UI_SOURCES ${LAUNCHME_APP_SOURCES})
list(FILTER LAUNCHME_UI_SOURCES INCLUDE REGEX "^src/(app|ui)/")
set(LAUNCHME_UI_WINDOWS_ONLY src/ui/browser_window.cpp src/ui/web_window.cpp src/ui/web_window_paint.cpp src/ui/overlay_window.cpp)
list(REMOVE_ITEM LAUNCHME_UI_SOURCES ${LAUNCHME_UI_WINDOWS_ONLY})
list(APPEND LAUNCHME_UI_SOURCES src/ui/browser_window_linux.cpp src/ui/overlay_window_linux.cpp)
# Shared sources the app needs that the core does not build yet.
set(LAUNCHME_UI_SHARED ${LAUNCHME_APP_SOURCES})
list(FILTER LAUNCHME_UI_SHARED EXCLUDE REGEX "^src/(app|ui)/")
list(REMOVE_ITEM LAUNCHME_UI_SHARED ${LAUNCHME_CORE_SOURCES})
list(FILTER LAUNCHME_UI_SHARED EXCLUDE REGEX "_windows\\.cpp$|_wic\\.cpp$|http_winhttp\\.cpp$|/etw_access\\.cpp$")
list(REMOVE_ITEM LAUNCHME_UI_SHARED
    src/platform/memory_usage.cpp        # memory_usage_linux.cpp
    src/platform/frame_clock.cpp         # frame_clock_linux.cpp
    src/platform/layered_surface.cpp     # layered_surface_linux.cpp: no layered windows (overlay_window_linux.cpp)
    src/platform/game_overlay_monitor.cpp # game_overlay_monitor_linux.cpp
    src/platform/frame_limiter.cpp       # frame_limiter_linux.cpp
    src/platform/steam_downloads.cpp     # steam_downloads_linux.cpp
    src/platform/power.cpp               # power_linux.cpp
    src/platform/discord.cpp             # discord_linux.cpp
    src/platform/file_dialog.cpp)        # file_dialog_linux.cpp
list(APPEND LAUNCHME_UI_SHARED src/platform/pdf_pages_linux.cpp src/platform/screen_capture_linux.cpp src/platform/clip_recorder_linux.cpp src/platform/etw_access_linux.cpp src/platform/frame_limiter_linux.cpp src/platform/frame_clock_linux.cpp src/platform/file_dialog_linux.cpp src/platform/layered_surface_linux.cpp)
if(APPLE)
    list(REMOVE_ITEM LAUNCHME_UI_SHARED src/platform/pdf_pages_linux.cpp src/platform/screen_capture_linux.cpp)
    list(APPEND LAUNCHME_UI_SHARED src/mac/pdf_pages_mac.cpp src/mac/screen_capture_mac.cpp)
endif()
message(STATUS "Linux app: shared sources outside the core: ${LAUNCHME_UI_SHARED}")

function(launchme_ui_library name)
    add_library(${name} STATIC ${LAUNCHME_UI_SOURCES} ${LAUNCHME_UI_SHARED} ${ARGN})
    launchme_target_defaults(${name})
    target_include_directories(${name} BEFORE PUBLIC ${LAUNCHME_WIN32_INCLUDES})
    target_include_directories(${name} PRIVATE "${SDL3_INCLUDE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(${name} PUBLIC launchme_window launchme_gfx launchme_core)
    if(APPLE)
        # As the Windows build does. Clang takes only the first -include as precompiled, so the
        # compatibility header launchme_target_defaults includes goes into it.
        get_target_property(_options ${name} COMPILE_OPTIONS)
        list(FIND _options "-include" _at)
        if(_at GREATER -1)
            list(REMOVE_AT _options ${_at})
            list(REMOVE_AT _options ${_at})
            set_target_properties(${name} PROPERTIES COMPILE_OPTIONS "${_options}")
        endif()
        target_precompile_headers(${name} PRIVATE src/platform/crt_compat.hpp src/app/launcher.hpp)
    endif()
endfunction()
launchme_ui_library(launchme_ui)
if(BUILD_TESTING)
    # Shared tests that use the window layer's types (messages, Direct2D geometry).
    function(launchme_ui_test name test)
        add_executable(${name} tests/${name}.cpp)
        launchme_target_defaults(${name})
        target_include_directories(${name} PRIVATE "${SDL3_INCLUDE_DIR}")
        target_link_libraries(${name} PRIVATE launchme_ui)
        add_test(NAME ${test} COMMAND ${name})
    endfunction()
    launchme_ui_test(library_preview_tests library_preview_lifecycle)
    launchme_ui_test(settings_navigation_tests settings_navigation_and_artwork_viewport)
    launchme_ui_test(worker_messages_tests worker_message_ownership_and_cleanup)
endif()
# The interface tests (tests/launcher_screens.cpp, launcher_ui_tests.cpp, *_ui_cases.hpp), run by hand: with
# LAUNCHME_UI_CAPTURE_DIR they write what each screen looks like as PNGs.
option(LAUNCHME_UI_TESTS "Build launcher_screens" OFF)
if(LAUNCHME_UI_TESTS)
    launchme_ui_library(launchme_ui_for_tests)
    target_compile_definitions(launchme_ui_for_tests PUBLIC LAUNCHME_UI_TEST)
    add_executable(launcher_screens tests/launcher_screens.cpp tests/launcher_ui_tests.cpp installer/ui/setup_screen.cpp)
    launchme_target_defaults(launcher_screens)
    target_compile_definitions(launcher_screens PRIVATE LAUNCHME_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_include_directories(launcher_screens PRIVATE "${SDL3_INCLUDE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(launcher_screens PRIVATE launchme_ui_for_tests)
    companion_embedding_assets(launcher_screens)
    target_link_libraries(launcher_screens PRIVATE launchme_companion_resources)
    launchme_impeller_assets(launcher_screens)
endif()

add_executable(launchme src/main.cpp)
launchme_target_defaults(launchme)
target_link_libraries(launchme PRIVATE launchme_ui)
launchme_impeller_assets(launchme)
# Companion: ONNX Runtime and the model next to it ($ORIGIN), her pictures inside (as companion.rc on Windows).
companion_embedding_assets(launchme)
target_link_libraries(launchme PRIVATE launchme_companion_resources)
# Beside the program, as the Windows build places them: the music themes and the studio logos.
file(GLOB LAUNCHME_STUDIO_LOGOS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/studios/*.png")
file(GLOB LAUNCHME_PLATFORM_LOGOS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/platforms/*.png")
file(GLOB LAUNCHME_SYSTEM_LOGOS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/systems/*.png") # Emulacja's system logos (res/systems/README.txt).
file(GLOB LAUNCHME_AVATARS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/avatars/*.png") # Profiles' pictures (res/avatars/LICENSE.txt).
file(GLOB LAUNCHME_CASE_FRONTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/cases/*.png") # Półka's case fronts (MIT, res/cases/LICENSE.txt).
set(LAUNCHME_THEMES "${CMAKE_CURRENT_SOURCE_DIR}/res/HorizonsTheme.mp3" "${CMAKE_CURRENT_SOURCE_DIR}/res/ExploratorySilenceTheme.mp3"
    "${CMAKE_CURRENT_SOURCE_DIR}/res/QuietExplorationTheme.mp3"
    "${CMAKE_CURRENT_SOURCE_DIR}/res/achievement.mp3") # And the achievement card's sound.
file(GLOB LAUNCHME_UISFX CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/uisfx/minimal/*.mp3") # Interface sounds (UI SFX, CC0).
# The icon font standing in for Segoe Fluent Icons (tools/linux/make-icon-font.sh, Fluent UI System Icons, MIT).
file(GLOB LAUNCHME_LEXEND CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/Lexend-*.ttf")
set(LAUNCHME_FONTS "${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/launchme-icons.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/launchme-icons-LICENSE.txt"
    ${LAUNCHME_LEXEND} "${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/Lexend-OFL.txt" # Lexend: Google Fonts, SIL OFL.
    "${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/phosphor-LICENSE.txt" # The line icons compiled in (src/ui/phosphor_icons.cpp), MIT.
    "${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/controllercons-LICENSE.txt") # The controllers (src/ui/controller_icons.cpp), SIL OFL.
file(GLOB LAUNCHME_SAVE_RESUME_GAMES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/save_resume/games/*.json")
add_custom_target(launchme_assets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/assets/studios" "${CMAKE_CURRENT_BINARY_DIR}/assets/platforms" "${CMAKE_CURRENT_BINARY_DIR}/assets/fonts"
            "${CMAKE_CURRENT_BINARY_DIR}/assets/cases" "${CMAKE_CURRENT_BINARY_DIR}/assets/systems" "${CMAKE_CURRENT_BINARY_DIR}/assets/avatars" "${CMAKE_CURRENT_BINARY_DIR}/assets/uisfx/minimal"
            "${CMAKE_CURRENT_BINARY_DIR}/assets/save_resume"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_THEMES} "${CMAKE_CURRENT_BINARY_DIR}/assets/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_UISFX} "${CMAKE_CURRENT_BINARY_DIR}/assets/uisfx/minimal/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/res/uisfx/LICENSE.txt" "${CMAKE_CURRENT_BINARY_DIR}/assets/uisfx/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_STUDIO_LOGOS} "${CMAKE_CURRENT_BINARY_DIR}/assets/studios/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_PLATFORM_LOGOS} "${CMAKE_CURRENT_BINARY_DIR}/assets/platforms/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_CASE_FRONTS} "${CMAKE_CURRENT_SOURCE_DIR}/res/cases/LICENSE.txt" "${CMAKE_CURRENT_BINARY_DIR}/assets/cases/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_SYSTEM_LOGOS} "${CMAKE_CURRENT_SOURCE_DIR}/res/systems/README.txt" "${CMAKE_CURRENT_BINARY_DIR}/assets/systems/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_AVATARS} "${CMAKE_CURRENT_SOURCE_DIR}/res/avatars/LICENSE.txt" "${CMAKE_CURRENT_BINARY_DIR}/assets/avatars/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LAUNCHME_FONTS} "${CMAKE_CURRENT_BINARY_DIR}/assets/fonts/"
    COMMAND ${CMAKE_COMMAND} "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/res/save_resume/games" "-DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/assets/save_resume/catalog.json" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildSaveResumeCatalog.cmake"
    DEPENDS ${LAUNCHME_THEMES} ${LAUNCHME_UISFX} "${CMAKE_CURRENT_SOURCE_DIR}/res/uisfx/LICENSE.txt" ${LAUNCHME_STUDIO_LOGOS} ${LAUNCHME_PLATFORM_LOGOS} ${LAUNCHME_CASE_FRONTS} ${LAUNCHME_SYSTEM_LOGOS} ${LAUNCHME_AVATARS} ${LAUNCHME_FONTS} ${LAUNCHME_SAVE_RESUME_GAMES} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildSaveResumeCatalog.cmake" VERBATIM)
add_dependencies(launchme launchme_assets)
if(APPLE)
    include(cmake/OpenBNet.cmake) # Battle.net, with a Rust of 1.92 or newer.
    # The reader window: a WKWebView in a program of its own, next to the launcher.
    add_executable(launchme-browser src/mac/browser/browser_main.mm)
    target_compile_features(launchme-browser PRIVATE cxx_std_20)
    target_compile_options(launchme-browser PRIVATE -Wall -Wextra -fobjc-arc)
    target_link_libraries(launchme-browser PRIVATE "-framework AppKit" "-framework WebKit")
    add_dependencies(launchme launchme-browser)
endif()

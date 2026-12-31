# Linux build (docs/linux-port.md). Included from the top-level CMakeLists.txt instead of the
# Windows build: the shared core (library scanning, stores, network, companion, i18n), the tests
# that cover it and the launcher itself (cmake/LinuxApp.cmake).

# A program given to others does not carry the build folder's path (__FILE__, debug information).
add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=")

include(FetchContent)
# Strict ISO C++: GNU mode predefines the macro `unix`, which the companion code uses as a name.
set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
if(APPLE)
    include(cmake/MacDeps.cmake)
endif()
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
find_package(ICU REQUIRED COMPONENTS uc i18n)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
if(NOT APPLE)
    pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
endif()
find_package(CURL REQUIRED)
if(NOT APPLE)
    find_path(SDL3_INCLUDE_DIR SDL3/SDL.h REQUIRED)
    find_library(SDL3_LIBRARY NAMES SDL3 REQUIRED)
endif()

set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(INSTALL_PROJECT OFF CACHE BOOL "" FORCE)
FetchContent_Declare(miniz GIT_REPOSITORY https://github.com/richgel999/miniz.git
    GIT_TAG 174573d60290f447c13a2b1b3405de2b96e27d6c)
FetchContent_MakeAvailable(miniz)
include(cmake/QrCode.cmake)

set(LAUNCHME_I18N_SOURCES src/i18n/i18n.cpp src/i18n/strings_en.cpp src/i18n/strings_pt_br.cpp src/i18n/strings_es.cpp src/i18n/strings_de.cpp src/i18n/strings_fr.cpp)

function(launchme_target_defaults name)
    target_compile_features(${name} PRIVATE cxx_std_20)
    # Partial aggregate initialisation ({200}) is the codebase's style.
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-missing-field-initializers -finput-charset=UTF-8
        -include "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/crt_compat.hpp")
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
endfunction()

# Keep version bumps local to diagnostics instead of rebuilding every object and test.
set_property(SOURCE src/platform/version_linux.cpp APPEND PROPERTY COMPILE_DEFINITIONS LAUNCHME_VERSION="${LAUNCHME_VERSION}")

# The core sources ported so far; each moves here once it builds and its tests pass on Linux.
set(LAUNCHME_CORE_SOURCES
    src/platform/version_linux.cpp
    ${LAUNCHME_I18N_SOURCES}
    src/artwork/background_focus.cpp
    src/artwork/battlenet_art.cpp
    src/artwork/block_compression.cpp
    src/artwork/bulk_covers.cpp
    src/artwork/cover_cache.cpp
    src/artwork/app_art.cpp
    src/artwork/download_art.cpp
    src/artwork/esde_art.cpp
    src/artwork/failure_cache.cpp
    src/artwork/gog_art.cpp
    src/artwork/identified_artwork.cpp
    src/artwork/steamgriddb_search.cpp
    src/friends/friend_networks.cpp
    src/friends/steam_friends.cpp
    src/library/achievement_history.cpp
    src/library/earned_achievements.cpp
    src/library/past_games.cpp
    src/library/romm.cpp
    src/library/binary_kv.cpp
    src/library/collections.cpp
    src/library/drm_free_titles.cpp
    src/library/local_achievements.cpp
    src/library/emulation_scan.cpp
    src/library/emulation_bios.cpp
    src/library/emulation_bios_known.cpp
    src/library/disc_identity.cpp
    src/library/setup_installer.cpp
    src/library/xbox_runtime.cpp
    src/platform/linux_sandbox.cpp
    src/library/emulators.cpp
    src/library/esde_gamelist.cpp
    src/library/game_index.cpp
    src/library/play_next.cpp
    src/library/game_mods.cpp
    src/library/recommended_mods.cpp
    src/library/emulator_mods.cpp
    src/library/emulator_mods_switch.cpp
    src/library/emulator_mods_cemu.cpp
    src/library/emulator_patches.cpp
    src/library/game_mods_install.cpp
    src/library/recomp_catalog.cpp
    src/library/recomp_media.cpp
    src/library/recomp_manifest.cpp
    src/library/xex_achievements.cpp
    src/library/recomp_achievements.cpp
    src/library/nxnative.cpp
    src/library/mac_build.cpp
    src/library/unpack.cpp
    src/platform/helper_process.cpp
    src/platform/recomp_channel_unix.cpp
    src/library/game_mods_sources.cpp
    src/library/game_index_service.cpp
    src/library/game_index_sources.cpp
    src/library/game_ratings.cpp
    src/library/metadata_overrides.cpp
    src/library/organization.cpp
    src/library/owned_games.cpp
    src/library/play_journal.cpp
    src/library/play_recap.cpp
    src/library/rawg.cpp
    src/library/screenscraper.cpp
    src/library/screenscraper_config.cpp
    src/library/shortcuts.cpp
    src/library/screenshots.cpp
    src/library/steam.cpp
    src/library/steam_achievements.cpp
    src/library/steam_appinfo.cpp
    src/library/steam_owned.cpp
    src/library/steam_soundtracks.cpp
    src/library/steam_stats.cpp
    src/library/system_requirements.cpp
    src/library/metadata_sources.cpp
    src/library/metadata_databases.cpp
    src/library/hardware_rating.cpp
    src/platform/hardware_profile.cpp
    src/platform/handheld.cpp
    src/library/steam_sync_state.cpp
    src/library/steam_tags_builtin.cpp
    src/library/store_adapter.cpp
    src/library/studios.cpp
    src/library/ubisoft.cpp
    src/library/ubisoft_vdat.cpp
    src/library/ubisoft_prefix.cpp
    src/library/ubisoft_catalog.cpp
    src/library/versions.cpp
    src/library/storage.cpp
    src/library/game_serials.cpp
    src/library/save_snapshots.cpp
    src/library/save_resume.cpp
    src/library/save_resume_decoders.cpp
    src/library/save_resume_synopsis.cpp
    src/model/launch_options_catalog.cpp
    src/model/launch_variables.cpp
    src/model/launch_autocomplete.cpp
    src/library/emulator_saves.cpp
    src/library/view_options.cpp
    src/library/smart_filter.cpp
    src/library/visibility.cpp
    src/net/companion.cpp
    src/net/companion_chats.cpp
    src/net/companion_cognition.cpp
    src/net/companion_events.cpp
    src/net/companion_feed_social.cpp
    src/net/companion_lines.cpp
    src/net/companion_links.cpp
    src/net/discord_page.cpp
    src/net/discord_presence.cpp
    src/net/web_address.cpp
    src/net/companion_memory.cpp
    src/net/companion_mind.cpp
    src/net/companion_mind_appraisal.cpp
    src/net/companion_mind_life.cpp
    src/net/companion_mind_store.cpp
    src/net/companion_mind_turns.cpp
    src/net/companion_mind_workspace.cpp
    src/net/companion_photos.cpp
    src/net/companion_prompt.cpp
    src/net/companion_prompt_character.cpp
    src/net/companion_providers.cpp
    src/net/companion_reply.cpp
    src/net/companion_semantic.cpp
    src/net/companion_social.cpp
    src/net/companion_tools.cpp
    src/net/companion_prompt_brief.cpp
    src/net/companion_stream.cpp
    src/net/ollama.cpp
    src/net/companion_transport.cpp
    src/net/companion_weather.cpp
    src/net/elevenlabs.cpp
    src/net/http.cpp
    src/net/http_curl.cpp
    src/net/http_download.cpp
    src/net/json.cpp
    src/net/protondb.cpp
    src/net/pcgamingwiki.cpp
    src/net/compat_intel.cpp
    src/net/sunshine.cpp
    src/net/steam_upcoming.cpp
    src/net/web_search.cpp
    src/platform/hashing.cpp
    src/platform/moonlight.cpp
    src/platform/screen_ocr_linux.cpp
    src/platform/library_state.cpp
    src/platform/launch_scripts.cpp
    src/platform/cooling.cpp
    src/platform/gpu_profiles.cpp
    src/platform/fullscreen_compat.cpp
    src/platform/lossless_scaling.cpp
    src/platform/lossless_profiles.cpp
    src/platform/lossless_engine.cpp
    src/platform/lossless_host.cpp
    src/platform/steam_screenshot_add.cpp
    src/platform/overlay_keys.cpp
    src/platform/game_hud.cpp
    src/platform/protected_file.cpp
    src/platform/zip_archive.cpp
    src/platform/password_crypto.cpp
    src/platform/profile_transfer.cpp
    src/platform/profile_transfer_apply.cpp
    src/platform/unicode_text.cpp
    src/platform/user_config.cpp
    src/platform/user_config_save.cpp
    src/platform/profiles.cpp
    src/platform/settings_owner.cpp
    src/platform/theme_preset.cpp
    src/plugins/achievements.cpp
    src/plugins/catalogue.cpp
    src/plugins/game_mods.cpp
    src/plugins/host_requests.cpp
    src/plugins/manager.cpp
    src/plugins/manifest.cpp
    src/plugins/package.cpp
    src/store/ea_account.cpp
    src/store/epic_api.cpp
    src/store/epic_service.cpp
    src/store/epic_vault.cpp
    src/store/game_details.cpp
    src/store/gog_api.cpp
    src/store/gog_config.cpp
    src/store/gog_install.cpp
    src/store/store_updates.cpp
    src/store/gog_service.cpp
    src/store/gog_vault.cpp
    src/store/itch.cpp
    src/store/itch_install.cpp
    src/store/nintendo_trailer.cpp
    src/store/steam_app_match.cpp
    src/store/steam_screenshots.cpp
    src/store/steam_trailer.cpp
    src/store/launchers.cpp
    src/store/web_import.cpp)
set(LAUNCHME_CORE_LIBS miniz launchme_qrcodegen Threads::Threads ICU::uc ICU::i18n OpenSSL::Crypto $<$<NOT:$<BOOL:${APPLE}>>:PkgConfig::LIBSECRET> CURL::libcurl)

# Sources ported per area (docs/linux-port.md, phase 1). Each block is edited by one piece of
# work at a time; keep additions (and its find_package/pkg_check_modules and
# list(APPEND LAUNCHME_CORE_LIBS ...) lines) inside its own block.

# Processes: launching games and store clients, suspending them, /proc.
set(LAUNCHME_LINUX_PROCESS_SOURCES
    src/library/steam_accounts.cpp
    src/library/steam_registry.cpp
    src/library/steam_game_config.cpp
    src/store/epic_extras.cpp
    src/store/epic_legendary.cpp
    src/store/cloud_saves.cpp
    src/net/limit_tunnel.cpp
    src/store/gog_cloud_saves.cpp
    src/store/gog_install_native.cpp
    src/store/gog_comet.cpp
    src/store/gog_galaxy_service.cpp
    src/platform/game_activity.cpp
    src/platform/game_overlay_monitor_linux.cpp
    src/platform/launch.cpp
    src/platform/hdr_display.cpp
    src/platform/display_mode.cpp
    src/platform/system_theme.cpp
    src/library/game_log.cpp
    src/library/launch_diagnosis.cpp
    src/platform/proc_fs.cpp
    src/platform/process_freeze.cpp
    src/platform/game_pause.cpp
    src/platform/page_file.cpp
    src/platform/game_memory.cpp
    src/platform/process_spawn.cpp
)

# Image decoding and encoding (WIC on Windows).
set(LAUNCHME_LINUX_IMAGE_SOURCES
    src/artwork/image_codec_linux.cpp
    src/artwork/animated_image.cpp
    src/artwork/animated_image_webp.cpp
    src/artwork/image_compact.cpp
    src/artwork/screenscraper_art.cpp
    src/artwork/steamgriddb.cpp
    src/artwork/text_crop.cpp
    src/library/custom_games.cpp
    src/library/apps.cpp
    src/library/app_marks.cpp
    src/library/description_translation.cpp
    src/library/litedb_v7.cpp
    src/library/playnite_import.cpp
    src/library/foreign_games.cpp
    src/net/companion_feed.cpp
    src/net/glance.cpp
    src/net/promos.cpp
    src/net/audioloader.cpp
)
# Codecs: libpng, libjpeg-turbo, libwebp. Feeds: expat (in place of XmlLite).
pkg_check_modules(LAUNCHME_IMAGE_LIBS REQUIRED IMPORTED_TARGET libpng libwebp libwebpdemux expat)
list(APPEND LAUNCHME_CORE_LIBS PkgConfig::LAUNCHME_IMAGE_LIBS)
# TurboJPEG 3 (tj3* API): the system's when it is new enough (Arch, Fedora, SteamOS), else the pinned
# release built statically (Ubuntu 24.04 and Debian 12 ship 2.1).
pkg_check_modules(LAUNCHME_TURBOJPEG IMPORTED_TARGET libturbojpeg>=3.0)
if(LAUNCHME_TURBOJPEG_FOUND)
    list(APPEND LAUNCHME_CORE_LIBS PkgConfig::LAUNCHME_TURBOJPEG)
else()
    include(ExternalProject)
    set(LAUNCHME_TURBOJPEG_PREFIX "${CMAKE_BINARY_DIR}/turbojpeg")
    ExternalProject_Add(launchme_turbojpeg_build
        URL https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.1.2/libjpeg-turbo-3.1.2.tar.gz
        URL_HASH SHA256=8f0012234b464ce50890c490f18194f913a7b1f4e6a03d6644179fa0f867d0cf
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=${LAUNCHME_TURBOJPEG_PREFIX} -DCMAKE_INSTALL_LIBDIR=lib
            -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TURBOJPEG=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        BUILD_BYPRODUCTS "${LAUNCHME_TURBOJPEG_PREFIX}/lib/libturbojpeg.a")
    file(MAKE_DIRECTORY "${LAUNCHME_TURBOJPEG_PREFIX}/include")
    add_library(launchme_turbojpeg STATIC IMPORTED GLOBAL)
    set_target_properties(launchme_turbojpeg PROPERTIES IMPORTED_LOCATION "${LAUNCHME_TURBOJPEG_PREFIX}/lib/libturbojpeg.a"
        INTERFACE_INCLUDE_DIRECTORIES "${LAUNCHME_TURBOJPEG_PREFIX}/include")
    add_dependencies(launchme_turbojpeg launchme_turbojpeg_build)
    list(APPEND LAUNCHME_CORE_LIBS launchme_turbojpeg)
endif()

# Sockets, folders and files.
set(LAUNCHME_LINUX_FILES_SOURCES
    src/library/drm_free.cpp
    src/library/pe_version.cpp
    src/net/phone_access.cpp
    src/net/phone_live.cpp
    src/net/remote_server.cpp
    src/net/lan_transfer_crypto.cpp
    src/net/lan_transfer.cpp
    src/net/second_screen.cpp
    src/net/web_socket.cpp
    src/platform/file_listing.cpp
    src/net/companion_backup.cpp
    src/platform/steam_library_sync.cpp
)

# Game store discovery on Linux (Steam, Heroic, Lutris, Prism Launcher, ...).
set(LAUNCHME_LINUX_STORE_SOURCES
    src/library/battlenet.cpp
    src/library/openbnet.cpp
    src/library/heroic.cpp
    src/library/lutris.cpp
    src/library/multimc.cpp
    src/library/pc_platforms.cpp
)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
list(APPEND LAUNCHME_CORE_LIBS PkgConfig::SQLITE3)

# Companion assets and embeddings, updater.
set(LAUNCHME_LINUX_COMPANION_SOURCES
    src/net/companion_characters.cpp
    src/net/companion_assets.cpp
    src/net/companion_embeddings.cpp
    src/platform/embedded_resources.cpp
    src/platform/updater.cpp
)
# ONNX Runtime (Linux x64), sentencepiece, SQLite and the model, pinned as on Windows.
include(cmake/CompanionEmbeddings.cmake)
# Her characters (generated/companion_manifest.inc) as the Windows build makes them; her pictures
# in launchme_companion_resources (embedded_resources::find), linked only where they are shown.
set(LAUNCHME_RES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/res")
include(cmake/CompanionManifest.cmake)
include(cmake/CompanionResources.cmake)
add_library(launchme_companion_manifest INTERFACE)
target_include_directories(launchme_companion_manifest INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")
list(APPEND LAUNCHME_CORE_LIBS companion_ort companion_sqlite sentencepiece-static launchme_companion_manifest)

# System services: memory, sensors, power, Discord, downloads.
set(LAUNCHME_LINUX_SERVICE_SOURCES
    src/platform/discord_linux.cpp
    src/platform/memory_usage_linux.cpp
    src/platform/performance.cpp
    src/platform/power_linux.cpp
    src/platform/power_plan.cpp
    src/platform/power_plan_linux.cpp
    src/platform/achievement_card_linux.cpp
    src/platform/radios_linux.cpp
    src/platform/wifi.cpp
    src/platform/sensors.cpp
    src/platform/sensors_linux.cpp
    src/platform/steam_downloads_linux.cpp
    src/platform/nfc_reader_linux.cpp
)
# GDBus for systemd-logind (power_linux.cpp); dlopen for NVML (sensors_linux.cpp).
if(NOT APPLE)
    pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
    list(APPEND LAUNCHME_CORE_LIBS PkgConfig::GIO)
endif()
list(APPEND LAUNCHME_CORE_LIBS ${CMAKE_DL_LIBS})

# Audio and video: playback, FLAC, system volume, trailers.
set(LAUNCHME_LINUX_MEDIA_SOURCES
    src/platform/audio.cpp
    src/platform/audio_sdl.cpp
    src/platform/audio_stream_ffmpeg.cpp
    src/platform/flac.cpp
    src/platform/flac_ffmpeg.cpp
    src/platform/film_writer_ffmpeg.cpp
    src/platform/system_audio_pulse.cpp
    src/platform/video_player_ffmpeg.cpp
    src/platform/volume_monitor.cpp
    src/platform/media_session_linux.cpp
    src/platform/media_publisher_linux.cpp
)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswresample libswscale)
if(NOT APPLE)
    pkg_check_modules(LIBPULSE REQUIRED IMPORTED_TARGET libpulse)
    list(APPEND LAUNCHME_CORE_LIBS PkgConfig::LIBPULSE)
endif()
if(NOT SDL3_INCLUDE_DIR IN_LIST CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES) # -I/usr/include would break #include_next.
    set_property(SOURCE src/platform/audio_sdl.cpp src/platform/video_player_ffmpeg.cpp src/platform/system_theme.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${SDL3_INCLUDE_DIR}")
endif()
list(APPEND LAUNCHME_CORE_LIBS PkgConfig::FFMPEG "${SDL3_LIBRARY}")

# Game controllers: gamepads, Steam Controller, Bluetooth, device service.
set(LAUNCHME_LINUX_CONTROLLER_SOURCES
    src/platform/bluetooth_controllers_linux.cpp
    src/platform/bluez.cpp
    src/platform/device_service.cpp
    src/platform/device_service_linux.cpp
    src/platform/dualsense_bridge.cpp
    src/platform/dualsense_bridge_linux.cpp
    src/platform/dualsense_output.cpp
    src/dualsense_bridge/dualsense_effects.cpp
    src/net/dsx_udp_server.cpp
    src/platform/game_controllers.cpp
    src/platform/game_controllers_linux.cpp
    src/platform/linux_hid.cpp
    src/platform/steam_controller.cpp
    src/platform/steam_controller_linux.cpp
)
if(NOT APPLE)
    pkg_check_modules(LIBSYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
    list(APPEND LAUNCHME_CORE_LIBS PkgConfig::LIBSYSTEMD)
endif()
if(NOT SDL3_INCLUDE_DIR IN_LIST CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES) # -I/usr/include would break #include_next.
    set_property(SOURCE src/platform/game_controllers_linux.cpp src/platform/steam_controller_linux.cpp
        APPEND PROPERTY INCLUDE_DIRECTORIES "${SDL3_INCLUDE_DIR}")
endif()
list(APPEND LAUNCHME_CORE_LIBS "${SDL3_LIBRARY}")

if(NOT APPLE) # macOS: src/mac/window_focus_mac.mm.
    list(APPEND LAUNCHME_LINUX_PROCESS_SOURCES src/platform/window_focus_linux.cpp)
endif()
list(APPEND LAUNCHME_CORE_SOURCES ${LAUNCHME_LINUX_PROCESS_SOURCES} ${LAUNCHME_LINUX_IMAGE_SOURCES}
    ${LAUNCHME_LINUX_FILES_SOURCES} ${LAUNCHME_LINUX_STORE_SOURCES} ${LAUNCHME_LINUX_COMPANION_SOURCES}
    ${LAUNCHME_LINUX_SERVICE_SOURCES} ${LAUNCHME_LINUX_MEDIA_SOURCES} ${LAUNCHME_LINUX_CONTROLLER_SOURCES})

if(APPLE)
    include(cmake/MacCore.cmake) # The macOS sources in place of the Linux-only ones.
endif()
add_library(launchme_core STATIC ${LAUNCHME_CORE_SOURCES})
launchme_target_defaults(launchme_core)
target_compile_definitions(launchme_core PRIVATE LAUNCHME_SAVE_RESUME_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/res/save_resume/games")
target_include_directories(launchme_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(launchme_core PUBLIC ${LAUNCHME_CORE_LIBS})
get_target_property(miniz_includes miniz INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(miniz PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${miniz_includes}")

# The launcher itself: window, input, renderer and every screen (phase 3).
option(LAUNCHME_APP "Build the launcher itself, not only the core and its tests" ON)
if(LAUNCHME_APP)
    include(cmake/LinuxApp.cmake)
endif()
include(cmake/DualSenseBridge.cmake)

# Same signature as the Windows build's helper (the WIN32 flag is ignored).
function(launchme_executable name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "WIN32" "TEST" "SOURCES;LIBS;DEFINES")
    set(sources ${ARG_SOURCES})
    list(REMOVE_ITEM sources ${LAUNCHME_CORE_SOURCES})
    add_executable(${name} ${sources})
    launchme_target_defaults(${name})
    # Tests' Win32 helpers (GetCurrentProcessId, Sleep, ...): tests/linux_compat/Windows.h.
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_compat")
    target_compile_definitions(${name} PRIVATE ${ARG_DEFINES})
    target_link_libraries(${name} PRIVATE launchme_core ${ARG_LIBS})
    if(ARG_TEST)
        add_test(NAME ${ARG_TEST} COMMAND ${name})
    endif()
endfunction()

if(BUILD_TESTING)
    launchme_executable(profiles_tests TEST profiles_and_child_rules SOURCES tests/profiles_tests.cpp)
    launchme_executable(user_settings_tests TEST drawer_appearance_settings SOURCES tests/user_settings_tests.cpp)
    launchme_executable(i18n_tests TEST polish_english_translations SOURCES tests/i18n_tests.cpp
        DEFINES LAUNCHME_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    launchme_executable(game_fps_tests TEST game_fps_history_and_overlay_bar SOURCES tests/game_fps_tests.cpp)
    launchme_executable(game_hud_tests TEST game_hud_readings_off_windows SOURCES tests/game_hud_tests.cpp)
    launchme_executable(profile_transfer_tests TEST profile_export_import SOURCES tests/profile_transfer_tests.cpp)
    launchme_executable(playnite_import_tests TEST playnite_library_import SOURCES tests/playnite_import_tests.cpp
        DEFINES LAUNCHME_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    launchme_executable(failure_cache_tests TEST persistent_artwork_failure_cache SOURCES tests/failure_cache_tests.cpp)
    launchme_executable(gpu_profiles_tests TEST graphics_card_profiles SOURCES tests/gpu_profiles_tests.cpp)
    launchme_executable(fullscreen_compat_tests TEST exclusive_fullscreen_and_its_repair SOURCES tests/fullscreen_compat_tests.cpp)
    launchme_executable(lossless_scaling_tests TEST lossless_scaling_shortcut_and_steps SOURCES tests/lossless_scaling_tests.cpp)
    launchme_executable(overlay_keys_tests TEST overlay_keys_over_a_game SOURCES tests/overlay_keys_tests.cpp)
    launchme_executable(launch_scripts_tests TEST launch_scripts_before_after_game SOURCES tests/launch_scripts_tests.cpp)
    launchme_executable(game_mods_tests TEST game_mods_install_and_detection SOURCES tests/game_mods_tests.cpp)
    launchme_executable(nfc_tests TEST nfc_uid_parsing_and_state SOURCES tests/nfc_tests.cpp)
    launchme_executable(protondb_tests TEST protondb_and_steam_deck_ratings SOURCES tests/protondb_tests.cpp)
    launchme_executable(system_requirements_tests TEST system_requirements_and_hardware_ratings SOURCES tests/system_requirements_tests.cpp)
    launchme_executable(metadata_sources_tests TEST metadata_sources SOURCES tests/metadata_sources_tests.cpp)
    launchme_executable(emulator_saves_tests TEST emulator_save_folders SOURCES tests/emulator_saves_tests.cpp)
    launchme_executable(limit_tunnel_tests TEST download_speed_limit SOURCES tests/limit_tunnel_tests.cpp)
    launchme_executable(cloud_saves_tests TEST store_cloud_saves SOURCES tests/cloud_saves_tests.cpp)
    launchme_executable(save_snapshots_tests TEST save_snapshots SOURCES tests/save_snapshots_tests.cpp)
    launchme_executable(save_resume_tests TEST save_resume_readers SOURCES tests/save_resume_tests.cpp)
    launchme_executable(launch_autocomplete_tests TEST launch_options_autocomplete_and_dll_toggles SOURCES tests/launch_autocomplete_tests.cpp)
    launchme_executable(plugin_catalogue_tests TEST plugin_catalogue_requests_and_mods SOURCES tests/plugin_catalogue_tests.cpp)
    launchme_executable(description_translation_tests TEST description_translation SOURCES tests/description_translation_tests.cpp)
    launchme_executable(ludusavi_tests TEST ludusavi_save_backups SOURCES tests/ludusavi_tests.cpp src/library/ludusavi.cpp src/platform/helper_process.cpp)
    launchme_executable(controller_models_tests TEST controller_picture_classification SOURCES tests/controller_models_tests.cpp)
    if(NOT APPLE)
    # Exercise a private socketpair as the kernel end of the USB/IP session. No root, devices or system service.
    add_executable(dualsense_usbip_tests tests/dualsense_usbip_tests.cpp
        src/dualsense_bridge/usbip_device_linux.cpp src/dualsense_bridge/bridge_protocol.cpp
        src/dualsense_bridge/dualsense_effects.cpp
        ${LAUNCHME_VDS_DIR}/src/vds_protocol.cc ${LAUNCHME_VDS_DIR}/src/vds_log.cc)
    target_compile_features(dualsense_usbip_tests PRIVATE cxx_std_20)
    target_include_directories(dualsense_usbip_tests PRIVATE ${LAUNCHME_VDS_DIR}/include ${LAUNCHME_VDS_DIR}/src
        src/dualsense_bridge ${LAUNCHME_OPUS_INCLUDE})
    target_link_libraries(dualsense_usbip_tests PRIVATE opus Threads::Threads)
    add_test(NAME dualsense_usbip_virtual_device COMMAND dualsense_usbip_tests)
    set_tests_properties(dualsense_usbip_virtual_device PROPERTIES TIMEOUT 10)
    endif()
    launchme_executable(dualsense_bridge_tests TEST dualsense_bridge_plan_protocol_and_offer SOURCES tests/dualsense_bridge_tests.cpp src/dualsense_bridge/bridge_protocol.cpp)
    launchme_executable(profile_data_tests TEST play_journal_achievement_history_and_playtime SOURCES tests/profile_data_tests.cpp)
    launchme_executable(local_achievements_tests TEST local_achievements SOURCES tests/local_achievements_tests.cpp)
    launchme_executable(recomp_achievements_tests TEST recomp_achievements_xex_toml_and_channel SOURCES tests/recomp_achievements_tests.cpp src/library/recomp_install.cpp src/library/nxnative_build.cpp src/platform/helper_process.cpp)
    launchme_executable(earned_achievements_tests TEST earned_achievements_lasting_copy SOURCES tests/earned_achievements_tests.cpp)
    launchme_executable(visibility_tests TEST steam_visibility SOURCES tests/visibility_tests.cpp)
    launchme_executable(scheme_tests TEST light_interface_colours SOURCES tests/scheme_tests.cpp)
    target_include_directories(scheme_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/linux/win32")
    launchme_executable(ink_bounds_tests TEST logo_ink_bounds SOURCES tests/ink_bounds_tests.cpp)
    launchme_executable(media_relief_tests TEST media_relief SOURCES tests/media_relief_tests.cpp)
    launchme_executable(box3d_tests TEST carton_wear_shape SOURCES tests/box3d_tests.cpp src/ui/box3d_model.cpp)
    launchme_executable(shortcuts_tests TEST steam_nonsteam_shortcuts SOURCES tests/shortcuts_tests.cpp src/platform/game_shortcuts.cpp)
    launchme_executable(category_menu_tests TEST long_collection_menu SOURCES tests/category_menu_tests.cpp)
    launchme_executable(search_tests TEST live_library_search SOURCES tests/search_tests.cpp)
    launchme_executable(smart_filter_tests TEST smart_collections_and_advanced_filter SOURCES tests/smart_filter_tests.cpp)
    launchme_executable(retry_policy_tests TEST artwork_retry_backoff SOURCES tests/retry_policy_tests.cpp)
    launchme_executable(lru_cache_tests TEST artwork_memory_lru SOURCES tests/lru_cache_tests.cpp)
    launchme_executable(sparse_slots_tests TEST picture_slots_of_a_long_library SOURCES tests/sparse_slots_tests.cpp)
    launchme_executable(background_work_tests TEST owned_background_workers SOURCES tests/background_work_tests.cpp)
    launchme_executable(screensaver_tests TEST screensaver_idle_playlist_and_input SOURCES tests/screensaver_tests.cpp)
    launchme_executable(sound_packs_tests TEST custom_ui_sound_sets SOURCES tests/sound_packs_tests.cpp)
    launchme_executable(navigation_sound_tests TEST navigation_sound_runs_and_edges SOURCES tests/navigation_sound_tests.cpp)
    launchme_executable(input_gesture_tests TEST guide_start_hold_gestures SOURCES tests/input_gesture_tests.cpp)

    # Tests per area, as their sources are ported (same areas as above).
    # Processes:
    launchme_executable(game_session_tests TEST game_session_music_lifecycle
        SOURCES tests/game_session_tests.cpp src/platform/game_activity.cpp src/platform/process_freeze.cpp src/platform/game_pause.cpp src/platform/game_memory.cpp)
    launchme_executable(process_linux_tests TEST linux_launch_job_and_steam_registry SOURCES tests/process_linux_tests.cpp)
    launchme_executable(steam_game_config_tests TEST steam_game_proton_settings SOURCES tests/steam_game_config_tests.cpp)

    # Images:
    launchme_executable(text_crop_tests TEST text_aware_crop SOURCES tests/text_crop_tests.cpp)
    launchme_executable(low_memory_tests TEST low_memory_block_compression SOURCES tests/low_memory_tests.cpp)
    launchme_executable(glance_tests TEST glance_sources_and_cache SOURCES tests/glance_tests.cpp)
    launchme_executable(handheld_tests TEST handheld_detection SOURCES tests/handheld_tests.cpp)
    launchme_executable(image_validation_tests TEST controller_png_transparency SOURCES tests/image_validation_tests.cpp)
    launchme_executable(background_art_tests TEST background_art_and_trailer_match SOURCES tests/background_art_tests.cpp)
    launchme_executable(steamgriddb_tests TEST steamgriddb_browser_and_selection SOURCES tests/steamgriddb_tests.cpp)
    launchme_executable(animated_image_tests TEST animated_artwork SOURCES tests/animated_image_tests.cpp)
    launchme_executable(identified_artwork_tests TEST rawg_identification_missing_artwork SOURCES tests/identified_artwork_tests.cpp)
    launchme_executable(companion_feed_tests TEST companion_feed_publication_and_archive SOURCES tests/companion_feed_tests.cpp)
    launchme_executable(download_art_tests TEST download_artwork_sources_and_cache SOURCES tests/download_art_tests.cpp)
    launchme_executable(downloads_telemetry_tests TEST downloads_telemetry_and_storage SOURCES tests/downloads_telemetry_tests.cpp)
    launchme_executable(launch_diagnosis_tests TEST launch_diagnosis_and_log_redaction SOURCES tests/launch_diagnosis_tests.cpp)
    launchme_executable(pcgamingwiki_tests TEST pcgamingwiki_facts_and_cache SOURCES tests/pcgamingwiki_tests.cpp)
    launchme_executable(setup_installer_tests TEST setup_installer_classification_and_diff SOURCES tests/setup_installer_tests.cpp)
    launchme_executable(emulation_bios_tests TEST emulation_bios_index_and_rules SOURCES tests/emulation_bios_tests.cpp)
    launchme_executable(emulation_intros_tests TEST emulation_intros_resolution SOURCES tests/emulation_intros_tests.cpp)
    launchme_executable(disc_identity_tests TEST disc_identity_iso9660_and_sfo SOURCES tests/disc_identity_tests.cpp)
    launchme_executable(compat_intel_tests TEST compat_intel_known_fixes_and_anticheat SOURCES tests/compat_intel_tests.cpp)
    launchme_executable(linux_sandbox_tests TEST linux_sandbox_bwrap_args SOURCES tests/linux_sandbox_tests.cpp)
    launchme_executable(xbox_runtime_tests TEST xbox_nexus_runtime_provisioning SOURCES tests/xbox_runtime_tests.cpp)
    launchme_executable(sunshine_tests TEST sunshine_apollo_sync_and_auth SOURCES tests/sunshine_tests.cpp)
    launchme_executable(moonlight_tests TEST moonlight_client_cli_and_wol SOURCES tests/moonlight_tests.cpp)
    launchme_executable(translator_tests TEST screen_translator_plugin_and_sdk6 SOURCES tests/translator_tests.cpp plugins/translator/translator.cpp plugins/translator/service.cpp)
    launchme_executable(itch_tests TEST itch_store_api_and_uploads SOURCES tests/itch_tests.cpp)
    launchme_executable(bulk_covers_tests TEST bulk_covers_missing_only_and_limits SOURCES tests/bulk_covers_tests.cpp)
    # GCC's -Wdangling-pointer misreads braced lists passed by value in these tests' conditions.
    set_source_files_properties(tests/glance_tests.cpp tests/identified_artwork_tests.cpp PROPERTIES COMPILE_OPTIONS -Wno-dangling-pointer)

    # Files and sockets:
    launchme_executable(wifi_tests TEST wifi_strength SOURCES tests/wifi_tests.cpp)
    launchme_executable(power_plan_tests TEST power_plan_and_drawer_page SOURCES tests/power_plan_tests.cpp)
    launchme_executable(phone_live_tests TEST phone_live_pages SOURCES tests/phone_live_tests.cpp)
    launchme_executable(phone_access_tests TEST phone_pairing_and_keys SOURCES tests/phone_access_tests.cpp)
    launchme_executable(remote_server_tests TEST remote_server_parsing_and_loopback SOURCES tests/remote_server_tests.cpp)
    launchme_executable(lan_transfer_tests TEST lan_profile_transfer_crypto_and_loopback SOURCES tests/lan_transfer_tests.cpp)
    launchme_executable(second_screen_tests TEST second_screen_frames_and_touches SOURCES tests/second_screen_tests.cpp)
    launchme_executable(file_listing_tests TEST file_browser_listing_and_drives SOURCES tests/file_listing_tests.cpp)
    launchme_executable(change_watch_tests TEST folder_change_notifications SOURCES tests/change_watch_tests.cpp)
    launchme_executable(pe_version_tests TEST pe_version_resources SOURCES tests/pe_version_tests.cpp)
    launchme_executable(steam_library_sync_tests TEST steam_library_sync_outbox SOURCES tests/steam_library_sync_tests.cpp)
    find_program(LAUNCHME_NODE_EXECUTABLE node)
    if(LAUNCHME_NODE_EXECUTABLE)
        add_test(NAME steam_library_sync_bridge COMMAND "${LAUNCHME_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/steam_library_bridge_tests.mjs")
    endif()

    # Stores:
    launchme_executable(linux_stores_tests TEST linux_heroic_lutris_prism_libraries SOURCES tests/linux_stores_tests.cpp)
    launchme_executable(pc_platforms_tests TEST native_pc_platform_libraries SOURCES tests/pc_platforms_tests.cpp)
    launchme_executable(battlenet_tests TEST battlenet_local_installation_lifecycle SOURCES tests/battlenet_tests.cpp)
    launchme_executable(ubisoft_tests TEST ubisoft_connect_client_library SOURCES tests/ubisoft_tests.cpp)
    launchme_executable(store_import_tests TEST ea_battlenet_website_imports SOURCES tests/store_import_tests.cpp)
    launchme_executable(store_art_tests TEST store_own_artwork SOURCES tests/store_art_tests.cpp)
    launchme_executable(owned_games_tests TEST steam_app_names SOURCES tests/owned_games_tests.cpp)
    launchme_executable(steam_owned_tests TEST steam_client_owned_library SOURCES tests/steam_owned_tests.cpp)

    # Companion and updater:
    launchme_executable(updater_tests TEST updater_release_package_and_swap SOURCES tests/updater_tests.cpp)
    launchme_executable(companion_social_tests TEST companion_social_rules_history_and_plans SOURCES tests/companion_social_tests.cpp)
    launchme_executable(companion_memory_tests TEST companion_weighted_memory_and_capacity SOURCES tests/companion_memory_tests.cpp)
    launchme_executable(companion_semantic_tests TEST companion_semantic_storage_and_privacy SOURCES tests/companion_semantic_tests.cpp)
    companion_embedding_assets(companion_semantic_tests)
    add_test(NAME companion_semantic_real_model COMMAND companion_semantic_tests --model)
    set_tests_properties(companion_semantic_real_model PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME companion_semantic_installed_package COMMAND ${CMAKE_COMMAND}
        "-DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}" "-DTEST_EXE=$<TARGET_FILE:companion_semantic_tests>" "-DCONFIG=$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/companion_semantic_install.cmake")
    set_tests_properties(companion_semantic_installed_package PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    launchme_executable(companion_links_tests TEST companion_bounded_link_previews SOURCES tests/companion_links_tests.cpp)
    launchme_executable(discord_page_tests TEST discord_page_and_web_addresses SOURCES tests/discord_page_tests.cpp)
    launchme_executable(discord_presence_tests TEST discord_game_status SOURCES tests/discord_presence_tests.cpp)
    launchme_executable(companion_feelings_tests TEST companion_named_feelings SOURCES tests/companion_feelings_tests.cpp)
    launchme_executable(companion_reply_style_tests TEST companion_reply_length_and_history SOURCES tests/companion_reply_style_tests.cpp)
    launchme_executable(ollama_tests TEST ollama_and_streams SOURCES tests/ollama_tests.cpp)
    launchme_executable(companion_resources_tests TEST companion_embedded_pictures SOURCES tests/companion_resources_tests.cpp
        LIBS launchme_companion_resources)

    # System services:
    launchme_executable(sensors_tests TEST dashboard_temperature_sensors SOURCES tests/sensors_tests.cpp src/platform/sensors.cpp)
    if(NOT APPLE)
        launchme_executable(system_services_linux_tests TEST linux_system_services SOURCES tests/system_services_linux_tests.cpp)
        launchme_executable(image_codec_linux_tests TEST linux_extra_image_formats SOURCES tests/image_codec_linux_tests.cpp)
        find_program(LAUNCHME_XVFB_RUN xvfb-run)
        find_program(LAUNCHME_DBUS_SESSION dbus-run-session)
        if(LAUNCHME_DBUS_SESSION)
            launchme_executable(wayland_screenshot_tests SOURCES tests/wayland_screenshot_tests.cpp
                src/platform/screen_capture_linux.cpp LIBS PkgConfig::LIBSYSTEMD)
            add_test(NAME linux_wayland_screenshot COMMAND "${LAUNCHME_DBUS_SESSION}" -- "$<TARGET_FILE:wayland_screenshot_tests>")
            set_tests_properties(linux_wayland_screenshot PROPERTIES TIMEOUT 30)
        endif()
        find_library(LAUNCHME_TEST_X11 X11)
        if(LAUNCHME_XVFB_RUN AND LAUNCHME_TEST_X11)
            launchme_executable(window_capture_linux_tests SOURCES tests/window_capture_linux_tests.cpp
                src/platform/screen_capture_linux.cpp LIBS "${LAUNCHME_TEST_X11}" PkgConfig::LIBSYSTEMD)
            add_test(NAME linux_game_window_capture COMMAND "${LAUNCHME_XVFB_RUN}" -a -s "-screen 0 800x600x24"
                "${CMAKE_COMMAND}" -E env --unset=WAYLAND_DISPLAY XDG_SESSION_TYPE=x11
                "$<TARGET_FILE:window_capture_linux_tests>")
            set_tests_properties(linux_game_window_capture PROPERTIES SKIP_RETURN_CODE 77)
        endif()
    endif()
    launchme_executable(steam_install_live_test SOURCES tests/steam_install_live_test.cpp)

    # Audio and video:
    # The bundled sounds beside the tests; the app's build places them itself (cmake/LinuxApp.cmake).
    file(GLOB _themes CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/*.mp3")
    file(GLOB _cues CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/uisfx/minimal/*.mp3")
    add_custom_target(launchme_audio ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/assets/uisfx/minimal"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_themes} "${CMAKE_CURRENT_BINARY_DIR}/assets/"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_cues} "${CMAKE_CURRENT_BINARY_DIR}/assets/uisfx/minimal/"
        DEPENDS ${_themes} ${_cues} VERBATIM)
    launchme_executable(soundtrack_tests TEST native_flac_decode SOURCES tests/soundtrack_tests.cpp src/platform/flac.cpp)
    add_dependencies(soundtrack_tests launchme_audio)
    launchme_executable(volume_monitor_tests TEST off_thread_system_volume SOURCES tests/volume_monitor_tests.cpp)
    launchme_executable(audio_output_tests TEST audio_cues_music_and_voice SOURCES tests/audio_output_tests.cpp)
    launchme_executable(audio_stream_tests TEST streaming_audio_and_soundtrack_channel SOURCES tests/audio_stream_tests.cpp)
    launchme_executable(companion_assets_tests TEST companion_assets_manifest_and_install SOURCES tests/companion_assets_tests.cpp)
    launchme_executable(game_music_tests TEST game_music_sources_and_cache SOURCES tests/game_music_tests.cpp src/store/game_music.cpp src/platform/helper_process.cpp)
    launchme_executable(soundtrack_catalog_tests TEST soundtrack_catalog_youtube_and_session SOURCES tests/soundtrack_catalog_tests.cpp src/store/soundtrack_catalog.cpp src/store/game_music.cpp src/platform/helper_process.cpp)
    launchme_executable(steam_soundtracks_tests TEST steam_soundtracks_scanner SOURCES tests/steam_soundtracks_tests.cpp)

    # Controllers:
    if(NOT APPLE)
        launchme_executable(controller_linux_tests TEST controller_linux_sysfs_and_bluez SOURCES tests/controller_linux_tests.cpp)
    endif()
    launchme_executable(clip_recorder_tests TEST clip_sizes_and_pieces SOURCES tests/clip_recorder_tests.cpp)
    launchme_executable(screenshots_tests TEST screenshots_gallery_and_settings SOURCES tests/screenshots_tests.cpp)
    if(NOT APPLE)
        launchme_executable(device_live_test SOURCES tests/device_live_test_linux.cpp)
    endif()

endif()

# Linux areas built on the app (each in its own file).
include(cmake/linux/Stores.cmake)
include(cmake/linux/SharedTests.cmake)
include(cmake/linux/Wine.cmake)
if(LAUNCHME_APP AND NOT APPLE)
    include(cmake/linux/Browser.cmake)
endif()
include(cmake/linux/Plugins.cmake)

# The AppImage includes the entire assets directory.
configure_file(tools/linux/install-openbnet.sh assets/install-openbnet.sh COPYONLY)

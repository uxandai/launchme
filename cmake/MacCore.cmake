# macOS sources in place of the core's Linux-only ones (src/mac, docs/macos-port.md).
list(REMOVE_ITEM LAUNCHME_CORE_SOURCES
    src/platform/proc_fs.cpp
    src/platform/memory_usage_linux.cpp
    src/platform/power_linux.cpp
    src/platform/power_plan_linux.cpp
    src/platform/achievement_card_linux.cpp
    src/platform/radios_linux.cpp
    src/platform/sensors_linux.cpp
    src/platform/system_audio_pulse.cpp
    src/platform/media_session_linux.cpp
    src/platform/media_publisher_linux.cpp
    src/platform/bluez.cpp
    src/platform/steam_controller_linux.cpp
    src/platform/dualsense_bridge_linux.cpp)
list(APPEND LAUNCHME_CORE_SOURCES
    src/mac/change_watch_mac.cpp
    src/mac/controllers_mac.cpp
    src/mac/login_item_mac.cpp
    src/mac/media_mac.cpp
    src/mac/memory_usage_mac.cpp
    src/mac/power_mac.cpp
    src/mac/power_plan_mac.mm
    src/mac/achievement_card_mac.mm
    src/mac/radios_mac.mm
    src/mac/wifi_mac.mm
    src/mac/proc_fs_mac.cpp
    src/mac/sensors_mac.cpp
    src/mac/system_audio_mac.cpp
    src/mac/trash_mac.mm
    src/mac/window_focus_mac.mm)
list(APPEND LAUNCHME_CORE_LIBS "-framework AppKit" "-framework Foundation" "-framework CoreFoundation" "-framework CoreServices" "-framework CoreAudio" "-framework IOKit" "-framework CoreWLAN" "-framework Security")
# src/platform/embedded_resources.cpp's table is only in programs that show her pictures.
add_link_options("LINKER:-U,_launchme_embedded_resources")

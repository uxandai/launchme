# launchme_dualsense_bridge: a Bluetooth DualSense shown to games as a USB pad (src/dualsense_bridge/).
# Its core is vds (third_party/vds, MIT); Opus encodes the controller speaker's audio and decodes its
# microphone. Windows: a small LocalSystem service started by launchme (bridge_windows_main.inc).
include(FetchContent)

# libopus 1.5.2 (BSD-3-Clause), pinned by digest; static, no programs or tests.
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
if(APPLE) # Its run-time NEON detection knows no macOS; only the bridge's tests use it here.
    set(OPUS_DISABLE_INTRINSICS ON CACHE BOOL "" FORCE)
endif()
FetchContent_Declare(launchme_opus
    URL https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz
    URL_HASH SHA256=65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1)
# Opus adds its own tests whenever BUILD_TESTING is on: hide it from Opus's directory only.
if(DEFINED BUILD_TESTING)
    set(LAUNCHME_SAVED_BUILD_TESTING "${BUILD_TESTING}")
endif()
set(BUILD_TESTING OFF)
FetchContent_MakeAvailable(launchme_opus)
unset(BUILD_TESTING)
if(DEFINED LAUNCHME_SAVED_BUILD_TESTING)
    set(BUILD_TESTING "${LAUNCHME_SAVED_BUILD_TESTING}")
    unset(LAUNCHME_SAVED_BUILD_TESTING)
endif()
set_property(DIRECTORY "${launchme_opus_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
if(MSVC)
    set_property(TARGET opus PROPERTY MSVC_RUNTIME_LIBRARY "${LAUNCHME_RUNTIME}")
endif()
# vds includes <opus/opus.h> (the system layout); give the fetched headers that shape.
set(LAUNCHME_OPUS_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/dualsense_opus")
file(COPY "${launchme_opus_SOURCE_DIR}/include/" DESTINATION "${LAUNCHME_OPUS_INCLUDE}/opus")

set(LAUNCHME_VDS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vds")
set(LAUNCHME_VDS_SOURCES
    ${LAUNCHME_VDS_DIR}/src/vds_protocol.cc
    ${LAUNCHME_VDS_DIR}/src/vds_common.cc
    ${LAUNCHME_VDS_DIR}/src/vds_config.cc
    ${LAUNCHME_VDS_DIR}/src/vds_log.cc
    ${LAUNCHME_VDS_DIR}/src/jsonl.cc
    ${LAUNCHME_VDS_DIR}/src/vdsd_common.cc)

# The bridge's core with launchme's live settings, tested on data alone (no device, driver or network).
set(DS_HELPER src/dualsense_bridge/linux_helper)
if(BUILD_TESTING)
    add_executable(dualsense_helper_tests tests/dualsense_helper_tests.cpp ${DS_HELPER}/helper_logic.c)
    target_include_directories(dualsense_helper_tests PRIVATE ${DS_HELPER})
    target_compile_features(dualsense_helper_tests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_definitions(dualsense_helper_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
        set_property(TARGET dualsense_helper_tests PROPERTY MSVC_RUNTIME_LIBRARY "${LAUNCHME_RUNTIME}")
    endif()
    add_test(NAME dualsense_helper_device_rules_and_ports COMMAND dualsense_helper_tests)

    add_executable(dualsense_bridge_core_tests tests/dualsense_bridge_core_tests.cpp
        src/dualsense_bridge/bridge_protocol.cpp src/dualsense_bridge/dualsense_effects.cpp ${LAUNCHME_VDS_DIR}/src/vds_protocol.cc)
    target_compile_features(dualsense_bridge_core_tests PRIVATE cxx_std_20)
    target_include_directories(dualsense_bridge_core_tests PRIVATE ${LAUNCHME_VDS_DIR}/include ${LAUNCHME_VDS_DIR}/src
        ${LAUNCHME_VDS_DIR}/src/platform/win32 src/dualsense_bridge ${LAUNCHME_OPUS_INCLUDE})
    target_link_libraries(dualsense_bridge_core_tests PRIVATE opus)
    if(APPLE)
        target_include_directories(dualsense_bridge_core_tests PRIVATE src/mac/vds)
    endif()
    if(MSVC)
        target_compile_definitions(dualsense_bridge_core_tests PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
        target_compile_options(dualsense_bridge_core_tests PRIVATE /W3 /EHsc /utf-8)
        set_property(TARGET dualsense_bridge_core_tests PROPERTY MSVC_RUNTIME_LIBRARY "${LAUNCHME_RUNTIME}")
    endif()
    add_test(NAME dualsense_bridge_core_reports_and_audio COMMAND dualsense_bridge_core_tests)
endif()

if(WIN32)
    list(APPEND LAUNCHME_VDS_SOURCES
        ${LAUNCHME_VDS_DIR}/src/platform/win32/vds_bt.cc
        ${LAUNCHME_VDS_DIR}/src/platform/win32/vds_hidhide.cc
        ${LAUNCHME_VDS_DIR}/src/platform/win32/vds_io.cc
        ${LAUNCHME_VDS_DIR}/src/platform/win32/vds_usbip.cc
        ${LAUNCHME_VDS_DIR}/src/platform/win32/vds_win32.cc
        ${LAUNCHME_VDS_DIR}/src/platform/win32/vds_fs.cc)
    add_executable(launchme_dualsense_bridge
        src/dualsense_bridge/bridge_windows.cpp
        src/dualsense_bridge/bridge_protocol.cpp
        src/dualsense_bridge/dualsense_effects.cpp
        ${LAUNCHME_VDS_SOURCES})
    target_compile_features(launchme_dualsense_bridge PRIVATE cxx_std_20)
    # vds calls the -A Win32 functions by name: no UNICODE here.
    target_compile_definitions(launchme_dualsense_bridge PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
    target_compile_options(launchme_dualsense_bridge PRIVATE /W3 /EHsc /utf-8 /MP4)
    set_property(TARGET launchme_dualsense_bridge PROPERTY MSVC_RUNTIME_LIBRARY "${LAUNCHME_RUNTIME}")
    target_include_directories(launchme_dualsense_bridge PRIVATE
        ${LAUNCHME_VDS_DIR}/include ${LAUNCHME_VDS_DIR}/src ${LAUNCHME_VDS_DIR}/src/platform/win32
        src/dualsense_bridge ${LAUNCHME_OPUS_INCLUDE})
    target_link_libraries(launchme_dualsense_bridge PRIVATE opus hid setupapi bthprops cfgmgr32 ws2_32 winmm
        advapi32 shell32 ole32)
    add_dependencies(launchme launchme_dualsense_bridge)
    install(TARGETS launchme_dualsense_bridge RUNTIME DESTINATION . COMPONENT Runtime)
    install(FILES third_party/vds/LICENSE DESTINATION plugin-packages/licenses RENAME vds.txt COMPONENT Runtime)
    install(FILES "${launchme_opus_SOURCE_DIR}/COPYING" DESTINATION plugin-packages/licenses RENAME opus.txt COMPONENT Runtime)
elseif(NOT APPLE) # macOS: no virtual USB pad (no vhci); games see the DualSense as the system does.
    add_executable(launchme-dualsense-helper ${DS_HELPER}/launchme_dualsense_helper.c ${DS_HELPER}/helper_logic.c)
    target_compile_features(launchme-dualsense-helper PRIVATE c_std_11)
    add_executable(launchme_dualsense_bridge
        src/dualsense_bridge/bridge_linux.cpp src/dualsense_bridge/bridge_protocol.cpp
        src/dualsense_bridge/dualsense_effects.cpp
        src/dualsense_bridge/hidraw_transport_linux.cpp src/dualsense_bridge/usbip_device_linux.cpp
        ${DS_HELPER}/helper_logic.c ${LAUNCHME_VDS_SOURCES})
    target_compile_features(launchme_dualsense_bridge PRIVATE cxx_std_20)
    target_include_directories(launchme_dualsense_bridge PRIVATE
        ${LAUNCHME_VDS_DIR}/include ${LAUNCHME_VDS_DIR}/src ${LAUNCHME_VDS_DIR}/src/platform/win32
        src/dualsense_bridge ${LAUNCHME_OPUS_INCLUDE})
    # Strip vdsd's unused controller database functions (including its platform file-lock backend).
    target_compile_options(launchme_dualsense_bridge PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(launchme_dualsense_bridge PRIVATE -Wl,--gc-sections)
    find_package(Threads REQUIRED)
    target_link_libraries(launchme_dualsense_bridge PRIVATE opus Threads::Threads)
    if(TARGET launchme)
        add_dependencies(launchme launchme_dualsense_bridge launchme-dualsense-helper)
    endif()
    configure_file("${DS_HELPER}/setup.sh" "${CMAKE_CURRENT_BINARY_DIR}/dualsense-setup.sh" COPYONLY)
    configure_file(third_party/vds/LICENSE "${CMAKE_CURRENT_BINARY_DIR}/plugin-packages/licenses/vds.txt" COPYONLY)
    configure_file("${launchme_opus_SOURCE_DIR}/COPYING" "${CMAKE_CURRENT_BINARY_DIR}/plugin-packages/licenses/opus.txt" COPYONLY)
endif()

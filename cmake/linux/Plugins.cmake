# Only the shared code used by the modules needs position-independent objects.
set_property(TARGET miniz PROPERTY POSITION_INDEPENDENT_CODE ON)
configure_file("${miniz_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/licenses/miniz.txt" COPYONLY)
add_library(launchme_plugin_support STATIC src/net/http.cpp src/net/http_curl.cpp src/net/http_download.cpp
    src/net/json.cpp src/platform/unicode_text.cpp)
launchme_target_defaults(launchme_plugin_support)
set_target_properties(launchme_plugin_support PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
target_link_libraries(launchme_plugin_support PUBLIC Threads::Threads ICU::uc ICU::i18n CURL::libcurl)

# A module is a .so on both systems (CMake's MODULE suffix); the manifest names the platform it runs on.
set(LAUNCHME_PLUGIN_ARCHITECTURE linux-x64)
if(NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(LAUNCHME_PLUGIN_ARCHITECTURE linux-arm64)
endif()
if(APPLE)
    set(LAUNCHME_PLUGIN_ARCHITECTURE macos-arm64)
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        set(LAUNCHME_PLUGIN_ARCHITECTURE macos-x64)
    endif()
endif()

function(launchme_linux_plugin name)
    set(target launchme_${name})
    set(folder "${CMAKE_CURRENT_SOURCE_DIR}/plugins/${name}")
    set(stage "${CMAKE_CURRENT_BINARY_DIR}/plugin-stage/${name}")
    set(package "${CMAKE_CURRENT_BINARY_DIR}/plugin-packages/launchme.${name}.zip")
    add_library(${target} MODULE "${folder}/plugin.cpp" ${ARGN})
    launchme_target_defaults(${target})
    target_compile_definitions(${target} PRIVATE LAUNCHME_PLUGIN_EXPORTS)
    target_link_libraries(${target} PRIVATE launchme_plugin_support)
    if(NOT APPLE) # Its linker refuses undefined symbols by itself.
        target_link_options(${target} PRIVATE -Wl,-z,defs)
    endif()
    set_target_properties(${target} PROPERTIES PREFIX "" OUTPUT_NAME "${name}" LIBRARY_OUTPUT_DIRECTORY "${stage}"
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${folder}/plugin.json")
    file(READ "${folder}/plugin.json" manifest)
    string(JSON manifest SET "${manifest}" architecture "\"${LAUNCHME_PLUGIN_ARCHITECTURE}\"")
    string(JSON manifest SET "${manifest}" entry "\"${name}.so\"")
    file(GENERATE OUTPUT "${stage}/plugin.json" CONTENT "${manifest}\n")
    set(assets)
    set(asset_files)
    foreach(asset NOTICE.md thumbnail.jpg)
        if(EXISTS "${folder}/${asset}")
            configure_file("${folder}/${asset}" "${stage}/${asset}" COPYONLY)
            list(APPEND assets "${asset}")
            list(APPEND asset_files "${stage}/${asset}")
        endif()
    endforeach()
    add_custom_command(OUTPUT "${package}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/plugin-packages"
        COMMAND ${CMAKE_COMMAND} -E tar cf "${package}" --format=zip -- plugin.json "${name}.so" ${assets}
        WORKING_DIRECTORY "${stage}" DEPENDS ${target} "${stage}/plugin.json" ${asset_files}
        VERBATIM)
    add_custom_target(${target}_package DEPENDS "${package}")
    if(TARGET launchme)
        add_dependencies(launchme ${target}_package)
    endif()
endfunction()

launchme_linux_plugin(howlongtobeat plugins/howlongtobeat/hltb.cpp plugins/howlongtobeat/service.cpp)
launchme_linux_plugin(achievements plugins/achievements/common.cpp plugins/achievements/retro.cpp
    plugins/achievements/service.cpp plugins/achievements/stores.cpp plugins/achievements/trophies.cpp)
target_link_libraries(launchme_achievements PRIVATE OpenSSL::Crypto miniz)
launchme_linux_plugin(translator plugins/translator/translator.cpp plugins/translator/service.cpp)

if(BUILD_TESTING)
    launchme_executable(linux_plugins_tests SOURCES tests/linux_plugins_tests.cpp)
    add_dependencies(linux_plugins_tests launchme_howlongtobeat_package launchme_achievements_package launchme_translator_package)
    add_test(NAME linux_bundled_plugins COMMAND linux_plugins_tests "${CMAKE_CURRENT_BINARY_DIR}/plugin-packages")
endif()

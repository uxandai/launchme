# launchme-setup-ui.dll: the window of the Windows installer (setup_ui.cpp), called by installer/launchme.iss.
# A project of its own, as Setup may be of another architecture than launchme: tools/build-installer.ps1 builds it
# for the Inno Setup it finds (6: 32-bit, 7: 64-bit).
cmake_minimum_required(VERSION 3.24)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
project(launchme_setup_ui LANGUAGES CXX)
add_library(launchme-setup-ui SHARED setup_ui.cpp setup_screen.cpp ../../src/ui/brand_icons.cpp)
target_compile_features(launchme-setup-ui PRIVATE cxx_std_20)
target_compile_definitions(launchme-setup-ui PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(launchme-setup-ui PRIVATE /W4 /EHsc /utf-8 /permissive-)
# Nothing beside it when Setup loads it: the C++ runtime inside.
set_property(TARGET launchme-setup-ui PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(launchme-setup-ui PRIVATE d2d1 dwrite dwmapi user32 gdi32 shell32 ole32)
target_link_options(launchme-setup-ui PRIVATE "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/setup_ui.def")

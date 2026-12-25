# The macOS renderer: the drawing kernel of src/linux/impeller/kernel.hpp on Metal and Core Text (src/mac/render),
# with the shared path code and Clipper2 for path booleans. Shaders are compiled when the program starts, so
# neither Xcode nor an SDK of Impeller is needed.
set(CLIPPER2_UTILS OFF CACHE BOOL "" FORCE)
set(CLIPPER2_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CLIPPER2_TESTS OFF CACHE BOOL "" FORCE)
set(USE_EXTERNAL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(clipper2 GIT_REPOSITORY https://github.com/AngusJohnson/Clipper2.git GIT_TAG Clipper2_1.5.4 SOURCE_SUBDIR CPP)
FetchContent_MakeAvailable(clipper2)

add_library(launchme_impeller STATIC
    src/linux/impeller/path.cpp
    src/mac/render/backend.mm
    src/mac/render/box.mm
    src/ui/box3d_model.cpp
    src/mac/render/canvas.mm
    src/mac/render/image.mm
    src/mac/render/renderer.mm
    src/mac/render/typography.mm)
launchme_target_defaults(launchme_impeller)
target_compile_options(launchme_impeller PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
set_source_files_properties(src/mac/render/renderer.mm PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/mac/render/shaders.inc")
target_include_directories(launchme_impeller PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/mac/render" "${CMAKE_CURRENT_SOURCE_DIR}/src/linux/impeller"
    PRIVATE "${SDL3_INCLUDE_DIR}")
target_link_libraries(launchme_impeller PUBLIC Clipper2 PkgConfig::LAUNCHME_FONT_DEPS PRIVATE launchme_core "${SDL3_LIBRARY}"
    "-framework Metal" "-framework QuartzCore" "-framework CoreText" "-framework CoreGraphics" "-framework AppKit")
target_link_libraries(launchme_gfx PUBLIC launchme_impeller)
target_include_directories(launchme_gfx PRIVATE "${SDL3_INCLUDE_DIR}")
target_link_libraries(launchme_gfx PRIVATE PkgConfig::LAUNCHME_FONT_DEPS)

function(launchme_impeller_assets target)
endfunction()

if(BUILD_TESTING)
    foreach(_suite backend d2d)
        add_executable(impeller_${_suite}_tests tests/impeller_${_suite}_tests.cpp)
        launchme_target_defaults(impeller_${_suite}_tests)
        target_include_directories(impeller_${_suite}_tests PRIVATE "${SDL3_INCLUDE_DIR}")
        target_link_libraries(impeller_${_suite}_tests PRIVATE launchme_window launchme_gfx launchme_impeller launchme_core)
        add_test(NAME metal_${_suite}_rendering COMMAND impeller_${_suite}_tests metal)
        set_tests_properties(metal_${_suite}_rendering PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
    endforeach()
endif()

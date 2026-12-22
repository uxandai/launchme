# Windows and macOS build the pinned core, installer and TACT crates with the local ports (windows.patch,
# macos.patch); on macOS the game itself runs in Launchme's Wine (helpers/openbnet/src/main.rs).
find_program(OPENBNET_CARGO cargo)
find_program(OPENBNET_RUSTC rustc)
set(_openbnet_default OFF)
if(OPENBNET_CARGO AND OPENBNET_RUSTC)
    execute_process(COMMAND "${OPENBNET_RUSTC}" --version OUTPUT_VARIABLE _rust_version)
    string(REGEX MATCH "[0-9]+[.][0-9]+[.][0-9]+" _rust_version "${_rust_version}")
    if(_rust_version VERSION_GREATER_EQUAL "1.92")
        set(_openbnet_default ON)
    endif()
endif()
option(LAUNCHME_OPENBNET "Build the optional OpenBNet backend (Windows, macOS)" ${_openbnet_default})
if(LAUNCHME_OPENBNET)
    if(NOT OPENBNET_CARGO)
        message(FATAL_ERROR "LAUNCHME_OPENBNET requires Cargo and Rust 1.92 or newer")
    endif()
    set(_source "${CMAKE_SOURCE_DIR}/helpers/openbnet")
    set(_target "${CMAKE_BINARY_DIR}/openbnet-target")
    set(_program "${_target}/release/launchme-openbnet${CMAKE_EXECUTABLE_SUFFIX}")
    set(_stage "${CMAKE_BINARY_DIR}/openbnet-src")
    add_custom_command(OUTPUT "${_program}"
        COMMAND "${CMAKE_COMMAND}" "-DSTAGE=${_stage}" "-DSOURCE=${_source}" -P "${_source}/prepare.cmake"
        COMMAND "${CMAKE_COMMAND}" -E env "RUSTC=${OPENBNET_RUSTC}" "${OPENBNET_CARGO}" build --manifest-path "${_stage}/runner/Cargo.toml"
                --locked --release --target-dir "${_target}"
        DEPENDS "${_source}/Cargo.toml" "${_source}/Cargo.lock" "${_source}/src/main.rs"
                "${_source}/src/install.rs" "${_source}/prepare.cmake" "${_source}/windows.patch"
                "${_source}/macos.patch"
        WORKING_DIRECTORY "${_source}" VERBATIM)
    add_custom_target(launchme_openbnet DEPENDS "${_program}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_program}" "$<TARGET_FILE_DIR:launchme>/launchme-openbnet${CMAKE_EXECUTABLE_SUFFIX}"
        VERBATIM)
    add_dependencies(launchme launchme_openbnet)
    install(PROGRAMS "${_program}" DESTINATION . COMPONENT Runtime)
    install(FILES "${_source}/NOTICE" "${_source}/COPYING" DESTINATION licenses/openbnet COMPONENT Runtime)
endif()

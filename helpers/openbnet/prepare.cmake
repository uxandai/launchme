# Unpack the pinned source into the build tree. No local fork checkout is required.
if(NOT IS_ABSOLUTE "${STAGE}" OR NOT IS_ABSOLUTE "${SOURCE}" OR NOT "${STAGE}" MATCHES "/openbnet-src$")
    message(FATAL_ERROR "Specify the absolute OpenBNet source directory and openbnet-src staging directory")
endif()
set(revision 05324d2d66961ab93ec45d464ca2babbff5324b5)
set(sha256 8296c5d3e8614afc19d709590fc64856cbbde2bd47480aa1a765488e1c898eb9)
file(MAKE_DIRECTORY "${STAGE}")
file(DOWNLOAD "https://codeload.github.com/GloriousEggroll/openbnet/tar.gz/${revision}"
    "${STAGE}/upstream.tar.gz" EXPECTED_HASH "SHA256=${sha256}" TLS_VERIFY ON TIMEOUT 180)

set(repo "${STAGE}/patched/openbnet-${revision}")

file(REMOVE "${repo}/crates/openbnet-core/src/windows_io.rs" "${repo}/crates/openbnet-install/src/stream.rs")
file(ARCHIVE_EXTRACT INPUT "${STAGE}/upstream.tar.gz" DESTINATION "${STAGE}/patched")
find_package(Git REQUIRED)
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${STAGE}"
    "${GIT_EXECUTABLE}" apply --no-index --whitespace=nowarn "${SOURCE}/windows.patch"
    WORKING_DIRECTORY "${repo}" COMMAND_ERROR_IS_FATAL ANY)
# On top of it: what macOS lacks.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${STAGE}"
    "${GIT_EXECUTABLE}" apply --no-index --whitespace=nowarn "${SOURCE}/macos.patch"
    WORKING_DIRECTORY "${repo}" COMMAND_ERROR_IS_FATAL ANY)
if(NOT EXISTS "${repo}/crates/openbnet-core/src/windows_io.rs")
    message(FATAL_ERROR "The OpenBNet Windows adaptations did not apply")
endif()
# Keep the upstream workspace settings for the three crates only.
file(COPY "${repo}/Cargo.toml" DESTINATION "${STAGE}/upstream")
foreach(crate openbnet-core openbnet-install openbnet-tact)
    file(COPY "${repo}/crates/${crate}" DESTINATION "${STAGE}/upstream/crates")
endforeach()

file(COPY "${SOURCE}/src" "${SOURCE}/Cargo.toml" "${SOURCE}/Cargo.lock" DESTINATION "${STAGE}/runner")

# macOS (docs/macos-port.md): what differs from the Linux build before anything is found. Libraries come from
# Homebrew, whose keg-only ones are off the default search path; SDL3 is built from its pinned release, so
# nothing has to be installed for it. libsecret, GIO, PulseAudio and systemd have macOS sources instead (src/mac).
enable_language(OBJC OBJCXX) # Before SDL's folder enables one of them for itself only.
find_program(LAUNCHME_BREW brew)
set(LAUNCHME_BREW_PREFIX "/opt/homebrew")
if(LAUNCHME_BREW)
    execute_process(COMMAND "${LAUNCHME_BREW}" --prefix OUTPUT_VARIABLE LAUNCHME_BREW_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()
file(GLOB _icu "${LAUNCHME_BREW_PREFIX}/opt/icu4c@*")
list(SORT _icu COMPARE NATURAL ORDER DESCENDING)
foreach(_keg ${_icu} "${LAUNCHME_BREW_PREFIX}/opt/icu4c" "${LAUNCHME_BREW_PREFIX}/opt/openssl@3" "${LAUNCHME_BREW_PREFIX}/opt/curl"
        "${LAUNCHME_BREW_PREFIX}/opt/sqlite" "${LAUNCHME_BREW_PREFIX}/opt/expat" "${LAUNCHME_BREW_PREFIX}/opt/libarchive" "${LAUNCHME_BREW_PREFIX}")
    if(EXISTS "${_keg}/lib")
        list(APPEND CMAKE_PREFIX_PATH "${_keg}")
        string(APPEND _pkg "${_keg}/lib/pkgconfig:")
    endif()
endforeach()
set(ENV{PKG_CONFIG_PATH} "${_pkg}$ENV{PKG_CONFIG_PATH}")
# Homebrew's own include folder must not hide a keg-only library's newer headers.
set(PKG_CONFIG_USE_CMAKE_PREFIX_PATH ON)

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(sdl3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.26/SDL3-3.2.26.tar.gz
    URL_HASH SHA256=dad488474a51a0b01d547cd2834893d6299328d2e30f479a3564088b5476bae2
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(sdl3)
set(SDL3_INCLUDE_DIR "${sdl3_SOURCE_DIR}/include")
set(SDL3_LIBRARY SDL3::SDL3-shared)

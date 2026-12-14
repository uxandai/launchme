#include "diagnostics.hpp"

std::wstring diagnostics::version() {
    return text_encoding::wide(LAUNCHME_VERSION);
}

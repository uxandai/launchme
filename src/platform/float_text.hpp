#pragma once
// std::from_chars for float and double, also with standard libraries that only have the integer ones (Apple's
// libc++): the same syntax (no leading spaces or '+'), always a decimal point whatever the locale.
#include <charconv>
#include <string>
#include <system_error>
#ifdef __APPLE__
#include <cerrno>
#include <cstdlib>
#include <xlocale.h>
#endif

namespace float_text {
template <class T> std::from_chars_result fromChars(const char* first, const char* last, T& value) {
#ifdef __APPLE__
    const char* start = first != last && *first == '-' ? first + 1 : first;
    const bool digit = start != last && ((*start >= '0' && *start <= '9') || (*start == '.' && start + 1 != last && start[1] >= '0' && start[1] <= '9'));
    if (!digit) return {first, std::errc::invalid_argument};
    // No hexadecimal: "0x1" is the number 0 followed by text.
    const char* end = start;
    while (end != last && *end != 'x' && *end != 'X') ++end;
    static const locale_t plain = newlocale(LC_ALL_MASK, "C", nullptr);
    const std::string text(first, end);
    char* stop = nullptr;
    const int saved = errno;
    errno = 0;
    T parsed{};
    if constexpr (sizeof(T) == sizeof(float)) parsed = strtof_l(text.c_str(), &stop, plain);
    else parsed = strtod_l(text.c_str(), &stop, plain);
    const bool range = errno == ERANGE;
    errno = saved;
    const char* after = first + (stop - text.c_str());
    if (range) return {after, std::errc::result_out_of_range};
    value = parsed;
    return {after, std::errc{}};
#else
    return std::from_chars(first, last, value);
#endif
}
}

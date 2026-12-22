// A C++ exception that nobody takes (port/include/port/crash.h), or one that leaves a noexcept function: its kind and its
// words are kept for the crash's report, and abort() makes it a crash (port/platform/crash.c).
#include <cxxabi.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <typeinfo>

#include "port/crash.h"

namespace {

[[noreturn]] void nobody_took_it() {
    static bool here; // (what() may throw as well)
    char text[512];
    const std::type_info *type = abi::__cxa_current_exception_type();
    if (type != nullptr && !here) {
        here = true;
        char *name = abi::__cxa_demangle(type->name(), nullptr, nullptr, nullptr); // (never freed: it ends here)
        const char *kind = name != nullptr ? name : type->name();
        std::snprintf(text, sizeof(text), "uncaught exception %s", kind);
        port_crash_words(text);
        try {
            throw;
        } catch (const std::exception &e) {
            std::snprintf(text, sizeof(text), "uncaught exception %s: %s", kind, e.what());
            port_crash_words(text);
        } catch (...) {
        }
    }
    std::abort();
}

} // namespace

extern "C" void port_crash_exceptions(void) { std::set_terminate(nobody_took_it); }

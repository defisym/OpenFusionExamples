#pragma once
#include "IniStorage.h"

using fini::requireValid;

template <class F> void rejects(F f) {
    bool caught = false;
    try {
        f();
    } catch (const std::exception&) {
        caught = true;
    }
    requireValid(caught, "Expected failure");
}

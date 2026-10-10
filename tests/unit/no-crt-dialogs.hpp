#pragma once

// Test executables must fail on stderr instead of blocking on a modal MSVC debug-assert dialog.
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#include <cstdlib>
#include <initializer_list>

namespace {
struct NoCrtDialogs {
    NoCrtDialogs() {
        for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
            _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
            _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
        }
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    }
};
const NoCrtDialogs noCrtDialogs;
} // namespace
#endif

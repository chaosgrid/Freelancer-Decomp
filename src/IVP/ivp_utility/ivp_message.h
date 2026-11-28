// Declaration of ivp_message, the IVP library's error-message sink.
//
// Retail: Common.dll (Ipion physics), ivp_message.

#pragma once

// FUN_06356960, the IVP library's error-message sink (ivp_message.cpp). C linkage because the
// vendored qhull sources call it too (they declare it in src/qhull/vendor/mem.h).
extern "C" void ivp_message(const char* Format, ...);

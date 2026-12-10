// Declaration of IVP_Message_Router, the IVP library's diagnostic message router with a
// per-category level table, and of ivp_message, its error-message sink.
//
// The original class name is not known.
//
// Retail: Common.dll (Ipion physics), the IVP diagnostic message router.

#pragma once

#include <cstdint>

// IVP diagnostic message router; the original class name is not known.
//
// Nothing in the original writes a category level, so IsCategoryEnabled is
// always false and no message is ever printed; the call sites are kept anyway
// because the original executes them.
class IVP_Message_Router
{
public:
    // Zeroes every category level and sets bEnabled.
    IVP_Message_Router();

    // printf("%s", Text); the category is not read.
    virtual void Print(int32_t Category, const char* Text);

    virtual ~IVP_Message_Router();

    // Category < 0x800 (signed) && CategoryLevels[Category] != 0
    // && bEnabled != 0.
    int32_t IsCategoryEnabled(int32_t Category) const;

    // Vsprintf into a 0x1000-byte stack buffer, then Print(Category, Buffer).
    void Report(int32_t Category, const char* Format, ...);

    int32_t bEnabled;
    int32_t CategoryLevels[0x800];
};

// The single router, constructed and destroyed with the static globals.
extern IVP_Message_Router G_IVPMessageRouter;

// The IVP library's error-message sink (ivp_message_router.cpp). C linkage because the
// vendored qhull sources call it too (they declare it in src/ThirdParty/qhull/vendor/mem.h).
extern "C" void ivp_message(const char* Format, ...);

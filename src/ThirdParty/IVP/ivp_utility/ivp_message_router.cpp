// Implementation of IVP_Message_Router (ivp_message_router.h): the constructor and the global
// instance G_IVPMessageRouter, and ivp_message, the error-message sink.
//
// ivp_message has C linkage because the vendored qhull sources call it (declared in
// src/ThirdParty/qhull/vendor/mem.h).
//
// Retail: Common.dll (Ipion physics), the IVP diagnostic message router.

#include "ivp_message_router.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <windows.h>

static_assert(sizeof(void*) != 4 || sizeof(IVP_Message_Router) == 0x2008,
    "IVP_Message_Router: retail instance spans 0658c730..0658e738");

IVP_Message_Router G_IVPMessageRouter;

// 063922c0: vtable 063a5ac4, REP STOSD of 0x800 zero dwords at +8, then
// [+4] = 1.
IVP_Message_Router::IVP_Message_Router()
{
    for (int32_t Index = 0; Index < 0x800; ++Index)
    {
        CategoryLevels[Index] = 0;
    }
    bEnabled = 1;
}

// 063922e0 -> 06392300: restores the vtable only; the deleting variant frees
// through FUN_06391d5a (operator delete).
IVP_Message_Router::~IVP_Message_Router()
{
}

// 063922a0: the category is not read.
void IVP_Message_Router::Print(int32_t Category, const char* Text)
{
    (void)Category;
    printf("%s", Text);
}

// 06392220.
int32_t IVP_Message_Router::IsCategoryEnabled(int32_t Category) const
{
    if (Category >= 0x800)
    {
        return 0;
    }
    if (CategoryLevels[Category] == 0)
    {
        return 0;
    }
    if (bEnabled == 0)
    {
        return 0;
    }
    return 1;
}

// 06392250: vsprintf into a 0x1000-byte stack buffer, then slot 0.
void IVP_Message_Router::Report(int32_t Category, const char* Format, ...)
{
    char Buffer[0x1000];
    va_list Args;
    va_start(Args, Format);
    vsprintf(Buffer, Format, Args);
    va_end(Args);
    Print(Category, Buffer);
}

// The retail function is FUN_06356960.
// ivp_message: vsprintf into a 10000-byte stack buffer (stack probe
// FUN_06391dc0), then OutputDebugStringA.
//
// Retail quirks kept: the "ERROR: " prefix is sprintf'd into the same buffer
// address vsprintf then overwrites, so it never reaches the output; and only
// the first 1000 bytes of the buffer are zeroed.
extern "C" void ivp_message(const char* Format, ...)
{
    char Buffer[10000]; // 0x2710
    memset(Buffer, 0, 1000); // retail only zero-fills the first 0xfa dwords
    sprintf(Buffer, "ERROR: "); // dead write, as in retail
    va_list Args;
    va_start(Args, Format);
    vsprintf(Buffer, Format, Args);
    va_end(Args);
    OutputDebugStringA(Buffer);
}

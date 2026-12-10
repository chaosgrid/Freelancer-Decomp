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

IVP_Message_Router G_IVPMessageRouter;

// Zeroes the 0x800 category levels, then sets bEnabled to 1.
// Retail: 0x063922c0
IVP_Message_Router::IVP_Message_Router()
{
    for (int32_t Index = 0; Index < 0x800; ++Index)
    {
        CategoryLevels[Index] = 0;
    }
    bEnabled = 1;
}

// Retail: 0x06392300
IVP_Message_Router::~IVP_Message_Router()
{
}

// The category is not read.
// Retail: 0x063922a0
void IVP_Message_Router::Print(int32_t Category, const char* Text)
{
    (void)Category;
    printf("%s", Text);
}

// Retail: 0x06392220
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

// Vsprintf into a 0x1000-byte stack buffer, then Print.
// Retail: 0x06392250
void IVP_Message_Router::Report(int32_t Category, const char* Format, ...)
{
    char Buffer[0x1000];
    va_list Args;
    va_start(Args, Format);
    vsprintf(Buffer, Format, Args);
    va_end(Args);
    Print(Category, Buffer);
}

// vsprintf into a 10000-byte stack buffer, then OutputDebugStringA.
//
// As in the original: the "ERROR: " prefix is sprintf'd into the same buffer
// address vsprintf then overwrites, so it never reaches the output; and only
// the first 1000 bytes of the buffer are zeroed.
// Retail: 0x06356960
extern "C" void ivp_message(const char* Format, ...)
{
    char Buffer[10000];
    memset(Buffer, 0, 1000); // only the first 1000 bytes, as in the original
    sprintf(Buffer, "ERROR: "); // dead write, as in the original
    va_list Args;
    va_start(Args, Format);
    vsprintf(Buffer, Format, Args);
    va_end(Args);
    OutputDebugStringA(Buffer);
}

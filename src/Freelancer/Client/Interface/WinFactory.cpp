// The CWinFactory registry: registering and unregistering factories and creating a widget by
// class name. Declared in WinFactory.h.
//
// Retail: freelancer.exe, class WinFactory.

#include "WinFactory.h"

#include "Interface/Controls/NNTextControl.h"

#include <string.h>

// Variables local to this file.
namespace
{
    // Zero-initialised before any dynamic initializer runs, so CWinfactory<T>
    // globals may register from their own static constructors in any order.
    CWinFactory* g_WinFactoryHead = nullptr;
} // namespace

CWinFactory::CWinFactory(char const* name)
    : Next(nullptr)
    , NameLength(0)
{
    ClassName[0] = '\0';
    unsigned length = 0;
    if (name != nullptr)
    {
        length = (unsigned)strlen(name);
        if (length >= 0x20)
            length = 0x1f;
        memcpy(ClassName, name, length);
        ClassName[length] = '\0';
    }
    NameLength = length;
    WinFactoryRegister(this);
}

// Retail: 0x00579380
CWinFactory::~CWinFactory()
{
    WinFactoryUnregister(this);
}

// Retail: 0x0059dab0
void WinFactoryRegister(CWinFactory* factory)
{
    factory->Next = g_WinFactoryHead;
    g_WinFactoryHead = factory;
}

// Retail: 0x0059dad0
void WinFactoryUnregister(CWinFactory* factory)
{
    CWinFactory* prev = nullptr;
    CWinFactory* walk = g_WinFactoryHead;
    while (walk != nullptr)
    {
        if (walk == factory)
            break;
        prev = walk;
        walk = walk->Next;
    }
    if (walk == nullptr)
        return;
    if (prev != nullptr)
        prev->Next = walk->Next;
    else
        g_WinFactoryHead = walk->Next;
    factory->Next = nullptr;
}

// Retail: 0x0059db20
CWin3D* WinFactoryCreate(char const* nickname, char const* className, CWin3D* parent,
                        void* payload)
{
    if (className == nullptr)
        return nullptr;

    CWinFactory* factory = g_WinFactoryHead;
    while (factory != nullptr)
    {
        if (strcmp(factory->ClassName, className) == 0)
            break;
        factory = factory->Next;
    }
    if (factory == nullptr)
        return nullptr;

    CWin3D* widget = factory->Create(parent, payload);
    if (widget == nullptr)
        return nullptr;

    // The new object takes the nickname as its name.
    widget->SetName(nickname);
    return widget;
}


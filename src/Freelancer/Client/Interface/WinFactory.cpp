// The WinFactory registry: registering and unregistering factories and creating a widget by
// class name. Declared in WinFactory.h.
//
// Retail: freelancer.exe, class WinFactory (FUN_0059db20).

#include "WinFactory.h"

#include "Interface/Controls/NNTextControl.h"

#include <string.h>

// Variables local to this file.
namespace
{
    // DAT_0067dcec. Zero-initialised before any dynamic initializer runs, so WINFACTORY<T>
    // globals may register from their own static constructors in any order.
    CWinFactory* g_WinFactoryHead = nullptr;
} // namespace

CWinFactory::CWinFactory(char const* name)
    : m_Next(nullptr)
    , m_NameLength(0)
{
    // FUN_0059c360-shaped.
    m_ClassName[0] = '\0';
    unsigned length = 0;
    if (name != nullptr)
    {
        length = (unsigned)strlen(name);
        if (length >= 0x20)
            length = 0x1f;
        memcpy(m_ClassName, name, length);
        m_ClassName[length] = '\0';
    }
    m_NameLength = length;
    WinFactoryRegister(this);
}

CWinFactory::~CWinFactory()
{
    // FUN_00579380
    WinFactoryUnregister(this);
}

void WinFactoryRegister(CWinFactory* factory)
{
    // FUN_0059dab0
    factory->m_Next = g_WinFactoryHead;
    g_WinFactoryHead = factory;
}

void WinFactoryUnregister(CWinFactory* factory)
{
    // FUN_0059dad0
    CWinFactory* prev = nullptr;
    CWinFactory* walk = g_WinFactoryHead;
    while (walk != nullptr)
    {
        if (walk == factory)
            break;
        prev = walk;
        walk = walk->m_Next;
    }
    if (walk == nullptr)
        return;
    if (prev != nullptr)
        prev->m_Next = walk->m_Next;
    else
        g_WinFactoryHead = walk->m_Next;
    factory->m_Next = nullptr;
}

CWin3D* WinFactoryCreate(char const* nickname, char const* className, CWin3D* parent,
                        void* payload)
{
    // FUN_0059db20
    if (className == nullptr)
        return nullptr;

    CWinFactory* factory = g_WinFactoryHead;
    while (factory != nullptr)
    {
        if (strcmp(factory->m_ClassName, className) == 0)
            break;
        factory = factory->m_Next;
    }
    if (factory == nullptr)
        return nullptr;

    CWin3D* widget = factory->Create(parent, payload);
    if (widget == nullptr)
        return nullptr;

    // Win3D::SetName is retail's inline copy.
    widget->SetName(nickname);
    return widget;
}


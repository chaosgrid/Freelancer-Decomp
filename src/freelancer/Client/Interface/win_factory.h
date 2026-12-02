// WinFactory and WINFACTORY<T>: the registry of widget factories, one per PAGE_*.txt widget
// type. RTTI .?AUWinFactory@@, .?AU?$WINFACTORY@U<T>@@@@.
//
// Retail: freelancer.exe, class WinFactory.

#pragma once

// Every WINFACTORY<T> is a .data global built by a static initializer and unlinked by an
// atexit dtor. The base vftable 0x005cb554 has one slot, Create: new T, widget+0x10 =
// &factory+0xc, Win3D::Create(Parent, Payload); false deletes the widget and returns 0.
// The class name (<= 31 chars) is the PAGE_*.txt type token and the lookup key.

#include "Interface/win3d.h"

class CWinFactory  // retail: WinFactory
{
public:
    // Inline head of every WINFACTORY<T> ctor (e.g. FUN_0059c360).
    explicit CWinFactory(char const* name);
    // FUN_00579380. Not virtual: retail's WinFactory vftable has the single Create slot.
    ~CWinFactory();

    // slot 0 (+0x00)
    virtual CWin3D* Create(CWin3D* parent, void* payload) = 0;

    CWinFactory* m_Next;        // +0x04 -- list head DAT_0067dcec
    unsigned m_NameLength;     // +0x08
    char m_ClassName[32];      // +0x0c

private:
    CWinFactory(CWinFactory const&) = delete;
    CWinFactory& operator=(CWinFactory const&) = delete;
};

template <class T>
class CWinfactory : public CWinFactory
{
public:
    explicit CWinfactory(char const* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override
    {
        T* widget = new T();
        widget->SetWinClassName(m_ClassName);
        if (!widget->Create(parent, payload))
        {
            delete widget;
            return nullptr;
        }
        return widget;
    }
};

// FUN_0059dab0 — push-front.
void WinFactoryRegister(CWinFactory* factory);

// FUN_0059dad0
void WinFactoryUnregister(CWinFactory* factory);

// FUN_0059db20 (cdecl) — the first factory whose name equals ClassName creates the widget,
// which then takes Nickname as its name (clamped to 31 chars; null -> empty). Null when
// ClassName is null, no factory matches or Create fails.
CWin3D* WinFactoryCreate(char const* nickname, char const* className, CWin3D* parent,
                        void* payload);

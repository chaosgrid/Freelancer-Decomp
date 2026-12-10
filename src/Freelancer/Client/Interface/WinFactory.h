// CWinFactory and CWinfactory<T>: the registry of widget factories, one per PAGE_*.txt widget
// type.
//
// Retail: freelancer.exe, class WinFactory.

#pragma once

// Every CWinfactory<T> is a global built at static initialization and unlinked by its
// destructor at exit. Create allocates a T, points its class name at the factory's name and
// calls CWin3D::Create(parent, payload); on failure it deletes the widget and returns null.
// The class name (at most 31 characters) is the PAGE_*.txt type token and the lookup key.

#include "Win3D.h"

class CWinFactory  // retail: WinFactory
{
public:
    // Shared head of every CWinfactory<T> constructor: copies the name and registers.
    explicit CWinFactory(char const* name);
    // Not virtual: in the original, Create is the only virtual function.
    ~CWinFactory();

    virtual CWin3D* Create(CWin3D* parent, void* payload) = 0;

    CWinFactory* Next;        // next factory in the registry list
    unsigned NameLength;
    char ClassName[32];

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
        widget->ClassName = ClassName;
        if (!widget->Create(parent, payload))
        {
            delete widget;
            return nullptr;
        }
        return widget;
    }
};

// Push-front.
void WinFactoryRegister(CWinFactory* factory);

void WinFactoryUnregister(CWinFactory* factory);

// The first factory whose name equals className creates the widget,
// which then takes nickname as its name (clamped to 31 chars; null -> empty). Null when
// className is null, no factory matches or Create fails.
CWin3D* WinFactoryCreate(char const* nickname, char const* className, CWin3D* parent,
                        void* payload);

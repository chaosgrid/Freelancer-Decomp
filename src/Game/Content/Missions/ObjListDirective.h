// The abstract base of the [m_ObjList] directive objects, kept in the NPC ship's directive list.
//
// The factory FUN_06f24870 builds the derived classes (switch on the directive type, 0x19
// cases) into the TU50 ship's directive list (CContentShipBase::Directives, +0x158). Retail
// vtable 06fb8314 is written inline by every derived ctor before its own. AddRef 06eacd40 is
// ICF-shared with CContentPlayerStateBase. GetType 0x13 = goto (checked by FUN_06f579c0). The
// first derived member sits at +0x10c, so Name is TString<0x100>. The derived classes are in
// MissionObjList.h; only this base is here because the TU50 ship base calls its slots.
//
// Retail: Content.dll, TU40.

#pragma once

#include "Core/ContentRef.h"   // CContentRefObject (the ref-counted base 06fb43f8)
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

class INIReader;
class CContentShipBase;

// Slots 0-2 and +0x04 are the ref-counted base CContentRefObject (vtable 06fb43f8).
class CObjListDirective : public CContentRefObject
{
private:
    FixedString<0x100> m_Name;           // +0x08

public:
    CObjListDirective()
    {
        m_Name.Clear();
    }

    // Slot 2 (06f06eb0 -> FUN_06ea8cc0).
    ~CObjListDirective() override = default;

    void SetName(char const* name) { m_Name = name; }

    // Slot 3 (+0x0c): false = finished at once (the ship advances to the next one,
    // FUN_06f57b00).
    virtual bool Execute(CContentShipBase* ship) = 0;

    // Slot 4 (+0x10), base 06ebf6f0.
    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }

    // Slot 5 (+0x14).
    virtual int GetType() = 0;

    // Slot 6 (+0x18), base 06f25f30.
    virtual void Save(FILE* file)
    {
        if (m_Name.length != 0)
            fprintf(file, "%s\n", m_Name.data);
    }
};

// A list of [m_ObjList] directives holding one reference on each element. Retail keeps these as
// bare std::list<Directive*> and inlines the reference handling at every use: the empty list
// FUN_06f1d4c0, the assignment FUN_06f20230, the teardown FUN_06ed2a00 + FUN_06f15350 (free
// the head); FUN_06ecfa90 is that teardown as an unwind action.
// Used by the mission ship slot (+0x58), the [m_ObjList] map (+0x100), the guides' directive
// lists and the ship base's queue (CContentShipBase::Directives, +0x158). Lives here rather
// than in MissionObject.h so that ContentShipBase.h can hold one.
class MissionDirectiveList
{
public:
    MissionDirectiveList() = default;
    // FUN_06f1d4c0 + FUN_06f20230 on the empty list.
    MissionDirectiveList(MissionDirectiveList const& other);
    // FUN_06f20230 (also inlined in FUN_06ed34e0).
    MissionDirectiveList& operator=(MissionDirectiveList const& other);
    // FUN_06ed2a00 + FUN_06f15350.
    ~MissionDirectiveList();

    // FUN_06ed2a00.
    void Clear();

    std::list<CObjListDirective*> m_Items;
};

inline MissionDirectiveList::MissionDirectiveList(MissionDirectiveList const& other)
    : m_Items(other.m_Items)
{
    std::list<CObjListDirective*>::iterator it = m_Items.begin();
    for (; it != m_Items.end(); ++it)
        (*it)->AddRef();
}

// FUN_06f20230. Retail skips the assign when Other is this list.
inline MissionDirectiveList& MissionDirectiveList::operator=(MissionDirectiveList const& other)
{
    Clear();
    m_Items = other.m_Items;
    std::list<CObjListDirective*>::iterator it = m_Items.begin();
    for (; it != m_Items.end(); ++it)
        (*it)->AddRef();
    return *this;
}

inline MissionDirectiveList::~MissionDirectiveList()
{
    Clear();
}

inline void MissionDirectiveList::Clear()
{
    std::list<CObjListDirective*>::iterator it = m_Items.begin();
    for (; it != m_Items.end(); ++it)
        (*it)->Release();
    m_Items.clear();
}

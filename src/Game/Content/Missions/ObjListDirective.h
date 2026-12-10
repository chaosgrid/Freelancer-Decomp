// The abstract base of the [ObjList] directive objects, kept in the NPC ship's directive list.
//
// CreateObjListDirective builds the derived classes into CContentShipBase's directive list.
// The derived classes are in MissionObjList.h; only this base is here because
// CContentShipBase calls its virtual functions.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Common/FixedString.h"

#include <cstdio>
#include <list>

class INIReader;
class CContentShipBase;

// The fail text id that stands for the default failure text "You failed to follow your guide."
constexpr int DEFAULT_FAIL_TEXT_ID = 1;

// The base of every [ObjList] directive, reference-counted through CContentRefObject.
class CObjListDirective : public CContentRefObject
{
private:
    FixedString<0x100> m_Name;

public:
    CObjListDirective()
    {
        m_Name.Clear();
    }

    ~CObjListDirective() override = default;

    void SetName(char const* name) { m_Name = name; }

    // false = finished at once (the ship advances to the next one).
    virtual bool Execute(CContentShipBase* ship) = 0;

    virtual void Parse(INIReader* reader)
    {
        (void)reader;
    }

    virtual int GetType() = 0;

    // Writes the directive's ini line back.
    virtual void Save(FILE* file)
    {
        if (m_Name.Length != 0)
            fprintf(file, "%s\n", m_Name.Data);
    }

    // The text the mission fails with when the player does not follow the ship while this is
    // its first directive (GUIDE_NOT_FOLLOWED, CContentNpcShip::OnCommLineDone). The goto,
    // follow and guide directives give their own.
    virtual int GetFailTextID() const
    {
        return DEFAULT_FAIL_TEXT_ID;
    }
};

// A list of [ObjList] directives holding one reference on each element. The original keeps
// these as bare lists of directive pointers and inlines the reference handling at every use.
// Used by the mission ship slot, the [ObjList] map, the guides' directive lists and
// CContentShipBase's directive queue. Lives here rather than in MissionObject.h so that
// ContentShipBase.h can hold one.
class MissionDirectiveList
{
public:
    MissionDirectiveList() = default;
    MissionDirectiveList(MissionDirectiveList const& other);
    MissionDirectiveList& operator=(MissionDirectiveList const& other);
    ~MissionDirectiveList();

    void Clear();

    std::list<CObjListDirective*> Items;
};

inline MissionDirectiveList::MissionDirectiveList(MissionDirectiveList const& other)
    : Items(other.Items)
{
    std::list<CObjListDirective*>::iterator it = Items.begin();
    for (; it != Items.end(); ++it)
        (*it)->AddRef();
}

// Only the list copy skips a self-assignment; Clear runs first, so a = a releases and drops
// every directive. The original does the same.
inline MissionDirectiveList& MissionDirectiveList::operator=(MissionDirectiveList const& other)
{
    Clear();
    Items = other.Items;
    std::list<CObjListDirective*>::iterator it = Items.begin();
    for (; it != Items.end(); ++it)
        (*it)->AddRef();
    return *this;
}

inline MissionDirectiveList::~MissionDirectiveList()
{
    Clear();
}

inline void MissionDirectiveList::Clear()
{
    std::list<CObjListDirective*>::iterator it = Items.begin();
    for (; it != Items.end(); ++it)
        (*it)->Release();
    Items.clear();
}

// The mission objectives: CMissionObjective and its eight [NNObjective] types, the objective
// factory with its load and save, and the owning lists MissionObjectiveList and
// MissionOwnedObjectiveList. The bodies are in MissionObjective.cpp.
//
// Retail: Content.dll.

#pragma once

#include "ObjListDirective.h"

#include "Common/FLIDMaker.h"
#include "Common/FixedString.h"
#include "Server/Pub.h"

#include <cstdio>
#include <list>

class INIReader;
struct CContentPlayerState;

class CMissionObject;

// ---------------------------------------------------------------------------------------
// Mission objective base. Eight derived classes, one per type id (GetType), are built by the
// factory CreateMissionObjective; the [NNObjective] loader LoadNNObjective names types 1-4
// "base", "navmarker", "ids", "rep_inst". Types 1-4 are named after those keys, 5, 7 and 8
// after what they hold, and 6 (the same body as 5, created by nothing) by its type id.
// ---------------------------------------------------------------------------------------
// CMissionObjective::GetType ids = the cases of CreateMissionObjective.
// 1-4 are named after the [NNObjective] "type" keywords, 5-8 after their classes.
enum MissionObjectiveType
{
    NNOBJ_BASE = 1,          // "base", CNNObjectiveBase
    NNOBJ_NAVMARKER = 2,     // "navmarker", CNNObjectiveNavMarker
    NNOBJ_IDS = 3,           // "ids", CNNObjectiveIDs
    NNOBJ_REP_INST = 4,      // "rep_inst", CNNObjectiveRepInst
    NNOBJ_PATH = 5,         // CNNObjectivePath (the BuildPathObjectives path objectives)
    NNOBJ_TYPE6 = 6,         // CNNObjectiveType6
    NNOBJ_TEXT = 7,         // CNNObjectiveText (a ready FmtStr)
    NNOBJ_COUNT = 8,         // CNNObjectiveCount (one int)
};

class CMissionObjective
{
public:
    // Type is 4; PlayerState = the mission's PlayerState when the mission is non-null.
    explicit CMissionObjective(CMissionObject* inMission);
    // The base part of every Clone.
    CMissionObjective(CMissionObjective const& other);
    virtual ~CMissionObjective();
    // Read the rest of the "type" key (values 1..).
    virtual void Parse(INIReader* reader) = 0;
    // Write the "type" values after "type = %d, " (SaveNNObjectives).
    virtual void Save(FILE* file) = 0;
    // Rebuild Objective.Description from the fields; every override returns true.
    virtual bool BuildDescription() = 0;
    // The type id 1..8.
    virtual int GetType() = 0;
    // New copy (CMissionPlayer::SendObjectives keeps it in the player's sent list).
    virtual CMissionObjective* Clone() = 0;
    // other->GetType() == GetType() and the descriptions equal.
    virtual bool IsSame(CMissionObjective* other);

protected:
    // The type 5 and 6 Parse / Save / BuildDescription bodies, shared by both classes on their
    // own fields. As in the original, the parse stores the position as x = value 8, y = value 7,
    // z = value 6, the reverse of the x, y, z order the save writes, so such a save reloads
    // swapped.
    void ParseType56(INIReader* reader, int& repInstance, unsigned int& systemID,
                     FmtStr::NavMarker& marker);
    void SaveType56(FILE* file, int repInstance, unsigned int systemID,
                    FmtStr::NavMarker const& marker) const;
    // The objective's cached player state is not null-tested.
    void BuildType56(int const& repInstance, unsigned int const& systemID,
                     FmtStr::NavMarker const& marker);

public:
    unsigned char Hidden;                                // "hidden" / "state = HIDDEN"; skipped by SendObjectives
    IDString Nickname;                                   // "nickname", CreateID or number

    int IDs;                                              // mad-lib string id (1 -> Type = (Type & 0x80) | 9)

    int Index;                                            // index sent to the client, -1 = none
    CMissionObject* Mission;
    CContentPlayerState* PlayerState;                     // the mission's PlayerState at construction

    pub::Player::MissionObjective Objective;              // Type ("state"), Description
};

// Type 1: "base, <base nickname or id>, <ids>".
class CNNObjectiveBase : public CMissionObjective
{
public:
    // m_BaseID is left unset.
    explicit CNNObjectiveBase(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;

private:
    unsigned int m_BaseID;
};

// Type 2: "navmarker, <system>, <ids>, <int>, x, y, z".
class CNNObjectiveNavMarker : public CMissionObjective
{
public:
    // m_Marker is left unset.
    explicit CNNObjectiveNavMarker(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;

    // Stores the marker's system, its Field04 int and its position, in that order.
    void SetMarker(unsigned int systemID, int field04, Vector const& position)
    {
        m_Marker.SystemID = systemID;
        m_Marker.Field04 = field04;
        m_Marker.Position = position;
    }

private:
    FmtStr::NavMarker m_Marker;
};

// Type 3: "ids, <ids>".
class CNNObjectiveIDs : public CMissionObjective
{
public:
    explicit CNNObjectiveIDs(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;
};

// Type 4: "rep_inst, <system>, <ids>, <int>, x, y, z, <mission label>".
class CNNObjectiveRepInst : public CMissionObjective
{
public:
    explicit CNNObjectiveRepInst(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;

    FixedString<0x30> const& GetLabel() const { return m_Label; }

private:
    FixedString<0x30> m_Label;
    FmtStr::NavMarker m_Marker;
};

// Types 5 and 6: the same Parse / Save / BuildDescription bodies, created by code (type 5 by
// BuildPathObjectives). Both derive straight from the base.
class CNNObjectivePath : public CMissionObjective
{
public:
    explicit CNNObjectivePath(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;

    // The fields BuildPathObjectives writes: the reputation instance, the connection's
    // system, then the marker's position, Field04 = 1 and the current system.
    void FillPath(int repInstance, unsigned int gotoSystemID, unsigned int currentSystemID,
                  Vector const& point);

    FmtStr::NavMarker const& GetMarker() const { return m_Marker; }

private:
    int m_RepInstance;                                      // -1 = none
    unsigned int m_SystemID;
    FmtStr::NavMarker m_Marker;
};

class CNNObjectiveType6 : public CMissionObjective
{
public:
    explicit CNNObjectiveType6(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;

private:
    int m_RepInstance;                                      // -1 = none
    unsigned int m_SystemID;
    FmtStr::NavMarker m_Marker;
};

// Type 7: a ready FmtStr; Parse and Save are no-ops.
class CNNObjectiveText : public CMissionObjective
{
public:
    explicit CNNObjectiveText(CMissionObject* inMission);
    ~CNNObjectiveText() override;
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;

    void SetText(FmtStr const& value) { m_Text = value; }

private:
    FmtStr m_Text;
};

// Type 8: one int appended to the mad lib; Parse and Save are no-ops.
class CNNObjectiveCount : public CMissionObjective
{
public:
    explicit CNNObjectiveCount(CMissionObject* inMission);
    void Parse(INIReader* reader) override;
    void Save(FILE* file) override;
    bool BuildDescription() override;
    int GetType() override;
    CMissionObjective* Clone() override;


    unsigned int Count;
};

// New objective of type (1..8) into *out, true when *out is non-null.
// Any other type leaves *out untouched.
bool __cdecl CreateMissionObjective(int type, CMissionObject* mission, CMissionObjective** out);
// text is non-null, non-empty and starts with a digit or '-'. The objective
// parsers inline the same test on their FixedString copies.
bool __cdecl IsNumberText(char const* text);
// Delete *objective when set, clear it, return true.
bool __cdecl DeleteMissionObjective(CMissionObjective** objective);

class MissionObjectiveList;
// One [NNObjective] section -> a new objective appended to list.
void __cdecl LoadNNObjective(INIReader* reader, CMissionObject* mission, MissionObjectiveList* list);
// An [NNObjective] section per objective of list.
void __cdecl SaveNNObjectives(FILE* file, MissionObjectiveList* list);

// Owning list of objectives. The derived class MissionOwnedObjectiveList reuses every body.
class MissionObjectiveList
{
public:
    MissionObjectiveList();
    ~MissionObjectiveList();
    // The default constructor, then operator=(other).
    MissionObjectiveList(MissionObjectiveList const& other);
    // Delete own elements, then append a Clone of each of other's.
    MissionObjectiveList& operator=(MissionObjectiveList const& other);
    // Delete every element and erase its node.
    void Clear();
    // Delete and erase [first, last). The original's null last means the node
    // after first; callers pass std::next(first) for that.
    void EraseRange(std::list<CMissionObjective*>::iterator first,
                    std::list<CMissionObjective*>::iterator last);
    // Insert before where a clone of each of source's objectives, each
    // clone's Mission set to inMission.
    void InsertClones(std::list<CMissionObjective*>::iterator where,
                      MissionObjectiveList const* source, CMissionObject* inMission);
    // CreateMissionObjective, push_back when created; returns the object.
    CMissionObjective* Add(int type, CMissionObject* inMission);
    // Delete and unlink the first element, if any.
    void PopFront();
    // The first element's GetType, 0 when empty.
    int GetFrontType();
    // The first element, null when empty.
    CMissionObjective* GetFront();

    std::list<CMissionObjective*> const& GetObjectives() const { return m_Objectives; }
    std::list<CMissionObjective*>& GetMutableObjectives() { return m_Objectives; }
    bool IsEmpty() const { return m_Objectives.empty(); }
    void PushBack(CMissionObjective* objective) { m_Objectives.push_back(objective); }
    void PushFront(CMissionObjective* objective) { m_Objectives.push_front(objective); }

private:
    std::list<CMissionObjective*> m_Objectives;
};

class CMissionPlayer;

// The derived objective list: the base plus Owner. Held by CMissionPlayer (its objectives and
// its sent list) and by DestroyMission. Copy construction and assignment are the implicit ones
// (base part, then Owner); no user destructor.
class MissionOwnedObjectiveList : public MissionObjectiveList
{
public:
    // Null at first; the player constructor stores the player itself in its objective list.
    // Nothing reads it except to copy it.
    CMissionPlayer* Owner = nullptr;
};

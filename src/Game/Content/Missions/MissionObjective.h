// The mission objectives: CMissionObjective and its eight [NNObjective] types, the objective
// factory with its load and save, and the owning lists MissionObjectiveList and
// MissionOwnedObjectiveList. The bodies are in MissionObjective.cpp.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#pragma once

#include "ObjListDirective.h"

#include "Common/FLIDMaker.h"           // IDString
#include "Common/FixedString.h"
#include "Server/Pub.h"                 // pub::Player::MissionObjective

#include <cstdio>
#include <list>

class INIReader;
struct CContentPlayerState;

class CMissionObject;

// ---------------------------------------------------------------------------------------
// Mission objective base (vtable 06fb8ccc, 7 slots; base ctor FUN_06f19f90, dtor FUN_06f1a5c0).
// Slots 1-5 are purecall (LAB_06fa9030) in the base. Eight derived classes, one per type id
// (slot 4), are built by the factory FUN_06f19cd0; the INI [NNObjective] loader
// (FUN_06f1a630) names types 1-4 "base", "navmarker", "ids", "rep_inst". Retail has no RTTI for
// them; the port names 1-4 after those keys and 5-8 by their type id.
// ---------------------------------------------------------------------------------------
// CMissionObjective::GetType ids = the cases of the factory FUN_06f19cd0 (CreateMissionObjective).
// 1-4 are named after the [NNObjective] "type" keywords (FUN_06f1a630), 5-8 after their classes.
enum MissionObjectiveType
{
    NNOBJ_BASE = 1,          // "base", CNNObjectiveBase
    NNOBJ_NAVMARKER = 2,     // "navmarker", CNNObjectiveNavMarker
    NNOBJ_IDS = 3,           // "ids", CNNObjectiveIDs
    NNOBJ_REP_INST = 4,      // "rep_inst", CNNObjectiveRepInst
    NNOBJ_TYPE5 = 5,         // CNNObjectiveType5 (the slot 11 path objectives)
    NNOBJ_TYPE6 = 6,         // CNNObjectiveType6
    NNOBJ_TYPE7 = 7,         // CNNObjectiveType7 (a ready FmtStr)
    NNOBJ_TYPE8 = 8,         // CNNObjectiveType8 (one int)
};

class CMissionObjective
{
public:
    // FUN_06f19f90 (base part). Type is 4; +0x18 = mission +8 when the mission is non-null.
    explicit CMissionObjective(CMissionObject* inMission);
    // The base part of every slot 5 clone.
    CMissionObjective(CMissionObjective const& other);
    // Slot 0, 06f1a520 -> FUN_06f1a5c0.
    virtual ~CMissionObjective();
    // Slot 1 (+0x04): read the rest of the "type" key (values 1..).
    virtual void Parse(INIReader* reader) = 0;
    // Slot 2 (+0x08): write the "type" values after "type = %d, " (FUN_06f1a8e0).
    virtual void Save(FILE* file) = 0;
    // Slot 3 (+0x0c): rebuild the FmtStr at +0x20 from the fields; every override returns 1.
    virtual bool BuildDescription() = 0;
    // Slot 4 (+0x10): the type id 1..8.
    virtual int GetType() = 0;
    // Slot 5 (+0x14): new copy (FUN_06f1d110 keeps it in the player's +0x28 list).
    virtual CMissionObjective* Clone() = 0;
    // Slot 6, FUN_06f1a980: Other->GetType() == GetType() and FmtStr +0x20 equal.
    virtual bool IsSame(CMissionObjective* other);

    // Stores the objective type ("state") of m_Objective.
    void SetObjectiveType(unsigned int value) { m_Objective.Type = value; }
    // Sets bits in the objective type.
    void AddObjectiveTypeFlags(unsigned int flags) { m_Objective.Type |= flags; }

    unsigned char GetHidden() const { return m_Hidden; }
    void SetHidden(unsigned char value) { m_Hidden = value; }
    IDString const& GetNickname() const { return m_Nickname; }
    void SetNickname(IDString const& value) { m_Nickname = value; }
    int GetIDs() const { return m_IDs; }
    void SetIDs(int value) { m_IDs = value; }
    int GetIndex() const { return m_Index; }
    void SetIndex(int value) { m_Index = value; }
    CMissionObject* GetMission() const { return m_Mission; }
    void SetMission(CMissionObject* value) { m_Mission = value; }
    pub::Player::MissionObjective const& GetObjective() const { return m_Objective; }

protected:
    // The type 5 and 6 slot 1 to 3 bodies, shared by both classes on their own fields.
    // Retail quirk in the parse: the position is stored +0x48 = value 8, +0x4c = value 7,
    // +0x50 = value 6, the reverse of the x, y, z order the save writes, so retail reloads such
    // a save swapped.
    void ParseType56(INIReader* reader, int& repInstance, unsigned int& systemID,
                     FmtStr::NavMarker& marker);
    void SaveType56(FILE* file, int repInstance, unsigned int systemID,
                    FmtStr::NavMarker const& marker) const;
    // The objective's cached player state is not null-tested.
    void BuildType56(int const& repInstance, unsigned int const& systemID,
                     FmtStr::NavMarker const& marker);

private:
    unsigned char m_Hidden;                                // +0x04 ("hidden"/"state = HIDDEN"; skipped by FUN_06f1d110)
    IDString m_Nickname;                                   // +0x08 ("nickname", CreateID or number)

protected:
    int m_IDs;                                              // +0x0c mad-lib string id (1 -> Type = (Type & 0x80) | 9)

private:
    int m_Index;                                            // +0x10 index sent to the client, -1 = none
    CMissionObject* m_Mission;                              // +0x14
    CContentPlayerState* m_PlayerState;                     // +0x18 (mission +8 at construction)

protected:
    pub::Player::MissionObjective m_Objective;              // +0x1c Type ("state"), +0x20 FmtStr
};

// Type 1, vtable 06fb8d20, 0x3c bytes: "base, <base nickname or id>, <ids>".
class CNNObjectiveBase : public CMissionObjective
{
public:
    // FUN_06f19cd0 case 1: FUN_06f19f90 + vtable; +0x38 left unset.
    explicit CNNObjectiveBase(CMissionObject* inMission);
    void Parse(INIReader* reader) override;              // LAB_06f1a9c0
    void Save(FILE* file) override;                       // LAB_06f1aa80
    bool BuildDescription() override;                     // FUN_06f1aab0
    int GetType() override;                               // LAB_06ee9e10: 1
    CMissionObjective* Clone() override;                  // FUN_06f1a010

private:
    unsigned int m_BaseID;                                  // +0x38
};

// Type 2, vtable 06fb8d04, 0x4c bytes: "navmarker, <system>, <ids>, <int>, x, y, z".
class CNNObjectiveNavMarker : public CMissionObjective
{
public:
    // FUN_06f19cd0 case 2: FUN_06f19f90 + vtable; +0x38..+0x4b left unset.
    explicit CNNObjectiveNavMarker(CMissionObject* inMission);
    void Parse(INIReader* reader) override;              // LAB_06f1ab00
    void Save(FILE* file) override;                       // LAB_06f1abf0
    bool BuildDescription() override;                     // LAB_06f1ac50
    int GetType() override;                               // LAB_06ee9660: 2
    CMissionObjective* Clone() override;                  // FUN_06f1a0a0

    // Stores the marker's system, its +0x04 int and its position, in that order.
    void SetMarker(unsigned int systemID, int field04, Vector const& position)
    {
        m_Marker.SystemID = systemID;
        m_Marker.Field04 = field04;
        m_Marker.Position = position;
    }

private:
    FmtStr::NavMarker m_Marker;                             // +0x38 system, +0x3c int, +0x40 position
};

// Type 3, vtable 06fb8ce8, 0x38 bytes: "ids, <ids>".
class CNNObjectiveIDs : public CMissionObjective
{
public:
    explicit CNNObjectiveIDs(CMissionObject* inMission);  // FUN_06f19cd0 case 3
    void Parse(INIReader* reader) override;              // FUN_06f1aca0
    void Save(FILE* file) override;                       // LAB_06f1acc0
    bool BuildDescription() override;                     // LAB_06f1ace0
    int GetType() override;                               // LAB_06f5e540: 3
    CMissionObjective* Clone() override;                  // FUN_06f1a140
};

// Type 4, vtable 06fb8cb0, 0x80 bytes:
// "rep_inst, <system>, <ids>, <int>, x, y, z, <mission label>".
class CNNObjectiveRepInst : public CMissionObjective
{
public:
    // FUN_06f19cd0 case 4 (base ctor inlined).
    explicit CNNObjectiveRepInst(CMissionObject* inMission);
    void Parse(INIReader* reader) override;              // LAB_06f1ad30
    void Save(FILE* file) override;                       // LAB_06f1ae70
    bool BuildDescription() override;                     // LAB_06f1aee0
    int GetType() override;                               // LAB_06f25080: 4
    CMissionObjective* Clone() override;                  // FUN_06f1a1d0

    FixedString<0x30> const& GetLabel() const { return m_Label; }

private:
    FixedString<0x30> m_Label;                                  // +0x38 (len), +0x3c chars
    FmtStr::NavMarker m_Marker;                             // +0x6c system, +0x70 int, +0x74 position
};

// Types 5 and 6 (vtables 06fb8c94 / 06fb8c78, 0x54 bytes): same slot 1-3 bodies, created by
// code (FUN_06f19cd0 with 5 from the slot 11 path builder LAB_06f1b9f0). Both derive straight
// from the base: the type 6 clone FUN_06f1a330 stores 06fb8ccc then 06fb8c78 with no 06fb8c94
// in between (retail keeps even the dead base vtable stores), so there is no 5 -> 6 base.
class CNNObjectiveType5 : public CMissionObjective
{
public:
    // FUN_06f19cd0 case 5/6.
    explicit CNNObjectiveType5(CMissionObject* inMission);
    void Parse(INIReader* reader) override;              // LAB_06f1b030
    void Save(FILE* file) override;                       // LAB_06f1b0d0
    bool BuildDescription() override;                     // LAB_06f1b150
    int GetType() override;                               // LAB_06ee99a0: 5
    CMissionObjective* Clone() override;                  // FUN_06f1a280

    // The fields the slot 11 path builder writes: the reputation instance, the connection's
    // system, then the marker's position, +0x04 = 1 and the current system.
    void FillPath(int repInstance, unsigned int gotoSystemID, unsigned int currentSystemID,
                  Vector const& point);

    FmtStr::NavMarker const& GetMarker() const { return m_Marker; }

private:
    int m_RepInstance;                                      // +0x38 (-1 = none)
    unsigned int m_SystemID;                                // +0x3c
    FmtStr::NavMarker m_Marker;                             // +0x40
};

class CNNObjectiveType6 : public CMissionObjective
{
public:
    explicit CNNObjectiveType6(CMissionObject* inMission);
    void Parse(INIReader* reader) override;              // LAB_06f1b030
    void Save(FILE* file) override;                       // LAB_06f1b0d0
    bool BuildDescription() override;                     // LAB_06f1b150
    int GetType() override;                               // LAB_06f250c0: 6
    CMissionObjective* Clone() override;                  // FUN_06f1a330

private:
    int m_RepInstance;                                      // +0x38 (-1 = none)
    unsigned int m_SystemID;                                // +0x3c
    FmtStr::NavMarker m_Marker;                             // +0x40
};

// Type 7, vtable 06fb8c5c, 0x50 bytes: a ready FmtStr at +0x38; slots 1/2 are FUN_06ebf6f0
// (no-ops). Destructor FUN_06f1a560 (deleting 06f1a540).
class CNNObjectiveType7 : public CMissionObjective
{
public:
    // FUN_06f19cd0 case 7 (base ctor inlined), FmtStr inline ctor FUN_06eac680 at +0x38.
    explicit CNNObjectiveType7(CMissionObject* inMission);
    ~CNNObjectiveType7() override;
    void Parse(INIReader* reader) override;              // FUN_06ebf6f0
    void Save(FILE* file) override;                       // FUN_06ebf6f0
    bool BuildDescription() override;                     // LAB_06f1b1e0
    int GetType() override;                               // LAB_06f250d0: 7
    CMissionObjective* Clone() override;                  // FUN_06f1a3e0

    void SetText(FmtStr const& value) { m_Text = value; }

private:
    FmtStr m_Text;                                          // +0x38
};

// Type 8, vtable 06fb8c40, 0x3c bytes: one int appended to the mad lib; slots 1/2 FUN_06ebf6f0.
class CNNObjectiveType8 : public CMissionObjective
{
public:
    explicit CNNObjectiveType8(CMissionObject* inMission); // FUN_06f19cd0 case 8
    void Parse(INIReader* reader) override;              // FUN_06ebf6f0
    void Save(FILE* file) override;                       // FUN_06ebf6f0
    bool BuildDescription() override;                     // LAB_06f1b210
    int GetType() override;                               // LAB_06f1a480: 8
    CMissionObjective* Clone() override;                  // FUN_06f1a490

    unsigned int GetValue() const { return m_Value; }
    void SetValue(unsigned int value) { m_Value = value; }

private:
    unsigned int m_Value;                                   // +0x38
};

// FUN_06f19cd0 (cdecl): new objective of Type (1..8) into *Out, true when *Out is non-null.
// Any other type leaves *Out untouched.
bool __cdecl CreateMissionObjective(int type, CMissionObject* mission, CMissionObjective** out);
// FUN_06f1d430 (cdecl): Text is non-null, non-empty and starts with a digit or '-'. The TU38
// parsers inline the same test on their TString copies.
bool __cdecl IsNumberText(char const* text);
// FUN_06f1a610 (cdecl): delete *Objective (vslot 0 with 1) when set, clear it, return 1.
bool __cdecl DeleteMissionObjective(CMissionObjective** objective);

class MissionObjectiveList;
// FUN_06f1a630 (cdecl): one [NNObjective] section -> a new objective appended to List.
void __cdecl LoadNNObjective(INIReader* reader, CMissionObject* mission, MissionObjectiveList* list);
// FUN_06f1a8e0 (cdecl): an [NNObjective] section per objective of List.
void __cdecl SaveNNObjectives(FILE* file, MissionObjectiveList* list);

// Owning list of objectives, vtable 06fb479c (0x10 bytes: vtable, list +4). Slots: 06eb78e0
// deleting dtor (dtor 06eb7900), 06ebf720 no-op, 06eb7890 erase range, 06eb7850 erase one.
// Ctor FUN_06f1ca70. The derived class MissionOwnedObjectiveList (vtable 06fb478c) reuses
// every slot body.
class MissionObjectiveList
{
public:
    MissionObjectiveList();
    ~MissionObjectiveList();
    // Inlined in FUN_06f1cee0: FUN_06f1ca70, then FUN_06f1caa0(Other).
    MissionObjectiveList(MissionObjectiveList const& other);
    // FUN_06f1caa0: delete own elements, then append a slot 5 clone of each of Other's.
    MissionObjectiveList& operator=(MissionObjectiveList const& other);
    // FUN_06f1cb40: delete every element and erase its node (vslot 3 per node).
    void Clear();
    // FUN_06f1cb80: delete and erase [First, Last). Retail's null Last means the node
    // after First; callers pass std::next(First) for that.
    void EraseRange(std::list<CMissionObjective*>::iterator first,
                    std::list<CMissionObjective*>::iterator last);
    // FUN_06f1cbc0: insert before Where a clone of each of Source's objectives, each
    // clone's mission (+0x14) set to InMission.
    void InsertClones(std::list<CMissionObjective*>::iterator where,
                      MissionObjectiveList const* source, CMissionObject* inMission);
    // FUN_06f1cc40: factory FUN_06f19cd0, push_back when created; returns the object.
    CMissionObjective* Add(int type, CMissionObject* inMission);
    // FUN_06f1ccb0: delete and unlink the first element, if any.
    void PopFront();
    // FUN_06f1cd00: the first element's slot 4, 0 when empty.
    int GetFrontType();
    // FUN_06f1cd20: the first element, null when empty.
    CMissionObjective* GetFront();

    std::list<CMissionObjective*> const& GetObjectives() const { return m_Objectives; }
    std::list<CMissionObjective*>& GetMutableObjectives() { return m_Objectives; }
    bool IsEmpty() const { return m_Objectives.empty(); }
    void PushBack(CMissionObjective* objective) { m_Objectives.push_back(objective); }
    void PushFront(CMissionObjective* objective) { m_Objectives.push_front(objective); }

private:
    std::list<CMissionObjective*> m_Objectives;            // +0x04 (alloc byte, head +0x08, size +0x0c)
};

class CMissionPlayer;

// The derived objective list, vtable 06fb478c (0x14 bytes): the base plus +0x10. Ctor
// FUN_06eb7830; built inline by FUN_06f1b6d0 (player +8 and +0x28), the DestroyMission ctor
// (+0x248) and FUN_06f1cee0. Copy construction and assignment are the implicit ones (base
// part, then +0x10), as inlined in FUN_06f1cee0. No user destructor (slot 0 is the base's
// 06eb78e0).
class MissionOwnedObjectiveList : public MissionObjectiveList
{
public:
    // +0x10: 0 from the ctor; the player ctor stores the player itself in its +8 list. Retail
    // never reads it except to copy it (FUN_06f1cee0).
    CMissionPlayer* Owner = nullptr;
};

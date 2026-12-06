// The ship base class shared by NPC ships and the player ship: it runs a list of [ObjList]
// directives (ObjListDirective.h) one after the other.
//
// Shared by NPC ships (TU43, ctor FUN_06f336a0, 0x5b0 bytes) and the player ship (TU46, ctor
// FUN_06f471d0, 0x190 bytes). It derives from the TU20 space object (ContentSpaceObj.h) and from
// pub::AI::DirectiveCallback at +0x118. Ctor FUN_06f571a0, dtor body FUN_06f33d20 (in TU43's
// range), size 0x174. Primary vtable 06fbba08, secondary at +0x118 06fbba04; the player
// ship's vtables (06fbb040/06fbb044) reuse every slot but the dtor.
//
// Retail: Content.dll, TU50 (06f56f50-06f57cb0).

#pragma once

#include "ContentSpaceObj.h"
#include "Missions/ObjListDirective.h"   // CObjListDirective, MissionDirectiveList (+0x158)
#include "Common/PubAI.h"   // pub::AI::BaseOp

#include <list>
#include <utility>
#include <vector>

struct Formation;         // Formations.h (TU31 formations.ini record, FUN_06efd1a0)

// CContentShipBase::m_FormationID (+0x154) of a ship in no formation group; AllocateFormationID
// (FUN_06efeb00) hands out the others.
unsigned int const NO_FORMATION_ID = 0xffffffff;

// Parameter block read by FUN_06f571a0 (retail 0x78 bytes). No constructor of its own: the
// NPC ship's FUN_06f33500 (TU43) and the player ship's FUN_06efff70 (GameSupport) initialise
// it inline.
struct CContentShipParams : public CContentSpaceObjParams
{
    Formation* m_Formation = nullptr;       // +0x44 -> ship +0x150
    unsigned int m_FormationSlot = 0xffffffff; // +0x48 -> ship +0x14c
    unsigned int m_FormationID = NO_FORMATION_ID; // +0x4c -> ship +0x154
    std::vector<unsigned int> m_ClassIDs;    // +0x50 -> ship +0x128
    // +0x60: the directives the NPC ship starts with (handed to SetDirectives). Its
    // out-of-line copy ctor is FUN_06ef7e30.
    MissionDirectiveList m_Directives;
    unsigned int m_ControllerID = 0;         // +0x6c -> ship +0x170
    int m_Priority = 0;                      // +0x70 -> ship +0x168
    unsigned int m_ShipArchID = 0;           // +0x74 -> ship +0x138

    CContentShipParams() = default;
    // FUN_06f73680 is the implicit copy.
    CContentShipParams(CContentShipParams const& other) = default;
    CContentShipParams& operator=(CContentShipParams const&) = delete;
    // FUN_06ef4ab0 is the implicit dtor.
    ~CContentShipParams() = default;
};

// The +0x118 secondary base is pub::AI::DirectiveCallback, dispatched by Common's
// IBehaviorManager when a queued AI directive ends (retail base vtable 06fbba1c). TU50
// implements it with FUN_06f57820, TU43 with 06f33f90.
class CContentShipBase : public CContentSpaceObj, public pub::AI::CDirectiveCallback
{
public:
    // FUN_06f571a0.
    explicit CContentShipBase(CContentShipParams const* params);
    // FUN_06f33d20 (called by the sdd 06f572f0).
    ~CContentShipBase() override;

    // Slot 1 (06ea1480; TU43 overrides with 06ea1460 = true): only CContentNpcShip answers
    // true, and the callers cast to it on that answer.
    virtual bool IsNpcShip();
    // Slot 2 (06f33cf0): byte +0x11c.
    virtual bool IsInCombat();
    // Slot 3 (06f57c30): &m_ActiveDirective.
    virtual CObjListDirective** GetActiveDirectiveSlot();
    // Slot 4 (06f57c40): Release and clear m_ActiveDirective.
    virtual void ReleaseActiveDirective();

    // DirectiveCallback slot 0 (06f57820): if the directive list is not empty, advance it.
    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // FUN_06f33e40 (in TU43's range): the reputation rank, truncated (ftol).
    int GetReputationRank() const;
    // FUN_06f57150.
    unsigned int GetCargoHoldSize() const;
    // FUN_06f57170.
    unsigned int GetCargoSpaceOccupied() const;
    // FUN_06f57310.
    void AddDamage(unsigned int const* attackerID, float amount);
    // FUN_06f57500.
    void GetTopDamagers(unsigned int* outTopPlayer, unsigned int* outTopAny) const;
    // FUN_06f575a0.
    bool HasClassID(unsigned int const* classID) const;
    // FUN_06f575d0: any member of the TU51 ship class is in m_ClassIDs.
    bool IsInShipClass(unsigned int const* shipClassID) const;
    // FUN_06f57640: the first member of this ship's formation (FUN_06f66220) when it is a
    // wingman, else this ship.
    CContentShipBase* GetFormationLeader();
    // FUN_06f576c0.
    void SetFormation(unsigned int inFormationID, unsigned int inFormationSlot,
                      Formation* inFormation);
    // FUN_06f576f0. GameSupport msg 0x16 sets {entry ring, last or first ring of the lane in
    // the travel direction}; msg 0x17 clears both.
    void SetTradeLaneRings(unsigned int const* value120, unsigned int const* value124);
    // FUN_06f57710.
    bool IsInTradeLane() const;
    // FUN_06f57720.
    void GetTradeLaneRings(unsigned int* out120, unsigned int* out124) const;
    // FUN_06f57740: cancel the AI directive, release and drop every queued directive.
    void CancelDirectives();
    // FUN_06f577d0.
    void AddDirective(CObjListDirective* directive);
    // FUN_06f57840: replace the directive list and the priority, then start it.
    void SetDirectives(std::list<CObjListDirective*> const* newList, int inPriority);
    // FUN_06f57b00: drop the current directive and start the next one.
    void AdvanceDirective();
    // FUN_06f57c00.
    void RestartDirectives();
    // FUN_06f579c0: cancel the AI directive, take Leader's directive list (shared) and start
    // it; a leading Dock directive is pointed at this ship's own docking terminal when it is
    // in the docking list.
    void FollowDirectivesOf(CContentShipBase* leader);
    // FUN_06f14400 (in TU38's range): each copied directive AddRef'ed (the caller releases
    // them).
    std::list<CObjListDirective*> CopyDirectives() const;
    // FUN_06f57c20.
    bool HasNoDirectives() const;
    // FUN_06f57c60.
    bool SubmitDirective(pub::AI::CBaseOp* op);
    // FUN_06f57c80.
    int GetPriority() const;
    // FUN_06f57c90.
    void SetPriority(int const* inPriority);

    bool IsScanTarget() const { return m_ScanTarget != 0; }
    void MarkScanTarget() { m_ScanTarget = 1; }
    void ClearScanTarget() { m_ScanTarget = 0; }
    std::vector<unsigned int> const& GetClassIDs() const { return m_ClassIDs; }
    unsigned int GetShipArchID() const { return m_ShipArchID; }
    unsigned int GetFormationSlot() const { return m_FormationSlot; }
    Formation* GetFormation() const { return m_Formation; }
    unsigned int GetFormationID() const { return m_FormationID; }
    MissionDirectiveList const& GetDirectives() const { return m_Directives; }
    unsigned int GetControllerID() const { return m_ControllerID; }

protected:
    // +0x11c: NPC: set from combat_state_notification; player: set while hostile contacts
    // exist.
    unsigned char m_InCombat = 0;

private:
    // +0x11d: the ship (formation leader) is claimed as a patrol cargo-scan target; cleared
    // for a player entering a system.
    unsigned char m_ScanTarget = 0;
    unsigned int m_TradeLaneEntryRing = 0;                          // +0x120 0 = not in a lane
    unsigned int m_TradeLaneEndRing = 0;                            // +0x124
    std::vector<unsigned int> m_ClassIDs;                           // +0x128
    unsigned int m_ShipArchID;                                      // +0x138
    std::vector<std::pair<unsigned int, float>> m_Damage;           // +0x13c
    // +0x14c: the ship's slot in Formation, 0 = the leader (CollectFormationMembers sorts by
    // it).
    unsigned int m_FormationSlot;
    // +0x150.
    Formation* m_Formation;
    // +0x154: the id of the formation group, -1 = none (from AllocateFormationID
    // FUN_06efeb00; CollectFormationMembers gathers a group by it).
    unsigned int m_FormationID;
    // +0x158: the queued directives, one reference held on each (retail unwind FUN_06ecfa90).
    // Torn down after the dtor body's m_ActiveDirective release, before Damage / m_ClassIDs.
    MissionDirectiveList m_Directives;                             // +0x158
    // +0x164: Deviation: retail leaves it unset in the ctor (every user stores end() first);
    // the port starts it at end() so the iterator is never singular.
    std::list<CObjListDirective*>::iterator m_CurrentDirective;
    int m_Priority;                                                 // +0x168

protected:
    CObjListDirective* m_ActiveDirective = nullptr;                 // +0x16c

private:
    // +0x170: the owning controller (mission, SpacePop, ...), the target of the NPC ship's
    // 0x1006/0x100a/0x1011 messages.
    unsigned int m_ControllerID;
};

// The ship base class shared by NPC ships and the player ship: it runs a list of [ObjList]
// directives (ObjListDirective.h) one after the other.
//
// Shared by NPC ships and the player ship. It derives from the space object
// (ContentSpaceObj.h) and from pub::AI::CDirectiveCallback; the player ship overrides only
// the dtor.
//
// Retail: Content.dll.

#pragma once

#include "ContentSpaceObj.h"
#include "Missions/ObjListDirective.h"
#include "Common/PubAI.h"

#include <list>
#include <utility>
#include <vector>

struct Formation;         // Formations.h (a formations.ini record)

// CContentShipBase::m_FormationID of a ship in no formation group; AllocateFormationID hands
// out the others.
unsigned int const NO_FORMATION_ID = 0xffffffff;

// Parameter block read by the CContentShipBase ctor. No constructor of its own: the NPC ship
// parameters' ctor and the player ship's setup in GameSupport initialise it inline.
struct CContentShipParams : public CContentSpaceObjParams
{
    Formation* FormationArch = nullptr;       // -> ship m_Formation
    unsigned int FormationSlot = 0xffffffff; // -> ship m_FormationSlot
    unsigned int FormationID = NO_FORMATION_ID; // -> ship m_FormationID
    std::vector<unsigned int> ClassIDs;    // -> ship m_ClassIDs
    // The directives the NPC ship starts with (handed to SetDirectives).
    MissionDirectiveList Directives;
    unsigned int ControllerID = 0;         // -> ship m_ControllerID
    int Priority = 0;                      // -> ship m_Priority
    unsigned int ShipArchID = 0;           // -> ship m_ShipArchID

    CContentShipParams() = default;
    CContentShipParams(CContentShipParams const& other) = default;
    CContentShipParams& operator=(CContentShipParams const&) = delete;
    ~CContentShipParams() = default;
};

// A ship that runs [ObjList] directives. Common's IBehaviorManager calls the
// pub::AI::CDirectiveCallback base when a queued AI directive ends.
class CContentShipBase : public CContentSpaceObj, public pub::AI::CDirectiveCallback
{
public:
    explicit CContentShipBase(CContentShipParams const* params);
    ~CContentShipBase() override;

    // Only CContentNpcShip answers true, and the callers cast to it on that answer.
    virtual bool IsNpcShip();
    // m_InCombat.
    virtual bool IsInCombat();
    // &m_ActiveDirective.
    virtual CObjListDirective** GetActiveDirectiveSlot();
    // Release and clear m_ActiveDirective.
    virtual void ReleaseActiveDirective();

    // CDirectiveCallback: if the directive list is not empty, advance it.
    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // The reputation rank, truncated.
    int GetReputationRank() const;
    unsigned int GetCargoHoldSize() const;
    unsigned int GetCargoSpaceOccupied() const;
    void AddDamage(unsigned int const* attackerID, float amount);
    void GetTopDamagers(unsigned int* outTopPlayer, unsigned int* outTopAny) const;
    bool HasClassID(unsigned int const* classID) const;
    // Any member of the ship class is in m_ClassIDs.
    bool IsInShipClass(unsigned int const* shipClassID) const;
    // The first member of this ship's formation when it is a wingman, else this ship.
    CContentShipBase* GetFormationLeader();
    void SetFormation(unsigned int inFormationID, unsigned int inFormationSlot,
                      Formation* inFormation);
    // GameSupport msg 0x16 sets {entry ring, last or first ring of the lane in
    // the travel direction}; msg 0x17 clears both.
    void SetTradeLaneRings(unsigned int const* entryRing, unsigned int const* endRing);
    bool IsInTradeLane() const;
    void GetTradeLaneRings(unsigned int* entryRing, unsigned int* endRing) const;
    // Cancel the AI directive, release and drop every queued directive.
    void CancelDirectives();
    void AddDirective(CObjListDirective* directive);
    // Replace the directive list and the priority, then start it.
    void SetDirectives(std::list<CObjListDirective*> const* newList, int inPriority);
    // Drop the current directive and start the next one.
    void AdvanceDirective();
    void RestartDirectives();
    // Cancel the AI directive, take leader's directive list (shared) and start it; a leading
    // Dock directive is pointed at this ship's own docking terminal when it is in the docking
    // list.
    void FollowDirectivesOf(CContentShipBase* leader);
    // Each copied directive AddRef'ed (the caller releases them).
    std::list<CObjListDirective*> CopyDirectives() const;
    bool HasNoDirectives() const;
    bool SubmitDirective(pub::AI::CBaseOp* op);
    int GetPriority() const;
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
    // NPC: set from CombatStateNotification; player: set while hostile contacts exist.
    unsigned char m_InCombat = 0;

private:
    // The ship (formation leader) is claimed as a patrol cargo-scan target; cleared for a
    // player entering a system.
    unsigned char m_ScanTarget = 0;
    unsigned int m_TradeLaneEntryRing = 0;                          // 0 = not in a lane
    unsigned int m_TradeLaneEndRing = 0;
    std::vector<unsigned int> m_ClassIDs;
    unsigned int m_ShipArchID;
    std::vector<std::pair<unsigned int, float>> m_Damage;
    // The ship's slot in m_Formation, 0 = the leader (CollectFormationMembers sorts by it).
    unsigned int m_FormationSlot;
    Formation* m_Formation;
    // The id of the formation group, NO_FORMATION_ID = none (from AllocateFormationID;
    // CollectFormationMembers gathers a group by it).
    unsigned int m_FormationID;
    // The queued directives, one reference held on each. Torn down after the dtor body's
    // m_ActiveDirective release, before m_Damage / m_ClassIDs.
    MissionDirectiveList m_Directives;
    // The original leaves it unset in the ctor (every user stores end() first); here it
    // starts at end() so the iterator is never singular.
    std::list<CObjListDirective*>::iterator m_CurrentDirective;
    int m_Priority;

protected:
    CObjListDirective* m_ActiveDirective = nullptr;

private:
    // The owning controller (mission, SpacePop, ...), the target of the NPC ship's tether,
    // lead and guide messages.
    unsigned int m_ControllerID;
};

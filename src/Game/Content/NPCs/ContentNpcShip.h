// The NPC ship: every ship Content creates for a mission, an encounter or the population.
//
// It is the ship base plus a pub::AI::CContentCallback (the AI reports tether / lead / flee /
// combat events there), an optional guide and its own copy of the pilot personality. The NPC
// ship event list is in NpcShipEventList.h. The class names are the port's.
//
// Retail: Content.dll.

#pragma once

#include "ContentShipBase.h"
#include "Guides/Guides.h"             // GuideDescHandle
#include "Common/FLIDMaker.h"
#include "Common/PubAI.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"
#include "Server/SpaceObjInfo.h"

#include <list>
#include <vector>

class CContentGuide;            // Guides.h
struct CGuideDesc;              // Guides.h
class CGuideDescBase;           // Guides.h (head of CGuideDesc and of the [MetaBehavior] objects)
struct NpcShipArch;            // NpcArchetypes.h
struct CContentPlayerState;     // ContentPlayerState.h
class CContentNpcShip;

// CContentNpcShipParams::CreationType / CContentNpcShip::m_CreationKind: what created the ship
// (GetCreationType maps it to the CContentCallback enum).
enum NpcCreationKind
{
    NPC_CREATION_MISSION = 0,         // a mission script ship (CMissionObject spawn)
    NPC_CREATION_RANDOM_MISSION = 1,   // a random mission ship (the vignette machine)
    NPC_CREATION_ENCOUNTER = 2        // the parameter block's default
};

// Parameter block of an NPC ship. The default ctor builds the CContentShipParams block, then
// the members below with their ctor values.
struct CContentNpcShipParams : public CContentShipParams
{
    // Unused members of the original are left out; the notes below mark them.
    unsigned char ExcludeFromShipCount = 0;             // -> ship m_ExcludeFromShipCount
    unsigned int Loadout = 0;                            // ShipInfo::LoadoutID; NpcShipArch::Loadout
    std::vector<pub::SpaceObj::CargoDesc> Cargo;         // copied into ShipInfo::Cargo
    Matrix Orientation;                                  // identity
    Vector Position;
    int StateGraph = -1;                                 // NpcShipArch::StateGraph; -1 -> "NOTHING"
    // The ctor zeroes the four parts and the count only; the accessories are copied up to
    // AccessoryCount. Filled by ApplyNpcShipFaction.
    Costume CommCostume;
    unsigned int Voice = 0;                              // ShipInfo::VoiceID
    // One reference held. Any guide description: a CGuideDesc from the encounter / random
    // mission code, or a [MetaBehavior] object from the mission ship spawn; the ship ctor
    // hands it to CreateGuide.
    GuideDescHandle GuideDesc;
    IDString Pilot;                                     // cleared
    float Longevity = -1.0f;                             // -> ship Longevity
    float InitialLifeTime = 24.0f;                       // -> ship LifeTime
    // The original has a float here that the constructor sets to 500 and the copy
    // constructor copies; nothing reads it.
    int DockIndex = -1;                                // read by the dock launch queue
    // An object id; when set, the guide starts only if the object is a jump gate, an airlock
    // gate or a jump hole.
    unsigned int GuideTargetID = 0;
    std::list<unsigned int> LabelIDs;                 // -> ship m_LabelIDs
    pub::AI::Personality PilotPersonality;
    unsigned int CreationType = NPC_CREATION_ENCOUNTER;                       // -> ship m_CreationKind
    int Level = 0;                                       // NpcShipArch::Level; ShipInfo::ReputationRank

    CContentNpcShipParams();
    // Copy: the CContentShipParams block, then every member.
    CContentNpcShipParams(CContentNpcShipParams const& other);
    CContentNpcShipParams& operator=(CContentNpcShipParams const&) = delete;
    ~CContentNpcShipParams();
};

// Fill params from an npcships.ini arch (null: nothing). pilot overrides the arch pilot and
// job selects a JobBlock (both optional).
void __cdecl ApplyNpcShipArch(CContentNpcShipParams* params, NpcShipArch const* arch,
                              IDString* pilot, IDString const* job);
// The arch *archID of g_NpcShipArchs through ApplyNpcShipArch; true
// when the arch exists.
bool __cdecl ApplyNpcShipArchByID(CContentNpcShipParams* params, unsigned int const* archID,
                                  IDString* pilot, IDString const* job);
// Costume and voice of factionID's faction properties. gender goes to the costume pick as is
// and to the voice pick as (gender != GENDER_MALE) + 1. gender is a costume skeleton gender:
// the costume pick matches it against pub::GF::GetCostumeSkeletonGender, and the name pick
// takes the male first names for GENDER_MALE.
bool __cdecl ApplyNpcShipFaction(unsigned int factionID, int gender, CContentNpcShipParams* params);

// An NPC ship: the ship base with the AI content callbacks, an optional guide, the flee
// destination and the comm-line count.
class CContentNpcShip : public CContentShipBase, public pub::AI::CContentCallback
{
public:
    explicit CContentNpcShip(CContentNpcShipParams const* params);
    ~CContentNpcShip() override;

    bool IsNpcShip() override;
    virtual pub::AI::Personality* GetPersonality();
    // Up to maxCount scan_for_cargo archetypes of the faction properties
    // into out; returns the count.
    virtual int GetScanForCargo(unsigned int* out, int maxCount);

    // CDirectiveCallback.
    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // CContentCallback. FollowEvent and InformationRequest keep the inline bodies of
    // PubAI.h.
    void TetherObjectEvent(Uint objectID1, Uint objectID2, TetherStatusType status,
                             Vector const& position) override;
    void LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress,
                           float value, Vector const& position) override;
    void ShipInSightsEvent(Uint objectID) override;
    bool RequestFleeDestination(Uint objectID, FleeReason reason, FleeDestinationType& outType,
                                  Vector& outPosition, Uint& outParam,
                                  float& outFloat) override;
    void ScanStateChange(bool scanning) override;
    void CombatStateNotification(CSNType type, Uint objectID, Uint targetID) override;
    void CombatDriftEvent() override;
    CreationType GetCreationType() override;

    // Owned by the SpacePop controller (GetControllerID() == g_SpacePopControllerID).
    bool IsSpacePopShip() const;
    // Flee to a position.
    void SetFleePosition(Vector const* position, float const* distance);
    // Flee from / to an object.
    void SetFleeObject(unsigned int const* objectID, float const* distance, bool dock);
    // Only caller the GCS player hail conversation.
    void SetLastHailPlayer(CContentPlayerState* player);
    // No flee destination.
    void ClearFlee();
    // When set, the event list stops this ship's timer. While set the tether / lead callbacks
    // do nothing.
    void SetCommMuted(bool value);
    bool IsCommMuted() const;
    // A comm line of this ship ended (a SpaceSupport message via the event list).
    void OnCommLineDone();
    // Move the ship to newSystem (null: out of every system) at position /
    // orientation (either may be null).
    void Relocate(CSystemInfo* newSystem, Vector const* position, Matrix const* orientation);
    // Replace the guide by one built from desc.
    void SetGuideFromDesc(CGuideDescBase* desc, bool start);
    // Replace the guide (null: cancel and drop it).
    void SetGuide(CContentGuide* newGuide, bool start, bool reset);
    // Forward an event to the guide's HandleEvent; drop the guide when
    // it is done.
    void ForwardToGuide(pub::Controller::Message msgID, void const* parms);
    // The guide's type, 0 without a guide.
    int GetGuideType() const;
    CContentGuide* GetGuide() const;
    // Whether m_LabelIDs holds labelID. The original writes this walk out at each use, like
    // the HasLabel of the mission solar and mission loot.
    bool HasLabel(unsigned int labelID) const
    {
        std::list<unsigned int>::const_iterator it = m_LabelIDs.begin();
        for (; it != m_LabelIDs.end(); ++it)
        {
            if (*it == labelID)
                return true;
        }
        return false;
    }

    std::list<unsigned int> const& GetLabelIDs() const { return m_LabelIDs; }
    void AddLabelID(unsigned int labelID) { m_LabelIDs.push_back(labelID); }
    CContentPlayerState* GetLastHailPlayer() const { return m_LastHailPlayer; }
    double GetLastHailTime() const { return m_LastHailTime; }
    unsigned int GetCreationKind() const { return m_CreationKind; }
    void SetCommLinesLeft(int value) { m_CommLinesLeft = value; }
    IDString const& GetPilotID() const { return m_PilotID; }
    bool IsExcludedFromShipCount() const { return m_ExcludeFromShipCount != 0; }
    void SetEncounterParamsID(unsigned int id) { m_EncounterParamsID.ID = id; }

private:
    // Unused members of the original are left out; the notes below mark them.
    // Ref-holding; the dtor releases it after m_LabelIDs and before the ship base.
    ContentGuideHandle m_Guide;
    std::list<unsigned int> m_LabelIDs;           // params LabelIDs; the labels HasLabel tests
    // The flee destination kind RequestFleeDestination reads.
    enum FleeState
    {
        FLEE_STATE_GUIDE = 0,
        FLEE_STATE_POSITION = 1,
        FLEE_STATE_OBJECT = 2,        // SetFleeObject without dock: answers FLEE_DEST_OBJECT
        FLEE_STATE_DOCK = 3           // SetFleeObject with dock: answers FLEE_DEST_DOCK
    };
    int m_FleeState = FLEE_STATE_GUIDE;
    float m_FleeDistance = 0.0f;                     // returned as outFloat
    Vector m_FleePosition;
    unsigned int m_FleeObjectID = 0;
    // The player that hailed this ship last (GCS type 5 compares it with the hailing player
    // state); m_LastHailTime is the game time of that hail.
    CContentPlayerState* m_LastHailPlayer = nullptr;
    double m_LastHailTime = -1.0;
    bool m_CommMuted = false;                      // see SetCommMuted
    // params CreationType, mapped by GetCreationType (the name CreationType is taken by
    // CContentCallback's enum).
    unsigned int m_CreationKind;
    // 5 from the ctor and from the event list's timer; each call-back comm line that has
    // played counts it down, at 0 the owning controller gets GUIDE_NOT_FOLLOWED.
    int m_CommLinesLeft = 5;
public:
    // params Longevity: the life LifeTime is refilled to while a player is near or the
    // ship flies in a formation; -1 = never expires (CSystemInfo::UpdateNpcShipLives).
    float Longevity;
private:
    // The original has a float here that the constructor copies from the parameters'
    // unused float; nothing reads it.
    unsigned int m_Loadout;                          // params Loadout
public:
    // params InitialLifeTime: the remaining life; run down by UpdateNpcShipLives at
    // GetNpcShipLifeRate, the ship is destroyed when it drops below 0.
    float LifeTime;
private:
    // The ship's own pilot, which CMissionScript::SubmitNpcPersonality prefers over the pilot
    // of its npcships entry. Cleared by the ctor and never written, so the entry's pilot is
    // always used.
    IDString m_PilotID;
    pub::AI::Personality m_Personality;
    // params ExcludeFromShipCount: when set, CountNpcShipsNear (the encounter density count)
    // skips the ship. Only the params ctor writes it here (0).
    unsigned char m_ExcludeFromShipCount;
    // Cleared by the ctor; the only writer is EncounterParameters::Spawn: the
    // [EncounterParameters] nickname id of the encounter that spawned the ship. Content has
    // no reader.
    IDString m_EncounterParamsID;
};

// Solar NPCs: the [Object] entries of a system ini that carry a pilot, behavior or reputation.
//
// CSystemInfo's full load builds one per [Object] and appends it to the system's list. The
// code is in SolarNpc.cpp.
//
// Retail: Content.dll.

#pragma once

#include "ContentSpaceObj.h"
#include "Core/ContentPlayerState.h"
#include "Common/Watchable.h"
#include "Common/PubAI.h"

class INIReader;

// Parameter block of one [Object], built inline by the system load: CCommReferrable (no
// overrides), then the space object parameters. Its only cleanup is the parameters' handle
// release.
struct CSolarNpcDesc : public CCommReferrable, public CContentSpaceObjParams
{
    int StateGraph = -1;                     // "behavior" (pub::StateGraph::GetStateGraph)
    pub::AI::Personality PilotPersonality;        // "pilot"
    bool HasPersonality = false;            // set when "pilot" resolved
    unsigned int ReputationGroup = 0xffffffff; // "reputation" (GetReputationGroup)
};

// Returns false only when no key matched (the CCommReferrable fallback
// included).
bool __cdecl ParseSolarNpcKey(INIReader* reader, CSolarNpcDesc* desc);

// The reputation handle a solar NPC creates for itself. No members of its own. The ctor runs
// GetReputation and SetAffiliation inside the new-expression, so a throw from either frees
// the block.
struct CSolarNpcReputation : public CContentPlayerStateBase
{
    CSolarNpcReputation(char const* nickname, unsigned int const& group);
    ~CSolarNpcReputation() override = default;
};

// A solar NPC: a space object with comm lines (CCommReferrable, no overrides) and AI content
// callbacks (only CombatStateNotification overridden).
class CSolarNpc : public CContentSpaceObj, public CCommReferrable, public pub::AI::CContentCallback
{
public:
    explicit CSolarNpc(CSolarNpcDesc const* desc);
    // The CContentSpaceObj dtor only.
    ~CSolarNpc() override = default;

    // m_InCombat.
    virtual bool IsInCombat();

    // CContentCallback.
    void CombatStateNotification(CSNType type, Uint objectID, Uint targetID) override;

    void DeleteReputationHandle();
    void SubmitPersonalityState(bool submit);

private:
    // False from the ctor; CombatStateNotification stores (type == CSN_ENGAGE).
    bool m_InCombat = false;
    int m_StateGraph;
    pub::AI::Personality m_Personality;
    bool m_HasPersonality;
};

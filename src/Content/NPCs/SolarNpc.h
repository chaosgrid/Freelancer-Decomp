// Solar NPCs: the [Object] entries of a system ini that carry a pilot, behavior or reputation.
//
// m_SystemInfo's full load (TU58 FUN_06f748a0) builds one per [Object] and appends it to
// CSystemInfo +0x88. The code is in SolarNpc.cpp.
//
// Retail: Content.dll, TU24 (06ed5390-06ed5a70).

#pragma once

#include "NPCs/NpcBase.h"
#include "Core/ContentPlayerState.h"   // CContentPlayerStateBase
#include "Common/Net.h"           // CommReferrable
#include "Common/PubAI.h"           // pub::AI::Personality, pub::AI::ContentCallback

class INIReader;

// Parameter block of one [Object] (retail 0x470 bytes, built inline by TU58): CommReferrable
// at +0 (vtable 06fbbf30, no overrides), the space object parameters at +0x48. Its only
// cleanup is the parameters' handle release.
struct CSolarNpcDesc : public CCommReferrable, public CContentSpaceObjParams
{
    int m_StateGraph = -1;                     // +0x8c "behavior" (pub::m_StateGraph::get_state_graph)
    pub::AI::Personality m_Personality;        // +0x90 "pilot"
    bool m_HasPersonality = false;            // +0x468 set when "pilot" resolved
    unsigned int m_ReputationGroup = 0xffffffff; // +0x46c "reputation" (GetReputationGroup)
};

// FUN_06ed5590: returns false only when no key matched (the CommReferrable fallback
// included).
bool __cdecl ParseSolarNpcKey(INIReader* reader, CSolarNpcDesc* desc);

// The reputation handle a solar NPC creates for itself: base ctor FUN_06eb6be0, own vtable
// 06fb61a0. No members of its own. The inlined ctor runs GetReputation and SetAffiliation
// inside the new-expression's EH state, so a throw from either frees the block.
struct CSolarNpcReputation : public CContentPlayerStateBase
{
    CSolarNpcReputation(char const* nickname, unsigned int const& group);
    ~CSolarNpcReputation() override = default;
};

// Retail 0x548 bytes, vtable 06fb61e0; CommReferrable at +0x118 (no overrides);
// ContentCallback at +0x160 (only combat_state_notification overridden).
class CSolarNpc : public CContentSpaceObj, public CCommReferrable, public pub::AI::CContentCallback
{
public:
    // FUN_06ed5720.
    explicit CSolarNpc(CSolarNpcDesc const* desc);
    // sdd 06ed5910 -> FUN_06eb7230 (the TU20 dtor only).
    ~CSolarNpc() override = default;

    // Slot 1, 06ed59f0 (not disassembled by Ghidra). TODO: slot name unknown.
    virtual bool IsInCombat();

    // ContentCallback +0x1c, 06ed5a00.
    void CombatStateNotification(CSNType type, Uint param1, Uint param2) override;

    // FUN_06ed5940.
    void DeleteReputationHandle();
    // FUN_06ed5960.
    void SubmitPersonalityState(bool submit);

    // +0x164: 0 from the ctor; combat_state_notification stores (Type == 0).
    // TODO: meaning of the CSN type values unknown.
    bool m_InCombat = false;
    int m_StateGraph;                          // +0x168
    pub::AI::Personality m_Personality;        // +0x16c
    bool m_HasPersonality;                    // +0x544
};

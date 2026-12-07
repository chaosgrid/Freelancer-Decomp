// CMissionPlayer, the mission's record of one player: its objective list and the sends of the
// objectives to the client (pub::Player::SetMissionObjectives).
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "MissionObject.h"

#include "Core/ContentPlayerState.h"
#include "Server/Pub.h"

// ---------------------------------------------------------------------------------------
// CMissionPlayer (vtable 06fb85b8)
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06f1b6d0.
CMissionPlayer::CMissionPlayer(unsigned int inPlayerID, CMissionObject* inMission)
    : m_PlayerID(inPlayerID)
    , m_Mission(inMission)
    , m_PlayerState(FindContentPlayerState(inPlayerID))
    , m_TradelanePathChecked(0)
    , m_ForceResendObjectives(0)
{
    // After the vtable store.
    m_Objectives.Owner = this;
}

// 06f0e2b0 -> FUN_06f1cd40.
CMissionPlayer::~CMissionPlayer()
{
    m_SentObjectives.Clear();
}

// FUN_06f1d3d0.
void CMissionPlayer::SetForceResendObjectives(bool value)
{
    m_ForceResendObjectives = value ? 1 : 0;
    if (value)
        return;
    m_SentObjectives.Clear();
}

// LAB_06f1d420.
bool CMissionPlayer::GetForceResendObjectives()
{
    return m_ForceResendObjectives != 0;
}

// FUN_06f1d110.
void CMissionPlayer::SendObjectives()
{
    // The player's live mission must be this one or none.
    if (m_Mission == nullptr)
        return;
    if (FindContentPlayerState(m_Mission->GetPlayerID()) == nullptr)
        return;
    unsigned int liveMission = m_PlayerState->GetLiveMission();
    if (liveMission != m_Mission->GetControllerID() && liveMission != 0)
        return;

    m_Mission->SetObjectiveResendTimer(0.0f);

    // Visible objectives whose BuildDescription succeeds.
    unsigned int count = 0;
    std::list<CMissionObjective*>::const_iterator it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        if ((*it)->GetHidden() != 0)
            continue;
        if ((*it)->BuildDescription())
            ++count;
    }

    if (count == 0)
    {
        pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->GetControllerID(), nullptr, 0,
                                          m_Mission->GetMissionTitle(), m_Mission->GetMissionType(),
                                          m_Mission->GetMissionOffer());
        return;
    }

    // Element ctor FUN_06f1a5d0 (Type 1). Retail quirk: the fill loop below writes one entry
    // per visible objective without the BuildDescription test, so it would write past the
    // array if a BuildDescription failed above (every override returns true).
    pub::Player::MissionObjective* sent = new pub::Player::MissionObjective[count];
    for (unsigned int slot = 0; slot < count; ++slot)
        sent[slot].Type = 1;
    unsigned int index = 0;
    it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        CMissionObjective* objective = *it;
        if (objective->GetHidden() != 0)
        {
            objective->SetIndex(-1);
            continue;
        }
        if (m_ForceResendObjectives == 0 && (objective->GetObjective().Type & 0x10) != 0)
        {
            // Already sent (IsSame on a kept clone)?
            bool known = false;
            std::list<CMissionObjective*>::const_iterator keptIt = m_SentObjectives.GetObjectives().begin();
            for (; keptIt != m_SentObjectives.GetObjectives().end(); ++keptIt)
            {
                if ((*keptIt)->IsSame(objective))
                {
                    known = true;
                    break;
                }
            }
            if (known)
            {
                // Clear 0x100 if set; else 0x20, and then 0x40 if set, otherwise 0x10.
                unsigned int type = objective->GetObjective().Type;
                if ((type & 0x100) != 0)
                {
                    objective->SetObjectiveType(type & ~0x100u);
                }
                else
                {
                    if ((type & 0x20) != 0)
                        objective->SetObjectiveType(type & ~0x20u);
                    type = objective->GetObjective().Type;
                    if ((type & 0x40) != 0)
                        objective->SetObjectiveType(type & ~0x40u);
                    else
                        objective->SetObjectiveType(type & ~0x10u);
                }
            }
            else
            {
                // Keep a clone in +0x28.
                if ((objective->GetObjective().Type & 0x40) != 0)
                    objective->SetObjectiveType(objective->GetObjective().Type & ~0x40u);
                CMissionObjective* kept = objective->Clone();
                m_SentObjectives.PushBack(kept);
            }
        }
        if (objective->GetIDs() == 1)
            objective->SetObjectiveType((objective->GetObjective().Type & 0x80) | 9);
        objective->SetIndex((int)index);
        sent[index].Type = objective->GetObjective().Type;
        sent[index].Description = objective->GetObjective().Description;
        ++index;
    }

    pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->GetControllerID(), sent, count,
                                      m_Mission->GetMissionTitle(), m_Mission->GetMissionType(),
                                      m_Mission->GetMissionOffer());
    delete[] sent;
}

// FUN_06f1cea0.
void CMissionPlayer::ClearObjectives()
{
    m_Objectives.Clear();
}

// FUN_06f1cee0. The placeholder gets Type 0x89 with no null test. Temp is destroyed before
// Backup; both delete their elements.
void CMissionPlayer::SendPlaceholderObjective()
{
    MissionOwnedObjectiveList backup(m_Objectives);
    MissionOwnedObjectiveList temp;

    CMissionObjective* placeholder = nullptr;
    CreateMissionObjective(NNOBJ_TYPE7, m_Mission, &placeholder);
    if (placeholder != nullptr)
        temp.PushBack(placeholder);
    placeholder->SetObjectiveType(0x89);

    m_Objectives = temp;
    SendObjectives();
    m_Objectives = backup;
}

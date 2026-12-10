// CMissionPlayer, the mission's record of one player: its objective list and the sends of the
// objectives to the client (pub::Player::SetMissionObjectives).
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/ContentPlayerState.h"
#include "Server/Pub.h"

// ---------------------------------------------------------------------------------------
// CMissionPlayer
// ---------------------------------------------------------------------------------------

CMissionPlayer::CMissionPlayer(unsigned int inPlayerID, CMissionObject* inMission)
    : m_PlayerID(inPlayerID)
    , m_Mission(inMission)
    , PlayerState(FindContentPlayerState(inPlayerID))
    , m_TradelanePathChecked(0)
    , m_ForceResendObjectives(0)
{
    m_Objectives.Owner = this;
}

// Retail: 0x06f1cd40
CMissionPlayer::~CMissionPlayer()
{
    m_SentObjectives.Clear();
}

// Retail: 0x06f1d3d0
void CMissionPlayer::SetForceResendObjectives(bool value)
{
    m_ForceResendObjectives = value ? 1 : 0;
    if (value)
        return;
    m_SentObjectives.Clear();
}

// Retail: 0x06f1d420
bool CMissionPlayer::GetForceResendObjectives()
{
    return m_ForceResendObjectives != 0;
}

// Retail: 0x06f1d110
void CMissionPlayer::SendObjectives()
{
    // The player's live mission must be this one or none.
    if (m_Mission == nullptr)
        return;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return;
    unsigned int liveMission = PlayerState->GetLiveMission();
    if (liveMission != m_Mission->ControllerID && liveMission != 0)
        return;

    m_Mission->ObjectiveResendTimer = 0.0f;

    // Visible objectives whose BuildDescription succeeds.
    unsigned int count = 0;
    std::list<CMissionObjective*>::const_iterator it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        if ((*it)->Hidden != 0)
            continue;
        if ((*it)->BuildDescription())
            ++count;
    }

    if (count == 0)
    {
        pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->ControllerID, nullptr, 0,
                                          m_Mission->MissionTitle, m_Mission->MissionType,
                                          m_Mission->MissionOffer);
        return;
    }

    // Every element starts with Type 1. As in the original, the fill loop below writes one
    // entry per visible objective without the BuildDescription test, so it would write past
    // the array if a BuildDescription failed above (every override returns true).
    pub::Player::MissionObjective* sent = new pub::Player::MissionObjective[count];
    for (unsigned int slot = 0; slot < count; ++slot)
        sent[slot].Type = 1;
    unsigned int index = 0;
    it = m_Objectives.GetObjectives().begin();
    for (; it != m_Objectives.GetObjectives().end(); ++it)
    {
        CMissionObjective* objective = *it;
        if (objective->Hidden != 0)
        {
            objective->Index = -1;
            continue;
        }
        if (m_ForceResendObjectives == 0 && (objective->Objective.Type & OBJECTIVE_REQUEST_PENDING) != 0)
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
                // Clear 0x100 if set; else the history request, and then 0x40 if set,
                // otherwise the pending request. 0x40 and 0x100 have no known meaning.
                unsigned int type = objective->Objective.Type;
                if ((type & 0x100) != 0)
                {
                    objective->Objective.Type = type & ~0x100u;
                }
                else
                {
                    if ((type & OBJECTIVE_REQUEST_HISTORY) != 0)
                        objective->Objective.Type = type & ~(unsigned int)OBJECTIVE_REQUEST_HISTORY;
                    type = objective->Objective.Type;
                    if ((type & 0x40) != 0)
                        objective->Objective.Type = type & ~0x40u;
                    else
                        objective->Objective.Type = type & ~(unsigned int)OBJECTIVE_REQUEST_PENDING;
                }
            }
            else
            {
                // Keep a clone in m_SentObjectives.
                if ((objective->Objective.Type & 0x40) != 0)
                    objective->Objective.Type = objective->Objective.Type & ~0x40u;
                CMissionObjective* kept = objective->Clone();
                m_SentObjectives.PushBack(kept);
            }
        }
        if (objective->IDs == 1)
            objective->Objective.Type =
                (objective->Objective.Type & OBJECTIVE_REQUEST_RESET) | OBJECTIVE_STATE_NO_NUMBER;
        objective->Index = (int)index;
        sent[index].Type = objective->Objective.Type;
        sent[index].Description = objective->Objective.Description;
        ++index;
    }

    pub::Player::SetMissionObjectives(m_PlayerID, m_Mission->ControllerID, sent, count,
                                      m_Mission->MissionTitle, m_Mission->MissionType,
                                      m_Mission->MissionOffer);
    delete[] sent;
}

// Retail: 0x06f1cea0
void CMissionPlayer::ClearObjectives()
{
    m_Objectives.Clear();
}

// The placeholder gets its Type with no null test. temp is destroyed before
// backup; both delete their elements.
// Retail: 0x06f1cee0
void CMissionPlayer::SendPlaceholderObjective()
{
    MissionOwnedObjectiveList backup(m_Objectives);
    MissionOwnedObjectiveList temp;

    CMissionObjective* placeholder = nullptr;
    CreateMissionObjective(NNOBJ_TEXT, m_Mission, &placeholder);
    if (placeholder != nullptr)
        temp.PushBack(placeholder);
    placeholder->Objective.Type = OBJECTIVE_REQUEST_RESET | OBJECTIVE_STATE_NO_NUMBER;

    m_Objectives = temp;
    SendObjectives();
    m_Objectives = backup;
}

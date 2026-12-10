// The shared interface of the story and mission controllers of Content.dll: IDLL, the message
// handler that Server.dll drives, and the story's mission-event callback and creation parameters.
//
// IDLL is the controller base that Server.dll calls through: HandleMessage and the destructor.
// IStoryMissionEvents is the story's callback interface, passed to mission controllers in their
// create parms. Not a DACOM component. See docs/re/content.md.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

struct IDLL
{
    IDLL();
    IDLL(IDLL const& other);
    IDLL& operator=(IDLL const& other);

    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms) = 0;
    virtual ~IDLL();
};

// The story's callback for mission events, passed to mission controllers by their create
// parms. CStory implements it.
struct IStoryMissionEvents
{
    virtual void OnMissionEvent(unsigned int eventKind, unsigned int chapter,
                                unsigned int controllerID) = 0;
};

// IStoryMissionEvents::OnMissionEvent's eventKind. The story acts on these two and ignores any
// other kind. The names come from the senders: STORY_MISSION_EVENT_JOINED right after the
// player joined the mission (CContentPlayerState::JoinMissionAsGroup: CMissionScript's
// "mission_accepted" / MissionResponse, Mission_01a / 01b), STORY_MISSION_EVENT_SUCCEEDED once
// the mission state became "succeed" (CMissionScript::ApplyDesiredMissionState).
enum StoryMissionEventKind : unsigned int
{
    STORY_MISSION_EVENT_JOINED = 1,
    STORY_MISSION_EVENT_SUCCEEDED = 3,
};

// The story chapters (CStory::SetMissionChapter, CContentPlayerState::m_MissionNumber) the story
// code names itself: the chapter a story mission starts at (CStory::StartMission's chapter and
// controller name) and the chapter after the last mission, where the rank is recalculated and
// the story stops advancing (CStory::FinishMission, HandleMessage).
enum StoryChapter
{
    STORY_CHAPTER_MISSION02 = 7,     // "Mission_02"
    STORY_CHAPTER_MISSION03 = 10,    // "Mission_03"
    STORY_CHAPTER_MISSION04 = 13,    // "Mission_04"
    STORY_CHAPTER_MISSION05 = 16,    // "Mission_05"
    STORY_CHAPTER_MISSION06 = 19,    // "Mission_06"
    STORY_CHAPTER_MISSION07 = 22,    // "Mission_07"
    STORY_CHAPTER_MISSION08 = 25,    // "Mission_08"
    STORY_CHAPTER_MISSION09 = 28,    // "Mission_09"
    STORY_CHAPTER_MISSION10 = 31,    // "Mission_10"
    STORY_CHAPTER_MISSION11 = 34,    // "Mission_11"
    STORY_CHAPTER_MISSION12 = 37,    // "Mission_12"
    STORY_CHAPTER_MISSION13 = 40,    // "Mission_13"
    STORY_CHAPTER_COMPLETE = 42,     // the story is over

    // Further stages at which CContentPlayerState::SetMissionNumber raises the rank (names
    // after the stage name table of ContentStageNames.cpp).
    STORY_CHAPTER_MISSION01B = 3,    // "mission_01b_loaded"
    STORY_CHAPTER_FREETIME_01_02 = 5,
    STORY_CHAPTER_FREETIME_02_03 = 9,
    STORY_CHAPTER_FREETIME_03_04 = 12,
    STORY_CHAPTER_FREETIME_04_05 = 15,
    STORY_CHAPTER_FREETIME_05_06 = 18,
    STORY_CHAPTER_FREETIME_07_08 = 24,
    STORY_CHAPTER_FREETIME_08_09 = 27,
};

// The parms the story hands to a story mission controller it creates: the player and the
// story's callback, both read by the mission constructor.
struct CStoryMissionCreateParms final : pub::Controller::CCreateParms
{
    unsigned int PlayerID;
    IStoryMissionEvents* StoryEvents;
};

// The parms CStory::OnLoad hands to a GenericMission controller: the same two fields, then
// GenericMission's second token, which the GenericMission constructor reads.
struct CStoryOnLoadCreateParms final : pub::Controller::CCreateParms
{
    unsigned int PlayerID;
    IStoryMissionEvents* StoryEvents;
    char GenericMissionPath[0x3c];
};

extern "C" IDLL* __cdecl CreateInstance(unsigned int controllerID, char const* name,
                                        void const* parms);
extern "C" void __cdecl DestroyInstance(IDLL* instance);

// The shared interface of the story and mission controllers of Content.dll: IDLL, the message
// handler that Server.dll drives, and the story's mission-event callback and creation parameters.
//
// IDLL is the controller base that Server.dll calls through (slot 0 HandleMessage, slot 1
// destructor). IStoryMissionEvents is the one-slot secondary facet of Story, passed to mission
// controllers in their CreateParms. Not a DACOM component: no RegisterComponent, no 1.11_* IID.
// See docs/re/content.md.
//
// Retail: Content.dll.

#pragma once

#include "Server/Controller.h"

// Content.dll — shared Server controller interface (docs/re/content.md).
// Not a DACOM component: no RegisterComponent, no 1.11_* IID.

struct IDLL
{
    IDLL();
    IDLL(IDLL const& other);
    IDLL& operator=(IDLL const& other);

    // Slot 0 — message handler (retail thiscall, RET 8). Slot 1 — dtor.
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms) = 0;
    virtual ~IDLL();
};

// Story's one-slot secondary facet, passed to mission controllers by their
// CreateParms. Retail Story+4 uses vtable 06fb4270 -> LAB_06ea6280.
struct IStoryMissionEvents
{
    virtual void OnMissionEvent(unsigned int eventKind, unsigned int chapter,
                                unsigned int controllerID) = 0;
};

// IStoryMissionEvents::OnMissionEvent's EventKind. The story (LAB_06ea6280) acts on these two
// and ignores any other kind. The names are the port's, from the senders: 1 right after the
// player joined the mission (FContentPlayerState::JoinMissionAsGroup: MissionScript's
// "mission_accepted" / MissionResponse, Mission_01a / 01b), 3 once the mission state became
// "succeed" (FMissionScript::ApplyDesiredMissionState).
enum StoryMissionEventKind : unsigned int
{
    STORY_MISSION_EVENT_JOINED = 1,
    STORY_MISSION_EVENT_SUCCEEDED = 3,
};

// The story chapters (FStory::SetMissionChapter, FContentPlayerState::MissionNumber) the story
// code names itself: the chapter a story mission starts at (FStory::StartMission's chapter and
// controller name) and the chapter after the last mission, where the rank is recalculated and
// the story stops advancing (FStory::FinishMission, HandleMessage).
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
    STORY_CHAPTER_COMPLETE = 42      // the story is over
};

// FUN_06ea6ba0 builds this polymorphic parameter object on the stack.
// FUN_06eb75a0 reads PlayerId at +4 and m_StoryEvents at +8 before returning.
struct CStoryMissionCreateParms final : pub::Controller::CCreateParms
{
    unsigned int m_PlayerID;
    IStoryMissionEvents* m_StoryEvents;
};

// The parms CStory::OnLoad (FUN_06ea6900) hands to a GenericMission controller: the same two
// fields, then GenericMission's second token, which the GenericMission ctor reads. That
// buffer runs up to the next local (0x3c bytes).
struct CStoryOnLoadCreateParms final : pub::Controller::CCreateParms
{
    unsigned int m_PlayerID;
    IStoryMissionEvents* m_StoryEvents;
    char m_GenericMissionPath[0x3c];
};

extern "C" IDLL* __cdecl CreateInstance(unsigned int controllerID, char const* name,
                                        void const* parms);
extern "C" void __cdecl DestroyInstance(IDLL* instance);

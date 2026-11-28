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

#include "common_server_controller.h"

// Content.dll — shared Server controller interface (docs/re/content.md).
// Not a DACOM component: no RegisterComponent, no 1.11_* IID.

struct IDLL
{
    IDLL();
    IDLL(IDLL const& Other);
    IDLL& operator=(IDLL const& Other);

    // Slot 0 — message handler (retail thiscall, RET 8). Slot 1 — dtor.
    virtual void HandleMessage(pub::Controller::EMessage MessageId, void const* Parms) = 0;
    virtual ~IDLL();
};

// Story's one-slot secondary facet, passed to mission controllers by their
// CreateParms. Retail Story+4 uses vtable 06fb4270 -> LAB_06ea6280.
struct IStoryMissionEvents
{
    virtual void OnMissionEvent(unsigned int EventKind, unsigned int Chapter,
                                unsigned int ControllerId) = 0;
};

// IStoryMissionEvents::OnMissionEvent's EventKind. The story (LAB_06ea6280) acts on these two
// and ignores any other kind. The names are the port's, from the senders: 1 right after the
// player joined the mission (FContentPlayerState::JoinMissionAsGroup: MissionScript's
// "mission_accepted" / MissionResponse, Mission_01a / 01b), 3 once the mission state became
// "succeed" (FMissionScript::ApplyDesiredMissionState).
enum EStoryMissionEventKind : unsigned int
{
    STORY_MISSION_EVENT_JOINED = 1,
    STORY_MISSION_EVENT_SUCCEEDED = 3,
};

// The story chapters (FStory::SetMissionChapter, FContentPlayerState::MissionNumber) the story
// code names itself: the chapter a story mission starts at (FStory::StartMission's chapter and
// controller name) and the chapter after the last mission, where the rank is recalculated and
// the story stops advancing (FStory::FinishMission, HandleMessage).
enum EStoryChapter
{
    kStoryChapterMission02 = 7,     // "Mission_02"
    kStoryChapterMission03 = 10,    // "Mission_03"
    kStoryChapterMission04 = 13,    // "Mission_04"
    kStoryChapterMission05 = 16,    // "Mission_05"
    kStoryChapterMission06 = 19,    // "Mission_06"
    kStoryChapterMission07 = 22,    // "Mission_07"
    kStoryChapterMission08 = 25,    // "Mission_08"
    kStoryChapterMission09 = 28,    // "Mission_09"
    kStoryChapterMission10 = 31,    // "Mission_10"
    kStoryChapterMission11 = 34,    // "Mission_11"
    kStoryChapterMission12 = 37,    // "Mission_12"
    kStoryChapterMission13 = 40,    // "Mission_13"
    kStoryChapterComplete = 42      // the story is over
};

// FUN_06ea6ba0 builds this polymorphic parameter object on the stack.
// FUN_06eb75a0 reads PlayerId at +4 and StoryEvents at +8 before returning.
struct FStoryMissionCreateParms final : pub::Controller::CreateParms
{
    unsigned int PlayerId;
    IStoryMissionEvents* StoryEvents;
};

extern "C" IDLL* __cdecl CreateInstance(unsigned int ControllerId, char const* Name,
                                        void const* Parms);
extern "C" void __cdecl DestroyInstance(IDLL* Instance);

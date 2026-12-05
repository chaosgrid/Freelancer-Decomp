// Pilot personalities, read from missions\pilots_population.ini and
// missions\pilots_story.ini.
//
// Retail keeps seventeen file-static std::map objects (the pilot map DAT_06fd0aa0 and one map
// per *Block section, DAT_06fd0a8c..DAT_06fd0960) and exposes the functions below to the rest
// of Content.dll.
//
// Retail: Content.dll, TU45.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/PubAI.h"

class INIReader;

// FUN_06f3d400: walk every header of an already opened pilots ini and file
// each *Block section / [Pilot] into its map. Always returns true.
bool __cdecl LoadPilotPersonalities(INIReader* reader);

// FUN_06f3a040: erase every entry of the seventeen maps.
void __cdecl ClearPilotPersonalities();

// FUN_06f3df10: copy the JobBlock named by JobId into Personality->m_JobParams.
// false when JobId is empty or no such JobBlock was loaded.
bool __cdecl ApplyPilotJob(IDString* jobID, pub::AI::Personality* outPersonality);

// FUN_06f3e020: fill a Personality from the [Pilot] named by PilotId.
// false when the pilot is unknown (Personality untouched).
bool __cdecl GetPilotPersonality(unsigned int* pilotID, pub::AI::Personality* outPersonality);

// FUN_06f3dfd0: GetPilotPersonality, then ApplyPilotJob(JobId) when JobId is
// not empty. false when the pilot, or a non-empty job, is unknown.
bool __cdecl GetPilotPersonalityWithJob(unsigned int* pilotID, IDString* jobID,
                                        pub::AI::Personality* outPersonality);

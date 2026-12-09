// Pilot personalities, read from missions\pilots_population.ini and
// missions\pilots_story.ini.
//
// Retail keeps seventeen file-static std::map objects (the pilot map DAT_06fd0aa0 and one map
// per *Block section, DAT_06fd0a8c..DAT_06fd0960) and exposes the functions below to the rest
// of Content.dll.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/PubAI.h"

class INIReader;

// Walk every header of an already opened pilots ini and file
// each *Block section / [Pilot] into its map. Always returns true.
bool __cdecl LoadPilotPersonalities(INIReader* reader);

// Erase every entry of the seventeen maps.
void __cdecl ClearPilotPersonalities();

// Copy the JobBlock named by JobId into Personality->jobParams.
// false when JobId is empty or no such JobBlock was loaded.
bool __cdecl ApplyPilotJob(IDString* jobID, pub::AI::Personality* outPersonality);

// Fill a Personality from the [Pilot] named by PilotId.
// false when the pilot is unknown (Personality untouched).
bool __cdecl GetPilotPersonality(unsigned int* pilotID, pub::AI::Personality* outPersonality);

// GetPilotPersonality, then ApplyPilotJob(JobId) when JobId is
// not empty. false when the pilot, or a non-empty job, is unknown.
bool __cdecl GetPilotPersonalityWithJob(unsigned int* pilotID, IDString* jobID,
                                        pub::AI::Personality* outPersonality);

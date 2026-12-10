// Pilot personalities, read from missions\pilots_population.ini and
// missions\pilots_story.ini.
//
// Seventeen file-static maps (the pilots and one map per *Block section) back the functions
// below.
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

// Copy the JobBlock named by jobID into outPersonality->JobParams.
// false when jobID is empty or no such JobBlock was loaded.
bool __cdecl ApplyPilotJob(IDString* jobID, pub::AI::Personality* outPersonality);

// Fill outPersonality from the [Pilot] named by pilotID.
// false when the pilot is unknown (outPersonality untouched).
bool __cdecl GetPilotPersonality(unsigned int* pilotID, pub::AI::Personality* outPersonality);

// GetPilotPersonality, then ApplyPilotJob(jobID) when jobID is
// not empty. false when the pilot, or a non-empty job, is unknown.
bool __cdecl GetPilotPersonalityWithJob(unsigned int* pilotID, IDString* jobID,
                                        pub::AI::Personality* outPersonality);

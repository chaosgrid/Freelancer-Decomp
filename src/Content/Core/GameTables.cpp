// The loader of the static game tables: LoadContentGameTables reads the data INI files of the
// other Content files (voices, formations, pilots, NPC ships, factions, loot, ranks, news) and
// UnloadContentGameTables releases them. Declared in GameTables.h; the GameSupport ctor and dtor
// call them.
//
// Retail: Content.dll, TU32 (06efe100-06efe8e0).

#include "Core/GameTables.h"

#include "Bases/BaseSupport.h"
#include "Bases/BaseDB.h"
#include "Bases/GenericScripts.h"
#include "Comms/Voices.h"
#include "Bases/LootProps.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/DockQueues.h"         // CountNpcShipsNear (TU53 FUN_06f67440)
#include "NPCs/FactionProps.h"
#include "NPCs/PilotPersonalities.h"
#include "NPCs/NpcArchetypes.h"
#include "SpaceSupport/SpacePop.h"         // SpawnRequest
#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionGen.h"
#include "Encounters/Formations.h"      // LoadFormation, ClearFormations
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"      // pub::SinglePlayer

#include <cstdlib>
#include <utility>
#include <vector>

// FUN_06efe300. One INI_Reader for every file; the result of OpenContentDataINI
// (FUN_06f24280) is never tested, the loader runs regardless.
void __cdecl LoadContentGameTables()
{
    INIReader reader;

    OpenContentDataINI("audio\\voices_space_male.ini", &reader);
    LoadVoiceLines(&reader);                            // FUN_06f67840
    reader.Reset();
    LoadVoiceProperties(&reader);                       // FUN_06fa6760
    reader.Close();

    OpenContentDataINI("audio\\voices_space_female.ini", &reader);
    LoadVoiceLines(&reader);
    reader.Reset();
    LoadVoiceProperties(&reader);
    reader.Close();

    OpenContentDataINI("audio\\voices_recognizable.ini", &reader);
    LoadVoiceLines(&reader);
    reader.Reset();
    LoadVoiceProperties(&reader);
    reader.Close();

    LoadFactionEmpathy("missions\\empathy.ini");        // FUN_06f50880

    OpenContentDataINI("missions\\voice_properties.ini", &reader);
    LoadVoiceProperties(&reader);
    reader.Close();

    OpenContentDataINI("missions\\formations.ini", &reader);
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Formation"))
            LoadFormation(&reader);
    }
    reader.Close();

    OpenContentDataINI("missions\\pilots_population.ini", &reader);
    LoadPilotPersonalities(&reader);
    reader.Close();

    OpenContentDataINI("missions\\pilots_story.ini", &reader);
    LoadPilotPersonalities(&reader);
    reader.Close();

    OpenContentDataINI("missions\\npcships.ini", &reader);
    LoadNpcShipArchs(&reader, &g_NpcShipArchs);          // FUN_06f32510, DAT_06fd0830
    reader.Close();

    OpenContentDataINI("missions\\npcships_test.ini", &reader);
    LoadNpcShipArchs(&reader, &g_NpcShipArchs);
    reader.Close();

    OpenContentDataINI("missions\\faction_prop.ini", &reader);
    LoadFactionProps(&reader);                          // FUN_06f4f870
    reader.Close();

    OpenContentDataINI("equipment\\commodities_per_faction.ini", &reader);
    LoadFactionGoods(&reader);                          // FUN_06f503d0
    reader.Close();

    OpenContentDataINI("missions\\shipclasses.ini", &reader);
    LoadShipClasses(&reader);
    reader.Close();

    OpenContentDataINI("ships\\shiparch.ini", &reader);
    LoadShipMissionProperties(&reader);
    reader.Close();

    OpenContentDataINI("missions\\lootprops.ini", &reader);
    LoadLootProps(&reader);                             // FUN_06f04cb0
    reader.Reset();
    LoadPhantomLoot(&reader);                           // FUN_06f050e0
    reader.Close();

    LoadGcsExclusions("scripts\\GCS\\GCSExcl.ini");      // FUN_06f02330

    OpenContentDataINI("missions\\PTough.ini", &reader);
    LoadPlayerToughnessScale(&reader);
    reader.Close();

    OpenContentDataINI("missions\\RankDiff.ini", &reader);
    LoadRankDifficulties(&reader);
    reader.Close();

    OpenContentDataINI("missions\\news.ini", &reader);
    LoadNewsItems(&reader);                             // FUN_06eb44c0
    reader.Close();
}

// FUN_06efe870 (tail jump into FUN_06efd070).
void __cdecl UnloadContentGameTables()
{
    ClearRankDifficulties();
    UnloadContentBases();                               // FUN_06eabe80
    ClearSystemInfos();
    ClearShipClasses();
    UnloadFactionEmpathy();                             // FUN_06f50ed0
    UnloadFactionProps();                               // FUN_06f506a0
    ClearNpcShipArchs();                                // FUN_06f32850
    ClearPilotPersonalities();
    ClearFormations();
}

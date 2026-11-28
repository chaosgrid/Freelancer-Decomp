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
#include "SpaceSupport/SpacePop.h"         // FSpawnRequest
#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionGen.h"
#include "Encounters/Formations.h"      // LoadFormation, ClearFormations
#include "Universe/SystemInfo.h"
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"      // pub::SinglePlayer

#include <cstdlib>
#include <utility>
#include <vector>

// FUN_06efe300. One INI_Reader for every file; the result of OpenContentDataIni
// (FUN_06f24280) is never tested, the loader runs regardless.
void __cdecl LoadContentGameTables()
{
    INI_Reader Reader;

    OpenContentDataIni("audio\\voices_space_male.ini", &Reader);
    LoadVoiceLines(&Reader);                            // FUN_06f67840
    Reader.reset();
    LoadVoiceProperties(&Reader);                       // FUN_06fa6760
    Reader.close();

    OpenContentDataIni("audio\\voices_space_female.ini", &Reader);
    LoadVoiceLines(&Reader);
    Reader.reset();
    LoadVoiceProperties(&Reader);
    Reader.close();

    OpenContentDataIni("audio\\voices_recognizable.ini", &Reader);
    LoadVoiceLines(&Reader);
    Reader.reset();
    LoadVoiceProperties(&Reader);
    Reader.close();

    LoadFactionEmpathy("missions\\empathy.ini");        // FUN_06f50880

    OpenContentDataIni("missions\\voice_properties.ini", &Reader);
    LoadVoiceProperties(&Reader);
    Reader.close();

    OpenContentDataIni("missions\\formations.ini", &Reader);
    while (Reader.read_header())
    {
        if (Reader.is_header("Formation"))
            LoadFormation(&Reader);
    }
    Reader.close();

    OpenContentDataIni("missions\\pilots_population.ini", &Reader);
    LoadPilotPersonalities(&Reader);
    Reader.close();

    OpenContentDataIni("missions\\pilots_story.ini", &Reader);
    LoadPilotPersonalities(&Reader);
    Reader.close();

    OpenContentDataIni("missions\\npcships.ini", &Reader);
    LoadNpcShipArchs(&Reader, &GNpcShipArchs);          // FUN_06f32510, DAT_06fd0830
    Reader.close();

    OpenContentDataIni("missions\\npcships_test.ini", &Reader);
    LoadNpcShipArchs(&Reader, &GNpcShipArchs);
    Reader.close();

    OpenContentDataIni("missions\\faction_prop.ini", &Reader);
    LoadFactionProps(&Reader);                          // FUN_06f4f870
    Reader.close();

    OpenContentDataIni("equipment\\commodities_per_faction.ini", &Reader);
    LoadFactionGoods(&Reader);                          // FUN_06f503d0
    Reader.close();

    OpenContentDataIni("missions\\shipclasses.ini", &Reader);
    LoadShipClasses(&Reader);
    Reader.close();

    OpenContentDataIni("ships\\shiparch.ini", &Reader);
    LoadShipMissionProperties(&Reader);
    Reader.close();

    OpenContentDataIni("missions\\lootprops.ini", &Reader);
    LoadLootProps(&Reader);                             // FUN_06f04cb0
    Reader.reset();
    LoadPhantomLoot(&Reader);                           // FUN_06f050e0
    Reader.close();

    LoadGcsExclusions("scripts\\GCS\\GCSExcl.ini");      // FUN_06f02330

    OpenContentDataIni("missions\\PTough.ini", &Reader);
    LoadPlayerToughnessScale(&Reader);
    Reader.close();

    OpenContentDataIni("missions\\RankDiff.ini", &Reader);
    LoadRankDifficulties(&Reader);
    Reader.close();

    OpenContentDataIni("missions\\news.ini", &Reader);
    LoadNewsItems(&Reader);                             // FUN_06eb44c0
    Reader.close();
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

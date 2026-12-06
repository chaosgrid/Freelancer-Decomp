// Creation of a world solar from a system ini [Object] section, and the planet sphere detail
// setting.
//
// The declarations are in SolarWorld.h.
//
// Retail: freelancer.exe, the solar spawn FUN_00548a20.

#include "SolarWorld.h"

#include "Core/Player.h"
#include "Common/CliArch.h" // Archetype::LoadMountedEquipmentCompanions / HookUpInstanceTreeMaterials
#include "Space/Objects/ClientSolarGameobj.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientObjDB.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"

#include <cstdarg>
#include <cstdint>

#include <cstdio>
#include <cstring>
#include <new>
#include <windows.h>

// The anim-name list CSolar::ReadObj fills ("anim" keys) is CSolar::CreateParms::ContinualAnims,
// a std::list member: Parms' destructor frees it, as retail's inlined ~CreateParms does on both
// exits.
bool SpawnWorldSolarFromObjectSection(INIReader& reader)
{
    // FUN_00548a20. Vibe::Verify in ReadObj is seeded by
    // SolarReps::LoadObjectVibesFromSystemINI during Universe::LoadSystemFile.

    // The reader's position at the section start, restored before the client half re-reads
    // the section.
    INIReader::State sectionStart;
    reader.GetState(sectionStart);

    // Built in retail's order (FUN_0052e0a0 on the CSimple head, FUN_004cdc10 on the costume).
    // Value-initialisation zeroes what retail leaves unwritten (+0x74..+0x90); ReadObj fills
    // the rest.
    CSolar::CreateParms parms{};
    InitCreateParmsScratchRetail(&parms);
    parms.dockingBaseID = 0;
    parms.vibeID = 0xffffffff;
    parms.spaceCostume.m_PartIDs[0] = 0;
    parms.spaceCostume.m_PartIDs[1] = 0;
    parms.spaceCostume.m_PartIDs[2] = 0;
    parms.spaceCostume.m_PartIDs[3] = 0;
    parms.spaceCostume.m_AccessoryCount = 0;
    parms.voiceID = 0;
    parms.nicknameSrc.Clear();
    parms.visitValue = 0;
    parms.parentNicknameID = 0;                    // ID_String::clear
    parms.destructible = 0;
    parms.dynamic = 0;
    parms.destSystem = 0;
    parms.destGateID = 0;                          // ID_String::clear
    parms.prevRing = 0;
    parms.nextRing = 0;
    parms.tradelaneSpaceNameID = 0;
    parms.atmosphereRange = 0.0f;
    parms.dockWithBaseID = 0;

    // ReadObj's bool is not looked at -- the archetype it returned is. Parms.objDB is set
    // before that test.
    Archetype::CSolarArchetype* outArch = nullptr;
    CSolar::ReadObj(reader, outArch, parms);
    parms.objDB = GetClientObjDB();
    if (outArch == nullptr)
    {
        return false;
    }

    outArch->Load();

    // Retail has no failure path after the allocation.
    CClientGameobj* const go = ClientGameobjCreateSolar();

    // Slot 90 returns nothing; retail goes on without a check.
    go->Create(outArch);

    // Narrowed to a CSolar, then CSolar::init with no null test.
    CObject* const obj = go->GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    solar->Init(parms);

    // No null test on the companion.
    outArch->m_Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    // The client half FUN_005485c0 (ring / burn_color / dock_script / voice / m_JumpEffect /
    // star, then the nebula).
    reader.SetState(sectionStart);
    static_cast<CClientSolarGameobj*>(go)->ReadINI(reader);

    ClientObjDB_RegisterGameobj(go); // FUN_00540c30(Go, 0)

    outArch->Release();
    return true;
}

void SolarSpheresApplyDetail(float detail)
{
    // FUN_005488a0. The whole computation stays on the x87 stack (extended precision), so it
    // is done in double here. An unordered T passes both clamps.
    double t = (double)detail + (double)detail - 1.0;
    if (t > 1.0)
        t = 1.0;
    else if (t < 0.0)
        t = 0.0;

    int const tessellation = (int)(3.0 * t + 7.0);
    int const level = (int)(3.5 - (t + t));

    // FUN_00540fc0 on bucket 2 (solars).
    int const solarKind = 2;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&solarKind); go != nullptr;
         go = go->GetListNext())
    {
        // Solar buckets only hold solars, so the null is never read.
        CObject* const obj = go->GetObject();
        CSolar* solar = nullptr;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
            solar = static_cast<CSolar*>(obj);
        if (((unsigned char)solar->m_TypeBits & 7) == 0)
            continue;

        // The engine instance queried for "1.11_ISphereMesh" through IEngine +0x78.
        CObject* simple = nullptr;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            simple = obj;
        ISphereMesh* sphere = nullptr;
        Genresult const result = DALib::g_Engine->QueryInstance(
            simple->GetIndex(),
            Iids::g_SphereMesh, reinterpret_cast<void**>(&sphere));
        if (result < 0)
        {
            // A failed query still releases whatever came back.
            if (sphere != nullptr)
                sphere->Release();
            continue;
        }

        sphere->SetMaxTessellationLevel(tessellation);
        sphere->SetLODDistanceScale((float)level);
        if (sphere != nullptr)
            sphere->Release();
    }
}

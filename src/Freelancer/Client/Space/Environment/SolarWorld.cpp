// Creation of a world solar from a system ini [Object] section, and the planet sphere detail
// setting.
//
// The declarations are in SolarWorld.h.

#include "SolarWorld.h"

#include "Core/Player.h"
#include "Common/CliArch.h"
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
// Retail: 0x00548a20
bool SpawnWorldSolarFromObjectSection(INIReader& reader)
{
    // Vibe::Verify in ReadObj is seeded by
    // SolarReps::LoadObjectVibesFromSystemINI during Universe::LoadSystemFile.

    // The reader's position at the section start, restored before the client half re-reads
    // the section.
    INIReader::State sectionStart;
    reader.GetState(sectionStart);

    // The CSimple head holds its defaults and the costume is reset next. Value-initialisation
    // zeroes the fields the original leaves unwritten; ReadObj fills the rest.
    CSolar::CreateParms parms{};
    parms.DockingBaseID = 0;
    parms.VibeID = 0xffffffff;
    parms.SpaceCostume.PartIDs[0] = 0;
    parms.SpaceCostume.PartIDs[1] = 0;
    parms.SpaceCostume.PartIDs[2] = 0;
    parms.SpaceCostume.PartIDs[3] = 0;
    parms.SpaceCostume.AccessoryCount = 0;
    parms.VoiceID = 0;
    parms.NicknameSrc.Clear();
    parms.VisitValue = 0;
    parms.ParentNicknameID = 0;                    // IDString::Clear
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;                          // IDString::Clear
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    // ReadObj's bool is not looked at -- the archetype it returned is. Parms.ObjDB is set
    // before that test.
    Archetype::CSolarArchetype* outArch = nullptr;
    CSolar::ReadObj(reader, outArch, parms);
    parms.ObjDB = GetClientObjDB();
    if (outArch == nullptr)
    {
        return false;
    }

    outArch->Load();

    // Retail has no failure path after the allocation.
    CClientGameobj* const go = ClientGameobjCreateSolar();

    // Create returns nothing; the original goes on without a check.
    go->Create(outArch);

    // Narrowed to a CSolar, then CSolar::Init with no null test.
    CObject* const obj = go->GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    solar->Init(parms);

    // No null test on the companion.
    outArch->Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.Equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    // The client half reads ring / burn_color / dock_script / voice / the jump effect / star,
    // then the nebula.
    reader.SetState(sectionStart);
    static_cast<CClientSolarGameobj*>(go)->ReadINI(reader);

    ClientObjDB_RegisterGameobj(go);

    outArch->Release();
    return true;
}

// Retail: 0x005488a0
void SolarSpheresApplyDetail(float detail)
{
    // The whole computation stays on the x87 stack (extended precision), so it is done in
    // double here. An unordered t passes both clamps.
    double t = (double)detail + (double)detail - 1.0;
    if (t > 1.0)
        t = 1.0;
    else if (t < 0.0)
        t = 0.0;

    int const tessellation = (int)(3.0 * t + 7.0);
    int const level = (int)(3.5 - (t + t));

    // Bucket 2 holds the solars.
    int const solarKind = 2;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&solarKind); go != nullptr;
         go = go->GetListNext())
    {
        // Solar buckets only hold solars, so the null is never read.
        CObject* const obj = go->GetObject();
        CSolar* solar = nullptr;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
            solar = static_cast<CSolar*>(obj);
        if (((unsigned char)solar->GetType() & 7) == 0)
            continue;

        // The engine instance queried for its ISphereMesh.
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

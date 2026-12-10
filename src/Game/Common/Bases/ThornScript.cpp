// The Thorn script glue: ThornGetUserString / Int / Float, ThornGetRenderType, ThornScriptLoad,
// ThornScriptDestroy and ThornScriptGetCsys.
//
// RoomData reads a room's scene through these (RoomData.cpp). Declared in
// ThornScript.h.
//
// Retail: Common.dll, Common\ThornScript.cpp.

#include "Common/ThornScript.h"
#include "Port/MsvcrtCompat.h"
#include "Core/MsvcrtAtof.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

// Constants local to this file.
namespace
{
    const char g_ThornScriptSource[] = "E:\FL\Scratch\Source\Common\ThornScript.cpp";
} // namespace

// No null test on anything.
// Retail: 0x0627bc60
char const* __cdecl ThornGetUserString(IScriptEngine* engine, int index, char const* key)
{
    void* entityName = engine->GetEntityHandle(index);
    char* out = nullptr;
    Genresult cr = engine->GetUserProp(entityName, key, &out);
    if (cr != 0)
        return nullptr;
    return out;
}

// ThornGetUserString inlined. No null test on out.
// Retail: 0x0627bd00
bool __cdecl ThornGetUserInt(IScriptEngine* engine, int index, char const* key, int* out)
{
    char const* text = ThornGetUserString(engine, index, key);
    if (text == nullptr)
        return false;
    *out = (int)MsvcrtAtoi(text);
    return true;
}

// Retail: 0x0627bca0
bool __cdecl ThornGetUserFloat(IScriptEngine* engine, int index, char const* key, float* out)
{
    char const* text = ThornGetUserString(engine, index, key);
    if (text == nullptr)
        return false;
    *out = (float)MsvcrtAtof(text); // MSVCRT.DLL atof
    return true;
}

// The second argument is ignored, as in the original; no null test of entity.
// Retail: 0x0627bd60
unsigned long __cdecl ThornGetRenderType(ThornEntity const* entity, char const* unused)
{
    (void)unused;
    unsigned char const flags = entity->UsrFlg;
    unsigned long result = (flags & 1) != 0 ? 1ul : 0ul;
    if (((flags >> 1) & 1) != 0)
        result = 2;
    return result;
}

// Retail: 0x0627b8f0
IScriptEngine* __cdecl ThornScriptLoad(char const* path)
{
    if (path == nullptr || path[0] == '\0')
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ThornScriptSource, 0x18,
              "Skipping null script filename...\n");
        return nullptr;
    }

    // None of the CreateInstance / QueryInterface / Release results is tested.
    ICOManager* const manager = DALib::g_Dacom;

    static_assert(sizeof(AggregatedComponentDesc) == 0x14, "retail descriptor is 0x14 bytes");
    AggregatedComponentDesc desc;
    desc.Size = 0x14;
    desc.InterfaceName = "IScriptEngine";
    desc.Outer = nullptr;
    desc.InnerOut = nullptr;
    desc.Value = 0;

    void* instance = nullptr;
    manager->CreateInstance(&desc, &instance);

    void* queried = nullptr;
    IDAComponent* const component = static_cast<IDAComponent*>(instance);
    component->QueryInterface(Iids::g_ScriptEngine, &queried);
    component->Release();
    IScriptEngine* engine = static_cast<IScriptEngine*>(queried);

    IFileSystem* filesys = nullptr;
    DAEngineCreateFilesystem(path, &filesys, "DOS");
    if (filesys != nullptr)
    {
        // Hands the script file to the engine.
        engine->Load(filesys);
        DAEngineReleaseFilesystem(&filesys);
        return engine;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot load script file %s\n", g_ThornScriptSource, 0x30,
          path);
    engine->Release();
    return nullptr;
}

// Retail: 0x0627ba10
void __cdecl ThornScriptDestroy(IScriptEngine** engine)
{
    // The outer pointer is not tested.
    if (*engine != nullptr)
    {
        (*engine)->Release();
        *engine = nullptr;
    }
}

// Retail: 0x0627ba30
Csys __cdecl ThornScriptGetCsys(IScriptEngine* engine, char const* actorName)
{
    // The first THORN_ENTITY_DEFORMABLE entity that matches gives the frame. With a null
    // actorName an entity without an "actor" property matches and a "player" actor is skipped.
    Csys out;
    out.SetIdentity();
    if (engine == nullptr)
        return out;

    int const count = (int)engine->GetEntityCount();
    int index = 0;
    for (index = 0; index < count; ++index)
    {
        ThornEntity const* const entity = static_cast<ThornEntity const*>(engine->GetEntityDesc(index));
        if (entity == nullptr || entity->Type != THORN_ENTITY_DEFORMABLE)
            continue;

        float const floorHeight = entity->FloorHeight;
        void* const name = engine->GetEntityHandle(index);
        char* value = nullptr;
        char const* actor = nullptr;
        if (engine->GetUserProp(name, "actor", &value) == 0)
            actor = value;

        bool match = false;
        if (actorName == nullptr)
            match = actor == nullptr || CallDacomStricmp(actor, "player") != 0;
        else
            match = actor != nullptr && CallDacomStricmp(actor, actorName) == 0;
        if (!match)
            continue;

        // y comes from the floor height, not the entity position.
        Vector const position = {entity->Pos.x, floorHeight, entity->Pos.z};
        CsysFromPosOrient(out, position, entity->Orient);
        return out;
    }

    out.SetIdentity();
    return out;
}

// The Thorn script glue: ThornGetUserString / Int / Float, ThornGetRenderType, ThornScriptLoad,
// ThornScriptDestroy and ThornScriptGetCsys.
//
// RoomData reads a room's scene through these (common_roomdata.cpp). Declared in
// common_thornscript.h.
//
// Retail: Common.dll, Common\ThornScript.cpp.

#include "common_thornscript.h"
#include "msvcrt_compat.h"         // MsvcrtAtoi
#include "Core/msvcrt_atof.h"      // MsvcrtAtof
#include "common_id.h"
#include "common_ini.h"
#include "common_misc.h"
#include "DALib.h"
#include "dacom.h"
#include "Core/common_dacom_stricmp.h"
#include "x86math.h"

#include <cmath>
#include <cstring>

namespace
{
    const char kThornScriptSource[] = "E:\FL\Scratch\Source\Common\ThornScript.cpp";
}

char const* __cdecl ThornGetUserString(IScriptEngine* Engine, int Index, char const* Key)
{
    // 0627bc60: slot 7 (+0x1c, entity name by index), slot 33 (+0x84, user property). No null
    // test on anything.
    void* EntityName = Engine->GetEntityHandle(Index);
    char* Out = nullptr;
    GENRESULT Cr = Engine->GetUserProp(EntityName, Key, &Out);
    if (Cr != 0)
        return nullptr;
    return Out;
}

bool __cdecl ThornGetUserInt(IScriptEngine* Engine, int Index, char const* Key, int* Out)
{
    // 0627bd00 (ThornGetUserString inlined). No null test on Out.
    char const* Text = ThornGetUserString(Engine, Index, Key);
    if (Text == nullptr)
        return false;
    *Out = static_cast<int>(MsvcrtAtoi(Text));
    return true;
}

bool __cdecl ThornGetUserFloat(IScriptEngine* Engine, int Index, char const* Key, float* Out)
{
    // 0627bca0
    char const* Text = ThornGetUserString(Engine, Index, Key);
    if (Text == nullptr)
        return false;
    *Out = static_cast<float>(MsvcrtAtof(Text)); // MSVCRT.DLL atof, IAT 063992f0
    return true;
}

unsigned long __cdecl ThornGetRenderType(ThornEntity const* Entity, char const* Unused)
{
    // 0627bd60. Retail ignores the second argument; no null test of Entity (UsrFlg +0x42).
    (void)Unused;
    unsigned char const Flags = Entity->UsrFlg;
    unsigned long Result = (Flags & 1u) != 0 ? 1ul : 0ul;
    if (((Flags >> 1) & 1u) != 0)
        Result = 2ul;
    return Result;
}

IScriptEngine* __cdecl ThornScriptLoad(char const* Path)
{
    // RVA 0x1b8f0.
    if (Path == nullptr || Path[0] == '\0')
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: %s", kThornScriptSource, 0x18,
              "Skipping null script filename...\n");
        return nullptr;
    }

    // None of the CreateInstance / QueryInterface / Release results is tested.
    ICOManager* const Manager = DALib::g_Dacom;

    static_assert(sizeof(FAGGDESC14) == 0x14, "retail descriptor is 0x14 bytes");
    FAGGDESC14 Desc;
    Desc.Size = 0x14;
    Desc.NameAt4 = "IScriptEngine";
    Desc.OuterUnknown = nullptr;
    Desc.InnerUnknown = nullptr;
    Desc.Reserved10 = 0;

    void* Instance = nullptr;
    Manager->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), &Instance);

    void* Queried = nullptr;
    IDAComponent* const Component = static_cast<IDAComponent*>(Instance);
    Component->QueryInterface(Iids::ScriptEngine, &Queried);
    Component->Release();
    IScriptEngine* Engine = static_cast<IScriptEngine*>(Queried);

    IFileSystem* Filesys = nullptr;
    DAEngine_create_filesystem(Path, &Filesys, "DOS");
    if (Filesys != nullptr)
    {
        // Slot 4 (+0x10) hands the script file to the engine.
        Engine->Load(Filesys);
        DAEngine_release_filesystem(&Filesys);
        return Engine;
    }

    FDUMP(kFdumpError, "%s(%d) : *** ERROR: Cannot load script file %s\n", kThornScriptSource, 0x30,
          Path);
    Engine->Release();
    return nullptr;
}

void __cdecl ThornScriptDestroy(IScriptEngine** Engine)
{
    // RVA 0x1ba10, ICF-folded with DAEngine_release_filesystem. The outer pointer is not
    // tested.
    if (*Engine != nullptr)
    {
        (*Engine)->Release();
        *Engine = nullptr;
    }
}

Csys __cdecl ThornScriptGetCsys(IScriptEngine* Engine, char const* ActorName)
{
    // 0627ba30. The first type-2 entity that matches gives the frame. With a null ActorName an
    // entity without an "actor" property matches and a "player" actor is skipped.
    Csys Out;
    Out.set_identity();
    if (Engine == nullptr)
        return Out;

    int const Count = static_cast<int>(Engine->GetEntityCount());
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
    {
        ThornEntity const* const Entity = static_cast<ThornEntity const*>(Engine->GetEntityDesc(Index));
        if (Entity == nullptr || Entity->Type != kThornEntityDeformable)
            continue;

        float const FloorHeight = Entity->FloorHeight; // +0x44
        void* const Name = Engine->GetEntityHandle(Index);
        char* Value = nullptr;
        char const* Actor = nullptr;
        if (Engine->GetUserProp(Name, "actor", &Value) == 0)
            Actor = Value;

        bool bMatch = false;
        if (ActorName == nullptr)
            bMatch = Actor == nullptr || CallDacomStricmp(Actor, "player") != 0;
        else
            bMatch = Actor != nullptr && CallDacomStricmp(Actor, ActorName) == 0;
        if (!bMatch)
            continue;

        // y comes from the floor height, not the entity position.
        Vector const Position = {Entity->Pos.x, FloorHeight, Entity->Pos.z};
        CsysFromPosOrient(Out, Position, Entity->Orient);
        return Out;
    }

    Out.set_identity();
    return Out;
}

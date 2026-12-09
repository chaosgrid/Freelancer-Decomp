// Loading of a AnimScriptSet: counts the named animation scripts of a .cmp mesh and copies
// their names and durations into the set. The struct is declared in AnimScriptSet.h.
//
// Retail: freelancer.exe, no source path string of its own.

#include "AnimScriptSet.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"
#include "EngBase/EngBase.h"

#include <new>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The counting callback: ++*Context. The name is not read.
    // Retail: 0x00555b90
    void __cdecl CountScriptName(char const* /*Name*/, void* context)
    {
        AnimScriptSet* set = static_cast<AnimScriptSet*>(context);
        ++set->Count;
    }

    // The filling callback: copy the name into Names[cursor], store
    // Anim +0x18 (GetNamedDuration) of it on the script being enumerated into
    // Durations[cursor], advance the cursor.
    // Retail: 0x00555ba0
    void __cdecl FillScriptName(char const* name, void* context)
    {
        AnimScriptSet* set = static_cast<AnimScriptSet*>(context);
        MallocStrcpy(&set->Names[set->FillCursor], name);
        set->Durations[set->FillCursor] =
            DALib::g_Anim->GetNamedDuration(reinterpret_cast<void*>(set->LoadScript), name);
        ++set->FillCursor;
    }
} // namespace

// Retail: 0x00555a40
void AnimScriptSet::Init()
{
    Count = 0;
    Names = nullptr;
    Durations = nullptr;
    Script = 0xffffffff;
    LoadScript = 0xffffffff;
    FillCursor = 0;
}

// Retail: 0x00555a70
void AnimScriptSet::Reset()
{
    Count = 0;
    Names = nullptr;
    Durations = nullptr;
    Script = 0xffffffff;
    LoadScript = 0xffffffff;
    FillCursor = 0;
}

// Retail: 0x00555a90
void AnimScriptSet::Destroy()
{
    int index = 0;
    for (index = 0; index < Count; ++index)
        MallocStrfree(&Names[index]);
    if (Names != nullptr)
    {
        operator delete(Names);
        Names = nullptr;
    }
    if (Durations != nullptr)
    {
        operator delete(Durations);
        Durations = nullptr;
    }
    Count = 0;
    if (Script != 0xffffffff)
    {
        DALib::g_Anim->CloseScript(reinterpret_cast<void*>(Script));
        Script = 0xffffffff;
    }
    Script = 0xffffffff;
    LoadScript = 0xffffffff;
    Count = 0;
    Names = nullptr;
    Durations = nullptr;
    FillCursor = 0;
}

int AnimScriptSet::Find(char const* name) const
{
    // FUN_00555b20: an inlined strcmp against each name in order.
    int index = 0;
    for (index = 0; index < Count; ++index)
    {
        if (strcmp(name, Names[index]) == 0)
            return index;
    }
    return -1;
}

// Retail: 0x00555bf0
int AnimScriptSet::Load(unsigned long newScript)
{
    Script = newScript;
    LoadScript = newScript;
    if (newScript != 0xffffffff)
    {
        // Count the names.
        Count = 0;
        DALib::g_Anim->EnumScriptNames(&CountScriptName,
                                     reinterpret_cast<void*>(newScript), this);
        // One pointer and one float per name.
        Names = static_cast<char**>(operator new((size_t)Count * 4));
        Durations = static_cast<float*>(operator new((size_t)Count * 4));
        FillCursor = 0;
        // Fill them.
        DALib::g_Anim->EnumScriptNames(&FillScriptName,
                                     reinterpret_cast<void*>(LoadScript), this);
    }
    int result = Count;
    LoadScript = 0xffffffff;
    FillCursor = 0;
    return result;
}

unsigned long AnimScriptSet::Play(InstanceIndex root, int index)
{
    // FUN_00555c70: Anim +0x24 (Script, Root, Names[Index], 0, 0).
    return DALib::g_Anim->PlayScript(reinterpret_cast<void*>(Script), root, Names[index], nullptr,
                                   nullptr);
}

void AnimScriptSetStopPlayback(unsigned long* playback)
{
    // FUN_00555ca0: Anim +0x38 then Anim +0x28 on the playback, then -1.
    if (*playback == 0xffffffff)
        return;
    DALib::g_Anim->StopPlayback(*playback);
    DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(*playback));
    *playback = 0xffffffff;
}

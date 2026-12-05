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
    // FUN_00555b90 (cdecl) -- the counting callback: ++*Context. The name is not read.
    void __cdecl CountScriptName(char const* /*Name*/, void* context)
    {
        AnimScriptSet* set = static_cast<AnimScriptSet*>(context);
        ++set->m_Count;
    }

    // FUN_00555ba0 (cdecl) -- the filling callback: copy the name into Names[cursor], store
    // Anim +0x18 (GetNamedDuration) of it on the script being enumerated into
    // Durations[cursor], advance the cursor.
    void __cdecl FillScriptName(char const* name, void* context)
    {
        AnimScriptSet* set = static_cast<AnimScriptSet*>(context);
        MallocStrcpy(&set->m_Names[set->m_FillCursor], name);
        set->m_Durations[set->m_FillCursor] =
            DALib::g_Anim->GetNamedDuration(reinterpret_cast<void*>(set->m_LoadScript), name);
        ++set->m_FillCursor;
    }
} // namespace

void AnimScriptSet::Init()
{
    // FUN_00555a40.
    m_Count = 0;
    m_Names = nullptr;
    m_Durations = nullptr;
    m_Script = 0xffffffff;
    m_LoadScript = 0xffffffff;
    m_FillCursor = 0;
}

void AnimScriptSet::Reset()
{
    // FUN_00555a70.
    m_Count = 0;
    m_Names = nullptr;
    m_Durations = nullptr;
    m_Script = 0xffffffff;
    m_LoadScript = 0xffffffff;
    m_FillCursor = 0;
}

void AnimScriptSet::Destroy()
{
    // FUN_00555a90.
    int index = 0;
    for (index = 0; index < m_Count; ++index)
        MallocStrfree(&m_Names[index]);
    if (m_Names != nullptr)
    {
        operator delete(m_Names);
        m_Names = nullptr;
    }
    if (m_Durations != nullptr)
    {
        operator delete(m_Durations);
        m_Durations = nullptr;
    }
    m_Count = 0;
    if (m_Script != 0xffffffff)
    {
        DALib::g_Anim->CloseScript(reinterpret_cast<void*>(m_Script));
        m_Script = 0xffffffff;
    }
    m_Script = 0xffffffff;
    m_LoadScript = 0xffffffff;
    m_Count = 0;
    m_Names = nullptr;
    m_Durations = nullptr;
    m_FillCursor = 0;
}

int AnimScriptSet::Find(char const* name) const
{
    // FUN_00555b20: an inlined strcmp against each name in order.
    int index = 0;
    for (index = 0; index < m_Count; ++index)
    {
        if (strcmp(name, m_Names[index]) == 0)
            return index;
    }
    return -1;
}

int AnimScriptSet::Load(unsigned long newScript)
{
    // FUN_00555bf0.
    m_Script = newScript;
    m_LoadScript = newScript;
    if (newScript != 0xffffffff)
    {
        // Count the names.
        m_Count = 0;
        DALib::g_Anim->EnumScriptNames(&CountScriptName,
                                     reinterpret_cast<void*>(newScript), this);
        // One pointer and one float per name.
        m_Names = static_cast<char**>(operator new((size_t)m_Count * 4));
        m_Durations = static_cast<float*>(operator new((size_t)m_Count * 4));
        m_FillCursor = 0;
        // Fill them.
        DALib::g_Anim->EnumScriptNames(&FillScriptName,
                                     reinterpret_cast<void*>(m_LoadScript), this);
    }
    int result = m_Count;
    m_LoadScript = 0xffffffff;
    m_FillCursor = 0;
    return result;
}

unsigned long AnimScriptSet::Play(InstanceIndex root, int index)
{
    // FUN_00555c70: Anim +0x24 (Script, Root, Names[Index], 0, 0).
    return DALib::g_Anim->PlayScript(reinterpret_cast<void*>(m_Script), root, m_Names[index], nullptr,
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

// The hardpoint lookups of an engine instance: FindHardpoint and its object and parent space
// variants, HardpointToWorld, and CHardpointSummary, the enumeration of all the hardpoints of an
// instance. The record they fill, HardpointInfo, is in EngBase/HardpointInfo.h.
//
// Implemented in Objects/Hierarchy.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "EngBase/HardpointInfo.h"
#include "EngBase/IEngineInstance.h"
#include "Csys.h"

// ---------------------------------------------------------------------------
// Hardpoint lookup.
// The shared core walks the engine instance tree: the engine turns the handle into an
// instance, the hardpoint store answers a {name, CRC32} query against it, the instance is
// released, and its children are enumerated for the recursion. On a hit the handle of the
// node it was found on comes back through outHandle.
// ---------------------------------------------------------------------------

// The search with the info discarded.
COMMON_API bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle);
// Object space: the info comes back exactly as the hardpoint store holds it.
// retail: FindHardpoint_OS
COMMON_API bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// Parent space: as FindHardpointOS, then walked back up to the handle the caller asked about.
// retail: FindHardpoint_PS
COMMON_API bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// Composes the hardpoint's frame with the instance's world transform, in place.
COMMON_API void __cdecl HardpointToWorld(long handle, HardpointInfo& info);

// ---------------------------------------------------------------------------
// CHardpointSummary — runtime hardpoint enumeration from compound instances
// ---------------------------------------------------------------------------
class COMMON_API CHardpointSummary  // retail: HardpointSummary
{
public:
    CHardpointSummary();
    CHardpointSummary(CHardpointSummary const& other);
    virtual ~CHardpointSummary();
    CHardpointSummary& operator=(CHardpointSummary const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    int AnalyzeInstance(long instance);  // retail: analyze_instance
    void ExpireInstance();  // retail: expire_instance

    int GetCount() const;  // retail: get_count
    char const* GetName(int index) const;  // retail: get_name
    HardpointInfo const& GetInfo(int index) const;  // retail: get_info
    long GetInstance(int index) const;  // retail: get_instance
    int FindName(char const* name) const;  // retail: find_name
    long FindNameInstance(char const* name) const;  // retail: find_name_instance
    HardpointInfo const* GetInfoByName(char const* name) const;  // retail: get_info_by_name

private:
    void CountHardpoints(long instance);  // retail: count_hardpoints
    void FillHardpoints(long instance);  // retail: fill_hardpoints
    // retail: count_hardpoints_callback
    static void __cdecl CountHardpointsCallback(long instance, void* context);
    // retail: fill_hardpoints_callback
    static void __cdecl FillHardpointsCallback(long instance, void* context);
    // retail: hardpoint_callback1
    static void __cdecl CountHardpointNameCallback(char const* name, void* context);
    // retail: hardpoint_callback2
    static void __cdecl FillHardpointNameCallback(char const* name, void* context);

    int m_Count;
    char const** m_Names;         // array[m_Count] of malloc'd strings
    HardpointInfo* m_Infos;       // array[m_Count] of HardpointInfo
    long* m_Instances;            // array[m_Count] of instance handles
    // Scratch of FillHardpoints()'s walk. FillHardpointsCallback stores the current instance
    // and its archetype (part) handle; FillHardpointNameCallback records the instance in
    // m_Instances[cursor] and queries the part's hardpoints. Both are -1 whenever no fill is
    // running (constructor, Clear, the end of AnalyzeInstance).
    long m_FillInstance;
    ArchetypeIndex m_FillPart;     // IEngine archetype handle
    int m_FillCursor;              // array-fill cursor, 0..m_Count-1
};

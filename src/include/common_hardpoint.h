// HardpointInfo, the hardpoint record of an engine instance, FindHardpoint and its object and
// parent space variants, HardpointToWorld, and HardpointSummary, the enumeration of all the
// hardpoints of an instance.
//
// Implemented in Objects/common_hierarchy.cpp.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"
#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "common_csys.h"

// ---------------------------------------------------------------------------
// HardpointInfo — sizeof 0x48. From HardpointSummary::get_info stride.
// HardpointToWorld (0xaeba0) and HardpointToObject (0xaec40) both copy nine dwords from
// `Hp + 0x10` as the 3x3 and read the vector from `Hp + 0x04`.
// The record is EngBase's HardpointData (engine/engbase.h): IHardpoint::GetHardpoint
// (FUN_06626350) copies it out whole (0x12 dwords), and the fields carry the same names.
// ---------------------------------------------------------------------------
struct HardpointInfo
{
    unsigned long type;         // +0x00 EngineJointType
    Vector position;            // +0x04
    Matrix orient;              // +0x10
    Vector axis;                // +0x34 non-fixed joints only
    float minimum;              // +0x40
    float maximum;              // +0x44
};

static_assert(sizeof(HardpointInfo) == 0x48, "HardpointInfo sizeof 0x48");

static_assert(offsetof(HardpointInfo, position) == 0x04, "hardpoint position at +0x04");
static_assert(offsetof(HardpointInfo, orient) == 0x10, "hardpoint orientation at +0x10");
static_assert(offsetof(HardpointInfo, axis) == 0x34, "hardpoint joint axis at +0x34");

// ---------------------------------------------------------------------------
// Hardpoint lookup -- 0xae940 / 0xae960 / 0xaeb70 / 0xaeba0.
// The shared core walks the engine instance tree: DALib::g_Engine slot 25 turns the handle into
// an instance, DALib::g_Hardpoint slot 3 answers a {name, CRC32} query against it, slot 15
// releases the instance, and slot 54 enumerates children for the recursion. On a hit the
// handle of the node it was found on comes back through OutHandle.
// ---------------------------------------------------------------------------

// 0xae940 -- the same search with the info discarded.
COMMON_API bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle);
// 0xaeb70 -- object space: the info comes back exactly as the hardpoint store holds it.
// retail: FindHardpoint_OS
COMMON_API bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// 0xae960 -- parent space: as _OS, then walked back up to the handle the caller asked about.
// retail: FindHardpoint_PS
COMMON_API bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                                         HardpointInfo& outInfo);
// 0xaeba0 -- compose the hardpoint's frame with the instance's world transform, in place.
COMMON_API void __cdecl HardpointToWorld(long handle, HardpointInfo& info);

// ---------------------------------------------------------------------------
// HardpointSummary — runtime hardpoint enumeration from compound instances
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
    static void __cdecl HardpointCallback1(char const* name, void* context);
    // retail: hardpoint_callback2
    static void __cdecl HardpointCallback2(char const* name, void* context);

    // +0x00 is the vftable pointer (virtual destructor).
    int m_Count;                  // +0x04
    char const** m_Names;         // +0x08  array[Count] of malloc'd strings
    HardpointInfo* m_Infos;       // +0x0C  array[Count] of HardpointInfo
    long* m_Instances;            // +0x10  array[Count] of instance handles
    // +0x14/+0x18: scratch of fill_hardpoints()'s walk. fill_hardpoints_callback stores the
    // current instance and its archetype (part) handle; hardpoint_callback2 records the
    // instance in Instances[cursor] and queries the part's hardpoints. Both are -1 whenever
    // no fill is running (ctor / clear / analyze_instance's end).
    long m_FillInstance;           // +0x14
    ArchetypeIndex m_FillPart;     // +0x18  IEngine archetype handle
    int m_FillCursor;              // +0x1C  array-fill cursor, 0..Count-1
};

// freelancer.exe FUN_00457f10 allocates operator new(0x20) for one.
static_assert(sizeof(CHardpointSummary) == 0x20, "CHardpointSummary sizeof 0x20");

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
// ---------------------------------------------------------------------------
struct HardpointInfo
{
    unsigned Crc;               // +0x00
    Vector Position;            // +0x04
    Matrix Orient;              // +0x10
    long ParentInstance;        // +0x34
    char Pad[0x10];             // +0x38..+0x47
};

static_assert(sizeof(HardpointInfo) == 0x48, "HardpointInfo sizeof 0x48");

static_assert(offsetof(HardpointInfo, Position) == 0x04, "hardpoint position at +0x04");
static_assert(offsetof(HardpointInfo, Orient) == 0x10, "hardpoint orientation at +0x10");
static_assert(offsetof(HardpointInfo, ParentInstance) == 0x34, "parent instance at +0x34");

// ---------------------------------------------------------------------------
// Hardpoint lookup -- 0xae940 / 0xae960 / 0xaeb70 / 0xaeba0.
// The shared core walks the engine instance tree: DALib::g_Engine slot 25 turns the handle into
// an instance, DALib::g_Hardpoint slot 3 answers a {name, CRC32} query against it, slot 15
// releases the instance, and slot 54 enumerates children for the recursion. On a hit the
// handle of the node it was found on comes back through OutHandle.
// ---------------------------------------------------------------------------

// 0xae940 -- the same search with the info discarded.
COMMON_API bool __cdecl FindHardpoint(long Handle, char const* Name, long& OutHandle);
// 0xaeb70 -- object space: the info comes back exactly as the hardpoint store holds it.
COMMON_API bool __cdecl FindHardpoint_OS(long Handle, char const* Name, long& OutHandle,
                                         HardpointInfo& OutInfo);
// 0xae960 -- parent space: as _OS, then walked back up to the handle the caller asked about.
COMMON_API bool __cdecl FindHardpoint_PS(long Handle, char const* Name, long& OutHandle,
                                         HardpointInfo& OutInfo);
// 0xaeba0 -- compose the hardpoint's frame with the instance's world transform, in place.
COMMON_API void __cdecl HardpointToWorld(long Handle, HardpointInfo& Info);

// ---------------------------------------------------------------------------
// HardpointSummary — runtime hardpoint enumeration from compound instances
// ---------------------------------------------------------------------------
class COMMON_API HardpointSummary
{
public:
    HardpointSummary();
    HardpointSummary(HardpointSummary const& Other);
    virtual ~HardpointSummary();
    HardpointSummary& operator=(HardpointSummary const& Other);

    void clear();
    void destroy();
    int analyze_instance(long Instance);
    void expire_instance();

    int get_count() const;
    char const* get_name(int Index) const;
    HardpointInfo const& get_info(int Index) const;
    long get_instance(int Index) const;
    int find_name(char const* Name) const;
    long find_name_instance(char const* Name) const;
    HardpointInfo const* get_info_by_name(char const* Name) const;

private:
    void count_hardpoints(long Instance);
    void fill_hardpoints(long Instance);
    static void __cdecl count_hardpoints_callback(long Instance, void* Context);
    static void __cdecl fill_hardpoints_callback(long Instance, void* Context);
    static void __cdecl hardpoint_callback1(char const* Name, void* Context);
    static void __cdecl hardpoint_callback2(char const* Name, void* Context);

    // +0x00 is the vftable pointer (virtual destructor).
    int Count;                  // +0x04
    char const** Names;         // +0x08  array[Count] of malloc'd strings
    HardpointInfo* Infos;       // +0x0C  array[Count] of HardpointInfo
    long* Instances;            // +0x10  array[Count] of instance handles
    // +0x14/+0x18: scratch of fill_hardpoints()'s walk. fill_hardpoints_callback stores the
    // current instance and its archetype (part) handle; hardpoint_callback2 records the
    // instance in Instances[cursor] and queries the part's hardpoints. Both are -1 whenever
    // no fill is running (ctor / clear / analyze_instance's end).
    long FillInstance;           // +0x14
    ArchetypeIndex FillPart;     // +0x18  IEngine archetype handle
    int FillCursor;              // +0x1C  array-fill cursor, 0..Count-1
};

// freelancer.exe FUN_00457f10 allocates operator new(0x20) for one.
static_assert(sizeof(HardpointSummary) == 0x20, "HardpointSummary sizeof 0x20");

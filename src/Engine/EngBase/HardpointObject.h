// CHardpointObject, the Hardpoint component.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class HardpointObject.

#pragma once

#include "EngineObject.h"

// Hardpoint and g_EngineComponent facets share a cache and nondelegating inner unknown.
struct CHardpointObject : IHardpoint, IEngineComponent
{
private:
    unsigned long m_LookupCount;
    unsigned long m_CacheHits;
    HardpointMap m_Archetypes;
    unsigned long Field_0x24; // +0x24 zeroed by the ctor (FUN_06625c70, .text:06625cd7); nothing else reads or writes
                              // it
    HardpointMap::iterator m_CachedNode;
    unsigned char m_CacheValid;
    IEngine* m_Engine;
    IDAComponent* m_Controller;    // desc +8 (the aggregating outer) or &Inner
    CHardpointInner m_Inner;

    // The factory constructs the object and wires its inner unknown and controller.
    friend struct CHardpointFactory;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override; // FUN_06627f40 (+0x00)
    unsigned long DACOM_API AddRef() override;                                // FUN_06627f50 (+0x04)
    unsigned long DACOM_API Release() override;                               // FUN_06627f60 (+0x08)
    unsigned long DACOM_API GetHardpoint(ArchetypeIndex handle, NameKey const* key,
                                         void* out) override;
    unsigned long DACOM_API AddHardpoint(ArchetypeIndex handle, NameKey const* key,
                                         const void* data) override;
    Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback, ArchetypeIndex handle,
                                          void* context) override;
    unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, NameKey const* keyA, InstanceIndex instB,
                                              NameKey const* keyB) override;
    char const* DACOM_API FindHardpoint(ArchetypeIndex handle, unsigned long const* crc) override;
    // IEngineComponent @ +4 (this = obj+4 in retail).
    int DACOM_API Initialize() override;                                                          // LAB_06625e00 (+0x0C)
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;     // LAB_06625e60 (+0x10)
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override; // LAB_06626b90 (+0x14)
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;                            // LAB_06626a30 (+0x18)
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override; // LAB_06626cf0 (+0x1C)
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;      // LAB_06626cd0 (+0x20)
    int DACOM_API DestroyInstance(InstanceIndex instance) override;                               // 06612160 (+0x24)
    int DACOM_API UpdateInstance(InstanceIndex instance, void* arg) override;                     // 06626ce0 (+0x28)
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;    // LAB_06626cf0 (+0x2C)
    int DACOM_API Notify(void* arg) override;                                                     // 06612160 (+0x30)

    // FUN_06625c70. Defined in HardpointObject.cpp.
    void Construct();

    // FUN_06625d00 (thiscall). Defined in HardpointObject.cpp.
    void Destroy();

private:
    // The cached lookup every IHardpoint / IEngineComponent method inlines (HardpointObject.cpp).
    HardpointMap::iterator Lookup(ArchetypeHandle* handle);
};

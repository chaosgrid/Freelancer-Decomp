// CHardpointObject, the Hardpoint component.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class HardpointObject.

#pragma once

#include "EngineObject.h"

// The IHardpoint and IEngineComponent facets share a cache and nondelegating inner unknown.
struct CHardpointObject : IHardpoint, IEngineComponent
{
private:
    unsigned long m_LookupCount;
    unsigned long m_CacheHits;
    HardpointMap m_Archetypes;
    // Zeroed by Construct; nothing else reads or writes it.
    unsigned long Field_0x24;
    HardpointMap::iterator m_CachedNode;
    unsigned char m_CacheValid;
    IEngine* m_Engine;
    IDAComponent* m_Controller;    // the aggregating outer, or &m_Inner
    CHardpointInner m_Inner;

    // The factory constructs the object and wires its inner unknown and controller.
    friend struct CHardpointFactory;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    unsigned long DACOM_API GetHardpoint(ArchetypeIndex handle, NameKey const* key,
                                         void* out) override;
    unsigned long DACOM_API AddHardpoint(ArchetypeIndex handle, NameKey const* key,
                                         const void* data) override;
    Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback, ArchetypeIndex handle,
                                          void* context) override;
    unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, NameKey const* keyA, InstanceIndex instB,
                                              NameKey const* keyB) override;
    char const* DACOM_API FindHardpoint(ArchetypeIndex handle, unsigned long const* crc) override;
    // IEngineComponent.
    int DACOM_API Initialize() override;
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;
    int DACOM_API DestroyInstance(InstanceIndex instance) override;
    int DACOM_API UpdateInstance(InstanceIndex instance, void* arg) override;
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    int DACOM_API Notify(void* arg) override;

    // Defined in HardpointObject.cpp.
    void Construct();

    // Defined in HardpointObject.cpp.
    void Destroy();

private:
    // The cached lookup every IHardpoint / IEngineComponent method makes (HardpointObject.cpp).
    HardpointMap::iterator Lookup(ArchetypeHandle* handle);
};

// The archetype and instance tree of the Engine component: archetype children,
// constraints, handles, the free list, hardpoint records, instance transforms,
// EngineInstance and CEngineObject.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class EngineObject.

#pragma once

#include "EngBaseInternal.h"

// Caller name wrapper (create_compound / slot 12): Text @ +0, CRC @ +4. FUN_0661f8b0 reads +4.
using ArchetypeName = NameKey;

// Compound child value; its archetype handle is managed by the engine.
// Retail size 0x48.
struct ArchetypeChild
{
    char name[0x40];
    unsigned long crc;
    struct ArchetypeHandle* handle;
};

// Handle +0x2C vector element, stride 0x64, appended by insert(end, 1, record) (FUN_066237a0).
// The payload starts with the joint type; the rest is remapped from the UTF record (not linear).
struct ConstraintRecord
{
    ArchetypeChild* childPart;
    ArchetypeChild* parentPart;
    unsigned long payload[ENGINE_JOINT_PAYLOAD_DWORDS];  // 0x17, EngBase/EngBase.h
};

// Pooled archetype handle; destroy members before returning storage.
struct ArchetypeHandle
{
    std::string m_Name;                          // +0x00
    unsigned long m_CRC;                         // +0x10
    unsigned long m_RefCount;                    // +0x14
    std::vector<ArchetypeChild> m_Children;     // +0x18
    std::vector<ConstraintRecord> m_Constraints; // +0x28

    explicit ArchetypeHandle(const ArchetypeName* source); // FUN_0661ea00

    // FUN_0661eab0. Defined in EngineObject.cpp.
    unsigned long AddRef(CEngineObject* engine);

    // FUN_0661eaf0. Defined in EngineObject.cpp.
    unsigned long Release(CEngineObject* engine);

    // FUN_0661eb30. Defined in EngineObject.cpp.
    ArchetypeChild* FindChildByCRC(unsigned long crc);
};

// Archetype handles indexed by name CRC.
typedef std::map<unsigned long, ArchetypeHandle*> ArchetypeMap;

// Cached blocks are uninitialized; the first word links free entries.
struct EngBaseFreeList
{
    unsigned long m_ElementSize;
    void* m_FreeHead;
    long m_FreeLimit;
    long m_FreeCount;

    // FUN_06625bd0. Defined in EngineObject.cpp.
    void* Alloc();

    // FUN_06625c00. Defined in EngineObject.cpp.
    void Free(void* element);

    // FUN_06625c40. Defined in EngineObject.cpp.
    void Drain();
};

struct EngineInstance;

// Root instances indexed by signed pointer keys.
typedef std::map<long, EngineInstance*> EngineInstanceMap;

// Owns a lowercase name and the hardpoint's 0x48-byte payload.
// Retail size 0x50.
struct HardpointRecord
{
    unsigned long crc;
    char* name;
    HardpointInfo data;

    HardpointRecord(unsigned long inCRC, char const* inName);
    HardpointRecord(HardpointRecord const& other);
    ~HardpointRecord();
    HardpointRecord& operator=(HardpointRecord const& other) = delete;
};

// Retail keeps one std::list of records per archetype handle, in a std::map keyed by the
// handle as a signed int (FUN_06612e70 compares signed; the dtor prints it with %d).
typedef std::list<HardpointRecord> HardpointList;
typedef std::map<long, HardpointList> HardpointMap;

// Engine-owned IEngineInstance; only m_InstanceFlags is initialized by the constructor.
struct CInstanceTransform : IEngineInstance
{
    CInstanceTransform() { m_InstanceFlags = 0; } // FUN_0661f310; every other member keeps the block's bytes

    void DACOM_API InitializeInstance(long inst) override;                            // LAB_0661f340
    void DACOM_API CreateInstance(long inst) override;                                // LAB_06612160
    void DACOM_API DestroyInstance(long inst) override;                               // LAB_06612160
    void DACOM_API SetPosition(long inst, Vector const& pos) override;                // LAB_0661f380
    Vector const& DACOM_API GetPosition(long inst) const override;                    // LAB_0661f3a0
    void DACOM_API SetOrientation(long inst, Matrix const& orient) override;          // LAB_0661f3b0
    Matrix const& DACOM_API GetOrientation(long inst) const override;                 // LAB_0661f3d0
    void DACOM_API SetTransform(long inst, Transform const& newXform) override;       // LAB_0661f3e0
    Transform const& DACOM_API GetTransform(long inst) const override;                // LAB_0661f3d0
    void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                       Vector* outCenter) const override;              // LAB_0661f400
    void DACOM_API SetCenteredRadius(long inst, float newRadius,
                                       Vector const& newCenter) override;              // LAB_0661f430
    void DACOM_API SetInstanceFlags(long inst, unsigned long flags) override;        // LAB_0661f460
    unsigned long DACOM_API GetInstanceFlags(long inst) const override;              // LAB_0661f470
    bool DACOM_API JointChanged(long inst) override;                                  // LAB_0661f320

private:
    Transform m_Xform;             // +0x04
    float m_Radius;                // +0x34
    Vector m_Center;               // +0x38
    unsigned long m_InstanceFlags; // +0x44

public:
    // FUN_0661f330. Defined in EngineObject.cpp.
    void Free();
};

// FUN_0661eb80 / pool DAT_0662b158 size 0xEC.
// Parent list: +0x10 / +0x14 / +0x18; children +0x1C / +0x20 / +0x24 (FUN_0661ec90).
// Part record @ +0xE8 (FUN_06622860). 3x4 identity @ +0x2C.
struct EngineInstance
{
private:
    unsigned long m_Flags;
    IEngineInstance* m_Callbacks;      // +0x04: owned CInstanceTransform (flag 2) or a caller's
    ArchetypeHandle* m_Archetype;
    ArchetypeHandle* m_ParentArchetype;
    EngineInstance* m_Parent;
    EngineInstance* m_NextSibling;
    EngineInstance* m_PrevSibling;
    EngineInstance* m_FirstChild;
    EngineInstance* m_LastChild;
    unsigned long m_ChildCount;
    void* m_UserData;
    Transform m_Matrix;
    // FUN_06625560 applies it to Matrix.
    EngineJointBlock m_Relative;  // 0x17 dwords, EngBase/EngBase.h
    float m_JointState[7];
    unsigned char m_WorldDirty;
    float m_Extent;
    Vector m_ExtentVec;
    ArchetypeChild* m_PartChild;

    // FUN_06625560. Defined in EngineObject.cpp.
    unsigned long ApplyJointToLocal(unsigned char force);
    // Defined in EngineObject.cpp.
    void InitInstanceMatrix();

public:
    unsigned long GetFlags() const { return m_Flags; }
    IEngineInstance* GetCallbacks() const { return m_Callbacks; }
    ArchetypeHandle* GetArchetype() const { return m_Archetype; }
    ArchetypeHandle* GetParentArchetype() const { return m_ParentArchetype; }
    EngineInstance* GetParent() const { return m_Parent; }
    EngineInstance* GetNextSibling() const { return m_NextSibling; }
    EngineInstance* GetFirstChild() const { return m_FirstChild; }
    unsigned long GetChildCount() const { return m_ChildCount; }
    void* GetUserData() const { return m_UserData; }
    const EngineJointBlock& GetRelative() const { return m_Relative; }
    const float* GetJointState() const { return m_JointState; }
    ArchetypeChild* GetPartChild() const { return m_PartChild; }
    void SetFlags(unsigned long value) { m_Flags = value; }
    void SetCallbacks(IEngineInstance* value) { m_Callbacks = value; }
    void SetParentArchetype(ArchetypeHandle* value) { m_ParentArchetype = value; }
    void SetUserData(void* value) { m_UserData = value; }
    void SetWorldDirty(unsigned char value) { m_WorldDirty = value; }
    void SetPartChild(ArchetypeChild* value) { m_PartChild = value; }
    // IEngine::GetInstanceRelative hands the block out for writing.
    EngineJointBlock& GetMutableRelative() { return m_Relative; }

    // Count joint-state floats from Values, starting at float First. Defined in EngineObject.cpp.
    void StoreJointState(unsigned long first, const float* values, unsigned long count);
    void SetFirstJointState(float value) { m_JointState[0] = value; }

    // FUN_0661ed40. Defined in EngineObject.cpp.
    void TransformExtra(float* outExtent, Vector* outVec);

    // FUN_0661ec90. Defined in EngineObject.cpp.
    unsigned char ConnectChild(EngineInstance* child, const unsigned long* payload);

    // FUN_0661ed60. Defined in EngineObject.cpp.
    unsigned char InvalidateExtentChain(unsigned char fromThis);

    // FUN_0661ece0. Defined in EngineObject.cpp.
    void SetExtentAndInvalidate(float extent, const Vector* vec, unsigned char xform);

    // FUN_0661ec30. Defined in EngineObject.cpp.
    unsigned char UnlinkChild(EngineInstance* node);

    // FUN_0661f250. Defined in EngineObject.cpp.
    unsigned char ComposeWorld();

    // FUN_0661ed90. Defined in EngineObject.cpp.
    void ComputeInstanceExtent(unsigned char recursive, float* outExtent, Vector* outVec);

    // FUN_0661eb80 (thiscall). Defined in EngineObject.cpp.
    EngineInstance* Init(ArchetypeHandle* handle);
};

// Engine component lists, archetype map and root-instance cache.
struct CEngineObject : IEngine
{
private:
    IDAComponent* m_SearchPath;                       // retail +0x04
    unsigned long m_InstanceLookupCount;              // retail +0x08
    unsigned long m_InstanceCacheHits;                // retail +0x0C
    EngineInstanceMap m_Instances;                   // retail +0x10
    EngineInstanceMap::iterator m_CachedInstance;    // retail +0x28
    unsigned char m_InstanceCacheValid;              // retail +0x2C
    ArchetypeMap m_Archetypes;                       // retail +0x30
    unsigned char m_Initialized;                     // retail +0x44
    EngineChildNode* m_ComponentList;                // retail +0x4C (list +0x48)
    unsigned long m_ComponentCount;                   // retail +0x50
    EngineChildNode* m_EngineComponentList;          // retail +0x58 (list +0x54)
    unsigned long m_EngineComponentCount;             // retail +0x5C
    unsigned long m_RefCount;                         // retail +0x60

    struct LayoutCheck;

public:
    void SetRefCount(unsigned long value) { m_RefCount = value; }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) override;
    unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) override;
    Genresult DACOM_API NotifyEngineComponents(void* arg) override;
    Genresult DACOM_API SetSearchPath(const char* path) override;
    Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) override;
    Genresult DACOM_API SetFilesystem(IDAComponent* newPath) override;
    Genresult DACOM_API GetSearchPath(IDAComponent** out) override;
    Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory) override;
    ArchetypeIndex DACOM_API CreateCompoundArchetype(NameKey* name) override;
    ArchetypeIndex DACOM_API CreateArchetypeHandle(NameKey* name, IFileSystem* fileSystem) override; // LAB_06621150 (+0x30)
    ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn, NameKey* name) override;
    unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) override;   // LAB_066213b0 (+0x38)
    unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) override;  // LAB_066213d0 (+0x3C)
    NameKey* DACOM_API GetArchetypeName(NameKey* out, ArchetypeIndex handle) override;
    ArchetypeIndex DACOM_API FindArchetype(NameKey* name) override;
    Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                             void** out) override;
    unsigned long DACOM_API IsCompoundArchetype(ArchetypeIndex handle) override;
    Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*),
        void* context) override;
    Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) override;
    InstanceIndex DACOM_API CreateInstanceFromName(NameKey* name, IFileSystem* fileSystem,
                                             IEngineInstance* transform) override;
    InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle, IEngineInstance* transform) override; // FUN_06621630 (+0x5C)
    Genresult DACOM_API DestroyInstance(InstanceIndex instance) override;
    ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) override;
    NameKey* DACOM_API GetInstanceName(NameKey* out, InstanceIndex instance) override;
    Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags, void* arg) override;
    Genresult DACOM_API SetInstanceTransform(InstanceIndex instance, IEngineInstance* transform) override;
    Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance, IEngineInstance** out) override;
    Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    Genresult DACOM_API SetInstanceUserData(InstanceIndex instance, void* value) override;
    void* DACOM_API GetInstanceUserData(InstanceIndex instance) override;
    Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags, float extent,
                                          const Vector* vec) override;
    Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags, float* outExtent,
                                          Vector* outVec) override;
    void DACOM_API SetInstancePosition(InstanceIndex instance, const Vector* position) override;
    const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) override;
    void DACOM_API SetInstanceOrientation(InstanceIndex instance, const Matrix* orient) override;
    const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) override;
    void DACOM_API SetInstanceMatrix(InstanceIndex instance, const Transform* matrix) override;
    const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) override;
    // 06626ce0 (+0xA4), shared with NoOp43 and the hardpoint's UpdateInstance. TODO: original
    // operation purpose.
    Genresult DACOM_API NoOp41(void* a, void* b) override;
    float* DACOM_API GetIdentityMatrix(void* unused) override;      // LAB_06621c30 (+0xA8)
    // 06626ce0 (+0xAC). TODO: original operation purpose.
    Genresult DACOM_API NoOp43(void* a, void* b) override;
    float* DACOM_API GetIdentityMatrix2(void* unused) override;     // LAB_06621c30 (+0xB0)
    void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) override;
    unsigned long DACOM_API GetTransformUser(InstanceIndex instance) override;
    unsigned long DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                                         const unsigned long* payload) override;
    unsigned long DACOM_API DestroyJoint(InstanceIndex parent, InstanceIndex child) override;
    EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) override;
    unsigned long DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                            const float* values) override;
    unsigned long DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                            float* out) override;
    InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags, InstanceIndex cursor) override;
    InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) override;
    void* DACOM_API FindArchetypeChild(ArchetypeIndex handle, ArchetypeIndex childHandle) override;
    unsigned long DACOM_API RejectOperation(void* a, void* b) override; // TODO: original operation purpose.

    // FUN_0661f550. Defined in EngineObject.cpp.
    void Construct();

    // FUN_0661f750. Defined in EngineObject.cpp.
    void Destruct();

    // FUN_0661f8b0. Defined in EngineObject.cpp.
    ArchetypeHandle* LookupArchetype(ArchetypeName* name);

    // FUN_06621710. Defined in EngineObject.cpp.
    void DestroyInstanceBody(EngineInstance* instance);

    // FUN_066201b0 (thiscall). Defined in EngineObject.cpp.
    Genresult LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs, unsigned long findHandle,
                                  IFileSystem* parentFs, ArchetypeChild* child);

    // FUN_06620500 (thiscall). Defined in EngineObject.cpp.
    Genresult ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs, IFileSystem* parentFs);

    // FUN_06622860 (thiscall). Defined in EngineObject.cpp.
    EngineInstance* CreateInstanceTree(ArchetypeHandle* handle, IEngineInstance* callbacks);

private:
    // FUN_06621ea0 (thiscall). Defined in EngineObject.cpp.
    void UpdateInstanceTree(EngineInstance* instance, unsigned long flags, void* arg);

    // Steps the retail functions named on each definition inline (EngineObject.cpp).
    void ReplaceSearchPath(IDAComponent* newPath);
    void FanoutCreateArchetype(ArchetypeHandle* handle, IFileSystem* fileSystem);
    void FanoutDuplicateArchetype(ArchetypeHandle* newHandle, ArchetypeHandle* oldHandle);
    void FanoutUpdateInstance(EngineInstance* instance, void* arg);
    EngineInstance* CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks);
    void InsertRootInstance(EngineInstance* instance);
    void EraseRootInstance(EngineInstance* instance);
};

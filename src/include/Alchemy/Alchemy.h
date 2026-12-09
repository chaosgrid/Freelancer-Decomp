// Public interface of alchemy.dll, the effect and particle system: IAlchemy, IFxRuntime,
// IFxEffectLibrary and the records of the .ale effect files.
//
// The declarations are at global scope on purpose: DALib exports ::IAlchemy, ::IFxRuntime and
// ::IFxEffectLibrary under the retail mangled names, and AlchemyInternal.h pulls them into
// AlchemyImpl with using-declarations so both sides mean one type. Node implementations, particle
// pools and .ale chunks stay in src/Engine/Alchemy/. See docs/re/alchemy.md.
//
// Retail: alchemy.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

struct IAlchemy;
struct IFxEffect;
struct IFxEffectLibrary;
struct IFxMeshFactory;
struct IFileSystem;

// The 16-byte effect record, four dwords. AddRec16 stores the input as [c, id, a, b];
// GetRec16 restores the order. They hold node IDs and edges, not factory names.
struct ALERec16
{
    unsigned long a;
    unsigned long b;
    unsigned long c;
    unsigned long d;
};

struct ALERec8
{
    unsigned long a;
    unsigned long b;
};

struct IFxEffectArchetype : IDAComponent
{
    virtual Genresult DACOM_API ResetRecords() = 0;
    virtual Genresult DACOM_API SetName(const char* name) = 0;
    virtual const char* DACOM_API GetName() = 0;
    virtual Genresult DACOM_API AddRec16(const ALERec16* rec, unsigned long* outID,
                                         unsigned long flag) = 0;
    virtual Genresult DACOM_API RemoveRec16(unsigned long id) = 0;
    virtual Genresult DACOM_API SetRec16Parent(unsigned long id, unsigned long value) = 0;
    virtual Genresult DACOM_API AddRec8(const ALERec8* rec) = 0;
    virtual Genresult DACOM_API RemoveRec8(const ALERec8* rec) = 0;
    virtual unsigned long DACOM_API GetRec16Count() = 0;
    virtual unsigned long DACOM_API GetRec8Count() = 0;
    virtual Genresult DACOM_API GetRec16(unsigned long index, ALERec16* out) = 0;
    virtual Genresult DACOM_API GetRec8(unsigned long index, ALERec8* out) = 0;
    virtual Genresult DACOM_API GetRec16ByID(unsigned long id, ALERec16* out) = 0;
    virtual Genresult DACOM_API FindRec8Index(const ALERec8* rec,
                                             unsigned long* outIndex) = 0;
    virtual Genresult DACOM_API RemapRec16FieldD(unsigned long oldID,
                                                 unsigned long newID) = 0;
    virtual Genresult DACOM_API GetHeader16(unsigned char* out16) = 0;
    virtual Genresult DACOM_API SetHeader16(const unsigned char* header16) = 0;
    // ResetRecords, return 0. The factory calls it on every new archetype with the creation
    // descriptor.
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

// Node-library contract shared by the standalone component and IAlchemy.
using NodeLibraryEnumCallback = int(__cdecl*)(IDAComponent* node, void* context);

struct IFxNodeLibrary : IDAComponent
{
    virtual Genresult DACOM_API LoadNodeLibrary(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API SaveNodeLibrary(IFileSystem* fileSystem) = 0;
    virtual unsigned long DACOM_API HashNodeName(const char* name) = 0;
    virtual Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                           unsigned long* outHash) = 0;
    virtual Genresult DACOM_API RemoveNodeByHash(unsigned long hash) = 0;
    virtual Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback,
                                           void* context) = 0;
    virtual Genresult DACOM_API ClearNodeLibrary() = 0;
    virtual Genresult DACOM_API MakeUniqueName(const char* a, const char** b) = 0;
    virtual Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) = 0;
    virtual Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) = 0;
};

// The Alchemy component: the node library of IFxNodeLibrary, the node tree, the particle
// vertex buffer and the draw bracket.
struct IAlchemy : IFxNodeLibrary
{
    virtual Genresult DACOM_API CreateVertexBuffer() = 0;
    virtual Genresult DACOM_API ReleaseVertexBuffer() = 0;
    virtual Genresult DACOM_API ComposeNodeTransforms(void* a, IDAComponent* b) = 0;
    virtual Genresult DACOM_API UpdateNodes(void* a, IDAComponent* b) = 0;
    virtual Genresult DACOM_API DrawNodes(void* a, IDAComponent* b) = 0;
    virtual Genresult DACOM_API GetDrawCookie() = 0;
    virtual Genresult DACOM_API CreateNamedNode(const char* name, void* unused) = 0;
    virtual Genresult DACOM_API AttachNode(IDAComponent* a, IDAComponent* b) = 0;
    virtual Genresult DACOM_API AttachNodeFiltered(void* a, IDAComponent* b) = 0;
    virtual Genresult DACOM_API DetachNode(IDAComponent* node) = 0;
    virtual Genresult DACOM_API SubmitNode(IDAComponent* node) = 0;
    virtual Genresult DACOM_API SubmitChildNodes(IDAComponent* node) = 0;
    virtual Genresult DACOM_API GetRootNode(IDAComponent** out) = 0;
    virtual Genresult DACOM_API FindNode(IDAComponent** a, void* b, IDAComponent* c) = 0;
    virtual Genresult DACOM_API SetUpdateCallback(void* fn) = 0;
    virtual Genresult DACOM_API SetFilterCallback(void* fn) = 0;
    virtual Genresult DACOM_API BeginDraw() = 0;
    virtual Genresult DACOM_API EndDraw() = 0;
    virtual Genresult DACOM_API SetUseMaterialBatcher(unsigned char value) = 0;
    virtual Genresult DACOM_API GetUseMaterialBatcher() = 0;
    virtual Genresult DACOM_API EnqueueAppearance(void* a, IDAComponent* b) = 0;
    virtual void* DACOM_API GetVertexBufferHandle() = 0;
    virtual Genresult DACOM_API SetDrawFlags(unsigned char* pair) = 0;
    virtual Genresult DACOM_API CopyCounters(unsigned char* out9Dwords) = 0;
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    virtual Genresult DACOM_API Slot38() = 0;
    virtual Genresult DACOM_API GetUseDynamicVB() = 0;
    virtual Genresult DACOM_API GetCopyToDynamicVB() = 0;
};

// The mesh appearance's instance object. Its only implementation is freelancer.exe's
// FLFxMesh; alchemy.dll consumes it. The method names follow what FLFxMesh does in each.
struct IFxMesh : IDAComponent
{
    // IEngine::SetInstanceMatrix.
    virtual Genresult DACOM_API SetTransform(const Transform* xform) = 0;
    // IEngine::GetInstanceTransform.
    virtual const Transform* DACOM_API GetTransform() = 0;
    // IEngine::UpdateInstance(inst, 0, arg).
    virtual Genresult DACOM_API Update(void* arg) = 0;
    // Draws with ZWRITEENABLE off and ZFUNC LESSEQUAL.
    virtual Genresult DACOM_API Render(void* camera) = 0;
    // Drops the material and the instance.
    virtual Genresult DACOM_API Destroy() = 0;
    // Returns -1.
    virtual Genresult DACOM_API Slot8(void* arg) = 0;
};

// The factory alchemy.dll keeps through IFxRuntime::BindMeshFactory; the mesh appearance
// calls CreateMesh with two of its own values, a local position and the out pointer. Its
// only implementation is freelancer.exe's FLFxMeshFactory. The original has a scalar
// deleting destructor after CreateMesh, which Release calls; here the interface has none
// (no virtual destructors on DACOM interfaces) and the implementation deletes itself.
struct IFxMeshFactory : IDAComponent
{
    virtual Genresult DACOM_API CreateMesh(void* argA, void* argB, Vector const* position,
                                      IFxMesh** out) = 0;
};

struct IFxRuntime : IDAComponent
{
    virtual Genresult DACOM_API BindAlchemy(IAlchemy* alchemy) = 0;
    virtual Genresult DACOM_API BindUnknown(void* value) = 0;
    virtual Genresult DACOM_API BindEffectLibrary(IFxEffectLibrary* library) = 0;
    virtual Genresult DACOM_API GetAlchemy(void** out) = 0;
    virtual Genresult DACOM_API GetUnknown(void** out) = 0;
    virtual Genresult DACOM_API GetEffectLibrary(void** out) = 0;
    virtual Genresult DACOM_API BindMeshFactory(IFxMeshFactory* factory) = 0;
    virtual Genresult DACOM_API GetMeshFactory(void** out) = 0;
};

using EffectLibraryEnumCallback = int(__cdecl*)(IFxEffectArchetype* archetype, void* context);

struct IFxEffectLibrary : IDAComponent
{
    // Two independent raw bindings, stored without AddRef.
    virtual Genresult DACOM_API BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary) = 0;
    virtual Genresult DACOM_API InsertArchetype(IFxEffectArchetype* archetype,
                                                unsigned long* outHash) = 0;
    virtual Genresult DACOM_API RemoveByHash(unsigned long hash) = 0;
    virtual Genresult DACOM_API CreateEffect(IDAComponent* unused, void* key,
                                             IFxEffect** out) = 0;
    virtual Genresult DACOM_API SaveALE(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API LoadALE(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API ClearEffects() = 0;
    virtual Genresult DACOM_API EnumerateArchetypes(EffectLibraryEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult DACOM_API FindByHash(unsigned long hash,
                                           IFxEffectArchetype** out) = 0;
    virtual Genresult DACOM_API MakeUniqueName(const char* name, const char** out) = 0;
    virtual Genresult DACOM_API RemapAllRec16FieldD(unsigned long oldID,
                                                    unsigned long newID) = 0;
    // ClearEffects, return 0. The factory calls it on every new library with the creation
    // descriptor.
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

struct IFxEffect : IDAComponent
{
    virtual Genresult DACOM_API SetTransform(unsigned long slot, const Transform* source) = 0;
    // Forwards to a node's GetNodeTransform.
    virtual Genresult DACOM_API GetTransform(unsigned long slot, Transform** out) = 0;
    // Forwards to every node's SetNodeAge.
    virtual Genresult DACOM_API SetAge(float age) = 0;
    // Forwards to every node's SetNodeOuterTime.
    virtual Genresult DACOM_API SetOuterTime(float outerTime) = 0;
    virtual Genresult DACOM_API ComposeTransforms(void* arg) = 0;
    virtual Genresult DACOM_API Update(void* arg) = 0;
    virtual Genresult DACOM_API Draw(void* arg) = 0;
    virtual Genresult DACOM_API FindNodeByID(void* a, void** b) = 0;
    virtual Genresult DACOM_API IsFinished(void* arg) = 0;
    virtual Genresult DACOM_API EnumerateNodes(void* a, void* b) = 0;
    // Frees nodes by mask: 1 emitters, 2 fields, 4 appearances, 7 all.
    virtual Genresult DACOM_API DestroyNodes(void* arg) = 0;
    // Forwards to every node's SetNodeLODInput.
    virtual Genresult DACOM_API SetLODInput(float lodInput) = 0;
    virtual Genresult DACOM_API GetBoundingSphere(void* arg) = 0;
    virtual Genresult DACOM_API GetBoundComponent(void** out) = 0;
    // The original's scalar deleting destructor.
    virtual Genresult DACOM_API DestructorSlot() = 0;
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

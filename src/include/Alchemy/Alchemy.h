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

// alchemy.dll public ABI (docs/re/alchemy.md). Internal node implementations, particle pools
// and .ale chunks stay in src/Engine/Alchemy/.
//
// Declared at global scope on purpose: DALib exports ::IAlchemy* / ::IFxRuntime* /
// ::IFxEffectLibrary* under the retail mangled names; AlchemyInternal.h pulls these into
// AlchemyImpl with using-declarations so both sides mean one type.

struct IAlchemy;
struct IFxEffect;
struct IFxEffectLibrary;
struct IFxMeshFactory;
struct IFileSystem;

// File / vtable rec16 is 4 dwords. AddRec16 stores [in2, id, in0, in1]; GetRec16 un-reorders.
// These are node IDs / edges, not factory names — no emitter/field objects from them.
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
    virtual Genresult DACOM_API ResetRecords() = 0;                              // 3  +0x0C LAB_0621e670 RET 4
    virtual Genresult DACOM_API SetName(const char* name) = 0;                   // 4  +0x10 FUN_0621e6f0 RET 8
    virtual const char* DACOM_API GetName() = 0;                                 // 5  +0x14 LAB_0621e7b0 RET 4
    virtual Genresult DACOM_API AddRec16(const ALERec16* rec, unsigned long* outID,
                                         unsigned long flag) = 0;                // 6  +0x18 FUN_0621e7d0 RET 0x10
    virtual Genresult DACOM_API RemoveRec16(unsigned long id) = 0;               // 7  +0x1C FUN_0621e890 RET 8
    virtual Genresult DACOM_API SetRec16Parent(unsigned long id, unsigned long value) = 0; // 8  +0x20 LAB_0621e950 RET 0xC
    virtual Genresult DACOM_API AddRec8(const ALERec8* rec) = 0;                // 9  +0x24 FUN_0621e990 RET 8
    virtual Genresult DACOM_API RemoveRec8(const ALERec8* rec) = 0;             // 10 +0x28 FUN_0621eb70 RET 8
    // 11/12: retail is thiscall (RET 0). No retail DLL is loaded, so the port uses DACOM_API
    // like every other interface method (as for IMatAnimLibrary 3-6).
    virtual unsigned long DACOM_API GetRec16Count() = 0;               // 11 +0x2C LAB_06220e40
    virtual unsigned long DACOM_API GetRec8Count() = 0;                // 12 +0x30 LAB_06220e60
    virtual Genresult DACOM_API GetRec16(unsigned long index, ALERec16* out) = 0; // 13 +0x34 LAB_0621ec80 RET 0xC
    virtual Genresult DACOM_API GetRec8(unsigned long index, ALERec8* out) = 0; // 14 +0x38 LAB_0621ecc0 RET 0xC
    virtual Genresult DACOM_API GetRec16ByID(unsigned long id, ALERec16* out) = 0; // 15 +0x3C LAB_0621ebe0 RET 0xC
    virtual Genresult DACOM_API FindRec8Index(const ALERec8* rec,
                                             unsigned long* outIndex) = 0;      // 16 +0x40 LAB_0621ec20 RET 0xC
    virtual Genresult DACOM_API RemapRec16FieldD(unsigned long oldID,
                                                 unsigned long newID) = 0;      // 17 +0x44 LAB_0621ecf0 RET 0xC
    virtual Genresult DACOM_API GetHeader16(unsigned char* out16) = 0;           // 18 +0x48 LAB_0621ed20 RET 8
    virtual Genresult DACOM_API SetHeader16(const unsigned char* header16) = 0;  // 19 +0x4C FUN_0621ed50 RET 8
    // 20 +0x50 LAB_0621e660 RET 8: ResetRecords, return 0. The factory (06222267) calls it on
    // every new archetype with the creation descriptor.
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

// Node-library contract shared by the standalone component and IAlchemy.
using NodeLibraryEnumCallback = int(__cdecl*)(IDAComponent* node, void* context);

struct IFxNodeLibrary : IDAComponent
{
    virtual Genresult DACOM_API LoadNodeLibrary(IFileSystem* fileSystem) = 0;   // 3  RET 8
    virtual Genresult DACOM_API SaveNodeLibrary(IFileSystem* fileSystem) = 0;   // 4  RET 8
    virtual unsigned long DACOM_API HashNodeName(const char* name) = 0;         // 5  RET 8 → FUN_0623ef70
    virtual Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                           unsigned long* outHash) = 0;        // 6 RET 0x10
    virtual Genresult DACOM_API RemoveNodeByHash(unsigned long hash) = 0;          // 7 RET 8
    virtual Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback,
                                           void* context) = 0;                // 8 RET 0xC
    virtual Genresult DACOM_API ClearNodeLibrary() = 0;                         // 9  RET 4
    virtual Genresult DACOM_API MakeUniqueName(const char* a, const char** b) = 0;            // 10 RET 0xC
    virtual Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) = 0; // 11 RET 0xC
    virtual Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) = 0; // 12 RET 0xC
};

// IAlchemy slots 0-40; slots 3-12 come from IFxNodeLibrary.
struct IAlchemy : IFxNodeLibrary
{
    virtual Genresult DACOM_API CreateVertexBuffer() = 0;                       // 13 RET 4
    virtual Genresult DACOM_API ReleaseVertexBuffer() = 0;                      // 14 RET 4
    virtual Genresult DACOM_API ComposeNodeTransforms(void* a, IDAComponent* b) = 0;    // 15 RET 0xC
    virtual Genresult DACOM_API UpdateNodes(void* a, IDAComponent* b) = 0;              // 16 RET 0xC
    virtual Genresult DACOM_API DrawNodes(void* a, IDAComponent* b) = 0;                // 17 RET 0xC
    virtual Genresult DACOM_API GetDrawCookie() = 0;                            // 18 RET 4
    virtual Genresult DACOM_API CreateNamedNode(const char* name, void* unused) = 0; // 19 +0x4C RET 0xC
    virtual Genresult DACOM_API AttachNode(IDAComponent* a, IDAComponent* b) = 0;               // 20 RET 0xC
    virtual Genresult DACOM_API AttachNodeFiltered(void* a, IDAComponent* b) = 0;       // 21 RET 0xC
    virtual Genresult DACOM_API DetachNode(IDAComponent* node) = 0;                     // 22 RET 8
    virtual Genresult DACOM_API SubmitNode(IDAComponent* node) = 0;                     // 23 RET 8
    virtual Genresult DACOM_API SubmitChildNodes(IDAComponent* node) = 0;               // 24 RET 8
    virtual Genresult DACOM_API GetRootNode(IDAComponent** out) = 0;                    // 25 RET 8
    virtual Genresult DACOM_API FindNode(IDAComponent** a, void* b, IDAComponent* c) = 0;        // 26 RET 0x10
    virtual Genresult DACOM_API SetUpdateCallback(void* fn) = 0;                // 27 RET 8
    virtual Genresult DACOM_API SetFilterCallback(void* fn) = 0;                // 28 RET 8
    virtual Genresult DACOM_API BeginDraw() = 0;                                // 29 RET 4
    virtual Genresult DACOM_API EndDraw() = 0;                                  // 30 RET 4
    virtual Genresult DACOM_API SetUseMaterialBatcher(unsigned char value) = 0; // 31 RET 8
    virtual Genresult DACOM_API GetUseMaterialBatcher() = 0;                    // 32 RET 4
    virtual Genresult DACOM_API EnqueueAppearance(void* a, IDAComponent* b) = 0;        // 33 RET 0xC
    virtual void* DACOM_API GetVertexBufferHandle() = 0;                        // 34 RET 4
    virtual Genresult DACOM_API SetDrawFlags(unsigned char* pair) = 0;                   // 35 RET 8
    virtual Genresult DACOM_API CopyCounters(unsigned char* out9Dwords) = 0;             // 36 RET 8
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;                  // 37 +0x94
    virtual Genresult DACOM_API Slot38() = 0;                                   // 38 RET 4
    virtual Genresult DACOM_API GetUseDynamicVB() = 0;                                 // 39 RET 4
    virtual Genresult DACOM_API GetCopyToDynamicVB() = 0;                                 // 40 RET 4
};

// The mesh appearance's instance object. Retail's only implementation is freelancer.exe's
// FLFxMesh (RTTI `FLFxMesh : IFxMesh`, vtable 005d98ec); alchemy.dll consumes it. Slot names are
// inferred from what FLFxMesh does in each slot; arity from RET imm16.
struct IFxMesh : IDAComponent
{
    virtual Genresult DACOM_API SetTransform(const Transform* xform) = 0;   // +0x0C LAB_004f6910 RET 8: IEngine::SetInstanceMatrix
    virtual const Transform* DACOM_API GetTransform() = 0;                   // +0x10 LAB_004f6930 RET 4: IEngine::GetInstanceTransform
    virtual Genresult DACOM_API Update(void* arg) = 0;      // +0x14 LAB_004f6940 RET 8: IEngine::UpdateInstance(inst, 0, Arg)
    virtual Genresult DACOM_API Render(void* camera) = 0;    // +0x18 FUN_004f6970 RET 8: draw (ZWRITEENABLE 0, ZFUNC 4 LESSEQUAL)
    virtual Genresult DACOM_API Destroy() = 0;              // +0x1C FUN_004f6a70 RET 4: drop material + instance
    virtual Genresult DACOM_API Slot8(void* arg) = 0;       // +0x20 LAB_004f6ab0 RET 8: returns -1
};

// The factory alchemy.dll keeps in DAT_06257b9c (IFxRuntime::BindMeshFactory) and calls through
// slot 3 at 0x06224d56 with (appearance +0xc0 -> +0x60, +0x74, a local position, &out).
// Retail's only implementation is freelancer.exe's FLFxMeshFactory (vtable 005d98bc). Retail
// has the scalar deleting destructor as slot 4 (+0x10, FUN_004f6b30), which Release calls; the
// port leaves it out of the interface (no virtual destructors on DACOM interfaces) and the
// implementation deletes itself.
struct IFxMeshFactory : IDAComponent
{
    virtual Genresult DACOM_API CreateMesh(void* argA, void* argB, Vector const* position,
                                      IFxMesh** out) = 0; // +0x0C FUN_004f6810 RET 0x14
};

struct IFxRuntime : IDAComponent
{
    virtual Genresult DACOM_API BindAlchemy(IAlchemy* alchemy) = 0;            // +0x0C RET 8
    virtual Genresult DACOM_API BindUnknown(void* value) = 0;              // +0x10 RET 8
    virtual Genresult DACOM_API BindEffectLibrary(IFxEffectLibrary* library) = 0;      // +0x14 RET 8
    virtual Genresult DACOM_API GetAlchemy(void** out) = 0;                // +0x18 RET 8
    virtual Genresult DACOM_API GetUnknown(void** out) = 0;                // +0x1C RET 8
    virtual Genresult DACOM_API GetEffectLibrary(void** out) = 0;          // +0x20 RET 8
    virtual Genresult DACOM_API BindMeshFactory(IFxMeshFactory* factory) = 0;        // +0x24 LAB_0623b6a0 DAT_06257b9c
    virtual Genresult DACOM_API GetMeshFactory(void** out) = 0;            // +0x28 LAB_0623b740
};

using EffectLibraryEnumCallback = int(__cdecl*)(IFxEffectArchetype* archetype, void* context);

struct IFxEffectLibrary : IDAComponent
{
    // LAB_0621fd30: independent raw bindings DAT_06257a3c and DAT_06257a38. RET 0xC.
    virtual Genresult DACOM_API BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary) = 0;
    virtual Genresult DACOM_API InsertArchetype(IFxEffectArchetype* archetype,
                                                unsigned long* outHash) = 0; // 4 FUN_0621fd50 RET 0xC
    virtual Genresult DACOM_API RemoveByHash(unsigned long hash) = 0;   // 5 LAB_0621ff90 RET 8
    virtual Genresult DACOM_API CreateEffect(IDAComponent* unused, void* key,
                                             IFxEffect** out) = 0;      // FUN_06220020 RET 0x10
    virtual Genresult DACOM_API SaveALE(IFileSystem* fileSystem) = 0;   // FUN_06220140 RET 8
    virtual Genresult DACOM_API LoadALE(IFileSystem* fileSystem) = 0;   // LAB_06220310 RET 8
    virtual Genresult DACOM_API ClearEffects() = 0;                     // FUN_06220600 RET 4
    virtual Genresult DACOM_API EnumerateArchetypes(EffectLibraryEnumCallback callback,
                                                    void* context) = 0; // 10 FUN_062206d0 RET 0xC
    virtual Genresult DACOM_API FindByHash(unsigned long hash,
                                           IFxEffectArchetype** out) = 0; // 11 LAB_06220760 RET 0xC
    virtual Genresult DACOM_API MakeUniqueName(const char* name, const char** out) = 0; // 12 RET 0xC
    virtual Genresult DACOM_API RemapAllRec16FieldD(unsigned long oldID,
                                                    unsigned long newID) = 0; // 13 FUN_06220950 RET 0xC
    // 14 LAB_0621fd20 RET 8: ClearEffects, return 0. The factory (062225b8) calls it on every
    // new library with the creation descriptor.
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

struct IFxEffect : IDAComponent
{
    virtual Genresult DACOM_API SetTransform(unsigned long slot, const Transform* source) = 0;// FUN_0621f610 RET 0xC
    virtual Genresult DACOM_API GetTransform(unsigned long slot, Transform** out) = 0;// LAB_0621f6a0 JMP node+0x40 RET 0xC
    virtual Genresult DACOM_API SetAge(float age) = 0;                  // LAB_0621f7f0 RET 8: node +0x64
    virtual Genresult DACOM_API SetOuterTime(float outerTime) = 0;            // LAB_0621f820 RET 8: node +0x5C
    virtual Genresult DACOM_API ComposeTransforms(void* arg) = 0;      // FUN_0621f6d0 RET 8
    virtual Genresult DACOM_API Update(void* arg) = 0;                 // FUN_0621f730 RET 8
    virtual Genresult DACOM_API Draw(void* arg) = 0;                   // FUN_0621f790 RET 8
    virtual Genresult DACOM_API FindNodeByID(void* a, void** b) = 0;    // LAB_0621fa40 RET 0xC
    virtual Genresult DACOM_API IsFinished(void* arg) = 0;             // LAB_0621fa80 RET 8
    virtual Genresult DACOM_API EnumerateNodes(void* a, void* b) = 0;  // LAB_0621fb50 RET 0xC
    virtual Genresult DACOM_API DestroyNodes(void* arg) = 0;           // FUN_0621fba0 RET 8: free nodes by mask 1=emitters, 2=fields, 4=appearances, 7=all
    virtual Genresult DACOM_API SetLODInput(float lodInput) = 0;            // LAB_0621f850 RET 8: node +0x88
    virtual Genresult DACOM_API GetBoundingSphere(void* arg) = 0;      // LAB_0621f880 RET 8
    virtual Genresult DACOM_API GetBoundComponent(void** out) = 0;     // 16 LAB_0621fd00 RET 8
    virtual Genresult DACOM_API DestructorSlot() = 0;                  // FUN_06220d70 scalar deleting dtor
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;         // +0x48 FUN_0621eed0 RET 8
};

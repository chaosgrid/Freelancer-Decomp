// Shared constants, globals and helpers of the effects module: name CRC, strings and FDUMP,
// appearance pools, cached COM pointers, particle and math helpers, call thunks for the
// pipeline and vertex buffers, and the readers of ALE node-library data.
//
// The globals are defined in alchemy_common.cpp.
//
// Retail: alchemy.dll.

#pragma once

#include "alchemy_types.h"

struct ICamera;

namespace AlchemyImpl
{
    // ---- Constants ----------------------------------------------------
    // GR_INTERFACE_UNSUPPORTED / GR_OUT_OF_MEMORY are DACOM-wide and come from dacom.h;
    // only alchemy's own ALE codes live here.
    extern const Genresult GR_ALE_LOAD_FAIL;
    extern const Genresult GR_ALE_CREATE_FAIL;
    extern const void* g_RegisterPriority;

    extern const char g_ALENodeName[];
    extern const char g_NodeLibName[];
    extern const char g_FXNodeFactory[];
    extern const char g_ColideTypo[];
    extern const char g_CollideFixed[];
    extern const unsigned long NODE_PARENT_ROOT;
    extern const char g_ALELeaveNode[];
    extern const char g_ALEFileSystemName[];
    extern const unsigned long ALE_DESC_SIZE;
    extern const unsigned long ALE_ACCESS_READ;
    extern const unsigned long ALE_ACCESS_WRITE;
    extern const unsigned long ALE_SHARE_READ;
    extern const unsigned long ALE_OPEN_EXISTING;
    extern const unsigned long ALE_CREATE_ALWAYS;
    extern const unsigned long ALE_FILE_FLAGS;
    extern const unsigned long ALE_VERSION10_BITS; // 1.0f DAT_0624bac4
    extern const unsigned long ALE_VERSION11_BITS; // 1.1f
    // Used as an array bound (char NameBuf[ALE_NAME_MAX]) across translation
    // units, so it must be a real constant expression, not an extern const.
    constexpr unsigned long ALE_NAME_MAX = 0x100;

    // Node_ClassName, the first property of every node's set (alchemy_genericfx.cpp's base table).
    constexpr unsigned long NODE_CLASS_NAME_HASH = 0xF54EF296;
    extern const unsigned long CRC32_POLY;

    extern const char g_AlchemySection[];
    // FUN_062013f0 / LAB_06201330 FDUMP - EXE/alchemy.dll exact bytes.
    extern const char g_AlchemyCppPath[];
    extern const char g_FdumpErrorFmt[];
    extern const char g_FdumpWarningFmt[];
    extern const char g_MsgAcquirePipeline[];
    extern const char g_MsgAcquireTexLib[];
    extern const char g_MsgAcquireVB[];
    extern const char g_MsgAcquireIB[];
    extern const char g_MsgAcquireDraw[];
    extern const char g_MsgCreateVB[];
    extern const char g_MsgDrawWithoutBegin[];
    extern const char g_MsgBeginWithoutEnd[];
    extern const char g_MsgEndWithoutBegin[];
    extern const unsigned int ALCHEMY_VB_FVF; // D3DFVF_XYZ|DIFFUSE|TEX1
    extern const unsigned long ALCHEMY_VERTEX_STRIDE; // FUN_06208aa0 pointer += 0x18
    extern const unsigned long BATCH_LIST_COUNT; // DAT_062578b4 .. DAT_062578e4 stride 0xC
    extern const char g_DrawContextCpp[];
    extern const char g_MsgEndBeforeBegin[];
    extern const char g_MsgMoreVerts[];
    extern const char g_MsgMoreIndices[];
    extern const char g_MsgEndBeforeDraw[];
    extern const unsigned long ASSOC_EMITTER_APPEARANCE;
    extern const unsigned long ASSOC_APPEARANCE_FIELD;

    // FUN_06203c20 / FUN_06203480 defaults when the key or parser is missing.
    extern const unsigned long DEFAULT_POOL_SIZE;
    extern const unsigned long DEFAULT_USE_MATERIAL_BATCHER;

    // FUN_0623ebc0 element sizes (third arg) per appearance pool.
    extern const unsigned long STRIDE_BASIC;
    extern const unsigned long STRIDE_PARTICLE;
    extern const unsigned long STRIDE_RECT;
    extern const unsigned long STRIDE_PERP;
    extern const unsigned long STRIDE_MESH;
    extern const unsigned long STRIDE_ORIENTED;
    extern const unsigned long STRIDE_DUST;
    extern const unsigned long STRIDE_BEAM;

    extern const char g_CharsetValue[];
    extern const char g_CharsetDigits[];

    // Field descriptor ramp defaults; see the definitions in alchemy_common.cpp for the
    // builder addresses and property hashes.
    extern const float DEFAULT_GRAVITY;
    extern const float DEFAULT_AIR_APPROACH;
    extern const float DEFAULT_AIR_MAGNITUDE;
    // CFXRadialField's descriptor ramp defaults (FUN_06235f50 SetKey literals), named by the
    // property table at .data 0x062569c8: Magnitude 10.0, Approach 0.3, Radius 50.0.
    extern const float DEFAULT_RADIAL_MAGNITUDE;
    extern const float DEFAULT_RADIAL_APPROACH;
    extern const float DEFAULT_RADIAL_RADIUS;
    // Turbulence descriptor ramps: inner +0x4c TurbulenceField_Approach 1.0, +0x50
    // TurbulenceField_Magnitude 10.0 (see alchemy_common.cpp).
    extern const float DEFAULT_TURBULENCE_APPROACH;
    extern const float DEFAULT_TURBULENCE_MAGNITUDE;
    // FUN_06219a30 (CFXCollideField's ctor) hardcodes the reflect 0.7f.
    extern const float DEFAULT_COLLIDE_REFLECT;
    extern const float DEFAULT_COLLIDE_WIDTH;
    extern const float DEFAULT_COLLIDE_HEIGHT;

    // ---- Shared globals -------------------------------------------------
    // FUN_0623ef70 / IAlchemy+0x14: DAT_06256d68 table (= dacom DAT_065b8530),
    // case-preserving. NOT IEEE 0xEDB88320. NOT DACOM_CRC::GetCRC32 (lowercase).
    extern unsigned long g_CRC32Table[256];
    extern unsigned char g_CRC32Ready;
    extern char g_ResolvedName[0x100];
    extern char g_NodeLibraryResolvedName[0x100];
    extern char g_EffectResolvedName[0x100];

    extern AlchemyDefaults g_Defaults;
    extern AppearancePool g_PoolBasic;
    extern AppearancePool g_PoolParticle;
    extern AppearancePool g_PoolRect;
    extern AppearancePool g_PoolPerp;
    extern AppearancePool g_PoolMesh;
    extern AppearancePool g_PoolOriented;
    extern AppearancePool g_PoolDust;
    extern AppearancePool g_PoolBeam;

    extern unsigned long g_MaxVertices; // FUN_06202260 / DAT_06255064
    extern unsigned long g_MaxIndices;  // FUN_06202270 / DAT_06255068

    extern bool g_InDraw;              // DAT_06257918
    extern IAlchemy* g_EffectAlchemy;             // DAT_06257a3c
    extern IFxNodeLibrary* g_EffectNodeLibrary;    // DAT_06257a38
    extern IAlchemy* g_InitializedAlchemy;        // DAT_06257bb8
    // DAT_06257b9c: IFxRuntime +0x24 LAB_0623b6a0 store / +0x28 LAB_0623b740 get+AddRef.
    // Client FUN_004f70d0 writes DAT_00674cdc = FUN_004f67e0 (8-byte, vtable 005d98bc).
    // Not IEngine. Mesh Extra2 is the OUT of factory+0x0C = FUN_004f6810, not this pointer.
    extern IFxMeshFactory* g_FXMeshFactory;
    // IFxRuntime Bind* raw stores (no AddRef): DAT_06257b98 (LAB_0623b670, the IAlchemy),
    // DAT_06257b94 (LAB_0623b680) and DAT_06257b90 (LAB_0623b690, the IFxEffectLibrary).
    // The particle appearance's child-effect spawn FUN_0622f6a0 / FUN_0622fcf0 reads
    // b98 and b90 directly.
    extern IAlchemy* g_RuntimeAlchemy;
    extern void* g_RuntimeUnknown;
    extern IFxEffectLibrary* g_RuntimeEffectLibrary;
    extern CI3DMathEngine* g_G3DMath;    // DAT_06257a6c via FUN_0623e830
    extern IDAComponent* g_RootNode;  // DAT_062578b0 - GetRootNode / Detach root
    extern IDAComponent* g_PipelineOuter;   // DAT_0625790c desc+8
    extern IRenderPipeline* g_RenderPipeline;  // DAT_06257bc0
    extern ITextureLibrary2* g_TextureLibrary;  // DAT_06257bbc
    extern IRPVertexBuffer* g_RpVertexBuffer;  // DAT_06257bc4
    extern IRPIndexBuffer* g_RpIndexBuffer;   // DAT_06257bc8
    extern IRPDraw* g_RpDraw;          // DAT_06257bcc
    extern void* g_VBHandle;                // DAT_0625791c
    extern void* g_IBHandle;
    extern unsigned long g_DrawCookie;            // DAT_06257908
    extern unsigned long g_DrawCounters[9];       // DAT_062578e4
    extern unsigned char g_DrawFlagA;             // DAT_06255060
    extern unsigned char g_DrawFlagB;             // DAT_06255061

    extern BatchList g_BatchLists[];

    // The six draw contexts (each FUN_06240f40-initialised from the __xc table) and the VB
    // handle FUN_06240f50 snapshots for all of them.
    extern AlDrawContext g_BeamDrawContext;     // DAT_0625792c
    extern AlDrawContext g_DustDrawContext;     // DAT_0625797c
    extern AlDrawContext g_BasicDrawContext;    // DAT_062579dc
    extern AlDrawContext g_OrientedDrawContext; // DAT_06257a74
    extern AlDrawContext g_PerpDrawContext;     // DAT_06257aec
    extern AlDrawContext g_RectDrawContext;     // DAT_06257b40
    extern void* g_DrawVBHandle;                 // DAT_06257bd4

    extern unsigned long g_AlchemyRandState;
    extern unsigned long g_AlchemyRandCounter;

    // ---- CRC / hash / string helpers ------------------------------------
    void EnsureCRC32Table();
    unsigned long HashNameCRC(const char* name);
    void CopyCString(char* dest, unsigned long destChars, const char* src);
    void FixColideFieldAlias(char* name);

    // ---- FDUMP helpers ----------------------------------------------------
    void FdumpAlchemyError(int line, const char* message);
    void FdumpAlchemyWarning(int line, const char* message);
    void FdumpDrawContextError(int line, const char* message);
    bool NameEqual(const char* left, const char* right);

    // FUN_06227710: map hit → prototype->vtable[+0x0C](out): the prototype's
    // IGenericFx::CloneNode.
    // Entry->Name is the instance-name key (Rec.B), not a DACOM class name.
    Genresult InstantiateFromNodeLibPrototype(IDAComponent* prototype, IDAComponent** out);

    // Defined in alchemy_genericfx.h, which includes this header.
    class CGenericFXObjectBase;

    // ---- Appearance-pool alloc/free --------------------------------------
    void UnlinkPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node);
    void AppendPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node);
    // As above, on PooledParticle's own Next/Prev: the per-node particle list
    // (CGenericFXObjectBase::m_InstanceListHead/Tail_) that IntegratePool and
    // ApplyFieldsToPool walk.
    void UnlinkParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    void AppendParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    void ResetAppearancePoolLists(AppearancePool* pool);
    void FreeAppearancePool(AppearancePool* pool);
    AppearancePool* PoolForAppearanceFactory(const char* factory);

    // ---- COM-pointer helpers ----------------------------------------------
    IDAComponent** AssignComPtr(IDAComponent** slot, IDAComponent* value);
    void ReleaseComPtr(IDAComponent** slot);
    // Typed Release-and-null for a smart-pointer member (the FUN_0620a010 /
    // FUN_06209ff0 / FUN_0620a030 / FUN_0620a0d0 family: release a non-null pointer, null
    // the slot).
    template <typename InterfaceType>
    void ReleaseDescriptorSlot(InterfaceType*& slot)
    {
        if (slot != nullptr)
        {
            slot->Release();
            slot = nullptr;
        }
    }

    // ---- Particle / math helpers -------------------------------------------
    PooledParticle* ParticleFromUsedLink(AppearancePool* pool, PoolLink* link);
    void* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const float* six, float age,
                          float duration);
    void FillIdentity3X3(Matrix* out);
    void LerpVel3(float* vel, const float* target, float alpha);
    void LerpVel3(float* vel, double targetX, float targetY, float targetZ, float alpha);
    double AlchemyRand01(); // FUN_0623f1f0: the x87 product, unrounded
    // Walks Owner's own particle list (m_InstanceListHead/Tail_).
    void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, const float& dt);

    // ---- 3D-math / mesh-pose helpers ---------------------------------------
    CI3DMathEngine* Create3DMath();
    // The module's one lazily created engine (a deviation: retail has one per source file).
    CI3DMathEngine* Shared3DMath();
    CI3DMathEngine* Acquire3DMath();
    ICamera* DrawCameraFromCookie();
    const Transform* GetDrawCameraTransform();
    // ComputeGeneralInverseTransform is FUN_0622d2e0: CI3DMathEngine::GeneralInverse
    // (vtable+0x5c) on a 12-float transform; used by oriented/perp/rect.
    Vector* TransformOrientedBoundsCenter(const Transform& xform, Vector& out,
                                           const Vector& input);
    Vector* TransformPerpBoundsCenter(const Transform& xform, Vector& out,
                                       const Vector& input);
    Transform* ComputeGeneralInverseTransform(const Transform& source,
                                              Transform& out, float& outW);
    // The node-transform cache (FUN_062400b0 / FUN_062400f0 / FUN_062401a0: node+0x4
    // flags, +0x1c raw, +0x4c composed, provider +0x80 -> Node_Transform) lives in
    // CGenericFXObjectBase (GetNodeTransform / SetNodeTransform / ComposeNodeTransform,
    // alchemy_genericfx.h). Retail composes the animated tail as Mul(world, Local)
    // (0x062402dd).

    void* AllocPoolItem(AppearancePool* pool);
    void FreePoolItem(AppearancePool* pool, void* item);
    void ReleaseAppearancePoolItem(AppearancePool* pool, void* item);
    void AllocateAppearancePool(AppearancePool* pool, unsigned long count, unsigned long stride);
    void FreeAllAppearancePools();
    void ComputeDrawBufferHints();

    // ---- Generic COM/VB call-thunk helpers -----------------------------------
    Genresult CallSelectVB(IRPVertexBuffer* vb, void* handle);
    Genresult CallGetRenderState(IRenderPipeline* pipeline, int state, int* out);
    Genresult CallSetRenderState(IRenderPipeline* pipeline, int state, int value);
    Genresult CallUnlockVB(IRPVertexBuffer* vb, void* handle);
    Genresult CallUnlockIB(IRPIndexBuffer* ib, void* handle);
    Genresult CallSelectIB(IRPIndexBuffer* ib, void* handle, unsigned int baseVertexIndex);
    Genresult CallDrawIndexed(IRPDraw* draw, unsigned long prim, unsigned int minIndex,
                              unsigned int numVerts, unsigned int startIndex, unsigned int count);
    // FUN_06208640: Out = CI3DMathEngine::MulTransform(A, B), 12-float transforms.
    void ComposeTransform(Transform* out, const Transform* a, const Transform& b);
    unsigned short AlSubmitVertex(AlDrawContext& context, float x, float y, float z,
                                  unsigned long diffuse, float u, float v);
    void AlSubmitQuadIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                             unsigned short i2, unsigned short i3);
    void AlSubmitTriangleIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                                 unsigned short i2);
    bool AlDrawContextBegin(AlDrawContext& context, unsigned long prim, unsigned long vertCount,
                            unsigned long indexCount);
    unsigned long AlDrawContextEnd(AlDrawContext& context);
    Genresult AlDrawContextDraw(AlDrawContext& context);
    void ClearBatchLists();
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance);
    void FlushAppearanceBatches();
    unsigned long ParseAlchemyINIValue(char* buffer, unsigned long defaultValue);
    unsigned long ReadAlchemyINIValue(ICOManager* manager, IProfileParser* parser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out);
    void ApplyAlchemyINIAndPools(ICOManager* manager);

    // ---- ALE node-lib parsing helpers (shared by CAlchemy / CFXEffectArchetype
    //      / CFXEffectObject / FGenericFxObject) ------------------------------
    // g_AlchemySinCos: FUN_0623f6b0 (cos -> Out[0], sin -> Out[1]); FUN_0623f590 when the CPU
    // has SSE.
    using FnAlchemySinCosFn = void (*)(float, float*);
    extern FnAlchemySinCosFn g_AlchemySinCos;
    void SelectAlchemyMathImplementation();
    // bLiveItemsOnly: apply only to items with Age < Duration (the particle appearance's
    // inline walk, 0x0623046b); every other retail copy applies to every listed item.
    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly);
    // Direct node-library readers; mutations and COM cleanup follow each chunk read.
    int ReadRampSingleBlock(ALEChunk* chunk, IRampSingle* target);
    int ReadRampColorBlock(ALEChunk* chunk, IRampColor* target);
    int ReadAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* target);
    int ReadAnimatedSingleRamp(ALEChunk* chunk, INestedSingleRamp* outer,
                               unsigned long versionBits);
    int ReadAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim,
                              unsigned long versionBits);
    IGenericFx* AsFXNode(void* node);
    IDAComponent* CallGetAttachParent(void* node);
    IDAComponent* CallGetFirstChild(void* node);
    IDAComponent* CallGetNextSibling(void* node);
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child);
    unsigned long RemapNodeLibHash(unsigned long hash);
    unsigned long RemapNodeLibKind(unsigned long kind, unsigned long versionBits);
    // The node library's property stream: the loader's loop over FUN_062291a0 and the
    // save's per-node body of FUN_062281c0 (class name, LAB_06228350 per row, zero type).
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits);
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node);

} // namespace AlchemyImpl

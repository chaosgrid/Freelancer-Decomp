// Shared constants, globals and helpers of the effects module: name CRC, strings and FDUMP,
// field defaults, the module's component pointers, and math helpers. It includes the
// declarations of the ALE node-library readers and writers (NodeLibraryFile.h); those of the
// pools and the draw context come with alchemy_types.h (AppearancePool.h, AlDrawContext.h).
//
// The globals are defined in Shared.cpp.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "NodeLibraryFile.h"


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
    // Used as an array bound (char NameBuf[ALE_NAME_MAX]) across translation
    // units, so it must be a real constant expression, not an extern const.
    constexpr unsigned long ALE_NAME_MAX = 0x100;

    // Node_ClassName, the first property of every node's set (alchemy_genericfx.cpp's base table).
    constexpr unsigned long NODE_CLASS_NAME_HASH = 0xF54EF296;
    extern const unsigned long CRC32_POLY;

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
    extern const unsigned long ASSOC_EMITTER_APPEARANCE;
    extern const unsigned long ASSOC_APPEARANCE_FIELD;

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
    void FillIdentity3X3(Matrix* out);
    void LerpVel3(float* vel, const float* target, float alpha);
    void LerpVel3(float* vel, double targetX, float targetY, float targetZ, float alpha);
    // ---- 3D-math / mesh-pose helpers ---------------------------------------
    CI3DMathEngine* Create3DMath();
    // The module's one lazily created engine (a deviation: retail has one per source file).
    CI3DMathEngine* Shared3DMath();
    CI3DMathEngine* Acquire3DMath();
    // The node-transform cache (FUN_062400b0 / FUN_062400f0 / FUN_062401a0: node+0x4
    // flags, +0x1c raw, +0x4c composed, provider +0x80 -> Node_Transform) lives in
    // CGenericFXObjectBase (GetNodeTransform / SetNodeTransform / ComposeNodeTransform,
    // alchemy_genericfx.h). Retail composes the animated tail as Mul(world, Local)
    // (0x062402dd).


} // namespace AlchemyImpl

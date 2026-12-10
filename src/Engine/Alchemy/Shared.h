// Shared constants, globals and helpers of the effects module: name CRC, strings and FDUMP,
// field defaults, the module's component pointers, and math helpers. It includes the
// declarations of the ALE node-library readers and writers (NodeLibraryFile.h); those of the
// pools and the draw context come with AlchemyInternal.h (AppearancePool.h, AlDrawContext.h).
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
    // GR_INTERFACE_UNSUPPORTED / GR_OUT_OF_MEMORY are DACOM-wide and come from DACOM.h;
    // only alchemy's own ALE codes live here.
    constexpr Genresult GR_ALE_LOAD_FAIL = (Genresult)0xFFFFFFFA;
    constexpr Genresult GR_ALE_CREATE_FAIL = (Genresult)0xFFFFFFF8;
    // CAlchemy::FindNode: no node has the searched instance-name hash.
    constexpr Genresult GR_NODE_NOT_FOUND = (Genresult)0xFFFFFFF8;
    // A slot the object does not implement (GetBoundingSphere on a node without a sphere,
    // Pad42, GetKeyFactoryName on a flat ramp); nothing is written.
    constexpr Genresult GR_NOT_IMPLEMENTED = (Genresult)0xFFFFFFF9;

    extern const char g_FXNodeFactory[];
    extern const char g_ALELeaveNode[];
    // Used as an array bound (char name[ALE_NAME_MAX]) across translation
    // units, so it must be a real constant expression, not an extern const.
    constexpr unsigned long ALE_NAME_MAX = 0x100;

    // Node_ClassName, the first property of every node's set (NodePropertySet.cpp's base table).
    constexpr unsigned long NODE_CLASS_NAME_HASH = 0xF54EF296;
    // Node_Name, the node's instance name (the second property of every node's set).
    constexpr unsigned long NODE_NAME_HASH = 0xEFA8CE01;

    // The Alchemy.cpp source path the FDUMP messages name.
    extern const char g_AlchemyCppPath[];
    // ImpFxNode.cpp's __FILE__ (GenericFXObjectBase.cpp, NodePropertySet.cpp).
    extern const char g_ImpFXNodeCppPath[];
    extern const char g_FdumpErrorFmt[];
    extern const char g_FdumpWarningFmt[];


    // ---- Shared globals -------------------------------------------------
    // The name CRC table (the same table as dacom.dll's), case-preserving. Not the IEEE
    // 0xEDB88320 table, and not DACOM_CRC::GetCRC32, which lowercases.
    extern unsigned long g_CRC32Table[256];
    extern unsigned char g_CRC32Ready;
    extern char g_ResolvedName[0x100];
    extern char g_NodeLibraryResolvedName[0x100];
    extern char g_EffectResolvedName[0x100];

    extern IAlchemy* g_EffectAlchemy;
    extern IFxNodeLibrary* g_EffectNodeLibrary;
    extern IAlchemy* g_InitializedAlchemy;
    // The client's mesh factory, stored and handed out (AddRef'd) through IFxRuntime. Not
    // IEngine. The mesh appearance's Extra2 object is one the factory creates, not this
    // pointer.
    extern IFxMeshFactory* g_FXMeshFactory;
    // IFxRuntime's Bind* stores (no AddRef): the IAlchemy, a pointer whose type is not known,
    // and the IFxEffectLibrary. The particle appearance's child-effect spawn reads
    // g_RuntimeAlchemy and g_RuntimeEffectLibrary directly.
    extern IAlchemy* g_RuntimeAlchemy;
    extern void* g_RuntimeUnknown;
    extern IFxEffectLibrary* g_RuntimeEffectLibrary;
    extern CI3DMathEngine* g_G3DMath;    // filled by Acquire3DMath
    extern IDAComponent* g_RootNode;  // GetRootNode / detach root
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

    // A node library lookup's hit: the prototype's IGenericFx::CloneNode. The entry's name
    // is the instance-name key, not a DACOM class name.
    Genresult InstantiateFromNodeLibPrototype(IDAComponent* prototype, IDAComponent** out);

    // Defined in GenericFXObjectBase.h, which includes this header.
    class CGenericFXObjectBase;

    // Typed Release-and-null for a smart-pointer member: release a non-null pointer, null
    // the slot.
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
    // The module's one lazily created engine (a deviation: retail has one per source file).
    CI3DMathEngine* Shared3DMath();
    CI3DMathEngine* Acquire3DMath();
    // The node-transform cache (flags, local and world transforms, Node_Transform) lives in
    // CGenericFXObjectBase (GetNodeTransform / SetNodeTransform / ComposeNodeTransform,
    // GenericFXObjectBase.h).


} // namespace AlchemyImpl

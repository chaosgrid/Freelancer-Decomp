// IEngineInstance: the per-instance callback interface that the engine calls for every instance,
// and the instance and archetype index types.
//
// Implemented by Common's EngineObject, EngBase's own FInstanceTransform and Deformable2's
// FBoneRuntime, and handed to IEngine by every caller. InstanceIndex and ArchetypeIndex are
// `long`, as retail's decorated names show, and are -1 when invalid; the alias names are the
// port's.
//
// Retail: EngBase.dll, IEngineInstance.

#pragma once


#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// Engine instance and archetype ids. Retail's decorated names establish `long` (J):
// ?create_instance@Root@Archetype@@QBEJPAUIEngineInstance@@@Z (returns the instance),
// ?get_engine_index@Root@Archetype@@QBEJXZ (the archetype), ?get_index@EngineObject@@QBEJXZ,
// ?DALib_Engine_get_csys@@YA?AVCsys@@J@Z, ?CompoundInstanceList@@YAXJPAHPAPAJ@Z,
// ?Load@Archetype@@YA_NPAUIFileSystem@@PAJPAH@Z. Both are -1 when invalid. The alias names are
// ours; EngBase hands out the addresses of its own instance and archetype records as the values.
typedef long InstanceIndex;
typedef long ArchetypeIndex;
static const InstanceIndex INVALID_INSTANCE_INDEX = -1;
static const ArchetypeIndex INVALID_ARCHETYPE_INDEX = -1;

// IEngineInstance: 14 stdcall slots, each with the engine instance as its first argument.
// Retail's spelling of every slot comes from EngineObject's exported overrides in Common.dll
// (?initialize_instance@EngineObject@@EAGXJ@Z, ?set_position@EngineObject@@EAGXJABVVector@@@Z,
// ?get_transform@EngineObject@@EBGABVTransform@@J@Z,
// ?get_centered_radius@EngineObject@@EBGXJPAMPAVVector@@@Z, ...). Retail EngineObject vtable
// @ .rdata 0002:000025BC; EngBase's own implementation is vtable 066295d0, Deformable2's
// PTR_LAB_066010a0. IEngine+0xa0 (GetInstanceTransform) is slot 8, get_transform.
struct IEngineInstance
{
    virtual void DACOM_API InitializeInstance(InstanceIndex inst) = 0;                 // +0x00
    virtual void DACOM_API CreateInstance(InstanceIndex inst) = 0;                 // +0x04 RET
    virtual void DACOM_API DestroyInstance(InstanceIndex inst) = 0;                    // +0x08
    virtual void DACOM_API SetPosition(InstanceIndex inst, Vector const& pos) = 0;     // +0x0C
    virtual Vector const& DACOM_API GetPosition(InstanceIndex inst) const = 0;         // +0x10
    virtual void DACOM_API SetOrientation(InstanceIndex inst, Matrix const& orient) = 0; // +0x14
    virtual Matrix const& DACOM_API GetOrientation(InstanceIndex inst) const = 0;      // +0x18
    virtual void DACOM_API SetTransform(InstanceIndex inst, Transform const& xform) = 0; // +0x1C
    // +0x20: what IEngine+0xa0 (GetInstanceTransform) answers.
    virtual Transform const& DACOM_API GetTransform(InstanceIndex inst) const = 0; // +0x20
    virtual void DACOM_API GetCenteredRadius(InstanceIndex inst, float* outRadius,
                                               Vector* outCenter) const = 0;           // +0x24
    virtual void DACOM_API SetCenteredRadius(InstanceIndex inst, float radius,
                                               Vector const& center) = 0;              // +0x28
    virtual void DACOM_API SetInstanceFlags(InstanceIndex inst, unsigned long flags) = 0; // +0x2C
    virtual unsigned long DACOM_API GetInstanceFlags(InstanceIndex inst) const = 0;   // +0x30
    // Whether the world-dirty mark propagates to the instance's children (EngBase
    // FUN_0661f210 reads AL); EngineObject and EngBase's own implementation answer false.
    virtual bool DACOM_API JointChanged(InstanceIndex inst) = 0;                       // +0x34
};

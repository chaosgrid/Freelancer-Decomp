// IEngineInstance: the per-instance callback interface that the engine calls for every instance,
// and the instance and archetype index types.
//
// Implemented by Common's EngineObject, EngBase's own CInstanceTransform and Deformable2's
// CBoneRuntime, and handed to IEngine by every caller. InstanceIndex and ArchetypeIndex are
// `long` as in the original and are -1 when invalid; the alias names are the port's.
//
// Retail: EngBase.dll, IEngineInstance.

#pragma once


#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// Engine instance and archetype ids, `long` as in the original. Both are -1 when invalid. The
// alias names are ours; EngBase hands out the addresses of its own instance and archetype records
// as the values.
typedef long InstanceIndex;
typedef long ArchetypeIndex;
static const InstanceIndex INVALID_INSTANCE_INDEX = -1;
static const ArchetypeIndex INVALID_ARCHETYPE_INDEX = -1;

// IEngineInstance: the engine's callbacks for one instance, each with the engine instance as its
// first argument. The original names come from EngineObject's exported overrides in Common.dll
// (initialize_instance, set_position, get_transform, get_centered_radius, ...).
struct IEngineInstance
{
    virtual void DACOM_API InitializeInstance(InstanceIndex inst) = 0;
    virtual void DACOM_API CreateInstance(InstanceIndex inst) = 0;
    virtual void DACOM_API DestroyInstance(InstanceIndex inst) = 0;
    virtual void DACOM_API SetPosition(InstanceIndex inst, Vector const& pos) = 0;
    virtual Vector const& DACOM_API GetPosition(InstanceIndex inst) const = 0;
    virtual void DACOM_API SetOrientation(InstanceIndex inst, Matrix const& orient) = 0;
    virtual Matrix const& DACOM_API GetOrientation(InstanceIndex inst) const = 0;
    virtual void DACOM_API SetTransform(InstanceIndex inst, Transform const& xform) = 0;
    // What IEngine::GetInstanceTransform answers.
    virtual Transform const& DACOM_API GetTransform(InstanceIndex inst) const = 0;
    virtual void DACOM_API GetCenteredRadius(InstanceIndex inst, float* outRadius,
                                               Vector* outCenter) const = 0;
    virtual void DACOM_API SetCenteredRadius(InstanceIndex inst, float radius,
                                               Vector const& center) = 0;
    virtual void DACOM_API SetInstanceFlags(InstanceIndex inst, unsigned long flags) = 0;
    virtual unsigned long DACOM_API GetInstanceFlags(InstanceIndex inst) const = 0;
    // Whether the world-dirty mark propagates to the instance's children; EngineObject and
    // EngBase's own implementation answer false.
    virtual bool DACOM_API JointChanged(InstanceIndex inst) = 0;
};

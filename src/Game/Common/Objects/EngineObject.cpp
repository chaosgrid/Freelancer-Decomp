// EngineObject: the IEngineInstance base of every CObject (engine instance id, transform,
// radius, instance flags, velocities).
//
// Retail: Common.dll.

#include "Common/Object.h"
#include "ObjectInternal.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <string.h>

using CmnCobject::CopyMatrix9;

// Helpers local to this file.
namespace
{
    // IEngine +0x6c, as update_tree calls it: no test on DALib::g_Engine.
    void UpdateEngineInstance(long instance)
    {
        DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
    }
} // namespace

// Retail: 0x063098a0
CEngineObject::CEngineObject()
{
    m_EngineInstanceID = -1;
    memset(&m_Orientation, 0, sizeof(m_Orientation));
    m_Orientation.e[0][0] = 1.0f;
    m_Orientation.e[1][1] = 1.0f;
    m_Orientation.e[2][2] = 1.0f;
    m_WorldPosition.x = 0.0f;
    m_WorldPosition.y = 0.0f;
    m_WorldPosition.z = 0.0f;
    m_Radius = 0.0f;
    m_RadiusCenter.x = 0.0f;
    m_RadiusCenter.y = 0.0f;
    m_RadiusCenter.z = 0.0f;
    m_InstanceFlags = 0;
}

CEngineObject::~CEngineObject()
{
}

// Retail: 0x06309910
void DACOM_API CEngineObject::InitializeInstance(long inst)
{
    m_EngineInstanceID = (int)inst;
}

void DACOM_API CEngineObject::CreateInstance(long inst)
{
    // FUN_0628f050, an empty body (EngBase slot 1).
    (void)inst;
}

// Retail: 0x06309920
void DACOM_API CEngineObject::DestroyInstance(long inst)
{
    (void)inst;
    m_EngineInstanceID = -1;
}

void DACOM_API CEngineObject::SetPosition(long inst, Vector const& pos)
{
    (void)inst;
    SetPosition(pos);
}

Vector const& DACOM_API CEngineObject::GetPosition(long inst) const
{
    (void)inst;
    return m_WorldPosition;
}

void DACOM_API CEngineObject::SetOrientation(long inst, Matrix const& orient)
{
    (void)inst;
    SetOrientation(orient);
}

Matrix const& DACOM_API CEngineObject::GetOrientation(long inst) const
{
    (void)inst;
    return m_Orientation;
}

void DACOM_API CEngineObject::SetTransform(long inst, Transform const& xform)
{
    (void)inst;
    SetTransform(xform);
}

Transform const& DACOM_API CEngineObject::GetTransform(long inst) const
{
    (void)inst;
    return GetTransform();
}

void DACOM_API CEngineObject::GetCenteredRadius(long inst, float* outRadius,
                                                 Vector* outCenter) const
{
    // FUN_06309a30 (+0x38, +0x3c). No null tests on the outputs.
    (void)inst;
    *outRadius = m_Radius;
    *outCenter = m_RadiusCenter;
}

void DACOM_API CEngineObject::SetCenteredRadius(long inst, float newRadius,
                                                 Vector const& center)
{
    (void)inst;
    m_Radius = newRadius;
    m_RadiusCenter = center;
}

void DACOM_API CEngineObject::SetInstanceFlags(long inst, unsigned long flags)
{
    (void)inst;
    m_InstanceFlags = flags;
}

unsigned long DACOM_API CEngineObject::GetInstanceFlags(long inst) const
{
    (void)inst;
    return m_InstanceFlags;
}

bool DACOM_API CEngineObject::JointChanged(long inst)
{
    (void)inst;
    return false;
}

// Retail: 0x063099b0
Vector const& DACOM_API CEngineObject::GetVelocity(long inst) const
{
    (void)inst;
    static const Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}

void DACOM_API CEngineObject::SetVelocity(long inst, Vector const& vel)
{
    // FUN_062a8910, an empty body.
    (void)inst;
    (void)vel;
}

// Retail: 0x063099f0
Vector const& DACOM_API CEngineObject::GetAngularVelocity(long inst) const
{
    (void)inst;
    static const Vector zero = {0.0f, 0.0f, 0.0f};
    return zero;
}

void DACOM_API CEngineObject::SetAngularVelocity(long inst, Vector const& angVel)
{
    // FUN_062a8910 (shared with set_velocity)
    (void)inst;
    (void)angVel;
}

// Retail: 0x0627cb10
void CEngineObject::SetPosition(Vector const& pos)
{
    m_WorldPosition = pos;
}

// Retail: 0x0627cb30
void CEngineObject::SetOrientation(Matrix const& orient)
{
    CopyMatrix9(m_Orientation, orient);
}

// Retail: 0x0627cb50
void CEngineObject::SetTransform(Transform const& xform)
{
    CopyMatrix9(m_Orientation, xform.rotation);
    m_WorldPosition = xform.translation;
}

Transform const& CEngineObject::GetTransform() const
{
    // m_WorldPosition follows m_Orientation: the two are read as one Transform.
    return *reinterpret_cast<Transform const*>(&m_Orientation);
}

// Retail: 0x06263b80
Matrix const& CEngineObject::GetOrientation() const
{
    return m_Orientation;
}

// Retail: 0x06356500
Vector const& CEngineObject::GetPosition() const
{
    return m_WorldPosition;
}

// Retail: 0x062d1ad0
long CEngineObject::GetIndex() const
{
    return m_EngineInstanceID;
}

float const CEngineObject::GetRadius() const
{
    return m_Radius;
}

// Retail: 0x0627caf0
void CEngineObject::UpdateTree() const
{
    UpdateEngineInstance(m_EngineInstanceID);
}

void CEngineObject::SetCenteredRadius(float newRadius, Vector const& center)
{
    // FUN_0627cb80. A virtual call (vtable +0x28) to the IEngineInstance overload.
    SetCenteredRadius(m_EngineInstanceID, newRadius, center);
}

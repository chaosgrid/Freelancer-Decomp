// Thorn_Marker and Thorn_MarkerReference: the objects MARKER entities are bound to. The classes
// are declared in gf_thorn_marker.h.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#include "GameFlow/Thorn/gf_thorn_marker.h"

#include "GameFlow/Thorn/gf_thorn_light.h" // the reference forwarders shared with the light reference

#include <cstdint>
#include <cstring>

// ---------------------------------------------------------------------------------------
// Thorn_Marker
// ---------------------------------------------------------------------------------------

// FUN_00453690.
CThornMarker::CThornMarker(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc)
{
    m_World.m_Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_World.m_Orient);
}

// LAB_004537d0.
Genresult DACOM_API CThornMarker::SetTransform(const Transform* transform12)
{
    m_World.m_Pos = m_Frame.TransFromFrame(transform12->translation);
    m_World.m_Orient = m_Frame.TransFromFrame(transform12->rotation);
    return GR_OK;
}

// LAB_004538b0.
Genresult DACOM_API CThornMarker::GetTransform(Transform* outTransform12)
{
    Vector const localPos = m_Frame.TransToFrame(m_World.m_Pos);
    outTransform12->translation = localPos;
    Matrix const localOrient = m_Frame.TransToFrame(m_World.m_Orient);
    outTransform12->rotation = localOrient;
    return GR_OK;
}

// LAB_00453750.
Genresult DACOM_API CThornMarker::SetPosition(const Vector* position)
{
    m_World.m_Pos = m_Frame.TransFromFrame(*position);
    return GR_OK;
}

// LAB_00453790.
Genresult DACOM_API CThornMarker::SetOrientation(const Matrix* orient9)
{
    m_World.m_Orient = m_Frame.TransFromFrame(*orient9);
    return GR_OK;
}

// LAB_00453830.
Genresult DACOM_API CThornMarker::GetPosition(Vector* outPosition)
{
    Vector const local = m_Frame.TransToFrame(m_World.m_Pos);
    *outPosition = local;
    return GR_OK;
}

// LAB_00453870.
Genresult DACOM_API CThornMarker::GetOrientation(Matrix* outOrient9)
{
    Matrix const local = m_Frame.TransToFrame(m_World.m_Orient);
    *outOrient9 = local;
    return GR_OK;
}

// FUN_00450870.
InstanceIndex CThornMarker::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// Thorn_MarkerReference
// ---------------------------------------------------------------------------------------

// FUN_00453910.
CThornMarkerReference::CThornMarkerReference(Csys const& scriptFrame, GFScript* inOwner,
                                             ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Target(nullptr)
{
}

Genresult DACOM_API CThornMarkerReference::SetTransform(const Transform* transform12)
{
    return ThornReferenceSetTransform(m_Target, transform12);
}

Genresult DACOM_API CThornMarkerReference::GetTransform(Transform* outTransform12)
{
    return ThornReferenceGetTransform(m_Target, outTransform12);
}

Genresult DACOM_API CThornMarkerReference::SetPosition(const Vector* position)
{
    return ThornReferenceSetPosition(m_Target, position);
}

Genresult DACOM_API CThornMarkerReference::SetOrientation(const Matrix* orient9)
{
    return ThornReferenceSetOrientation(m_Target, orient9);
}

Genresult DACOM_API CThornMarkerReference::GetPosition(Vector* outPosition)
{
    return ThornReferenceGetPosition(m_Target, outPosition);
}

Genresult DACOM_API CThornMarkerReference::GetOrientation(Matrix* outOrient9)
{
    return ThornReferenceGetOrientation(m_Target, outOrient9);
}

// LAB_00450cd0.
void CThornMarkerReference::Stop()
{
    m_Target = nullptr;
}

// LAB_00453550.
InstanceIndex CThornMarkerReference::GetEngineInstance()
{
    return ThornReferenceGetEngineInstance(m_Target);
}

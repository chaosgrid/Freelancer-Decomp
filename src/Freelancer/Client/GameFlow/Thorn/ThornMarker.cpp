// Thorn_Marker and Thorn_MarkerReference: the objects MARKER entities are bound to. The classes
// are declared in ThornMarker.h.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#include "ThornMarker.h"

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
    : CThornReference(scriptFrame, inOwner, desc)
{
}

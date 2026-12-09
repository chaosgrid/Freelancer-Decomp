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

// Retail: 0x00453690
CThornMarker::CThornMarker(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc)
{
    m_World.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_World.Orient);
}

// Retail: 0x004537d0
Genresult DACOM_API CThornMarker::SetTransform(const Transform* transform12)
{
    m_World.Pos = GetFrame().TransFromFrame(transform12->translation);
    m_World.Orient = GetFrame().TransFromFrame(transform12->rotation);
    return GR_OK;
}

// Retail: 0x004538b0
Genresult DACOM_API CThornMarker::GetTransform(Transform* outTransform12)
{
    Vector const localPos = GetFrame().TransToFrame(m_World.Pos);
    outTransform12->translation = localPos;
    Matrix const localOrient = GetFrame().TransToFrame(m_World.Orient);
    outTransform12->rotation = localOrient;
    return GR_OK;
}

// Retail: 0x00453750
Genresult DACOM_API CThornMarker::SetPosition(const Vector* position)
{
    m_World.Pos = GetFrame().TransFromFrame(*position);
    return GR_OK;
}

// Retail: 0x00453790
Genresult DACOM_API CThornMarker::SetOrientation(const Matrix* orient9)
{
    m_World.Orient = GetFrame().TransFromFrame(*orient9);
    return GR_OK;
}

// Retail: 0x00453830
Genresult DACOM_API CThornMarker::GetPosition(Vector* outPosition)
{
    Vector const local = GetFrame().TransToFrame(m_World.Pos);
    *outPosition = local;
    return GR_OK;
}

// Retail: 0x00453870
Genresult DACOM_API CThornMarker::GetOrientation(Matrix* outOrient9)
{
    Matrix const local = GetFrame().TransToFrame(m_World.Orient);
    *outOrient9 = local;
    return GR_OK;
}

// Retail: 0x00450870
InstanceIndex CThornMarker::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// Thorn_MarkerReference
// ---------------------------------------------------------------------------------------

// Retail: 0x00453910
CThornMarkerReference::CThornMarkerReference(Csys const& scriptFrame, GFScript* inOwner,
                                             ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, inOwner, desc)
{
}

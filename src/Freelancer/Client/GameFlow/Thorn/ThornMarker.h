// CThornMarker and CThornMarkerReference: the objects MARKER entities of a Thorn script are
// bound to.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#pragma once

// A CThornMarker is nothing but a frame in world space: Thorn sets and reads it relative to the
// script frame. A CThornMarkerReference forwards to a created marker of the same name in a
// running script; GFScript::SpawnMarker finds it (CGFScriptManager::FindCreatedEntity) and
// writes it into m_Target.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

struct CThornMarker : CThornComponent
{
    // Base ctor, Pos 0, Orient identity.
    CThornMarker(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // CThornComponent
    InstanceIndex GetEngineInstance() override;

private:
    Csys m_World; // the marker in world space
};

struct CThornMarkerReference : CThornReference
{
    // Base ctor, m_Target = null.
    CThornMarkerReference(Csys const& scriptFrame, GFScript* inOwner,
                          ThornEntitySnap const* desc);

    // No virtual function of its own: the transform, position, orientation, Stop and
    // GetEngineInstance functions are CThornReference's, which forward to m_Target, the
    // created marker, or null.
};

// Thorn_Marker and Thorn_MarkerReference: the objects MARKER entities of a Thorn script are
// bound to. RTTI .?AUThorn_Marker@@ / .?AUThorn_MarkerReference@@.
//
// Retail: freelancer.exe, classes Thorn_Marker and Thorn_MarkerReference.

#pragma once

// A Thorn_Marker (operator new(0x9c) in FUN_0044d810, ctor FUN_00453690, identity vtable
// 0x005cd8dc) is nothing but a frame in world space: Thorn sets and reads it relative to the
// script frame. A Thorn_MarkerReference (operator new(0x70), ctor FUN_00453910, identity vtable
// 0x005cda7c) forwards to a created marker of the same name in a running script; the spawn
// FUN_0044d810 finds it (FUN_00456790) and writes it into +0x6c.

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "GameFlow/Thorn/gf_thorn_component.h"

struct CThornMarker : CThornComponent
{
    // FUN_00453690 (thiscall, RET 0xc) -- base ctor, Pos 0, Orient identity.
    CThornMarker(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // ICompoundControl (0x005cd908 / 0x005cd90c)
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_004537d0
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_004538b0

    // IGeoTransformControl (0x005cd87c..0x005cd888)
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_00453750
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;         // 4  LAB_00453790
    Genresult DACOM_API GetPosition(Vector* outPosition) override;        // 5  LAB_00453830
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;      // 6  LAB_00453870

    // identity tail
    InstanceIndex GetEngineInstance() override;                                  // 17 FUN_00450870

    Csys m_World; // +0x6c the marker in world space (position +0x6c, orientation +0x78)
};

struct CThornMarkerReference : CThornComponent
{
    // FUN_00453910 (thiscall, RET 0xc) -- base ctor, +0x6c = 0.
    CThornMarkerReference(Csys const& scriptFrame, GFScript* inOwner,
                          ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_00457c00
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_00457c20

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_00457bc0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;         // 4  LAB_00457be0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;        // 5  LAB_00453560
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;      // 6  LAB_00453580

    // identity tail
    void Stop() override;                                                // 14 LAB_00450cd0
    InstanceIndex GetEngineInstance() override;                                  // 17 LAB_00453550

    CThornComponent* m_Target; // +0x6c the created marker, or null
};

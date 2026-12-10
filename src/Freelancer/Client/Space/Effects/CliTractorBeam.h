// The tractor beam effect, an effect of type EFT_TRACTORBEAM that draws the beam between a
// tractor equipment item and its target.
//
// Built only by the tractor equipment-FX wrapper's activation: allocated with EffectAlloc,
// the CEffectBase constructed with EFT_TRACTORBEAM and its own fields cleared.
//
// Retail: freelancer.exe, the tractor beam effect (Client\space; no source path survives).

#pragma once

#include "EffectBase.h"
#include "Common/ColorRGB.h"

struct CClientEquip;
struct TexShape;

struct CCliTractorBeam : CEffectBase
{
    CCliTractorBeam();
    float GetWorldPos(Vector* out) override;
    unsigned char IsAlive() override { return 1; }
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override { return 1; }
    unsigned char BuildGeometry(CSpaceCamera* cam) override;

private:
    CClientEquip* m_Owner;   // the tractor's equipment-FX wrapper (Init)
    ColorRGB m_Color;        // the tractor companion's colour bytes / 255
    TexShape* m_LineShape;  // g_EffectShapeDB "line" record
    TexShape* m_BulbShape;  // g_EffectShapeDB "bulb" record

public:
    // Owner, colour, "line" / "bulb" shapes (each a ShapeDB find, FDUMP on a miss, false when
    // missing), then the type-bucket link (LinkToTypeList). True on success.
    unsigned char Init(CClientEquip* owner);

    CClientEquip* GetOwner() const { return m_Owner; }
};

// Allocation and construction, written out inside the tractor's equipment FX in the
// original. Null when the allocation failed.
CCliTractorBeam* CliTractorBeamCreate();

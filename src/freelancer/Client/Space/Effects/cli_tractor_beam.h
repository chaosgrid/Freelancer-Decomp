// The tractor beam effect, an effect of type EFT_TRACTORBEAM (0x2d) that draws the beam between
// a tractor equipment item and its target.
//
// Built only by the tractor equipment-FX wrapper's activation (FUN_0052fa10): EffectAlloc(0x84),
// the Effect base constructor with type 0x2d, +0x6c..+0x80 zeroed, vtable PTR_LAB_005ddcec.
//
// Retail: freelancer.exe, the tractor beam effect (Client\space; no source path survives).

#pragma once

// PTR_LAB_005ddcec (9 slots, the Effect table layout):
//   +0x00 LAB_004f7ab0  CEffectBase::Start          +0x04 FUN_004f7bd0 CEffectBase::Kill
//   +0x08 LAB_005133b0  source position / range  +0x0c OnAddHost (empty)
//   +0x10 FUN_004b6c50  returns 1                +0x14 LAB_005133f0 -> FUN_004f7b50
//   +0x18 LAB_0052fba0  returns 1                +0x1c LAB_00512da0 the beam draw
//   +0x20 FUN_0052fbb0  scalar deleting destructor (FUN_004f8dd0, FUN_004f79c0(this, 0x84))

#include "Space/Effects/effect_base.h"
#include "../../Common/ColorRGB.h"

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

    CClientEquip* m_Owner;   // +0x6c the tractor's equipment-FX wrapper (FUN_00512be0)
    ColorRGB m_Color;        // +0x70 the CliEQTractor's color bytes / 255 (DAT_005c7f68)
    TexShape* m_LineShape;  // +0x7c g_EffectShapeDB "line" record
    TexShape* m_BulbShape;  // +0x80 g_EffectShapeDB "bulb" record

    // FUN_00512be0: Owner, colour, "line" / "bulb" shapes (each a ShapeDB find,
    // FDUMP on a miss, false when missing), then the type-bucket link FUN_004f7af0. True on
    // success.
    unsigned char Init(CClientEquip* owner);
};
static_assert(sizeof(CCliTractorBeam) == 0x84, "CliTractorBeam 0x84");

// Inlined in FUN_0052fa10. Null when the allocation failed.
CCliTractorBeam* CliTractorBeamCreate();

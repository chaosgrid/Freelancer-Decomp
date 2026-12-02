// WinObject: a Win3D carrying one engine mesh instance. Base of WinButton (HUD_Button) and
// UIWinObject. RTTI .?AUWinObject@@ : Win3D.
//
// Retail: freelancer.exe, class WinObject.

#pragma once

// Base of WinButton -> HUD_Button (0x005d6fac) and UIWinObject (0x005e5d34).
//
// Scalar deleting dtor FUN_004c9210 (slot 0); vftable 0x005d709c (28 slots).
//
// Layout:
//   +0x07c CClientMeshHolder (0x28); the holder's vftable 0x005d2efc is not modelled
//   +0x0a4 flag byte: bit0 draw the tinted pass, bit1 skip the plain pass (and the lighting of
//          the tinted one)
//   +0x0a5 tint RGBA
//   size 0xac

#include "Common/Graphics/client_mesh_load.h"
#include "Interface/win3d.h"

#include <stddef.h>

class CWinObject : public CWin3D  // retail: WinObject
{
public:
    // FUN_004c9060
    CWinObject();
    // FUN_004c9230
    ~CWinObject() override;

    // slot 5 FUN_004c91a0
    void SetPosition(Vector const* newPosition) override;
    // slot 10 FUN_004c9150
    void Destroy() override;
    // slot 11 FUN_004c91d0
    void Update() override;
    // slot 13 FUN_0059f120
    void Draw() override;

    // FUN_0059f1c0 -- load MeshPath into the holder, then Create(Parent, 0) through slot 9.
    // HUD_Button's "object" key calls it with (0, path, 0).
    bool LoadMeshAndCreate(CWin3D* parent, char const* meshPath, char const* materialPath);

    CClientMeshHolder m_MeshHolder;   // +0x07c
    unsigned char m_DrawFlags;        // +0x0a4
    unsigned char m_TintRGBA[4];      // +0x0a5
    unsigned char m_PadA9[3];         // +0x0a9

private:
    CWinObject(CWinObject const&) = delete;
    CWinObject& operator=(CWinObject const&) = delete;
};

static_assert(sizeof(CWinObject) == 0xac, "retail CWinObject is 0xac bytes");
static_assert(offsetof(CWinObject, m_MeshHolder) == 0x7c, "CWinObject +0x7c mesh holder");
static_assert(offsetof(CWinObject, m_DrawFlags) == 0xa4, "CWinObject +0xa4 draw flags");
static_assert(offsetof(CWinObject, m_TintRGBA) == 0xa5, "CWinObject +0xa5 tint");

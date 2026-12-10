// CWinObject: a CWin3D carrying one engine mesh instance. Base of CWinButton (CHUD_Button) and
// CUIWinObject.
//
// Retail: freelancer.exe, class WinObject.

#pragma once

// m_DrawFlags: bit 0 draws the tinted pass, bit 1 skips the plain pass (and the lighting of the
// tinted one). m_TintRGBA is the tint of that pass.

#include "Common/Graphics/MeshHolder.h"
#include "Interface/Win3D.h"

#include <stddef.h>

class CWinObject : public CWin3D  // retail: WinObject
{
public:
    CWinObject();
    ~CWinObject() override;

    void SetPosition(Vector const* newPosition) override;
    void Destroy() override;
    void Update() override;
    void Draw() override;

    // Loads meshPath into the holder, then calls Create(parent, nullptr).
    // CHUD_Button's "object" key calls it with (0, path, 0).
    bool LoadMeshAndCreate(CWin3D* parent, char const* meshPath, char const* materialPath);

protected:
    CClientMeshHolder m_MeshHolder;
    unsigned char m_DrawFlags;
    unsigned char m_TintRGBA[4];

private:
    CWinObject(CWinObject const&) = delete;
    CWinObject& operator=(CWinObject const&) = delete;
};

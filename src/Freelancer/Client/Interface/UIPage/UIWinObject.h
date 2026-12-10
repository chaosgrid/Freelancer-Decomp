// CUIWinObject: the PAGE_*.txt mesh widget, a CWinObject.
//
// Retail: freelancer.exe, class UIWinObject.

#pragma once

#include "Interface/Controls/WinObject.h"

#include <stddef.h>

class CUIWinObject : public CWinObject
{
public:
    CUIWinObject();
    ~CUIWinObject() override;

    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    // False when payload is null or the mesh load fails.
    bool Create(CWin3D* newParent, void* payload) override;
    // The layout frame while g_UIPageLayoutFrames is set (never in the shipped game), then
    // CWinObject's Draw.
    void Draw() override;

private:
    float m_Width;                           // the payload's Right
    float m_Height;                          // the payload's Bottom
    float m_Depth;                           // the payload's ExtraFloat (5th float)
    Transform m_PageBlock;                   // SetTransform argument copy (ctor: identity)
    float m_Origin[3];                       // m_PageBlock * (0, 0, 0)
    float m_Corner[3];                       // m_PageBlock * (m_Width, -m_Height, 0)
};

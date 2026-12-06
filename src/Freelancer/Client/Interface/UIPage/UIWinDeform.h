// UIWinDeform: the PAGE_*.page character preview widget. It shows one EngineCharacter body
// (a Costume's deformable plus its accessories) through a camera of its own laid over the
// widget's screen rectangle. RTTI .?AUUIWinDeform@@ : Win3D.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#pragma once

// COL 0x005f0f64.
//
// WINFACTORY<UIWinDeform> DAT_0067da94; Create 0x0059cac0 (operator new(0x3f4)).
// vftable 0x005e5804 overrides Win3D's slots 0 (FUN_0059ae40), 5 (with the body's pose),
// 8 (with the camera viewport), 9, 11 (the body advanced in 0.2 s steps) and 13. The body build
// is FUN_0059b220 (EngineCharacterBody::Build, EngineCharacter.cpp).
//
// Layout past Win3D: +0x07c a std::string with no reader or writer anywhere in the exe;
// +0x08c the body (0x298); +0x324 the preview camera (0xc0); +0x3e4 / +0x3e8 width / height in
// world units; +0x3ec the pose Z (ctor -5.0f); +0x3f0 the body's height (ctor -1.0f).

#include "Common/Graphics/EngineCharacter.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"

#include <string>

class CUIWinDeform : public CWin3D
{
public:
    // FUN_0059aca0.
    CUIWinDeform();
    // FUN_0059ae60.
    ~CUIWinDeform() override;

    // slot 5 (+0x14) -- LAB_0059bb40.
    void SetPosition(Vector const* newPosition) override;
    // slot 8 (+0x20) -- LAB_0059b8f0.
    void SetTransform(Transform const* newXform) override;
    // slot 9 (+0x24) -- LAB_0059b8a0.
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 11 (+0x2c) -- LAB_0059bc30.
    void Update() override;
    // slot 13 (+0x34) -- LAB_0059bda0.
    void Draw() override;

    // FUN_0059b020 (thiscall, RET 4) -- the body rebuilt from the costume called Name, then
    // posed; a failed build FDUMPs a notice. Caller: CPageCharacterCreate.
    void SetCostume(char const* name);

    EngineCharacterBody const& GetBody() const { return m_Body; }
    EngineCharacterBody& GetBody() { return m_Body; }
    CSpaceCamera const& GetCamera() const { return m_Camera; }
    CSpaceCamera& GetCamera() { return m_Camera; }
    void SetPoseZ(float value) { m_PoseZ = value; }
    void SetPoseHeight(float value) { m_PoseHeight = value; }

private:
    std::string Field_0x7c;       // +0x07c -- constructed and destroyed only
    EngineCharacterBody m_Body;    // +0x08c
    CSpaceCamera m_Camera;          // +0x324
    float m_Width;                  // +0x3e4
    float m_Height;                 // +0x3e8
    float m_PoseZ;                  // +0x3ec
    float m_PoseHeight;             // +0x3f0

private:
    // The body's pose that SetCostume and SetPosition both spell inline: a rotation of pi about
    // Y, the height (only with a deformable), position {0, 0, m_PoseZ}, then the rotation.
    void PoseBody();

    CUIWinDeform(CUIWinDeform const&) = delete;
    CUIWinDeform& operator=(CUIWinDeform const&) = delete;
};

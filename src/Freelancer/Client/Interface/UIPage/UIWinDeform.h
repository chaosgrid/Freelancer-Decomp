// CUIWinDeform: the PAGE_*.page character preview widget. It shows one EngineCharacterBody
// (a Costume's deformable plus its accessories) through a camera of its own laid over the
// widget's screen rectangle.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#pragma once

#include "Common/Graphics/EngineCharacter.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"

#include <string>

class CUIWinDeform : public CWin3D
{
public:
    CUIWinDeform();
    ~CUIWinDeform() override;

    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;
    void Update() override;
    void Draw() override;

    // The body rebuilt from the costume called name, then
    // posed; a failed build FDUMPs a notice. Caller: CPageCharacterCreate.
    void SetCostume(char const* name);

    // The original has a std::string here that is constructed and destroyed only.
    EngineCharacterBody Body;
    CSpaceCamera Camera;
    float Width;
    float Height;
    float PoseZ;
    float PoseHeight;

private:
    // The body's pose that SetCostume and SetPosition both spell inline: a rotation of pi about
    // Y, the height (only with a deformable), position {0, 0, PoseZ}, then the rotation.
    void PoseBody();

    CUIWinDeform(CUIWinDeform const&) = delete;
    CUIWinDeform& operator=(CUIWinDeform const&) = delete;
};

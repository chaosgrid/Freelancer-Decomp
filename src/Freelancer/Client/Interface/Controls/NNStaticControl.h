// The NeuroNet and HUD mesh that only draws: frames, gauges, cargo bars and the menu "bImg"
// plates. It can rotate, render into a window of its own and be coloured by properties.
//
// Retail: freelancer.exe, Client\Interface\StaticControl.cpp, class StaticControl.

#pragma once

// Built by the "StaticControl" WinFactory and directly by CWinControl::CreateStaticControl.

#include "Space/Cameras/SpaceCamera.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

class CNNStaticControl : public CWinControl
{
public:
    CNNStaticControl();
    ~CNNStaticControl() override;

    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    // data is the INIReader positioned on this control's section
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    void ShowToolTip() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Callers: CWinControl::CreateStaticControl and the mission briefing window
    // (MissionBriefing.cpp). m_ForceRadius / m_RotationSpeed arrive as ints and are stored as floats.
    void Init(char const* newMeshPath, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char newNoZEnable, unsigned char newZClear,
              unsigned char newNoMeshRender, unsigned char newNoWireRender,
              unsigned char newNoColoring, unsigned char newRenderToWindow,
              unsigned char newNoClearRender, int newForceRadius, int newRotationSpeed,
              unsigned char newEnableRotation, Vector const* newStartYpr);

    void SetUseColours(unsigned char value) { m_UseColours = value; }
    // The mesh / wire colour bytes, RGBA in order.
    void SetMeshColour(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_MeshColour[0] = r;
        m_MeshColour[1] = g;
        m_MeshColour[2] = b;
        m_MeshColour[3] = a;
    }
    void SetWireColour(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_WireColour[0] = r;
        m_WireColour[1] = g;
        m_WireColour[2] = b;
        m_WireColour[3] = a;
    }

private:
    // The current angles in radians; the instance's orientation is the parent's turned by
    // these three (SetOrientation).
    float m_CurRoll;
    float m_CurPitch;
    float m_CurYaw;
    // "starting_yaw_pitch_roll" as x yaw, y pitch, z roll; Update snaps the current angles
    // back to these while rotation is off.
    Vector m_StartYpr;
    unsigned char m_NoMeshRender;
    unsigned char m_NoWireRender;
    unsigned char m_NoColoring;
    // The original has a byte here that the constructor zeroes and WIN_PROP_LIT sets to a != 0;
    // nothing reads it.
    unsigned char m_UseColours;    // draw in m_MeshColour / m_WireColour (STATIC_PROP_COLOURS)
    unsigned char m_EnableRotation;
    unsigned char m_NoClearRender; // ctor 1; not read by this class
    unsigned char m_RenderToWindow;
    unsigned char m_ZClear;
    CSpaceCamera m_Camera;         // the render-to-window camera
    unsigned char m_MeshColour[4];
    unsigned char m_WireColour[4];
    float m_ForceRadius;           // the draw scale is m_ForceRadius / the instance's radius
    float m_RotationSpeed;         // radians per second added to the yaw while rotation is on

private:
    CNNStaticControl(CNNStaticControl const&) = delete;
    CNNStaticControl& operator=(CNNStaticControl const&) = delete;
};

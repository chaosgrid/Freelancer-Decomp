// The jump tunnel a player ship flies through, loaded from the [Data] gateTunnels ini and
// driven by the ship's JumpShipEffect, which finds it by its jump_tunnel id.
//
// Retail: freelancer.exe, Client\Space\GateTunnel.cpp.

#pragma once

// The state hooks (EnterIdleState, EnterJumpOutState, EnterInTunnelState, EnterJumpInState)
// are virtual and reached through SetState. The nine spline curves are GateTunnelCurve. The
// list g_GateTunnels is filled by CGateTunnel::LoadINI and emptied by GateTunnelsClear.
//
// The curves hold std::vectors, so nothing may address the class by raw offset.

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Graphics/ShapeDB.h"
#include "X86Math/X86Math.h"

#include <vector>

class CClientShipGameobj; // Objects/ClientShipGameobj.h
struct CGameLight;        // GameLight.h
struct CSpaceCamera;      // SpaceCamera.h

// One cubic segment of a curve: value = ((c3 t + c2) t + c1) t + c0.
struct GateTunnelCoeff
{
    float c0;
    float c1;
    float c2;
    float c3;

    // The cubic at t, unrounded.
    double Eval(float t) const;
};

// The natural-end cubic spline through y[0..n] (tridiagonal solve for
// the tangents d, then out[i] = {y[i], d[i], 3(y[i+1]-y[i]) - 2d[i] - d[i+1],
// 2(y[i]-y[i+1]) + d[i] + d[i+1]}). out is emptied and resized to n segments.
void GateTunnelSolveSpline(float const* y, int n, std::vector<GateTunnelCoeff>* out);

// A random spline: the control values, their segments and the range new control values are
// drawn from.
struct GateTunnelCurve
{
    // Empty, with the range [0, 1] the tunnel constructor gives every curve.
    GateTunnelCurve();

    // The curve at t in [0, 1]: t == 1 gives the last control value, anything
    // else the segment floor(count * t) at the fraction. Unrounded.
    double Sample(float t) const;

    // count control values drawn uniformly from
    // [minimum, maximum] (which become the curve's range), the first zeroHead and the last
    // zeroTail forced to 0, then the spline.
    void Randomize(int count, float minimum, float maximum, int zeroHead, int zeroTail);

    // With shift >= 8 and at least 8 control values: the
    // last shift values move to the front, the rest are redrawn from the range, the spline is
    // rebuilt, and -((count - shift) / (count - 1)) (integer division) comes back; otherwise 0.
    double Scroll(int shift);

    // count control values read from source with a stride
    // of floats, then the spline.
    void SetFromSamples(int count, float const* source, int stride);

    // EmitLayer's m_Brightness sample: the curve at t as Sample computes it, except that the
    // fraction is rounded to a float and evaluated through GateTunnelCoeff::Eval.
    double SampleWithFloatFraction(float t) const;

    float GetMinimum() const { return m_Minimum; }
    float GetMaximum() const { return m_Maximum; }
    // m_Minimum, then m_Maximum.
    void SetRange(float minimum, float maximum)
    {
        m_Minimum = minimum;
        m_Maximum = maximum;
    }

private:
    std::vector<float> m_Samples;
    std::vector<GateTunnelCoeff> m_Coeffs;
    float m_Minimum;
    float m_Maximum;
};

// One render layer (two per tunnel). The constructor and destructor are TextureRef's; the
// rest is set by the loader's [layer] section.
struct GateTunnelLayer
{
    TextureRef Texture;  // texture (a g_EffectShapeDB shape's record)
    Vector Color;        // color (defaults 0.5)
    float NearAlpha;      // near_alpha (1.0)
    float FarAlpha;       // far_alpha (0.0)
    float RadiusFactor;   // radius_factor (1.0)
    float UOffset;        // u_offset (0.0), scrolled by Du
    float VOffset;        // v_offset (0.0), scrolled by Dv
    float Du;             // du (0.09)
    float Dv;             // dv (0.07)
    float VScale;         // v_scale (10.0)

    GateTunnelLayer();
};

// CGateTunnel::m_State: the phase of a jump the JumpShipEffect methods set (SetState).
enum GateTunnelState : int
{
    GATE_TUNNEL_STATE_IDLE = 0,       // not drawn or updated
    GATE_TUNNEL_STATE_JUMP_OUT = 1,   // StartJumpOut: the curves rebuilt, the tunnel light made
    GATE_TUNNEL_STATE_IN_TUNNEL = 2,  // EnterTunnel: the speed clock restarted
    GATE_TUNNEL_STATE_JUMP_IN = 3,    // StartJumpIn: the tunnel light released
};

// A struct (not a class) because JumpEffect.h forward-declares it as one.
struct CGateTunnel
{
    CGateTunnel();
    virtual ~CGateTunnel();
    // The state hooks, reached through SetState.
    virtual void EnterIdleState();
    virtual void EnterJumpOutState();
    virtual void EnterInTunnelState();
    virtual void EnterJumpInState();

    CGateTunnel(CGateTunnel const&) = delete;
    CGateTunnel& operator=(CGateTunnel const&) = delete;

    // m_State = newState, then the state hook for newState 0..3. Called by the
    // JumpShipEffect methods.
    void SetState(GateTunnelState newState);
    // Caller: JumpShipEffect::Update.
    void Update(float dt);
    // Caller: the JumpShipEffect's tunnel draw.
    void Draw(CSpaceCamera* camera);
    // The path frame at t -- columns (left, up, forward), the point on the path as
    // translation.
    void BuildFrame(Transform* out, float t) const;
    // One layer's ring strips from t0 to t1.
    void EmitLayer(float t0, float t1, GateTunnelLayer* layer, int layerIndex);
    void RebuildPath(int shift);
    void RebuildColorOffsets(int shift);

private:
    IDString m_ID;                  // nickname ("default")
    int m_LayerCount;
    GateTunnelLayer m_Layers[2];
    unsigned char m_WriteDepthBuffer; // write_depth_buffer (1)
    int m_NumSplineControlPoints;    // num_spline_control_points (11)
    float m_XRange;                  // x_range (0)
    float m_YRange;                  // y_range (0)
    float m_ZRange;                  // z_range (0)
    float m_MinRadius;               // min_radius (50)
    float m_MaxRadius;               // max_radius (50)
    float m_FarRadiusFactor;         // far_radius_factor (1.0)
    float m_MinSpeed;                // min_speed (3e-5)
    float m_MaxSpeed;                // max_speed (0.06)
    float m_TimeToMaxSpeed;          // time_to_max_speed (8)
    float m_NumTSteps;               // num_t_steps (200); Draw negates it around a layer
    float m_NumSSteps;               // num_s_steps (12)
    float m_MinRotation;             // min_rotation (-pi)
    float m_MaxRotation;             // max_rotation (pi)
    Vector m_MinRGB;                // min_rgb (0)
    Vector m_MaxRGB;                // max_rgb (0)
    GateTunnelCurve m_PathX;
    GateTunnelCurve m_PathY;
    GateTunnelCurve m_PathZ;
    GateTunnelCurve m_Radius;
    GateTunnelCurve m_Rotation;     // [min_rotation, max_rotation]; nothing reads it
    GateTunnelCurve m_Brightness;   // [0.5, 1.0], scales the layer colour
    GateTunnelCurve m_ColorOffsetR;
    GateTunnelCurve m_ColorOffsetG;
    // [min_rgb.z, max_rgb.z]; EmitLayer samples m_ColorOffsetR for blue, as in the original.
    GateTunnelCurve m_ColorOffsetB;
    Transform m_Frame;               // the path's world frame (the JumpShipEffect sets it)
    CClientShipGameobj* m_Ship;
    float m_SpeedClock;
    // The original has an int here that nothing writes or reads.
    int m_SegmentIndex;
    float m_Phase;                   // the path position (0..1) the ship is at
    Vector m_ShipPosition;
    Matrix m_ShipOrientation;
    GateTunnelState m_State;
    CGameLight* m_Light;
    Vector m_LightDirection;

public:
    // m_Ship = ship. Caller: the JumpShipEffect gate constructor.
    void SetShip(CClientShipGameobj* ship);

    // [gate_tunnel] / [layer] sections of the resolved path into g_GateTunnels. Caller: the
    // space init.
    static void LoadINI(char const* path);

    IDString const& GetID() const { return m_ID; }
    void SetFrame(Transform const& frame) { m_Frame = frame; }
    CGameLight* GetLight() const { return m_Light; }
};

// The loaded tunnels. Its exit-time destructor owns the elements: every non-null tunnel still
// listed is deleted before the storage is freed.
struct GateTunnelList : std::vector<CGateTunnel*>
{
    GateTunnelList() = default;
    GateTunnelList(GateTunnelList const&) = delete;
    GateTunnelList& operator=(GateTunnelList const&) = delete;
    ~GateTunnelList();
};
extern GateTunnelList g_GateTunnels;

// The tunnel whose m_ID equals *id, else an FDUMP warning and null. Caller: the
// JumpShipEffect gate constructor.
CGateTunnel* GateTunnelFind(IDString const* id);

// Every tunnel deleted, the list emptied. Caller: the space teardown.
void GateTunnelsClear();

// The jump tunnel a player ship flies through, loaded from the [Data] gateTunnels ini and
// driven by the JumpShipEffect (Ship +0x188) that finds it by its jump_tunnel id.
//
// Retail: freelancer.exe, Client\Space\GateTunnel.cpp (path string .rdata 0x005da560).

#pragma once

// Class GateTunnel: operator new(0x2b8), constructor FUN_004fee30, vtable 0x005da71c
//   slot 0 FUN_004ff070  scalar deleting destructor (body FUN_004ff0d0)
//   slot 1 FUN_00501080  EnterIdleState -- reset the clocks and the ship
//   slot 2 LAB_005010b0  EnterJumpOutState -- rebuild every curve, create the tunnel light
//   slot 3 LAB_00501290  EnterInTunnelState -- restart the speed clock
//   slot 4 FUN_005012a0  EnterJumpInState -- release the tunnel light
// and its members SetState FUN_004ff360, SetShip FUN_004ff3b0, Update FUN_004ff3c0, Draw
// FUN_004ffab0 (+ BuildFrame FUN_004ffbb0, EmitLayer FUN_004ffe50), RebuildPath FUN_00500a80,
// RebuildColorOffsets FUN_00500de0. The nine 0x28-byte spline curves are GateTunnelCurve
// (FUN_00501720 / FUN_005012e0 / FUN_00501470 / FUN_00501750 / FUN_00501810, the solver
// FUN_005018a0 and the cubic FUN_00501c40). The list DAT_00674f9c is filled by CGateTunnel::LoadINI
// (FUN_004fe1c0) and emptied by GateTunnelsClear (FUN_004fe180).
//
// Layout note: retail's curves hold VC6 std::vectors (allocator byte, first, last, end); the
// port holds ours, so the class is not byte-compatible with retail past +0xc8 and nothing may
// address it by raw offset. Offsets below are retail's, for tracing.

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/Graphics/ShapeDB.h" // TextureRef
#include "X86Math/X86Math.h"

#include <vector>

class CClientShipGameobj; // Objects/ClientShipGameobj.h
struct CGameLight;        // GameLight.h
struct CSpaceCamera;      // SpaceCamera.h

// One cubic segment of a curve: value = ((c3 t + c2) t + c1) t + c0 (0x10 bytes).
struct GateTunnelCoeff
{
    float c0; // +0x00
    float c1; // +0x04
    float c2; // +0x08
    float c3; // +0x0c

    // FUN_00501c40 -- the cubic at T, unrounded.
    double Eval(float t) const;
};

// FUN_005018a0 -- the natural-end cubic spline through Y[0..N] (tridiagonal solve for
// the tangents D, then Out[i] = {Y[i], D[i], 3(Y[i+1]-Y[i]) - 2D[i] - D[i+1],
// 2(Y[i]-Y[i+1]) + D[i] + D[i+1]}). Out is emptied and resized to N segments.
void GateTunnelSolveSpline(float const* y, int n, std::vector<GateTunnelCoeff>* out);

// A random spline (0x28 bytes in retail): the control values, their segments and the range new
// control values are drawn from.
struct GateTunnelCurve
{
    // FUN_00501720 + the ctor's `[+0x20] = 0, [+0x24] = 1.0f`.
    GateTunnelCurve();

    // FUN_00501810 -- the curve at T in [0, 1]: T == 1 gives the last control value, anything
    // else the segment floor(Count * T) at the fraction. Unrounded.
    double Sample(float t) const;

    // FUN_005012e0 -- Count control values drawn uniformly from
    // [Minimum, Maximum] (which become the curve's range), the first ZeroHead and the last
    // ZeroTail forced to 0, then the spline.
    void Randomize(int count, float minimum, float maximum, int zeroHead, int zeroTail);

    // FUN_00501470 -- with Shift >= 8 and at least 8 control values: the
    // last Shift values move to the front, the rest are redrawn from the range, the spline is
    // rebuilt, and -((Count - Shift) / (Count - 1)) (integer division) comes back; otherwise 0.
    double Scroll(int shift);

    // FUN_00501750 -- Count control values read from Source with a Stride
    // of floats, then the spline.
    void SetFromSamples(int count, float const* source, int stride);

    // EmitLayer's inlined Brightness sample: the curve at T as FUN_00501810 computes it,
    // except that the fraction is rounded to a float and evaluated through FUN_00501c40.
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
    std::vector<float> m_Samples;              // +0x00 (VC6: first +0x04, last +0x08)
    std::vector<GateTunnelCoeff> m_Coeffs;    // +0x10 (VC6: first +0x14, last +0x18)
    float m_Minimum;                           // +0x20
    float m_Maximum;                           // +0x24
};

// One render layer (0x34 bytes, two at +0xc). Constructor LAB_004ff090 and destructor
// FUN_00426de0 are TextureRef's; the rest is set by the loader's [layer] section.
struct GateTunnelLayer
{
    TextureRef Texture;  // +0x00 texture (a g_EffectShapeDB shape's record)
    Vector Color;        // +0x08 color (defaults 0.5)
    float NearAlpha;      // +0x14 near_alpha (1.0)
    float FarAlpha;       // +0x18 far_alpha (0.0)
    float RadiusFactor;   // +0x1c radius_factor (1.0)
    float UOffset;        // +0x20 u_offset (0.0), scrolled by Du
    float VOffset;        // +0x24 v_offset (0.0), scrolled by Dv
    float Du;             // +0x28 du (0.09)
    float Dv;             // +0x2c dv (0.07)
    float VScale;         // +0x30 v_scale (10.0)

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
    // FUN_004fee30.
    CGateTunnel();
    // slot 0: FUN_004ff070 / FUN_004ff0d0.
    virtual ~CGateTunnel();
    // slots 1..4, reached through SetState.
    virtual void EnterIdleState();
    virtual void EnterJumpOutState();
    virtual void EnterInTunnelState();
    virtual void EnterJumpInState();

    CGateTunnel(CGateTunnel const&) = delete;
    CGateTunnel& operator=(CGateTunnel const&) = delete;

    // FUN_004ff360: State = NewState, then slot 1 + NewState for 0..3. Called by the
    // JumpShipEffect methods.
    void SetState(GateTunnelState newState);
    // FUN_004ff3c0. Caller: FUN_00503cd0.
    void Update(float dt);
    // FUN_004ffab0. Caller: FUN_00504890, the JumpShipEffect's tunnel draw.
    void Draw(CSpaceCamera* camera);
    // FUN_004ffbb0: the path frame at T -- columns (left, up, forward), the point on the path as
    // translation.
    void BuildFrame(Transform* out, float t) const;
    // FUN_004ffe50: one layer's ring strips from T0 to T1.
    void EmitLayer(float t0, float t1, GateTunnelLayer* layer, int layerIndex);
    // FUN_00500a80.
    void RebuildPath(int shift);
    // FUN_00500de0.
    void RebuildColorOffsets(int shift);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    IDString m_ID;                  // +0x004 nickname ("default")
    int m_LayerCount;                // +0x008
    GateTunnelLayer m_Layers[2];    // +0x00c
    unsigned char m_WriteDepthBuffer; // +0x074 write_depth_buffer (1)
    int m_NumSplineControlPoints;    // +0x078 num_spline_control_points (11)
    float m_XRange;                  // +0x07c x_range (0)
    float m_YRange;                  // +0x080 y_range (0)
    float m_ZRange;                  // +0x084 z_range (0)
    float m_MinRadius;               // +0x088 min_radius (50)
    float m_MaxRadius;               // +0x08c max_radius (50)
    float m_FarRadiusFactor;         // +0x090 far_radius_factor (1.0)
    float m_MinSpeed;                // +0x094 min_speed (3e-5)
    float m_MaxSpeed;                // +0x098 max_speed (0.06)
    float m_TimeToMaxSpeed;          // +0x09c time_to_max_speed (8)
    float m_NumTSteps;               // +0x0a0 num_t_steps (200); Draw negates it around a layer
    float m_NumSSteps;               // +0x0a4 num_s_steps (12)
    float m_MinRotation;             // +0x0a8 min_rotation (-pi)
    float m_MaxRotation;             // +0x0ac max_rotation (pi)
    Vector m_MinRGB;                // +0x0b0 min_rgb (0)
    Vector m_MaxRGB;                // +0x0bc max_rgb (0)
    GateTunnelCurve m_PathX;        // +0x0c8
    GateTunnelCurve m_PathY;        // +0x0f0
    GateTunnelCurve m_PathZ;        // +0x118
    GateTunnelCurve m_Radius;       // +0x140 [min_radius, max_radius]
    GateTunnelCurve m_Rotation;     // +0x168 [min_rotation, max_rotation]; no reader traced
    GateTunnelCurve m_Brightness;   // +0x190 [0.5, 1.0], scales the layer colour
    GateTunnelCurve m_ColorOffsetR; // +0x1b8 [min_rgb.x, max_rgb.x]
    GateTunnelCurve m_ColorOffsetG; // +0x1e0 [min_rgb.y, max_rgb.y]
    GateTunnelCurve m_ColorOffsetB; // +0x208 [min_rgb.z, max_rgb.z]; retail EmitLayer reads R for B
    Transform m_Frame;               // +0x230 the path's world frame (FUN_00503440 sets it)
    CClientShipGameobj* m_Ship;      // +0x260 FUN_004ff3b0
    float m_SpeedClock;              // +0x264
    // The original has a dword here (+0x268) that nothing writes or reads.
    int m_SegmentIndex;              // +0x26c
    float m_Phase;                   // +0x270 the path position (0..1) the ship is at
    Vector m_ShipPosition;           // +0x274
    Matrix m_ShipOrientation;        // +0x280
    GateTunnelState m_State;         // +0x2a4
    CGameLight* m_Light;             // +0x2a8
    Vector m_LightDirection;         // +0x2ac

public:
    // FUN_004ff3b0 -- +0x260 = Ship. Caller: FUN_00503440.
    void SetShip(CClientShipGameobj* ship);

    // FUN_004fe1c0 (the resolved path) -- [gate_tunnel] / [layer] sections into g_GateTunnels.
    // Caller: the space init.
    static void LoadINI(char const* path);

    IDString const& GetID() const { return m_ID; }
    void SetFrame(Transform const& frame) { m_Frame = frame; }
    CGameLight* GetLight() const { return m_Light; }
};

// DAT_00674f98 (allocator byte; first DAT_00674f9c, last DAT_00674fa0, end DAT_00674fa4) -- the
// loaded tunnels, a VC6 vector of pointers built by the static initializer LAB_004fe0c0
// (FUN_0059ec40). Its atexit destructor (LAB_004fe0e0 -> FUN_004fe0f0) owns the elements: every
// non-null tunnel still listed is deleted through slot 0 before the storage is freed.
struct GateTunnelList : std::vector<CGateTunnel*>
{
    GateTunnelList() = default;
    GateTunnelList(GateTunnelList const&) = delete;
    GateTunnelList& operator=(GateTunnelList const&) = delete;
    // FUN_004fe0f0.
    ~GateTunnelList();
};
extern GateTunnelList g_GateTunnels;

// FUN_004fedd0 -- the tunnel whose +4 id equals *Id, else an FDUMP warning and null. Caller:
// FUN_00503440.
CGateTunnel* GateTunnelFind(IDString const* id);

// FUN_004fe180 -- every tunnel deleted, the list emptied. Caller: the space teardown.
void GateTunnelsClear();

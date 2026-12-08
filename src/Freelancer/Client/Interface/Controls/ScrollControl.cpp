// ScrollControl: layout, mouse handling and drawing of the NeuroNet mesh scroll bar. Declared
// in ScrollControl.h.
//
// Retail: freelancer.exe, class ScrollControl.

#include "ScrollControl.h"
#include "Port/BitCast.h"

#include "Core/GameOptions.h"      // GetGameOption (FUN_005792b0)
#include "Core/FrameTimer.h"        // GetClientElapsedTime (FUN_0042d660)
#include "Space/HUD/HUD.h"  // HUDVec3ScaleByInverse (FUN_004c8b10)
#include "Space/HUD/HUDTarget.h"        // HUDTransformPoint (FUN_004e7090)
#include "Common/Mouse.h"     // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "UIPulse.h"       // g_NNPaletteCyan
#include "Space/Cameras/SpaceCamera.h"      // AsCamera, CSpaceCamera
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h" // CClientMeshHolder::CClientMeshHolder::SubmitWin3DEngineInstance, Win3DRayHitsAABBHalfExtents
#include "Common/Graphics/OpenGL.h"   // Win3DDisable (FUN_00421ed0)
#include "Interface/WinFactory.h"

#include "Common/Csys.h"       // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// DAT_0067c488 (static init LAB_0057fd20, atexit LAB_0057fd40).
CWinfactory<CScrollControl> g_ScrollControlFactory("ScrollControl");

unsigned char g_ScrollControlDragging = 0; // DAT_0067c4c4

// Helpers local to this file.
namespace
{
    // DAT_0067c4c0 -- this TU's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_ScrollControlMath = nullptr;

    CI3DMathEngine* ScrollControlMath()
    {
        if (g_ScrollControlMath == nullptr)
            g_ScrollControlMath = Acquire3DMathEngine();
        return g_ScrollControlMath;
    }

    // The instance-bound test plus SetInstanceMatrix / UpdateInstance pair every slot inlines.
    void PushInstanceMatrix(CClientMeshHolder* holder, Transform* xform)
    {
        if (!holder->HasInstance())
            return;
        DALib::g_Engine->SetInstanceMatrix(holder->GetEngineInstance(), xform);
        DALib::g_Engine->UpdateInstance(holder->GetEngineInstance(), 0, nullptr);
    }

    // The same with SetInstancePosition (the "<part>_offset" keys).
    void PushInstancePosition(CClientMeshHolder* holder, Vector* position)
    {
        if (!holder->HasInstance())
            return;
        DALib::g_Engine->SetInstancePosition(holder->GetEngineInstance(), position);
        DALib::g_Engine->UpdateInstance(holder->GetEngineInstance(), 0, nullptr);
    }

    // The "<part>_mesh" sequence.
    void LoadPartMesh(CScrollControl* control, CClientMeshHolder* holder, char const* path,
                      Transform* xform)
    {
        holder->ReleaseWithAnim();
        if (path[0] != '\0')
            holder->LoadFromPath(path, 0, false);
        PushInstanceMatrix(holder, xform);
        control->RefreshAttachment();
    }

    // The "<part>_hp" sequence with a non-null Parent.
    void AskHardpoint(CWin3D* parent, char const* name, Transform* xform)
    {
        CWinControl* const owner = parent->AsWinControl();
        if (owner == nullptr)
            return;
        owner->GetHardpointTransform(name, xform);
    }

    // The three floats of a vector key, read in retail's order (index 1, 0, 2).
    void ReadVector(INIReader* reader, Vector* out)
    {
        float const y = reader->GetValueFloat(1);
        float const x = reader->GetValueFloat(0);
        float const z = reader->GetValueFloat(2);
        *out = {x, y, z};
    }

    // A flag key: get_value_float(0) != 0.0.
    unsigned char ReadFlag(INIReader* reader)
    {
        return ((double)reader->GetValueFloat(0) != 0.0) ? 1 : 0;
    }

    // FUN_00507e70 (cdecl) -- the bit-trick reciprocal square root with one Newton step; retail
    // leaves the result unrounded on the x87 stack, the port returns double.
    double FastInvSqrt(float x)
    {
        int bits = BitCast<int>(x);
        bits = 0x5f3759df - (bits >> 1);
        float y = BitCast<float>(bits);
        return (1.5 - (double)y * y * x * 0.5) * y;
    }

    // The same step inlined with the squared length kept double (rounded to float for the bits
    // only), times the length, stored as float.
    float FastLengthExtended(double len2)
    {
        float const len2Float = static_cast<float>(len2);
        int bits = BitCast<int>(len2Float);
        bits = 0x5f3759df - (bits >> 1);
        float y = BitCast<float>(bits);
        return static_cast<float>((1.5 - static_cast<double>(y) * y * len2 * 0.5) * y * len2);
    }

    // The FastInvSqrt form: the squared length rounded to float first.
    float FastLengthStored(double len2)
    {
        float const len2Float = static_cast<float>(len2);
        return static_cast<float>(FastInvSqrt(len2Float) * len2Float);
    }

    // z * z + y * y + x * x in that order (every call site here sums from z).
    double SquaredLengthZyx(Vector const& v)
    {
        return (static_cast<double>(v.z) * v.z + static_cast<double>(v.y) * v.y) +
               static_cast<double>(v.x) * v.x;
    }

    // FUN_00423b60 (cdecl).
    Vector Subtract(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // FUN_00423b30 (cdecl).
    Vector Add(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }

    // Through the Win3D camera (DAT_0067dbf8); only the low byte of the result is tested.
    bool ProjectToScreen(Vector const& world, Vector* outScreen)
    {
        ICamera* const camera = AsCamera(Win3DGetCamera());
        return (unsigned char)(
                   camera->Project(&outScreen->x, &outScreen->y, &outScreen->z,
                                   &world)) != 0;
    }

    // FUN_005a1130 (thiscall on the half extents, RET 8).
    bool RayHits(Vector const& halfExtents, Transform const& xform, Vector const* ray)
    {
        return Win3DRayHitsAABBHalfExtents(&halfExtents, &xform, ray);
    }

    // One tinted part draw, inlined in every Draw block (the colour conversion is
    // FUN_004a1af0's arithmetic).
    void DrawPartMesh(CClientMeshHolder* holder, unsigned long const* rgba)
    {
        holder->SetColor(reinterpret_cast<unsigned char const*>(rgba));
        holder->SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
        Win3DDisable(WIN3D_DEPTH_TEST);
    }

    int CursorPixelX()
    {
        int x = 0;
        int y = 0;
        GetClientSoftwareCursor(&x, &y, nullptr);
        return x;
    }

    int CursorPixelY()
    {
        int x = 0;
        int y = 0;
        GetClientSoftwareCursor(&x, &y, nullptr);
        return y;
    }
} // namespace

CScrollControl::CScrollControl()
{
    // FUN_0057fd50. Retail sets the working transforms to identity a second time; same values,
    // not repeated here.
    m_Back.Holder.Construct();
    TransformSetIdentity(m_Back.Xform);
    TransformSetIdentity(m_Back.HP);
    m_Next.Holder.Construct();
    TransformSetIdentity(m_Next.Xform);
    TransformSetIdentity(m_Next.HP);
    m_Prev.Holder.Construct();
    TransformSetIdentity(m_Prev.Xform);
    TransformSetIdentity(m_Prev.HP);
    m_ThumbHolder.Construct();
    TransformSetIdentity(m_ThumbStart);
    TransformSetIdentity(m_ThumbEnd);
    TransformSetIdentity(m_ThumbXform);
    TransformSetIdentity(m_ThumbHP0);
    TransformSetIdentity(m_ThumbHP1);

    m_Back.Offset = {0.0f, 0.0f, 0.0f};
    m_Back.MouseSize = {0.0f, 0.0f, 0.0f};
    m_Next.Offset = {0.0f, 0.0f, 0.0f};
    m_Next.MouseSize = {0.0f, 0.0f, 0.0f};
    m_Prev.Offset = {0.0f, 0.0f, 0.0f};
    m_Prev.MouseSize = {0.0f, 0.0f, 0.0f};
    m_ThumbOffset0 = {0.0f, 0.0f, 0.0f};
    m_ThumbOffset1 = {0.0f, 0.0f, 0.0f};
    m_ThumbMouse = {0.0f, 0.0f, 0.0f};

    m_Back.NoMeshRender = 0;
    m_Next.NoMeshRender = 0;
    m_Prev.NoMeshRender = 0;
    m_ThumbNoMeshRender = 0;

    // m_RepeatTime (+0x670) and m_PageTowardMin (+0x67b) are not written.
    m_PageSize = 1;
    m_Step = 1;
    m_MinRange = 0;
    m_MaxRange = 0;
    m_Value = 0;
    m_SliderBehavior = 0;
    m_NoZEnable = 0;
    m_ThumbValid = 0;
    m_Dragging = 0;
    m_Paging = 0;
    m_NextPressed = 0;
    m_PrevPressed = 0;
    m_ThumbHover = 0;
    m_NextHover = 0;
    m_PrevHover = 0;
}

CScrollControl::~CScrollControl()
{
    // FUN_00580190. Back, prev, next, thumb, in that order.
    m_Back.Holder.ReleaseWithAnim();
    m_Prev.Holder.ReleaseWithAnim();
    m_Next.Holder.ReleaseWithAnim();
    m_ThumbHolder.ReleaseWithAnim();

    // A held thumb, back plate or button drops the capture.
    if (m_Dragging != 0 || m_Paging != 0 || m_NextPressed != 0 || m_PrevPressed != 0)
    {
        CWin3D::RemoveCapture(this);
        g_ScrollControlDragging = 0;
    }
}

void CScrollControl::UpdateThumb()
{
    // FUN_00580290.
    int const minimum = m_MinRange;
    int const maximum = m_MaxRange;
    if (minimum >= maximum || minimum > m_Value || maximum < m_Value)
    {
        m_ThumbValid = 0;
        return;
    }

    // Kept double.
    double const t = (double)(m_Value - minimum) / (double)(maximum - minimum);
    m_ThumbValid = 1;
    m_ThumbXform = m_ThumbStart;

    // dz is rounded to float before its product, dx * t is rounded to float, dy * t stays double.
    double const dx = (double)m_ThumbEnd.translation.x - m_ThumbStart.translation.x;
    double const dy = (double)m_ThumbEnd.translation.y - m_ThumbStart.translation.y;
    float const dz = (float)((double)m_ThumbEnd.translation.z -
                                        m_ThumbStart.translation.z);
    float const dxt = (float)(dx * t);
    float const dzt = (float)((double)dz * t);
    m_ThumbXform.translation.x = (float)((double)dxt +
                                                  m_ThumbStart.translation.x);
    m_ThumbXform.translation.y = (float)(dy * t + m_ThumbStart.translation.y);
    m_ThumbXform.translation.z = (float)((double)dzt +
                                                  m_ThumbStart.translation.z);

    PushInstanceMatrix(&m_ThumbHolder, &m_ThumbXform);
}

void CScrollControl::UpdateLayout()
{
    // FUN_005803d0. With a WinControl parent the working transforms are rebuilt: each is its
    // hardpoint transform moved by (offset + position) + WinControl::Offset. The thumb's start
    // and end add in a different order, as retail.
    if (m_Parent != nullptr && m_Parent->AsWinControl() != nullptr)
    {
        Vector const position = {CWin3D::m_Placement.translation.x, CWin3D::m_Placement.translation.y, CWin3D::m_Placement.translation.z};
        Vector const controlOffset = {m_Offset.x, m_Offset.y, m_Offset.z};

        m_Back.Xform = m_Back.HP;
        Vector moved = Add(Add(m_Back.Offset, position), controlOffset);
        m_Back.Xform.translation.x += moved.x;
        m_Back.Xform.translation.y += moved.y;
        m_Back.Xform.translation.z += moved.z;

        m_Next.Xform = m_Next.HP;
        moved = Add(Add(m_Next.Offset, position), controlOffset);
        m_Next.Xform.translation.x += moved.x;
        m_Next.Xform.translation.y += moved.y;
        m_Next.Xform.translation.z += moved.z;

        // Retail's second sum for prev goes through FUN_00422b80.
        m_Prev.Xform = m_Prev.HP;
        moved = Add(Add(m_Prev.Offset, position), controlOffset);
        m_Prev.Xform.translation.x += moved.x;
        m_Prev.Xform.translation.y += moved.y;
        m_Prev.Xform.translation.z += moved.z;

        m_ThumbStart = m_ThumbHP0;
        moved = Add(Add(position, m_ThumbOffset0), controlOffset);
        m_ThumbStart.translation.x += moved.x;
        m_ThumbStart.translation.y += moved.y;
        m_ThumbStart.translation.z += moved.z;

        m_ThumbEnd = m_ThumbHP1;
        moved = Add(Add(m_ThumbOffset1, position), controlOffset);
        m_ThumbEnd.translation.x += moved.x;
        m_ThumbEnd.translation.y += moved.y;
        m_ThumbEnd.translation.z += moved.z;
    }

    PushInstanceMatrix(&m_Back.Holder, &m_Back.Xform);
    PushInstanceMatrix(&m_Next.Holder, &m_Next.Xform);
    PushInstanceMatrix(&m_Prev.Holder, &m_Prev.Xform);
    UpdateThumb();
}

void CScrollControl::ChoosePageDirection(unsigned screenX, unsigned screenY)
{
    // FUN_00580750 (RET 8). At either end of the range the answer is fixed first.
    if (m_Value == m_MinRange)
        m_PageTowardMin = 0;
    else if (m_Value == m_MaxRange)
        m_PageTowardMin = 1;

    // The pixel converts as unsigned.
    Vector const mouse = {static_cast<float>(screenX), static_cast<float>(screenY), 0.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};

    int const toMax = abs(m_MaxRange - m_Value);
    int const toMin = abs(m_MinRange - m_Value);
    if (toMax < toMin)
    {
        // Nearer the top. Is the cursor, seen from the thumb's start, at least as far along the
        // start->Thumb line as the thumb itself?
        Vector current;
        Vector start;
        HUDTransformPoint(&m_ThumbXform, &current, &zero);
        HUDTransformPoint(&m_ThumbStart, &start, &zero);
        Vector currentScreen;
        Vector startScreen;
        if (!ProjectToScreen(current, &currentScreen) || !ProjectToScreen(start, &startScreen))
        {
            m_PageTowardMin = 1;
            return;
        }
        Vector const track = Subtract(currentScreen, startScreen);
        float const trackLength = FastLengthExtended(SquaredLengthZyx(track));
        Vector const toMouse = Subtract(mouse, startScreen);
        float const mouseLength = FastLengthExtended(SquaredLengthZyx(toMouse));
        if (trackLength == 0.0f || mouseLength == 0.0f)
        {
            m_PageTowardMin = 1;
            return;
        }
        Vector trackDir;
        Vector mouseDir;
        HUDVec3ScaleByInverse(&trackDir, &track, trackLength);
        HUDVec3ScaleByInverse(&mouseDir, &toMouse, mouseLength);
        double const dot = (static_cast<double>(mouseDir.z) * trackDir.z +
                            static_cast<double>(mouseDir.y) * trackDir.y) +
                           static_cast<double>(mouseDir.x) * trackDir.x;
        // Unordered gives 0.
        m_PageTowardMin = (dot * mouseLength < trackLength) ? 1 : 0;
        return;
    }

    // Nearer the bottom (or halfway): the same test from the thumb's end, through this TU's math
    // engine.
    Vector current;
    Vector end;
    ScrollControlMath()->TransformXform(current, m_ThumbXform, zero);
    ScrollControlMath()->TransformXform(end, m_ThumbEnd, zero);
    Vector currentScreen;
    Vector endScreen;
    if (!ProjectToScreen(current, &currentScreen) || !ProjectToScreen(end, &endScreen))
    {
        m_PageTowardMin = 1;
        return;
    }
    Vector const track = Subtract(currentScreen, endScreen);
    float const trackLength = FastLengthExtended(SquaredLengthZyx(track));
    // z is the negated end z (the cursor's z is 0).
    Vector toMouse;
    toMouse.x = mouse.x - endScreen.x;
    toMouse.y = mouse.y - endScreen.y;
    toMouse.z = -endScreen.z;
    float const mouseLength = FastLengthExtended(SquaredLengthZyx(toMouse));
    if (trackLength == 0.0f || mouseLength == 0.0f)
    {
        m_PageTowardMin = 1;
        return;
    }
    Vector trackDir;
    HUDVec3ScaleByInverse(&trackDir, &track, trackLength);
    // The reciprocal stays double, the products are rounded to float.
    double const invMouse = 1.0 / static_cast<double>(mouseLength);
    float const mouseDir[3] = {static_cast<float>(toMouse.x * invMouse),
                               static_cast<float>(toMouse.y * invMouse),
                               static_cast<float>(toMouse.z * invMouse)};
    double const dot = (static_cast<double>(trackDir.x) * mouseDir[0] +
                        static_cast<double>(mouseDir[1]) * trackDir.y) +
                       static_cast<double>(mouseDir[2]) * trackDir.z;
    // Unordered gives 1.
    m_PageTowardMin = (dot * mouseLength < trackLength) ? 0 : 1;
}

void CScrollControl::PageStep()
{
    // FUN_00580d00. The cursor is read straight from DAT_00616840 / DAT_00616844, as signed.
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector const mouse = {static_cast<float>(CursorPixelX()), static_cast<float>(CursorPixelY()),
                           0.0f};

    if (m_PageTowardMin != 0)
    {
        // Towards the start while the cursor lies short of the thumb.
        Vector current;
        Vector start;
        HUDTransformPoint(&m_ThumbXform, &current, &zero);
        HUDTransformPoint(&m_ThumbStart, &start, &zero);
        Vector currentScreen;
        Vector startScreen;
        if (!ProjectToScreen(current, &currentScreen))
            return;
        if (!ProjectToScreen(start, &startScreen))
            return;
        Vector const track = Subtract(currentScreen, startScreen);
        float const trackLength = FastLengthStored(SquaredLengthZyx(track));
        Vector const toMouse = Subtract(mouse, startScreen);
        float const mouseLength = FastLengthStored(SquaredLengthZyx(toMouse));
        if (trackLength == 0.0f || mouseLength == 0.0f)
            return;
        Vector trackDir;
        Vector mouseDir;
        HUDVec3ScaleByInverse(&trackDir, &track, trackLength);
        HUDVec3ScaleByInverse(&mouseDir, &toMouse, mouseLength);
        double const dot = (static_cast<double>(trackDir.x) * mouseDir.x +
                            static_cast<double>(trackDir.y) * mouseDir.y) +
                           static_cast<double>(trackDir.z) * mouseDir.z;
        // Only strictly below goes on.
        if (!(dot * mouseLength < trackLength))
            return;
        m_Value -= m_PageSize;
        if (m_Value < m_MinRange)
            m_Value = m_MinRange;
    }
    else
    {
        // Towards the end.
        Vector current;
        Vector end;
        HUDTransformPoint(&m_ThumbXform, &current, &zero);
        HUDTransformPoint(&m_ThumbEnd, &end, &zero);
        Vector currentScreen;
        Vector endScreen;
        if (!ProjectToScreen(current, &currentScreen))
            return;
        if (!ProjectToScreen(end, &endScreen))
            return;
        Vector const track = Subtract(currentScreen, endScreen);
        float const trackLength = FastLengthStored(SquaredLengthZyx(track));
        Vector const toMouse = Subtract(mouse, endScreen);
        float const mouseLength = FastLengthExtended(SquaredLengthZyx(toMouse));
        if (trackLength == 0.0f || mouseLength == 0.0f)
            return;
        Vector trackDir;
        Vector mouseDir;
        HUDVec3ScaleByInverse(&trackDir, &track, trackLength);
        HUDVec3ScaleByInverse(&mouseDir, &toMouse, mouseLength);
        double const dot = (static_cast<double>(trackDir.x) * mouseDir.x +
                            static_cast<double>(trackDir.y) * mouseDir.y) +
                           static_cast<double>(trackDir.z) * mouseDir.z;
        if (!(dot * mouseLength < trackLength))
            return;
        m_Value += m_PageSize;
        if (m_Value > m_MaxRange)
            m_Value = m_MaxRange;
    }

    UpdateThumb();
    NotifyValue();
}

void CScrollControl::DragThumb(unsigned screenX, unsigned screenY)
{
    // FUN_005811b0 (RET 8). The cursor projected on the start->end track of the thumb, as a
    // fraction of the range.
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector start;
    Vector end;
    ScrollControlMath()->TransformXform(start, m_ThumbStart, zero);
    ScrollControlMath()->TransformXform(end, m_ThumbEnd, zero);
    Vector startScreen;
    Vector endScreen;
    if (!ProjectToScreen(start, &startScreen))
        return;
    if (!ProjectToScreen(end, &endScreen))
        return;

    Vector const mouse = {(float)screenX, (float)screenY, 0.0f};
    Vector const track = Subtract(endScreen, startScreen);
    float const trackLength = FastLengthExtended(SquaredLengthZyx(track));
    Vector const toMouse = Subtract(mouse, startScreen);
    float const mouseLength = FastLengthExtended(SquaredLengthZyx(toMouse));
    if (trackLength == 0.0f || mouseLength == 0.0f)
        return;

    // Both directions through a double reciprocal; the track's reciprocal is also rounded to
    // float and that float is used again below.
    double const invTrack = 1.0 / (double)trackLength;
    float const invTrackFloat = (float)invTrack;
    float const trackDir[3] = {(float)(track.x * invTrack),
                               (float)(track.y * invTrack),
                               (float)(track.z * invTrack)};
    double const invMouse = 1.0 / (double)mouseLength;
    float const mouseDir[3] = {(float)(toMouse.x * invMouse),
                               (float)(toMouse.y * invMouse),
                               (float)(toMouse.z * invMouse)};
    double const dot = ((double)trackDir[0] * mouseDir[0] +
                        (double)trackDir[1] * mouseDir[1]) +
                       (double)trackDir[2] * mouseDir[2];

    int const minimum = m_MinRange;
    int const range = m_MaxRange - minimum;
    double const scaled = dot * mouseLength * invTrackFloat * range + 0.5;
    m_Value = (int)floor(scaled) + minimum;
    if (m_Value > m_MaxRange)
        m_Value = m_MaxRange;
    if (m_Value < minimum)
        m_Value = minimum;

    UpdateThumb();
    NotifyValue(); // inlined in retail
}

void CScrollControl::NotifyValue()
{
    // FUN_00581560.
    if (m_Parent == nullptr)
        return;
    CWinControl* const owner = m_Parent->AsWinControl();
    if (owner == nullptr)
        return;
    int const current = m_Value;
    owner->SetProperty(WIN_NOTIFY_SCROLL_VALUE, reinterpret_cast<uintptr_t>(AsWinControl()),
                       (uintptr_t)current);
}

bool CScrollControl::Create(CWin3D* newParent, void* data)
{
    // LAB_005815a0 (RET 8): Win3D::Create's body inlined, then the [ScrollControl] keys from the
    // INI_Reader in Data.
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    INIReader* const reader = static_cast<INIReader*>(data);
    if (reader != nullptr)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("back_mesh"))
            {
                LoadPartMesh(this, &m_Back.Holder, reader->GetValueString(), &m_Back.Xform);
            }
            else if (reader->IsValue("back_offset"))
            {
                ReadVector(reader, &m_Back.Offset);
                UpdateLayout();
                PushInstancePosition(&m_Back.Holder, &m_Back.Xform.translation);
            }
            else if (reader->IsValue("back_hp"))
            {
                // The hardpoint is asked of the Create argument, not of the linked parent.
                TransformSetIdentity(m_Back.HP);
                if (newParent != nullptr)
                    AskHardpoint(newParent, reader->GetValueString(), &m_Back.HP);
            }
            else if (reader->IsValue("back_mouse"))
            {
                ReadVector(reader, &m_Back.MouseSize);
            }
            else if (reader->IsValue("back_no_mesh_render"))
            {
                m_Back.NoMeshRender = ReadFlag(reader);
            }
            else if (reader->IsValue("nextb_mesh"))
            {
                LoadPartMesh(this, &m_Next.Holder, reader->GetValueString(), &m_Next.Xform);
            }
            else if (reader->IsValue("nextb_offset"))
            {
                ReadVector(reader, &m_Next.Offset);
                UpdateLayout();
                PushInstancePosition(&m_Next.Holder, &m_Next.Xform.translation);
            }
            else if (reader->IsValue("nextb_hp"))
            {
                TransformSetIdentity(m_Next.HP);
                if (newParent != nullptr)
                    AskHardpoint(newParent, reader->GetValueString(), &m_Next.HP);
            }
            else if (reader->IsValue("nextb_mouse"))
            {
                ReadVector(reader, &m_Next.MouseSize);
            }
            else if (reader->IsValue("nextb_no_mesh_render"))
            {
                m_Next.NoMeshRender = ReadFlag(reader);
            }
            else if (reader->IsValue("prevb_mesh"))
            {
                LoadPartMesh(this, &m_Prev.Holder, reader->GetValueString(), &m_Prev.Xform);
            }
            else if (reader->IsValue("prevb_offset"))
            {
                ReadVector(reader, &m_Prev.Offset);
                UpdateLayout();
                PushInstancePosition(&m_Prev.Holder, &m_Prev.Xform.translation);
            }
            else if (reader->IsValue("prevb_hp"))
            {
                TransformSetIdentity(m_Prev.HP);
                if (newParent != nullptr)
                    AskHardpoint(newParent, reader->GetValueString(), &m_Prev.HP);
            }
            else if (reader->IsValue("prevb_mouse"))
            {
                ReadVector(reader, &m_Prev.MouseSize);
            }
            else if (reader->IsValue("prevb_no_mesh_render"))
            {
                m_Prev.NoMeshRender = ReadFlag(reader);
            }
            else if (reader->IsValue("thumb_mesh"))
            {
                LoadPartMesh(this, &m_ThumbHolder, reader->GetValueString(), &m_ThumbXform);
            }
            else if (reader->IsValue("thumb_offset0"))
            {
                ReadVector(reader, &m_ThumbOffset0);
                UpdateLayout();
                PushInstancePosition(&m_ThumbHolder, &m_ThumbXform.translation);
            }
            else if (reader->IsValue("thumb_offset1"))
            {
                ReadVector(reader, &m_ThumbOffset1);
                UpdateLayout();
                PushInstancePosition(&m_ThumbHolder, &m_ThumbXform.translation);
            }
            else if (reader->IsValue("thumb_hp0"))
            {
                TransformSetIdentity(m_ThumbHP0);
                if (newParent != nullptr)
                    AskHardpoint(newParent, reader->GetValueString(), &m_ThumbHP0);
            }
            else if (reader->IsValue("thumb_hp1"))
            {
                TransformSetIdentity(m_ThumbHP1);
                if (newParent != nullptr)
                    AskHardpoint(newParent, reader->GetValueString(), &m_ThumbHP1);
            }
            else if (reader->IsValue("thumb_mouse"))
            {
                ReadVector(reader, &m_ThumbMouse);
            }
            else if (reader->IsValue("thumb_no_mesh_render"))
            {
                m_ThumbNoMeshRender = ReadFlag(reader);
            }
            else if (reader->IsValue("min_range"))
            {
                m_MinRange = (int)reader->GetValueFloat(0); // ftol
            }
            else if (reader->IsValue("max_range"))
            {
                m_MaxRange = (int)reader->GetValueFloat(0);
            }
            else if (reader->IsValue("page_size"))
            {
                m_PageSize = (int)reader->GetValueFloat(0);
            }
            else if (reader->IsValue("slider_behavior"))
            {
                m_SliderBehavior = ReadFlag(reader);
            }
            else if (reader->IsValue("no_z_enable"))
            {
                m_NoZEnable = ReadFlag(reader);
            }
        }
    }

    // The linked parent re-applies its own position.
    CWin3D* const linkedParent = m_Parent;
    if (linkedParent != nullptr)
        linkedParent->SetPosition(&linkedParent->GetPosition());
    return true;
}

void CScrollControl::Init(char const* backMesh, Vector const* backOffset, char const* backHP,
                         Vector const* backMouse, bool backNoMeshRender, char const* nextMesh,
                         Vector const* nextOffset, char const* nextHP, Vector const* nextMouse,
                         bool nextNoMeshRender, char const* prevMesh, Vector const* prevOffset,
                         char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
                         char const* thumbMesh, Vector const* newThumbOffset0,
                         Vector const* newThumbOffset1, char const* newThumbHP0,
                         char const* newThumbHP1, Vector const* newThumbMouse,
                         bool newThumbNoMeshRender, int newMinRange, int newMaxRange,
                         int newPageSize, bool newSliderBehavior, bool newNoZEnable)
{
    // FUN_00582120 (RET 0x6c). Hardpoints here are asked of the linked parent (+4).
    if (backMesh != nullptr)
        LoadPartMesh(this, &m_Back.Holder, backMesh, &m_Back.Xform);
    m_Back.Offset = {backOffset->x, backOffset->y, backOffset->z};
    UpdateLayout();
    PushInstancePosition(&m_Back.Holder, &m_Back.Xform.translation);
    if (backHP != nullptr)
    {
        TransformSetIdentity(m_Back.HP);
        if (m_Parent != nullptr)
            AskHardpoint(m_Parent, backHP, &m_Back.HP);
    }
    m_Back.MouseSize = {backMouse->x, backMouse->y, backMouse->z};
    m_Back.NoMeshRender = backNoMeshRender ? 1 : 0;

    if (nextMesh != nullptr)
        LoadPartMesh(this, &m_Next.Holder, nextMesh, &m_Next.Xform);
    m_Next.Offset = {nextOffset->x, nextOffset->y, nextOffset->z};
    UpdateLayout();
    PushInstancePosition(&m_Next.Holder, &m_Next.Xform.translation);
    if (nextHP != nullptr)
    {
        TransformSetIdentity(m_Next.HP);
        if (m_Parent != nullptr)
            AskHardpoint(m_Parent, nextHP, &m_Next.HP);
    }
    m_Next.MouseSize = {nextMouse->x, nextMouse->y, nextMouse->z};
    m_Next.NoMeshRender = nextNoMeshRender ? 1 : 0;

    // Prev: all of it only with a mesh name.
    if (prevMesh != nullptr)
    {
        LoadPartMesh(this, &m_Prev.Holder, prevMesh, &m_Prev.Xform);
        m_Prev.Offset = {prevOffset->x, prevOffset->y, prevOffset->z};
        UpdateLayout();
        PushInstancePosition(&m_Prev.Holder, &m_Prev.Xform.translation);
        if (prevHP != nullptr)
        {
            TransformSetIdentity(m_Prev.HP);
            if (m_Parent != nullptr)
                AskHardpoint(m_Parent, prevHP, &m_Prev.HP);
        }
        m_Prev.MouseSize = {prevMouse->x, prevMouse->y, prevMouse->z};
        m_Prev.NoMeshRender = prevNoMeshRender ? 1 : 0;
    }

    if (thumbMesh != nullptr)
        LoadPartMesh(this, &m_ThumbHolder, thumbMesh, &m_ThumbXform);
    m_ThumbOffset0 = {newThumbOffset0->x, newThumbOffset0->y, newThumbOffset0->z};
    UpdateLayout();
    PushInstancePosition(&m_ThumbHolder, &m_ThumbXform.translation);
    m_ThumbOffset1 = {newThumbOffset1->x, newThumbOffset1->y, newThumbOffset1->z};
    UpdateLayout();
    PushInstancePosition(&m_ThumbHolder, &m_ThumbXform.translation);
    if (newThumbHP0 != nullptr)
    {
        TransformSetIdentity(m_ThumbHP0);
        if (m_Parent != nullptr)
            AskHardpoint(m_Parent, newThumbHP0, &m_ThumbHP0);
    }
    if (newThumbHP1 != nullptr)
    {
        TransformSetIdentity(m_ThumbHP1);
        if (m_Parent != nullptr)
            AskHardpoint(m_Parent, newThumbHP1, &m_ThumbHP1);
    }

    m_ThumbMouse ={newThumbMouse->x, newThumbMouse->y, newThumbMouse->z};
    m_ThumbNoMeshRender = newThumbNoMeshRender ? 1 : 0;
    m_MinRange = newMinRange;
    m_MaxRange = newMaxRange;
    m_PageSize = newPageSize;
    m_SliderBehavior = newSliderBehavior ? 1 : 0;
    m_NoZEnable = newNoZEnable ? 1 : 0;
}

bool CScrollControl::HitTest(Vector const* ray)
{
    // LAB_00583130: any button, or a valid thumb.
    if (RayHits(m_Back.MouseSize, m_Back.Xform, ray))
        return true;
    if (RayHits(m_Next.MouseSize, m_Next.Xform, ray))
        return true;
    if (RayHits(m_Prev.MouseSize, m_Prev.Xform, ray))
        return true;
    if (m_ThumbValid != 0 && RayHits(m_ThumbMouse, m_ThumbXform, ray))
        return true;
    return false;
}

void CScrollControl::SetPosition(Vector const* newPosition)
{
    // LAB_00582aa0.
    CWinControl::SetPosition(newPosition);
    UpdateLayout();
}

void CScrollControl::SetOrientation(Matrix const* newOrientation)
{
    // FUN_00582ac0: straight into Win3D's orientation (not WinControl's SetOrientation).
    m_Placement.rotation = *newOrientation;
    UpdateLayout();
}

void CScrollControl::Update()
{
    // FUN_00582ae0: the children first.
    CWinControl::Update();

    if (m_ThumbValid == 0)
    {
        CWin3D::RemoveCapture(this);
        g_ScrollControlDragging = 0;
        m_Dragging = 0;
        m_Paging = 0;
        m_NextPressed = 0;
        m_PrevPressed = 0;
        return;
    }

    if (m_Dragging != 0)
    {
        DragThumb((unsigned)CursorPixelX(), (unsigned)CursorPixelY());
        return;
    }

    // Auto-repeat every 0.3 s (DAT_005c9858); only strictly later goes on.
    if (m_Paging != 0)
    {
        if (GetClientElapsedTime() - (double)m_RepeatTime > 0.3)
        {
            PageStep();
            m_RepeatTime = (float)GetClientElapsedTime();
        }
        return;
    }

    if (m_NextPressed != 0)
    {
        if (!(GetClientElapsedTime() - (double)m_RepeatTime > 0.3))
            return;
        if (m_Value < m_MaxRange)
        {
            m_Value += m_Step;
            if (m_Value > m_MaxRange)
                m_Value = m_MaxRange;
            UpdateThumb();
            NotifyValue(); // inlined in retail
        }
        m_RepeatTime = (float)GetClientElapsedTime();
        return;
    }

    if (m_PrevPressed == 0)
        return;

    if (!(GetClientElapsedTime() - (double)m_RepeatTime > 0.3))
        return;
    if (m_Value > m_MinRange)
    {
        m_Value -= m_Step;
        if (m_Value < m_MinRange)
            m_Value = m_MinRange;
        UpdateThumb();
        NotifyValue();
    }
    m_RepeatTime = (float)GetClientElapsedTime();
}

void CScrollControl::Draw()
{
    // LAB_005826e0: "[INTERFACE]" (option 6) and "NEURONET" (option 9), the children, then the
    // parts -- only while the thumb is valid.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_NEURONET) == 0)
        return;
    DrawChildren();
    if (m_ThumbValid == 0)
        return;

    // The idle colour DAT_00679bb0 and the hot colour.
    unsigned long const idle = g_NNPaletteCyan;
    unsigned char const hotBytes[4] = {0xf5, 0xea, 0x52, 0xff};
    unsigned long hot = 0;
    memcpy(&hot, hotBytes, sizeof(hot));
    CSpaceCamera* const camera = Win3DGetCamera();

    // The back plate: the untinted pass unless back_no_mesh_render, then depth test off and
    // always the idle-tinted pass.
    if (m_Back.Holder.HasInstance())
    {
        if (m_Back.NoMeshRender == 0)
            DrawPartMesh(&m_Back.Holder, &idle);
        Win3DDisable(WIN3D_DEPTH_TEST);
        unsigned long tint = idle;
        SubmitWin3DTintedEngineInstanceWrapped(camera, m_Back.Holder.GetEngineInstance(), 1,
                                               reinterpret_cast<unsigned char const*>(&tint), 1,
                                               1.0f, 0);
    }

    // Next: hot while pressed or hovered; no tinted pass.
    if (m_Next.Holder.HasInstance())
    {
        unsigned long const* const color =
            (m_NextPressed != 0 || m_NextHover != 0) ? &hot : &idle;
        if (m_Next.NoMeshRender == 0)
            DrawPartMesh(&m_Next.Holder, color);
        Win3DDisable(WIN3D_DEPTH_TEST);
    }

    if (m_Prev.Holder.HasInstance())
    {
        unsigned long const* const color =
            (m_PrevPressed != 0 || m_PrevHover != 0) ? &hot : &idle;
        if (m_Prev.NoMeshRender == 0)
            DrawPartMesh(&m_Prev.Holder, color);
        Win3DDisable(WIN3D_DEPTH_TEST);
    }

    // The thumb: untinted in the idle colour unless thumb_no_mesh_render, then tinted hot while
    // dragged or hovered, then depth test off.
    if (m_ThumbValid == 0)
        return;
    if (!m_ThumbHolder.HasInstance())
        return;
    if (m_ThumbNoMeshRender == 0)
        DrawPartMesh(&m_ThumbHolder, &idle);
    unsigned long tint = (m_Dragging != 0 || m_ThumbHover != 0) ? hot : idle;
    SubmitWin3DTintedEngineInstanceWrapped(camera, m_ThumbHolder.GetEngineInstance(), 1,
                                           reinterpret_cast<unsigned char const*>(&tint), 1, 1.0f,
                                           0);
    Win3DDisable(WIN3D_DEPTH_TEST);
}

void CScrollControl::MouseOver(Vector const* ray)
{
    // LAB_00583120: a virtual tail jump to MouseEnter.
    MouseEnter(ray);
}

void CScrollControl::MouseEnter(Vector const* ray)
{
    // LAB_005830a0 (RET 4): the hover bytes; a hovered valid thumb masks both buttons.
    m_NextHover = RayHits(m_Next.MouseSize, m_Next.Xform, ray) ? 1 : 0;
    m_PrevHover = RayHits(m_Prev.MouseSize, m_Prev.Xform, ray) ? 1 : 0;
    m_ThumbHover = 0;
    if (m_ThumbValid == 0)
        return;
    m_ThumbHover = RayHits(m_ThumbMouse, m_ThumbXform, ray) ? 1 : 0;
    if (m_ThumbHover != 0)
    {
        m_NextHover = 0;
        m_PrevHover = 0;
    }
}

void CScrollControl::MouseLeave(Vector const* ray)
{
    // LAB_00583120.
    MouseEnter(ray);
}

bool CScrollControl::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_00582c50 (RET 4). Without a valid thumb nothing is taken; with one every event is.
    if (m_ThumbValid == 0)
        return false;

    // A held part lets go on the left-button release.
    bool const release =
        event->Button == WIN3D_MOUSE_LEFT && event->Action == WIN3D_MOUSE_RELEASE;
    if (m_Dragging != 0)
    {
        if (release)
        {
            CWin3D::RemoveCapture(this);
            m_Dragging = 0;
            g_ScrollControlDragging = 0;
        }
        return true;
    }
    if (m_NextPressed != 0)
    {
        if (release)
        {
            CWin3D::RemoveCapture(this);
            m_NextPressed = 0;
        }
        return true;
    }
    if (m_PrevPressed != 0)
    {
        if (release)
        {
            CWin3D::RemoveCapture(this);
            m_PrevPressed = 0;
        }
        return true;
    }
    if (m_Paging != 0)
    {
        if (release)
        {
            CWin3D::RemoveCapture(this);
            m_Paging = 0;
        }
        return true;
    }

    // Only {-1, 2} (the press) goes on.
    if (event->Button != WIN3D_MOUSE_LEFT || event->Action != WIN3D_MOUSE_PRESS)
        return true;

    // The cursor ray: the pixel onto the near plane of the Win3D camera DAT_0067dbf8 through a
    // copy of its orientation, normalised with a real sqrt (unlike the fast inverse root above).
    CSpaceCamera* const cam = Win3DGetCamera();
    int const cursorX = CursorPixelX();
    int const cursorY = CursorPixelY();
    Vector local;
    local.x = (float)(((double)cursorX - cam->GetScreenCenterX()) /
                                 cam->GetXScale() * cam->GetStoredZNear());
    local.y = (float)(((double)cursorY - cam->GetScreenCenterY()) /
                                 cam->GetYScale() * cam->GetStoredZNear());
    local.z = -cam->GetStoredZNear();
    Matrix camOrientation;
    camOrientation = cam->GetWorld();
    Vector world;
    ScrollControlMath()->TransformMatrix(world, camOrientation, local);
    double const inv = 1.0 / sqrt(((double)world.x * world.x +
                                   (double)world.y * world.y) +
                                  (double)world.z * world.z);
    Vector ray;
    ray.x = (float)(world.x * inv);
    ray.y = (float)(world.y * inv);
    ray.z = (float)(world.z * inv);

    bool startDrag = false;
    if (m_ThumbValid != 0 && RayHits(m_ThumbMouse, m_ThumbXform, &ray))
    {
        CWin3D::PushCapture(this);
        startDrag = true;
    }
    else if (RayHits(m_Next.MouseSize, m_Next.Xform, &ray))
    {
        // One step up at once, then auto-repeat from Update.
        CWin3D::PushCapture(this);
        if (m_Value < m_MaxRange)
        {
            m_Value += m_Step;
            if (m_Value > m_MaxRange)
                m_Value = m_MaxRange;
            UpdateThumb();
            NotifyValue();
        }
        m_NextPressed = 1;
        m_RepeatTime = (float)GetClientElapsedTime();
        return true;
    }
    else if (RayHits(m_Prev.MouseSize, m_Prev.Xform, &ray))
    {
        CWin3D::PushCapture(this);
        if (m_Value > m_MinRange)
        {
            m_Value -= m_Step;
            if (m_Value < m_MinRange)
                m_Value = m_MinRange;
            UpdateThumb();
            NotifyValue();
        }
        m_PrevPressed = 1;
        m_RepeatTime = (float)GetClientElapsedTime();
        return true;
    }
    else
    {
        // The back plate.
        if (m_ThumbValid == 0)
            return true;
        if (!RayHits(m_Back.MouseSize, m_Back.Xform, &ray))
            return true;
        CWin3D::PushCapture(this);
        if (m_SliderBehavior == 0)
        {
            // Page, and keep paging from Update.
            m_Paging = 1;
            m_RepeatTime = (float)GetClientElapsedTime();
            ChoosePageDirection((unsigned)CursorPixelX(),
                                (unsigned)CursorPixelY());
            PageStep();
            return true;
        }
        startDrag = true;
    }

    if (startDrag)
    {
        m_Dragging = 1;
        g_ScrollControlDragging = 1;
        DragThumb((unsigned)CursorPixelX(), (unsigned)CursorPixelY());
    }
    return true;
}

void CScrollControl::RefreshAttachment()
{
    // FUN_00401e90 (empty): a ScrollControl does not follow a hardpoint the way WinControl's
    // does.
}

intptr_t CScrollControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_005831b0 (RET 0xc).
    switch (msg)
    {
    case WIN_PROP_OFFSET:
    {
        // WinControl::Offset (+0xa8) from the vector at A, then the layout.
        float const* const newOffset = reinterpret_cast<float const*>(a);
        m_Offset = {newOffset[0], newOffset[1], newOffset[2]};
        UpdateLayout();
        return 0;
    }
    case SCROLL_PROP_SET_RANGE:
    {
        // The range, ordered, the value clamped into it, reported.
        int const first = (int)a;
        int const second = (int)b;
        m_MinRange = first;
        m_MaxRange = second;
        if (first > second)
        {
            m_MaxRange = first;
            m_MinRange = second;
        }
        if (m_Value > m_MaxRange)
            m_Value = m_MaxRange;
        if (m_Value < m_MinRange)
            m_Value = m_MinRange;
        UpdateThumb();
        NotifyValue();
        return 0;
    }
    case SCROLL_PROP_SET_VALUE:
    {
        // The value, not below the minimum; above the maximum only when the range is not empty.
        // Not reported.
        m_Value = (int)a;
        if (m_Value < m_MinRange)
            m_Value = m_MinRange;
        if (m_Value > m_MaxRange && m_MaxRange > m_MinRange)
            m_Value = m_MaxRange;
        UpdateThumb();
        return 0;
    }
    case SCROLL_PROP_GET_MAX:
        return m_MaxRange;
    case SCROLL_PROP_GET_MIN:
        return m_MinRange;
    case SCROLL_PROP_GET_VALUE:
        return m_Value;
    case SCROLL_PROP_SET_PAGE:
        // The page size, and the button step (0 means 1).
        m_PageSize = (int)a;
        m_Step = (b != 0) ? (int)b : 1;
        return 0;
    case SCROLL_PROP_GET_PAGE:
        return m_PageSize;
    default:
        return CWinControl::SetProperty(msg, a, b);
    }
}

void CScrollControl::AddAttachOffset(Vector const* delta)
{
    // LAB_00583390 (RET 4): Delta onto the translation of every hardpoint transform; nothing
    // is re-laid out.
    m_Back.HP.translation.x += delta->x;
    m_Back.HP.translation.y += delta->y;
    m_Back.HP.translation.z += delta->z;
    m_Next.HP.translation.x += delta->x;
    m_Next.HP.translation.y += delta->y;
    m_Next.HP.translation.z += delta->z;
    m_Prev.HP.translation.x += delta->x;
    m_Prev.HP.translation.y += delta->y;
    m_Prev.HP.translation.z += delta->z;
    m_ThumbHP0.translation.x += delta->x;
    m_ThumbHP0.translation.y += delta->y;
    m_ThumbHP0.translation.z += delta->z;
    m_ThumbHP1.translation.x += delta->x;
    m_ThumbHP1.translation.y += delta->y;
    m_ThumbHP1.translation.z += delta->z;
}

CScrollControl* CWinControl::CreateScrollControl(
    char const* name, char const* backMesh, Vector const* backOffset, char const* backHP,
    Vector const* backMouse, bool backNoMeshRender, char const* nextMesh, Vector const* nextOffset,
    char const* nextHP, Vector const* nextMouse, bool nextNoMeshRender, char const* prevMesh,
    Vector const* prevOffset, char const* prevHP, Vector const* prevMouse, bool prevNoMeshRender,
    char const* thumbMesh, Vector const* thumbOffset0, Vector const* thumbOffset1,
    char const* thumbHP0, char const* thumbHP1, Vector const* thumbMouse,
    bool thumbNoMeshRender, int minRange, int maxRange, int pageSize, bool sliderBehavior,
    bool noZEnableArg)
{
    // FUN_005a0ef0 (RET 0x70).
    CWin3D* const created = WinFactoryCreate(name, "ScrollControl", this, nullptr);
    if (created == nullptr)
        return static_cast<CScrollControl*>(created);

    static_cast<CScrollControl*>(created)->Init(
        backMesh, backOffset, backHP, backMouse, backNoMeshRender, nextMesh, nextOffset,
        nextHP, nextMouse, nextNoMeshRender, prevMesh, prevOffset, prevHP, prevMouse,
        prevNoMeshRender, thumbMesh, thumbOffset0, thumbOffset1, thumbHP0, thumbHP1,
        thumbMouse, thumbNoMeshRender, minRange, maxRange, pageSize, sliderBehavior,
        noZEnableArg);
    return static_cast<CScrollControl*>(created);
}

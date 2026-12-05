// Corner-window shear for the in-flight HUD on a widescreen surface.
//
// The mechanism and the list of windows are described in WidescreenHUDShiftScope.h.
//
// Port-only: the in-flight HUD's corner windows at the edges of a widescreen surface; nothing
// here exists in retail.

#include "WidescreenHUDShiftScope.h"

#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/ButtonMover.h"        // ButtonMover::IsActive
#include "HUDComm.h"            // HUD_Receiver
#include "Common/Mouse.h"       // GetClientSoftwareCursor
#include "NeuroNet/NNMainButton.h"      // NN_MainButton
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Pages/TypeSelect.h"         // TypeSelect (the main menu column)
#include "Core/Widescreen.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"     // Win3DApplyCamera
#include "Interface/Win3DRenderables.h"   // the immediate batches

#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The shift on the Win3D camera now, and the camera state it replaced.
    float g_HUDShift = 0.0f;
    float g_BaseScreenCenterX = 0.0f;
    Matrix g_BaseView = {};
    Vector g_BaseViewPos = {};

    // Children that stay centred inside a shifted window: HUD_Status's special-mode captions
    // (HUD_Status.cpp) span the whole screen from x = -0.513; NN_MainButton's
    // "ScaledBackground" grows into the frame of the centred NeuroNet screen.
    bool IsCentredChild(CWin3D const* object)
    {
        return strcmp(object->GetName(), "SpecialModeText") == 0 ||
               strcmp(object->GetName(), "SpecialModeTextCancel") == 0 ||
               strcmp(object->GetName(), "ScaledBackground") == 0;
    }

    bool ChainContains(CWin3D const* object, CWin3D const* root, CWin3D const* wanted)
    {
        if (wanted == nullptr)
            return false;
        for (CWin3D const* walk = object; walk != nullptr && walk != root; walk = walk->GetParent())
        {
            if (walk == wanted)
                return true;
        }
        return false;
    }

    // The NeuroNet buttons (top right). The bar sits at the edge; a button that opens a panel
    // flies from the bar into the header of the centred NeuroNet screen (the panel window is
    // reparented under it, NNMainButton.cpp FUN_0045d370), so its share of the shift runs out
    // with the move, and a closing one gets it back on the way home. Returns that share.
    float NeuroNetShare(CNNMainButton const* main, CWin3D const* object)
    {
        CButtonMover const* const mover = main;
        if (ChainContains(object, main, main->m_OpenButton))
            return mover->IsActive() ? 1.0f - mover->GetProgress() : 0.0f;
        if (ChainContains(object, main, main->m_ClosingButton))
            return mover->IsActive() ? mover->GetProgress() : 0.0f;
        return 1.0f;
    }

    // The signed share of the spare width Object moves by: +1 right, -1 left, 0 not in a corner
    // window (Root is Object's root).
    float CornerShare(CWin3D const* root, CWin3D const* object)
    {
        if (strcmp(root->GetName(), "HUD_Status") == 0)
            return 1.0f;
        if (strcmp(root->GetName(), "HUD_Target") == 0 || strcmp(root->GetName(), "HUD_ContactList") == 0)
            return -1.0f;
        if (dynamic_cast<CHUD_Receiver const*>(root) != nullptr)
            return -1.0f;
        if (CNNMainButton const* const main = dynamic_cast<CNNMainButton const*>(root))
            return NeuroNetShare(main, object);

        // The main menu column: the buttons to the left, the "Version" caption to the right.
        if (dynamic_cast<CTypeSelect const*>(root) == nullptr)
            return 0.0f;

        for (CWin3D const* walk = object; walk != nullptr && walk != root; walk = walk->GetParent())
        {
            if (strcmp(walk->GetName(), "Version") == 0)
                return 1.0f;
        }
        return -1.0f;
    }

    void RestoreCamera(CSpaceCamera* cam)
    {
        cam->m_View = g_BaseView;
        cam->m_ViewPos = g_BaseViewPos;
        cam->m_ScreenCenterX = g_BaseScreenCenterX;
        // Rebuilt from the untouched world transform on the next read, in case the camera
        // moved while it was shifted.
        cam->m_ViewDirty = 1;
    }

    void SetShift(float shiftPx)
    {
        CSpaceCamera* const cam = Win3DGetCamera();
        if (g_HUDShift != 0.0f)
            RestoreCamera(cam);
        g_HUDShift = shiftPx;
        if (shiftPx == 0.0f)
            return;

        // The view is rebuilt first when dirty, then kept clean while sheared: v = V*w + T with
        // the rows as output components (FUN_0040f390), so x' = x - s*z is row 0 minus s times
        // row 2. A point at depth d = -z moves s*d sideways, which m_XScale (pixels per unit at
        // depth 1) turns into ShiftPx on screen at every depth.
        cam->GetViewTransform();
        g_BaseView = cam->m_View;
        g_BaseViewPos = cam->m_ViewPos;
        g_BaseScreenCenterX = cam->m_ScreenCenterX;

        double const s = (double)shiftPx / (double)cam->m_XScale;
        for (int column = 0; column < 3; ++column)
        {
            cam->m_View.e[0][column] = (float)((double)cam->m_View.e[0][column] -
                                                        s * (double)cam->m_View.e[2][column]);
        }
        cam->m_ViewPos.x = (float)((double)cam->m_ViewPos.x -
                                             s * (double)cam->m_ViewPos.z);
        // Project and Unproject go through the world transform and the screen centre.
        cam->m_ScreenCenterX = (float)((double)cam->m_ScreenCenterX + shiftPx);
    }

    // The world-space immediate batch and the montage buttons are flushed at the end of the
    // frame with whatever view is current then; what was queued under the outgoing state goes
    // out now (the same flushes FUN_0045a9f0 makes mid-frame, without its overlay setup).
    void FlushQueuedWin3DBatches()
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
        NNMontageFlushButtons();
        ButtonMontageEnsure();
    }
} // namespace

float WidescreenHUDShiftPixelsFor(CWin3D const* object)
{
    if (object == nullptr)
        return 0.0f;
    CWin3D const* root = object;
    for (CWin3D const* walk = object; walk != nullptr; walk = walk->GetParent())
    {
        if (IsCentredChild(walk))
            return 0.0f;
        root = walk;
    }
    float const share = CornerShare(root, object);
    if (share == 0.0f)
        return 0.0f;
    // Half of the width the 4:3 interface leaves free, in whole pixels.
    double const spare = ((double)g_RenderSurfaceWidth -
                          WidescreenEquivalentSurfaceWidth()) * 0.5;
    if (!(spare >= 1.0))
        return 0.0f;
    return (float)floor((double)share * floor(spare) + 0.5);
}

float WidescreenHUDCurrentShift()
{
    return g_HUDShift;
}

bool WidescreenHUDShearModelview(Transform const* in, Transform* out)
{
    if (g_HUDShift == 0.0f)
        return false;
    CSpaceCamera const* const cam = Win3DGetCamera();
    double const s = (double)g_HUDShift / (double)cam->m_XScale;
    *out = *in;
    for (int column = 0; column < 3; ++column)
    {
        out->rotation.e[0][column] = (float)((double)in->rotation.e[0][column] -
                                                        s * (double)in->rotation.e[2][column]);
    }
    out->translation.x = (float)((double)in->translation.x -
                                            s * (double)in->translation.z);
    return true;
}

void WidescreenHUDCursorRay(Vector* outRay)
{
    // The mouse-move ray of the Win3D input handler (0x0059d22c): the cursor onto the near
    // plane, through the camera orientation, normalised.
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    CSpaceCamera* const cam = Win3DGetCamera();
    Vector local;
    cam->ScreenToNearPlane(local, (float)cursorX, (float)cursorY);
    Matrix orientation;
    orientation = cam->m_World;
    Vector world;
    Win3DTransformByMatrix(world, orientation, local);
    double const length = sqrt((double)world.x * world.x +
                               (double)world.y * world.y +
                               (double)world.z * world.z);
    double const inverse = length > 0.0 ? 1.0 / length : 0.0;
    outRay->x = (float)(world.x * inverse);
    outRay->y = (float)(world.y * inverse);
    outRay->z = (float)(world.z * inverse);
}

WidescreenHUDShiftScope::WidescreenHUDShiftScope(float shiftPx, bool drawIn)
    : previousShift(g_HUDShift)
    , draw(drawIn)
    , changed(shiftPx != g_HUDShift)
{
    if (!changed)
        return;
    if (draw)
        FlushQueuedWin3DBatches();
    SetShift(shiftPx);
    if (draw)
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
}

WidescreenHUDShiftScope::~WidescreenHUDShiftScope()
{
    if (!changed)
        return;
    if (draw)
        FlushQueuedWin3DBatches();
    SetShift(previousShift);
    if (draw)
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
}

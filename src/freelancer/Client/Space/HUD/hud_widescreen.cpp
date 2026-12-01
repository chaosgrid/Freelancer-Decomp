// Corner-window shear for the in-flight HUD on a widescreen surface.
//
// The mechanism and the list of windows are described in hud_widescreen.h.
//
// Port-only: the in-flight HUD's corner windows at the edges of a widescreen surface; nothing
// here exists in retail.

#include "Space/HUD/hud_widescreen.h"

#include "Interface/button_mover.h"        // ButtonMover::IsActive
#include "Space/HUD/hud_comm.h"            // HUD_Receiver
#include "Common/mouse.h"       // GetClientSoftwareCursor
#include "NeuroNet/nn_main_button.h"      // NN_MainButton
#include "Space/Cameras/space_camera.h"
#include "Interface/Pages/type_select.h"         // TypeSelect (the main menu column)
#include "Core/widescreen.h"
#include "Interface/win3d.h"
#include "Interface/win3d_render.h"        // Win3DApplyCamera
#include "Interface/win3d_renderables.h"   // the immediate and montage batches

#include <math.h>
#include <string.h>

namespace
{
    // The shift on the Win3D camera now, and the camera state it replaced.
    float G_HudShift = 0.0f;
    float G_BaseScreenCenterX = 0.0f;
    Matrix G_BaseView = {};
    Vector G_BaseViewPos = {};

    // Children that stay centred inside a shifted window: HUD_Status's special-mode captions
    // (hud_status.cpp) span the whole screen from x = -0.513; NN_MainButton's
    // "ScaledBackground" grows into the frame of the centred NeuroNet screen.
    bool IsCentredChild(Win3D const* Object)
    {
        return strcmp(Object->Name, "SpecialModeText") == 0 ||
               strcmp(Object->Name, "SpecialModeTextCancel") == 0 ||
               strcmp(Object->Name, "ScaledBackground") == 0;
    }

    bool ChainContains(Win3D const* Object, Win3D const* Root, Win3D const* Wanted)
    {
        if (Wanted == nullptr)
            return false;
        for (Win3D const* Walk = Object; Walk != nullptr && Walk != Root; Walk = Walk->Parent)
        {
            if (Walk == Wanted)
                return true;
        }
        return false;
    }

    // The NeuroNet buttons (top right). The bar sits at the edge; a button that opens a panel
    // flies from the bar into the header of the centred NeuroNet screen (the panel window is
    // reparented under it, nn_main_button.cpp FUN_0045d370), so its share of the shift runs out
    // with the move, and a closing one gets it back on the way home. Returns that share.
    float NeuroNetShare(NN_MainButton const* Main, Win3D const* Object)
    {
        ButtonMover const* const Mover = Main;
        if (ChainContains(Object, Main, Main->OpenButton))
            return Mover->IsActive() ? 1.0f - Mover->GetProgress() : 0.0f;
        if (ChainContains(Object, Main, Main->ClosingButton))
            return Mover->IsActive() ? Mover->GetProgress() : 0.0f;
        return 1.0f;
    }

    // The signed share of the spare width Object moves by: +1 right, -1 left, 0 not in a corner
    // window (Root is Object's root).
    float CornerShare(Win3D const* Root, Win3D const* Object)
    {
        if (strcmp(Root->Name, "HUD_Status") == 0)
            return 1.0f;
        if (strcmp(Root->Name, "HUD_Target") == 0 || strcmp(Root->Name, "HUD_ContactList") == 0)
            return -1.0f;
        if (dynamic_cast<HUD_Receiver const*>(Root) != nullptr)
            return -1.0f;
        if (NN_MainButton const* const Main = dynamic_cast<NN_MainButton const*>(Root))
            return NeuroNetShare(Main, Object);

        // The main menu column: the buttons to the left, the "Version" caption to the right.
        if (dynamic_cast<TypeSelect const*>(Root) == nullptr)
            return 0.0f;

        for (Win3D const* Walk = Object; Walk != nullptr && Walk != Root; Walk = Walk->Parent)
        {
            if (strcmp(Walk->Name, "Version") == 0)
                return 1.0f;
        }
        return -1.0f;
    }

    void RestoreCamera(FSpaceCamera* Cam)
    {
        Cam->View = G_BaseView;
        Cam->ViewPos = G_BaseViewPos;
        Cam->ScreenCenterX = G_BaseScreenCenterX;
        // Rebuilt from the untouched world transform on the next read, in case the camera
        // moved while it was shifted.
        Cam->bViewDirty = 1;
    }

    void SetShift(float ShiftPx)
    {
        FSpaceCamera* const Cam = Win3DGetCamera();
        if (G_HudShift != 0.0f)
            RestoreCamera(Cam);
        G_HudShift = ShiftPx;
        if (ShiftPx == 0.0f)
            return;

        // The view is rebuilt first when dirty, then kept clean while sheared: v = V*w + T with
        // the rows as output components (FUN_0040f390), so x' = x - s*z is row 0 minus s times
        // row 2. A point at depth d = -z moves s*d sideways, which XScale (pixels per unit at
        // depth 1) turns into ShiftPx on screen at every depth.
        Cam->GetViewTransform();
        G_BaseView = Cam->View;
        G_BaseViewPos = Cam->ViewPos;
        G_BaseScreenCenterX = Cam->ScreenCenterX;

        double const S = (double)ShiftPx / (double)Cam->XScale;
        for (int Column = 0; Column < 3; ++Column)
        {
            Cam->View.E[0][Column] = (float)((double)Cam->View.E[0][Column] -
                                                        S * (double)Cam->View.E[2][Column]);
        }
        Cam->ViewPos.x = (float)((double)Cam->ViewPos.x -
                                             S * (double)Cam->ViewPos.z);
        // Project and Unproject go through the world transform and the screen centre.
        Cam->ScreenCenterX = (float)((double)Cam->ScreenCenterX + ShiftPx);
    }

    // The world-space immediate batch and the montage buttons are flushed at the end of the
    // frame with whatever view is current then; what was queued under the outgoing state goes
    // out now (the same flushes FUN_0045a9f0 makes mid-frame, without its overlay setup).
    void FlushQueuedWin3DBatches()
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
        ButtonMontageFlushBatch();
        ButtonMontageEnsure();
    }
}

float WidescreenHudShiftPixelsFor(Win3D const* Object)
{
    if (Object == nullptr)
        return 0.0f;
    Win3D const* Root = Object;
    for (Win3D const* Walk = Object; Walk != nullptr; Walk = Walk->Parent)
    {
        if (IsCentredChild(Walk))
            return 0.0f;
        Root = Walk;
    }
    float const Share = CornerShare(Root, Object);
    if (Share == 0.0f)
        return 0.0f;
    // Half of the width the 4:3 interface leaves free, in whole pixels.
    double const Spare = ((double)G_RenderSurfaceWidth -
                          WidescreenEquivalentSurfaceWidth()) * 0.5;
    if (!(Spare >= 1.0))
        return 0.0f;
    return (float)floor((double)Share * floor(Spare) + 0.5);
}

float WidescreenHudCurrentShift()
{
    return G_HudShift;
}

bool WidescreenHudShearModelview(Transform const* In, Transform* Out)
{
    if (G_HudShift == 0.0f)
        return false;
    FSpaceCamera const* const Cam = Win3DGetCamera();
    double const S = (double)G_HudShift / (double)Cam->XScale;
    *Out = *In;
    for (int Column = 0; Column < 3; ++Column)
    {
        Out->Rotation.E[0][Column] = (float)((double)In->Rotation.E[0][Column] -
                                                        S * (double)In->Rotation.E[2][Column]);
    }
    Out->Translation.x = (float)((double)In->Translation.x -
                                            S * (double)In->Translation.z);
    return true;
}

void WidescreenHudCursorRay(Vector* OutRay)
{
    // The mouse-move ray of the Win3D input handler (0x0059d22c): the cursor onto the near
    // plane, through the camera orientation, normalised.
    int CursorX = 0;
    int CursorY = 0;
    GetClientSoftwareCursor(&CursorX, &CursorY, nullptr);
    FSpaceCamera* const Cam = Win3DGetCamera();
    Vector Local;
    Cam->ScreenToNearPlane(Local, (float)CursorX, (float)CursorY);
    Matrix Orientation;
    Orientation = Cam->World;
    Vector World;
    Win3DTransformByMatrix(World, Orientation, Local);
    double const Length = sqrt((double)World.x * World.x +
                               (double)World.y * World.y +
                               (double)World.z * World.z);
    double const Inverse = Length > 0.0 ? 1.0 / Length : 0.0;
    OutRay->x = (float)(World.x * Inverse);
    OutRay->y = (float)(World.y * Inverse);
    OutRay->z = (float)(World.z * Inverse);
}

FWidescreenHudShiftScope::FWidescreenHudShiftScope(float ShiftPx, bool bDrawIn)
    : PreviousShift(G_HudShift)
    , bDraw(bDrawIn)
    , bChanged(ShiftPx != G_HudShift)
{
    if (!bChanged)
        return;
    if (bDraw)
        FlushQueuedWin3DBatches();
    SetShift(ShiftPx);
    if (bDraw)
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
}

FWidescreenHudShiftScope::~FWidescreenHudShiftScope()
{
    if (!bChanged)
        return;
    if (bDraw)
        FlushQueuedWin3DBatches();
    SetShift(PreviousShift);
    if (bDraw)
        Win3DApplyCamera(AsCamera(Win3DGetCamera()));
}

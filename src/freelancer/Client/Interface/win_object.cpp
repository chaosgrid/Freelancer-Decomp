// WinObject: creation and drawing of a Win3D carrying one engine mesh instance. Declared in
// win_object.h.
//
// Retail: freelancer.exe, class WinObject.

#include "Interface/win_object.h"

#include "Interface/win3d_engine_submit.h"

#include "DALib.h"
#include "render/IRenderPipeline.h"

CWinObject::CWinObject()
{
    // FUN_004c9060 (Win3D base ctor inlined; holder ctor FUN_00420d40).
    ClientMeshHolderConstruct(&m_MeshHolder);
    m_MeshHolder.m_UserFloats[4] = 1.0f;
    m_MeshHolder.m_UserFloats[3] = 1.0f;
    m_MeshHolder.m_UserFloats[2] = 1.0f;
    m_MeshHolder.m_UserFloats[1] = 1.0f;
    m_MeshHolder.m_UserFloats[0] = 1.0f;
    m_MeshHolder.m_AnimOrArchIndex = -1;
    m_TintRGBA[3] = 0;
    m_TintRGBA[2] = 0;
    m_TintRGBA[1] = 0;
    m_TintRGBA[0] = 0;
    m_DrawFlags = (unsigned char)(m_DrawFlags & 0xf8);
}

CWinObject::~CWinObject()
{
    // FUN_004c9230: only the member dtor FUN_0059ef20 (~CClientMeshHolder: closes the animation
    // script, releases a bound instance); the Win3D dtor runs as the base.
}

void CWinObject::SetPosition(Vector const* newPosition)
{
    // FUN_004c91a0: tail-jumps into FUN_00420fd0 (SetInstancePosition only, no UpdateInstance).
    m_Position = *newPosition;
    m_MeshHolder.SetPosition(newPosition);
}

void CWinObject::Destroy()
{
    // FUN_004c9150.
    if (m_MeshHolder.HasInstance())
        m_MeshHolder.ReleaseWithAnim();
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        child->Destroy();
    Win3DUnregister(this);
}

void CWinObject::Update()
{
    // FUN_004c91d0: Win3D child walk (FUN_005a17b0 inlined), then FUN_00421050 with this+0x3c
    // (orientation and position are contiguous there).
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        if ((child->m_Flags & WIN3D_ACTIVE) != 0)
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }
    DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.m_EngineInstance,
                                     reinterpret_cast<const Transform*>(&m_Orientation));
}

bool CWinObject::LoadMeshAndCreate(CWin3D* parent, char const* meshPath,
                                  char const* materialPath)
{
    // FUN_0059f1c0.
    if (!m_MeshHolder.LoadFromPath(meshPath, materialPath, false))
        return false;
    return Create(parent, nullptr);
}

void CWinObject::Draw()
{
    // FUN_0059f120.
    if ((m_Flags & WIN3D_VISIBLE) == 0)
        return;
    DrawChildren();

    // Plain pass unless bit1 (FUN_0059efa0).
    if ((m_DrawFlags & 2) == 0)
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), 0, 1.0f, 0);
    }

    // Tinted pass when bit0 (FUN_00434630): front culling, lighting unless bit1.
    if ((m_DrawFlags & 1) != 0)
    {
        unsigned char const lighting = (unsigned char)((~m_DrawFlags >> 1) & 1);
        SubmitWin3DTintedEngineInstanceWrapped(Win3DGetCamera(), m_MeshHolder.m_EngineInstance, 1,
                                               m_TintRGBA, lighting, 1.0f, 0);
    }
}

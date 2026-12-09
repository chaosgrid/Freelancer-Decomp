// Null Direct3D 9: an IDirect3D9 with one adapter and a device that accepts every call RP9.dll
// makes and draws nothing. fl_probe hands it to RP9.dll when the session has no D3D9 display
// adapter (a disconnected remote session), so the game, its server and its missions run
// without a picture. Resources keep their data in system memory, Lock returns that memory, and
// Present waits for the next 60 Hz tick so the frame rate stays that of a vsynced display.
//
// Included once, by fl_probe.cpp.

#pragma once

#include <windows.h>
#include <d3d9.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace nulld3d9 {

class NullDevice;

constexpr UINT kTextureMemory = 512u * 1024u * 1024u;
constexpr UINT kMaxTextureSize = 8192;

// false: Present returns at once (fl_probe sets it for virtual_clock_pace = none).
bool g_PacePresent = true;

// Bytes per pixel, or per 4x4 block for the block-compressed formats.
UINT FormatUnitBytes(D3DFORMAT format, bool& blockCompressed) {
    blockCompressed = false;
    switch (format) {
    case D3DFMT_DXT1:
        blockCompressed = true;
        return 8;
    case D3DFMT_DXT2:
    case D3DFMT_DXT3:
    case D3DFMT_DXT4:
    case D3DFMT_DXT5:
        blockCompressed = true;
        return 16;
    case D3DFMT_R8G8B8:
        return 3;
    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_X4R4G4B4:
    case D3DFMT_A8R3G3B2:
    case D3DFMT_A8L8:
    case D3DFMT_A8P8:
    case D3DFMT_V8U8:
    case D3DFMT_L6V5U5:
    case D3DFMT_D16:
    case D3DFMT_D16_LOCKABLE:
    case D3DFMT_D15S1:
    case D3DFMT_L16:
        return 2;
    case D3DFMT_R3G3B2:
    case D3DFMT_A8:
    case D3DFMT_P8:
    case D3DFMT_L8:
    case D3DFMT_A4L4:
        return 1;
    default:
        return 4;
    }
}

// Formats a current D3D9 driver reports for textures, render targets and depth buffers.
bool IsSupportedFormat(D3DFORMAT format) {
    switch (format) {
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_DXT1:
    case D3DFMT_DXT2:
    case D3DFMT_DXT3:
    case D3DFMT_DXT4:
    case D3DFMT_DXT5:
    case D3DFMT_L8:
    case D3DFMT_A8:
    case D3DFMT_A8L8:
    case D3DFMT_V8U8:
    case D3DFMT_D16:
    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
        return true;
    default:
        return false;
    }
}

void FillCaps(D3DCAPS9& caps) {
    std::memset(&caps, 0, sizeof(caps));
    caps.DeviceType = D3DDEVTYPE_HAL;
    caps.AdapterOrdinal = 0;
    caps.Caps = D3DCAPS_READ_SCANLINE;
    caps.Caps2 = D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_FULLSCREENGAMMA;
    caps.Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM |
                 D3DCAPS3_COPY_TO_SYSTEMMEM;
    caps.PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE |
                                 D3DPRESENT_INTERVAL_TWO | D3DPRESENT_INTERVAL_THREE |
                                 D3DPRESENT_INTERVAL_FOUR;
    caps.CursorCaps = D3DCURSORCAPS_COLOR;
    caps.DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY |
                   D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TLVERTEXVIDEOMEMORY |
                   D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                   D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_TEXTURENONLOCALVIDMEM |
                   D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX |
                   D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_CANBLTSYSTONONLOCAL |
                   D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_PUREDEVICE;
    caps.PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW |
                             D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_COLORWRITEENABLE |
                             D3DPMISCCAPS_CLIPPLANESCALEDPOINTS | D3DPMISCCAPS_TSSARGTEMP |
                             D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_SEPARATEALPHABLEND;
    caps.RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX |
                      D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_ZFOG |
                      D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_ANISOTROPY | D3DPRASTERCAPS_FOGRANGE |
                      D3DPRASTERCAPS_DEPTHBIAS | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS |
                      D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_COLORPERSPECTIVE;
    caps.ZCmpCaps = 0xFF;
    caps.AlphaCmpCaps = 0xFF;
    caps.SrcBlendCaps = 0x3FFF;
    caps.DestBlendCaps = 0x3FFF;
    caps.ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB |
                     D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    caps.TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA |
                       D3DPTEXTURECAPS_PROJECTED | D3DPTEXTURECAPS_CUBEMAP |
                       D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_MIPCUBEMAP;
    const DWORD filters = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                          D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MIPFPOINT |
                          D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT |
                          D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    caps.TextureFilterCaps = filters;
    caps.CubeTextureFilterCaps = filters;
    caps.VolumeTextureFilterCaps = filters;
    caps.TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR |
                              D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_BORDER |
                              D3DPTADDRESSCAPS_INDEPENDENTUV | D3DPTADDRESSCAPS_MIRRORONCE;
    caps.VolumeTextureAddressCaps = caps.TextureAddressCaps;
    caps.LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND |
                    D3DLINECAPS_ALPHACMP | D3DLINECAPS_FOG | D3DLINECAPS_ANTIALIAS;
    caps.MaxTextureWidth = kMaxTextureSize;
    caps.MaxTextureHeight = kMaxTextureSize;
    caps.MaxVolumeExtent = 2048;
    caps.MaxTextureRepeat = kMaxTextureSize;
    caps.MaxTextureAspectRatio = kMaxTextureSize;
    caps.MaxAnisotropy = 16;
    caps.MaxVertexW = 1.0e10f;
    caps.GuardBandLeft = -1.0e8f;
    caps.GuardBandTop = -1.0e8f;
    caps.GuardBandRight = 1.0e8f;
    caps.GuardBandBottom = 1.0e8f;
    caps.StencilCaps = 0x1FF;
    caps.FVFCaps = 8 | D3DFVFCAPS_PSIZE;
    caps.TextureOpCaps = 0x03FFFFFF;
    caps.MaxTextureBlendStages = 8;
    caps.MaxSimultaneousTextures = 8;
    caps.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 |
                                D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS |
                                D3DVTXPCAPS_LOCALVIEWER | D3DVTXPCAPS_TWEENING |
                                D3DVTXPCAPS_TEXGEN_SPHEREMAP;
    caps.MaxActiveLights = 8;
    caps.MaxUserClipPlanes = 6;
    caps.MaxVertexBlendMatrices = 4;
    caps.MaxPointSize = 8192.0f;
    caps.MaxPrimitiveCount = 0xFFFFFF;
    caps.MaxVertexIndex = 0xFFFFFF;
    caps.MaxStreams = 16;
    caps.MaxStreamStride = 255;
    caps.VertexShaderVersion = D3DVS_VERSION(3, 0);
    caps.MaxVertexShaderConst = 256;
    caps.PixelShaderVersion = D3DPS_VERSION(3, 0);
    caps.PixelShader1xMaxValue = 65504.0f;
    caps.DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES;
    caps.NumSimultaneousRTs = 4;
    caps.StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                 D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
    caps.MaxVShaderInstructionsExecuted = 65535;
    caps.MaxPShaderInstructionsExecuted = 65535;
    caps.MaxVertexShader30InstructionSlots = 32768;
    caps.MaxPixelShader30InstructionSlots = 32768;
}

D3DDISPLAYMODE DesktopMode() {
    D3DDISPLAYMODE mode = {};
    mode.Width = static_cast<UINT>(GetSystemMetrics(SM_CXSCREEN));
    mode.Height = static_cast<UINT>(GetSystemMetrics(SM_CYSCREEN));
    if (mode.Width == 0 || mode.Height == 0) {
        mode.Width = 1920;
        mode.Height = 1080;
    }
    mode.RefreshRate = 60;
    mode.Format = D3DFMT_X8R8G8B8;
    return mode;
}

// Full-screen modes the adapter lists (X8R8G8B8 only, as on a current driver).
struct ModeSize {
    UINT width;
    UINT height;
};
constexpr ModeSize kModes[] = {{640, 480},   {800, 600},   {1024, 768},  {1280, 720},
                               {1280, 1024}, {1600, 900},  {1920, 1080}};
constexpr UINT kModeCount = sizeof(kModes) / sizeof(kModes[0]);

// ---------------------------------------------------------------------------
// Resources
// ---------------------------------------------------------------------------

// IUnknown and IDirect3DResource9 for every resource type.
template <class Base>
class NullResource : public Base {
public:
    NullResource(NullDevice* device, D3DRESOURCETYPE type) : m_Device(device), m_Type(type) {}
    virtual ~NullResource() = default;

    HRESULT __stdcall QueryInterface(REFIID riid, void** out) override {
        if (!out) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(Base)) {
            *out = static_cast<Base*>(this);
            this->AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_RefCount));
    }
    ULONG __stdcall Release() override {
        const LONG count = InterlockedDecrement(&m_RefCount);
        if (count == 0) {
            delete this;
        }
        return static_cast<ULONG>(count);
    }

    HRESULT __stdcall GetDevice(IDirect3DDevice9** device) override;
    HRESULT __stdcall SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return D3D_OK; }
    HRESULT __stdcall GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT __stdcall FreePrivateData(REFGUID) override { return D3D_OK; }
    DWORD __stdcall SetPriority(DWORD priority) override {
        const DWORD old = m_Priority;
        m_Priority = priority;
        return old;
    }
    DWORD __stdcall GetPriority() override { return m_Priority; }
    void __stdcall PreLoad() override {}
    D3DRESOURCETYPE __stdcall GetType() override { return m_Type; }

protected:
    NullDevice* m_Device;
    D3DRESOURCETYPE m_Type;
    DWORD m_Priority = 0;
    volatile LONG m_RefCount = 1;
};

// A 2D surface: a texture level, a cube face level, the back buffer, a render target, a depth
// buffer or an off-screen plain surface. Its memory is allocated on the first lock. A surface
// that belongs to a texture shares the texture's reference count.
class NullSurface final : public NullResource<IDirect3DSurface9> {
public:
    NullSurface(NullDevice* device, UINT width, UINT height, D3DFORMAT format, DWORD usage,
                D3DPOOL pool, IUnknown* container)
        : NullResource(device, D3DRTYPE_SURFACE), m_Container(container) {
        m_Desc.Format = format;
        m_Desc.Type = D3DRTYPE_SURFACE;
        m_Desc.Usage = usage;
        m_Desc.Pool = pool;
        m_Desc.MultiSampleType = D3DMULTISAMPLE_NONE;
        m_Desc.MultiSampleQuality = 0;
        m_Desc.Width = width ? width : 1;
        m_Desc.Height = height ? height : 1;
        m_UnitBytes = FormatUnitBytes(format, m_BlockCompressed);
        m_Pitch = m_BlockCompressed ? ((m_Desc.Width + 3) / 4) * m_UnitBytes : m_Desc.Width * m_UnitBytes;
        m_Rows = m_BlockCompressed ? (m_Desc.Height + 3) / 4 : m_Desc.Height;
    }

    ULONG __stdcall AddRef() override {
        return m_Container ? m_Container->AddRef() : NullResource::AddRef();
    }
    ULONG __stdcall Release() override {
        return m_Container ? m_Container->Release() : NullResource::Release();
    }

    HRESULT __stdcall GetContainer(REFIID riid, void** out) override {
        if (!out) {
            return D3DERR_INVALIDCALL;
        }
        if (!m_Container) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        return m_Container->QueryInterface(riid, out);
    }
    HRESULT __stdcall GetDesc(D3DSURFACE_DESC* desc) override {
        if (!desc) {
            return D3DERR_INVALIDCALL;
        }
        *desc = m_Desc;
        return D3D_OK;
    }
    HRESULT __stdcall LockRect(D3DLOCKED_RECT* locked, const RECT* rect, DWORD) override {
        if (!locked) {
            return D3DERR_INVALIDCALL;
        }
        uint8_t* bits = Bits();
        if (rect) {
            const UINT row = m_BlockCompressed ? static_cast<UINT>(rect->top) / 4 : static_cast<UINT>(rect->top);
            const UINT column = m_BlockCompressed ? static_cast<UINT>(rect->left) / 4 : static_cast<UINT>(rect->left);
            bits += static_cast<size_t>(row) * m_Pitch + static_cast<size_t>(column) * m_UnitBytes;
        }
        locked->pBits = bits;
        locked->Pitch = static_cast<INT>(m_Pitch);
        return D3D_OK;
    }
    HRESULT __stdcall UnlockRect() override { return D3D_OK; }
    HRESULT __stdcall GetDC(HDC*) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall ReleaseDC(HDC) override { return D3DERR_INVALIDCALL; }

    uint8_t* Bits() {
        if (m_Memory.empty()) {
            m_Memory.assign(static_cast<size_t>(m_Pitch) * m_Rows, 0);
        }
        return m_Memory.data();
    }
    const D3DSURFACE_DESC& Desc() const { return m_Desc; }
    size_t ByteSize() const { return static_cast<size_t>(m_Pitch) * m_Rows; }

    // Copies the pixels of another surface of the same size and format (GetRenderTargetData).
    void CopyFrom(NullSurface& source) {
        if (source.ByteSize() == ByteSize()) {
            std::memcpy(Bits(), source.Bits(), ByteSize());
        }
    }

private:
    IUnknown* m_Container;
    D3DSURFACE_DESC m_Desc = {};
    UINT m_UnitBytes = 4;
    bool m_BlockCompressed = false;
    UINT m_Pitch = 0;
    UINT m_Rows = 0;
    std::vector<uint8_t> m_Memory;
};

UINT MipLevelCount(UINT width, UINT height, UINT levels) {
    UINT full = 1;
    UINT size = (width > height) ? width : height;
    while (size > 1) {
        size >>= 1;
        ++full;
    }
    return (levels == 0 || levels > full) ? full : levels;
}

// IDirect3DBaseTexture9 for textures and cube textures.
template <class Base>
class NullBaseTexture : public NullResource<Base> {
public:
    NullBaseTexture(NullDevice* device, D3DRESOURCETYPE type, UINT levels)
        : NullResource<Base>(device, type), m_Levels(levels) {}

    HRESULT __stdcall QueryInterface(REFIID riid, void** out) override {
        if (out && riid == __uuidof(IDirect3DBaseTexture9)) {
            *out = static_cast<Base*>(this);
            this->AddRef();
            return S_OK;
        }
        return NullResource<Base>::QueryInterface(riid, out);
    }

    DWORD __stdcall SetLOD(DWORD lod) override {
        const DWORD old = m_Lod;
        m_Lod = lod;
        return old;
    }
    DWORD __stdcall GetLOD() override { return m_Lod; }
    DWORD __stdcall GetLevelCount() override { return m_Levels; }
    HRESULT __stdcall SetAutoGenFilterType(D3DTEXTUREFILTERTYPE filter) override {
        m_AutoGenFilter = filter;
        return D3D_OK;
    }
    D3DTEXTUREFILTERTYPE __stdcall GetAutoGenFilterType() override { return m_AutoGenFilter; }
    void __stdcall GenerateMipSubLevels() override {}

protected:
    UINT m_Levels;
    DWORD m_Lod = 0;
    D3DTEXTUREFILTERTYPE m_AutoGenFilter = D3DTEXF_LINEAR;
};

class NullTexture final : public NullBaseTexture<IDirect3DTexture9> {
public:
    NullTexture(NullDevice* device, UINT width, UINT height, UINT levels, DWORD usage,
                D3DFORMAT format, D3DPOOL pool)
        : NullBaseTexture(device, D3DRTYPE_TEXTURE, MipLevelCount(width, height, levels)) {
        if ((usage & D3DUSAGE_AUTOGENMIPMAP) != 0) {
            m_Levels = 1;
        }
        for (UINT level = 0; level < m_Levels; ++level) {
            const UINT w = (width >> level) ? (width >> level) : 1;
            const UINT h = (height >> level) ? (height >> level) : 1;
            m_Surfaces.push_back(new NullSurface(device, w, h, format, usage, pool, this));
        }
    }
    ~NullTexture() override {
        for (NullSurface* surface : m_Surfaces) {
            delete surface;
        }
    }

    HRESULT __stdcall GetLevelDesc(UINT level, D3DSURFACE_DESC* desc) override {
        if (level >= m_Levels || !desc) {
            return D3DERR_INVALIDCALL;
        }
        *desc = m_Surfaces[level]->Desc();
        return D3D_OK;
    }
    HRESULT __stdcall GetSurfaceLevel(UINT level, IDirect3DSurface9** surface) override {
        if (level >= m_Levels || !surface) {
            return D3DERR_INVALIDCALL;
        }
        *surface = m_Surfaces[level];
        AddRef();
        return D3D_OK;
    }
    HRESULT __stdcall LockRect(UINT level, D3DLOCKED_RECT* locked, const RECT* rect,
                               DWORD flags) override {
        if (level >= m_Levels) {
            return D3DERR_INVALIDCALL;
        }
        return m_Surfaces[level]->LockRect(locked, rect, flags);
    }
    HRESULT __stdcall UnlockRect(UINT level) override {
        return level < m_Levels ? D3D_OK : D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall AddDirtyRect(const RECT*) override { return D3D_OK; }

private:
    std::vector<NullSurface*> m_Surfaces;
};

class NullCubeTexture final : public NullBaseTexture<IDirect3DCubeTexture9> {
public:
    NullCubeTexture(NullDevice* device, UINT edge, UINT levels, DWORD usage, D3DFORMAT format,
                    D3DPOOL pool)
        : NullBaseTexture(device, D3DRTYPE_CUBETEXTURE, MipLevelCount(edge, edge, levels)) {
        if ((usage & D3DUSAGE_AUTOGENMIPMAP) != 0) {
            m_Levels = 1;
        }
        for (UINT face = 0; face < 6; ++face) {
            for (UINT level = 0; level < m_Levels; ++level) {
                const UINT e = (edge >> level) ? (edge >> level) : 1;
                m_Surfaces.push_back(new NullSurface(device, e, e, format, usage, pool, this));
            }
        }
    }
    ~NullCubeTexture() override {
        for (NullSurface* surface : m_Surfaces) {
            delete surface;
        }
    }

    HRESULT __stdcall GetLevelDesc(UINT level, D3DSURFACE_DESC* desc) override {
        if (level >= m_Levels || !desc) {
            return D3DERR_INVALIDCALL;
        }
        *desc = m_Surfaces[level]->Desc();
        return D3D_OK;
    }
    HRESULT __stdcall GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level,
                                        IDirect3DSurface9** surface) override {
        NullSurface* found = Find(face, level);
        if (!found || !surface) {
            return D3DERR_INVALIDCALL;
        }
        *surface = found;
        AddRef();
        return D3D_OK;
    }
    HRESULT __stdcall LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT* locked,
                               const RECT* rect, DWORD flags) override {
        NullSurface* found = Find(face, level);
        return found ? found->LockRect(locked, rect, flags) : D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall UnlockRect(D3DCUBEMAP_FACES face, UINT level) override {
        return Find(face, level) ? D3D_OK : D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall AddDirtyRect(D3DCUBEMAP_FACES, const RECT*) override { return D3D_OK; }

private:
    NullSurface* Find(D3DCUBEMAP_FACES face, UINT level) {
        const UINT faceIndex = static_cast<UINT>(face);
        if (faceIndex >= 6 || level >= m_Levels) {
            return nullptr;
        }
        return m_Surfaces[faceIndex * m_Levels + level];
    }

    std::vector<NullSurface*> m_Surfaces;
};

// Vertex and index buffers: system memory of the requested length.
template <class Base, class Desc>
class NullBuffer final : public NullResource<Base> {
public:
    NullBuffer(NullDevice* device, D3DRESOURCETYPE type, const Desc& desc)
        : NullResource<Base>(device, type), m_Desc(desc), m_Memory(desc.Size ? desc.Size : 1, 0) {}

    HRESULT __stdcall Lock(UINT offset, UINT size, void** data, DWORD) override {
        if (!data || offset > m_Desc.Size) {
            return D3DERR_INVALIDCALL;
        }
        (void)size;
        *data = m_Memory.data() + offset;
        return D3D_OK;
    }
    HRESULT __stdcall Unlock() override { return D3D_OK; }
    HRESULT __stdcall GetDesc(Desc* desc) override {
        if (!desc) {
            return D3DERR_INVALIDCALL;
        }
        *desc = m_Desc;
        return D3D_OK;
    }

private:
    Desc m_Desc;
    std::vector<uint8_t> m_Memory;
};

using NullVertexBuffer = NullBuffer<IDirect3DVertexBuffer9, D3DVERTEXBUFFER_DESC>;
using NullIndexBuffer = NullBuffer<IDirect3DIndexBuffer9, D3DINDEXBUFFER_DESC>;

// Replaces the object a slot holds, keeping the reference counts as D3D9 does.
template <class T>
void AssignRef(T*& slot, T* value) {
    if (value) {
        value->AddRef();
    }
    if (slot) {
        slot->Release();
    }
    slot = value;
}

template <class T>
HRESULT ReturnRef(T* value, T** out) {
    if (!out) {
        return D3DERR_INVALIDCALL;
    }
    *out = value;
    if (value) {
        value->AddRef();
        return D3D_OK;
    }
    return D3DERR_NOTFOUND;
}

// ---------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------

class NullDevice final : public IDirect3DDevice9 {
public:
    NullDevice(IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type, HWND focus, DWORD flags,
               const D3DPRESENT_PARAMETERS& params)
        : m_D3D(d3d) {
        m_D3D->AddRef();
        m_Creation.AdapterOrdinal = adapter;
        m_Creation.DeviceType = type;
        m_Creation.hFocusWindow = focus;
        m_Creation.BehaviorFlags = flags;
        m_SoftwareVertexProcessing = (flags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0;
        QueryPerformanceFrequency(&m_Frequency);
        std::memset(m_RenderStates, 0, sizeof(m_RenderStates));
        std::memset(m_StageStates, 0, sizeof(m_StageStates));
        std::memset(m_SamplerStates, 0, sizeof(m_SamplerStates));
        std::memset(m_Transforms, 0, sizeof(m_Transforms));
        std::memset(&m_Material, 0, sizeof(m_Material));
        for (WORD i = 0; i < 256; ++i) {
            const WORD value = static_cast<WORD>(i * 257);
            m_Gamma.red[i] = value;
            m_Gamma.green[i] = value;
            m_Gamma.blue[i] = value;
        }
        ApplyPresentParameters(params);
    }
    ~NullDevice() {
        for (IDirect3DBaseTexture9*& texture : m_Textures) {
            AssignRef<IDirect3DBaseTexture9>(texture, nullptr);
        }
        for (IDirect3DVertexBuffer9*& stream : m_Streams) {
            AssignRef<IDirect3DVertexBuffer9>(stream, nullptr);
        }
        AssignRef<IDirect3DIndexBuffer9>(m_Indices, nullptr);
        for (IDirect3DSurface9*& target : m_RenderTargets) {
            AssignRef<IDirect3DSurface9>(target, nullptr);
        }
        AssignRef<IDirect3DSurface9>(m_DepthStencil, nullptr);
        ReleaseSwapChainSurfaces();
        m_D3D->Release();
    }

    // IUnknown
    HRESULT __stdcall QueryInterface(REFIID riid, void** out) override {
        if (!out) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == __uuidof(IDirect3DDevice9)) {
            *out = static_cast<IDirect3DDevice9*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_RefCount)); }
    ULONG __stdcall Release() override {
        const LONG count = InterlockedDecrement(&m_RefCount);
        if (count == 0) {
            delete this;
        }
        return static_cast<ULONG>(count);
    }

    // Device state and swap chain
    HRESULT __stdcall TestCooperativeLevel() override { return D3D_OK; }
    UINT __stdcall GetAvailableTextureMem() override { return kTextureMemory; }
    HRESULT __stdcall EvictManagedResources() override { return D3D_OK; }
    HRESULT __stdcall GetDirect3D(IDirect3D9** d3d) override { return ReturnRef(m_D3D, d3d); }
    HRESULT __stdcall GetDeviceCaps(D3DCAPS9* caps) override {
        if (!caps) {
            return D3DERR_INVALIDCALL;
        }
        FillCaps(*caps);
        return D3D_OK;
    }
    HRESULT __stdcall GetDisplayMode(UINT, D3DDISPLAYMODE* mode) override {
        if (!mode) {
            return D3DERR_INVALIDCALL;
        }
        *mode = DesktopMode();
        if (!m_Params.Windowed) {
            mode->Width = m_Params.BackBufferWidth;
            mode->Height = m_Params.BackBufferHeight;
        }
        return D3D_OK;
    }
    HRESULT __stdcall GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* params) override {
        if (!params) {
            return D3DERR_INVALIDCALL;
        }
        *params = m_Creation;
        return D3D_OK;
    }
    HRESULT __stdcall SetCursorProperties(UINT, UINT, IDirect3DSurface9*) override { return D3D_OK; }
    void __stdcall SetCursorPosition(int, int, DWORD) override {}
    BOOL __stdcall ShowCursor(BOOL show) override {
        const BOOL old = m_CursorShown;
        m_CursorShown = show;
        return old;
    }
    HRESULT __stdcall CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9** chain) override {
        if (chain) {
            *chain = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall GetSwapChain(UINT, IDirect3DSwapChain9** chain) override {
        if (chain) {
            *chain = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    UINT __stdcall GetNumberOfSwapChains() override { return 1; }
    HRESULT __stdcall Reset(D3DPRESENT_PARAMETERS* params) override {
        if (!params) {
            return D3DERR_INVALIDCALL;
        }
        for (IDirect3DSurface9*& target : m_RenderTargets) {
            AssignRef<IDirect3DSurface9>(target, nullptr);
        }
        AssignRef<IDirect3DSurface9>(m_DepthStencil, nullptr);
        ReleaseSwapChainSurfaces();
        ApplyPresentParameters(*params);
        return D3D_OK;
    }
    HRESULT __stdcall Present(const RECT*, const RECT*, HWND, const RGNDATA*) override {
        WaitForNextTick();
        return D3D_OK;
    }
    HRESULT __stdcall GetBackBuffer(UINT, UINT index, D3DBACKBUFFER_TYPE,
                                    IDirect3DSurface9** surface) override {
        if (index != 0) {
            return D3DERR_INVALIDCALL;
        }
        return ReturnRef<IDirect3DSurface9>(m_BackBuffer, surface);
    }
    HRESULT __stdcall GetRasterStatus(UINT, D3DRASTER_STATUS* status) override {
        if (!status) {
            return D3DERR_INVALIDCALL;
        }
        status->InVBlank = TRUE;
        status->ScanLine = 0;
        return D3D_OK;
    }
    HRESULT __stdcall SetDialogBoxMode(BOOL) override { return D3D_OK; }
    void __stdcall SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP* ramp) override {
        if (ramp) {
            m_Gamma = *ramp;
        }
    }
    void __stdcall GetGammaRamp(UINT, D3DGAMMARAMP* ramp) override {
        if (ramp) {
            *ramp = m_Gamma;
        }
    }

    // Resource creation
    HRESULT __stdcall CreateTexture(UINT width, UINT height, UINT levels, DWORD usage,
                                    D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9** texture,
                                    HANDLE*) override {
        if (!texture || width == 0 || height == 0) {
            return D3DERR_INVALIDCALL;
        }
        *texture = new NullTexture(this, width, height, levels, usage, format, pool);
        return D3D_OK;
    }
    HRESULT __stdcall CreateVolumeTexture(UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL,
                                          IDirect3DVolumeTexture9** texture, HANDLE*) override {
        if (texture) {
            *texture = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format,
                                        D3DPOOL pool, IDirect3DCubeTexture9** texture,
                                        HANDLE*) override {
        if (!texture || edge == 0) {
            return D3DERR_INVALIDCALL;
        }
        *texture = new NullCubeTexture(this, edge, levels, usage, format, pool);
        return D3D_OK;
    }
    HRESULT __stdcall CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool,
                                         IDirect3DVertexBuffer9** buffer, HANDLE*) override {
        if (!buffer || length == 0) {
            return D3DERR_INVALIDCALL;
        }
        D3DVERTEXBUFFER_DESC desc = {};
        desc.Format = D3DFMT_VERTEXDATA;
        desc.Type = D3DRTYPE_VERTEXBUFFER;
        desc.Usage = usage;
        desc.Pool = pool;
        desc.Size = length;
        desc.FVF = fvf;
        *buffer = new NullVertexBuffer(this, D3DRTYPE_VERTEXBUFFER, desc);
        return D3D_OK;
    }
    HRESULT __stdcall CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                                        IDirect3DIndexBuffer9** buffer, HANDLE*) override {
        if (!buffer || length == 0) {
            return D3DERR_INVALIDCALL;
        }
        D3DINDEXBUFFER_DESC desc = {};
        desc.Format = format;
        desc.Type = D3DRTYPE_INDEXBUFFER;
        desc.Usage = usage;
        desc.Pool = pool;
        desc.Size = length;
        *buffer = new NullIndexBuffer(this, D3DRTYPE_INDEXBUFFER, desc);
        return D3D_OK;
    }
    HRESULT __stdcall CreateRenderTarget(UINT width, UINT height, D3DFORMAT format,
                                         D3DMULTISAMPLE_TYPE, DWORD, BOOL,
                                         IDirect3DSurface9** surface, HANDLE*) override {
        return NewSurface(width, height, format, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, surface);
    }
    HRESULT __stdcall CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format,
                                                D3DMULTISAMPLE_TYPE, DWORD, BOOL,
                                                IDirect3DSurface9** surface, HANDLE*) override {
        return NewSurface(width, height, format, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, surface);
    }
    HRESULT __stdcall UpdateSurface(IDirect3DSurface9*, const RECT*, IDirect3DSurface9*,
                                    const POINT*) override {
        return D3D_OK;
    }
    HRESULT __stdcall UpdateTexture(IDirect3DBaseTexture9*, IDirect3DBaseTexture9*) override {
        return D3D_OK;
    }
    HRESULT __stdcall GetRenderTargetData(IDirect3DSurface9* target, IDirect3DSurface9* dest) override {
        if (!target || !dest) {
            return D3DERR_INVALIDCALL;
        }
        static_cast<NullSurface*>(dest)->CopyFrom(*static_cast<NullSurface*>(target));
        return D3D_OK;
    }
    HRESULT __stdcall GetFrontBufferData(UINT, IDirect3DSurface9* dest) override {
        return dest ? D3D_OK : D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall StretchRect(IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*,
                                  D3DTEXTUREFILTERTYPE) override {
        return D3D_OK;
    }
    HRESULT __stdcall ColorFill(IDirect3DSurface9*, const RECT*, D3DCOLOR) override { return D3D_OK; }
    HRESULT __stdcall CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format,
                                                  D3DPOOL pool, IDirect3DSurface9** surface,
                                                  HANDLE*) override {
        return NewSurface(width, height, format, 0, pool, surface);
    }

    // Render targets and scene
    HRESULT __stdcall SetRenderTarget(DWORD index, IDirect3DSurface9* surface) override {
        if (index >= 4 || (index == 0 && !surface)) {
            return D3DERR_INVALIDCALL;
        }
        AssignRef(m_RenderTargets[index], surface);
        return D3D_OK;
    }
    HRESULT __stdcall GetRenderTarget(DWORD index, IDirect3DSurface9** surface) override {
        if (index >= 4) {
            return D3DERR_INVALIDCALL;
        }
        return ReturnRef(m_RenderTargets[index], surface);
    }
    HRESULT __stdcall SetDepthStencilSurface(IDirect3DSurface9* surface) override {
        AssignRef(m_DepthStencil, surface);
        return D3D_OK;
    }
    HRESULT __stdcall GetDepthStencilSurface(IDirect3DSurface9** surface) override {
        return ReturnRef(m_DepthStencil, surface);
    }
    HRESULT __stdcall BeginScene() override {
        if (m_InScene) {
            return D3DERR_INVALIDCALL;
        }
        m_InScene = true;
        return D3D_OK;
    }
    HRESULT __stdcall EndScene() override {
        if (!m_InScene) {
            return D3DERR_INVALIDCALL;
        }
        m_InScene = false;
        return D3D_OK;
    }
    HRESULT __stdcall Clear(DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD) override {
        return D3D_OK;
    }

    // Fixed-function state
    HRESULT __stdcall SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override {
        const UINT index = static_cast<UINT>(state);
        if (index >= kTransformSlots || !matrix) {
            return D3DERR_INVALIDCALL;
        }
        m_Transforms[index] = *matrix;
        return D3D_OK;
    }
    HRESULT __stdcall GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX* matrix) override {
        const UINT index = static_cast<UINT>(state);
        if (index >= kTransformSlots || !matrix) {
            return D3DERR_INVALIDCALL;
        }
        *matrix = m_Transforms[index];
        return D3D_OK;
    }
    HRESULT __stdcall MultiplyTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override {
        const UINT index = static_cast<UINT>(state);
        if (index >= kTransformSlots || !matrix) {
            return D3DERR_INVALIDCALL;
        }
        D3DMATRIX product = {};
        const D3DMATRIX& a = *matrix;
        const D3DMATRIX& b = m_Transforms[index];
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    sum += a.m[row][k] * b.m[k][col];
                }
                product.m[row][col] = sum;
            }
        }
        m_Transforms[index] = product;
        return D3D_OK;
    }
    HRESULT __stdcall SetViewport(const D3DVIEWPORT9* viewport) override {
        if (!viewport) {
            return D3DERR_INVALIDCALL;
        }
        m_Viewport = *viewport;
        return D3D_OK;
    }
    HRESULT __stdcall GetViewport(D3DVIEWPORT9* viewport) override {
        if (!viewport) {
            return D3DERR_INVALIDCALL;
        }
        *viewport = m_Viewport;
        return D3D_OK;
    }
    HRESULT __stdcall SetMaterial(const D3DMATERIAL9* material) override {
        if (!material) {
            return D3DERR_INVALIDCALL;
        }
        m_Material = *material;
        return D3D_OK;
    }
    HRESULT __stdcall GetMaterial(D3DMATERIAL9* material) override {
        if (!material) {
            return D3DERR_INVALIDCALL;
        }
        *material = m_Material;
        return D3D_OK;
    }
    HRESULT __stdcall SetLight(DWORD index, const D3DLIGHT9* light) override {
        if (!light) {
            return D3DERR_INVALIDCALL;
        }
        m_Lights[index].light = *light;
        return D3D_OK;
    }
    HRESULT __stdcall GetLight(DWORD index, D3DLIGHT9* light) override {
        auto it = m_Lights.find(index);
        if (!light || it == m_Lights.end()) {
            return D3DERR_INVALIDCALL;
        }
        *light = it->second.light;
        return D3D_OK;
    }
    HRESULT __stdcall LightEnable(DWORD index, BOOL enable) override {
        LightSlot& slot = m_Lights[index];
        if (!slot.defined) {
            slot.defined = true;
            slot.light.Type = D3DLIGHT_DIRECTIONAL;
            slot.light.Diffuse.r = slot.light.Diffuse.g = slot.light.Diffuse.b = 1.0f;
            slot.light.Direction.z = 1.0f;
        }
        slot.enabled = enable;
        return D3D_OK;
    }
    HRESULT __stdcall GetLightEnable(DWORD index, BOOL* enable) override {
        auto it = m_Lights.find(index);
        if (!enable || it == m_Lights.end()) {
            return D3DERR_INVALIDCALL;
        }
        *enable = it->second.enabled;
        return D3D_OK;
    }
    HRESULT __stdcall SetClipPlane(DWORD index, const float* plane) override {
        if (index >= 6 || !plane) {
            return D3DERR_INVALIDCALL;
        }
        std::memcpy(m_ClipPlanes[index], plane, sizeof(m_ClipPlanes[index]));
        return D3D_OK;
    }
    HRESULT __stdcall GetClipPlane(DWORD index, float* plane) override {
        if (index >= 6 || !plane) {
            return D3DERR_INVALIDCALL;
        }
        std::memcpy(plane, m_ClipPlanes[index], sizeof(m_ClipPlanes[index]));
        return D3D_OK;
    }
    HRESULT __stdcall SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override {
        const UINT index = static_cast<UINT>(state);
        if (index < kRenderStates) {
            m_RenderStates[index] = value;
        }
        return D3D_OK;
    }
    HRESULT __stdcall GetRenderState(D3DRENDERSTATETYPE state, DWORD* value) override {
        const UINT index = static_cast<UINT>(state);
        if (index >= kRenderStates || !value) {
            return D3DERR_INVALIDCALL;
        }
        *value = m_RenderStates[index];
        return D3D_OK;
    }
    HRESULT __stdcall CreateStateBlock(D3DSTATEBLOCKTYPE, IDirect3DStateBlock9** block) override {
        if (block) {
            *block = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall BeginStateBlock() override { return D3DERR_NOTAVAILABLE; }
    HRESULT __stdcall EndStateBlock(IDirect3DStateBlock9** block) override {
        if (block) {
            *block = nullptr;
        }
        return D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall SetClipStatus(const D3DCLIPSTATUS9* status) override {
        if (!status) {
            return D3DERR_INVALIDCALL;
        }
        m_ClipStatus = *status;
        return D3D_OK;
    }
    HRESULT __stdcall GetClipStatus(D3DCLIPSTATUS9* status) override {
        if (!status) {
            return D3DERR_INVALIDCALL;
        }
        *status = m_ClipStatus;
        return D3D_OK;
    }
    HRESULT __stdcall GetTexture(DWORD stage, IDirect3DBaseTexture9** texture) override {
        if (stage >= kSamplers || !texture) {
            return D3DERR_INVALIDCALL;
        }
        *texture = m_Textures[stage];
        if (*texture) {
            (*texture)->AddRef();
        }
        return D3D_OK;
    }
    HRESULT __stdcall SetTexture(DWORD stage, IDirect3DBaseTexture9* texture) override {
        if (stage >= kSamplers) {
            return D3DERR_INVALIDCALL;
        }
        AssignRef(m_Textures[stage], texture);
        return D3D_OK;
    }
    HRESULT __stdcall GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type,
                                           DWORD* value) override {
        if (stage >= kStages || static_cast<UINT>(type) >= kStageStates || !value) {
            return D3DERR_INVALIDCALL;
        }
        *value = m_StageStates[stage][type];
        return D3D_OK;
    }
    HRESULT __stdcall SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type,
                                           DWORD value) override {
        if (stage >= kStages || static_cast<UINT>(type) >= kStageStates) {
            return D3DERR_INVALIDCALL;
        }
        m_StageStates[stage][type] = value;
        return D3D_OK;
    }
    HRESULT __stdcall GetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD* value) override {
        if (sampler >= kSamplers || static_cast<UINT>(type) >= kSamplerStates || !value) {
            return D3DERR_INVALIDCALL;
        }
        *value = m_SamplerStates[sampler][type];
        return D3D_OK;
    }
    HRESULT __stdcall SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) override {
        if (sampler >= kSamplers || static_cast<UINT>(type) >= kSamplerStates) {
            return D3DERR_INVALIDCALL;
        }
        m_SamplerStates[sampler][type] = value;
        return D3D_OK;
    }
    HRESULT __stdcall ValidateDevice(DWORD* passes) override {
        if (passes) {
            *passes = 1;
        }
        return D3D_OK;
    }
    HRESULT __stdcall SetPaletteEntries(UINT, const PALETTEENTRY*) override { return D3D_OK; }
    HRESULT __stdcall GetPaletteEntries(UINT, PALETTEENTRY*) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall SetCurrentTexturePalette(UINT palette) override {
        m_Palette = palette;
        return D3D_OK;
    }
    HRESULT __stdcall GetCurrentTexturePalette(UINT* palette) override {
        if (!palette) {
            return D3DERR_INVALIDCALL;
        }
        *palette = m_Palette;
        return D3D_OK;
    }
    HRESULT __stdcall SetScissorRect(const RECT* rect) override {
        if (!rect) {
            return D3DERR_INVALIDCALL;
        }
        m_Scissor = *rect;
        return D3D_OK;
    }
    HRESULT __stdcall GetScissorRect(RECT* rect) override {
        if (!rect) {
            return D3DERR_INVALIDCALL;
        }
        *rect = m_Scissor;
        return D3D_OK;
    }
    HRESULT __stdcall SetSoftwareVertexProcessing(BOOL software) override {
        m_SoftwareVertexProcessing = software != FALSE;
        return D3D_OK;
    }
    BOOL __stdcall GetSoftwareVertexProcessing() override { return m_SoftwareVertexProcessing ? TRUE : FALSE; }
    HRESULT __stdcall SetNPatchMode(float segments) override {
        m_NPatchSegments = segments;
        return D3D_OK;
    }
    float __stdcall GetNPatchMode() override { return m_NPatchSegments; }

    // Drawing: accepted, nothing is rasterised.
    HRESULT __stdcall DrawPrimitive(D3DPRIMITIVETYPE, UINT, UINT) override { return D3D_OK; }
    HRESULT __stdcall DrawIndexedPrimitive(D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT) override {
        return D3D_OK;
    }
    HRESULT __stdcall DrawPrimitiveUP(D3DPRIMITIVETYPE, UINT, const void*, UINT) override {
        return D3D_OK;
    }
    HRESULT __stdcall DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*,
                                             D3DFORMAT, const void*, UINT) override {
        return D3D_OK;
    }
    HRESULT __stdcall ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9*,
                                      IDirect3DVertexDeclaration9*, DWORD) override {
        return D3D_OK;
    }

    // Declarations and shaders: not used by RP9.dll; creation reports them unavailable.
    HRESULT __stdcall CreateVertexDeclaration(const D3DVERTEXELEMENT9*,
                                              IDirect3DVertexDeclaration9** decl) override {
        if (decl) {
            *decl = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall SetVertexDeclaration(IDirect3DVertexDeclaration9*) override { return D3D_OK; }
    HRESULT __stdcall GetVertexDeclaration(IDirect3DVertexDeclaration9** decl) override {
        if (!decl) {
            return D3DERR_INVALIDCALL;
        }
        *decl = nullptr;
        return D3D_OK;
    }
    HRESULT __stdcall SetFVF(DWORD fvf) override {
        m_Fvf = fvf;
        return D3D_OK;
    }
    HRESULT __stdcall GetFVF(DWORD* fvf) override {
        if (!fvf) {
            return D3DERR_INVALIDCALL;
        }
        *fvf = m_Fvf;
        return D3D_OK;
    }
    HRESULT __stdcall CreateVertexShader(const DWORD*, IDirect3DVertexShader9** shader) override {
        if (shader) {
            *shader = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall SetVertexShader(IDirect3DVertexShader9*) override { return D3D_OK; }
    HRESULT __stdcall GetVertexShader(IDirect3DVertexShader9** shader) override {
        if (!shader) {
            return D3DERR_INVALIDCALL;
        }
        *shader = nullptr;
        return D3D_OK;
    }
    HRESULT __stdcall SetVertexShaderConstantF(UINT, const float*, UINT) override { return D3D_OK; }
    HRESULT __stdcall GetVertexShaderConstantF(UINT, float*, UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall SetVertexShaderConstantI(UINT, const int*, UINT) override { return D3D_OK; }
    HRESULT __stdcall GetVertexShaderConstantI(UINT, int*, UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall SetVertexShaderConstantB(UINT, const BOOL*, UINT) override { return D3D_OK; }
    HRESULT __stdcall GetVertexShaderConstantB(UINT, BOOL*, UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall SetStreamSource(UINT stream, IDirect3DVertexBuffer9* buffer, UINT offset,
                                      UINT stride) override {
        if (stream >= kStreams) {
            return D3DERR_INVALIDCALL;
        }
        AssignRef(m_Streams[stream], buffer);
        m_StreamOffsets[stream] = offset;
        m_StreamStrides[stream] = stride;
        return D3D_OK;
    }
    HRESULT __stdcall GetStreamSource(UINT stream, IDirect3DVertexBuffer9** buffer, UINT* offset,
                                      UINT* stride) override {
        if (stream >= kStreams || !buffer || !offset || !stride) {
            return D3DERR_INVALIDCALL;
        }
        *buffer = m_Streams[stream];
        if (*buffer) {
            (*buffer)->AddRef();
        }
        *offset = m_StreamOffsets[stream];
        *stride = m_StreamStrides[stream];
        return D3D_OK;
    }
    HRESULT __stdcall SetStreamSourceFreq(UINT stream, UINT divider) override {
        if (stream >= kStreams) {
            return D3DERR_INVALIDCALL;
        }
        m_StreamFrequencies[stream] = divider;
        return D3D_OK;
    }
    HRESULT __stdcall GetStreamSourceFreq(UINT stream, UINT* divider) override {
        if (stream >= kStreams || !divider) {
            return D3DERR_INVALIDCALL;
        }
        *divider = m_StreamFrequencies[stream];
        return D3D_OK;
    }
    HRESULT __stdcall SetIndices(IDirect3DIndexBuffer9* indices) override {
        AssignRef(m_Indices, indices);
        return D3D_OK;
    }
    HRESULT __stdcall GetIndices(IDirect3DIndexBuffer9** indices) override {
        if (!indices) {
            return D3DERR_INVALIDCALL;
        }
        *indices = m_Indices;
        if (m_Indices) {
            m_Indices->AddRef();
        }
        return D3D_OK;
    }
    HRESULT __stdcall CreatePixelShader(const DWORD*, IDirect3DPixelShader9** shader) override {
        if (shader) {
            *shader = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall SetPixelShader(IDirect3DPixelShader9*) override { return D3D_OK; }
    HRESULT __stdcall GetPixelShader(IDirect3DPixelShader9** shader) override {
        if (!shader) {
            return D3DERR_INVALIDCALL;
        }
        *shader = nullptr;
        return D3D_OK;
    }
    HRESULT __stdcall SetPixelShaderConstantF(UINT, const float*, UINT) override { return D3D_OK; }
    HRESULT __stdcall GetPixelShaderConstantF(UINT, float*, UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall SetPixelShaderConstantI(UINT, const int*, UINT) override { return D3D_OK; }
    HRESULT __stdcall GetPixelShaderConstantI(UINT, int*, UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall SetPixelShaderConstantB(UINT, const BOOL*, UINT) override { return D3D_OK; }
    HRESULT __stdcall GetPixelShaderConstantB(UINT, BOOL*, UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT __stdcall DrawRectPatch(UINT, const float*, const D3DRECTPATCH_INFO*) override { return D3D_OK; }
    HRESULT __stdcall DrawTriPatch(UINT, const float*, const D3DTRIPATCH_INFO*) override { return D3D_OK; }
    HRESULT __stdcall DeletePatch(UINT) override { return D3D_OK; }
    HRESULT __stdcall CreateQuery(D3DQUERYTYPE, IDirect3DQuery9** query) override {
        if (query) {
            *query = nullptr;
        }
        return D3DERR_NOTAVAILABLE;
    }

private:
    static constexpr UINT kTransformSlots = 512;
    static constexpr UINT kRenderStates = 256;
    static constexpr UINT kStages = 8;
    static constexpr UINT kStageStates = 33;
    static constexpr UINT kSamplers = 16;
    static constexpr UINT kSamplerStates = 14;
    static constexpr UINT kStreams = 16;

    struct LightSlot {
        D3DLIGHT9 light = {};
        BOOL enabled = FALSE;
        bool defined = false;
    };

    HRESULT NewSurface(UINT width, UINT height, D3DFORMAT format, DWORD usage, D3DPOOL pool,
                       IDirect3DSurface9** surface) {
        if (!surface || width == 0 || height == 0) {
            return D3DERR_INVALIDCALL;
        }
        *surface = new NullSurface(this, width, height, format, usage, pool, nullptr);
        return D3D_OK;
    }

    // Back buffer and automatic depth buffer for the present parameters; the window size when
    // a windowed back buffer has no size.
    void ApplyPresentParameters(const D3DPRESENT_PARAMETERS& params) {
        m_Params = params;
        if (m_Params.BackBufferWidth == 0 || m_Params.BackBufferHeight == 0) {
            RECT rc = {0, 0, 640, 480};
            HWND window = m_Params.hDeviceWindow ? m_Params.hDeviceWindow : m_Creation.hFocusWindow;
            if (window) {
                GetClientRect(window, &rc);
            }
            m_Params.BackBufferWidth = rc.right > rc.left ? static_cast<UINT>(rc.right - rc.left) : 640;
            m_Params.BackBufferHeight = rc.bottom > rc.top ? static_cast<UINT>(rc.bottom - rc.top) : 480;
        }
        if (m_Params.BackBufferFormat == D3DFMT_UNKNOWN) {
            m_Params.BackBufferFormat = D3DFMT_X8R8G8B8;
        }
        m_BackBuffer = new NullSurface(this, m_Params.BackBufferWidth, m_Params.BackBufferHeight,
                                       m_Params.BackBufferFormat, D3DUSAGE_RENDERTARGET,
                                       D3DPOOL_DEFAULT, nullptr);
        AssignRef<IDirect3DSurface9>(m_RenderTargets[0], m_BackBuffer);
        if (m_Params.EnableAutoDepthStencil) {
            m_AutoDepth = new NullSurface(this, m_Params.BackBufferWidth, m_Params.BackBufferHeight,
                                          m_Params.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL,
                                          D3DPOOL_DEFAULT, nullptr);
            AssignRef<IDirect3DSurface9>(m_DepthStencil, m_AutoDepth);
        }
        m_Viewport.X = 0;
        m_Viewport.Y = 0;
        m_Viewport.Width = m_Params.BackBufferWidth;
        m_Viewport.Height = m_Params.BackBufferHeight;
        m_Viewport.MinZ = 0.0f;
        m_Viewport.MaxZ = 1.0f;
        m_Scissor.left = 0;
        m_Scissor.top = 0;
        m_Scissor.right = static_cast<LONG>(m_Params.BackBufferWidth);
        m_Scissor.bottom = static_cast<LONG>(m_Params.BackBufferHeight);
    }

    void ReleaseSwapChainSurfaces() {
        if (m_BackBuffer) {
            m_BackBuffer->Release();
            m_BackBuffer = nullptr;
        }
        if (m_AutoDepth) {
            m_AutoDepth->Release();
            m_AutoDepth = nullptr;
        }
    }

    // Presents at most once per 60 Hz tick, like a vsynced display.
    void WaitForNextTick() {
        if (!g_PacePresent) {
            return;
        }
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const LONGLONG tick = m_Frequency.QuadPart / 60;
        if (m_NextPresent == 0 || now.QuadPart > m_NextPresent + tick) {
            m_NextPresent = now.QuadPart + tick;
            return;
        }
        while (now.QuadPart < m_NextPresent) {
            const LONGLONG remainingMs = (m_NextPresent - now.QuadPart) * 1000 / m_Frequency.QuadPart;
            Sleep(remainingMs > 1 ? static_cast<DWORD>(remainingMs - 1) : 0);
            QueryPerformanceCounter(&now);
        }
        m_NextPresent += tick;
    }

    volatile LONG m_RefCount = 1;
    IDirect3D9* m_D3D;
    D3DDEVICE_CREATION_PARAMETERS m_Creation = {};
    D3DPRESENT_PARAMETERS m_Params = {};
    NullSurface* m_BackBuffer = nullptr;
    NullSurface* m_AutoDepth = nullptr;
    IDirect3DSurface9* m_RenderTargets[4] = {};
    IDirect3DSurface9* m_DepthStencil = nullptr;
    IDirect3DBaseTexture9* m_Textures[kSamplers] = {};
    IDirect3DVertexBuffer9* m_Streams[kStreams] = {};
    UINT m_StreamOffsets[kStreams] = {};
    UINT m_StreamStrides[kStreams] = {};
    UINT m_StreamFrequencies[kStreams] = {};
    IDirect3DIndexBuffer9* m_Indices = nullptr;
    DWORD m_RenderStates[kRenderStates];
    DWORD m_StageStates[kStages][kStageStates];
    DWORD m_SamplerStates[kSamplers][kSamplerStates];
    D3DMATRIX m_Transforms[kTransformSlots];
    D3DVIEWPORT9 m_Viewport = {};
    D3DMATERIAL9 m_Material;
    std::map<DWORD, LightSlot> m_Lights;
    float m_ClipPlanes[6][4] = {};
    D3DCLIPSTATUS9 m_ClipStatus = {};
    D3DGAMMARAMP m_Gamma = {};
    RECT m_Scissor = {};
    DWORD m_Fvf = 0;
    UINT m_Palette = 0;
    float m_NPatchSegments = 0.0f;
    bool m_SoftwareVertexProcessing = false;
    bool m_InScene = false;
    BOOL m_CursorShown = FALSE;
    LARGE_INTEGER m_Frequency = {};
    LONGLONG m_NextPresent = 0;
};

template <class Base>
HRESULT __stdcall NullResource<Base>::GetDevice(IDirect3DDevice9** device) {
    if (!device) {
        return D3DERR_INVALIDCALL;
    }
    *device = m_Device;
    m_Device->AddRef();
    return D3D_OK;
}

// ---------------------------------------------------------------------------
// IDirect3D9
// ---------------------------------------------------------------------------

class NullDirect3D9 final : public IDirect3D9 {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, void** out) override {
        if (!out) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == __uuidof(IDirect3D9)) {
            *out = static_cast<IDirect3D9*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_RefCount)); }
    ULONG __stdcall Release() override {
        const LONG count = InterlockedDecrement(&m_RefCount);
        if (count == 0) {
            delete this;
        }
        return static_cast<ULONG>(count);
    }

    HRESULT __stdcall RegisterSoftwareDevice(void*) override { return D3DERR_NOTAVAILABLE; }
    UINT __stdcall GetAdapterCount() override { return 1; }
    HRESULT __stdcall GetAdapterIdentifier(UINT adapter, DWORD, D3DADAPTER_IDENTIFIER9* ident) override {
        if (adapter != 0 || !ident) {
            return D3DERR_INVALIDCALL;
        }
        std::memset(ident, 0, sizeof(*ident));
        std::strcpy(ident->Driver, "fl_probe_null_d3d9");
        std::strcpy(ident->Description, "fl_probe null device (no display adapter)");
        std::strcpy(ident->DeviceName, "\\\\.\\DISPLAY1");
        ident->WHQLLevel = 1;
        return D3D_OK;
    }
    UINT __stdcall GetAdapterModeCount(UINT adapter, D3DFORMAT format) override {
        return (adapter == 0 && format == D3DFMT_X8R8G8B8) ? kModeCount : 0;
    }
    HRESULT __stdcall EnumAdapterModes(UINT adapter, D3DFORMAT format, UINT index,
                                       D3DDISPLAYMODE* mode) override {
        if (adapter != 0 || format != D3DFMT_X8R8G8B8 || index >= kModeCount || !mode) {
            return D3DERR_INVALIDCALL;
        }
        mode->Width = kModes[index].width;
        mode->Height = kModes[index].height;
        mode->RefreshRate = 60;
        mode->Format = D3DFMT_X8R8G8B8;
        return D3D_OK;
    }
    HRESULT __stdcall GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE* mode) override {
        if (adapter != 0 || !mode) {
            return D3DERR_INVALIDCALL;
        }
        *mode = DesktopMode();
        return D3D_OK;
    }
    HRESULT __stdcall CheckDeviceType(UINT adapter, D3DDEVTYPE type, D3DFORMAT, D3DFORMAT,
                                      BOOL) override {
        return (adapter == 0 && type == D3DDEVTYPE_HAL) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall CheckDeviceFormat(UINT adapter, D3DDEVTYPE, D3DFORMAT, DWORD,
                                        D3DRESOURCETYPE, D3DFORMAT format) override {
        if (adapter != 0) {
            return D3DERR_INVALIDCALL;
        }
        return IsSupportedFormat(format) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE, D3DFORMAT, BOOL,
                                                 D3DMULTISAMPLE_TYPE type, DWORD* quality) override {
        if (adapter != 0) {
            return D3DERR_INVALIDCALL;
        }
        if (quality) {
            *quality = 1;
        }
        return type == D3DMULTISAMPLE_NONE ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT __stdcall CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE, D3DFORMAT, D3DFORMAT,
                                             D3DFORMAT) override {
        return adapter == 0 ? D3D_OK : D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall CheckDeviceFormatConversion(UINT adapter, D3DDEVTYPE, D3DFORMAT,
                                                  D3DFORMAT) override {
        return adapter == 0 ? D3D_OK : D3DERR_INVALIDCALL;
    }
    HRESULT __stdcall GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS9* caps) override {
        if (adapter != 0 || !caps) {
            return D3DERR_INVALIDCALL;
        }
        if (type != D3DDEVTYPE_HAL) {
            return D3DERR_NOTAVAILABLE;
        }
        FillCaps(*caps);
        return D3D_OK;
    }
    HMONITOR __stdcall GetAdapterMonitor(UINT adapter) override {
        if (adapter != 0) {
            return nullptr;
        }
        const POINT origin = {0, 0};
        return MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    }
    HRESULT __stdcall CreateDevice(UINT adapter, D3DDEVTYPE type, HWND focus, DWORD flags,
                                   D3DPRESENT_PARAMETERS* params, IDirect3DDevice9** device) override {
        if (adapter != 0 || !params || !device) {
            return D3DERR_INVALIDCALL;
        }
        if (type != D3DDEVTYPE_HAL) {
            return D3DERR_NOTAVAILABLE;
        }
        *device = new NullDevice(this, adapter, type, focus, flags, *params);
        return D3D_OK;
    }

private:
    volatile LONG m_RefCount = 1;
};

}  // namespace nulld3d9

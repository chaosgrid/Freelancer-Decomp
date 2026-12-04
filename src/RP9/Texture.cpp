// CDirectX9's texture slots: creation, locking, level data and blits, the render target,
// the texture-stage states, transforms and bindings, the screen shot, and texture and
// cube-map loading from files.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp and dx8_texture.h.

#include "RP9Internal.h"
#include "ReadFile/ReadFile.h"
#include "Render/Slots.h"
#include "Image.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// IRPTexture::GetImageInfo hands the caller's D3DX 8.1 D3DXIMAGE_INFO (d3dx8tex.h: Width, Height,
// Depth, MipLevels, Format, ResourceType, ImageFileFormat) to Rp9GetImageInfoFromMemory, whose
// record has the same tag and the same seven dwords; D3DXIFF_DDS is 4 in both (Shading's
// load_dds_mips tests it).
static_assert(sizeof(_D3DXIMAGE_INFO) == 0x1C, "D3DX9 D3DXIMAGE_INFO is the D3DX8 7-dword record");

static_assert(offsetof(_D3DXIMAGE_INFO, Format) == 0x10, "D3DXIMAGE_INFO Format");

static_assert(offsetof(_D3DXIMAGE_INFO, ResourceType) == 0x14, "D3DXIMAGE_INFO ResourceType");

static_assert(offsetof(_D3DXIMAGE_INFO, ImageFileFormat) == 0x18, "D3DXIMAGE_INFO ImageFileFormat");

static_assert(D3DXIFF_DDS == 4 && D3DXIFF_DIB == 6, "D3DXIMAGE_FILEFORMAT ids 0..6 match D3DX8");

// Helpers local to this file.
namespace
{
    // __FILE__ string pushed by the retail FDUMP sites (read from rp8.dll .data).
    const char g_SrcDx8Texture[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_texture.h";

    // FUN_06d0e3d9: dword0 = IDirect3DTexture9* (or cube); dword1 0=2D, 1=cube.
    struct Rp9TextureHandle
    {
        union
        {
            IDirect3DTexture9* texture;         // Extra == 0
            IDirect3DCubeTexture9* cubeTexture; // Extra == 1
        };
        unsigned long extra;
    };

    bool TextureGetDesc(Rp9TextureHandle* handle, UINT level, D3DSURFACE_DESC* desc)
    {
        IDirect3DTexture9* texture = handle->extra != 0 ? nullptr : handle->texture;
        if (texture != nullptr)
        {
            const HRESULT hr = texture->GetLevelDesc(level, desc);
            if (hr < 0)
            {
                FdumpHr("get_desc: %s", hr, 0xe3, g_SrcDx8Texture);
                return false;
            }
            return true;
        }
        IDirect3DCubeTexture9* cube = handle->extra == 1 ? handle->cubeTexture : nullptr;
        if (cube == nullptr)
            return true;

        const HRESULT hr = cube->GetLevelDesc(level, desc);
        if (hr < 0)
        {
            FdumpHr("get_desc: %s", hr, 0xf0, g_SrcDx8Texture);
            return false;
        }
        return true;
    }

    // dx8_texture.h get_subsurface, inlined in lock_texture and unlock_texture. A cube texture
    // (Extra == 1) takes Level as the face, mip 0.
    HRESULT TextureGetSubSurface(Rp9TextureHandle* handle, UINT level, IDirect3DSurface9** out)
    {
        HRESULT hr = E_FAIL;
        IDirect3DTexture9* texture = handle->extra != 0 ? nullptr : handle->texture;
        if (texture != nullptr)
            hr = texture->GetSurfaceLevel(level, out);
        else
        {
            IDirect3DCubeTexture9* cube = handle->extra == 1 ? handle->cubeTexture : nullptr;
            if (cube != nullptr)
                hr = cube->GetCubeMapSurface((D3DCUBEMAP_FACES)(level), 0, out);
        }
        if (hr < 0)
            FdumpHr("get_subsurface: %s", hr, 0xab, g_SrcDx8Texture);
        return hr;
    }
} // namespace

// RP8: FDirectX8::CreateTexture
Genresult DACOM_API CDirectX9::CreateTexture(int width, int height, unsigned int* format,
                                             unsigned int levels, unsigned int flags,
                                             void** outHandle)
{
    // FUN_06d0d628 tests the device first; nothing is written to OutHandle.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3099, "WARNING", "create_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // flags & 1 -> 0xFFFFFFFE (nothing written).
    if ((flags & 1) != 0)
        return GR_INVALID_PARMS;
    unsigned int winningFormat = PfIndex(0);
    // TEXTURE_SQUARE_ONLY through the vtable; the result is not checked. Square-only and
    // W != H -> both become the larger (signed compare).
    unsigned long squareOnly = 0;
    QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &squareOnly);
    if (width != height && squareOnly != 0)
    {
        if (width > height)
            height = width;
        else
            width = height;
    }
    // Try candidates in catalog order; keep the selected format and mip-chain policy.
    bool found = CheckTextureFormat(*format, 0, D3DRTYPE_TEXTURE);
    if (found)
    {
        winningFormat = *format;
    }
    else if (FormatClassKeyFromPfID(*format) != 0)
    {
        FormatClassNode* node = FindFormatClass(FormatClassKeyFromPfID(*format));
        if (node != nullptr)
        {
            for (unsigned int index = 0; index < node->count; ++index)
            {
                if (CheckTextureFormat(node->values[index], 0, D3DRTYPE_TEXTURE))
                {
                    found = true;
                    winningFormat = node->values[index];
                    break;
                }
            }
        }
    }
    // Nothing usable -> NOTICE (the text ends in '\n').
    if (!found)
    {
        Rp9Fdump(FDUMP_NOTICE, 0xc67, "NOTICE",
                 "DX8RP: create_texture: cannot find suitable texture format.\n");
        return GR_GENERIC;
    }
    // *OutHandle is written either way; the handle is operator new(8) {texture, 0}.
    IDirect3DTexture9* texture = nullptr;
    const HRESULT hr = m_Device->CreateTexture((UINT)(width), (UINT)(height),
                                              levels, 0,
                                              (D3DFORMAT)(PfToD3d(winningFormat)),
                                              D3DPOOL_MANAGED, &texture, nullptr);
    if (hr < 0)
        FdumpHr("create_texture: %s", hr, 0xc87);
    Rp9TextureHandle* handle = nullptr;
    if (texture != nullptr)
    {
        handle = new Rp9TextureHandle;
        handle->texture = texture;
        handle->extra = 0;
    }
    *outHandle = handle;
    return (Genresult)(hr);
}

// RP8: FDirectX8::DestroyTexture
Genresult DACOM_API CDirectX9::DestroyTexture(void* handle)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3217, "WARNING", "destroy_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    // FUN_06d0d997: an invalid handle/texture is reported and teardown carries on; the
    // stage-unbind loop runs only for a live texture.
    if (wrapper == nullptr || wrapper->texture == nullptr)
        Rp9Fdump(FDUMP_WARNING, 0xc95, "WARNING", "destroy_texture: invalid texture\n");
    if (wrapper != nullptr && wrapper->texture != nullptr)
        UnbindTextureHandle(wrapper);
    if (wrapper == nullptr)
        return GR_OK;

    // The handle's scalar deleting destructor, then operator delete.
    if (wrapper->texture != nullptr)
    {
        wrapper->texture->Release();
        wrapper->texture = nullptr;
    }
    delete wrapper;
    return GR_OK;
}

// RP8: FDirectX8::IsTexture
Genresult DACOM_API CDirectX9::IsTexture(void* a)
{
    const Genresult ready = NeedDeviceLifetime(
        "is_texture() called outside of device lifetime", 3232);
    if (ready != GR_OK)
        return ready;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(a);
    if (wrapper == nullptr || wrapper->texture == nullptr)
        return GR_GENERIC;
    return GR_OK;
}

// RP8: FDirectX8::LockTexture
Genresult DACOM_API CDirectX9::LockTexture(void* a, int level, unsigned long* c)
{
    void* handle = a;
    unsigned long* out = (unsigned long*)(c);
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3244, "WARNING", "lock_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d0dce3.
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    D3DSURFACE_DESC desc;
    if (!TextureGetDesc(wrapper, (UINT)(level), &desc))
        return GR_GENERIC;
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    // USE_SYSLOCK ? 0 : D3DLOCK_NOSYSLOCK.
    const unsigned long lockFlags = ((m_SwapFlags >> 1) & 1) != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    D3DLOCKED_RECT locked;
    hr = surface->LockRect(&locked, nullptr, lockFlags);
    if (hr < 0)
        FdumpHr("lock_texture: %s", hr, 3272);
    // Out is written whatever the lock returned.
    out[4] = PfIndex((unsigned int)(desc.Format));
    out[0] = desc.Width;
    out[1] = desc.Height;
    out[2] = (unsigned long)(locked.Pitch);
    out[3] = (unsigned long)(locked.pBits);
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}

// RP8: FDirectX8::UnlockTexture
Genresult DACOM_API CDirectX9::UnlockTexture(void* a, int level)
{
    void* handle = a;
    if (m_Device == nullptr)
    {
        // FUN_06d0e1af (unlock_texture) reuses lock_texture's message verbatim.
        Rp9Fdump(FDUMP_WARNING, 3286, "WARNING", "lock_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d0e1af.
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    hr = surface->UnlockRect();
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}

// RP8: FDirectX8::GetTextureFormat
Genresult DACOM_API CDirectX9::GetTextureFormat(void* handle, int* outFormat)
{
    // FUN_06d0e3d9. A null handle returns -2 without a dump.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xce9, "WARNING",
                 "get_texture_format() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr)
        return GR_INVALID_PARMS;
    if (wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xcf5, "WARNING", "get_texture_format: invalid texture\n");
        return GR_GENERIC;
    }
    // A handle tagged neither 0 nor 1 reports success with the descriptor untouched: retail
    // then converts stack garbage; the port's descriptor starts zeroed.
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    if (!TextureGetDesc(wrapper, 0, &desc))
        return GR_GENERIC;
    *outFormat = (int)(PfIndex((unsigned int)(desc.Format)));
    return GR_OK;
}

// RP8: FDirectX8::GetTextureDim
Genresult DACOM_API CDirectX9::GetTextureDim(void* handle, unsigned int* outW, unsigned int* outH,
                                             int* outLevels)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xd01, "WARNING", "get_texture_dim() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xd09, "WARNING", "set_texture_dim: invalid texture\n");
        return GR_GENERIC;
    }
    // Retail leaves the descriptor as stack garbage when get_desc fails or the tag is neither
    // 0 nor 1; the port's starts zeroed.
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    TextureGetDesc(wrapper, 0, &desc);
    *outW = desc.Width;
    *outH = desc.Height;
    if (wrapper->extra == 0)
        *outLevels = (int)(wrapper->texture->GetLevelCount());
    else if (wrapper->extra == 1)
        *outLevels = 6;
    return GR_OK;
}

// RP8: FDirectX8::GetTextureInterface
Genresult DACOM_API CDirectX9::GetTextureInterface(void* /*A*/, void* /*UnusedA*/, void* /*UnusedB*/)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3349, "WARNING",
                 "get_texture_interface() called outside of device lifetime");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}

// RP8: FDirectX8::SetTextureLevelData (D3DX 8.1 -> Rp9LoadSurfaceFromMemory of Image.cpp)
Genresult DACOM_API CDirectX9::SetTextureLevelData(void* handle, int level, int srcW, int srcH,
                                                   unsigned int pitch, unsigned int* srcFormat,
                                                   const void* pixels, void* /*A*/, void* palette)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3358, "WARNING",
                 "set_texture_level_data() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d0ea78. The eighth argument is never read. The texts keep retail's leading space
    // and 'passsed' spelling.
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3363, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed");
        return GR_INVALID_PARMS;
    }
    // The SrcFormat pointer is not tested.
    if (*srcFormat == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3369, "WARNING",
                 " set_texture_level_data: invalid src format passed");
        return GR_INVALID_PARMS;
    }
    UnbindTextureHandle(wrapper);
    // A non-zero level with TEXTURE_LOD (pipeline state 2, +0x36c) off -> 0.
    if (level != 0 && PipelineStateValue(Render::PIPELINE_STATE_TEXTURE_LOD) == 0)
        return GR_OK;
    // FUN_06d1b1c0 = get_desc of level 0 (its format result is never used).
    D3DSURFACE_DESC level0Desc;
    if (!TextureGetDesc(wrapper, 0, &level0Desc))
        return GR_GENERIC;
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    // Retail reports a GetDesc failure here as 'get_texture_dim'.
    RECT srcRect;
    SetRect(&srcRect, 0, 0, srcW, srcH);
    DWORD filter = D3DX_FILTER_NONE;
    D3DSURFACE_DESC desc;
    hr = surface->GetDesc(&desc);
    if (hr < 0)
    {
        FdumpHr("get_texture_dim: %s", hr, 3419);
        surface->Release();
        surface = nullptr;
        return (Genresult)(hr);
    }
    // A size mismatch switches the filter to D3DX_FILTER_TRIANGLE.
    if (desc.Width != (UINT)(srcW) || desc.Height != (UINT)(srcH))
        filter = D3DX_FILTER_TRIANGLE;
    // An RGB palette (3 bytes/entry) becomes 256 PALETTEENTRY with flags 0xff.
    PALETTEENTRY paletteEntries[256];
    const PALETTEENTRY* srcPalette = nullptr;
    if (palette != nullptr)
    {
        srcPalette = paletteEntries;
        const unsigned char* paletteBytes = (const unsigned char*)(palette);
        for (int index = 0; index < 0x100; ++index)
        {
            paletteEntries[index].peRed = paletteBytes[index * 3];
            paletteEntries[index].peGreen = paletteBytes[index * 3 + 1];
            paletteEntries[index].peBlue = paletteBytes[index * 3 + 2];
            paletteEntries[index].peFlags = 0xFF;
        }
    }
    // D3DXLoadSurfaceFromMemory (statically linked in retail: FUN_06d2f6ee).
    hr = Rp9LoadSurfaceFromMemory(surface, nullptr, nullptr, pixels,
                                  (D3DFORMAT)(PfToD3d(*srcFormat)), pitch,
                                  srcPalette, &srcRect, filter, 0);
    if (hr < 0)
        FdumpHr("set_texture_level_data: %s", hr, 3454);
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}

// Blit through temporary surfaces; preserve release order on every failure.
// RP8: FDirectX8::BlitTexture (D3DX 8.1 -> Rp9LoadSurfaceFromSurface of Image.cpp)
Genresult DACOM_API CDirectX9::BlitTexture(void* dstHandle, int dstLevel, void* srcHandle, int srcLevel)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3463, "WARNING", "blit_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null handle (or texture) reports retail's set_texture_level_data text.
    Rp9TextureHandle* dstWrapper = static_cast<Rp9TextureHandle*>(dstHandle);
    if (dstWrapper == nullptr || dstWrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3468, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed");
        return GR_INVALID_PARMS;
    }
    Rp9TextureHandle* srcWrapper = static_cast<Rp9TextureHandle*>(srcHandle);
    if (srcWrapper == nullptr || srcWrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3475, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed");
        return GR_INVALID_PARMS;
    }
    IDirect3DSurface9* dstSurf = nullptr;
    HRESULT hr = TextureGetSubSurface(dstWrapper, (UINT)(dstLevel), &dstSurf);
    if (hr < 0)
    {
        if (dstSurf != nullptr)
        {
            dstSurf->Release();
            dstSurf = nullptr;
        }
        return GR_GENERIC;
    }
    // A source failure releases both (FUN_06d167a0 on the source).
    IDirect3DSurface9* srcSurf = nullptr;
    hr = TextureGetSubSurface(srcWrapper, (UINT)(srcLevel), &srcSurf);
    if (hr < 0)
    {
        if (srcSurf != nullptr)
        {
            srcSurf->Release();
            srcSurf = nullptr;
        }
        dstSurf->Release();
        dstSurf = nullptr;
        return GR_GENERIC;
    }
    // D3DXLoadSurfaceFromSurface (FUN_06d2fd77); no text on failure.
    hr = Rp9LoadSurfaceFromSurface(dstSurf, nullptr, nullptr, srcSurf, nullptr, nullptr,
                                   D3DX_FILTER_POINT, 0);
    srcSurf->Release();
    srcSurf = nullptr;
    dstSurf->Release();
    dstSurf = nullptr;
    return (Genresult)(hr);
}

// RP8: FDirectX8::SetRenderTarget (unsupported there too; no device call)
Genresult DACOM_API CDirectX9::SetRenderTarget(void* /*A*/, void* /*UnusedA*/, void* /*UnusedB*/)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3508, "WARNING",
                 "set_render_target() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}

// RP8: FDirectX8::GetRenderTarget
Genresult DACOM_API CDirectX9::GetRenderTarget(void* /*A*/)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3512, "WARNING",
                 "get_render_target() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}

// RP8: FDirectX8::SetTextureStageState. Type is a D3D8 D3DTSS_* number; the D3D8 states D3D9
// moved to sampler states go through SetSamplerState (Rp9SetStageState).
Genresult DACOM_API CDirectX9::SetTextureStageState(int stage, int type, int value)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_state() called outside of create_buffers/destroy_buffers", 3640);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0fbcf.
    Rp9TextureStageState& cache = m_DeviceStates.m_TextureStates[stage][type];
    if (cache.valid != 0 && cache.value == (unsigned long)value)
        return GR_OK;
    const HRESULT hr = Rp9SetStageState(m_Device, (DWORD)stage, (unsigned long)type,
                                        (DWORD)value);
    cache.valid = hr >= 0 ? 1 : 0;
    if (cache.valid != 0)
        cache.value = (unsigned long)value;
    return GR_OK;
}

// RP8: FDirectX8::GetTextureStageState
Genresult DACOM_API CDirectX9::GetTextureStageState(int stage, int type, int* out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_state() called outside of create_buffers/destroy_buffers", 3657);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0fcd5 (cache entry +0x1854 + stage*0xE8 + type*8). Out is not tested.
    *out = (int)m_DeviceStates.ReadTextureStageState(m_Device, (unsigned long)stage,
                                                  (unsigned long)type);
    return GR_OK;
}

// RP8: FDirectX8::SetTextureStageTransform
Genresult DACOM_API CDirectX9::SetTextureStageTransform(int stage, const float* m16)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_transform() called outside of create_buffers/destroy_buffers", 3667);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0fdd2 (block +0x1FD4 + stage*0x44). M16 is not tested; the inlined FUN_06d17290
    // commits at once.
    Rp9TransformCache& cache = m_DeviceStates.m_TextureTransforms[(unsigned int)stage];
    cache.StoreTransposed(m16);
    cache.Commit(m_Device, (D3DTRANSFORMSTATETYPE)((unsigned long)stage + D3DTS_TEXTURE0));
    return GR_OK;
}

// RP8: FDirectX8::GetTextureStageTransform
Genresult DACOM_API CDirectX9::GetTextureStageTransform(int stage, float* out16)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_transform() called outside of create_buffers/destroy_buffers", 3677);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0ff7d. Out16 is not tested.
    m_DeviceStates.m_TextureTransforms[(unsigned int)stage].LoadTransposed(out16);
    return GR_OK;
}

// RP8: FDirectX8::SetTextureStageTexture
Genresult DACOM_API CDirectX9::SetTextureStageTexture(int stage, void* handle)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_texture() called outside of create_buffers/destroy_buffers", 3687);
    if (ready != GR_OK)
        return ready;
    // FUN_06d100d3 (stage entry +0x1F94 + stage*8). Nothing happens while pipeline state 0
    // (TEXTURE) is off. A handle without a texture is reported and bound as null.
    if (PipelineStateValue(Render::PIPELINE_STATE_TEXTURE) == 0)
        return GR_OK;
    Rp9TextureBinding& cache = m_DeviceStates.m_TextureBindings[(unsigned int)stage];
    if (cache.valid != 0 && cache.handle == handle)
        return GR_OK;
    IDirect3DTexture9* texture = nullptr;
    if (handle != nullptr)
    {
        Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
        if (wrapper->texture == nullptr)
            Rp9Fdump(FDUMP_WARNING, 0x139, "WARNING", "set_texture_stage_texture: invalid texture\n",
                     g_SrcDx8Texture);
        texture = wrapper->texture;
    }
    const HRESULT hr = m_Device->SetTexture((unsigned long)stage, texture);
    if (hr >= 0)
    {
        cache.handle = handle;
        cache.valid = 1;
    }
    return GR_OK;
}

// RP8: FDirectX8::GetTextureStageTexture
Genresult DACOM_API CDirectX9::GetTextureStageTexture(int stage, void** out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_texture() called outside of create_buffers/destroy_buffers", 3701);
    if (ready != GR_OK)
        return ready;
    // FUN_06d10247. Out is not tested.
    void* result = nullptr;
    if (PipelineStateValue(Render::PIPELINE_STATE_TEXTURE) != 0)
    {
        Rp9TextureBinding& cache = m_DeviceStates.m_TextureBindings[(unsigned int)stage];
        if (cache.valid == 0)
        {
            cache.valid = 1;
            cache.handle = nullptr;
        }
        result = cache.handle;
    }
    *out = result;
    return GR_OK;
}

// RP8: FDirectX8::PrintScreen
Genresult DACOM_API CDirectX9::PrintScreen(void* parentFileSystem, const char* fileName)
{
    // FUN_06d13d70 (interface this = object+0x18).
    const Genresult ready = NeedBuffers(
        "print_screen() called outside of create_buffers/destroy_buffers", 4579);
    if (ready != GR_OK)
        return ready;
    // Both argument failures return -2.
    if (parentFileSystem != nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x11e7, "WARNING", "IFilesystem parent not yet supported");
        return GR_INVALID_PARMS;
    }
    if (fileName == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x11ec, "WARNING", "filename not specified");
        return GR_INVALID_PARMS;
    }
    // The extension table is PE 06d6a0e8..06d6a118; the ids are D3DXIMAGE_FILEFORMAT.
    char text[0x2000];
    const char* extension = strrchr(fileName, '.');
    if (extension == nullptr || *extension == '\0')
    {
        _snprintf(text, sizeof(text), "couldnt find appropriate extension for %s", fileName);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, 0x11f4, "WARNING", text);
        return GR_GENERIC;
    }
    struct PrintScreenFormat
    {
        const char* extension;
        unsigned long format;
    };
    const PrintScreenFormat formats[7] = {{".BMP", D3DXIFF_BMP}, {".JPG", D3DXIFF_JPG}, {".TGA", D3DXIFF_TGA}, {".PNG", D3DXIFF_PNG},
                                           {".DDS", D3DXIFF_DDS}, {".PPM", D3DXIFF_PPM}, {".DIB", D3DXIFF_DIB}};
    const int formatCount = 7;
    int formatIndex = 0;
    for (formatIndex = 0; formatIndex < formatCount; ++formatIndex)
    {
        if (_stricmp(extension, formats[formatIndex].extension) == 0)
            break;
    }
    if (formatIndex >= formatCount)
    {
        _snprintf(text, sizeof(text), "couldnt find appropriate extension for %s", fileName);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, 0x1214, "WARNING", text);
        return GR_GENERIC;
    }
    D3DDISPLAYMODE mode;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, &mode);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_display_mode: %s", hr, 0x121d);
        return (Genresult)(hr);
    }
    // D3D9: CreateImageSurface -> CreateOffscreenPlainSurface(D3DPOOL_SYSTEMMEM);
    // GetFrontBuffer(surf) -> GetFrontBufferData(swap chain 0, surf). Both want an A8R8G8B8
    // system-memory surface of the display-mode size, as in D3D8.
    IDirect3DSurface9* surface = nullptr;
    hr = m_Device->CreateOffscreenPlainSurface(mode.Width, mode.Height, D3DFMT_A8R8G8B8,
                                              D3DPOOL_SYSTEMMEM, &surface, nullptr);
    if (hr < 0)
    {
        FdumpHr("print_screen_create_copy: %s", hr, 0x1224);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    hr = m_Device->GetFrontBufferData(0, surface);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_front_buffer: %s", hr, 0x1227);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    // Byte [+0x25D] == 0 (windowed) -> the source rect is the window's client area in
    // screen coordinates: SetRect from the mode size (+0x240/+0x244) with Hwnd_, or from
    // WindowX/Y/W/H with m_WindowOverride when that is set; then GetClientRect overwrites it and
    // MapWindowPoints(hwnd, 0, rect, 2) maps it. Fullscreen passes no rect.
    // (RP8 byte [+0x25D] = the fullscreen byte of m_ModeBlob[9]; +0x240/+0x244 = m_ModeBlob[2]/[3].)
    RECT clientRect;
    RECT* sourceRect = nullptr;
    const unsigned char* modeFlags = (const unsigned char*)(&m_ModeBlob[9]);
    if (modeFlags[1] == 0)
    {
        sourceRect = &clientRect;
        HWND window = nullptr;
        if (m_WindowOverride == nullptr)
        {
            window = m_Hwnd;
            SetRect(&clientRect, 0, 0, m_ModeBlob[2], m_ModeBlob[3]);
        }
        else
        {
            window = m_WindowOverride;
            SetRect(&clientRect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
        }
        GetClientRect(window, sourceRect);
        MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(sourceRect), 2);
    }
    hr = Rp9SaveSurfaceToFileA(fileName,
                               (D3DXIMAGE_FILEFORMAT)(formats[formatIndex].format),
                               surface, nullptr, sourceRect);
    if (hr < 0)
    {
        FdumpHr("print_screen_save_surface: %s", hr, 0x123b);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    if (surface != nullptr)
    {
        surface->Release();
        surface = nullptr;
    }
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // The file mapping load_texture and load_cubemap open around the D3DX decode (the same
    // inlined sequence in both).
    struct Rp9TextureFileMap
    {
        IFileSystem* fileSystem;
        int handle;
        int mapping;
        unsigned long size;
        int view;
    };

    // -8 when the open fails, -6 when the mapping fails, 0 for a non-zero view (a zero view
    // keeps -1).
    HRESULT OpenTextureFileMap(Rp9TextureFileMap* map, const char* name)
    {
        map->handle = -1;
        map->size = 0;
        map->view = 0;
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        HRESULT hr = (HRESULT)(-1);
        map->handle = map->fileSystem->OpenByDesc(&desc);
        if (map->handle == -1)
            return (HRESULT)(-8);
        map->size = map->fileSystem->GetSize((unsigned long)(map->handle), 0);
        map->mapping = map->fileSystem->CreateMapping((unsigned long)(map->handle), 0, PAGE_READONLY, 0, 0, 0);
        if (map->mapping == -1)
            return (HRESULT)(-6);
        map->view = map->fileSystem->MapFileView((unsigned long)(map->mapping), FILE_MAP_READ, 0, 0, 0);
        if (map->view != 0)
            hr = 0;
        return hr;
    }

    void CloseTextureFileMap(Rp9TextureFileMap* map)
    {
        if (map->handle == -1)
            return;
        if (map->mapping != -1)
        {
            if (map->view != 0)
            {
                map->fileSystem->UnmapFileView((unsigned long)(map->view));
                map->view = 0;
            }
            map->fileSystem->CloseFile((unsigned long)(map->mapping));
        }
        map->fileSystem->CloseFile((unsigned long)(map->handle));
        map->handle = -1;
    }

    // Only for hr == -6; "<null>" stands in for a null name.
    void FdumpTextureMapping(const char* format, IFileSystem* fileSystem, const char* name, int line)
    {
        char text[0x2000];
        _snprintf(text, sizeof(text), format,
                  (unsigned int)((uintptr_t)(fileSystem)),
                  name != nullptr ? name : "<null>");
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, line, "WARNING", text);
    }
} // namespace

// RP8: FDirectX8::LoadTexture (D3DX 8.1 -> Rp9CreateTextureFromFileInMemory of Image.cpp)
// RP9-GAP: Image.cpp, not D3DX 8.1, decides the created format and mip chain for a file.
Genresult DACOM_API CDirectX9::LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                           void** outHandle)
{
    // FUN_06d148d4 (interface this = object+0x18).
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1265, "WARNING", "load_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A smart pointer holds FileSystem for the whole call. There is no null check before
    // OpenByDesc.
    Rp9TextureFileMap map;
    map.fileSystem = fileSystem;
    if (fileSystem != nullptr)
        fileSystem->AddRef();
    HRESULT hr = OpenTextureFileMap(&map, fileName);
    if (hr < 0)
    {
        // Only the mapping failure is reported.
        if (hr == (HRESULT)(-6))
            FdumpTextureMapping("load_texture: couldnt create file mapping %x %s", fileSystem,
                                fileName, 0x1271);
    }
    else
    {
        // FUN_06d308fa = the statically linked D3DX 8.1 D3DXCreateTextureFromFileInMemory. RP9
        // calls Rp9CreateTextureFromFileInMemory (Image.cpp) with the same arguments.
        IDirect3DTexture9* texture = nullptr;
        hr = Rp9CreateTextureFromFileInMemory(m_Device,
                                              (const void*)(
                                                  (uintptr_t)(map.view)),
                                              map.size, &texture);
        if (hr < 0)
            FdumpHr("load_texture: %s", hr, 0x1278);
        if (hr >= 0)
        {
            // *OutHandle is written either way.
            Rp9TextureHandle* handle = nullptr;
            if (texture != nullptr)
            {
                handle = new Rp9TextureHandle;
                handle->texture = texture;
                handle->extra = 0;
            }
            *outHandle = handle;
        }
    }
    CloseTextureFileMap(&map);
    if (fileSystem != nullptr)
        fileSystem->Release();
    return (Genresult)(hr);
}

// RP8: FDirectX8::LoadSurfaceData (Rp9LoadSurfaceFromFileInMemory of Image.cpp, same arguments)
Genresult DACOM_API CDirectX9::LoadSurfaceData(void* handle, int level, unsigned int srcSize,
                                               const void* srcData)
{
    // FUN_06d1455e (interface this = object+0x18).
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1242, "WARNING",
                 "load_surface_from_file() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1249, "WARNING", "load_tga_surface_data: invalid texture\n");
        return GR_INVALID_PARMS;
    }
    IDirect3DSurface9* surface = nullptr;
    const HRESULT subHr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (subHr < 0)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1250, "WARNING",
                 "load_tga_surface_data: invalid sub surface specified\n");
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_INVALID_PARMS;
    }
    // FUN_06d2fcbf = the statically linked D3DX 8.1 D3DXLoadSurfaceFromFileInMemory.
    const HRESULT hr = Rp9LoadSurfaceFromFileInMemory(surface, nullptr, nullptr, srcData, srcSize,
                                                      nullptr, D3DX_FILTER_NONE, 0, nullptr);
    if (hr < 0)
        FdumpHr("load_surface_data: %s", hr, 0x125e);
    if (surface != nullptr)
    {
        surface->Release();
        surface = nullptr;
    }
    return (Genresult)(hr);
}

// RP8: FDirectX8::GetImageInfo (the image info record has the D3DX8 layout; asserted at the top)
Genresult DACOM_API CDirectX9::GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                            const void* srcData)
{
    // FUN_06d152e4 (interface this = object+0x18): FUN_06d2f6b6 = the statically linked D3DX
    // 8.1 D3DXGetImageInfoFromFileInMemory. Without a device it reports the load_texture text.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x12ac, "WARNING", "load_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    return (Genresult)(Rp9GetImageInfoFromMemory(srcData, srcSize, info));
}

// RP8: FDirectX8::LoadCubemap (Rp9CreateCubeTextureFromFileInMemory of Image.cpp)
Genresult DACOM_API CDirectX9::LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                           void** outHandle)
{
    // FUN_06d14dd7 (interface this = object+0x18): load_texture's body with the
    // cube-map ability gate, its own texts/lines, the cube D3DX entry and handle tag 1.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1286, "WARNING", "load_cubemap() called outside of device lifetime");
        return GR_GENERIC;
    }
    // TEXTURE_CUBEMAPS (object+0x41C) off -> -7 before the FileSystem is touched.
    HRESULT hr = (HRESULT)(-7);
    if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] == 0)
        return (Genresult)(hr);
    Rp9TextureFileMap map;
    map.fileSystem = fileSystem;
    if (fileSystem != nullptr)
        fileSystem->AddRef();
    hr = OpenTextureFileMap(&map, fileName);
    if (hr < 0)
    {
        // The retail text for the cube path is spelled "maopping".
        if (hr == (HRESULT)(-6))
            FdumpTextureMapping("load_texture: couldnt create file maopping %x %s", fileSystem,
                                fileName, 0x1296);
    }
    else
    {
        // FUN_06d3092a = the statically linked D3DX 8.1 D3DXCreateCubeTextureFromFileInMemory.
        IDirect3DCubeTexture9* cubeTexture = nullptr;
        hr = Rp9CreateCubeTextureFromFileInMemory(m_Device,
                                                  (const void*)(
                                                      (uintptr_t)(map.view)),
                                                  map.size, &cubeTexture);
        if (hr < 0)
            FdumpHr("load_texture: %s", hr, 0x129d);
        if (hr >= 0)
        {
            // Handle tag 1 marks a cube texture.
            Rp9TextureHandle* handle = nullptr;
            if (cubeTexture != nullptr)
            {
                handle = new Rp9TextureHandle;
                handle->cubeTexture = cubeTexture;
                handle->extra = 1;
            }
            *outHandle = handle;
        }
    }
    CloseTextureFileMap(&map);
    if (fileSystem != nullptr)
        fileSystem->Release();
    return (Genresult)(hr);
}

// Image, surface, texture and HRESULT helpers for the Direct3D 9 pipeline: surface loading and
// conversion, image info, texture and cube texture creation from file data, surface saving, and
// HRESULT names.
//
// Port-only: replaces the D3DX and DxErr calls of retail's renderer, so RP9 needs no D3DX9.

#pragma once

#include "render/d3d8_min.h"

const char* Rp9HrToString(HRESULT Hr);

HRESULT Rp9LoadSurfaceFromMemory(IDirect3DSurface9* DstSurface,
                                 const PALETTEENTRY* DstPalette,
                                 const RECT* DstRect,
                                 LPCVOID SrcMemory,
                                 D3DFORMAT SrcFormat,
                                 UINT SrcPitch,
                                 const PALETTEENTRY* SrcPalette,
                                 const RECT* SrcRect,
                                 DWORD Filter,
                                 D3DCOLOR ColorKey);

HRESULT Rp9LoadSurfaceFromSurface(IDirect3DSurface9* DstSurface,
                                  const PALETTEENTRY* DstPalette,
                                  const RECT* DstRect,
                                  IDirect3DSurface9* SrcSurface,
                                  const PALETTEENTRY* SrcPalette,
                                  const RECT* SrcRect,
                                  DWORD Filter,
                                  D3DCOLOR ColorKey);

HRESULT Rp9GetImageInfoFromMemory(LPCVOID SrcData, UINT SrcDataSize, _D3DXIMAGE_INFO* Info);

HRESULT Rp9LoadSurfaceFromFileInMemory(IDirect3DSurface9* DstSurface,
                                       const PALETTEENTRY* DstPalette,
                                       const RECT* DstRect,
                                       LPCVOID SrcData,
                                       UINT SrcDataSize,
                                       const RECT* SrcRect,
                                       DWORD Filter,
                                       D3DCOLOR ColorKey,
                                       _D3DXIMAGE_INFO* SrcInfo);

HRESULT Rp9CreateTextureFromFileInMemory(IDirect3DDevice9* Device,
                                         LPCVOID SrcData,
                                         UINT SrcDataSize,
                                         IDirect3DTexture9** OutTexture);

HRESULT Rp9CreateCubeTextureFromFileInMemory(IDirect3DDevice9* Device,
                                             LPCVOID SrcData,
                                             UINT SrcDataSize,
                                             IDirect3DCubeTexture9** OutCube);

HRESULT Rp9SaveSurfaceToFileA(LPCSTR DestFile,
                              D3DXIMAGE_FILEFORMAT DestFormat,
                              IDirect3DSurface9* SrcSurface,
                              const PALETTEENTRY* SrcPalette,
                              const RECT* SrcRect);

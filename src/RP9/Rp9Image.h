// Image, surface, texture and HRESULT helpers for the Direct3D 9 pipeline: surface loading and
// conversion, image info, texture and cube texture creation from file data, surface saving, and
// HRESULT names.
//
// Port-only: replaces the D3DX and DxErr calls of retail's renderer, so RP9 needs no D3DX9.

#pragma once

#include "render/d3d8_min.h"

const char* Rp9HrToString(HRESULT hr);

HRESULT Rp9LoadSurfaceFromMemory(IDirect3DSurface9* dstSurface,
                                 const PALETTEENTRY* dstPalette,
                                 const RECT* dstRect,
                                 LPCVOID srcMemory,
                                 D3DFORMAT srcFormat,
                                 UINT srcPitch,
                                 const PALETTEENTRY* srcPalette,
                                 const RECT* srcRect,
                                 DWORD filter,
                                 D3DCOLOR colorKey);

HRESULT Rp9LoadSurfaceFromSurface(IDirect3DSurface9* dstSurface,
                                  const PALETTEENTRY* dstPalette,
                                  const RECT* dstRect,
                                  IDirect3DSurface9* srcSurface,
                                  const PALETTEENTRY* srcPalette,
                                  const RECT* srcRect,
                                  DWORD filter,
                                  D3DCOLOR colorKey);

HRESULT Rp9GetImageInfoFromMemory(LPCVOID srcData, UINT srcDataSize, _D3DXIMAGE_INFO* info);

HRESULT Rp9LoadSurfaceFromFileInMemory(IDirect3DSurface9* dstSurface,
                                       const PALETTEENTRY* dstPalette,
                                       const RECT* dstRect,
                                       LPCVOID srcData,
                                       UINT srcDataSize,
                                       const RECT* srcRect,
                                       DWORD filter,
                                       D3DCOLOR colorKey,
                                       _D3DXIMAGE_INFO* srcInfo);

HRESULT Rp9CreateTextureFromFileInMemory(IDirect3DDevice9* device,
                                         LPCVOID srcData,
                                         UINT srcDataSize,
                                         IDirect3DTexture9** outTexture);

HRESULT Rp9CreateCubeTextureFromFileInMemory(IDirect3DDevice9* device,
                                             LPCVOID srcData,
                                             UINT srcDataSize,
                                             IDirect3DCubeTexture9** outCube);

HRESULT Rp9SaveSurfaceToFileA(LPCSTR destFile,
                              D3DXIMAGE_FILEFORMAT destFormat,
                              IDirect3DSurface9* srcSurface,
                              const PALETTEENTRY* srcPalette,
                              const RECT* srcRect);

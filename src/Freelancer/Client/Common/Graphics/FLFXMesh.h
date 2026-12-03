// The client's alchemy mesh factory (FLFxMeshFactory : IFxMeshFactory) and the mesh it hands
// out (FLFxMesh : IFxMesh, ObjectHandle).
//
// The effect-shape warm-up creates one factory and binds it to the Alchemy runtime; alchemy.dll
// then asks it for one FLFxMesh per mesh particle, and the effect shutdown releases it. Both
// classes are wrapped in the DAComponent<> template (reference count, QueryInterface).
// ObjectHandle is the mesh holder of MeshHolder.h, carried at +0x04 (0x18 bytes in all).
// The interfaces are alchemy.dll's, in src/include/Alchemy/Alchemy.h.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#pragma once

// Retail FUN_004f67e0 and neighbours. The effect-shape warm-up FUN_004f70d0 creates the factory
// into DAT_00674cdc and FUN_004f7140 releases it; the mesh holder is built by FUN_00420d40.

struct IFxMeshFactory;

// DAT_00674cdc -- the factory FUN_004f70d0 creates and FUN_004f7140 releases.
extern IFxMeshFactory* g_FLFXMeshFactory;

// FUN_004f67e0 (cdecl Out): a new factory (reference count 1) into *Out -- or null when the
// allocation failed. Returns true either way.
bool FLFXMeshFactoryCreate(IFxMeshFactory** out);

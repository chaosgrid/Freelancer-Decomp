// The client's alchemy mesh factory (CFLFXMeshFactory : IFxMeshFactory) and the mesh it hands
// out (CFLFXMesh : IFxMesh, CMeshHolder).
//
// The effect-shape warm-up creates one factory and binds it to the Alchemy runtime; alchemy.dll
// then asks it for one CFLFXMesh per mesh particle, and the effect shutdown releases it. Both
// classes carry a DAComponent<>-style reference count and QueryInterface.
// CMeshHolder is the mesh holder of MeshHolder.h.
// The interfaces are alchemy.dll's, in src/include/Alchemy/Alchemy.h.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#pragma once

struct IFxMeshFactory;

// The factory the effect-shape warm-up creates and the effect shutdown releases.
extern IFxMeshFactory* g_FLFXMeshFactory;

// A new factory (reference count 1) into *out -- or null when the allocation failed. Returns
// true either way.
bool FLFXMeshFactoryCreate(IFxMeshFactory** out);

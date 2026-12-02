// IFLAppearance: the appearance interface of the render components: instance values, directional
// lighting, override materials and appearance drawing.
//
// The override materials are indexed (GetOverrideMaterial); the backdrop and the starsphere use
// them. Implemented in src/flmaterials/g_FLAppearance.cpp.
//
// Retail: flmaterials.dll, IFLAppearance.

#pragma once

#include "dacom.h"
#include "engine/engbase.h"

// Instance values, lighting, override materials and appearance drawing.
struct IFLAppearance : IDAComponent
{
    virtual Genresult DACOM_API SetInstanceValue(int id, void* value) = 0;
    virtual Genresult DACOM_API GetInstanceValue(int id, void** out) = 0;
    virtual Genresult DACOM_API RemoveInstanceValue(int key) = 0;
    virtual Genresult DACOM_API SetDirectionalLight(const float* first, const float* second) = 0;
    virtual Genresult DACOM_API SetDirectionalLightEnabled(unsigned char flag) = 0;
    virtual Genresult DACOM_API GetOverrideMaterial(unsigned long index, void** out) = 0;
    // +0x24/+0x28: Camera and engine instance passed to g_Renderer2 with the
    // Backdrop (066fe270) / Starsphere (066fe570) override material.
    virtual Genresult DACOM_API DrawBackdrop(void* a, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawStarsphere(void* a, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawFadingShadows(void* a, void* b, void* c, void* d) = 0;
    virtual Genresult DACOM_API DrawFixedShadows(void* a, void* b, void* c, void* d) = 0;
    virtual Genresult DACOM_API CountVisibleGeometry(void* a, InstanceIndex b, void* c) = 0;
};

struct AggDesc18
{
    unsigned long size;
    const char* nameAt4;
    void* outerAt8;
    void** innerOutAtC;
    const char* valueAt10;
    IDAComponent* systemAt14;
};

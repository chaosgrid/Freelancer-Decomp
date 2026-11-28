// IFLAppearance: the appearance interface of the render components: instance values, directional
// lighting, override materials and appearance drawing.
//
// The override materials are indexed (GetOverrideMaterial); the backdrop and the starsphere use
// them. Implemented in src/flmaterials/FLAppearance.cpp.
//
// Retail: flmaterials.dll, IFLAppearance.

#pragma once

#include "dacom.h"
#include "engine/engbase.h"

// Instance values, lighting, override materials and appearance drawing.
struct IFLAppearance : IDAComponent
{
    virtual GENRESULT DACOM_API SetInstanceValue(int Id, void* Value) = 0;
    virtual GENRESULT DACOM_API GetInstanceValue(int Id, void** Out) = 0;
    virtual GENRESULT DACOM_API RemoveInstanceValue(int Key) = 0;
    virtual GENRESULT DACOM_API SetDirectionalLight(const float* First, const float* Second) = 0;
    virtual GENRESULT DACOM_API SetDirectionalLightEnabled(unsigned char Flag) = 0;
    virtual GENRESULT DACOM_API GetOverrideMaterial(unsigned long Index, void** Out) = 0;
    // +0x24/+0x28: Camera and engine instance passed to Renderer2 with the
    // Backdrop (066fe270) / Starsphere (066fe570) override material.
    virtual GENRESULT DACOM_API DrawBackdrop(void* A, InstanceIndex Extra) = 0;
    virtual GENRESULT DACOM_API DrawStarsphere(void* A, InstanceIndex Extra) = 0;
    virtual GENRESULT DACOM_API DrawFadingShadows(void* A, void* B, void* C, void* D) = 0;
    virtual GENRESULT DACOM_API DrawFixedShadows(void* A, void* B, void* C, void* D) = 0;
    virtual GENRESULT DACOM_API CountVisibleGeometry(void* A, InstanceIndex B, void* C) = 0;
};

struct FAggDesc18
{
    unsigned long Size;
    const char* NameAt4;
    void* OuterAt8;
    void** InnerOutAtC;
    const char* ValueAt10;
    IDAComponent* SystemAt14;
};

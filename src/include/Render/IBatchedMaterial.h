// IBatchedMaterial ("1.11_IBatchedMaterial"): the batched face a material can be asked for.
//
// In its own header rather than in Shading/Shading.h because flmaterials queries for it too: every
// Candidate dance in FLMaterials/MaterialImpl.cpp and FLMaterialClasses.cpp queries
// MaterialSubmitContext::ReplacedMaterial for this IID and, on success, binds, tears down and
// draws through its Bind / Teardown / Submit instead of the material's own.
//
// Retail: flmaterials.dll, IBatchedMaterial.

#pragma once

#include "DACOM/DACOM.h"

struct MaterialSubmitContext;

struct IBatchedMaterial : IDAComponent
{
    // Creates the wrapped inner IMaterial.
    virtual Genresult DACOM_API CreateInnerMaterial(void* name) = 0;
    virtual Genresult DACOM_API SetBatchBin(void* value) = 0;
    virtual Genresult DACOM_API GetBatchBin(void** out) = 0;
    // Bind, Teardown and Submit forward to the inner material's.
    virtual Genresult DACOM_API Bind(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Teardown(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                       unsigned long start, unsigned long count,
                                      unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags) = 0;
};

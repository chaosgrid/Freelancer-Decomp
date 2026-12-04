// IBatchedMaterial ("1.11_IBatchedMaterial"): the batched face a material can be asked for.
//
// In its own header rather than in Shading/Shading.h because flmaterials queries for it too: every
// Candidate dance in FLMaterials/MaterialImpl.cpp and FLMaterialClasses.cpp queries the material
// out of Context+0x1C for this IID and, on success, binds, tears down and draws through slots
// 6 / 7 / 8 instead of the material's own 8 / 9 / 10.
//
// Retail: flmaterials.dll, IBatchedMaterial.

#pragma once

#include "DACOM/DACOM.h"

struct MaterialSubmitContext;

// IBatchedMaterial ("1.11_IBatchedMaterial") -- the batched face a material can be asked for.
//
// It lives in its own header rather than inside Shading/Shading.h because flmaterials queries
// for it too: every Candidate dance in FLMaterials/MaterialImpl.cpp and FLMaterialClasses.cpp
// QIs the material out of Context+0x1C for this IID and, on success, binds/tears down/draws
// through slots 6/7/8 instead of the material's own 8/9/10.

struct IBatchedMaterial : IDAComponent
{
    // +0x0C. LAB_06eb4380 RET 8: face at object byte 4, inner IMaterial at byte 0x10.
    virtual Genresult DACOM_API CreateInnerMaterial(void* name) = 0;
    virtual Genresult DACOM_API SetBatchBin(void* value) = 0; // +0x10 [this+4]=arg (object+8)
    virtual Genresult DACOM_API GetBatchBin(void** out) = 0;  // +0x14 *out=[this+4]
    virtual Genresult DACOM_API Bind(MaterialSubmitContext* context) = 0; // +0x18: JMP inner slot 8 (bind)
    virtual Genresult DACOM_API Teardown(MaterialSubmitContext* context) = 0; // +0x1C: JMP inner slot 9 (teardown)
    virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                       unsigned long start, unsigned long count,
                                      unsigned long ibStart, unsigned long indexSpan,
                                      unsigned long flags) = 0; // +0x20: JMP inner slot 10 (submit)
};

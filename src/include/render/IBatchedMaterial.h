// IBatchedMaterial ("1.11_IBatchedMaterial"): the batched face a material can be asked for.
//
// In its own header rather than in render/shading.h because flmaterials queries for it too: every
// Candidate dance in flmaterials/MaterialImpl.cpp queries the material out of Context+0x1C for
// this IID and, on success, binds, tears down and draws through slots 6 / 7 / 8 instead of the
// material's own 8 / 9 / 10.
//
// Retail: flmaterials.dll, IBatchedMaterial.

#pragma once

#include "dacom.h"

struct FMaterialSubmitContext;

// IBatchedMaterial ("1.11_IBatchedMaterial") -- the batched face a material can be asked for.
//
// It lives in its own header rather than inside render/shading.h because flmaterials queries
// for it too: every Candidate dance in flmaterials/MaterialImpl.cpp QIs the material out of
// Context+0x1C for this IID and, on success, binds/tears down/draws through slots 6/7/8
// instead of the material's own 8/9/10.

struct IBatchedMaterial : IDAComponent
{
    // +0x0C. LAB_06eb4380 RET 8: face at object byte 4, inner IMaterial at byte 0x10.
    virtual GENRESULT DACOM_API CreateInnerMaterial(void* Name) = 0;
    virtual GENRESULT DACOM_API SetBatchBin(void* Value) = 0; // +0x10 [this+4]=arg (object+8)
    virtual GENRESULT DACOM_API GetBatchBin(void** Out) = 0;  // +0x14 *out=[this+4]
    virtual GENRESULT DACOM_API Bind(FMaterialSubmitContext* Context) = 0; // +0x18: JMP inner slot 8 (bind)
    virtual GENRESULT DACOM_API Teardown(FMaterialSubmitContext* Context) = 0; // +0x1C: JMP inner slot 9 (teardown)
    virtual GENRESULT DACOM_API Submit(FMaterialSubmitContext* Context, unsigned long PrimType,
                                       unsigned long Start, unsigned long Count,
                                      unsigned long IbStart, unsigned long IndexSpan,
                                      unsigned long Flags) = 0; // +0x20: JMP inner slot 10 (submit)
};

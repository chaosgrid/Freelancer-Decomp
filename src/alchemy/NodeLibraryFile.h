// The declarations of the ALE node-library readers and writers.
//
// Not standalone: included from Shared.h after alchemy_types.h, whose declarations it
// relies on.
//
// Retail: alchemy.dll, Src\Alchemy\g_FXNodeLibrary.cpp.

#pragma once

namespace AlchemyImpl
{
    extern const unsigned long ALE_VERSION10_BITS; // 1.0f DAT_0624bac4
    extern const unsigned long ALE_VERSION11_BITS; // 1.1f
    // ---- ALE node-lib parsing helpers (shared by CAlchemy / CFXEffectArchetype
    //      / CFXEffectObject / FGenericFxObject) ------------------------------
    // Direct node-library readers; mutations and COM cleanup follow each chunk read.
    int ReadRampSingleBlock(ALEChunk* chunk, IRampSingle* target);
    int ReadRampColorBlock(ALEChunk* chunk, IRampColor* target);
    int ReadAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* target);
    int ReadAnimatedSingleRamp(ALEChunk* chunk, INestedSingleRamp* outer,
                               unsigned long versionBits);
    int ReadAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim,
                              unsigned long versionBits);
    IGenericFx* AsFXNode(void* node);
    IDAComponent* CallGetAttachParent(void* node);
    IDAComponent* CallGetFirstChild(void* node);
    IDAComponent* CallGetNextSibling(void* node);
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child);
    unsigned long RemapNodeLibHash(unsigned long hash);
    unsigned long RemapNodeLibKind(unsigned long kind, unsigned long versionBits);
    // The node library's property stream: the loader's loop over FUN_062291a0 and the
    // save's per-node body of FUN_062281c0 (class name, LAB_06228350 per row, zero type).
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits);
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node);
}

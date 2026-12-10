// SwappedMaterial: a material whose Dt_name parameter (the diffuse texture name) is swapped
// for a texture loaded from a UTF file, and put back afterwards.
//
// Held by value in the mission vendor (the video window's "MV_vidmaterial"). The strings are
// Common's MallocStrcpy copies, freed with MallocStrfree; the texture records are
// DALib::g_TextureLib FindTextureByCRC lookups, released with ReleaseTextureRecord.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp.

#pragma once

struct SwappedMaterial
{
    // Every field zero.
    SwappedMaterial();

    // Release is also the destructor.
    ~SwappedMaterial() { Release(); }

    SwappedMaterial(SwappedMaterial const&) = delete;
    SwappedMaterial& operator=(SwappedMaterial const&) = delete;

    // Every field zero again (the same stores as the ctor).
    void Reset();

    // Put the original texture back when swapped, release both texture records, free both
    // strings and zero every field.
    void Release();

    // Copy newMaterialName, capture the material's current Dt_name (CaptureOriginal) and clear
    // Swapped; returns what the capture returned (false when no material in
    // DALib::g_MaterialLib's group 0 starts with the name).
    bool Init(char const* newMaterialName);

    // Undo an earlier swap, open utfFile as a "UTF" file
    // system, load textureName from it and set it as the material's Dt_name. The texture name
    // is the first argument, the file the second: the mission vendor passes (offer icon texture,
    // "...MissionVendor.txm").
    void Swap(char const* textureName, char const* utfFile);

    // Find the first material of DALib::g_MaterialLib group 0 whose name starts with
    // MaterialName (_strnicmp over its length) and keep its string Dt_name (OriginalTexture,
    // its DALib::g_TextureLib record in OriginalTexRecord). FDUMP when the material has no
    // string Dt_name. False only when no material matches.
    bool CaptureOriginal();

    // Set the matching material's string Dt_name parameter to textureName
    // (SetParameterValue), then apply-verify the material at 1.0 (ApplyVerify). FDUMP when no
    // material matches or it has no string Dt_name.
    void SetDtName(char const* textureName);

    char* MaterialName;        // MallocStrcpy copy
    char* OriginalTexture;     // MallocStrcpy copy of the captured Dt_name
    void* OriginalTexRecord;   // DALib::g_TextureLib record of OriginalTexture
    void* SwapTexRecord;       // DALib::g_TextureLib record of the swapped-in texture
    unsigned char Swapped;
};

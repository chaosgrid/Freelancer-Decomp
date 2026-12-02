// SwappedMaterial: a material whose Dt_name parameter (the diffuse texture name) is swapped
// for a texture loaded from a UTF file, and put back afterwards.
//
// Held by value in NN_MissionVendor (+0x35c, the video window's "MV_vidmaterial"). Not
// polymorphic, 0x14 bytes, no RTTI. The strings are Common's malloc_strcpy copies, freed with
// malloc_strfree; the texture records are DALib::g_TextureLib slot 12 lookups, released with
// slot 14.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp (0042cc10..0042d4f0).

#pragma once

// Used near 0x004a4031 in NN_MissionVendor.

struct SwappedMaterial
{
    // FUN_0042cc10 (thiscall, returns this) -- every field zero.
    SwappedMaterial();

    // FUN_0042cc50 is also the destructor: NN_MissionVendor's EH state 2 (FUN_0048b510) and its
    // ctor's unwind run it on the member.
    ~SwappedMaterial() { Release(); }

    SwappedMaterial(SwappedMaterial const&) = delete;
    SwappedMaterial& operator=(SwappedMaterial const&) = delete;

    // FUN_0042cc30 (thiscall) -- every field zero again (the same stores as the ctor).
    void Reset();

    // FUN_0042cc50 (thiscall) -- put the original texture back when swapped, release both
    // texture records, free both strings and zero every field.
    void Release();

    // FUN_0042d4c0 (thiscall, RET 4) -- copy m_MaterialName, capture the material's current
    // Dt_name (FUN_0042cd00) and clear m_Swapped; returns what the capture returned (false when
    // no material in DALib::g_MaterialLib's group 0 starts with the name).
    bool Init(char const* newMaterialName);

    // FUN_0042d4f0 (thiscall, RET 8) -- undo an earlier swap, open UtfFile as a "UTF" file
    // system, load TextureName from it and set it as the material's Dt_name. The texture name
    // is the first argument, the file the second: NN_MissionVendor passes (offer icon texture,
    // "...MissionVendor.txm").
    void Swap(char const* textureName, char const* utfFile);

    // FUN_0042cd00 (thiscall) -- find the first material of MaterialLib group 0 whose name
    // starts with m_MaterialName (_strnicmp over m_MaterialName's length) and keep its string
    // Dt_name (m_OriginalTexture, its TextureLib record in m_OriginalTexRecord). FDUMP when the
    // material has no string Dt_name. False only when no material matches.
    bool CaptureOriginal();

    // FUN_0042d1d0 (thiscall, RET 4) -- set the matching material's string Dt_name parameter
    // to TextureName (slot 19), then apply-verify the material at 1.0 (slot 6). FDUMP when no
    // material matches or it has no string Dt_name.
    void SetDtName(char const* textureName);

    char* m_MaterialName;        // +0x00 malloc_strcpy
    char* m_OriginalTexture;     // +0x04 malloc_strcpy of the captured Dt_name
    void* m_OriginalTexRecord;   // +0x08 TextureLib slot 12 record of m_OriginalTexture
    void* m_SwapTexRecord;       // +0x0c TextureLib slot 12 record of the swapped-in texture
    unsigned char m_Swapped;    // +0x10
    unsigned char Pad11[3];
};

static_assert(sizeof(SwappedMaterial) == 0x14, "SwappedMaterial is 0x14 bytes (NN_MissionVendor +0x35c..+0x370)");

// Implementation of the swapped material: finding the Dt_name parameter, loading the
// replacement texture from a UTF file, and restoring the original.
//
// The structure is described in SwappedMaterial.h.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp (0042cc10..0042d4f0).

#include "SwappedMaterial.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"   // malloc_strcpy / malloc_strfree, DAEngine_create_filesystem / DAEngine_release_filesystem
#include "DACOM/DACOM.h"         // FDUMP, DACOM_CRC::GetCRC32
#include "Shading/Shading.h" // IMaterialLibrary, ITextureLibrary2, ShadingPropertyRecord

#include <string.h>

// Helpers local to this file.
namespace
{
    char const* const g_SwappedMaterialCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\SwappedMaterial.cpp";
    char const* const g_NoDtName = "%s(%d) : *** ERROR: Cannot find Dt_name parameter in material %s";
    char const* const g_NoMaterial = "%s(%d) : *** ERROR: cannot find material name %s\n";

    // Slot 12 writes straight into the member (retail passes its address), so a miss leaves the
    // member as it was. Slot 12 reads only the key's CRC; retail leaves the name as whatever the
    // stack held, it is null here.
    void FindTextureRecord(char const* name, void** out)
    {
        NameKey query = {};
        query.CRC = DACOM_CRC::GetCRC32(name);
        DALib::g_TextureLib->FindTextureByCRC(&query, out);
    }

    // The record destructor FUN_0042cd00 / FUN_0042d1d0 inline: Saved (FUN_0042cfd0), then
    // Default and Current (FUN_0042d030 / FUN_0042d090).
    void ReleasePropertyRecord(ShadingPropertyRecord& record)
    {
        record.Maximum.ReleaseOwnedPayload();
        record.Minimum.ReleaseOwnedPayload();
        record.Current.ReleaseOwnedPayload();
    }

    // The material search FUN_0042cd00 / FUN_0042d1d0 inline: a prefix match (_strnicmp over
    // Name's length) in MaterialLib group 0.
    IMaterial* FindMaterial(char const* name)
    {
        int count = 0;
        DALib::g_MaterialLib->GetGroupMaterialCount(0, &count);
        for (unsigned long index = 0; index < (unsigned long)count; ++index)
        {
            IMaterial* material = nullptr;
            DALib::g_MaterialLib->EnumGroupMaterial(0, index, &material);
            char materialNameBuffer[0x400];
            material->GetName(materialNameBuffer, 0x3ff);
            if (_strnicmp(materialNameBuffer, name, strlen(name)) == 0)
                return material;
            material->Release();
        }
        return nullptr;
    }

    // 8 bytes against "Dt_name" (0x005ca818), the terminator included.
    bool IsDtName(char const* parameterName)
    {
        return memcmp(parameterName, "Dt_name", sizeof("Dt_name")) == 0;
    }
} // namespace

SwappedMaterial::SwappedMaterial()
{
    // FUN_0042cc10
    MaterialName = nullptr;
    OriginalTexture = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = 0;
}

void SwappedMaterial::Reset()
{
    // FUN_0042cc30
    MaterialName = nullptr;
    OriginalTexture = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = 0;
}

void SwappedMaterial::Release()
{
    // FUN_0042cc50. A swap is undone first.
    if (Swapped != 0)
    {
        SetDtName(OriginalTexture);
        if (OriginalTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(OriginalTexRecord);
            OriginalTexRecord = nullptr;
        }
        if (SwapTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(SwapTexRecord);
            SwapTexRecord = nullptr;
        }
        Swapped = 0;
    }

    MallocStrfree(&MaterialName);
    MallocStrfree(&OriginalTexture);
    if (OriginalTexRecord != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(OriginalTexRecord);
        OriginalTexRecord = nullptr;
    }
    if (SwapTexRecord != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(SwapTexRecord);
        SwapTexRecord = nullptr;
    }
    MaterialName = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = 0;
    OriginalTexture = nullptr;
}

bool SwappedMaterial::CaptureOriginal()
{
    // FUN_0042cd00.
    IMaterial* const material = FindMaterial(MaterialName);
    if (material == nullptr)
        return false;

    // The string (type 7) Dt_name is kept.
    unsigned long parameterCount = 0;
    material->GetParameterCount(&parameterCount);
    bool found = false;
    for (unsigned long parameter = 0; parameter < parameterCount; ++parameter)
    {
        ShadingPropertyRecord descriptor = {};
        material->GetParameterDescriptor(parameter, &descriptor);
        if (IsDtName(descriptor.Name))
        {
            ShadingPropertyValue value = {};
            material->GetParameterValue(parameter, &value);
            if (value.Type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                MallocStrcpy(&OriginalTexture, reinterpret_cast<char const*>(value.Payload0));
                FindTextureRecord(OriginalTexture, &OriginalTexRecord);
                found = true;
            }
            value.ReleaseOwnedPayload();
        }
        ReleasePropertyRecord(descriptor);
    }

    if (!found)
        g_Fdump(FDUMP_ERROR, g_NoDtName, g_SwappedMaterialCpp, 0x9c, MaterialName);
    material->Release();
    return true;
}

void SwappedMaterial::SetDtName(char const* textureName)
{
    // FUN_0042d1d0.
    IMaterial* const material = FindMaterial(MaterialName);
    if (material == nullptr)
    {
        g_Fdump(FDUMP_ERROR, g_NoMaterial, g_SwappedMaterialCpp, 0xdf, MaterialName);
        return;
    }

    // Every string Dt_name parameter becomes a ProcessHeap copy of TextureName (none when
    // TextureName is null).
    unsigned long parameterCount = 0;
    material->GetParameterCount(&parameterCount);
    bool found = false;
    for (unsigned long parameter = 0; parameter < parameterCount; ++parameter)
    {
        ShadingPropertyRecord descriptor = {};
        material->GetParameterDescriptor(parameter, &descriptor);
        if (IsDtName(descriptor.Name))
        {
            ShadingPropertyValue value = {};
            material->GetParameterValue(parameter, &value);
            if (value.Type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                if (value.Payload0 != 0)
                {
                    HeapFree(GetProcessHeap(), 0, reinterpret_cast<void*>(value.Payload0));
                    value.Payload0 = 0;
                }
                if (textureName != nullptr)
                {
                    // HeapAlloc not checked.
                    size_t const size = strlen(textureName) + 1;
                    char* const copy = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, size));
                    memcpy(copy, textureName, size);
                    value.Payload0 = reinterpret_cast<unsigned long>(copy);
                }
                material->SetParameterValue(parameter, &value);
                found = true;
            }
            value.ReleaseOwnedPayload();
        }
        ReleasePropertyRecord(descriptor);
    }

    if (!found)
        g_Fdump(FDUMP_ERROR, g_NoDtName, g_SwappedMaterialCpp, 0xd4, MaterialName);

    // Slot 6 with (0, 1.0f).
    material->ApplyVerify(nullptr, reinterpret_cast<void*>(0x3f800000));
    material->Release();
}

bool SwappedMaterial::Init(char const* newMaterialName)
{
    // FUN_0042d4c0.
    MallocStrcpy(&MaterialName, newMaterialName);
    bool const result = CaptureOriginal();
    Swapped = 0;
    return result;
}

void SwappedMaterial::Swap(char const* textureName, char const* utfFile)
{
    // FUN_0042d4f0. Undo an earlier swap first.
    if (Swapped != 0)
    {
        SetDtName(OriginalTexture);
        if (OriginalTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(OriginalTexRecord);
            OriginalTexRecord = nullptr;
        }
        if (SwapTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(SwapTexRecord);
            SwapTexRecord = nullptr;
        }
        Swapped = 0;
    }

    // When the named child does not load, the whole "Texture library" is loaded as a group,
    // looked up, and the group garbage-collected.
    IFileSystem* fileSystem = nullptr;
    DAEngineCreateFilesystem(utfFile, &fileSystem, "UTF");
    if (DALib::g_TextureLib->LoadTextureLibrary(fileSystem, textureName) != 0)
    {
        int group;
        DALib::g_TextureLib->LoadTextureGroup(fileSystem, &group);
        FindTextureRecord(textureName, &SwapTexRecord);
        DALib::g_TextureLib->GarbageCollect(group);
    }
    else
    {
        FindTextureRecord(textureName, &SwapTexRecord);
    }
    DAEngineReleaseFilesystem(&fileSystem);

    SetDtName(textureName);
    Swapped = 1;
}

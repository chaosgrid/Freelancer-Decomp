// Implementation of the swapped material: finding the Dt_name parameter, loading the
// replacement texture from a UTF file, and restoring the original.
//
// The structure is described in SwappedMaterial.h.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp.

#include "SwappedMaterial.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Port/BitCast.h"
#include "Shading/Shading.h" // IMaterialLibrary, ITextureLibrary2, ShadingPropertyRecord

#include <string.h>

// Helpers local to this file.
namespace
{
    char const* const g_SwappedMaterialCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\SwappedMaterial.cpp";
    char const* const g_NoDtName = "%s(%d) : *** ERROR: Cannot find Dt_name parameter in material %s";
    char const* const g_NoMaterial = "%s(%d) : *** ERROR: cannot find material name %s\n";

    // FindTextureByCRC writes straight into the member, so a miss leaves the member as it was.
    // It reads only the key's CRC; the original leaves the name unset, here it is null.
    void FindTextureRecord(char const* name, void** out)
    {
        NameKey query = {};
        query.CRC = DACOM_CRC::GetCRC32(name);
        DALib::g_TextureLib->FindTextureByCRC(&query, out);
    }

    // The record destructor CaptureOriginal and SetDtName inline: the three payloads, in this
    // order.
    void ReleasePropertyRecord(ShadingPropertyRecord& record)
    {
        record.Maximum.ReleaseOwnedPayload();
        record.Minimum.ReleaseOwnedPayload();
        record.Current.ReleaseOwnedPayload();
    }

    // The material search CaptureOriginal and SetDtName inline: a prefix match (_strnicmp over
    // name's length) in DALib::g_MaterialLib group 0.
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

    // 8 bytes against "Dt_name", the terminator included.
    bool IsDtName(char const* parameterName)
    {
        return memcmp(parameterName, "Dt_name", sizeof("Dt_name")) == 0;
    }
} // namespace

// Retail: 0x0042cc10
SwappedMaterial::SwappedMaterial()
{
    MaterialName = nullptr;
    OriginalTexture = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = 0;
}

// Retail: 0x0042cc30
void SwappedMaterial::Reset()
{
    MaterialName = nullptr;
    OriginalTexture = nullptr;
    OriginalTexRecord = nullptr;
    SwapTexRecord = nullptr;
    Swapped = 0;
}

// Retail: 0x0042cc50
void SwappedMaterial::Release()
{
    // A swap is undone first.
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

// Retail: 0x0042cd00
bool SwappedMaterial::CaptureOriginal()
{
    IMaterial* const material = FindMaterial(MaterialName);
    if (material == nullptr)
        return false;

    // The string (MATERIAL_PARAM_TEXTURE_NAME) Dt_name is kept.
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

// Retail: 0x0042d1d0
void SwappedMaterial::SetDtName(char const* textureName)
{
    IMaterial* const material = FindMaterial(MaterialName);
    if (material == nullptr)
    {
        g_Fdump(FDUMP_ERROR, g_NoMaterial, g_SwappedMaterialCpp, 0xdf, MaterialName);
        return;
    }

    // Every string Dt_name parameter becomes a ProcessHeap copy of textureName (none when
    // textureName is null).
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

    // ApplyVerify with (null, 1.0f).
    material->ApplyVerify(nullptr, BitCast<void*>(1.0f));
    material->Release();
}

// Retail: 0x0042d4c0
bool SwappedMaterial::Init(char const* newMaterialName)
{
    MallocStrcpy(&MaterialName, newMaterialName);
    bool const result = CaptureOriginal();
    Swapped = 0;
    return result;
}

// Retail: 0x0042d4f0
void SwappedMaterial::Swap(char const* textureName, char const* utfFile)
{
    // Undo an earlier swap first.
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

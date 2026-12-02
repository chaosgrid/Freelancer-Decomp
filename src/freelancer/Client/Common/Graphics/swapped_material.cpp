// Implementation of the swapped material: finding the Dt_name parameter, loading the
// replacement texture from a UTF file, and restoring the original.
//
// The structure is described in swapped_material.h.
//
// Retail: freelancer.exe, Client\cmn\SwappedMaterial.cpp (0042cc10..0042d4f0).

#include "Common/Graphics/swapped_material.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"   // malloc_strcpy / malloc_strfree, DAEngine_create_filesystem / DAEngine_release_filesystem
#include "DACOM/DACOM.h"         // FDUMP, DACOM_CRC::GetCRC32
#include "Shading/Shading.h" // IMaterialLibrary, ITextureLibrary2, ShadingPropertyRecord

#include <string.h>

namespace
{
    char const* const g_SwappedMaterialCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\SwappedMaterial.cpp";
    char const* const g_NoDtName = "%s(%d) : *** ERROR: Cannot find Dt_name parameter in material %s";
    char const* const g_NoMaterial = "%s(%d) : *** ERROR: cannot find material name %s\n";

    // The TextureLib slot 12 query: +0x04 is the name's CRC. Retail leaves +0x00 as whatever
    // the stack held; it is zero here.
    struct TextureQuery
    {
        char const* name;         // +0x00 the texture name; slot 12 reads only the CRC, so retail leaves it unset here
        unsigned long crc;        // +0x04
    };

    // Slot 12 writes straight into the member (retail passes its address), so a miss leaves the
    // member as it was.
    void FindTextureRecord(char const* name, void** out)
    {
        TextureQuery query = {};
        query.crc = DACOM_CRC::GetCRC32(name);
        DALib::g_TextureLib->FindTextureByCRC(&query, out);
    }

    // The record destructor FUN_0042cd00 / FUN_0042d1d0 inline: Saved (FUN_0042cfd0), then
    // Default and Current (FUN_0042d030 / FUN_0042d090).
    void ReleasePropertyRecord(ShadingPropertyRecord& record)
    {
        record.maximum.ReleaseOwnedPayload();
        record.minimum.ReleaseOwnedPayload();
        record.current.ReleaseOwnedPayload();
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
}

SwappedMaterial::SwappedMaterial()
{
    // FUN_0042cc10
    m_MaterialName = nullptr;
    m_OriginalTexture = nullptr;
    m_OriginalTexRecord = nullptr;
    m_SwapTexRecord = nullptr;
    m_Swapped = 0;
}

void SwappedMaterial::Reset()
{
    // FUN_0042cc30
    m_MaterialName = nullptr;
    m_OriginalTexture = nullptr;
    m_OriginalTexRecord = nullptr;
    m_SwapTexRecord = nullptr;
    m_Swapped = 0;
}

void SwappedMaterial::Release()
{
    // FUN_0042cc50. A swap is undone first.
    if (m_Swapped != 0)
    {
        SetDtName(m_OriginalTexture);
        if (m_OriginalTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(m_OriginalTexRecord);
            m_OriginalTexRecord = nullptr;
        }
        if (m_SwapTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(m_SwapTexRecord);
            m_SwapTexRecord = nullptr;
        }
        m_Swapped = 0;
    }

    MallocStrfree(&m_MaterialName);
    MallocStrfree(&m_OriginalTexture);
    if (m_OriginalTexRecord != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_OriginalTexRecord);
        m_OriginalTexRecord = nullptr;
    }
    if (m_SwapTexRecord != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_SwapTexRecord);
        m_SwapTexRecord = nullptr;
    }
    m_MaterialName = nullptr;
    m_OriginalTexRecord = nullptr;
    m_SwapTexRecord = nullptr;
    m_Swapped = 0;
    m_OriginalTexture = nullptr;
}

bool SwappedMaterial::CaptureOriginal()
{
    // FUN_0042cd00.
    IMaterial* const material = FindMaterial(m_MaterialName);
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
        if (IsDtName(descriptor.name))
        {
            ShadingPropertyValue value = {};
            material->GetParameterValue(parameter, &value);
            if (value.m_Type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                MallocStrcpy(&m_OriginalTexture, reinterpret_cast<char const*>(value.m_Payload0));
                FindTextureRecord(m_OriginalTexture, &m_OriginalTexRecord);
                found = true;
            }
            value.ReleaseOwnedPayload();
        }
        ReleasePropertyRecord(descriptor);
    }

    if (!found)
        g_Fdump(FDUMP_ERROR, g_NoDtName, g_SwappedMaterialCpp, 0x9c, m_MaterialName);
    material->Release();
    return true;
}

void SwappedMaterial::SetDtName(char const* textureName)
{
    // FUN_0042d1d0.
    IMaterial* const material = FindMaterial(m_MaterialName);
    if (material == nullptr)
    {
        g_Fdump(FDUMP_ERROR, g_NoMaterial, g_SwappedMaterialCpp, 0xdf, m_MaterialName);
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
        if (IsDtName(descriptor.name))
        {
            ShadingPropertyValue value = {};
            material->GetParameterValue(parameter, &value);
            if (value.m_Type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                if (value.m_Payload0 != 0)
                {
                    HeapFree(GetProcessHeap(), 0, reinterpret_cast<void*>(value.m_Payload0));
                    value.m_Payload0 = 0;
                }
                if (textureName != nullptr)
                {
                    // HeapAlloc not checked.
                    size_t const size = strlen(textureName) + 1;
                    char* const copy = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, size));
                    memcpy(copy, textureName, size);
                    value.m_Payload0 = reinterpret_cast<unsigned long>(copy);
                }
                material->SetParameterValue(parameter, &value);
                found = true;
            }
            value.ReleaseOwnedPayload();
        }
        ReleasePropertyRecord(descriptor);
    }

    if (!found)
        g_Fdump(FDUMP_ERROR, g_NoDtName, g_SwappedMaterialCpp, 0xd4, m_MaterialName);

    // Slot 6 with (0, 1.0f).
    material->ApplyVerify(nullptr, reinterpret_cast<void*>(0x3f800000));
    material->Release();
}

bool SwappedMaterial::Init(char const* newMaterialName)
{
    // FUN_0042d4c0.
    MallocStrcpy(&m_MaterialName, newMaterialName);
    bool const result = CaptureOriginal();
    m_Swapped = 0;
    return result;
}

void SwappedMaterial::Swap(char const* textureName, char const* utfFile)
{
    // FUN_0042d4f0. Undo an earlier swap first.
    if (m_Swapped != 0)
    {
        SetDtName(m_OriginalTexture);
        if (m_OriginalTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(m_OriginalTexRecord);
            m_OriginalTexRecord = nullptr;
        }
        if (m_SwapTexRecord != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(m_SwapTexRecord);
            m_SwapTexRecord = nullptr;
        }
        m_Swapped = 0;
    }

    // When the named child does not load, the whole "Texture library" is loaded as a group,
    // looked up, and the group garbage-collected.
    IFileSystem* fileSystem = nullptr;
    DAEngineCreateFilesystem(utfFile, &fileSystem, "UTF");
    if (DALib::g_TextureLib->LoadTextureLibrary(fileSystem, textureName) != 0)
    {
        int group;
        DALib::g_TextureLib->LoadTextureGroup(fileSystem, &group);
        FindTextureRecord(textureName, &m_SwapTexRecord);
        DALib::g_TextureLib->GarbageCollect(group);
    }
    else
    {
        FindTextureRecord(textureName, &m_SwapTexRecord);
    }
    DAEngineReleaseFilesystem(&fileSystem);

    SetDtName(textureName);
    m_Swapped = 1;
}

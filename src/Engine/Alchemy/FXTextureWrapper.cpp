// The method bodies of FXTextureWrapper, the texture-library handle of an appearance's texture
// name.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxTexInfo.cpp.

#include "GenericFXObjectBase.h"
#include "AlDrawContext.h"

#include "Shared.h"

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        // The name every texture key carries.
        const char g_TexInfoKeyName[] = "???";
        const char g_TexInfoCppPath[] =
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxTexInfo.cpp";
        const char g_TexInfoResolveFailFmt[] = "couldnt get effect texture %s";

        ITextureLibrary2* TexInfoLibrary()
        {
            return g_TextureLibrary;
        }
    } // namespace

    // Retail: 0x06244b20
    FXTextureWrapper::FXTextureWrapper()
        : m_TexCRC(0), m_Handle(-1), m_FrameCount(0), m_Flags(0)
    {
        m_Frame[0] = 0.0f;
        m_Frame[1] = 0.0f;
        m_Frame[2] = 0.0f;
        m_Frame[3] = 0.0f;
        m_Frame[4] = 0.0f;
    }

    // Retail: 0x06244b50
    void FXTextureWrapper::ReleaseHandle()
    {
        if (m_Handle != -1 && g_TextureLibrary != nullptr)
        {
            TexInfoLibrary()->DecRefByID(m_Handle);
            m_Handle = -1;
        }
        m_TexCRC = 0;
    }

    // Releases the handle as ReleaseHandle does, then takes the new CRC.
    // Retail: 0x06244b80
    void FXTextureWrapper::SetTexture(const NameKey* key)
    {
        if (m_TexCRC == key->CRC)
            return;
        if (m_Handle != -1 && g_TextureLibrary != nullptr)
        {
            TexInfoLibrary()->DecRefByID(m_Handle);
            m_Handle = -1;
        }
        m_TexCRC = 0;
        m_TexCRC = key->CRC;
    }

    // Unlike ReleaseHandle, the library is not tested for null here, as in the original.
    // Retail: 0x06244df0
    void FXTextureWrapper::Resolve()
    {
        int id = -1;
        if (m_Handle != -1)
            return;
        if (m_TexCRC == 0)
            return;
        NameKey key;
        key.CRC = m_TexCRC;
        key.Name = g_TexInfoKeyName;
        void* record = nullptr;
        if (TexInfoLibrary()->FindTextureByCRC(&key, &record) < 0)
        {
            char message[0x2000];
            g_Fdump(FDUMP_WARNING, g_FdumpWarningFmt, g_TexInfoCppPath, 0x63,
                  FormatFdumpText(message, g_TexInfoResolveFailFmt, g_TexInfoKeyName));
            return;
        }
        TexInfoLibrary()->CreatePlaybackGroup(record, &id);
        TexInfoLibrary()->GetFrameCount(record, &m_FrameCount);
        TexInfoLibrary()->ReleaseTextureRecord(record);
        m_Handle = id;
        m_Frame[0] = 0.0f;
        TexInfoLibrary()->SetWrapMode(id, TEXTURE_WRAP_CLAMP);
        TexInfoLibrary()->GetFrame(m_Handle, TEXTURE_FRAME_CURRENT, reinterpret_cast<unsigned long*>(m_Frame));
    }

    // Retail: 0x06244f30
    void FXTextureWrapper::LookupFrame(int frameIndex, float* out)
    {
        if (m_Handle == -1)
            return;
        TexInfoLibrary()->GetFrame(m_Handle, frameIndex, reinterpret_cast<unsigned long*>(out));
    }
} // namespace AlchemyImpl

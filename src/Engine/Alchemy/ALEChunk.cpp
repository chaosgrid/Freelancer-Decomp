// ALEChunk, the cursor over an ALE effect library file: opening and creating nodes, and
// reading and writing the chunk's values. Declared in AlchemyInternal.h.
//
// Retail: alchemy.dll.

#include "AlchemyInternal.h"

#include "Shared.h"
#include "ReadFile/ReadFile.h"

#include <cstdio>
#include <cstring>

namespace AlchemyImpl
{
    static const char g_ALEFileSystemName[] = "FileSystem";

    int ALEChunk::OpenNode(const char* name)
    {
        return m_Filesys->OpenNode(name);
    }

    // IFileSystem +0x54 (name, 0): the savers create the directory before entering it
    // (effect library FUN_06220140 at 0622016c).
    void ALEChunk::CreateNode(const char* name)
    {
        m_Filesys->CreateNode(name, 0);
    }

    bool ALEChunk::OpenChunk(IFileSystem* fs, const char* name, unsigned char write)
    {
        m_Filesys = fs;
        m_Handle = 0xFFFFFFFF;
        FileSystemDesc desc;
        desc.Init(name, g_ALEFileSystemName);
        if (write != 0)
        {
            desc.m_Access = GENERIC_READ | GENERIC_WRITE;
            desc.m_ShareMode = 0;
            desc.m_Creation = CREATE_ALWAYS;
        }
        const int result = m_Filesys->OpenByDesc(&desc);
        m_Handle = (unsigned long)result;
        if (result == -1)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxFileUtil.cpp", 0x1E,
                  "Couldn't create write chunk\n");
            return false;
        }
        return true;
    }

    void ALEChunk::CloseChunk()
    {
        if (m_Handle == 0xFFFFFFFF)
            return;
        m_Filesys->CloseFile(m_Handle);
        m_Handle = 0xFFFFFFFF;
    }

    int ALEChunk::ReadBytes(void* buffer, unsigned long size)
    {
        unsigned long bytes = 0xFFFFFFFF;
        const int ok = m_Filesys->Read(m_Handle, buffer, size, &bytes, 0);
        if (ok == 0)
            return -1;
        return bytes == size ? 0 : -1;
    }

    int ALEChunk::WriteBytes(const void* buffer, unsigned long size)
    {
        unsigned long bytes = 0xFFFFFFFF;
        const int ok = m_Filesys->Write(
            m_Handle, buffer, size, &bytes, nullptr);
        if (ok == 0)
            return -1;
        return bytes == size ? 0 : -1;
    }

    // FUN_06223070: uint16 length + bytes; odd length gets 1 pad byte. < 0 on failure.
    int ALEChunk::ReadString(char* buffer, unsigned long maxChars)
    {
        unsigned short length = 0;
        if (ReadBytes(&length, 2) < 0)
            return -1;
        if (length == 0)
        {
            buffer[0] = '\0';
            return 0;
        }
        if ((unsigned long)length > maxChars)
            return -1;
        int result = ReadBytes(buffer, length);
        if ((length & 1) != 0)
        {
            result = ReadBytes(&maxChars, 1);
        }
        return result;
    }

    // FUN_06222f80: uint16 (strlen+1 or 0) + bytes + odd pad.
    int ALEChunk::WriteString(const char* text)
    {
        unsigned short length = 0;
        if (text != nullptr)
            length = (unsigned short)(std::strlen(text) + 1);
        WriteBytes(&length, 2);
        if (length == 0)
            return 0;
        int result = WriteBytes(text, length);
        if ((length & 1) != 0)
        {
            const unsigned long pad = 0;
            result = WriteBytes(&pad, 1);
        }
        return result;
    }
} // namespace AlchemyImpl

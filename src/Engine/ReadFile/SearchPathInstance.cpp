// CSearchPathInstance: the SearchPath component, which tries a list of roots separated by
// ';', and the opening of one root.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cctype>
#include <cstring>

// Helpers local to this file.
namespace
{
    template <typename FFactoryType>
    bool OpenSearchPathEntry(FFactoryType* factory, char* path, IFileSystem** out)
    {
        unsigned char raw[0x34];
        std::memset(raw, 0, sizeof(raw));
        FileSystemDesc* desc = reinterpret_cast<FileSystemDesc*>(raw);
        desc->m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc->m_ComponentName = "FileSystem";
        desc->m_Implementation = "DOS";
        desc->m_Path = path;
        desc->m_Access = READFILE_GENERIC_READ;
        desc->m_ShareMode = FILE_SHARE_READ;
        desc->m_Creation = READFILE_OPEN_EXISTING;
        desc->m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc->m_FindHandle = 0xFFFFFFFF;

        bool result = false;
        IFileSystem* created = nullptr;
        *out = nullptr;
        char* rest = nullptr;
        const char first = path[0];
        if ((first == '\\' || first == '/') && (path[1] == '\\' || path[1] == '/'))
        {
            if (path[2] == '\\' || path[2] == '/')
                return false;
            char* cursor = path + 3;
            if (*cursor == '\0')
                return false;
            while (*cursor != '\\' && *cursor != '/')
            {
                cursor = cursor + 1;
                if (*cursor == '\0')
                    return false;
            }
            cursor = cursor + 1;
            if (*cursor == '\\' || *cursor == '/')
                return false;
            while (*cursor != '\0' && *cursor != '\\' && *cursor != '/')
                cursor = cursor + 1;
            if (*cursor != '\0')
            {
                *cursor = '\0';
                rest = cursor + 1;
            }
        }
        else
        {
            char* cursor = path + 1;
            if (std::isalpha((unsigned char)(first)) != 0 && path[1] == ':')
                cursor = path + 3;
            while (*cursor != '\0' && *cursor != '\\' && *cursor != '/')
                cursor = cursor + 1;
            if (*cursor != '\0')
            {
                *cursor = '\0';
                rest = cursor + 1;
            }
            // Retail releases Created here when set; it is always null at this point.
        }

        if (factory->CreateInstance(reinterpret_cast<Aggdesc*>(desc), reinterpret_cast<void**>(&created)) == GR_OK)
        {
            if (rest != nullptr && *rest != '\0')
                result = OpenSearchPathEntry(created, rest, out);
            else
            {
                *out = created;
                created->AddRef();
                result = true;
            }
        }
        if (created != nullptr)
            created->Release();
        return result;
    }
} // namespace

CSearchPathInstance::~CSearchPathInstance()
{
    ReleaseChildren();
    m_ChildCount = 0;
    m_PathText[0] = '\0';
}

Genresult DACOM_API CSearchPathInstance::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(Iids::SearchPath, iid) != 0 && std::strcmp(Iids::g_ComponentFactory, iid) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    ISearchPath* face = this;
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CSearchPathInstance::AddRef()
{
    m_RefCount = m_RefCount + 1;
    return m_RefCount;
}

unsigned long DACOM_API CSearchPathInstance::Release()
{
    if (m_RefCount != 0)
        m_RefCount = m_RefCount - 1;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete this;
        return 0;
    }
    return remaining;
}

Genresult DACOM_API CSearchPathInstance::CreateInstance(Aggdesc* desc, void** instance)
{
    *instance = nullptr;
    Genresult result = (Genresult)(0xFFFFFFFA);
    for (int index = 0; index < m_ChildCount; ++index)
    {
        IFileSystem* child = m_Children[(size_t)(index)];
        if (child == nullptr)
            continue;
        result = child->CreateInstance(desc, instance);
        if (result == GR_OK)
            return result;
    }
    return result;
}

int DACOM_API CSearchPathInstance::SetPath(const char* pathList)
{
    if (pathList == nullptr)
        return -2;
    ReleaseChildren();
    m_ChildCount = 0;
    m_PathText[0] = '\0';
    std::strncpy(m_PathText, pathList, 0x104);
    char local[0x108];
    std::memset(local, 0, sizeof(local));
    std::memcpy(local, m_PathText, 0x104);
    m_ChildCount = SplitSearchPath(local, 0);
    return 0;
}

int CSearchPathInstance::SplitSearchPath(char* str, int depth)
{
    char* segment = str;
    char* semi = std::strchr(segment, ';');
    while (semi != nullptr)
    {
        *semi = '\0';
        if (semi != segment)
        {
            const int count = SplitSearchPath(semi + 1, depth + 1);
            OpenSearchPathSlot((size_t)(depth), segment);
            return count;
        }
        segment = semi + 1;
        semi = std::strchr(segment, ';');
    }
    int count = depth;
    if (*segment != '\0')
        count = count + 1;
    if (count != 0)
        m_Children.assign((size_t)(count), nullptr);
    if (*segment != '\0')
        OpenSearchPathSlot((size_t)(count - 1), segment);
    return count;
}

void CSearchPathInstance::OpenSearchPathSlot(size_t slot, char* segment)
{
    if (m_Children[slot] != nullptr)
    {
        m_Children[slot]->Release();
        m_Children[slot] = nullptr;
    }
    OpenSearchPathEntry(g_Dacom, segment, &m_Children[slot]);
}

int DACOM_API CSearchPathInstance::GetPath(char* dest, unsigned long maxChars)
{
    char* out = dest;
    unsigned long len = (unsigned long)(std::strlen(m_PathText)) + 1;
    unsigned long copyLen = maxChars;
    if (maxChars >= len)
        copyLen = len;
    if (copyLen == 0 || out == nullptr)
        return (int)(copyLen);
    std::memcpy(out, m_PathText, copyLen);
    out[copyLen - 1] = '\0';
    return (int)(copyLen);
}

void CSearchPathInstance::ReleaseChildren()
{
    for (size_t index = m_Children.size(); index > 0; --index)
    {
        if (m_Children[index - 1] != nullptr)
        {
            m_Children[index - 1]->Release();
            m_Children[index - 1] = nullptr;
        }
    }
    m_Children.clear();
}

// The node library registry: insert, remove, look up, enumerate and clear prototypes, unique
// names, and loading and saving the library. Declared in FXNodeLibrary.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#include "FXNodeLibrary.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Shared.h"
#include "GenericFXObjectBase.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

namespace AlchemyImpl
{
    // The UTF folder of the node library file.
    static const char g_NodeLibName[] = "AlchemyNodeLibrary";

    // Types and helpers local to this file.
    namespace
    {
        template <typename InterfaceType>
        struct FLoadedInterfaceReference
        {
            FLoadedInterfaceReference() : Value(nullptr) {}
            ~FLoadedInterfaceReference()
            {
                if (Value != nullptr)
                    Value->Release();
            }
            FLoadedInterfaceReference(const FLoadedInterfaceReference&) = delete;
            FLoadedInterfaceReference& operator=(const FLoadedInterfaceReference&) = delete;

            InterfaceType* Value;
        };
    } // namespace

    IDAComponent* NodePrototypeRegistry::Find(unsigned long hash)
    {
        PrototypeMap::iterator entry = m_Entries->find(hash);
        return entry == m_Entries->end() ? nullptr : entry->second.Pointer;
    }

    Genresult NodePrototypeRegistry::Save(IFileSystem* filesys)
    {
        ALEChunk chunk;
        chunk.SetFilesys(filesys);
        chunk.CreateNode(g_NodeLibName);
        chunk.OpenNode(g_NodeLibName);
        chunk.OpenChunk(filesys, g_NodeLibName, 1);
        const unsigned long versionBits = ALE_VERSION11_BITS;
        chunk.WriteBytes(&versionBits, 4);
        chunk.WriteBytes(&m_Count, 4);
        IDAComponent* node = m_Head;
        while (node != nullptr)
        {
            WriteNodeLibProperties(&chunk, node);
            node = AsFXNode(node)->GetNextSibling();
        }
        chunk.OpenNode(g_ALELeaveNode);
        chunk.CloseChunk();
        return GR_OK;
    }

    Genresult NodePrototypeRegistry::MakeUniqueName(const char* nameRaw, const char** outRaw)
    {
        // 062277e0: borrowed original name or the independent DAT_06257d80 buffer.
        const char* currentName = nameRaw;
        const char** out = outRaw;
        char base[256];
        char ext[32];
        int suffix = 0;
        while (Find(HashNameCRC(currentName)) != nullptr)
        {
            if (suffix == 0)
            {
                std::strcpy(base, currentName);
                char* hashMark = std::strrchr(base, '#');
                if (hashMark != nullptr)
                {
                    *hashMark = '\0';
                    suffix = MsvcrtAtoi(hashMark + 1);
                }
                const char* dot = std::strrchr(currentName, '.');
                if (dot != nullptr)
                    std::strcpy(ext, dot);
                else
                    ext[0] = '\0';
            }
            unsigned int suffixBits;
            suffixBits = (unsigned int)suffix;
            ++suffixBits;
            suffix = (int)suffixBits;
            std::sprintf(g_NodeLibraryResolvedName, "%s#%d%s", base, suffix, ext);
            currentName = g_NodeLibraryResolvedName;
        }
        *out = currentName;
        return GR_OK;
    }

    // Retail: 0x06227710
    Genresult NodePrototypeRegistry::CreateByHash(unsigned long hash, IDAComponent** out)
    {
        IDAComponent* prototype = Find(hash);
        if (prototype == nullptr)
            return GR_ALE_CREATE_FAIL;
        return InstantiateFromNodeLibPrototype(prototype, out);
    }

    Genresult NodePrototypeRegistry::FindWithRef(unsigned long hash, IDAComponent** out)
    {
        PrototypeMap::iterator entry = m_Entries->find(hash);
        if (entry == m_Entries->end())
            return GR_ALE_CREATE_FAIL;
        *out = entry->second.Pointer;
        entry->second.Pointer->AddRef();
        return GR_OK;
    }

    Genresult NodePrototypeRegistry::Insert(IFxNodeLibrary* library, const char* name,
                                             IDAComponent* node, unsigned long* outHash)
    {
        const unsigned long hash = library->HashNodeName(name);
        ComReference<IDAComponent> existing;
        library->FindNodeByHash(hash, &existing.Pointer);
        if (existing.Pointer != nullptr)
        {
            const char* existingName;
            AsFXNode(existing.Pointer)->GetInstanceName(&existingName);
            if (std::strcmp(existingName, name) != 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
                      0x43, "Different name generates same Hash");
            }
            return GR_OK;
        }

        AsFXNode(node)->SetInstanceName(name);
        if (outHash != nullptr)
            *outHash = hash;
        bool inserted = false;
        {
            ComReference<IDAComponent> owner(node);
            {
                ComReference<IDAComponent> pair(owner);
                PrototypeMap::iterator position = m_Entries->lower_bound(hash);
                if (position == m_Entries->end() || position->first != hash)
                {
                    m_Entries->emplace_hint(position, hash, pair);
                    inserted = true;
                }
            }
        }
        if (!inserted)
            return GR_GENERIC;

        AsFXNode(node)->SetNextSibling(nullptr);
        if (m_Tail != nullptr)
        {
            AsFXNode(m_Tail)->SetNextSibling(node);
            AsFXNode(node)->SetPrevSibling(m_Tail);
        }
        else
        {
            AsFXNode(node)->SetPrevSibling(nullptr);
            m_Head = node;
        }
        m_Tail = node;
        ++m_Count;
        return GR_OK;
    }

    IDAComponent* NodePrototypeRegistry::UnlinkPrototype(IDAComponent* node)
    {
        IDAComponent* prev = AsFXNode(node)->GetPrevSibling();
        IDAComponent* next = AsFXNode(node)->GetNextSibling();
        if (prev != nullptr)
            AsFXNode(prev)->SetNextSibling(next);
        else
            m_Head = next;
        if (next != nullptr)
            AsFXNode(next)->SetPrevSibling(prev);
        else
            m_Tail = prev;
        AsFXNode(node)->SetPrevSibling(nullptr);
        AsFXNode(node)->SetNextSibling(nullptr);
        return next;
    }

    Genresult NodePrototypeRegistry::Remove(unsigned long hash)
    {
        PrototypeMap::iterator entry = m_Entries->find(hash);
        if (entry == m_Entries->end() || entry->first == 0)
            return GR_GENERIC;
        UnlinkPrototype(entry->second.Pointer);
        {
            PrototypeMap::node_type removed = m_Entries->extract(entry);
            removed.mapped().Reset();
        }
        --m_Count;
        return GR_OK;
    }

    Genresult NodePrototypeRegistry::Enumerate(NodeLibraryEnumCallback callback, void* context)
    {
        IDAComponent* node = m_Head;
        while (node != nullptr)
        {
            if (callback(node, context) != 0)
                break;
            node = AsFXNode(node)->GetNextSibling();
        }
        return GR_OK;
    }

    NodePrototypeRegistry::~NodePrototypeRegistry() noexcept(false)
    {
        if (m_MapOwner.Storage != nullptr)
            Destroy();
    }

    void NodePrototypeRegistry::Destroy()
    {
        // Map-only ownership is consumed before the detachment callbacks.
        // Entries_ remains published until all releases and deletion succeed.
        MapStorageOwner<NodePrototypeRegistry, PrototypeMap> storage(this, m_MapOwner.Storage);
        m_MapOwner.Storage = nullptr;
        DetachPrototypes();
    }

    void NodePrototypeRegistry::DetachPrototypes()
    {
        while (m_Head != nullptr)
        {
            IDAComponent* node = m_Head;
            m_Head = AsFXNode(node)->GetNextSibling();
            AsFXNode(node)->SetNextSibling(nullptr);
            AsFXNode(node)->SetPrevSibling(nullptr);
        }
        m_Head = nullptr;
        m_Tail = nullptr;
    }

    void NodePrototypeRegistry::ClearMapEntries(PrototypeMap* storage)
    {
        for (PrototypeMap::reverse_iterator entry = storage->rbegin();
             entry != storage->rend(); ++entry)
        {
            entry->second.Reset();
        }
        storage->clear();
    }

    void NodePrototypeRegistry::DestroyMapStorage(PrototypeMap* storage)
    {
        ClearMapEntries(storage);
        delete storage;
        m_Entries = nullptr;
    }

    void NodePrototypeRegistry::Clear()
    {
        DetachPrototypes();
        ClearMapEntries(m_Entries);
        m_Count = 0;
    }

    // The shared embedded/standalone loader retains one IFxNode and
    // its property set until insertion. Header failures close without leaving;
    // record failures leave then close. EH only closes, after releasing owners.
    // Retail: 0x06228b90
    Genresult NodePrototypeRegistry::Load(IFxNodeLibrary* library, IFileSystem* filesys)
    {
        if (filesys->OpenNode(g_NodeLibName) == 0)
            return GR_ALE_LOAD_FAIL;

        ALEChunk chunk;
        chunk.OpenChunk(filesys, g_NodeLibName, 0);
        unsigned long versionBits = 0;
        int count = 0;
        if (chunk.ReadBytes(&versionBits, 4) < 0)
        {
            chunk.CloseChunk();
            return GR_ALE_LOAD_FAIL;
        }
        Genresult result = chunk.ReadBytes(&count, 4);
        if (result < 0)
        {
            chunk.CloseChunk();
            return GR_ALE_LOAD_FAIL;
        }

        for (int index = 0; index < count; ++index)
        {
            char name[256];
            result = chunk.ReadString(name, ALE_NAME_MAX);
            if (result < 0)
                break;
            FixColideFieldAlias(name);

            FLoadedInterfaceReference<IDAComponent> created;
            FLoadedInterfaceReference<IGenericFx> fx;
            ComponentDesc desc;
            desc.Size = sizeof(desc);
            desc.InterfaceName = name;
            result = DACOM_Acquire()->CreateInstance(
                &desc, reinterpret_cast<void**>(&created.Value));
            if (result < 0)
            {
                const std::string message = std::string("Unable to create instance of node \"") +
                    name + "\". Aborting node library load.\n";
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
                      0x3bb, message.c_str());
                break;
            }

            result = created.Value->QueryInterface(
                Iids::g_FXNode, reinterpret_cast<void**>(&fx.Value));
            if (result < 0)
            {
                const std::string message = std::string("DACOM class \"") + name +
                    "\" does not implement IFxNode. Aborting node library load.\n";
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
                      0x3c8, message.c_str());
                break;
            }

            FLoadedInterfaceReference<IFxNodePropertySet> set;
            fx.Value->GetPropertySet(&set.Value);
            ReadNodeLibProperties(&chunk, set.Value, versionBits);
            const char* currentName = nullptr;
            set.Value->GetPropName(0xefa8ce01, &currentName);
            if (currentName == nullptr || currentName[0] == '\0')
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
                      0x3d8, "This node has empty name. Alchemy give new name for this node.");
                currentName = "unnamed";
                unsigned long suffix = 0;
                while (m_Entries->find(library->HashNodeName(currentName)) != m_Entries->end())
                {
                    // The inline loader starts from the fixed literal "unnamed":
                    // every collision retains this base and an empty extension.
                    // Unsigned increment preserves the retail 32-bit counter wrap.
                    ++suffix;
                    std::sprintf(g_ResolvedName, "unnamed#%d", (int)suffix);
                    currentName = g_ResolvedName;
                }
                set.Value->SetPropName(0xefa8ce01, currentName);
                set.Value->GetPropName(0xefa8ce01, &currentName);
            }
            result = library->InsertNode(currentName, fx.Value, nullptr);
        }
        filesys->OpenNode(g_ALELeaveNode);
        chunk.CloseChunk();
        return result;
    }

    CFXNodeLibrary::~CFXNodeLibrary() noexcept(false) {}

    Genresult DACOM_API CFXNodeLibrary::QueryInterface(const char* iid, void** out)
    {
        // LAB_0622afe0: a 2-entry IID table (0624e114) of "1.11_IFxNodeLibrary" and
        // "1.11_IDAComponent", both at offset 0.
        if (Iids::EqualNoNullTest(iid, Iids::g_FXNodeLibrary) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IFxNodeLibrary*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFXNodeLibrary::Release()
    {
        // FUN_0622b0a0 (vtable PTR_LAB_0624e0a4 slot 2): the decrement is guarded against
        // underflow, and the count (+0x28) is re-armed to 1 before the teardown
        // (FUN_0622b140 / FUN_062460e0).
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CFXNodeLibrary();
        ::operator delete(this);
        return 0;
    }

    Genresult DACOM_API CFXNodeLibrary::LoadNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Load(this, filesys);
    }

    Genresult DACOM_API CFXNodeLibrary::SaveNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Save(filesys);
    }

    // Retail: 0x062274b0
    Genresult DACOM_API CFXNodeLibrary::InsertNode(const char* name, IDAComponent* node,
                                                       unsigned long* outHash)
    {
        return m_NodeRegistry.Insert(this, name, node, outHash);
    }

    Genresult DACOM_API CFXNodeLibrary::RemoveNodeByHash(unsigned long hash)
    {
        return m_NodeRegistry.Remove(hash);
    }

    // Retail: 0x06228b00
    Genresult DACOM_API CFXNodeLibrary::EnumerateNodes(NodeLibraryEnumCallback callback, void* context)
    {
        return m_NodeRegistry.Enumerate(callback, context);
    }

    Genresult DACOM_API CFXNodeLibrary::ClearNodeLibrary()
    {
        m_NodeRegistry.Clear();
        return GR_OK;
    }

    // Retail: 0x062277e0
    Genresult DACOM_API CFXNodeLibrary::MakeUniqueName(const char* name, const char** out)
    {
        return m_NodeRegistry.MakeUniqueName(name, out);
    }

    // Retail: 0x06227710
    Genresult DACOM_API CFXNodeLibrary::CreateNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.CreateByHash(hash, out);
    }

    // Retail: 0x06227770
    Genresult DACOM_API CFXNodeLibrary::FindNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.FindWithRef(hash, out);
    }

} // namespace AlchemyImpl

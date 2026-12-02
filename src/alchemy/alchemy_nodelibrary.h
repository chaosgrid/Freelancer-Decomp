// The node library registry shared by CAlchemy's embedded IFxNodeLibrary and the standalone
// g_FXNodeLibrary component: an unsigned-key map owns the node prototypes, and the nodes' own
// Next/Prev links form the borrowed insertion-order list used for enumeration and saving.
//
// Retail: alchemy.dll, Src\Alchemy\g_FXNodeLibrary.cpp.

#pragma once

#include "alchemy_types.h"
#include "alchemy_common.h"
#include <map>

// The independent retail constructor/destructor chains are 0622a620/06202550
// and 06201010/06201190; shared registry operations start at 062273c0.
namespace AlchemyImpl
{
    using ::IFxNodeLibrary;

    struct AlchemyComponentReference
    {
        AlchemyComponentReference() : m_Component(nullptr) {}
        explicit AlchemyComponentReference(IDAComponent* value) : m_Component(value)
        {
            if (m_Component != nullptr)
                m_Component->AddRef();
        }
        AlchemyComponentReference(const AlchemyComponentReference& other)
            : AlchemyComponentReference(other.m_Component) {}
        ~AlchemyComponentReference() { Reset(); }
        AlchemyComponentReference& operator=(const AlchemyComponentReference&) = delete;

        void Reset()
        {
            if (m_Component != nullptr)
            {
                m_Component->Release();
                m_Component = nullptr;
            }
        }

        IDAComponent* m_Component;
    };

    class NodePrototypeRegistry
    {
    public:
        NodePrototypeRegistry()
            : m_Entries(new PrototypeMap), m_MapOwner(this, m_Entries),
              m_Count(0), m_Head(nullptr), m_Tail(nullptr) {}
        ~NodePrototypeRegistry() noexcept(false);
        NodePrototypeRegistry(const NodePrototypeRegistry&) = delete;
        NodePrototypeRegistry& operator=(const NodePrototypeRegistry&) = delete;

        IDAComponent* Find(unsigned long hash);
        Genresult FindWithRef(unsigned long hash, IDAComponent** out);
        Genresult Insert(IFxNodeLibrary* library, const char* name, IDAComponent* node,
                         unsigned long* outHash);
        Genresult Remove(unsigned long hash);
        Genresult Enumerate(NodeLibraryEnumCallback callback, void* context);
        Genresult Load(IFxNodeLibrary* library, IFileSystem* filesys);
        void Clear();
        void Destroy();
        unsigned long Count() const { return m_Count; }
        const unsigned long* CountAddress() const { return &m_Count; }
        IDAComponent* First() const { return m_Head; }

    private:
        IDAComponent* UnlinkPrototype(IDAComponent* node);
        using PrototypeMap = std::map<unsigned long, AlchemyComponentReference>;
        struct MapStorageOwner
        {
            MapStorageOwner(NodePrototypeRegistry* inOwner, PrototypeMap* inStorage)
                : owner(inOwner), storage(inStorage) {}
            ~MapStorageOwner() noexcept(false);
            MapStorageOwner(const MapStorageOwner&) = delete;
            MapStorageOwner& operator=(const MapStorageOwner&) = delete;

            NodePrototypeRegistry* owner;
            PrototypeMap* storage;
        };
        void DetachPrototypes();
        void ClearMapEntries(PrototypeMap* storage);
        void DestroyMapStorage(PrototypeMap* storage);
        PrototypeMap* m_Entries;
        MapStorageOwner m_MapOwner;
        unsigned long m_Count;
        IDAComponent* m_Head;
        IDAComponent* m_Tail;
    };

    class CFXNodeLibrary final : public IFxNodeLibrary
    {
    public:
        CFXNodeLibrary()
            : m_RefCount(1)
        {
        }

        ~CFXNodeLibrary() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API LoadNodeLibrary(IFileSystem* filesys) override;
        Genresult DACOM_API SaveNodeLibrary(IFileSystem* filesys) override;
        unsigned long DACOM_API HashNodeName(const char* name) override
        {
            return HashNameCRC(name);
        }
        // FUN_062274b0 RET 0x10: name, prototype, optional output hash.
        Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                       unsigned long* outHash) override;
        Genresult DACOM_API RemoveNodeByHash(unsigned long hash) override;
        // FUN_06228b00: enumerate this object's own node-lib entries,
        // Callback(Node, Context) cdecl, stop at first nonzero result.
        Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API ClearNodeLibrary() override;
        // FUN_062277e0: "#N" collision-avoidance MakeUniqueName, checked
        // against this object's own table (not CAlchemy's).
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        // LAB_06227710: find the prototype by hash, then CloneNode(Out).
        // Miss = GR_ALE_CREATE_FAIL (-8), output untouched.
        Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) override;
        // LAB_06227770: find CRC in this object's own table, out = stored
        // node, AddRef.
        Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) override;

    private:
        IDAComponent* FindNodeEntry(unsigned long hash);
        Genresult InsertNodeByName(const char* name, IDAComponent* node,
                                  unsigned long* outHash = nullptr);
        void ClearNodeList();

        unsigned long m_RefCount;
        NodePrototypeRegistry m_NodeRegistry;
    };

} // namespace AlchemyImpl

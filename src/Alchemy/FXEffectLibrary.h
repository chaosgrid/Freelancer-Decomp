// CFXEffectLibrary, the effect library component (IFxEffectLibrary): a registry of effect
// archetypes by key, loading and saving ALE files, and creating effects from archetypes.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#pragma once

#include "AlchemyInternal.h"
#include <map>

namespace AlchemyImpl
{
    class CFXEffectLibrary final : public IFxEffectLibrary
    {
    public:
        CFXEffectLibrary()
            : m_RefCount(1), m_Entries(new ArchetypeMap), m_MapOwner(this, m_Entries),
              m_Head(nullptr), m_Tail(nullptr), m_EntryCount(0)
        {
        }

        ~CFXEffectLibrary() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary) override;
        Genresult DACOM_API InsertArchetype(IFxEffectArchetype* archetype,
                                            unsigned long* outHash) override;
        Genresult DACOM_API RemoveByHash(unsigned long hash) override;
        Genresult DACOM_API CreateEffect(IDAComponent* /*Unused*/, void* key, IFxEffect** out) override;
        Genresult DACOM_API SaveALE(IFileSystem* filesys) override;
        Genresult DACOM_API LoadALE(IFileSystem* filesys) override;
        Genresult DACOM_API ClearEffects() override;
        Genresult DACOM_API EnumerateArchetypes(EffectLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API FindByHash(unsigned long hash, IFxEffectArchetype** out) override;
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        Genresult DACOM_API RemapAllRec16FieldD(unsigned long oldID, unsigned long newID) override;
        Genresult DACOM_API Initialize(Aggdesc* /*Desc*/) override
        {
            ClearEffects();
            return GR_OK;
        }

    private:
        struct ALELibEntry
        {
            struct ArchetypeReference
            {
                ArchetypeReference() : m_Archetype(nullptr) {}
                explicit ArchetypeReference(IFxEffectArchetype* value) : m_Archetype(value)
                {
                    if (m_Archetype != nullptr)
                        m_Archetype->AddRef();
                }
                ArchetypeReference(const ArchetypeReference& other)
                    : ArchetypeReference(other.m_Archetype) {}
                ~ArchetypeReference() { Reset(); }
                ArchetypeReference& operator=(const ArchetypeReference&) = delete;
                void Reset()
                {
                    if (m_Archetype != nullptr)
                    {
                        m_Archetype->Release();
                        m_Archetype = nullptr;
                    }
                }
                IFxEffectArchetype* m_Archetype;
            };

            explicit ALELibEntry(const ArchetypeReference& value)
                : next(nullptr), prev(nullptr), reference(value) {}
            ALELibEntry* next;
            ALELibEntry* prev;
            ArchetypeReference reference;
        };

        using ArchetypeMap = std::map<unsigned long, ALELibEntry>;
        struct MapStorageOwner
        {
            MapStorageOwner(CFXEffectLibrary* inOwner, ArchetypeMap* inStorage)
                : owner(inOwner), storage(inStorage) {}
            ~MapStorageOwner() noexcept(false);
            MapStorageOwner(const MapStorageOwner&) = delete;
            MapStorageOwner& operator=(const MapStorageOwner&) = delete;

            CFXEffectLibrary* owner;
            ArchetypeMap* storage;
        };

        unsigned char ContainsHash(unsigned long hash) const;

        void ClearEffectList();
        void DetachEffectList();
        void ClearMapEntries(ArchetypeMap* storage);
        void DestroyMapStorage(ArchetypeMap* storage);

        unsigned long m_RefCount;
        ArchetypeMap* m_Entries;
        MapStorageOwner m_MapOwner;
        ALELibEntry* m_Head;
        ALELibEntry* m_Tail;
        unsigned long m_EntryCount;
    };

} // namespace AlchemyImpl

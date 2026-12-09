// The built-in INI parser: the lexer, the section and key database, the IProfileParser object that
// serves them and the "ProfileParser" / "ProfileParser2" component factories.
//
// SetINIConfig of the component manager (DACOM.cpp) loads DACOM.INI through the ProfileParser2
// face declared in DACOMInternal.h; the public IProfileParser is in src/include/DACOM/DACOM.h.
//
// Retail: dacom.dll, the profile parser code.

#include "DACOMInternal.h"
#include "LuaProfile/LuaProfile.h"
#include "Port/MsvcrtCompat.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

// Types and helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------------------
    // INI database (the built-in profile parser's storage)

    // Retail 0x8-byte key record: ctor FUN_065b1000, dtor FUN_065b1080. Value is null for a
    // line without '=' (distinct from an empty value).
    struct INIKeyValue
    {
        INIKeyValue(const char* keyIn, const char* valueIn)
            : Key(DuplicateString(keyIn))
            , Value(DuplicateString(valueIn))
        {
        }

        ~INIKeyValue()
        {
            FreeString(Key);
            Key = nullptr;
            FreeString(Value);
            Value = nullptr;
        }

        INIKeyValue(const INIKeyValue&) = delete;
        INIKeyValue& operator=(const INIKeyValue&) = delete;

        char* Key;
        char* Value;
    };

    // Retail 0x10-byte section: {Name, std::list<INIKeyValue*>}. Ctor FUN_065b10b0, dtor
    // FUN_065b1110. The section pointer itself is the IProfileParser section handle
    // (FUN_065b1560 is the identity cast).
    class INISection
    {
    public:
        explicit INISection(const char* nameIn) : Name(DuplicateString(nameIn)) {}

        ~INISection()
        {
            FreeString(Name);
            Name = nullptr;
            for (std::list<INIKeyValue*>::iterator it = Keys.begin(); it != Keys.end(); it = Keys.erase(it))
            {
                if (*it != nullptr)
                    delete *it;
            }
        }

        INISection(const INISection&) = delete;
        INISection& operator=(const INISection&) = delete;

        // A failed allocation stores a null record, as retail does.
        // Retail: 0x065b11c0
        bool AddKey(const char* key, const char* value)
        {
            INIKeyValue* pair = new (std::nothrow) INIKeyValue(key, value);
            Keys.push_back(pair);
            return true;
        }

        // LineNumber is 1-based. "key = value", or the bare key when the
        // line had no '='. The "key = value" path is an unbounded sprintf, as retail.
        // Retail: 0x065b1230
        bool GetLine(int lineNumber, unsigned int bufferSize, char* buffer) const
        {
            std::list<INIKeyValue*>::const_iterator it = FindLine(lineNumber);
            if (it == Keys.end())
                return false;
            const INIKeyValue* pair = *it;
            if (pair->Value != nullptr)
            {
                sprintf(buffer, "%s = %s", pair->Key, pair->Value);
                return true;
            }
            strncpy(buffer, pair->Key, bufferSize);
            buffer[bufferSize - 1] = '\0';
            return true;
        }

        // The length GetLine would produce (0 when out of range).
        // Retail: 0x065b12a0
        int GetLineLength(int lineNumber) const
        {
            std::list<INIKeyValue*>::const_iterator it = FindLine(lineNumber);
            if (it == Keys.end())
                return 0;
            const INIKeyValue* pair = *it;
            const int keyLength = (int)(std::strlen(pair->Key));
            if (pair->Value == nullptr)
                return keyLength;
            return keyLength + (int)(std::strlen(pair->Value)) + 3;
        }

        // First key with _stricmp == 0. A key without a value yields "".
        // Retail: 0x065b1300
        bool GetValue(const char* key, unsigned int bufferSize, char* buffer) const
        {
            for (std::list<INIKeyValue*>::const_iterator it = Keys.begin(); it != Keys.end(); ++it)
            {
                const INIKeyValue* pair = *it;
                if (_stricmp(pair->Key, key) != 0)
                    continue;
                if (pair->Value != nullptr)
                {
                    strncpy(buffer, pair->Value, bufferSize);
                    buffer[bufferSize - 1] = '\0';
                    return true;
                }
                buffer[0] = '\0';
                return true;
            }
            return false;
        }

        // Retail: 0x065b1380
        int GetValueLength(const char* key) const
        {
            for (std::list<INIKeyValue*>::const_iterator it = Keys.begin(); it != Keys.end(); ++it)
            {
                const INIKeyValue* pair = *it;
                if (_stricmp(pair->Key, key) != 0)
                    continue;
                if (pair->Value == nullptr)
                    return 0;
                return (int)(std::strlen(pair->Value));
            }
            return 0;
        }

        char* Name;
        std::list<INIKeyValue*> Keys;

    private:
        // The walk shared by 065b1230 / 065b12a0: n < 1 or past the end -> end().
        std::list<INIKeyValue*>::const_iterator FindLine(int lineNumber) const
        {
            if (lineNumber < 1)
                return Keys.end();
            std::list<INIKeyValue*>::const_iterator it = Keys.begin();
            if (it == Keys.end())
                return it;
            int remaining = lineNumber;
            while (--remaining != 0)
            {
                ++it;
                if (it == Keys.end())
                    return it;
            }
            return it;
        }
    };

    // Lexer token codes (retail FUN_065b1cc0 return values).
    enum INIToken : int
    {
        INI_TOKEN_WORD = 0,
        INI_TOKEN_INCLUDE = 1,
        INI_TOKEN_OPEN_BRACKET = 2,
        INI_TOKEN_CLOSE_BRACKET = 3,
        INI_TOKEN_EQUALS = 4,
        INI_TOKEN_OVERFLOW = 100,
        INI_TOKEN_NEWLINE = 0x65,
        INI_TOKEN_END = 0x66,
    };

    // Retail 0x418-byte lexer: {+0 Buffer, +4 Size, +8 Cursor, +0xC Current, +0x10 Text[0x400],
    // +0x410 Length, +0x414 m_LastToken}. Ctor FUN_065b1b40, dtor FUN_065b1b60.
    class INILexer
    {
    public:
        INILexer() : m_Buffer(nullptr), m_Size(0) { Reset(); }

        ~INILexer()
        {
            delete[] m_Buffer;
            m_Buffer = nullptr;
        }

        INILexer(const INILexer&) = delete;
        INILexer& operator=(const INILexer&) = delete;

        // The whole file into one buffer ("rb"). A short read frees the
        // buffer and fails without resetting the cursor.
        // Retail: 0x065b1b80
        bool LoadFile(const char* path)
        {
            delete[] m_Buffer;
            m_Buffer = nullptr;
            FILE* file = fopen(path, "rb");
            if (file == nullptr)
            {
                Reset();
                return false;
            }
            fseek(file, 0, SEEK_END);
            const long fileSize = ftell(file);
            fseek(file, 0, SEEK_SET);
            m_Buffer = new char[(size_t)fileSize];
            if (fread(m_Buffer, 1, (size_t)fileSize, file) != (size_t)fileSize)
            {
                delete[] m_Buffer;
                m_Buffer = nullptr;
                fclose(file);
                return false;
            }
            m_Size = (unsigned int)fileSize;
            fclose(file);
            Reset();
            return true;
        }

        // Copy of the caller's buffer.
        // Retail: 0x065b1c30
        bool LoadBuffer(const char* source, unsigned int sourceSize)
        {
            delete[] m_Buffer;
            m_Buffer = nullptr;
            m_Buffer = new char[sourceSize];
            std::memcpy(m_Buffer, source, sourceSize);
            m_Cursor = m_Buffer;
            m_Size = sourceSize;
            Reset();
            return true;
        }

        // Retail: 0x065b1f70
        int Next()
        {
            m_LastToken = Scan();
            return m_LastToken;
        }

        // The inline "read one char" every retail lexer path repeats: past the end -> -1.
        void Advance()
        {
            if (m_Cursor < m_Buffer + m_Size)
            {
                m_Current = (signed char)(*m_Cursor);
                ++m_Cursor;
            }
            else
            {
                m_Current = -1;
            }
        }

        const char* GetText() const { return m_Text; }
        int GetLength() const { return m_Length; }

    private:
        // Retail +0x10. A word longer than 0x400 chars runs past it into Length, exactly as
        // the retail loop (no bound) does.
        char m_Text[0x400];
        int m_Length;

        // Retail: 0x065b1ca0
        void Reset()
        {
            m_Length = 0;
            m_Current = '\n';
            m_Cursor = m_Buffer;
        }

        // Retail: 0x065b1c90
        void TerminateText() { m_Text[m_Length] = '\0'; }

        int SingleCharToken(int token)
        {
            m_Text[0] = (char)m_Current;
            ++m_Length;
            TerminateText();
            Advance();
            return token;
        }

        // Retail FUN_065b1cc0 (switch on Current + 1, jump table 065b1ee8 / index 065b1f08).
        int Scan()
        {
            m_Length = 0;
            for (;;)
            {
                switch (m_Current)
                {
                case -1:
                    return INI_TOKEN_END;
                case '\t':
                case '\r':
                case ' ':
                    Advance();
                    continue;
                case ';':
                    // Comment: up to (and keeping current) the newline, or the end.
                    for (;;)
                    {
                        if (!(m_Cursor < m_Buffer + m_Size))
                        {
                            m_Current = -1;
                            break;
                        }
                        m_Current = (signed char)(*m_Cursor);
                        ++m_Cursor;
                        if (m_Current == '\n' || m_Current == -1)
                            break;
                    }
                    m_Length = 0;
                    continue;
                case '\n':
                    return SingleCharToken(INI_TOKEN_NEWLINE);
                case '[':
                    return SingleCharToken(INI_TOKEN_OPEN_BRACKET);
                case ']':
                    return SingleCharToken(INI_TOKEN_CLOSE_BRACKET);
                case '=':
                    return SingleCharToken(INI_TOKEN_EQUALS);
                default:
                    break;
                }

                // Word (065b1d45): everything up to a delimiter or the end. strchr also matches
                // a NUL byte (it finds the terminator), so NUL ends a word too.
                do
                {
                    m_Text[m_Length] = (char)m_Current;
                    ++m_Length;
                    Advance();
                } while (std::strchr(" \r\n\t[];=", m_Current) == nullptr && m_Current != -1);
                TerminateText();
                return _stricmp(m_Text, "@include") == 0 ? INI_TOKEN_INCLUDE : INI_TOKEN_WORD;
            }
        }

        char* m_Buffer;
        unsigned int m_Size;
        char* m_Cursor;
        int m_Current;
        int m_LastToken;
    };

    // Retail database at parser object +0x08: {std::list<INISection*> sorted by name,
    // m_CurrentSection}. Ctor FUN_065b13e0, dtor FUN_065b1420.
    class INIDatabase
    {
    public:
        INIDatabase() : m_CurrentSection(nullptr) { LoadFile(nullptr); }

        ~INIDatabase() { Clear(); }

        INIDatabase(const INIDatabase&) = delete;
        INIDatabase& operator=(const INIDatabase&) = delete;

        // A null path just empties the database.
        // Retail: 0x065b1480
        bool LoadFile(const char* path)
        {
            Clear();
            m_CurrentSection = nullptr;
            if (path == nullptr)
                return true;
            return ParseFile(path);
        }

        // Retail: 0x065b14b0
        bool LoadBuffer(const char* source, unsigned int sourceSize)
        {
            Clear();
            m_CurrentSection = nullptr;
            if (source == nullptr)
                return true;
            return ParseBuffer(source, sourceSize);
        }

        // Retail: 0x065b14f0
        void Clear()
        {
            for (std::list<INISection*>::iterator it = Sections.begin(); it != Sections.end(); it = Sections.erase(it))
            {
                if (*it != nullptr)
                    delete *it;
            }
        }

        // Retail FUN_065b1570 (thunk FUN_065b1550): the list is sorted, so the walk stops at the
        // first name that sorts after the one asked for.
        INISection* FindSection(const char* name) const
        {
            for (std::list<INISection*>::const_iterator it = Sections.begin(); it != Sections.end(); ++it)
            {
                const int order = _stricmp((*it)->Name, name);
                if (order == 0)
                    return *it;
                if (order > 0)
                    return nullptr;
            }
            return nullptr;
        }

        // Retail: 0x065b1560
        static INISection* SectionFromHandle(void* handle) { return static_cast<INISection*>(handle); }

        std::list<INISection*> Sections;

    private:
        // Inserted before the first section that sorts after it, so
        // duplicates are kept and a new one lands behind its equals.
        // Retail: 0x065b15c0
        INISection* AddSection(const char* name)
        {
            std::list<INISection*>::iterator position = Sections.begin();
            while (position != Sections.end() && _stricmp((*position)->Name, name) <= 0)
                ++position;
            INISection* section = new (std::nothrow) INISection(name);
            Sections.insert(position, section);
            return section;
        }

        // Space-joins tokens until StopToken, a newline or the end
        // (the end reports a newline). 100 when the phrase would not fit.
        // Retail: 0x065b1650
        static int ReadPhrase(INILexer& lexer, int stopToken, int maxLength, char* out)
        {
            bool first = true;
            int used = 0;
            int token = lexer.Next();
            if (token == INI_TOKEN_OVERFLOW)
            {
                out[used] = '\0';
                return token;
            }
            for (;;)
            {
                if (token == INI_TOKEN_NEWLINE)
                {
                    out[used] = '\0';
                    return token;
                }
                if (token == INI_TOKEN_END)
                {
                    out[used] = '\0';
                    return INI_TOKEN_NEWLINE;
                }
                if (token == stopToken)
                {
                    out[used] = '\0';
                    return token;
                }
                if (used + lexer.GetLength() + 1 >= maxLength - 1)
                {
                    out[used] = '\0';
                    return INI_TOKEN_OVERFLOW;
                }
                if (!first)
                {
                    out[used] = ' ';
                    ++used;
                }
                std::strcpy(out + used, lexer.GetText());
                first = false;
                used += lexer.GetLength();
                token = lexer.Next();
                if (token == INI_TOKEN_OVERFLOW)
                {
                    out[used] = '\0';
                    return token;
                }
            }
        }

        // Retail: 0x065b16f0
        bool ParseFile(const char* path)
        {
            INILexer lexer;
            if (!lexer.LoadFile(path))
                return false;
            return Parse(lexer, path);
        }

        // Retail: 0x065b1760
        bool ParseBuffer(const char* source, unsigned int sourceSize)
        {
            INILexer lexer;
            if (!lexer.LoadBuffer(source, sourceSize))
                return false;
            return Parse(lexer, "(local buffer)");
        }

        // "first tail" when the phrase after the first word is not empty.
        static void BuildKey(char* out, const char* first, const char* tail)
        {
            if (std::strlen(tail) != 0)
                sprintf(out, "%s %s", first, tail);
            else
                std::strcpy(out, first);
        }

        // Retail FUN_065b17d0 (jump table 065b1abc). Unexpected input hits
        // INT3 exactly where retail has one. A key before the first section dereferences the
        // null m_CurrentSection, as retail does (no check).
        bool Parse(INILexer& lexer, const char* sourceName)
        {
            char first[0x40c];
            char drive[0x100];
            char directory[0x100];
            char tail[0x404];
            char fileName[0x104];
            char extension[0x104];
            char line[0xc04];
            char value[0x400];

            int token = lexer.Next();
            while (token != INI_TOKEN_END)
            {
                switch (token)
                {
                case INI_TOKEN_WORD:
                {
                    std::strcpy(first, lexer.GetText());
                    const int tailResult = ReadPhrase(lexer, INI_TOKEN_EQUALS, 0x400, tail);
                    if (tailResult == INI_TOKEN_EQUALS)
                    {
                        if (ReadPhrase(lexer, INI_TOKEN_NEWLINE, 0x400, value) != INI_TOKEN_NEWLINE)
                        {
                            __debugbreak();
                            return false;
                        }
                        BuildKey(line, first, tail);
                        m_CurrentSection->AddKey(line, value);
                    }
                    else if (tailResult == INI_TOKEN_NEWLINE)
                    {
                        BuildKey(line, first, tail);
                        m_CurrentSection->AddKey(line, nullptr);
                    }
                    else
                    {
                        __debugbreak();
                        return false;
                    }
                    break;
                }
                case INI_TOKEN_INCLUDE:
                {
                    if (lexer.Next() != INI_TOKEN_WORD)
                        return false;
                    _splitpath(lexer.GetText(), drive, directory, fileName, extension);
                    if (drive[0] == '\0' && directory[0] != '\\')
                    {
                        // Relative include: next to the file being parsed.
                        _splitpath(sourceName, drive, directory, fileName, extension);
                        sprintf(line, "%s%s%s", drive, directory, lexer.GetText());
                    }
                    else
                    {
                        std::strcpy(line, lexer.GetText());
                    }
                    ParseFile(line); // result ignored
                    lexer.Advance();
                    break;
                }
                case INI_TOKEN_OPEN_BRACKET:
                {
                    const int nameResult = ReadPhrase(lexer, INI_TOKEN_CLOSE_BRACKET, 0x400, first);
                    if (nameResult == INI_TOKEN_CLOSE_BRACKET)
                    {
                        m_CurrentSection = AddSection(first);
                    }
                    else if (nameResult != INI_TOKEN_NEWLINE)
                    {
                        __debugbreak();
                        return false;
                    }
                    break;
                }
                case INI_TOKEN_NEWLINE:
                    break;
                default:
                    // Token 100 and 3..0x63: INT3, then keep going.
                    __debugbreak();
                    break;
                }
                token = lexer.Next();
            }
            return true;
        }

        INISection* m_CurrentSection;
    };

    // ---------------------------------------------------------------------------------------
    // Built-in profile parser

    class CProfileParserObject;

    // Inner (non-delegating) unknown at parser object +0x1c, vtable 065b7168.
    class CProfileParserInner final : public IDAComponent
    {
    public:
        explicit CProfileParserInner(CProfileParserObject* ownerIn) : m_RefCount(1), m_Owner(ownerIn) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        // Retail: 0x065b4740
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

    private:
        unsigned long m_RefCount;
        CProfileParserObject* m_Owner;
    };

    // Retail 0x28-byte parser object built by FUN_065b4750: +0 IProfileParser (065b7144),
    // +4 IProfileParser2 (065b7118), +8 database, +0x18 outer, +0x1c inner unknown.
    class CProfileParserObject final : public IProfileParser, public IProfileParser2
    {
    public:
        CProfileParserObject() : m_Outer(nullptr), m_Inner(this) {}

        // Retail FUN_065b4400 (Clear, then the database dtor).
        ~CProfileParserObject() { m_Database.Clear(); }

        CProfileParserObject(const CProfileParserObject&) = delete;
        CProfileParserObject& operator=(const CProfileParserObject&) = delete;

        // Both faces forward their IDAComponent slots to the outer unknown
        // (065b4960/4970/4980, adjustors 065b49e0/49f0/4a00).
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Outer->QueryInterface(iid, out);
        }

        unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }

        unsigned long DACOM_API Release() override { return m_Outer->Release(); }

        // Load an INI file. Flag 1 is refused.
        // Retail: 0x065b4430
        Genresult DACOM_API LoadFile(const char* path, unsigned int flags) override
        {
            if ((flags & 1) != 0)
                return GR_GENERIC;
            return m_Database.LoadFile(path) ? GR_OK : GR_GENERIC;
        }

        // Callback(this, section name, Context) for every section, in
        // sorted order; a zero return stops the walk and returns 0.
        // Retail: 0x065b4460
        int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) override
        {
            if (callback == nullptr)
                return 0;
            for (std::list<INISection*>::iterator it = m_Database.Sections.begin(); it != m_Database.Sections.end();
                 ++it)
            {
                if (callback(static_cast<IProfileParser*>(this), (*it)->Name, context) == 0)
                    return 0;
            }
            return 1;
        }

        // Retail: 0x065b45a0
        Genresult DACOM_API LoadFromMemory(const char* buffer, unsigned int size) override
        {
            return m_Database.LoadBuffer(buffer, size) ? GR_OK : GR_GENERIC;
        }

        // Only flags == 3 is answered.
        // Retail: 0x065b44b0
        void* DACOM_API OpenSection(const char* name, unsigned int flags) override
        {
            if (flags != 3)
                return nullptr;
            return m_Database.FindSection(name);
        }

        // Retail: 0x065b44d0
        int DACOM_API CloseSection(void* /*Handle*/) override { return 1; }

        // Strlen of the line written, or with no buffer the length the
        // line would need. Index is 0-based here and 1-based in the section.
        // Retail: 0x065b44e0
        int DACOM_API ReadLine(void* handle, int index, char* buffer, unsigned int bufferSize) override
        {
            INISection* section = INIDatabase::SectionFromHandle(handle);
            if (section == nullptr)
                return 0;
            if (buffer == nullptr)
                return section->GetLineLength(index + 1);
            if (!section->GetLine(index + 1, bufferSize, buffer))
                return 0;
            return (int)(std::strlen(buffer));
        }

        // Same contract for a key's value.
        // Retail: 0x065b4540
        int DACOM_API GetString(void* handle, const char* key, char* buffer, unsigned int bufferSize) override
        {
            INISection* section = INIDatabase::SectionFromHandle(handle);
            if (section == nullptr)
                return 0;
            if (buffer == nullptr)
                return section->GetValueLength(key);
            if (!section->GetValue(key, bufferSize, buffer))
                return 0;
            return (int)(std::strlen(buffer));
        }

        // Visitor->Visit(face, section name, nullptr, Context).
        // Retail: 0x065b45c0
        int DACOM_API EnumerateSections(IProfileParserVisitor* visitor, void* context) override
        {
            if (visitor == nullptr)
                return 0;
            for (std::list<INISection*>::iterator it = m_Database.Sections.begin(); it != m_Database.Sections.end();
                 ++it)
            {
                if (visitor->Visit(static_cast<IProfileParser2*>(this), (*it)->Name, nullptr, context) == 0)
                    return 0;
            }
            return 1;
        }

        // Visitor->Visit(face, key, value, Context) for one section.
        // Retail: 0x065b4620
        int DACOM_API EnumerateKeys(IProfileParserVisitor* visitor, void* handle, void* context) override
        {
            if (visitor == nullptr || handle == nullptr)
                return 0;
            INISection* section = INIDatabase::SectionFromHandle(handle);
            if (section == nullptr)
                return 0;
            for (std::list<INIKeyValue*>::iterator it = section->Keys.begin(); it != section->Keys.end(); ++it)
            {
                if (visitor->Visit(static_cast<IProfileParser2*>(this), (*it)->Key, (*it)->Value, context) == 0)
                    return 0;
            }
            return 1;
        }

        // Post-construction init, always 0.
        // Retail: 0x065b4420
        Genresult Initialize(ComponentDesc* /*Desc*/) { return GR_OK; }

        // The aggregate wiring: without an outer the inner unknown is the outer; with one, the
        // outer receives the inner unknown.
        void AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
        {
            m_Outer = outer;
            if (outer == nullptr)
                m_Outer = &m_Inner;
            else
                *innerOut = static_cast<IDAComponent*>(&m_Inner);
        }

    private:
        INIDatabase m_Database;
        IDAComponent* m_Outer;
        CProfileParserInner m_Inner;
    };

    // Retail QI table 065b7174: {iid, face}. Retail stores the byte offset of the face (0 / 4);
    // the port's object layout is its own, so the face is named instead. Neither record uses
    // the high-bit (indirect) form the generic retail walk also supports.
    enum class ParserFace
    {
        PROFILE_PARSER,
        PROFILE_PARSER2,
    };

    struct ParserQueryRecord
    {
        const char* InterfaceID;
        ParserFace Face;
    };

    const ParserQueryRecord g_ParserQueryTable[] = {
        {Iids::g_ProfileParser, ParserFace::PROFILE_PARSER},
        {Iids::g_ProfileParser2, ParserFace::PROFILE_PARSER2},
        {nullptr, ParserFace::PROFILE_PARSER},
    };

    // Table walk with strcmp; the face is AddRef'd (which reaches the
    // outer) and returned. A miss writes null and returns -3.
    // Retail: 0x065b4860
    Genresult DACOM_API CProfileParserInner::QueryInterface(const char* iid, void** out)
    {
        for (int index = 0; g_ParserQueryTable[index].InterfaceID != nullptr; ++index)
        {
            if (std::strcmp(g_ParserQueryTable[index].InterfaceID, iid) != 0)
                continue;
            IDAComponent* face = nullptr;
            if (g_ParserQueryTable[index].Face == ParserFace::PROFILE_PARSER)
                face = static_cast<IProfileParser*>(m_Owner);
            else
                face = static_cast<IProfileParser2*>(m_Owner);
            face->AddRef();
            *out = face;
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // At zero the count is reset to 1 and the owner object deleted.
    // Retail: 0x065b4920
    unsigned long DACOM_API CProfileParserInner::Release()
    {
        if (m_RefCount > 0)
            --m_RefCount;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        CProfileParserObject* object = m_Owner;
        if (object != nullptr)
            delete object;
        return 0;
    }
} // namespace

// The descriptor is the 0x14-byte aggregate form: +4 the factory
// name, +8 the controlling outer unknown, +0xC the inner-unknown output.
// Retail: 0x065b4750
Genresult DACOM_API CProfileParserFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    AggregatedComponentDesc* aggregate = static_cast<AggregatedComponentDesc*>(desc);
    if (aggregate->Size != sizeof(AggregatedComponentDesc) || std::strcmp(aggregate->InterfaceName, m_Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CProfileParserObject* object = new (std::nothrow) CProfileParserObject();
    if (object == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    IDAComponent* outerIn = aggregate->Outer;
    object->AttachOuter(outerIn, aggregate->InnerOut);

    const Genresult result = object->Initialize(desc);
    if (result != GR_OK)
    {
        if (aggregate->InnerOut != nullptr)
            *aggregate->InnerOut = nullptr;
        delete object;
        *instance = nullptr;
        return result;
    }
    *instance = static_cast<IProfileParser*>(object);
    return GR_OK;
}

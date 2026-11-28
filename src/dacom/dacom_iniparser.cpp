// The built-in INI parser: the lexer, the section and key database, the IProfileParser object that
// serves them and the "ProfileParser" / "ProfileParser2" component factories.
//
// SetINIConfig of the component manager (dacom.cpp) loads DACOM.INI through the ProfileParser2
// face declared in dacom_internal.h; the public IProfileParser is in src/include/dacom.h.
//
// Retail: dacom.dll, the profile parser code.

#include "dacom_internal.h"
#include "luaprofile.h"
#include "msvcrt_compat.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

namespace
{
    // ---------------------------------------------------------------------------------------
    // INI database (the built-in profile parser's storage)

    // Retail 0x8-byte key record: ctor FUN_065b1000, dtor FUN_065b1080. Value is null for a
    // line without '=' (distinct from an empty value).
    struct FIniKeyValue
    {
        FIniKeyValue(const char* KeyIn, const char* ValueIn)
            : Key(DuplicateString(KeyIn))
            , Value(DuplicateString(ValueIn))
        {
        }

        ~FIniKeyValue()
        {
            FreeString(Key);
            Key = nullptr;
            FreeString(Value);
            Value = nullptr;
        }

        FIniKeyValue(const FIniKeyValue&) = delete;
        FIniKeyValue& operator=(const FIniKeyValue&) = delete;

        char* Key;
        char* Value;
    };

    // Retail 0x10-byte section: {Name, std::list<FIniKeyValue*>}. Ctor FUN_065b10b0, dtor
    // FUN_065b1110. The section pointer itself is the IProfileParser section handle
    // (FUN_065b1560 is the identity cast).
    class FIniSection
    {
    public:
        explicit FIniSection(const char* NameIn) : Name(DuplicateString(NameIn)) {}

        ~FIniSection()
        {
            FreeString(Name);
            Name = nullptr;
            for (std::list<FIniKeyValue*>::iterator It = Keys.begin(); It != Keys.end(); It = Keys.erase(It))
            {
                if (*It != nullptr)
                    delete *It;
            }
        }

        FIniSection(const FIniSection&) = delete;
        FIniSection& operator=(const FIniSection&) = delete;

        // Retail FUN_065b11c0. A failed allocation stores a null record, as retail does.
        bool AddKey(const char* Key, const char* Value)
        {
            FIniKeyValue* Pair = new (std::nothrow) FIniKeyValue(Key, Value);
            Keys.push_back(Pair);
            return true;
        }

        // Retail FUN_065b1230. LineNumber is 1-based. "key = value", or the bare key when the
        // line had no '='. The "key = value" path is an unbounded sprintf, as retail.
        bool GetLine(int LineNumber, unsigned int BufferSize, char* Buffer) const
        {
            std::list<FIniKeyValue*>::const_iterator It = FindLine(LineNumber);
            if (It == Keys.end())
                return false;
            const FIniKeyValue* Pair = *It;
            if (Pair->Value != nullptr)
            {
                sprintf(Buffer, "%s = %s", Pair->Key, Pair->Value);
                return true;
            }
            strncpy(Buffer, Pair->Key, BufferSize);
            Buffer[BufferSize - 1] = '\0';
            return true;
        }

        // Retail FUN_065b12a0: the length GetLine would produce (0 when out of range).
        int GetLineLength(int LineNumber) const
        {
            std::list<FIniKeyValue*>::const_iterator It = FindLine(LineNumber);
            if (It == Keys.end())
                return 0;
            const FIniKeyValue* Pair = *It;
            const int KeyLength = (int)(std::strlen(Pair->Key));
            if (Pair->Value == nullptr)
                return KeyLength;
            return KeyLength + (int)(std::strlen(Pair->Value)) + 3;
        }

        // Retail FUN_065b1300: first key with _stricmp == 0. A key without a value yields "".
        bool GetValue(const char* Key, unsigned int BufferSize, char* Buffer) const
        {
            for (std::list<FIniKeyValue*>::const_iterator It = Keys.begin(); It != Keys.end(); ++It)
            {
                const FIniKeyValue* Pair = *It;
                if (_stricmp(Pair->Key, Key) != 0)
                    continue;
                if (Pair->Value != nullptr)
                {
                    strncpy(Buffer, Pair->Value, BufferSize);
                    Buffer[BufferSize - 1] = '\0';
                    return true;
                }
                Buffer[0] = '\0';
                return true;
            }
            return false;
        }

        // Retail FUN_065b1380.
        int GetValueLength(const char* Key) const
        {
            for (std::list<FIniKeyValue*>::const_iterator It = Keys.begin(); It != Keys.end(); ++It)
            {
                const FIniKeyValue* Pair = *It;
                if (_stricmp(Pair->Key, Key) != 0)
                    continue;
                if (Pair->Value == nullptr)
                    return 0;
                return (int)(std::strlen(Pair->Value));
            }
            return 0;
        }

        char* Name;
        std::list<FIniKeyValue*> Keys;

    private:
        // The walk shared by 065b1230 / 065b12a0: n < 1 or past the end -> end().
        std::list<FIniKeyValue*>::const_iterator FindLine(int LineNumber) const
        {
            if (LineNumber < 1)
                return Keys.end();
            std::list<FIniKeyValue*>::const_iterator It = Keys.begin();
            if (It == Keys.end())
                return It;
            int Remaining = LineNumber;
            while (--Remaining != 0)
            {
                ++It;
                if (It == Keys.end())
                    return It;
            }
            return It;
        }
    };

    // Lexer token codes (retail FUN_065b1cc0 return values).
    enum EIniToken : int
    {
        IniTokenWord = 0,
        IniTokenInclude = 1,
        IniTokenOpenBracket = 2,
        IniTokenCloseBracket = 3,
        IniTokenEquals = 4,
        IniTokenOverflow = 100,
        IniTokenNewline = 0x65,
        IniTokenEnd = 0x66,
    };

    // Retail 0x418-byte lexer: {+0 Buffer, +4 Size, +8 Cursor, +0xC Current, +0x10 Text[0x400],
    // +0x410 Length, +0x414 LastToken}. Ctor FUN_065b1b40, dtor FUN_065b1b60.
    class FIniLexer
    {
    public:
        FIniLexer() : Buffer(nullptr), Size(0) { Reset(); }

        ~FIniLexer()
        {
            delete[] Buffer;
            Buffer = nullptr;
        }

        FIniLexer(const FIniLexer&) = delete;
        FIniLexer& operator=(const FIniLexer&) = delete;

        // Retail FUN_065b1b80: the whole file into one buffer ("rb"). A short read frees the
        // buffer and fails without resetting the cursor.
        bool LoadFile(const char* Path)
        {
            delete[] Buffer;
            Buffer = nullptr;
            FILE* File = fopen(Path, "rb");
            if (File == nullptr)
            {
                Reset();
                return false;
            }
            fseek(File, 0, SEEK_END);
            const long FileSize = ftell(File);
            fseek(File, 0, SEEK_SET);
            Buffer = new char[(size_t)FileSize];
            if (fread(Buffer, 1, (size_t)FileSize, File) != (size_t)FileSize)
            {
                delete[] Buffer;
                Buffer = nullptr;
                fclose(File);
                return false;
            }
            Size = (unsigned int)FileSize;
            fclose(File);
            Reset();
            return true;
        }

        // Retail FUN_065b1c30: copy of the caller's buffer.
        bool LoadBuffer(const char* Source, unsigned int SourceSize)
        {
            delete[] Buffer;
            Buffer = nullptr;
            Buffer = new char[SourceSize];
            std::memcpy(Buffer, Source, SourceSize);
            Cursor = Buffer;
            Size = SourceSize;
            Reset();
            return true;
        }

        // Retail FUN_065b1f70.
        int Next()
        {
            LastToken = Scan();
            return LastToken;
        }

        // The inline "read one char" every retail lexer path repeats: past the end -> -1.
        void Advance()
        {
            if (Cursor < Buffer + Size)
            {
                Current = (signed char)(*Cursor);
                ++Cursor;
            }
            else
            {
                Current = -1;
            }
        }

        // Retail +0x10. A word longer than 0x400 chars runs past it into Length, exactly as
        // the retail loop (no bound) does.
        char Text[0x400];
        int Length;

    private:
        // Retail FUN_065b1ca0.
        void Reset()
        {
            Length = 0;
            Current = '\n';
            Cursor = Buffer;
        }

        // Retail FUN_065b1c90.
        void TerminateText() { Text[Length] = '\0'; }

        int SingleCharToken(int Token)
        {
            Text[0] = (char)Current;
            ++Length;
            TerminateText();
            Advance();
            return Token;
        }

        // Retail FUN_065b1cc0 (switch on Current + 1, jump table 065b1ee8 / index 065b1f08).
        int Scan()
        {
            Length = 0;
            for (;;)
            {
                switch (Current)
                {
                case -1:
                    return IniTokenEnd;
                case '\t':
                case '\r':
                case ' ':
                    Advance();
                    continue;
                case ';':
                    // Comment: up to (and keeping current) the newline, or the end.
                    for (;;)
                    {
                        if (!(Cursor < Buffer + Size))
                        {
                            Current = -1;
                            break;
                        }
                        Current = (signed char)(*Cursor);
                        ++Cursor;
                        if (Current == '\n' || Current == -1)
                            break;
                    }
                    Length = 0;
                    continue;
                case '\n':
                    return SingleCharToken(IniTokenNewline);
                case '[':
                    return SingleCharToken(IniTokenOpenBracket);
                case ']':
                    return SingleCharToken(IniTokenCloseBracket);
                case '=':
                    return SingleCharToken(IniTokenEquals);
                default:
                    break;
                }

                // Word (065b1d45): everything up to a delimiter or the end. strchr also matches
                // a NUL byte (it finds the terminator), so NUL ends a word too.
                do
                {
                    Text[Length] = (char)Current;
                    ++Length;
                    Advance();
                } while (std::strchr(" \r\n\t[];=", Current) == nullptr && Current != -1);
                TerminateText();
                return _stricmp(Text, "@include") == 0 ? IniTokenInclude : IniTokenWord;
            }
        }

        char* Buffer;
        unsigned int Size;
        char* Cursor;
        int Current;
        int LastToken;
    };

    // Retail database at parser object +0x08: {std::list<FIniSection*> sorted by name,
    // CurrentSection}. Ctor FUN_065b13e0, dtor FUN_065b1420.
    class FIniDatabase
    {
    public:
        FIniDatabase() : CurrentSection(nullptr) { LoadFile(nullptr); }

        ~FIniDatabase() { Clear(); }

        FIniDatabase(const FIniDatabase&) = delete;
        FIniDatabase& operator=(const FIniDatabase&) = delete;

        // Retail FUN_065b1480: a null path just empties the database.
        bool LoadFile(const char* Path)
        {
            Clear();
            CurrentSection = nullptr;
            if (Path == nullptr)
                return true;
            return ParseFile(Path);
        }

        // Retail FUN_065b14b0.
        bool LoadBuffer(const char* Source, unsigned int SourceSize)
        {
            Clear();
            CurrentSection = nullptr;
            if (Source == nullptr)
                return true;
            return ParseBuffer(Source, SourceSize);
        }

        // Retail FUN_065b14f0.
        void Clear()
        {
            for (std::list<FIniSection*>::iterator It = Sections.begin(); It != Sections.end(); It = Sections.erase(It))
            {
                if (*It != nullptr)
                    delete *It;
            }
        }

        // Retail FUN_065b1570 (thunk FUN_065b1550): the list is sorted, so the walk stops at the
        // first name that sorts after the one asked for.
        FIniSection* FindSection(const char* Name) const
        {
            for (std::list<FIniSection*>::const_iterator It = Sections.begin(); It != Sections.end(); ++It)
            {
                const int Order = _stricmp((*It)->Name, Name);
                if (Order == 0)
                    return *It;
                if (Order > 0)
                    return nullptr;
            }
            return nullptr;
        }

        // Retail FUN_065b1560.
        static FIniSection* SectionFromHandle(void* Handle) { return static_cast<FIniSection*>(Handle); }

        std::list<FIniSection*> Sections;

    private:
        // Retail FUN_065b15c0: inserted before the first section that sorts after it, so
        // duplicates are kept and a new one lands behind its equals.
        FIniSection* AddSection(const char* Name)
        {
            std::list<FIniSection*>::iterator Position = Sections.begin();
            while (Position != Sections.end() && _stricmp((*Position)->Name, Name) <= 0)
                ++Position;
            FIniSection* Section = new (std::nothrow) FIniSection(Name);
            Sections.insert(Position, Section);
            return Section;
        }

        // Retail FUN_065b1650: space-joins tokens until StopToken, a newline or the end
        // (the end reports a newline). 100 when the phrase would not fit.
        static int ReadPhrase(FIniLexer& Lexer, int StopToken, int MaxLength, char* Out)
        {
            bool bFirst = true;
            int Used = 0;
            int Token = Lexer.Next();
            if (Token == IniTokenOverflow)
            {
                Out[Used] = '\0';
                return Token;
            }
            for (;;)
            {
                if (Token == IniTokenNewline)
                {
                    Out[Used] = '\0';
                    return Token;
                }
                if (Token == IniTokenEnd)
                {
                    Out[Used] = '\0';
                    return IniTokenNewline;
                }
                if (Token == StopToken)
                {
                    Out[Used] = '\0';
                    return Token;
                }
                if (Used + Lexer.Length + 1 >= MaxLength - 1)
                {
                    Out[Used] = '\0';
                    return IniTokenOverflow;
                }
                if (!bFirst)
                {
                    Out[Used] = ' ';
                    ++Used;
                }
                std::strcpy(Out + Used, Lexer.Text);
                bFirst = false;
                Used += Lexer.Length;
                Token = Lexer.Next();
                if (Token == IniTokenOverflow)
                {
                    Out[Used] = '\0';
                    return Token;
                }
            }
        }

        // Retail FUN_065b16f0.
        bool ParseFile(const char* Path)
        {
            FIniLexer Lexer;
            if (!Lexer.LoadFile(Path))
                return false;
            return Parse(Lexer, Path);
        }

        // Retail FUN_065b1760.
        bool ParseBuffer(const char* Source, unsigned int SourceSize)
        {
            FIniLexer Lexer;
            if (!Lexer.LoadBuffer(Source, SourceSize))
                return false;
            return Parse(Lexer, "(local buffer)");
        }

        // "first tail" when the phrase after the first word is not empty.
        static void BuildKey(char* Out, const char* First, const char* Tail)
        {
            if (std::strlen(Tail) != 0)
                sprintf(Out, "%s %s", First, Tail);
            else
                std::strcpy(Out, First);
        }

        // Retail FUN_065b17d0 (jump table 065b1abc). Unexpected input hits
        // INT3 exactly where retail has one. A key before the first section dereferences the
        // null CurrentSection, as retail does (no check).
        bool Parse(FIniLexer& Lexer, const char* SourceName)
        {
            char First[0x40c];
            char Drive[0x100];
            char Directory[0x100];
            char Tail[0x404];
            char FileName[0x104];
            char Extension[0x104];
            char Line[0xc04];
            char Value[0x400];

            int Token = Lexer.Next();
            while (Token != IniTokenEnd)
            {
                switch (Token)
                {
                case IniTokenWord:
                {
                    std::strcpy(First, Lexer.Text);
                    const int TailResult = ReadPhrase(Lexer, IniTokenEquals, 0x400, Tail);
                    if (TailResult == IniTokenEquals)
                    {
                        if (ReadPhrase(Lexer, IniTokenNewline, 0x400, Value) != IniTokenNewline)
                        {
                            __debugbreak();
                            return false;
                        }
                        BuildKey(Line, First, Tail);
                        CurrentSection->AddKey(Line, Value);
                    }
                    else if (TailResult == IniTokenNewline)
                    {
                        BuildKey(Line, First, Tail);
                        CurrentSection->AddKey(Line, nullptr);
                    }
                    else
                    {
                        __debugbreak();
                        return false;
                    }
                    break;
                }
                case IniTokenInclude:
                {
                    if (Lexer.Next() != IniTokenWord)
                        return false;
                    _splitpath(Lexer.Text, Drive, Directory, FileName, Extension);
                    if (Drive[0] == '\0' && Directory[0] != '\\')
                    {
                        // Relative include: next to the file being parsed.
                        _splitpath(SourceName, Drive, Directory, FileName, Extension);
                        sprintf(Line, "%s%s%s", Drive, Directory, Lexer.Text);
                    }
                    else
                    {
                        std::strcpy(Line, Lexer.Text);
                    }
                    ParseFile(Line); // result ignored
                    Lexer.Advance();
                    break;
                }
                case IniTokenOpenBracket:
                {
                    const int NameResult = ReadPhrase(Lexer, IniTokenCloseBracket, 0x400, First);
                    if (NameResult == IniTokenCloseBracket)
                    {
                        CurrentSection = AddSection(First);
                    }
                    else if (NameResult != IniTokenNewline)
                    {
                        __debugbreak();
                        return false;
                    }
                    break;
                }
                case IniTokenNewline:
                    break;
                default:
                    // Token 100 and 3..0x63: INT3, then keep going.
                    __debugbreak();
                    break;
                }
                Token = Lexer.Next();
            }
            return true;
        }

        FIniSection* CurrentSection;
    };

    // ---------------------------------------------------------------------------------------
    // Built-in profile parser

    class FProfileParserObject;

    // Inner (non-delegating) unknown at parser object +0x1c, vtable 065b7168.
    class FProfileParserInner final : public IDAComponent
    {
    public:
        explicit FProfileParserInner(FProfileParserObject* OwnerIn) : RefCount(1), Owner(OwnerIn) {}

        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
        unsigned long DACOM_API AddRef() override { return ++RefCount; } // 065b4740
        unsigned long DACOM_API Release() override;

        unsigned long RefCount;      // +0x20
        FProfileParserObject* Owner; // +0x24
    };

    // Retail 0x28-byte parser object built by FUN_065b4750: +0 IProfileParser (065b7144),
    // +4 IProfileParser2 (065b7118), +8 database, +0x18 outer, +0x1c inner unknown.
    class FProfileParserObject final : public IProfileParser, public IProfileParser2
    {
    public:
        FProfileParserObject() : Outer(nullptr), Inner(this) {}

        // Retail FUN_065b4400 (Clear, then the database dtor).
        ~FProfileParserObject() { Database.Clear(); }

        FProfileParserObject(const FProfileParserObject&) = delete;
        FProfileParserObject& operator=(const FProfileParserObject&) = delete;

        // Both faces forward their IDAComponent slots to the outer unknown
        // (065b4960/4970/4980, adjustors 065b49e0/49f0/4a00).
        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
        {
            return Outer->QueryInterface(Iid, Out);
        }

        unsigned long DACOM_API AddRef() override { return Outer->AddRef(); }

        unsigned long DACOM_API Release() override { return Outer->Release(); }

        // Retail FUN_065b4430: load an INI file. Flag 1 is refused.
        GENRESULT DACOM_API LoadFile(const char* Path, unsigned int Flags) override
        {
            if ((Flags & 1) != 0)
                return GR_GENERIC;
            return Database.LoadFile(Path) ? GR_OK : GR_GENERIC;
        }

        // Retail LAB_065b4460: Callback(this, section name, Context) for every section, in
        // sorted order; a zero return stops the walk and returns 0.
        int DACOM_API EnumerateSections(FSectionEnumCallback Callback, void* Context) override
        {
            if (Callback == nullptr)
                return 0;
            for (std::list<FIniSection*>::iterator It = Database.Sections.begin(); It != Database.Sections.end();
                 ++It)
            {
                if (Callback(static_cast<IProfileParser*>(this), (*It)->Name, Context) == 0)
                    return 0;
            }
            return 1;
        }

        // Retail LAB_065b45a0.
        GENRESULT DACOM_API LoadFromMemory(const char* Buffer, unsigned int Size) override
        {
            return Database.LoadBuffer(Buffer, Size) ? GR_OK : GR_GENERIC;
        }

        // Retail FUN_065b44b0: only flags == 3 is answered.
        void* DACOM_API OpenSection(const char* Name, unsigned int Flags) override
        {
            if (Flags != 3)
                return nullptr;
            return Database.FindSection(Name);
        }

        // Retail FUN_065b44d0.
        int DACOM_API CloseSection(void* /*Handle*/) override { return 1; }

        // Retail FUN_065b44e0: strlen of the line written, or with no buffer the length the
        // line would need. Index is 0-based here and 1-based in the section.
        int DACOM_API ReadLine(void* Handle, int Index, char* Buffer, unsigned int BufferSize) override
        {
            FIniSection* Section = FIniDatabase::SectionFromHandle(Handle);
            if (Section == nullptr)
                return 0;
            if (Buffer == nullptr)
                return Section->GetLineLength(Index + 1);
            if (!Section->GetLine(Index + 1, BufferSize, Buffer))
                return 0;
            return (int)(std::strlen(Buffer));
        }

        // Retail FUN_065b4540: same contract for a key's value.
        int DACOM_API GetString(void* Handle, const char* Key, char* Buffer, unsigned int BufferSize) override
        {
            FIniSection* Section = FIniDatabase::SectionFromHandle(Handle);
            if (Section == nullptr)
                return 0;
            if (Buffer == nullptr)
                return Section->GetValueLength(Key);
            if (!Section->GetValue(Key, BufferSize, Buffer))
                return 0;
            return (int)(std::strlen(Buffer));
        }

        // Retail FUN_065b45c0: Visitor->Visit(face, section name, nullptr, Context).
        int DACOM_API EnumerateSections(IProfileParserVisitor* Visitor, void* Context) override
        {
            if (Visitor == nullptr)
                return 0;
            for (std::list<FIniSection*>::iterator It = Database.Sections.begin(); It != Database.Sections.end();
                 ++It)
            {
                if (Visitor->Visit(static_cast<IProfileParser2*>(this), (*It)->Name, nullptr, Context) == 0)
                    return 0;
            }
            return 1;
        }

        // Retail FUN_065b4620: Visitor->Visit(face, key, value, Context) for one section.
        int DACOM_API EnumerateKeys(IProfileParserVisitor* Visitor, void* Handle, void* Context) override
        {
            if (Visitor == nullptr || Handle == nullptr)
                return 0;
            FIniSection* Section = FIniDatabase::SectionFromHandle(Handle);
            if (Section == nullptr)
                return 0;
            for (std::list<FIniKeyValue*>::iterator It = Section->Keys.begin(); It != Section->Keys.end(); ++It)
            {
                if (Visitor->Visit(static_cast<IProfileParser2*>(this), (*It)->Key, (*It)->Value, Context) == 0)
                    return 0;
            }
            return 1;
        }

        // Retail FUN_065b4420: post-construction init, always 0.
        GENRESULT Initialize(AGGDESC* /*Desc*/) { return GR_OK; }

        FIniDatabase Database;     // +0x08
        IDAComponent* Outer;       // +0x18
        FProfileParserInner Inner; // +0x1c
    };

    // Retail QI table 065b7174: {iid, face}. Retail stores the byte offset of the face (0 / 4);
    // the port's object layout is its own, so the face is named instead. Neither record uses
    // the high-bit (indirect) form the generic retail walk also supports.
    enum class EParserFace
    {
        ProfileParser,
        ProfileParser2,
    };

    struct FParserQueryRecord
    {
        const char* Iid;
        EParserFace Face;
    };

    const FParserQueryRecord GParserQueryTable[] = {
        {Iids::ProfileParser, EParserFace::ProfileParser},
        {Iids::ProfileParser2, EParserFace::ProfileParser2},
        {nullptr, EParserFace::ProfileParser},
    };

    // Retail LAB_065b4860: table walk with strcmp; the face is AddRef'd (which reaches the
    // outer) and returned. A miss writes null and returns -3.
    GENRESULT DACOM_API FProfileParserInner::QueryInterface(const char* Iid, void** Out)
    {
        for (int Index = 0; GParserQueryTable[Index].Iid != nullptr; ++Index)
        {
            if (std::strcmp(GParserQueryTable[Index].Iid, Iid) != 0)
                continue;
            IDAComponent* Face = nullptr;
            if (GParserQueryTable[Index].Face == EParserFace::ProfileParser)
                Face = static_cast<IProfileParser*>(Owner);
            else
                Face = static_cast<IProfileParser2*>(Owner);
            Face->AddRef();
            *Out = Face;
            return GR_OK;
        }
        *Out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail LAB_065b4920: at zero the count is reset to 1 and the owner object deleted.
    unsigned long DACOM_API FProfileParserInner::Release()
    {
        if (RefCount > 0)
            --RefCount;
        if (RefCount != 0)
            return RefCount;
        RefCount = 1;
        FProfileParserObject* Object = Owner;
        if (Object != nullptr)
            delete Object;
        return 0;
    }
}

// Retail FUN_065b4750. The descriptor is the 0x14-byte aggregate form: +4 the factory
// name, +8 the controlling outer unknown, +0xC the inner-unknown output.
GENRESULT DACOM_API FProfileParserFactory::CreateInstance(AGGDESC* Desc, void** Instance)
{
    FAGGDESC14* Aggregate = reinterpret_cast<FAGGDESC14*>(Desc);
    if (Aggregate->Size != sizeof(FAGGDESC14) || std::strcmp(Aggregate->NameAt4, Name) != 0)
    {
        *Instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    FProfileParserObject* Object = new (std::nothrow) FProfileParserObject();
    if (Object == nullptr)
    {
        *Instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    IDAComponent* OuterIn = Aggregate->OuterUnknown;
    Object->Outer = OuterIn;
    if (OuterIn == nullptr)
        Object->Outer = &Object->Inner;
    else
        *Aggregate->InnerUnknown = static_cast<IDAComponent*>(&Object->Inner);

    const GENRESULT Result = Object->Initialize(Desc);
    if (Result != GR_OK)
    {
        if (Aggregate->InnerUnknown != nullptr)
            *Aggregate->InnerUnknown = nullptr;
        delete Object;
        *Instance = nullptr;
        return Result;
    }
    *Instance = static_cast<IProfileParser*>(Object);
    return GR_OK;
}

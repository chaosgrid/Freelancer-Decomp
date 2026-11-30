// The XML reader: lexer and grammar, the handler that builds the element tree, the document with
// its field accessors, and the writer that turns a parsed tree back into text.
//
// Retail: gundll.dll, document and handler (0x1001cb50..0x1001dadf), lexer (0x1002e2a0..
// 0x1002ef2f).

#include "GunXmlParser.h"

#include "GunMemory.h"
#include "GunText.h"
#include "GunXmlWriter.h"
#include "gun_protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // .bss 0x10075068: 0x101 classes, filled once by GunXmlInitCharClasses (flag 0x1007546e).
    int GXmlCharClass[0x101];
    bool GXmlCharClassReady = false;

    // .bss 0x1007546c: the character the cursor points at once the text is used up.
    wchar_t GXmlEndOfText = 0;

    enum EXmlCharClass
    {
        XmlClass_Space = 0,
        XmlClass_Punct = 1,
        XmlClass_Letter = 2,
        XmlClass_Digit = 3,
        XmlClass_Quote = 4,
        XmlClass_Underscore = 5,
        XmlClass_Other = 6,
        XmlClass_Nul = 7,
    };

    // The format and length table of the tree writer (.data 0x10050cd0): each entry a format and
    // the characters it adds besides its strings.
    const wchar_t GXmlTreeOpen[] = L"<%hs ";          // 0x10050c18, 2
    const wchar_t GXmlTreeAttr[] = L"%hs=\"%ls\" ";   // 0x10050d08, 4
    const wchar_t GXmlTreeEmpty[] = L"/>";            // 0x100502b0, 2
    const wchar_t GXmlTreeClose[] = L">";             // 0x100502fc, 1
    const wchar_t GXmlTreeEnd[] = L"</%hs>";          // 0x10050cf8, 3
    const int GXmlTreeOpenLength = 2;
    const int GXmlTreeAttrLength = 4;
    const int GXmlTreeEmptyLength = 2;
    const int GXmlTreeCloseLength = 1;
    const int GXmlTreeEndLength = 3;

    // One entity of 0x10050c70: the characters after '&' (';' included) and what they stand for.
    struct FXmlEntity
    {
        wchar_t Name[8];
        unsigned long Length;
        wchar_t Character;
    };

    const FXmlEntity GXmlEntities[4] = {
        {L"quot;", 5, L'"'},
        {L"amp;", 4, L'&'},
        {L"lt;", 3, L'<'},
        {L"gt;", 3, L'>'},
    };
}

int GunStrICmp(const char* Left, const char* Right)
{
    int LeftChar;
    int RightChar;
    do
    {
        LeftChar = static_cast<unsigned char>(*Left++);
        RightChar = static_cast<unsigned char>(*Right++);
        if (LeftChar >= 'A' && LeftChar <= 'Z')
            LeftChar += 'a' - 'A';
        if (RightChar >= 'A' && RightChar <= 'Z')
            RightChar += 'a' - 'A';
    } while (LeftChar != 0 && LeftChar == RightChar);
    return LeftChar - RightChar;
}

// ---------------------------------------------------------------------------------------------
// Nodes and the document
// ---------------------------------------------------------------------------------------------

// 0x1001d100
FXmlNode::FXmlNode(FXmlNode* ParentIn)
{
    Name = nullptr;
    Text = nullptr;
    AttrCount = 0;
    Names = nullptr;
    Values = nullptr;
    Next = nullptr;
    FirstChild = nullptr;
    Magic = GunXmlNodeMagic;
    Parent = ParentIn;
}

// 0x1001d130
void FXmlNode::Free()
{
    Magic = GunXmlNodeFreed;
    GunFree(Names);
    GunFree(Values);
}

// 0x1001d150
CXmlDocument::CXmlDocument()
{
    Root = nullptr;
    Current = nullptr;
    TextBuffer = nullptr;
}

// 0x1001d170
CXmlDocument::~CXmlDocument()
{
    GunFree(TextBuffer);
    if (Root != nullptr)
    {
        if (Root->FirstChild != nullptr)
        {
            FreeTree(this, Root->FirstChild);
            Root->FirstChild = nullptr;
        }
        FXmlNode* const Node = Root;
        if (Node != nullptr)
        {
            Node->Free();
            GunFree(Node);
        }
        Root = nullptr;
    }
}

// 0x1001cca0
HRESULT __stdcall GunXmlRelease(CXmlDocument* Document)
{
    if (Document != nullptr)
    {
        Document->~CXmlDocument();
        GunFree(Document);
    }
    return S_OK;
}

// 0x1001d210
void __stdcall CXmlDocument::FreeTree(CXmlDocument* Document, FXmlNode* Node)
{
    while (Node != nullptr)
    {
        if (Node->FirstChild != nullptr)
        {
            FreeTree(Document, Node->FirstChild);
            Node->FirstChild = nullptr;
        }
        FXmlNode* const Next = Node->Next;
        Node->Next = nullptr;
        Node->Free();
        GunFree(Node);
        Node = Next;
    }
}

// 0x1001d260
HRESULT __stdcall CXmlDocument::GetName(FXmlNode* Node, char** Name)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    *Name = Node->Name;
    return S_OK;
}

// 0x1001d590
HRESULT __stdcall CXmlDocument::GetAttrCount(FXmlNode* Node, unsigned long* Count)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    *Count = Node->AttrCount;
    return S_OK;
}

// 0x1001d5c0
HRESULT __stdcall CXmlDocument::GetAttrAt(FXmlNode* Node, unsigned long Index, char** Name, wchar_t** Value)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    if (Index >= Node->AttrCount)
        return GUN_E_XML_BADINDEX;
    *Name = Node->Names[Index];
    *Value = Node->Values[Index];
    return S_OK;
}

// 0x1001d290
HRESULT __stdcall CXmlDocument::GetAttrStr(FXmlNode* Node, const char* Name, wchar_t** Value)
{
    return GetAttr(Node, Name, Value);
}

// 0x1001d2a0
HRESULT __stdcall CXmlDocument::GetAttr(FXmlNode* Node, const char* Name, wchar_t** Value)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    if (Node->Names == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    for (unsigned long Index = 0; Index < Node->AttrCount; ++Index)
    {
        if (GunStrICmp(Name, Node->Names[Index]) == 0)
        {
            wchar_t* const Found = Node->Values[Index];
            if (Found == nullptr)
                return GUN_E_ATTRIBUTENOTFOUND;
            *Value = Found;
            return S_OK;
        }
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// 0x1001d340
HRESULT __stdcall CXmlDocument::GetAttrInt(FXmlNode* Node, const char* Name, int* Value)
{
    wchar_t* Text;
    HRESULT Result = GetAttr(Node, Name, &Text);
    if (Result < 0)
        return Result;
    int Number;
    Result = GunParseDecimalW(Text, &Number);
    if (Result >= 0)
        *Value = Number;
    return Result;
}

// 0x1001d380
HRESULT __stdcall CXmlDocument::GetAttrGuid(FXmlNode* Node, const char* Name, GUID* Guid)
{
    (void)Guid;
    wchar_t* Text;
    HRESULT Result = GetAttr(Node, Name, &Text);
    if (Result < 0)
        return Result;
    GUID Local;
    return CLSIDFromString(Text, &Local);
}

// 0x1001d3c0
HRESULT __stdcall CXmlDocument::GetAttrHex(FXmlNode* Node, const char* Name, int* Value)
{
    wchar_t* Text;
    HRESULT Result = GetAttrStr(Node, Name, &Text);
    if (Result < 0)
        return Result;
    int Number;
    Result = GunParseHexW(Text, &Number);
    if (Result >= 0)
        *Value = Number;
    return Result;
}

// 0x1001d400
HRESULT __stdcall CXmlDocument::GetAttrHex2(FXmlNode* Node, const char* Name, int* Value)
{
    wchar_t* Text;
    HRESULT Result = GetAttrStr(Node, Name, &Text);
    if (Result < 0)
        return Result;
    int Number;
    Result = GunParseHexW(Text, &Number);
    if (Result >= 0)
        *Value = Number;
    return Result;
}

// 0x1001d440
HRESULT __stdcall CXmlDocument::GetText(FXmlNode* Node, wchar_t** Text)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    *Text = Node->Text;
    return S_OK;
}

// 0x1001d470
HRESULT __stdcall CXmlDocument::GetChildCount(FXmlNode* Node, unsigned long* Count)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    unsigned long Number = 0;
    for (FXmlNode* Child = Node->FirstChild; Child != nullptr; Child = Child->Next)
        ++Number;
    *Count = Number;
    return S_OK;
}

// 0x1001d4c0
HRESULT __stdcall CXmlDocument::GetChild(FXmlNode* Node, unsigned long Index, FXmlNode** Child)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    FXmlNode* Found = Node->FirstChild;
    for (unsigned long Step = 0; Step < Index; ++Step)
    {
        Found = Found->Next;
        if (Found == nullptr)
            return GUN_E_XML_BADINDEX;
    }
    if (Found == nullptr)
        return GUN_E_XML_BADINDEX;
    *Child = Found;
    return S_OK;
}

// 0x1001d520
HRESULT __stdcall CXmlDocument::GetChildByName(FXmlNode* Node, const char* Name, FXmlNode** Child)
{
    if (Node == nullptr)
        Node = Root;
    if (Node->Magic != GunXmlNodeMagic)
        return E_INVALIDARG;
    for (FXmlNode* Found = Node->FirstChild; Found != nullptr; Found = Found->Next)
    {
        if (GunStrICmp(Name, Found->Name) == 0)
        {
            *Child = Found;
            return S_OK;
        }
    }
    return GUN_E_XML_NOTFOUND;
}

// 0x1001d620
HRESULT __stdcall CXmlDocument::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    if (Buffer == nullptr)
    {
        *Length = MeasureNode(this, Root);
        return S_OK;
    }
    int Written = 0;
    const HRESULT Result = WriteNode(this, Root, Buffer, MaxChars, &Written);
    if (Result >= 0)
        *Length = Written;
    return Result;
}

// 0x1001d680
int __stdcall CXmlDocument::MeasureNode(CXmlDocument* Document, FXmlNode* Node)
{
    int Size = static_cast<int>(strlen(Node->Name)) + GXmlTreeOpenLength;
    for (unsigned long Index = 0; Index < Node->AttrCount; ++Index)
    {
        unsigned long ValueLength;
        GunXmlEscapeTree(Document, Node->Values[Index], nullptr, &ValueLength);
        Size += static_cast<int>(strlen(Node->Names[Index])) + GXmlTreeAttrLength + static_cast<int>(ValueLength);
    }
    if (Node->FirstChild == nullptr)
    {
        Size += GXmlTreeEmptyLength;
    }
    else
    {
        Size += GXmlTreeCloseLength;
        Size += MeasureNode(Document, Node->FirstChild);
        Size += static_cast<int>(strlen(Node->Name)) + GXmlTreeEndLength;
    }
    if (Node->Next != nullptr)
        Size += MeasureNode(Document, Node->Next);
    return Size;
}

// 0x1001d740. The space left for children and siblings is computed from MaxChars and what this
// call has written, as the original does (0x1001d87a..0x1001d88f).
HRESULT __stdcall CXmlDocument::WriteNode(CXmlDocument* Document, FXmlNode* Node, wchar_t* Buffer, int MaxChars,
                                          int* Length)
{
    HRESULT Result = S_OK;
    wchar_t* Escaped = nullptr;
    if (MaxChars <= 0)
        return GUN_E_BUFFERTOOSMALL;
    int Written = _snwprintf(Buffer, MaxChars, GXmlTreeOpen, Node->Name);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    int Left = MaxChars - Written;
    wchar_t* Out = Buffer + Written;
    for (unsigned long Index = 0; Index < Node->AttrCount; ++Index)
    {
        Result = GunXmlEscapeTree(Document, Node->Values[Index], &Escaped, nullptr);
        if (Result < 0)
            return Result;
        Written = _snwprintf(Out, Left, GXmlTreeAttr, Node->Names[Index], Escaped);
        if (Node->Values[Index] != Escaped)
            GunFree(Escaped);
        Escaped = nullptr;
        if (Written < 0)
            return GUN_E_BUFFERTOOSMALL;
        Left -= Written;
        Out += Written;
    }
    if (Node->FirstChild == nullptr)
    {
        Written = _snwprintf(Out, Left, GXmlTreeEmpty);
        if (Written < 0)
            return GUN_E_BUFFERTOOSMALL;
    }
    else
    {
        Written = _snwprintf(Out, Left, GXmlTreeClose);
        if (Written < 0)
            return GUN_E_BUFFERTOOSMALL;
        Out += Written;
        Left -= Written;
        int ChildLength = 0;
        Result = WriteNode(Document, Node->FirstChild, Out, MaxChars - static_cast<int>(Out - Buffer), &ChildLength);
        if (Result < 0)
            return Result;
        Left -= ChildLength;
        Out += ChildLength;
        Written = _snwprintf(Out, Left, GXmlTreeEnd, Node->Name);
        if (Written < 0)
            return GUN_E_BUFFERTOOSMALL;
    }
    Out += Written;
    if (Node->Next != nullptr)
    {
        int SiblingLength = 0;
        Result = WriteNode(Document, Node->Next, Out, MaxChars - static_cast<int>(Out - Buffer), &SiblingLength);
        if (Result < 0)
            return Result;
        Out += SiblingLength;
    }
    *Length = static_cast<int>(Out - Buffer);
    return Result;
}

// 0x1001d970
HRESULT __stdcall CXmlDocument::SetText(CXmlDocument* Document, wchar_t* Text)
{
    Document->TextBuffer = Text;
    return S_OK;
}

// 0x1001d980
HRESULT __stdcall CXmlDocument::AddNode(CXmlDocument* Document, FXmlNode** NodeOut, FXmlNode* Parent, char* Name,
                                        unsigned long AttrCount, char** Names, wchar_t** Values)
{
    FXmlNode* const Node = new (std::nothrow) FXmlNode(Parent);
    if (Node == nullptr)
        return E_OUTOFMEMORY;
    Node->Name = Name;
    Node->AttrCount = AttrCount;
    Node->Names = Names;
    Node->Values = Values;
    if (Document->Root == nullptr)
    {
        if (Parent == nullptr)
        {
            Document->Root = Node;
            *NodeOut = Node;
            return S_OK;
        }
    }
    else if (Parent != nullptr)
    {
        if (Parent->FirstChild == nullptr)
        {
            Parent->FirstChild = Node;
        }
        else
        {
            FXmlNode* Last = Parent->FirstChild;
            while (Last->Next != nullptr)
                Last = Last->Next;
            Last->Next = Node;
        }
        *NodeOut = Node;
        return S_OK;
    }
    // A second root, or a parent without a root. The arrays are freed here and again by
    // StartElement (0x1001ce8b); the lexer reads one element only, so no input reaches this.
    Node->Free();
    GunFree(Node);
    return E_INVALIDARG;
}

// 0x1001da50
HRESULT __stdcall CXmlDocument::OpenElement(CXmlDocument* Document, char* Name, unsigned long AttrCount,
                                            char** Names, wchar_t** Values)
{
    FXmlNode* Node = nullptr;
    const HRESULT Result = AddNode(Document, &Node, Document->Current, Name, AttrCount, Names, Values);
    if (Result >= 0)
        Document->Current = Node;
    return Result;
}

// 0x1001daa0
HRESULT __stdcall CXmlDocument::CloseElement(CXmlDocument* Document)
{
    Document->Current = Document->Current->Parent;
    return S_OK;
}

// 0x1001dac0
HRESULT __stdcall CXmlDocument::SetNodeText(CXmlDocument* Document, wchar_t* Text)
{
    Document->Current->Text = Text;
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Handler
// ---------------------------------------------------------------------------------------------

// 0x1001ccc0
CXmlSaxHandler::CXmlSaxHandler()
{
    Document = nullptr;
    Depth = 0;
}

// 0x1001cce0
HRESULT __stdcall CXmlSaxHandler::SetDocument(CXmlSaxHandler* Handler, CXmlDocument* DocumentIn)
{
    Handler->Document = DocumentIn;
    return S_OK;
}

// 0x1001ccf0
HRESULT __stdcall CXmlSaxHandler::Finish(CXmlSaxHandler* Handler)
{
    return Handler->Depth >= 1 ? GUN_E_XML_TAGMISMATCH : S_OK;
}

// 0x1001d0a0
HRESULT CXmlSaxHandler::Push(char* Name)
{
    if (Depth >= 0x80)
        return GUN_E_XML_NESTING;
    Stack[Depth] = Name;
    ++Depth;
    return S_OK;
}

// 0x1001d0d0
HRESULT CXmlSaxHandler::Pop(char** Name)
{
    if (Depth < 1)
        return GUN_E_XML_TAGMISMATCH;
    --Depth;
    *Name = Stack[Depth];
    return S_OK;
}

// 0x1001cd10. The NUL written behind each name and value replaces a character the lexer has
// already passed. Every attribute name is checked with the element name's length (0x1001cdc9
// reloads it), so only the element name is held to 0x7e characters; a longer attribute name
// fails in the ANSI conversion instead (its 0x80-byte buffer).
HRESULT __stdcall CXmlSaxHandler::StartElement(wchar_t* Name, unsigned long NameLength, unsigned long Count,
                                               wchar_t** Starts, unsigned long* Lengths)
{
    unsigned long Narrowed = 0;
    char** Names = nullptr;
    wchar_t** Values = nullptr;
    Name[NameLength] = L'\0';
    HRESULT Result = GunNarrowInPlace(Name, NameLength, &Narrowed);
    if (Result < 0)
        return Result;
    unsigned long Pairs = Count;
    if (Count != 0)
    {
        Names = static_cast<char**>(GunAlloc(Count * 4 + 4));
        if (Names == nullptr)
        {
            Result = E_OUTOFMEMORY;
            goto Cleanup;
        }
        Values = static_cast<wchar_t**>(GunAlloc(Count * 4 + 4));
        if (Values == nullptr)
        {
            Result = E_OUTOFMEMORY;
            goto Cleanup;
        }
        Pairs = Count >> 1;
        for (unsigned long Index = 0; Index < Pairs; ++Index)
        {
            wchar_t* const AttrName = Starts[Index * 2];
            AttrName[Lengths[Index * 2]] = L'\0';
            Result = GunNarrowInPlace(AttrName, NameLength, &Narrowed);
            if (Result < 0)
                goto Cleanup;
            Names[Index] = reinterpret_cast<char*>(AttrName);
            wchar_t* const Value = Starts[Index * 2 + 1];
            Value[Lengths[Index * 2 + 1]] = L'\0';
            Result = GunXmlDecodeEntities(Value, Lengths[Index * 2 + 1], &Narrowed);
            if (Result < 0)
                goto Cleanup;
            Values[Index] = Value;
        }
        Names[Pairs] = nullptr;
        Values[Pairs] = nullptr;
    }
    Result = Push(reinterpret_cast<char*>(Name));
    if (Result < 0)
        goto Cleanup;
    Result = CXmlDocument::OpenElement(Document, reinterpret_cast<char*>(Name), Pairs, Names, Values);
    if (Result >= 0)
        return Result;
Cleanup:
    if (Names != nullptr)
        GunFree(Names);
    if (Values != nullptr)
        GunFree(Values);
    return Result;
}

// 0x1001cec0
HRESULT __stdcall CXmlSaxHandler::EndElement(wchar_t* Name, unsigned long NameLength)
{
    char* Open = nullptr;
    HRESULT Result;
    if (NameLength == 0)
    {
        Result = Pop(&Open);
        if (Result < 0)
            return Result;
        return CXmlDocument::CloseElement(Document);
    }
    Result = Pop(&Open);
    if (Result < 0)
        return Result;
    Name[NameLength] = L'\0';
    unsigned long Narrowed;
    Result = GunNarrowInPlace(Name, NameLength, &Narrowed);
    if (Result < 0)
        return Result;
    if (strcmp(reinterpret_cast<char*>(Name), Open) != 0)
        return GUN_E_XML_TAGMISMATCH;
    return CXmlDocument::CloseElement(Document);
}

// 0x1001cf70
HRESULT __stdcall CXmlSaxHandler::Text(wchar_t* Start, unsigned long Length)
{
    unsigned long Decoded;
    Start[Length] = L'\0';
    const HRESULT Result = GunXmlDecodeEntities(Start, Length, &Decoded);
    if (Result < 0)
        return Result;
    return CXmlDocument::SetNodeText(Document, Start);
}

// 0x1001cfb0. Text[Length] is NUL (the handler writes it first), so the comparisons never read
// past it.
HRESULT __stdcall GunXmlDecodeEntities(wchar_t* Text, unsigned long Length, unsigned long* OutLength)
{
    if (Length == 0)
        return S_OK;
    const wchar_t* const First = wcschr(Text, L'&');
    if (First == nullptr)
        return S_OK;
    unsigned long In = static_cast<unsigned long>(First - Text);
    unsigned long Out = In;
    for (; In < Length; ++In)
    {
        const wchar_t Character = Text[In];
        if (Character != L'&')
        {
            Text[Out++] = Character;
            continue;
        }
        unsigned long Entity = 0;
        for (; Entity < 4; ++Entity)
        {
            const FXmlEntity& Candidate = GXmlEntities[Entity];
            if (Text[In + 1] == Candidate.Name[0] && wcsncmp(&Text[In + 1], Candidate.Name, Candidate.Length) == 0)
                break;
        }
        if (Entity >= 4)
            return GUN_E_XML_AMPERSAND;
        Text[Out++] = GXmlEntities[Entity].Character;
        In += GXmlEntities[Entity].Length;
    }
    Text[Out] = L'\0';
    *OutLength = Out;
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------------------------

// 0x1002e870
void GunXmlInitCharClasses()
{
    for (int Index = 0; Index < 0x101; ++Index)
        GXmlCharClass[Index] = XmlClass_Other;
    GXmlCharClass['<'] = XmlClass_Punct;
    GXmlCharClass['>'] = XmlClass_Punct;
    GXmlCharClass['='] = XmlClass_Punct;
    GXmlCharClass['/'] = XmlClass_Punct;
    GXmlCharClass[' '] = XmlClass_Space;
    GXmlCharClass['\t'] = XmlClass_Space;
    GXmlCharClass['\n'] = XmlClass_Space;
    GXmlCharClass['\r'] = XmlClass_Space;
    GXmlCharClass['"'] = XmlClass_Quote;
    GXmlCharClass['_'] = XmlClass_Underscore;
    for (int Index = 0; Index < 26; ++Index)
    {
        GXmlCharClass['a' + Index] = XmlClass_Letter;
        GXmlCharClass['A' + Index] = XmlClass_Letter;
    }
    for (int Index = 0; Index < 10; ++Index)
        GXmlCharClass['0' + Index] = XmlClass_Digit;
    GXmlCharClass[0] = XmlClass_Nul;
}

// 0x1002e2a0
CXmlLexer::CXmlLexer()
{
    State = 2;
    Line = 1;
    LineStart = 0;
    ErrorLine = 0;
    ErrorColumn = 0;
    Cursor = nullptr;
    Token = 0;
    TokenStart = nullptr;
    Base = nullptr;
    TokenLength = 0;
    Handler = nullptr;
    ElementName = nullptr;
    ElementLength = 0;
    Count = 0;
}

// 0x1002e2e0
HRESULT CXmlLexer::Init(CXmlSaxHandler* HandlerIn)
{
    if (HandlerIn == nullptr)
        return E_INVALIDARG;
    Handler = HandlerIn;
    if (!GXmlCharClassReady)
    {
        GunXmlInitCharClasses();
        GXmlCharClassReady = true;
    }
    return S_OK;
}

// 0x1002e320
HRESULT CXmlLexer::Parse(wchar_t* Text, int LengthIn)
{
    State = 2;
    Line = 1;
    LineStart = 0;
    Token = 0;
    Count = 0;
    Base = Text;
    Cursor = Text;
    Length = LengthIn;
    TokenStart = Text;
    Index = -1;
    if (LengthIn == 0)
        return S_OK;
    return Document();
}

// 0x1002e380
HRESULT CXmlLexer::GetErrorPos(int* LineOut, int* ColumnOut)
{
    if (LineOut != nullptr)
        *LineOut = ErrorLine;
    if (ColumnOut != nullptr)
        *ColumnOut = ErrorColumn;
    return S_OK;
}

// 0x1002e3a0. For a syntax error the original also copies up to 15 characters from the cursor
// into a local buffer that nothing reads (0x1002e3ca); that copy is left out.
HRESULT CXmlLexer::Fail(HRESULT Result)
{
    ErrorLine = Line;
    ErrorColumn = Index - LineStart;
    return Result;
}

void CXmlLexer::Unget()
{
    if (Index >= 0)
    {
        --Index;
        Cursor = Base + Index;
    }
    if (Cursor[1] == L'\n')
        --Line;
}

// 0x1002e3e0
int CXmlLexer::ScanPunct()
{
    switch (*Cursor)
    {
    case L'/':
        State = 8;
        return XmlToken_More;
    case L'<':
        State = 7;
        return XmlToken_More;
    case L'=':
        return XmlToken_Equals;
    case L'>':
        State = 2;
        return XmlToken_Close;
    default:
        return XmlToken_Error;
    }
}

// 0x1002e450
int CXmlLexer::ScanAfterOpen()
{
    State = 4;
    if (*Cursor == L'/')
        return XmlToken_EndOpen;
    Unget();
    return XmlToken_Open;
}

// 0x1002e490
int CXmlLexer::ScanAfterSlash()
{
    State = 2;
    if (*Cursor == L'>')
    {
        TokenStart = Cursor + 1;
        return XmlToken_EmptyClose;
    }
    Unget();
    return XmlToken_Error;
}

// 0x1002e4e0
int CXmlLexer::ScanValue()
{
    const wchar_t Character = *Cursor;
    if (Character == L'"')
    {
        TokenLength = static_cast<int>(Cursor - TokenStart);
        State = 6;
        Unget();
        return XmlToken_Value;
    }
    if (Character != L'<')
        return XmlToken_More;
    Unget();
    return XmlToken_Error;
}

// 0x1002e560
int CXmlLexer::ScanCloseQuote()
{
    State = 4;
    return *Cursor == L'"' ? XmlToken_Quote : XmlToken_Error;
}

// 0x1002e580
int CXmlLexer::ScanSpace(unsigned long NextState)
{
    const wchar_t Character = *Cursor;
    if (Character <= 0x7f && GXmlCharClass[Character] == XmlClass_Space)
        return XmlToken_More;
    if (Character != 0)
        Unget();
    State = NextState;
    return XmlToken_Space;
}

// 0x1002e5e0
int CXmlLexer::ScanName()
{
    const wchar_t Character = *Cursor;
    if (Character > 0x7f)
        return XmlToken_Error;
    const int Class = GXmlCharClass[Character];
    if (Class == XmlClass_Letter || Class == XmlClass_Digit || Class == XmlClass_Underscore)
        return XmlToken_More;
    TokenLength = static_cast<int>(Cursor - TokenStart);
    Unget();
    State = 4;
    return XmlToken_Name;
}

// 0x1002e650
int CXmlLexer::ScanContent()
{
    const wchar_t Character = *Cursor;
    if (Character <= 0x7f)
    {
        if (GXmlCharClass[Character] == XmlClass_Space)
        {
            State = 0;
            return XmlToken_More;
        }
        if (Character == L'<')
        {
            State = 7;
            return XmlToken_More;
        }
    }
    TokenStart = Cursor;
    State = 3;
    return XmlToken_More;
}

// 0x1002e6a0
int CXmlLexer::ScanText()
{
    if (*Cursor == L'<')
    {
        TokenLength = static_cast<int>(Cursor - TokenStart);
        State = 7;
        return XmlToken_Text;
    }
    return XmlToken_More;
}

// 0x1002e6d0
int CXmlLexer::ScanTag()
{
    const wchar_t Character = *Cursor;
    if (Character > 0x7f)
        return XmlToken_Error;
    switch (GXmlCharClass[Character])
    {
    case XmlClass_Space:
        State = 1;
        return XmlToken_More;
    case XmlClass_Punct:
        return ScanPunct();
    case XmlClass_Letter:
        TokenStart = Cursor;
        State = 9;
        return XmlToken_More;
    case XmlClass_Quote:
        TokenStart = Cursor + 1;
        State = 5;
        return XmlToken_Quote;
    case XmlClass_Nul:
        return XmlToken_End;
    default:
        return XmlToken_Error;
    }
}

// 0x1002e750. Running out of text sets the cursor to the end sentinel, a NUL outside the
// buffer; a step back from there returns to the last character, which is then read again.
int CXmlLexer::NextToken()
{
    while (Cursor != &GXmlEndOfText)
    {
        const int Next = Index + 1;
        if (Next < Length)
        {
            Index = Next;
            Cursor = Base + Next;
        }
        else
        {
            Cursor = &GXmlEndOfText;
        }
        if (*Cursor == L'\n')
        {
            ++Line;
            LineStart = Index - 1;
        }
        int Result;
        switch (State)
        {
        case 0:
            Result = ScanSpace(2);
            break;
        case 1:
            Result = ScanSpace(4);
            break;
        case 2:
            Result = ScanContent();
            break;
        case 3:
            Result = ScanText();
            break;
        case 4:
            Result = ScanTag();
            break;
        case 5:
            Result = ScanValue();
            break;
        case 6:
            Result = ScanCloseQuote();
            break;
        case 7:
            Result = ScanAfterOpen();
            break;
        case 8:
            Result = ScanAfterSlash();
            break;
        case 9:
            Result = ScanName();
            break;
        default:
            return XmlToken_Error;
        }
        if (Result != XmlToken_More)
            return Result;
    }
    if (State == 0)
    {
        State = 2;
        return XmlToken_Space;
    }
    if (State == 2)
        return XmlToken_End;
    State = 2;
    return XmlToken_Error;
}

// 0x1002e900: whitespace, then one element; whatever follows the element is not read.
HRESULT CXmlLexer::Document()
{
    Token = NextToken();
    if (Token == XmlToken_Space)
        Token = NextToken();
    if (Token == XmlToken_Open)
        return Element(Token);
    return Fail(GUN_E_XML_SYNTAX);
}

// 0x1002e940
HRESULT CXmlLexer::Element(int TokenIn)
{
    if (TokenIn != XmlToken_Open)
        return Fail(GUN_E_XML_SYNTAX);
    const HRESULT Result = ElementHead(XmlToken_Open);
    if (Result < 0)
        return Result;
    return ElementTail(Token);
}

// 0x1002e980
HRESULT CXmlLexer::ElementHead(int TokenIn)
{
    if (TokenIn != XmlToken_Open)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    if (Token != XmlToken_Name)
        return Fail(GUN_E_XML_SYNTAX);
    ElementLength = TokenLength;
    Count = 0;
    ElementName = TokenStart;
    Token = NextToken();
    return AttrList(Token);
}

// 0x1002e9f0. The token after '>' or "/>" is read before the handler sees the element.
HRESULT CXmlLexer::ElementTail(int TokenIn)
{
    if (TokenIn == XmlToken_Close)
    {
        Token = NextToken();
        Starts[Count] = nullptr;
        HRESULT Result = Handler->StartElement(ElementName, ElementLength, Count, Starts, Lengths);
        Count = 0;
        if (Result < 0)
            return Result;
        Result = Content(Token);
        if (Result < 0)
            return Result;
        return EndTag(Token);
    }
    if (TokenIn != XmlToken_EmptyClose)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    Starts[Count] = nullptr;
    const HRESULT Result = Handler->StartElement(ElementName, ElementLength, Count, Starts, Lengths);
    Count = 0;
    if (Result < 0)
        return Result;
    return Handler->EndElement(nullptr, 0);
}

// 0x1002eae0
HRESULT CXmlLexer::Content(int TokenIn)
{
    switch (TokenIn)
    {
    case XmlToken_Space:
        Token = NextToken();
        if (Token == XmlToken_Open || Token == XmlToken_EndOpen || Token == XmlToken_Text)
            return TextContent(Token);
        return Fail(GUN_E_XML_SYNTAX);
    case XmlToken_Open:
    case XmlToken_EndOpen:
    case XmlToken_Text:
        return TextContent(TokenIn);
    default:
        return Fail(GUN_E_XML_SYNTAX);
    }
}

// 0x1002eb50. The handler's result for text is not used (0x1002eb8f returns 0).
HRESULT CXmlLexer::TextContent(int TokenIn)
{
    if (TokenIn == XmlToken_Open)
    {
        const HRESULT Result = Element(XmlToken_Open);
        if (Result < 0)
            return Result;
        return Children(Token);
    }
    if (TokenIn == XmlToken_EndOpen)
        return S_OK;
    if (TokenIn != XmlToken_Text)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    Handler->Text(TokenStart, TokenLength);
    return S_OK;
}

// 0x1002ebc0
HRESULT CXmlLexer::Children(int TokenIn)
{
    if (TokenIn == XmlToken_Space)
    {
        Token = NextToken();
        return ChildElement(Token);
    }
    if (TokenIn == XmlToken_Open || TokenIn == XmlToken_EndOpen)
        return ChildElement(TokenIn);
    return Fail(GUN_E_XML_SYNTAX);
}

// 0x1002ec10. The original calls Children for the next sibling (0x1002ec44), which calls this
// function again: two calls deeper per sibling, so some 40,000 siblings from a server exhaust a
// 1 MB stack. The port takes the siblings in a loop that does what Children does.
HRESULT CXmlLexer::ChildElement(int TokenIn)
{
    for (;;)
    {
        if (TokenIn == XmlToken_EndOpen)
            return S_OK;
        if (TokenIn != XmlToken_Open)
            return Fail(GUN_E_XML_SYNTAX);
        const HRESULT Result = Element(XmlToken_Open);
        if (Result < 0)
            return Result;
        TokenIn = Token;
        if (TokenIn == XmlToken_Space)
        {
            Token = NextToken();
            TokenIn = Token;
        }
        else if (TokenIn != XmlToken_Open && TokenIn != XmlToken_EndOpen)
        {
            return Fail(GUN_E_XML_SYNTAX);
        }
    }
}

// 0x1002ec50
HRESULT CXmlLexer::AttrList(int TokenIn)
{
    if (TokenIn == XmlToken_Space)
    {
        Token = NextToken();
        return AttrNext(Token);
    }
    if (TokenIn == XmlToken_Close || TokenIn == XmlToken_EmptyClose)
        return S_OK;
    return Fail(GUN_E_XML_SYNTAX);
}

// 0x1002ec90
HRESULT CXmlLexer::AttrNext(int TokenIn)
{
    if (TokenIn == XmlToken_Close || TokenIn == XmlToken_EmptyClose)
        return S_OK;
    if (TokenIn != XmlToken_Name)
        return Fail(GUN_E_XML_SYNTAX);
    const HRESULT Result = AttrName(XmlToken_Name);
    if (Result < 0)
        return Result;
    return AttrList(Token);
}

// 0x1002ece0. Name and value take one entry each; 0x7e entries hold 63 attributes.
HRESULT CXmlLexer::AttrName(int TokenIn)
{
    if (TokenIn != XmlToken_Name)
        return Fail(GUN_E_XML_SYNTAX);
    wchar_t* const Start = TokenStart;
    const int NameLength = TokenLength;
    if (Count >= 0x7e)
        return Fail(GUN_E_XML_TOOMANYATTRIBUTES);
    Starts[Count] = Start;
    Lengths[Count] = NameLength;
    ++Count;
    Token = NextToken();
    return AttrEquals(Token);
}

// 0x1002ed60
HRESULT CXmlLexer::AttrEquals(int TokenIn)
{
    if (TokenIn == XmlToken_Space)
    {
        TokenIn = NextToken();
        Token = TokenIn;
    }
    if (TokenIn != XmlToken_Equals)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    return AttrValue(Token);
}

// 0x1002eda0
HRESULT CXmlLexer::AttrValue(int TokenIn)
{
    if (TokenIn == XmlToken_Space)
    {
        TokenIn = NextToken();
        Token = TokenIn;
    }
    if (TokenIn != XmlToken_Quote)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    if (Token != XmlToken_Value)
        return Fail(GUN_E_XML_SYNTAX);
    const int ValueLength = TokenLength;
    wchar_t* const Start = TokenStart;
    if (Count >= 0x7e)
        return Fail(GUN_E_XML_TOOMANYATTRIBUTES);
    Starts[Count] = Start;
    Lengths[Count] = ValueLength;
    ++Count;
    Token = NextToken();
    if (Token != XmlToken_Quote)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    return S_OK;
}

// 0x1002ee70. "</" not followed by a name is recorded as an error but returns S_OK without
// closing the element (0x1002eea7); the open element then fails Finish.
HRESULT CXmlLexer::EndTag(int TokenIn)
{
    if (TokenIn != XmlToken_EndOpen)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    if (Token != XmlToken_Name)
    {
        Fail(GUN_E_XML_SYNTAX);
        return S_OK;
    }
    const int After = NextToken();
    Token = After;
    // The name is taken after the next token (0x1002eeb4): when that token is '"' or "/>" its
    // start has replaced the name's while the length is still the name's, and the handler
    // writes its NUL (0x1001cf13) at that start plus the length. At index Length or Length + 1
    // the write lands in the 'ZEnd' word that follows the text in the same block, and the
    // original goes on; beyond that it damages the heap. The port refuses an end tag whose
    // write would leave the block with 0xC1121C02.
    if (TokenStart - Base + TokenLength >= Length + 2)
        return GUN_E_XML_TAGMISMATCH;
    const HRESULT Result = Handler->EndElement(TokenStart, TokenLength);
    if (Result < 0)
        return Result;
    return EndTagClose(After);
}

// 0x1002eee0
HRESULT CXmlLexer::EndTagClose(int TokenIn)
{
    if (TokenIn == XmlToken_Space)
    {
        TokenIn = NextToken();
        Token = TokenIn;
    }
    if (TokenIn != XmlToken_Close)
        return Fail(GUN_E_XML_SYNTAX);
    Token = NextToken();
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Driver
// ---------------------------------------------------------------------------------------------

// 0x1001cb50. Without bTakeText the original frees, after a failed allocation of the document,
// a pointer from an uninitialised stack slot (0x1001cb91, 0x1001cc78); the library always passes
// true, and the port starts that pointer at null.
HRESULT __stdcall GunXmlParse(wchar_t* Text, int Length, bool bTakeText, CXmlDocument** DocumentOut,
                              int* ErrorLine, int* ErrorColumn)
{
    CXmlLexer Lexer;
    CXmlSaxHandler Handler;
    wchar_t* Source = nullptr;
    HRESULT Result;
    CXmlDocument* const Document = new (std::nothrow) CXmlDocument;
    if (Document == nullptr)
    {
        Result = E_OUTOFMEMORY;
        goto FreeSource;
    }
    Result = CXmlSaxHandler::SetDocument(&Handler, Document);
    if (Result < 0)
        goto FreeDocument;
    Result = Lexer.Init(&Handler);
    if (Result < 0)
        goto FreeDocument;
    if (bTakeText)
    {
        Source = Text;
    }
    else
    {
        Source = GunStrDupW(Text);
        if (Source == nullptr)
        {
            Result = E_OUTOFMEMORY;
            goto FreeDocument;
        }
    }
    Result = Lexer.Parse(Source, Length);
    if (Result < 0)
    {
        Lexer.GetErrorPos(ErrorLine, ErrorColumn);
        goto FreeDocument;
    }
    Result = CXmlSaxHandler::Finish(&Handler);
    if (Result < 0)
        goto FreeDocument;
    CXmlDocument::SetText(Document, Source);
    *DocumentOut = Document;
    return Result;

FreeDocument:
    Document->~CXmlDocument();
    GunFree(Document);
FreeSource:
    if (Source != nullptr && !bTakeText)
        GunFree(Source);
    return Result;
}

// Builds a RenderDisplayList from an IDS resource or a plain UTF-16 run: the resource lookup,
// the XML attempt and the split on CR, LF and VT into text and paragraph nodes.
//
// The two entry points and what they do are described in IDsRdl.h.
//
// Retail: freelancer.exe, FUN_0057da40 and FUN_0057db50.

#include "IDsRdl.h"
#include "IDsStrings.h"

#include <stdlib.h>

// Constants local to this file.
namespace
{
    // Retail's cell is 0x0C: {next, prev, RDLNode*}, circular through a sentinel whose [0] is
    // the head and [1] the tail (Common's RenderDisplayList ctor 0x06325bb0).
    const unsigned CELL_BYTES = 3 * sizeof(void*);

    // The single space at .rdata 0x005cef90, which retail substitutes for an EMPTY run before a
    // LF or a VT -- but never before a CR.
    const wchar_t g_EmptyLineText[] = L" ";
} // namespace

void RdlAppendNode(RenderDisplayList& rdl, CRDLNode* node)
{
    // Retail clones TWICE at each site (the list clones the caller's clone into the cell and
    // deletes the intermediate); the surviving object is the same, so the port stores the
    // caller's clone directly.
    //
    // FUN_0046bb00 / FUN_0046c800 (insert before the sentinel; a null tail gives the VC6
    // _Buynode self-link). No test of the list or the node. Cells are malloc'd like every cell
    // Common's RenderDisplayList makes and frees.
    void** const sentinel = reinterpret_cast<void**>(rdl.GetNodeList());
    void** const tail = static_cast<void**>(sentinel[1]);
    void** const cell = static_cast<void**>(malloc(CELL_BYTES));
    cell[0] = sentinel;
    cell[1] = tail != nullptr ? tail : cell;
    sentinel[1] = cell;
    static_cast<void**>(cell[1])[0] = cell;
    cell[2] = node;
    rdl.IncrementCount();
}

void RdlAppendClone(RenderDisplayList& rdl, CRDLNode const& node)
{
    CRDLNode* const temp = node.Clone();
    RdlAppendNode(rdl, temp->Clone());
    delete temp;
}

void RdlAppendCopy(RenderDisplayList& dst, RenderDisplayList const& source)
{
    if (source.GetCount() == 0)
        return;
    RdlListNode* const sentinel = source.GetNodeList();
    for (RdlListNode* cell = sentinel->Next; cell != sentinel; cell = cell->Next)
    {
        RdlAppendNode(dst, cell->Node->Clone());
    }
}

void RdlClear(RenderDisplayList& rdl)
{
    // FUN_0046bb50 (fastcall on the list). The sentinel stays; nothing else is tested.
    void** const sentinel = reinterpret_cast<void**>(rdl.GetNodeList());
    void** cur = static_cast<void**>(sentinel[0]);
    while (cur != sentinel)
    {
        void** const cell = cur;
        cur = static_cast<void**>(cur[0]);
        static_cast<void**>(cell[1])[0] = cell[0];
        static_cast<void**>(cell[0])[1] = cell[1];
        CRDLNode* const node = static_cast<CRDLNode*>(cell[2]);
        if (node != nullptr)
        {
            delete node;
            cell[2] = nullptr;
        }
        free(cell);
        rdl.DecrementCount();
    }
}

bool RdlRemoveLastParagraph(RenderDisplayList& rdl)
{
    // FUN_0057eb40: scans from the tail (vt+0x38 = operator ParagraphNode*), stops after the
    // head. Retail returns whatever is left in EAX; every call site ignores it. The port
    // reports found / not found.
    void** const sentinel = reinterpret_cast<void**>(rdl.GetNodeList());
    void** cur = static_cast<void**>(sentinel[1]);

    while (cur != sentinel)
    {
        CRDLNode* const node = static_cast<CRDLNode*>(cur[2]);
        if (node->operator CParagraphNode*() != nullptr)
        {
            void** const next = static_cast<void**>(cur[0]);
            void** const prev = static_cast<void**>(cur[1]);
            prev[0] = next;
            next[1] = prev;

            delete node;
            free(cur);
            rdl.DecrementCount();
            return true;
        }

        if (cur == static_cast<void**>(sentinel[0]))
            break;
        cur = static_cast<void**>(cur[1]);
    }

    return false;
}

// Helpers local to this file.
namespace
{
    void EmitRun(RenderDisplayList& rdl, const wchar_t* start, const wchar_t* end,
                 bool useTextPtr)
    {
        const int len = (int)(end - start);
        if (len <= 0)
            return;

        // Retail builds the node on the stack and appends a CLONE of it.
        if (useTextPtr)
        {
            CTextPtrNode node(start, len);
            RdlAppendNode(rdl, node.Clone());
        }
        else
        {
            CTextNode node(start, len);
            RdlAppendNode(rdl, node.Clone());
        }
    }

    void EmitEmptyLine(RenderDisplayList& rdl)
    {
        // Always a TextNode, never a TextPtrNode, whatever the flag.
        CTextNode node(g_EmptyLineText, -1);
        RdlAppendNode(rdl, node.Clone());
    }

    void EmitParagraph(RenderDisplayList& rdl)
    {
        CParagraphNode node;
        RdlAppendNode(rdl, node.Clone());
    }
} // namespace

void AppendTextMaybeXMLRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                           bool useTextPtr)
{
    // FUN_0057e2c0: no test of either argument; a failed XML read falls into FUN_0057db50.
    CXMLReader reader;
    if (reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text), count * 2))
        return;
    AppendTextAsRdl(text, count, rdl, useTextPtr);
}

void AppendTextAsRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                     bool useTextPtr)
{
    // FUN_0057db50. A zero length does nothing at all, not even an empty paragraph. Text itself
    // is not tested.
    if (count == 0)
        return;

    const wchar_t* runStart = text;
    const wchar_t* cursor = text;
    unsigned int index = 0;

    while (index < count)
    {
        const wchar_t ch = *cursor;

        if (ch == L'\r')
        {
            // A CR with nothing pending emits NO filler -- unlike LF and VT.
            EmitRun(rdl, runStart, cursor, useTextPtr);
            EmitParagraph(rdl);

            ++cursor;
            ++index;
            if (index < count && *cursor == L'\n')
            {
                ++cursor;
                ++index;
            }
            runStart = cursor;
            continue;
        }

        if (ch == L'\n' || ch == L'\v')
        {
            // An empty run becomes a single space, so a blank line still occupies a line.
            if (runStart == cursor)
                EmitEmptyLine(rdl);
            else
                EmitRun(rdl, runStart, cursor, useTextPtr);

            EmitParagraph(rdl);

            ++cursor;
            ++index;

            // After a LF retail also swallows a following CR. A VT does not.
            if (ch == L'\n' && index < count && *cursor == L'\r')
            {
                ++cursor;
                ++index;
            }
            runStart = cursor;
            continue;
        }

        ++cursor;
        ++index;
    }

    EmitRun(rdl, runStart, cursor, useTextPtr);
}

// Helpers local to this file.
namespace
{
    // FUN_0057da40's two resource lookups. Retail's custom RDL type is 23.
    const int RDL_RESOURCE_TYPE = 23;
    const int STRING_TABLE_RESOURCE_TYPE = 6;

    const wchar_t* LockRdlResource(HMODULE module, unsigned int lowID, unsigned int& outCount)
    {
        HRSRC const info = FindResourceExA(module, MAKEINTRESOURCEA(RDL_RESOURCE_TYPE),
                                           MAKEINTRESOURCEA(lowID), 0);
        if (info == nullptr)
            return nullptr;

        const DWORD bytes = SizeofResource(module, info);
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        const wchar_t* cursor = static_cast<const wchar_t*>(LockResource(data));
        if (cursor == nullptr)
            return nullptr;

        // The count is in characters, and a leading BOM is not part of the text.
        outCount = bytes / 2;
        if (outCount != 0 && *reinterpret_cast<const unsigned short*>(cursor) == 0xfeff)
        {
            outCount -= 1;
            cursor += 1;
        }
        return cursor;
    }

    const wchar_t* LockStringTableEntry(HMODULE module, unsigned int lowID,
                                        unsigned int& outCount)
    {
        // The same block/entry arithmetic GetIDsStringW uses.
        const unsigned int blockIndex = (lowID >> 4) + 1;
        const unsigned int entryIndex = lowID & 0xf;

        HRSRC const info = FindResourceExA(module, MAKEINTRESOURCEA(STRING_TABLE_RESOURCE_TYPE),
                                           MAKEINTRESOURCEA(blockIndex), 0);
        if (info == nullptr)
            return nullptr;
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        const unsigned short* cursor = static_cast<const unsigned short*>(LockResource(data));
        if (cursor == nullptr)
            return nullptr;

        for (unsigned int skip = entryIndex; skip != 0; --skip)
            cursor = cursor + cursor[0] + 1;

        outCount = cursor[0];
        return reinterpret_cast<const wchar_t*>(cursor + 1);
    }
} // namespace

// Retail: 0x0057da40
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl)
{
    HMODULE const module = GetIDsResourceModule(ids);
    if (module == nullptr)
        return false;

    const unsigned int lowID = ids & 0xffff;

    unsigned int count = 0;
    const wchar_t* text = LockRdlResource(module, lowID, count);
    if (text == nullptr)
        text = LockStringTableEntry(module, lowID, count);
    if (text == nullptr)
        return false;

    // FUN_0057da40: ordinary IDS strings are not XML and take the FUN_0057db50 split path;
    // RDLX / HTML infocard resources succeed on the XML branch.
    CXMLReader reader;
    if (!reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text), count * 2))
        AppendTextAsRdl(text, count, rdl, true);
    return true;
}

bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText)
{
    // Inlined at ~143 retail sites, all the same five steps.
    if (LoadIDsIntoRdl(ids, rdl))
    {
        // Strip the resource's trailing break so the text does not push what follows it onto
        // the next line.
        RdlRemoveLastParagraph(rdl);
        return true;
    }

    // No resource: a left-justified English stub instead.
    CJustifyNode justify((TextJustify)1);
    RdlAppendNode(rdl, justify.Clone());

    if (debugText != nullptr)
    {
        CTextNode text(debugText, -1);
        RdlAppendNode(rdl, text.Clone());
    }
    return false;
}

void LoadIDs(RenderDisplayList& rdl, unsigned ids)
{
    RdlClear(rdl);
    LoadIDsIntoRdl(ids, rdl);
}

void LoadIDsCut(RenderDisplayList& rdl, unsigned ids)
{
    RdlClear(rdl);
    if (LoadIDsIntoRdl(ids, rdl))
        RdlRemoveLastParagraph(rdl);
}

void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids)
{
    RdlClear(rdl);
    {
        CStyleNode const node(style);
        RdlAppendClone(rdl, node);
    }
    if (LoadIDsIntoRdl(ids, rdl))
        RdlRemoveLastParagraph(rdl);
}

TextRenderAttributes PackTextAttributes(unsigned char a, unsigned char b, unsigned char c,
                                        unsigned char d, unsigned long rgb)
{
    unsigned char const flags = (unsigned char)(
        (a & 1u) | ((b & 1u) << 1) | ((c & 1u) << 2) | ((d << 3) & 0xf8u));
    TextRenderAttributes attrs;
    attrs.Packed = (unsigned long)flags | ((rgb & 0xffffff) << 8);
    return attrs;
}

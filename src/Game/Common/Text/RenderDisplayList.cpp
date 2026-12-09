// RenderDisplayList (the rich text display list), StyleCollection, the LayoutRichText layout
// pass and lex_compare.
//
// execute draws or measures the list through a TextRenderContext and update steps its nodes
// (optimize is empty, as in retail). The node classes are in RDLNodes.cpp, the
// readers and writers in XMLReader.cpp and BinaryRDLReader.cpp.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <deque>
#include <list>
#include <vector>
#include <windows.h>

// LayoutRichText (.text:06326600). Lays Rdl out into OutRdl as lines no wider than MaxWidth:
// every committed node is cloned into OutRdl behind a PositionNode that places it. OriginH /
// OriginV are the H/V origin, bSingleLine is single-line mode (truncate with a "." marker),
// OutHeight receives the laid-out height, bWordWrap allows word wrap. The result is true when
// anything was split, deferred or dropped.
//
// The "." is measured in the font of its TRANode {Attrs 0x10, mask 0xff}; in single-line mode a
// dot narrower than MaxWidth reserves its width. RDLRefNode and StyleNode push a frame over their
// list and are not laid out themselves. A node that does not fit tries, in order: a word split
// (flag 0, only with bWordWrap and not bSingleLine), a deferral to the next line (bWordWrap and
// the line not empty), a hard split (flag 1); a node that cannot be split is committed whole
// (dropped in single-line mode). Justify 1 centres, 2 right-aligns, anything else is left. Retail clones each
// node into a temporary before the OutRdl insert (FUN_0632c490) and deletes it after; the port
// keeps that.
// Types and helpers local to this file.
namespace
{
    // One frame of retail's deque (8 bytes): the next list node and the list's sentinel.
    struct FLayoutFrame
    {
        RdlListNode* Cur;
        RdlListNode* End;
    };

    // One line entry (retail payload 0x18 of the 0x20-byte node, copied by FUN_0632d5a0):
    // VisualSize +0x00, content +0x10, tag byte +0x14 (1 = paragraph end, not emitted).
    struct FLayoutLineEntry
    {
        VisualSize Size;
        CRDLNode* Content;
        unsigned char Tag;
    };
} // namespace

namespace CmnText
{
    // FUN_0632c490: RenderDisplayList insert before Where (a null prev link is replaced by the
    // new node itself); the payload is FUN_0632d550, a Clone() of *Value. Every caller passes
    // the list's sentinel, i.e. an append.
    void InsertRdlCloneBefore(RenderDisplayList& rdl, RdlListNode* where, CRDLNode* const& value)
    {
        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* prev = where->Prev;
        newEntry->Next = where;
        if (prev == nullptr)
        {
            prev = newEntry;
        }
        newEntry->Prev = prev;
        where->Prev = newEntry;
        newEntry->Prev->Next = newEntry;
        newEntry->Node = value->Clone();
        rdl.IncrementCount();
    }
}

// Retail: 0x06326600
bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl, int maxWidth, RenderDisplayList& outRdl, int originH, int originV, bool singleLine, int* outHeight, bool wordWrap)
{
    bool result = false;
    std::list<CRDLNode*> fragments;        // split fragments, deleted at the end

    CTextRenderContext::State savedState;
    ctx.GetState(savedState);
    ctx.m_StateStack.push_front(savedState);
    const int fullWidth = maxWidth;

    // Retail builds the TRANode without a ctor call: set_attributes, +0x10 zeroed by hand.
    CTextNode ellipsis;
    ellipsis.SetText(L".", -1);
    TextRenderAttributes ellipsisAttrs;
    ellipsisAttrs.Packed = 0x10;
    CTRANode ellipsisAttrNode;
    ellipsisAttrNode.SetAttributes(ellipsisAttrs, TEXT_ATTR_FONT_MASK | TEXT_ATTR_STYLE_MASK);
    ellipsisAttrNode.SetDefaultMask(0);

    ctx.GetState(savedState);
    ctx.m_StateStack.push_front(savedState);
    {
        // TRANode::Execute inlined.
        const unsigned long current = ctx.m_CurrentAttrs.Packed;
        const unsigned long defaultValue = ctx.GetDefaultAttributes().Packed;
        const unsigned long defMask = ellipsisAttrNode.GetDefaultMask();
        const unsigned long mask = ellipsisAttrNode.GetMask();
        const unsigned long attrs = ellipsisAttrNode.GetAttributes().Packed;
        ctx.m_CurrentAttrs.Packed = ((((~defMask) & attrs) | (defMask & defaultValue)) & mask) | ((~mask) & current);
    }
    VisualSize ellipsisSize;
    {
        const std::wstring& dot = ellipsis.GetText();
        ctx.GetTextVisualSize(dot.c_str(), ellipsisSize, (int)dot.size());
    }
    ctx.SetState(ctx.m_StateStack.front());
    ctx.m_StateStack.pop_front();

    if (singleLine && ellipsisSize.Width < maxWidth)
    {
        maxWidth -= ellipsisSize.Width;
    }

    std::list<FLayoutLineEntry> line;
    int justifyMode = 0;
    int vCursor = originV;
    int remaining = maxWidth;               // width left on the line
    std::deque<FLayoutFrame> frames;
    {
        RdlListNode* const sentinel = rdl.GetNodeList();
        FLayoutFrame root = { sentinel->Next, sentinel };
        frames.push_back(root);
    }
    CRDLNode* node = nullptr;              // the pending node

    for (;;)
    {
        if (frames.size() == 0 && node == nullptr && line.size() == 0)
        {
            break;
        }
        bool broken = false;
        bool flush = false;

        if (node == nullptr)
        {
            if (frames.size() == 0)
            {
                flush = true;
            }
            else
            {
                FLayoutFrame& top = frames.back();
                if (top.Cur == top.End)
                {
                    frames.pop_back();
                    continue;
                }
                node = top.Cur->Node;
                top.Cur = top.Cur->Next;

                CRDLRefNode* const ref = node->operator CRDLRefNode*();
                if (ref != nullptr)
                {
                    RdlListNode* const sentinel = ref->GetList().GetNodeList();
                    FLayoutFrame frame = { sentinel->Next, sentinel };
                    frames.push_back(frame);
                    node = nullptr;
                    continue;
                }
                CStyleNode* const style = node->operator CStyleNode*();
                if (style != nullptr)
                {
                    RenderDisplayList& styleList = StyleCollection::GetStyle(style->GetStyleID());
                    RdlListNode* const sentinel = styleList.GetNodeList();
                    FLayoutFrame frame = { sentinel->Next, sentinel };
                    frames.push_back(frame);
                    node = nullptr;
                    continue;
                }
            }
        }

        if (!flush)
        {
            CParagraphNode* const paragraph = node->operator CParagraphNode*();
            CJustifyNode* const justify = node->operator CJustifyNode*();
            if (paragraph != nullptr)
            {
                node->Execute(ctx, false);
                FLayoutLineEntry entry;
                node->GetVisualSize(ctx, entry.Size);
                entry.Content = node;
                entry.Tag = 1;
                line.push_back(entry);
                node = nullptr;
            }
            else if (justify != nullptr)
            {
                justifyMode = (int)justify->GetJustify();
                node->Execute(ctx, false);
                node = nullptr;
                continue;
            }
            else
            {
                VisualSize size;
                node->GetVisualSize(ctx, size);
                if (size.Width <= remaining)
                {
                    node->Execute(ctx, false);
                    FLayoutLineEntry entry = { size, node, 0 };
                    line.push_back(entry);
                    remaining -= size.Width;
                    node = nullptr;
                    continue;
                }

                CRDLNode* left = nullptr;
                CRDLNode* right = nullptr;
                bool done = false;
                if (!singleLine)
                {
                    if (wordWrap && node->SplitAtSize(ctx, remaining, 0, left, right))
                    {
                        fragments.push_back(left);
                        fragments.push_back(right);
                        left->GetVisualSize(ctx, size);
                        FLayoutLineEntry entry = { size, left, 0 };
                        line.push_back(entry);
                        node = right;
                        broken = true;
                        result = true;
                        done = true;
                    }
                    else if (remaining != maxWidth && wordWrap)
                    {
                        broken = true;   // the node waits for the next line
                        result = true;
                        done = true;
                    }
                }
                if (!done)
                {
                    if (node->SplitAtSize(ctx, remaining, 1, left, right))
                    {
                        fragments.push_back(left);
                        fragments.push_back(right);
                        left->GetVisualSize(ctx, size);
                        FLayoutLineEntry entry = { size, left, 0 };
                        line.push_back(entry);
                        node = right;
                    }
                    else if (singleLine) // dropped
                    {
                        node = nullptr;
                    }
                    else // committed whole, overflowing
                    {
                        FLayoutLineEntry entry = { size, node, 0 };
                        line.push_back(entry);
                        node = nullptr;
                    }
                    broken = true;
                    result = true;
                }
            }
        }

        // Line flush. In single-line mode the whole line is dropped when even the dot does not
        // fit.
        if (singleLine && broken)
        {
            if (ellipsisSize.Width >= fullWidth)
            {
                line.clear();
            }
            FLayoutLineEntry spacer = { { 0, 0, 0, 0 }, &ellipsisAttrNode, 0 };
            line.push_back(spacer);
            FLayoutLineEntry dot = { ellipsisSize, &ellipsis, 0 };
            line.push_back(dot);
        }

        int lineWidth = 0;
        int maxBelow = 0;
        int maxAscent = 0;
        for (std::list<FLayoutLineEntry>::const_iterator it = line.begin(); it != line.end(); ++it)
        {
            const int below = it->Size.Height - it->Size.Ascent;
            if (below > maxBelow)
            {
                maxBelow = below;
            }
            if (it->Size.Ascent > maxAscent)
            {
                maxAscent = it->Size.Ascent;
            }
            lineWidth += it->Size.Width;
        }
        const int lineHeight = maxBelow + maxAscent;

        int hCursor = originH;
        if (justifyMode == TEXT_JUSTIFY_CENTER)
        {
            hCursor = (fullWidth - lineWidth) / 2 + originH;
        }
        else if (justifyMode == TEXT_JUSTIFY_RIGHT)
        {
            hCursor = fullWidth - lineWidth + originH;
        }

        RdlListNode* const outSentinel = outRdl.GetNodeList();
        for (std::list<FLayoutLineEntry>::const_iterator it = line.begin(); it != line.end(); ++it)
        {
            if (it->Tag == 0)
            {
                if (it->Size.Width > 0)
                {
                    CPositionNode pos;
                    pos.SetPos((float)hCursor,
                                (float)(maxAscent - it->Size.Ascent + vCursor));
                    CRDLNode* const posClone = pos.Clone();
                    InsertRdlCloneBefore(outRdl, outSentinel, posClone);
                    delete posClone;
                }
                CRDLNode* const contentClone = it->Content->Clone();
                InsertRdlCloneBefore(outRdl, outSentinel, contentClone);
                delete contentClone;
            }
            hCursor += it->Size.Width;
        }

        vCursor += lineHeight;
        line.clear();
        remaining = maxWidth;
        if (singleLine)
        {
            break;
        }
    }

    for (std::list<CRDLNode*>::iterator it = fragments.begin(); it != fragments.end(); ++it)
    {
        if (*it != nullptr)
        {
            delete *it;
        }
    }
    fragments.clear();

    {
        const CTextRenderContext::State& first = ctx.m_StateStack.front();
        ctx.m_CurrentAttrs.Packed = first.Attributes;
        ctx.SetPos(first.PosH, first.PosV);
        ctx.SetClipRect(first.ClipRect);
        ctx.m_StateStack.pop_front();
    }

    if (outHeight != nullptr)
    {
        *outHeight = vCursor - originV;
    }
    return result;
}

// Compares the text runs (TextNode / TextPtrNode) of two display lists, raw when
// bCaseSensitive is set, through towlower otherwise; returns the first difference (unsigned
// 16-bit code units subtracted).
// Retail leaves B's cursor on the run it consumed (it only advances past nodes without text), so
// every refill of B re-reads the same run and equal texts compare as -1; when B is a proper
// prefix of A, A's remainder is compared with B again from its start. The port steps B's cursor
// past a consumed run, so equal texts compare as 0 and A longer than B gives 1.
// One retail quirk reproduced as it is (deterministic):
//   * B's end test compares B's cursor with A's sentinel.
// RETAIL UB, not reproduced: with distinct lists the B walk never meets A's sentinel, so a B
// with no text left runs onto its own sentinel and dereferences its uninitialised payload.
// The port also stops at B's own sentinel (same result as reaching the end).
// Retail: 0x0632a020
int __cdecl LexCompare(RenderDisplayList const& a, RenderDisplayList const& b, bool caseSensitive)
{
    RdlListNode* const aSentinel = a.GetNodeList();
    RdlListNode* const bSentinel = b.GetNodeList();
    RdlListNode* aCur = aSentinel->Next;
    RdlListNode* bCur = bSentinel->Next;

    const wchar_t* aText = nullptr;
    int aLen = 0;
    const wchar_t* bText = nullptr;
    int bLen = 0;

    for (;;)
    {
        bText = nullptr;
        bLen = 0;
        for (;;)
        {
            while (aText == nullptr && aCur != aSentinel)
            {
                CRDLNode* const node = aCur->Node;
                CTextNode* const asText = node->operator CTextNode*();
                CTextPtrNode* const asPtr = node->operator CTextPtrNode*();
                if (asText != nullptr)
                {
                    aLen = (int)asText->GetText().size();
                    if (aLen != 0)
                    {
                        aText = asText->GetText().c_str();
                    }
                }
                else if (asPtr != nullptr)
                {
                    aLen = asPtr->GetTextLength();
                    aText = asPtr->GetText();
                }
                aCur = aCur->Next;
            }

            if (bText == nullptr)
            {
                for (;;)
                {
                    if (bCur == aSentinel || bCur == bSentinel)
                    {
                        return aText != nullptr ? 1 : 0;
                    }
                    CRDLNode* const node = bCur->Node;
                    CTextNode* const asText = node->operator CTextNode*();
                    CTextPtrNode* const asPtr = node->operator CTextPtrNode*();
                    if (asText != nullptr)
                    {
                        bLen = (int)asText->GetText().size();
                        if (bLen != 0)
                        {
                            bText = asText->GetText().c_str();
                            break; // cursor stays on this node
                        }
                    }
                    else if (asPtr != nullptr)
                    {
                        bText = asPtr->GetText();
                        bLen = asPtr->GetTextLength();
                        if (bText == nullptr)
                        {
                            return aText != nullptr ? 1 : 0;
                        }
                        break; // cursor stays on this node
                    }
                    bCur = bCur->Next;
                }
            }

            if (aText == nullptr)
            {
                return -1;
            }

            bool aExhausted = true;
            while (aLen > 0)
            {
                if (bLen <= 0)
                {
                    aExhausted = false; // A still has characters
                    break;
                }
                unsigned int charA = 0;
                unsigned int charB = 0;
                if (caseSensitive)
                {
                    charA = (unsigned short)*aText;
                    charB = (unsigned short)*bText;
                }
                else
                {
                    charA = (unsigned short)towlower(*aText);
                    charB = (unsigned short)towlower(*bText);
                }
                const int diff = (int)charA - (int)charB;
                if (diff != 0)
                {
                    return diff;
                }
                ++aText;
                ++bText;
                --aLen;
                --bLen;
            }
            if (aExhausted)
            {
                aText = nullptr;
                aLen = 0;
            }

            if (bLen > 0)
            {
                continue; // B keeps its run
            }
            // Retail (0632a020) leaves B's cursor on the run it consumed, so every refill
            // re-reads it and equal texts compare as -1. The port steps past the consumed run.
            bCur = bCur->Next;
            break; // B's run is dropped
        }
    }
}

// ============================================================================
// StyleCollection -- static style registry.
// ============================================================================

// Retail .data:06401950 (static initializer 0x0632a1d0, atexit 0x0632a200).
std::map<unsigned short, StyleCollection::Style> StyleCollection::s_Styles;

// Helpers local to this file.
namespace
{
    // The erase-everything loop retail inlines into set_style(Rdl) and FUN_0632a2f0 (node holder
    // dtor FUN_0632d6e0). The sentinel stays.
    void EraseAllStyleNodes(RenderDisplayList& rdl)
    {
        RdlListNode* const sentinel = rdl.GetNodeList();
        RdlListNode* cur = sentinel->Next;
        while (cur != sentinel)
        {
            RdlListNode* const next = cur->Next;
            RdlListNode* const prev = cur->Prev;
            prev->Next = next;
            next->Prev = prev;
            CRDLNode* node = cur->Node;
            if (node != nullptr)
            {
                delete node;
            }
            free(cur);
            rdl.DecrementCount();
            cur = next;
        }
    }
} // namespace

// Called by set_style(Id, Attrs); retail's name is not recoverable (nothing
// about Style is exported). No null test of the first clone.
// Retail: 0x0632a2f0
void StyleCollection::Style::ResetToAttributes(TextRenderAttributes const& attrs)
{
    EraseAllStyleNodes(*this);
    CTRANode temp(attrs, 0xFFFFFFFF, 0);
    CRDLNode* const firstClone = temp.Clone();
    InsertRdlCloneBefore(*this, GetNodeList(), firstClone);
    delete firstClone;
}

void __cdecl StyleCollection::SetStyle(unsigned short id, const RenderDisplayList& rdl)
{
    // RVA 0xCA3F0 (operator[] is FUN_0632c190). Retail reads Rdl's first node before the erase
    // loop; passing the entry itself (set_style(Id, get_style(Id))) therefore walks freed nodes
    // in retail. The port reads it after the erase, so that case leaves the entry empty.
    Style& entry = s_Styles[id];
    EraseAllStyleNodes(entry);
    RdlListNode* const srcSentinel = rdl.GetNodeList();
    for (RdlListNode* srcCur = srcSentinel->Next; srcCur != srcSentinel; srcCur = srcCur->Next)
    {
        InsertRdlCloneBefore(entry, entry.GetNodeList(), srcCur->Node);
    }
}

void __cdecl StyleCollection::SetStyle(unsigned short id, const TextRenderAttributes& attrs)
{
    s_Styles[id].ResetToAttributes(attrs);
}

RenderDisplayList& __cdecl StyleCollection::GetStyle(unsigned short id)
{
    // RVA 0xCA4D0. A lookup, not operator[]: a miss inserts nothing and returns a
    // function-local static empty list (.data:06401940, guard bit 0 of DAT_0640194c).
    std::map<unsigned short, Style>::iterator it = s_Styles.find(id);
    if (it != s_Styles.end())
    {
        return it->second;
    }
    static RenderDisplayList emptyStyle;
    return emptyStyle;
}

void __cdecl StyleCollection::RemoveStyle(unsigned short)
{
    // 0x062a8920 (ICF-folded empty body). Retail never removes a style.
}

// ============================================================================
// RenderDisplayList -- linked list of RDLNode pointers, [0] = next, [1] = prev.
// ============================================================================

RenderDisplayList::RenderDisplayList()
{
    // RVA 0xC5BB0 (ordinal 394). Retail leaves the +0x00 allocator byte uninitialised (read
    // from fresh stack scratch); the port zeroes it.
    m_Allocator = 0;
    RdlListNode* const sentinel = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    m_NodeList = sentinel;
    m_Count = 0;
}

RenderDisplayList::RenderDisplayList(const RenderDisplayList& other)
{
    // .text:06325be0. No null tests of the head, the source list or the source nodes.
    m_Allocator = other.m_Allocator;
    RdlListNode* const sentinel = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    m_NodeList = sentinel;
    m_Count = 0;

    // Append in order (sentinel[1] is the tail).
    RdlListNode* const otherSentinel = other.m_NodeList;
    for (RdlListNode* otherCur = otherSentinel->Next; otherCur != otherSentinel; otherCur = otherCur->Next)
    {
        CRDLNode* srcNode = otherCur->Node;

        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* tail = sentinel->Prev;
        if (tail == nullptr) tail = newEntry;   // retail's degenerate-head fixup
        newEntry->Next = sentinel;
        newEntry->Prev = tail;
        sentinel->Prev = newEntry;
        tail->Next = newEntry;
        newEntry->Node = srcNode->Clone();
        m_Count++;
    }
}

RenderDisplayList::~RenderDisplayList()
{
    // .text:06325d90 (node holder dtor FUN_063272c0). +0x00 is not touched.
    RdlListNode* const sentinel = m_NodeList;
    RdlListNode* cur = sentinel->Next;
    while (cur != sentinel)
    {
        RdlListNode* const next = cur->Next;
        RdlListNode* const prev = cur->Prev;
        prev->Next = next;
        next->Prev = prev;
        if (cur->Node != nullptr)
        {
            delete cur->Node;
            cur->Node = nullptr;
        }
        free(cur);
        --m_Count;
        cur = next;
    }
    free(sentinel);
    m_NodeList = nullptr;
    m_Count = 0;
}

RenderDisplayList& RenderDisplayList::operator=(const RenderDisplayList& other)
{
    // .text:06325cb0: VC6 list::operator= over an owning-pointer element whose ASSIGNMENT is a
    // plain pointer copy. +0x00 is not touched (only the copy constructor copies that byte).
    //
    // RETAIL UB, not reproduced: step 1 leaks this list's old nodes and leaves both lists
    // pointing at the same RDLNode objects, so destroying either list later frees nodes the
    // other still uses (a double delete once both are gone). The port keeps the shape but
    // makes step 1 deterministic: the old node is deleted and Other's node is cloned into the
    // slot, so the content after the assignment is what retail's is, without the shared
    // ownership.
    if (this == &other)
    {
        return *this;
    }

    RdlListNode* const sentinel = m_NodeList;
    RdlListNode* const otherSentinel = other.m_NodeList;
    RdlListNode* cur = sentinel->Next;
    RdlListNode* otherCur = otherSentinel->Next;

    // 1. Common prefix.
    while (cur != sentinel && otherCur != otherSentinel)
    {
        CRDLNode* const old = cur->Node;
        CRDLNode* const src = otherCur->Node;
        cur->Node = (src != nullptr) ? src->Clone() : nullptr; // retail copies the pointer, null too
        delete old;
        cur = cur->Next;
        otherCur = otherCur->Next;
    }

    // 2. Erase this list's surplus.
    while (cur != sentinel)
    {
        RdlListNode* const next = cur->Next;
        RdlListNode* const prev = cur->Prev;
        prev->Next = next;
        next->Prev = prev;
        if (cur->Node != nullptr)
        {
            delete cur->Node;
            cur->Node = nullptr;
        }
        free(cur);
        --m_Count;
        cur = next;
    }

    // 3. Clone Other's remainder onto the tail (insert before the sentinel).
    while (otherCur != otherSentinel)
    {
        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* tail = sentinel->Prev;
        if (tail == nullptr)
        {
            tail = newEntry; // retail's degenerate-head fixup
        }
        newEntry->Next = sentinel;
        newEntry->Prev = tail;
        sentinel->Prev = newEntry;
        tail->Next = newEntry;
        newEntry->Node = otherCur->Node->Clone();
        ++m_Count;
        otherCur = otherCur->Next;
    }
    return *this;
}

void RenderDisplayList::Execute(CTextRenderContext& ctx, bool draw)
{
    // .text:06329cd0. No null tests in retail.
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        cur->Node->Execute(ctx, draw);
    }
}

void RenderDisplayList::Update(float dt)
{
    // .text:06329d00. No null tests in retail.
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        cur->Node->Update(dt);
    }
}

void RenderDisplayList::GetDimensions(CTextRenderContext& ctx, float& outWidth,
                                        float& outHeight, float& outDepth)
{
    // .text:06329d30. push_state is inlined with its 0x20-byte record built in the stack
    // bytes that are then reused as the VisualSize every GetVisualSize below writes into, so
    // NodeSize starts out as the record: Ascent (+0x08) = the saved PosV. Only Ascent is read.
    VisualSize nodeSize;
    nodeSize.Width = (int)ctx.GetCurrentAttributes().Packed;
    nodeSize.Height = 0; // record +0x04, never written by retail; never read here
    nodeSize.Ascent = ctx.GetPosV();
    nodeSize.Descent = ctx.GetPosH();
    ctx.PushState();

    ctx.ResetToDefault();
    ctx.SetPos(0, 0);

    float minV = 100000.0f;
    float maxAscent = 0.0f;
    float minH = 100000.0f;
    float maxH = 0.0f;
    float maxV = 0.0f;

    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        CRDLNode* const node = cur->Node;

        // A node whose GetVisualSize writes nothing (RDLRefNode) leaves the previous Ascent in
        // place.
        node->GetVisualSize(ctx, nodeSize);
        node->Execute(ctx, false);

        // PosH stays on the x87 stack (an exact double); PosV is stored to a float. The raw pen
        // fields, no origin.
        const double curH = (double)ctx.GetPosH();
        const float curV = (float)ctx.GetPosV();

        if (!(maxH > curH))
        {
            maxH = (float)curH;
        }
        if (!(minH < curH))
        {
            minH = (float)curH;
        }
        if (!(maxV > curV))
        {
            maxV = curV;
        }
        if (!(minV < curV))
        {
            minV = curV;
        }
        const double ascent = (double)nodeSize.Ascent;
        if (!(maxAscent > ascent))
        {
            maxAscent = (float)ascent;
        }
    }

    ctx.PopState();

    outWidth = maxH - minH;
    outHeight = maxV - minV;
    outDepth = maxAscent;
}

void RenderDisplayList::Optimize()
{
    // 0x062a8920 (ICF-folded empty body). Retail's optimize does nothing.
}

int RenderDisplayList::GetElementCount() const
{
    // .text:06329f30: the sum of every node's GetElementSize -- not the node count.
    int total = 0;
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        int nodeSize = 0;
        cur->Node->GetElementSize(nodeSize);
        total += nodeSize;
    }
    return total;
}

bool RenderDisplayList::GetElementPos(CTextRenderContext& ctx, int index,
                                         float& outH, float& outV, float& outDepth)
{
    // .text:06329f70. The outputs are written and the result is true whether or not Index
    // was found.
    int localPos = 0;
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        CRDLNode* const node = cur->Node;
        int size = 0;
        node->GetElementSize(size);
        if (index < size)
        {
            node->GetElementPos(index, ctx, localPos);
            break;
        }
        node->Execute(ctx, false);
        index -= size;
    }

    outH = (float)(ctx.GetPosH() + localPos);
    outV = (float)ctx.GetPosV();
    outDepth = (float)ctx.GetCellHeight();
    return true;
}

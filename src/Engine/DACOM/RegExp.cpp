// The g_RegExp component: Henry Spencer's regexp (compile and execute) behind the IRegExp interface,
// with its component factory.
//
// RegisterRegExpComponent registers the factory with the component manager; DllMain calls it.
//
// Retail: dacom.dll, the g_RegExp component.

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
    // g_RegExp component: Henry Spencer's regexp (regcomp / regexec) behind IRegExp

    // Node opcodes (OP(p) = p[0]; NEXT offset in p[1..2], big-endian; operand from p+3).
    enum RegexOpcode : char
    {
        REG_OP_END = 0,
        REG_OP_BOL = 1,
        REG_OP_EOL = 2,
        REG_OP_ANY = 3,
        REG_OP_ANY_OF = 4,
        REG_OP_ANY_BUT = 5,
        REG_OP_BRANCH = 6,
        REG_OP_BACK = 7,
        REG_OP_EXACTLY = 8,
        REG_OP_NOTHING = 9,
        REG_OP_STAR = 10,
        REG_OP_PLUS = 11,
        REG_OP_WORD_START = 12, // "\<"
        REG_OP_WORD_END = 13,   // "\>"
        REG_OP_OPEN = 20,
        REG_OP_CLOSE = 30,
    };

    const int REG_SUB_EXPRESSIONS = 10;
    const unsigned char REG_MAGIC = 0x9c;

    // Parse flags.
    enum RegexParseFlag : int
    {
        REG_WORST = 0,
        REG_HAS_WIDTH = 1,
        REG_SIMPLE = 2,
        REG_SP_START = 4,
    };

    // Retail compiled program, malloc'd as 0x60 + code size: startp +0, endp +0x28,
    // regstart +0x50, reganch +0x51, regmust +0x54, regmlen +0x58, program +0x5c.
    struct RegexpProgram
    {
        const char* StartP[REG_SUB_EXPRESSIONS];
        const char* EndP[REG_SUB_EXPRESSIONS];
        char RegStart;
        char RegAnch;
        char* RegMust;
        int RegMLen;
        char Program[1];
    };

    // Compiler / matcher globals (not reentrant, as retail).
    const char* g_RegParse = nullptr; // DAT_065b8b80; borrowed pattern cursor
    int g_RegNpar = 0;             // DAT_065b8b78
    char g_RegDummy = 0;           // DAT_065b8b84
    char* g_RegCode = nullptr;     // DAT_065b8b88
    long g_RegSize = 0;            // DAT_065b8b8c
    const char* g_RegInput = nullptr; // DAT_065b8b7c; borrowed subject cursor
    const char* g_RegBol = nullptr;   // DAT_065b8b98; subject start
    const char** g_RegStartP = nullptr; // DAT_065b8b90; writable capture pointers
    const char** g_RegEndP = nullptr;   // DAT_065b8b94; writable capture pointers

    char* RegBranch(int* flagP);
    char* RegPiece(int* flagP);
    char* RegAtom(int* flagP);

    char* RegOperand(char* node) { return node + 3; }

    // Retail FUN_065b5a00.
    char* RegNext(char* node)
    {
        if (node == &g_RegDummy)
            return nullptr;
        const int offset = (((unsigned char)(node[1])) << 8) + (unsigned char)(node[2]);
        if (offset == 0)
            return nullptr;
        if (node[0] == REG_OP_BACK)
            return node - offset;
        return node + offset;
    }

    // Retail FUN_065b5340: emits a node (or only counts it in the sizing pass).
    char* RegNode(char op)
    {
        char* ret = g_RegCode;
        if (ret == &g_RegDummy)
        {
            g_RegSize += 3;
            return ret;
        }
        char* ptr = ret;
        *ptr++ = op;
        *ptr++ = '\0';
        *ptr++ = '\0';
        g_RegCode = ptr;
        return ret;
    }

    // Retail FUN_065b5380.
    void RegC(char byte)
    {
        if (g_RegCode != &g_RegDummy)
            *g_RegCode++ = byte;
        else
            ++g_RegSize;
    }

    // Retail FUN_065b53b0: inserts a node in front of Operand, moving the code up 3 bytes.
    void RegInsert(char op, char* operand)
    {
        if (g_RegCode == &g_RegDummy)
        {
            g_RegSize += 3;
            return;
        }
        char* source = g_RegCode;
        g_RegCode += 3;
        char* destination = g_RegCode;
        while (source > operand)
            *--destination = *--source;
        char* place = operand;
        *place++ = op;
        *place++ = '\0';
        *place++ = '\0';
    }

    // Retail FUN_065b5400: points the last node of a chain at Value.
    void RegTail(char* node, char* value)
    {
        if (node == &g_RegDummy)
            return;
        char* scan = node;
        for (;;)
        {
            char* temp = RegNext(scan);
            if (temp == nullptr)
                break;
            scan = temp;
        }
        int offset = 0;
        if (scan[0] == REG_OP_BACK)
            offset = (int)(scan - value);
        else
            offset = (int)(value - scan);
        scan[1] = (char)((offset >> 8) & 0xff);
        scan[2] = (char)(offset & 0xff);
    }

    // Retail FUN_065b5460: RegTail on the operand of a BRANCH.
    void RegOpTail(char* node, char* value)
    {
        if (node == nullptr || node == &g_RegDummy || node[0] != REG_OP_BRANCH)
            return;
        RegTail(RegOperand(node), value);
    }

    // Retail FUN_065b4b60: alternation, optionally parenthesised. Alternatives are separated
    // by '|' or a newline.
    char* Reg(int paren, int* flagP)
    {
        int parenNumber = 0;
        char* ret = nullptr;
        int flags = 0;

        *flagP = REG_HAS_WIDTH;
        if (paren != 0)
        {
            if (g_RegNpar >= REG_SUB_EXPRESSIONS)
                return nullptr;
            parenNumber = g_RegNpar;
            ++g_RegNpar;
            ret = RegNode((char)(REG_OP_OPEN + parenNumber));
        }

        char* branch = RegBranch(&flags);
        if (branch == nullptr)
            return nullptr;
        if (ret != nullptr)
            RegTail(ret, branch);
        else
            ret = branch;
        for (;;)
        {
            if ((flags & REG_HAS_WIDTH) == 0)
                *flagP &= ~REG_HAS_WIDTH;
            *flagP |= flags & REG_SP_START;
            if (*g_RegParse != '|' && *g_RegParse != '\n')
                break;
            ++g_RegParse;
            branch = RegBranch(&flags);
            if (branch == nullptr)
                return nullptr;
            RegTail(ret, branch);
        }

        char* ender = RegNode(paren != 0 ? (char)(REG_OP_CLOSE + parenNumber) : REG_OP_END);
        RegTail(ret, ender);
        for (char* scan = ret; scan != nullptr; scan = RegNext(scan))
            RegOpTail(scan, ender);

        if (paren != 0)
        {
            if (*g_RegParse++ != ')')
                return nullptr;
        }
        else if (*g_RegParse != '\0')
        {
            return nullptr;
        }
        return ret;
    }

    // Retail FUN_065b4c80: one alternative - a run of pieces.
    char* RegBranch(int* flagP)
    {
        *flagP = REG_WORST;
        char* ret = RegNode(REG_OP_BRANCH);
        char* chain = nullptr;
        while (*g_RegParse != '\0' && *g_RegParse != ')' && *g_RegParse != '\n' && *g_RegParse != '|')
        {
            int flags = 0;
            char* latest = RegPiece(&flags);
            if (latest == nullptr)
                return nullptr;
            *flagP |= flags & REG_HAS_WIDTH;
            if (chain == nullptr)
                *flagP |= flags & REG_SP_START;
            else
                RegTail(chain, latest);
            chain = latest;
        }
        if (chain == nullptr)
            RegNode(REG_OP_NOTHING);
        return ret;
    }

    bool RegIsMultiplier(char ch) { return ch == '*' || ch == '+' || ch == '?'; }

    // Retail FUN_065b4d20: an atom with an optional '*', '+' or '?'.
    char* RegPiece(int* flagP)
    {
        int flags = 0;
        char* ret = RegAtom(&flags);
        if (ret == nullptr)
            return nullptr;

        const char op = *g_RegParse;
        if (!RegIsMultiplier(op))
        {
            *flagP = flags;
            return ret;
        }
        if ((flags & REG_HAS_WIDTH) == 0 && op != '?')
            return nullptr;
        *flagP = op != '+' ? (REG_WORST | REG_SP_START) : (REG_WORST | REG_HAS_WIDTH);

        if (op == '*' && (flags & REG_SIMPLE) != 0)
        {
            RegInsert(REG_OP_STAR, ret);
        }
        else if (op == '*')
        {
            // x* as (x&|), where & means "self".
            RegInsert(REG_OP_BRANCH, ret);
            RegOpTail(ret, RegNode(REG_OP_BACK));
            RegOpTail(ret, ret);
            RegTail(ret, RegNode(REG_OP_BRANCH));
            RegTail(ret, RegNode(REG_OP_NOTHING));
        }
        else if (op == '+' && (flags & REG_SIMPLE) != 0)
        {
            RegInsert(REG_OP_PLUS, ret);
        }
        else if (op == '+')
        {
            // x+ as x(&|).
            char* next = RegNode(REG_OP_BRANCH);
            RegTail(ret, next);
            RegTail(RegNode(REG_OP_BACK), ret);
            RegTail(next, RegNode(REG_OP_BRANCH));
            RegTail(ret, RegNode(REG_OP_NOTHING));
        }
        else if (op == '?')
        {
            // x? as (x|).
            RegInsert(REG_OP_BRANCH, ret);
            RegTail(ret, RegNode(REG_OP_BRANCH));
            char* next = RegNode(REG_OP_NOTHING);
            RegTail(ret, next);
            RegOpTail(ret, next);
        }
        ++g_RegParse;
        if (RegIsMultiplier(*g_RegParse))
            return nullptr;
        return ret;
    }

    // Retail FUN_065b4e90: the lowest level. Besides Spencer's original this build knows "\<"
    // and "\>" (word start / end), backslash escapes inside literal runs, and the class
    // escapes \- \\ \d \n \r \s \t (any other class escape is dropped).
    char* RegAtom(int* flagP)
    {
        char* ret = nullptr;
        *flagP = REG_WORST;

        const char first = *g_RegParse++;
        bool literal = false;
        switch (first)
        {
        case '^':
            return RegNode(REG_OP_BOL);
        case '$':
            return RegNode(REG_OP_EOL);
        case '.':
            ret = RegNode(REG_OP_ANY);
            *flagP |= REG_HAS_WIDTH | REG_SIMPLE;
            return ret;
        case '[':
        {
            if (*g_RegParse == '^')
            {
                ret = RegNode(REG_OP_ANY_BUT);
                ++g_RegParse;
            }
            else
            {
                ret = RegNode(REG_OP_ANY_OF);
            }
            if (*g_RegParse == ']' || *g_RegParse == '-')
                RegC(*g_RegParse++);
            while (*g_RegParse != '\0' && *g_RegParse != ']')
            {
                const char ch = *g_RegParse++;
                if (ch == '-')
                {
                    if (*g_RegParse == ']' || *g_RegParse == '\0')
                    {
                        RegC('-');
                    }
                    else
                    {
                        int classValue = (unsigned char)(g_RegParse[-2]) + 1;
                        const int classEnd = (unsigned char)(*g_RegParse);
                        if (classValue > classEnd + 1)
                            return nullptr;
                        for (; classValue <= classEnd; ++classValue)
                            RegC((char)classValue);
                        ++g_RegParse;
                    }
                }
                else if (ch == '\\')
                {
                    const char escaped = *g_RegParse++;
                    switch (escaped)
                    {
                    case '-':
                        RegC('-');
                        break;
                    case '\\':
                        RegC('\\');
                        break;
                    case 'd':
                        for (int digit = '0'; digit <= '9'; ++digit)
                            RegC((char)digit);
                        break;
                    case 'n':
                        RegC('\n');
                        break;
                    case 'r':
                        RegC('\r');
                        break;
                    case 's':
                        RegC(' ');
                        RegC('\t');
                        RegC('\n');
                        RegC('\r');
                        break;
                    case 't':
                        RegC('\t');
                        break;
                    default:
                        break;
                    }
                }
                else
                {
                    RegC(ch);
                }
            }
            RegC('\0');
            if (*g_RegParse != ']')
                return nullptr;
            ++g_RegParse;
            *flagP |= REG_HAS_WIDTH | REG_SIMPLE;
            return ret;
        }
        case '(':
        {
            int flags = 0;
            ret = Reg(1, &flags);
            if (ret == nullptr)
                return nullptr;
            *flagP |= flags & (REG_HAS_WIDTH | REG_SP_START);
            return ret;
        }
        case '\0':
        case '\n':
        case '|':
        case ')':
        case '?':
        case '+':
        case '*':
            return nullptr;
        case '\\':
        {
            const char escaped = *g_RegParse++;
            if (escaped == '\0')
                return nullptr;
            if (escaped == '<')
                return RegNode(REG_OP_WORD_START);
            if (escaped == '>')
                return RegNode(REG_OP_WORD_END);
            literal = true; // the escaped char starts a literal run
            break;
        }
        default:
            literal = true;
            break;
        }

        if (!literal)
            return nullptr;

        // Literal run: back up to the first char, then copy chars while the next
        // one is not special. Before a multiplier the last char is given back (unless it is
        // the only one) so the multiplier applies to it alone.
        --g_RegParse;
        ret = RegNode(REG_OP_EXACTLY);
        const char* lastStart = nullptr;
        for (;;)
        {
            const char ch = *g_RegParse;
            ++g_RegParse;
            const char next = *g_RegParse;
            if (next == '*' || next == '+' || next == '?')
            {
                if (lastStart == nullptr)
                    RegC(ch);
                else
                    g_RegParse = lastStart;
                break;
            }
            if (next == '\0' || next == '\n' || next == '$' || next == '(' || next == ')' || next == '.' ||
                next == '[' || next == '^' || next == '|')
            {
                RegC(ch);
                break;
            }
            if (next == '\\')
            {
                RegC(ch);
                const char escaped = g_RegParse[1];
                if (escaped == '\0' || escaped == '<' || escaped == '>')
                    break;
                lastStart = g_RegParse;
                ++g_RegParse;
                continue;
            }
            RegC(ch);
            lastStart = g_RegParse;
        }
        RegC('\0');
        *flagP |= REG_HAS_WIDTH;
        if (lastStart == nullptr)
            *flagP |= REG_SIMPLE;
        return ret;
    }

    // Retail FUN_065b4a10: two passes (size, then emit). Unlike Spencer's original there is
    // no regerror; every failure just returns null (the second-pass failure leaks the block,
    // as retail).
    RegexpProgram* RegComp(const char* expression)
    {
        if (expression == nullptr)
            return nullptr;

        int flags = 0;
        g_RegParse = expression;
        g_RegNpar = 1;
        g_RegSize = 0;
        g_RegCode = &g_RegDummy;
        RegC((char)REG_MAGIC);
        if (Reg(0, &flags) == nullptr)
            return nullptr;
        if (g_RegSize >= 0x7fff)
            return nullptr;

        RegexpProgram* program = static_cast<RegexpProgram*>(malloc(sizeof(RegexpProgram) + g_RegSize));
        if (program == nullptr)
            return nullptr;

        g_RegParse = expression;
        g_RegNpar = 1;
        g_RegCode = program->Program;
        RegC((char)REG_MAGIC);
        if (Reg(0, &flags) == nullptr)
            return nullptr;

        program->RegStart = '\0';
        program->RegAnch = 0;
        program->RegMust = nullptr;
        program->RegMLen = 0;
        char* scan = program->Program + 1;
        if (RegNext(scan)[0] != REG_OP_END)
            return program;

        scan = RegOperand(scan);
        if (scan[0] == REG_OP_EXACTLY)
            program->RegStart = *RegOperand(scan);
        else if (scan[0] == REG_OP_BOL)
            ++program->RegAnch;

        if ((flags & REG_SP_START) == 0)
            return program;

        char* longest = nullptr;
        int length = 0;
        for (; scan != nullptr; scan = RegNext(scan))
        {
            if (scan[0] == REG_OP_EXACTLY && (int)(std::strlen(RegOperand(scan))) >= length)
            {
                longest = RegOperand(scan);
                length = (int)(std::strlen(RegOperand(scan)));
            }
        }
        program->RegMust = longest;
        program->RegMLen = length;
        return program;
    }

    int RegMatch(char* program);

    // Retail FUN_065b5910: how many times the simple node
    // at Node matches from g_RegInput; g_RegInput is left after the run.
    int RegRepeat(char* node)
    {
        int count = 0;
        const char* scan = g_RegInput;
        char* operand = RegOperand(node);
        switch (node[0])
        {
        case REG_OP_ANY:
            count = (int)(std::strlen(scan));
            scan += count;
            break;
        case REG_OP_EXACTLY:
            while (*operand == *scan)
            {
                ++count;
                ++scan;
            }
            break;
        case REG_OP_ANY_OF:
            while (*scan != '\0' && std::strchr(operand, *scan) != nullptr)
            {
                ++count;
                ++scan;
            }
            break;
        case REG_OP_ANY_BUT:
            while (*scan != '\0' && std::strchr(operand, *scan) == nullptr)
            {
                ++count;
                ++scan;
            }
            break;
        default:
            count = 0;
            break;
        }
        g_RegInput = scan;
        return count;
    }

    // Retail calls isalnum with the sign-extended char (MOVSX); the port passes the byte value
    // so the modern CRT's range assertion cannot fire. Same result for ASCII.
    bool RegIsWordChar(char ch) { return isalnum((unsigned char)ch) != 0 || ch == '_'; }

    // Retail FUN_065b55f0: the matcher proper.
    int RegMatch(char* program)
    {
        char* scan = program;
        while (scan != nullptr)
        {
            char* next = RegNext(scan);
            const int op = (int)(scan[0]);
            if (op == REG_OP_BOL)
            {
                if (g_RegInput != g_RegBol)
                    return 0;
            }
            else if (op == REG_OP_EOL)
            {
                if (*g_RegInput != '\0')
                    return 0;
            }
            else if (op == REG_OP_WORD_START)
            {
                if (!RegIsWordChar(*g_RegInput))
                    return 0;
                if (g_RegInput > g_RegBol && RegIsWordChar(g_RegInput[-1]))
                    return 0;
            }
            else if (op == REG_OP_WORD_END)
            {
                if (RegIsWordChar(*g_RegInput))
                    return 0;
            }
            else if (op == REG_OP_ANY)
            {
                if (*g_RegInput == '\0')
                    return 0;
                ++g_RegInput;
            }
            else if (op == REG_OP_EXACTLY)
            {
                char* operand = RegOperand(scan);
                if (*operand != *g_RegInput)
                    return 0;
                const int length = (int)(std::strlen(operand));
                if (length > 1 && std::strncmp(operand, g_RegInput, length) != 0)
                    return 0;
                g_RegInput += length;
            }
            else if (op == REG_OP_ANY_OF)
            {
                if (*g_RegInput == '\0' || std::strchr(RegOperand(scan), *g_RegInput) == nullptr)
                    return 0;
                ++g_RegInput;
            }
            else if (op == REG_OP_ANY_BUT)
            {
                if (*g_RegInput == '\0' || std::strchr(RegOperand(scan), *g_RegInput) != nullptr)
                    return 0;
                ++g_RegInput;
            }
            else if (op == REG_OP_NOTHING || op == REG_OP_BACK)
            {
            }
            else if (op > REG_OP_OPEN && op < REG_OP_OPEN + REG_SUB_EXPRESSIONS)
            {
                const int number = op - REG_OP_OPEN;
                const char* save = g_RegInput;
                if (RegMatch(next) == 0)
                    return 0;
                if (g_RegStartP[number] == nullptr)
                    g_RegStartP[number] = save;
                return 1;
            }
            else if (op > REG_OP_CLOSE && op < REG_OP_CLOSE + REG_SUB_EXPRESSIONS)
            {
                const int number = op - REG_OP_CLOSE;
                const char* save = g_RegInput;
                if (RegMatch(next) == 0)
                    return 0;
                if (g_RegEndP[number] == nullptr)
                    g_RegEndP[number] = save;
                return 1;
            }
            else if (op == REG_OP_BRANCH)
            {
                if (next[0] != REG_OP_BRANCH)
                {
                    next = RegOperand(scan); // no choice, avoid recursion
                }
                else
                {
                    do
                    {
                        const char* save = g_RegInput;
                        if (RegMatch(RegOperand(scan)) != 0)
                            return 1;
                        g_RegInput = save;
                        scan = RegNext(scan);
                    } while (scan != nullptr && scan[0] == REG_OP_BRANCH);
                    return 0;
                }
            }
            else if (op == REG_OP_STAR || op == REG_OP_PLUS)
            {
                char nextCh = '\0';
                if (next[0] == REG_OP_EXACTLY)
                    nextCh = *RegOperand(next);
                const int minimum = op == REG_OP_STAR ? 0 : 1;
                const char* save = g_RegInput;
                int number = RegRepeat(RegOperand(scan));
                while (number >= minimum)
                {
                    if (nextCh == '\0' || *g_RegInput == nextCh)
                    {
                        if (RegMatch(next) != 0)
                            return 1;
                    }
                    --number;
                    g_RegInput = save + number;
                }
                return 0;
            }
            else if (op == REG_OP_END)
            {
                return 1;
            }
            else
            {
                return 0; // OPEN+0, CLOSE+0 and unknown opcodes
            }
            scan = next;
        }
        return 0;
    }

    // Retail FUN_065b5580: one attempt at Start.
    int RegTry(RegexpProgram* program, const char* start)
    {
        g_RegInput = start;
        g_RegStartP = program->StartP;
        g_RegEndP = program->EndP;
        for (int index = 0; index < REG_SUB_EXPRESSIONS; ++index)
        {
            program->StartP[index] = nullptr;
            program->EndP[index] = nullptr;
        }
        if (RegMatch(program->Program + 1) != 0)
        {
            program->StartP[0] = start;
            program->EndP[0] = g_RegInput;
            return 1;
        }
        return 0;
    }

    // Retail FUN_065b5490.
    int RegExec(RegexpProgram* program, const char* string)
    {
        if (program == nullptr || string == nullptr)
            return 0;
        if ((unsigned char)(program->Program[0]) != REG_MAGIC)
            return 0;

        if (program->RegMust != nullptr)
        {
            const char* scan = std::strchr(string, program->RegMust[0]);
            while (scan != nullptr)
            {
                if (std::strncmp(scan, program->RegMust, program->RegMLen) == 0)
                    break;
                ++scan;
                scan = std::strchr(scan, program->RegMust[0]);
            }
            if (scan == nullptr)
                return 0;
        }

        g_RegBol = string;
        if (program->RegAnch != 0)
            return RegTry(program, string);

        const char* scan = string;
        if (program->RegStart != '\0')
        {
            scan = std::strchr(scan, program->RegStart);
            while (scan != nullptr)
            {
                if (RegTry(program, scan) != 0)
                    return 1;
                ++scan;
                scan = std::strchr(scan, program->RegStart);
            }
            return 0;
        }
        for (;;)
        {
            if (RegTry(program, scan) != 0)
                return 1;
            if (*scan++ == '\0')
                return 0;
        }
    }

    // Retail g_RegExp object (0x18): +0 vtable 065b71bc, +4 capture buffer (operator new),
    // +8 program (malloc), +0xC last match result, +0x10 subject, +0x14 reference count.
    // Construction FUN_065b5a30 (+4, +8, +0x10 zeroed; +0xC is left as allocated, as retail).
    class CRegExp final : public IRegExp
    {
    public:
        CRegExp() : m_CaptureBuffer(nullptr), m_Program(nullptr), m_Subject(nullptr), m_RefCount(1) {}

        // Retail FUN_065b5a50.
        ~CRegExp()
        {
            if (m_Program != nullptr)
                free(m_Program);
            FreeBuffer();
        }

        CRegExp(const CRegExp&) = delete;
        CRegExp& operator=(const CRegExp&) = delete;

        // Retail LAB_065b5d60: QI table 065b71dc {"1.11_IRegExp", "1.11_IDAComponent"}, both
        // at offset 0; *Out is written only on a miss.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(Iids::g_RegExp, iid) == 0 || std::strcmp(Iids::g_DAComponent, iid) == 0)
            {
                IDAComponent* face = static_cast<IRegExp*>(this);
                face->AddRef();
                *out = face;
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail LAB_065b5e10.
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

        // Retail FUN_065b5e20.
        unsigned long DACOM_API Release() override
        {
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            delete this;
            return 0;
        }

        // Retail FUN_065b5ac0.
        bool DACOM_API CompilePattern(const char* pattern) override
        {
            if (m_Program != nullptr)
            {
                free(m_Program);
                m_Program = nullptr;
            }
            m_Program = RegComp(pattern);
            return m_Program != nullptr;
        }

        // Retail LAB_065b5b00.
        int DACOM_API Search(const char* subjectIn) override
        {
            m_Subject = subjectIn;
            m_MatchResult = 0;
            if (m_Program != nullptr)
                m_MatchResult = RegExec(m_Program, subjectIn);
            return m_MatchResult;
        }

        // Retail LAB_065b5b30.
        char* DACOM_API CopyCapture(int index, char* buffer, int size, int skip, int nullOnFail) override
        {
            if (m_Program != nullptr && m_MatchResult != 0 && m_Program->StartP[index] != nullptr &&
                m_Program->EndP[index] != nullptr)
            {
                int length = (int)(m_Program->EndP[index] - m_Program->StartP[index]) - skip;
                char* destination = buffer;
                if (destination != nullptr)
                {
                    if (length > size)
                        length = size;
                }
                else
                {
                    AllocateBuffer((unsigned int)(length + 1));
                    destination = m_CaptureBuffer;
                }
                std::memcpy(destination, m_Program->StartP[index] + skip, (size_t)length);
                destination[length] = '\0';
                return destination;
            }

            char* destination = buffer;
            if (destination == nullptr)
            {
                AllocateBuffer(1);
                destination = m_CaptureBuffer;
            }
            destination[0] = '\0';
            return nullOnFail != 0 ? nullptr : destination;
        }

        // Retail LAB_065b5be0.
        int DACOM_API GetCaptureOffsetFromMatch(int index) override
        {
            if (m_Program == nullptr || m_MatchResult == 0 || m_Program->StartP[index] == nullptr)
                return -1;
            return (int)(m_Program->StartP[index] - m_Program->StartP[0]);
        }

        // Retail LAB_065b5c10.
        int DACOM_API GetCaptureOffsetFromSubject(int index) override
        {
            if (m_Program == nullptr || m_MatchResult == 0 || m_Program->StartP[index] == nullptr)
                return -1;
            return (int)(m_Program->StartP[index] - m_Subject);
        }

    private:
        // Retail FUN_065b5a80.
        void AllocateBuffer(unsigned int bytes)
        {
            FreeBuffer();
            m_CaptureBuffer = new char[bytes];
        }

        // Retail FUN_065b5aa0.
        void FreeBuffer()
        {
            if (m_CaptureBuffer != nullptr)
            {
                delete[] m_CaptureBuffer;
                m_CaptureBuffer = nullptr;
            }
        }

        char* m_CaptureBuffer;     // +0x04
        RegexpProgram* m_Program; // +0x08
        int m_MatchResult;         // +0x0C, not initialised by retail
        const char* m_Subject;     // +0x10
        unsigned long m_RefCount;  // +0x14
    };

    // "g_RegExp" factory, vtable 065b71ac: 0xC bytes {vtable, RefCount, Name}; QI / AddRef /
    // Release are the code the parser factories use (065b4700 / 4740 / 5c90).
    class CRegExpFactory final : public IComponentFactory
    {
    public:
        explicit CRegExpFactory(const char* nameIn) : m_RefCount(1), m_Name(nameIn) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            *out = nullptr;
            if (std::strcmp(iid, Iids::g_ComponentFactory) != 0)
                return GR_INTERFACE_UNSUPPORTED;
            *out = static_cast<IComponentFactory*>(this);
            AddRef();
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

        unsigned long DACOM_API Release() override
        {
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            delete this;
            return 0;
        }

        // Retail LAB_065b5cc0: plain 8-byte ComponentDesc whose name matches (strcmp).
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != sizeof(ComponentDesc) || std::strcmp(desc->InterfaceName, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CRegExp* object = new (std::nothrow) CRegExp();
            if (object == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            *instance = static_cast<IRegExp*>(object);
            return GR_OK;
        }

    private:
        unsigned long m_RefCount;
        const char* m_Name;
    };
} // namespace

// Retail FUN_065b5c40, called from DllMain.
void RegisterRegExpComponent()
{
    CRegExpFactory* factory = new (std::nothrow) CRegExpFactory("RegExp");
    if (factory == nullptr)
        return;
    DACOM_Acquire()->RegisterComponent(factory, "RegExp",
                                       reinterpret_cast<void*>((uintptr_t)0x40000000));
    factory->Release();
}

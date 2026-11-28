// The RegExp component: Henry Spencer's regexp (compile and execute) behind the IRegExp interface,
// with its component factory.
//
// RegisterRegExpComponent registers the factory with the component manager; DllMain calls it.
//
// Retail: dacom.dll, the RegExp component.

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
    // RegExp component: Henry Spencer's regexp (regcomp / regexec) behind IRegExp

    // Node opcodes (OP(p) = p[0]; NEXT offset in p[1..2], big-endian; operand from p+3).
    enum ERegexOpcode : char
    {
        RegOpEnd = 0,
        RegOpBol = 1,
        RegOpEol = 2,
        RegOpAny = 3,
        RegOpAnyOf = 4,
        RegOpAnyBut = 5,
        RegOpBranch = 6,
        RegOpBack = 7,
        RegOpExactly = 8,
        RegOpNothing = 9,
        RegOpStar = 10,
        RegOpPlus = 11,
        RegOpWordStart = 12, // "\<"
        RegOpWordEnd = 13,   // "\>"
        RegOpOpen = 20,
        RegOpClose = 30,
    };

    const int RegSubExpressions = 10;
    const unsigned char RegMagic = 0x9c;

    // Parse flags.
    enum ERegexParseFlag : int
    {
        RegWorst = 0,
        RegHasWidth = 1,
        RegSimple = 2,
        RegSpStart = 4,
    };

    // Retail compiled program, malloc'd as 0x60 + code size: startp +0, endp +0x28,
    // regstart +0x50, reganch +0x51, regmust +0x54, regmlen +0x58, program +0x5c.
    struct FRegexpProgram
    {
        const char* StartP[RegSubExpressions];
        const char* EndP[RegSubExpressions];
        char RegStart;
        char RegAnch;
        char* RegMust;
        int RegMLen;
        char Program[1];
    };

    // Compiler / matcher globals (not reentrant, as retail).
    const char* GRegParse = nullptr; // DAT_065b8b80; borrowed pattern cursor
    int GRegNpar = 0;             // DAT_065b8b78
    char GRegDummy = 0;           // DAT_065b8b84
    char* GRegCode = nullptr;     // DAT_065b8b88
    long GRegSize = 0;            // DAT_065b8b8c
    const char* GRegInput = nullptr; // DAT_065b8b7c; borrowed subject cursor
    const char* GRegBol = nullptr;   // DAT_065b8b98; subject start
    const char** GRegStartP = nullptr; // DAT_065b8b90; writable capture pointers
    const char** GRegEndP = nullptr;   // DAT_065b8b94; writable capture pointers

    char* RegBranch(int* FlagP);
    char* RegPiece(int* FlagP);
    char* RegAtom(int* FlagP);

    char* RegOperand(char* Node) { return Node + 3; }

    // Retail FUN_065b5a00.
    char* RegNext(char* Node)
    {
        if (Node == &GRegDummy)
            return nullptr;
        const int Offset = (((unsigned char)(Node[1])) << 8) + (unsigned char)(Node[2]);
        if (Offset == 0)
            return nullptr;
        if (Node[0] == RegOpBack)
            return Node - Offset;
        return Node + Offset;
    }

    // Retail FUN_065b5340: emits a node (or only counts it in the sizing pass).
    char* RegNode(char Op)
    {
        char* Ret = GRegCode;
        if (Ret == &GRegDummy)
        {
            GRegSize += 3;
            return Ret;
        }
        char* Ptr = Ret;
        *Ptr++ = Op;
        *Ptr++ = '\0';
        *Ptr++ = '\0';
        GRegCode = Ptr;
        return Ret;
    }

    // Retail FUN_065b5380.
    void RegC(char Byte)
    {
        if (GRegCode != &GRegDummy)
            *GRegCode++ = Byte;
        else
            ++GRegSize;
    }

    // Retail FUN_065b53b0: inserts a node in front of Operand, moving the code up 3 bytes.
    void RegInsert(char Op, char* Operand)
    {
        if (GRegCode == &GRegDummy)
        {
            GRegSize += 3;
            return;
        }
        char* Source = GRegCode;
        GRegCode += 3;
        char* Destination = GRegCode;
        while (Source > Operand)
            *--Destination = *--Source;
        char* Place = Operand;
        *Place++ = Op;
        *Place++ = '\0';
        *Place++ = '\0';
    }

    // Retail FUN_065b5400: points the last node of a chain at Value.
    void RegTail(char* Node, char* Value)
    {
        if (Node == &GRegDummy)
            return;
        char* Scan = Node;
        for (;;)
        {
            char* Temp = RegNext(Scan);
            if (Temp == nullptr)
                break;
            Scan = Temp;
        }
        int Offset = 0;
        if (Scan[0] == RegOpBack)
            Offset = (int)(Scan - Value);
        else
            Offset = (int)(Value - Scan);
        Scan[1] = (char)((Offset >> 8) & 0xff);
        Scan[2] = (char)(Offset & 0xff);
    }

    // Retail FUN_065b5460: RegTail on the operand of a BRANCH.
    void RegOpTail(char* Node, char* Value)
    {
        if (Node == nullptr || Node == &GRegDummy || Node[0] != RegOpBranch)
            return;
        RegTail(RegOperand(Node), Value);
    }

    // Retail FUN_065b4b60: alternation, optionally parenthesised. Alternatives are separated
    // by '|' or a newline.
    char* Reg(int bParen, int* FlagP)
    {
        int ParenNumber = 0;
        char* Ret = nullptr;
        int Flags = 0;

        *FlagP = RegHasWidth;
        if (bParen != 0)
        {
            if (GRegNpar >= RegSubExpressions)
                return nullptr;
            ParenNumber = GRegNpar;
            ++GRegNpar;
            Ret = RegNode((char)(RegOpOpen + ParenNumber));
        }

        char* Branch = RegBranch(&Flags);
        if (Branch == nullptr)
            return nullptr;
        if (Ret != nullptr)
            RegTail(Ret, Branch);
        else
            Ret = Branch;
        for (;;)
        {
            if ((Flags & RegHasWidth) == 0)
                *FlagP &= ~RegHasWidth;
            *FlagP |= Flags & RegSpStart;
            if (*GRegParse != '|' && *GRegParse != '\n')
                break;
            ++GRegParse;
            Branch = RegBranch(&Flags);
            if (Branch == nullptr)
                return nullptr;
            RegTail(Ret, Branch);
        }

        char* Ender = RegNode(bParen != 0 ? (char)(RegOpClose + ParenNumber) : RegOpEnd);
        RegTail(Ret, Ender);
        for (char* Scan = Ret; Scan != nullptr; Scan = RegNext(Scan))
            RegOpTail(Scan, Ender);

        if (bParen != 0)
        {
            if (*GRegParse++ != ')')
                return nullptr;
        }
        else if (*GRegParse != '\0')
        {
            return nullptr;
        }
        return Ret;
    }

    // Retail FUN_065b4c80: one alternative - a run of pieces.
    char* RegBranch(int* FlagP)
    {
        *FlagP = RegWorst;
        char* Ret = RegNode(RegOpBranch);
        char* Chain = nullptr;
        while (*GRegParse != '\0' && *GRegParse != ')' && *GRegParse != '\n' && *GRegParse != '|')
        {
            int Flags = 0;
            char* Latest = RegPiece(&Flags);
            if (Latest == nullptr)
                return nullptr;
            *FlagP |= Flags & RegHasWidth;
            if (Chain == nullptr)
                *FlagP |= Flags & RegSpStart;
            else
                RegTail(Chain, Latest);
            Chain = Latest;
        }
        if (Chain == nullptr)
            RegNode(RegOpNothing);
        return Ret;
    }

    bool RegIsMultiplier(char Ch) { return Ch == '*' || Ch == '+' || Ch == '?'; }

    // Retail FUN_065b4d20: an atom with an optional '*', '+' or '?'.
    char* RegPiece(int* FlagP)
    {
        int Flags = 0;
        char* Ret = RegAtom(&Flags);
        if (Ret == nullptr)
            return nullptr;

        const char Op = *GRegParse;
        if (!RegIsMultiplier(Op))
        {
            *FlagP = Flags;
            return Ret;
        }
        if ((Flags & RegHasWidth) == 0 && Op != '?')
            return nullptr;
        *FlagP = Op != '+' ? (RegWorst | RegSpStart) : (RegWorst | RegHasWidth);

        if (Op == '*' && (Flags & RegSimple) != 0)
        {
            RegInsert(RegOpStar, Ret);
        }
        else if (Op == '*')
        {
            // x* as (x&|), where & means "self".
            RegInsert(RegOpBranch, Ret);
            RegOpTail(Ret, RegNode(RegOpBack));
            RegOpTail(Ret, Ret);
            RegTail(Ret, RegNode(RegOpBranch));
            RegTail(Ret, RegNode(RegOpNothing));
        }
        else if (Op == '+' && (Flags & RegSimple) != 0)
        {
            RegInsert(RegOpPlus, Ret);
        }
        else if (Op == '+')
        {
            // x+ as x(&|).
            char* Next = RegNode(RegOpBranch);
            RegTail(Ret, Next);
            RegTail(RegNode(RegOpBack), Ret);
            RegTail(Next, RegNode(RegOpBranch));
            RegTail(Ret, RegNode(RegOpNothing));
        }
        else if (Op == '?')
        {
            // x? as (x|).
            RegInsert(RegOpBranch, Ret);
            RegTail(Ret, RegNode(RegOpBranch));
            char* Next = RegNode(RegOpNothing);
            RegTail(Ret, Next);
            RegOpTail(Ret, Next);
        }
        ++GRegParse;
        if (RegIsMultiplier(*GRegParse))
            return nullptr;
        return Ret;
    }

    // Retail FUN_065b4e90: the lowest level. Besides Spencer's original this build knows "\<"
    // and "\>" (word start / end), backslash escapes inside literal runs, and the class
    // escapes \- \\ \d \n \r \s \t (any other class escape is dropped).
    char* RegAtom(int* FlagP)
    {
        char* Ret = nullptr;
        *FlagP = RegWorst;

        const char First = *GRegParse++;
        bool bLiteral = false;
        switch (First)
        {
        case '^':
            return RegNode(RegOpBol);
        case '$':
            return RegNode(RegOpEol);
        case '.':
            Ret = RegNode(RegOpAny);
            *FlagP |= RegHasWidth | RegSimple;
            return Ret;
        case '[':
        {
            if (*GRegParse == '^')
            {
                Ret = RegNode(RegOpAnyBut);
                ++GRegParse;
            }
            else
            {
                Ret = RegNode(RegOpAnyOf);
            }
            if (*GRegParse == ']' || *GRegParse == '-')
                RegC(*GRegParse++);
            while (*GRegParse != '\0' && *GRegParse != ']')
            {
                const char Ch = *GRegParse++;
                if (Ch == '-')
                {
                    if (*GRegParse == ']' || *GRegParse == '\0')
                    {
                        RegC('-');
                    }
                    else
                    {
                        int Class = (unsigned char)(GRegParse[-2]) + 1;
                        const int ClassEnd = (unsigned char)(*GRegParse);
                        if (Class > ClassEnd + 1)
                            return nullptr;
                        for (; Class <= ClassEnd; ++Class)
                            RegC((char)Class);
                        ++GRegParse;
                    }
                }
                else if (Ch == '\\')
                {
                    const char Escaped = *GRegParse++;
                    switch (Escaped)
                    {
                    case '-':
                        RegC('-');
                        break;
                    case '\\':
                        RegC('\\');
                        break;
                    case 'd':
                        for (int Digit = '0'; Digit <= '9'; ++Digit)
                            RegC((char)Digit);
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
                    RegC(Ch);
                }
            }
            RegC('\0');
            if (*GRegParse != ']')
                return nullptr;
            ++GRegParse;
            *FlagP |= RegHasWidth | RegSimple;
            return Ret;
        }
        case '(':
        {
            int Flags = 0;
            Ret = Reg(1, &Flags);
            if (Ret == nullptr)
                return nullptr;
            *FlagP |= Flags & (RegHasWidth | RegSpStart);
            return Ret;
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
            const char Escaped = *GRegParse++;
            if (Escaped == '\0')
                return nullptr;
            if (Escaped == '<')
                return RegNode(RegOpWordStart);
            if (Escaped == '>')
                return RegNode(RegOpWordEnd);
            bLiteral = true; // the escaped char starts a literal run
            break;
        }
        default:
            bLiteral = true;
            break;
        }

        if (!bLiteral)
            return nullptr;

        // Literal run: back up to the first char, then copy chars while the next
        // one is not special. Before a multiplier the last char is given back (unless it is
        // the only one) so the multiplier applies to it alone.
        --GRegParse;
        Ret = RegNode(RegOpExactly);
        const char* LastStart = nullptr;
        for (;;)
        {
            const char Ch = *GRegParse;
            ++GRegParse;
            const char Next = *GRegParse;
            if (Next == '*' || Next == '+' || Next == '?')
            {
                if (LastStart == nullptr)
                    RegC(Ch);
                else
                    GRegParse = LastStart;
                break;
            }
            if (Next == '\0' || Next == '\n' || Next == '$' || Next == '(' || Next == ')' || Next == '.' ||
                Next == '[' || Next == '^' || Next == '|')
            {
                RegC(Ch);
                break;
            }
            if (Next == '\\')
            {
                RegC(Ch);
                const char Escaped = GRegParse[1];
                if (Escaped == '\0' || Escaped == '<' || Escaped == '>')
                    break;
                LastStart = GRegParse;
                ++GRegParse;
                continue;
            }
            RegC(Ch);
            LastStart = GRegParse;
        }
        RegC('\0');
        *FlagP |= RegHasWidth;
        if (LastStart == nullptr)
            *FlagP |= RegSimple;
        return Ret;
    }

    // Retail FUN_065b4a10: two passes (size, then emit). Unlike Spencer's original there is
    // no regerror; every failure just returns null (the second-pass failure leaks the block,
    // as retail).
    FRegexpProgram* RegComp(const char* Expression)
    {
        if (Expression == nullptr)
            return nullptr;

        int Flags = 0;
        GRegParse = Expression;
        GRegNpar = 1;
        GRegSize = 0;
        GRegCode = &GRegDummy;
        RegC((char)RegMagic);
        if (Reg(0, &Flags) == nullptr)
            return nullptr;
        if (GRegSize >= 0x7fff)
            return nullptr;

        FRegexpProgram* Program = static_cast<FRegexpProgram*>(malloc(sizeof(FRegexpProgram) + GRegSize));
        if (Program == nullptr)
            return nullptr;

        GRegParse = Expression;
        GRegNpar = 1;
        GRegCode = Program->Program;
        RegC((char)RegMagic);
        if (Reg(0, &Flags) == nullptr)
            return nullptr;

        Program->RegStart = '\0';
        Program->RegAnch = 0;
        Program->RegMust = nullptr;
        Program->RegMLen = 0;
        char* Scan = Program->Program + 1;
        if (RegNext(Scan)[0] == RegOpEnd)
        {
            Scan = RegOperand(Scan);
            if (Scan[0] == RegOpExactly)
                Program->RegStart = *RegOperand(Scan);
            else if (Scan[0] == RegOpBol)
                ++Program->RegAnch;

            if ((Flags & RegSpStart) != 0)
            {
                char* Longest = nullptr;
                int Length = 0;
                for (; Scan != nullptr; Scan = RegNext(Scan))
                {
                    if (Scan[0] == RegOpExactly && (int)(std::strlen(RegOperand(Scan))) >= Length)
                    {
                        Longest = RegOperand(Scan);
                        Length = (int)(std::strlen(RegOperand(Scan)));
                    }
                }
                Program->RegMust = Longest;
                Program->RegMLen = Length;
            }
        }
        return Program;
    }

    int RegMatch(char* Program);

    // Retail FUN_065b5910: how many times the simple node
    // at Node matches from GRegInput; GRegInput is left after the run.
    int RegRepeat(char* Node)
    {
        int Count = 0;
        const char* Scan = GRegInput;
        char* Operand = RegOperand(Node);
        switch (Node[0])
        {
        case RegOpAny:
            Count = (int)(std::strlen(Scan));
            Scan += Count;
            break;
        case RegOpExactly:
            while (*Operand == *Scan)
            {
                ++Count;
                ++Scan;
            }
            break;
        case RegOpAnyOf:
            while (*Scan != '\0' && std::strchr(Operand, *Scan) != nullptr)
            {
                ++Count;
                ++Scan;
            }
            break;
        case RegOpAnyBut:
            while (*Scan != '\0' && std::strchr(Operand, *Scan) == nullptr)
            {
                ++Count;
                ++Scan;
            }
            break;
        default:
            Count = 0;
            break;
        }
        GRegInput = Scan;
        return Count;
    }

    // Retail calls isalnum with the sign-extended char (MOVSX); the port passes the byte value
    // so the modern CRT's range assertion cannot fire. Same result for ASCII.
    bool RegIsWordChar(char Ch) { return isalnum((unsigned char)Ch) != 0 || Ch == '_'; }

    // Retail FUN_065b55f0: the matcher proper.
    int RegMatch(char* Program)
    {
        char* Scan = Program;
        while (Scan != nullptr)
        {
            char* Next = RegNext(Scan);
            const int Op = (int)(Scan[0]);
            if (Op == RegOpBol)
            {
                if (GRegInput != GRegBol)
                    return 0;
            }
            else if (Op == RegOpEol)
            {
                if (*GRegInput != '\0')
                    return 0;
            }
            else if (Op == RegOpWordStart)
            {
                if (!RegIsWordChar(*GRegInput))
                    return 0;
                if (GRegInput > GRegBol && RegIsWordChar(GRegInput[-1]))
                    return 0;
            }
            else if (Op == RegOpWordEnd)
            {
                if (RegIsWordChar(*GRegInput))
                    return 0;
            }
            else if (Op == RegOpAny)
            {
                if (*GRegInput == '\0')
                    return 0;
                ++GRegInput;
            }
            else if (Op == RegOpExactly)
            {
                char* Operand = RegOperand(Scan);
                if (*Operand != *GRegInput)
                    return 0;
                const int Length = (int)(std::strlen(Operand));
                if (Length > 1 && std::strncmp(Operand, GRegInput, Length) != 0)
                    return 0;
                GRegInput += Length;
            }
            else if (Op == RegOpAnyOf)
            {
                if (*GRegInput == '\0' || std::strchr(RegOperand(Scan), *GRegInput) == nullptr)
                    return 0;
                ++GRegInput;
            }
            else if (Op == RegOpAnyBut)
            {
                if (*GRegInput == '\0' || std::strchr(RegOperand(Scan), *GRegInput) != nullptr)
                    return 0;
                ++GRegInput;
            }
            else if (Op == RegOpNothing || Op == RegOpBack)
            {
            }
            else if (Op > RegOpOpen && Op < RegOpOpen + RegSubExpressions)
            {
                const int Number = Op - RegOpOpen;
                const char* Save = GRegInput;
                if (RegMatch(Next) == 0)
                    return 0;
                if (GRegStartP[Number] == nullptr)
                    GRegStartP[Number] = Save;
                return 1;
            }
            else if (Op > RegOpClose && Op < RegOpClose + RegSubExpressions)
            {
                const int Number = Op - RegOpClose;
                const char* Save = GRegInput;
                if (RegMatch(Next) == 0)
                    return 0;
                if (GRegEndP[Number] == nullptr)
                    GRegEndP[Number] = Save;
                return 1;
            }
            else if (Op == RegOpBranch)
            {
                if (Next[0] != RegOpBranch)
                {
                    Next = RegOperand(Scan); // no choice, avoid recursion
                }
                else
                {
                    do
                    {
                        const char* Save = GRegInput;
                        if (RegMatch(RegOperand(Scan)) != 0)
                            return 1;
                        GRegInput = Save;
                        Scan = RegNext(Scan);
                    } while (Scan != nullptr && Scan[0] == RegOpBranch);
                    return 0;
                }
            }
            else if (Op == RegOpStar || Op == RegOpPlus)
            {
                char NextCh = '\0';
                if (Next[0] == RegOpExactly)
                    NextCh = *RegOperand(Next);
                const int Minimum = Op == RegOpStar ? 0 : 1;
                const char* Save = GRegInput;
                int Number = RegRepeat(RegOperand(Scan));
                while (Number >= Minimum)
                {
                    if (NextCh == '\0' || *GRegInput == NextCh)
                    {
                        if (RegMatch(Next) != 0)
                            return 1;
                    }
                    --Number;
                    GRegInput = Save + Number;
                }
                return 0;
            }
            else if (Op == RegOpEnd)
            {
                return 1;
            }
            else
            {
                return 0; // OPEN+0, CLOSE+0 and unknown opcodes
            }
            Scan = Next;
        }
        return 0;
    }

    // Retail FUN_065b5580: one attempt at Start.
    int RegTry(FRegexpProgram* Program, const char* Start)
    {
        GRegInput = Start;
        GRegStartP = Program->StartP;
        GRegEndP = Program->EndP;
        for (int Index = 0; Index < RegSubExpressions; ++Index)
        {
            Program->StartP[Index] = nullptr;
            Program->EndP[Index] = nullptr;
        }
        if (RegMatch(Program->Program + 1) != 0)
        {
            Program->StartP[0] = Start;
            Program->EndP[0] = GRegInput;
            return 1;
        }
        return 0;
    }

    // Retail FUN_065b5490.
    int RegExec(FRegexpProgram* Program, const char* String)
    {
        if (Program == nullptr || String == nullptr)
            return 0;
        if ((unsigned char)(Program->Program[0]) != RegMagic)
            return 0;

        if (Program->RegMust != nullptr)
        {
            const char* Scan = std::strchr(String, Program->RegMust[0]);
            while (Scan != nullptr)
            {
                if (std::strncmp(Scan, Program->RegMust, Program->RegMLen) == 0)
                    break;
                ++Scan;
                Scan = std::strchr(Scan, Program->RegMust[0]);
            }
            if (Scan == nullptr)
                return 0;
        }

        GRegBol = String;
        if (Program->RegAnch != 0)
            return RegTry(Program, String);

        const char* Scan = String;
        if (Program->RegStart != '\0')
        {
            Scan = std::strchr(Scan, Program->RegStart);
            while (Scan != nullptr)
            {
                if (RegTry(Program, Scan) != 0)
                    return 1;
                ++Scan;
                Scan = std::strchr(Scan, Program->RegStart);
            }
            return 0;
        }
        for (;;)
        {
            if (RegTry(Program, Scan) != 0)
                return 1;
            if (*Scan++ == '\0')
                return 0;
        }
    }

    // Retail RegExp object (0x18): +0 vtable 065b71bc, +4 capture buffer (operator new),
    // +8 program (malloc), +0xC last match result, +0x10 subject, +0x14 reference count.
    // Construction FUN_065b5a30 (+4, +8, +0x10 zeroed; +0xC is left as allocated, as retail).
    class FRegExp final : public IRegExp
    {
    public:
        FRegExp() : CaptureBuffer(nullptr), Program(nullptr), Subject(nullptr), RefCount(1) {}

        // Retail FUN_065b5a50.
        ~FRegExp()
        {
            if (Program != nullptr)
                free(Program);
            FreeBuffer();
        }

        FRegExp(const FRegExp&) = delete;
        FRegExp& operator=(const FRegExp&) = delete;

        // Retail LAB_065b5d60: QI table 065b71dc {"1.11_IRegExp", "1.11_IDAComponent"}, both
        // at offset 0; *Out is written only on a miss.
        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
        {
            if (std::strcmp(Iids::RegExp, Iid) == 0 || std::strcmp(Iids::DAComponent, Iid) == 0)
            {
                IDAComponent* Face = static_cast<IRegExp*>(this);
                Face->AddRef();
                *Out = Face;
                return GR_OK;
            }
            *Out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail LAB_065b5e10.
        unsigned long DACOM_API AddRef() override { return ++RefCount; }

        // Retail FUN_065b5e20.
        unsigned long DACOM_API Release() override
        {
            if (RefCount > 0)
                --RefCount;
            if (RefCount != 0)
                return RefCount;
            RefCount = 1;
            delete this;
            return 0;
        }

        // Retail FUN_065b5ac0.
        bool DACOM_API CompilePattern(const char* Pattern) override
        {
            if (Program != nullptr)
            {
                free(Program);
                Program = nullptr;
            }
            Program = RegComp(Pattern);
            return Program != nullptr;
        }

        // Retail LAB_065b5b00.
        int DACOM_API Search(const char* SubjectIn) override
        {
            Subject = SubjectIn;
            MatchResult = 0;
            if (Program != nullptr)
                MatchResult = RegExec(Program, SubjectIn);
            return MatchResult;
        }

        // Retail LAB_065b5b30.
        char* DACOM_API CopyCapture(int Index, char* Buffer, int Size, int Skip, int bNullOnFail) override
        {
            if (Program != nullptr && MatchResult != 0 && Program->StartP[Index] != nullptr &&
                Program->EndP[Index] != nullptr)
            {
                int Length = (int)(Program->EndP[Index] - Program->StartP[Index]) - Skip;
                char* Destination = Buffer;
                if (Destination != nullptr)
                {
                    if (Length > Size)
                        Length = Size;
                }
                else
                {
                    AllocateBuffer((unsigned int)(Length + 1));
                    Destination = CaptureBuffer;
                }
                std::memcpy(Destination, Program->StartP[Index] + Skip, (size_t)Length);
                Destination[Length] = '\0';
                return Destination;
            }

            char* Destination = Buffer;
            if (Destination == nullptr)
            {
                AllocateBuffer(1);
                Destination = CaptureBuffer;
            }
            Destination[0] = '\0';
            return bNullOnFail != 0 ? nullptr : Destination;
        }

        // Retail LAB_065b5be0.
        int DACOM_API GetCaptureOffsetFromMatch(int Index) override
        {
            if (Program == nullptr || MatchResult == 0 || Program->StartP[Index] == nullptr)
                return -1;
            return (int)(Program->StartP[Index] - Program->StartP[0]);
        }

        // Retail LAB_065b5c10.
        int DACOM_API GetCaptureOffsetFromSubject(int Index) override
        {
            if (Program == nullptr || MatchResult == 0 || Program->StartP[Index] == nullptr)
                return -1;
            return (int)(Program->StartP[Index] - Subject);
        }

    private:
        // Retail FUN_065b5a80.
        void AllocateBuffer(unsigned int Bytes)
        {
            FreeBuffer();
            CaptureBuffer = new char[Bytes];
        }

        // Retail FUN_065b5aa0.
        void FreeBuffer()
        {
            if (CaptureBuffer != nullptr)
            {
                delete[] CaptureBuffer;
                CaptureBuffer = nullptr;
            }
        }

        char* CaptureBuffer;     // +0x04
        FRegexpProgram* Program; // +0x08
        int MatchResult;         // +0x0C, not initialised by retail
        const char* Subject;     // +0x10
        unsigned long RefCount;  // +0x14
    };

    // "RegExp" factory, vtable 065b71ac: 0xC bytes {vtable, RefCount, Name}; QI / AddRef /
    // Release are the code the parser factories use (065b4700 / 4740 / 5c90).
    class FRegExpFactory final : public IComponentFactory
    {
    public:
        explicit FRegExpFactory(const char* NameIn) : RefCount(1), Name(NameIn) {}

        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
        {
            *Out = nullptr;
            if (std::strcmp(Iid, Iids::ComponentFactory) != 0)
                return GR_INTERFACE_UNSUPPORTED;
            *Out = static_cast<IComponentFactory*>(this);
            AddRef();
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override { return ++RefCount; }

        unsigned long DACOM_API Release() override
        {
            if (RefCount > 0)
                --RefCount;
            if (RefCount != 0)
                return RefCount;
            RefCount = 1;
            delete this;
            return 0;
        }

        // Retail LAB_065b5cc0: plain 8-byte AGGDESC whose name matches (strcmp).
        GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Instance) override
        {
            if (Desc->size != sizeof(AGGDESC) || std::strcmp(Desc->interface_name, Name) != 0)
            {
                *Instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            FRegExp* Object = new (std::nothrow) FRegExp();
            if (Object == nullptr)
            {
                *Instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            *Instance = static_cast<IRegExp*>(Object);
            return GR_OK;
        }

    private:
        unsigned long RefCount;
        const char* Name;
    };
}

// Retail FUN_065b5c40, called from DllMain.
void RegisterRegExpComponent()
{
    FRegExpFactory* Factory = new (std::nothrow) FRegExpFactory("RegExp");
    if (Factory == nullptr)
        return;
    DACOM_Acquire()->RegisterComponent(Factory, "RegExp",
                                       reinterpret_cast<void*>((uintptr_t)0x40000000u));
    Factory->Release();
}

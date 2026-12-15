/*
 * Process a parse tree to generate a listing.
*/
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdbool.h>
#include <stdarg.h>

#include "am1.h"
#include "y.tab.h"
#include "type340chars.h"
#include "flexoConversion.h"

static bool doOutput;

static void startLine(bool noValue, FILE *outP, PNodeP nodeP);
static void listStatements(FILE *, PNodeP, PNodeP);
static void listOperand(FILE *, PNodeP);
static void listAscii(FILE *outfP, PNodeP nodeP, char *strP);
static void listText(FILE *outfP, PNodeP nodeP, FlexText text);
static bool listVar(FILE *outfP, PNodeP nodeP);
static void listVars(FILE *outfP, PNodeP nodeP);
static void listConstants(FILE *outfP, PNodeP nodeP, SymNodeP symP);
static void flxToA(FlexText flexText, char *rsltP);
static void formatCcomment(FILE *outfP, PNodeP nodeP);
static void output(FILE *fP, bool emit, char *fmtP,  ...);
static void listTracks(FILE *outfP, uint32_t tracks);
static void listOverlayHead(FILE *outfP, PNodeP nodeP);
static void listOverlayEnd(FILE *outfP, PNodeP nodeP);
static void listOvCall(FILE *outfP, PNodeP nodeP);
static void listOvTable(FILE *outfP, PNodeP nodeP);

extern bool sawBank;
extern bool dropIncludeText;
extern bool ignoreAsserts;
extern int lineno;
extern BankContextP banksP;

extern int evalExpr(PNodeP);
extern char *assertText(PNodeP assertP);
extern Word ovStamp;
extern Word *ovTableWordsP;
extern void ovlPrintLayout(FILE *outfP, const char *prefixP);
extern void ovlTableWordName(int index, char *bufP, size_t size);
extern void verror(char *msgP, ...);
extern void mapFile(const char *nameP);
extern void mapStatement(PNodeP stmtP);
extern void mapPool(bool on);
extern void mapWord(PNodeP nodeP);

// Walk a tree and list a listing
int
listCodegen(FILE *outfP, PNodeP rootP)
{
    doOutput = true;
    // The root is a HEADER.
    // The root lhs is the program body, the rhs the START or STOP at the end of the program.
    output(outfP, doOutput,"%s\n", rootP->value.strP);
    listStatements(outfP, rootP->leftP, NILP);

    // Do any trailing constants and vars
    for(BankContextP bankP = banksP; bankP; bankP = bankP->nextP)
    {
    PNode node;

        if( bankP->constSymP )
        {
            node.pc = bankP->constPC;   // need a node for the pc
            node.bank = bankP->bank;
            node.lineNo = lineno;
            output(outfP, doOutput, "// Constants for bank %d\n", bankP->bank);
            mapPool(true);
            listConstants(outfP, &node, bankP->constSymP);
            mapPool(false);
        }

        if( bankP->varNodesP )
        {
            node.pc = bankP->varPC;     // need a node for the pc
            node.bank = bankP->bank;
            node.lineNo = lineno;
            node.value.ptr = bankP->varNodesP;
            output(outfP, doOutput, "// Variables for bank %d\n", bankP->bank);
            mapPool(true);
            listVars(outfP, &node);
            mapPool(false);
        }
    }

    if( rootP->rightP->type == START )
    {
        output(outfP, doOutput,"start %o\n", rootP->rightP->value.ival);
    }
    else
    {
        output(outfP, doOutput,"stop\n");
    }
    return(1);
}

// List the statements from nodeP along the statement list, stopping before stopP,
// or at the end when stopP is NILP; stopP lets a run relayout moved be listed
// where the source wrote it.
static void
listStatements(FILE *outfP, PNodeP nodeP, PNodeP stopP)
{
int i, j;
PNodeP node2P;
WindowP winP;
char *cP;
char *textP;                // an assert's text
bool skipTerm = false;      // set by an optimizer directive: drop its line's terminator
PNodeP prevP = NILP;        // the node before this one, for EMPTYLINE

    while( nodeP && (nodeP != stopP) )
    {
        mapStatement(nodeP);

        switch( nodeP->type )
        {
        case RELAYOUT:
            // Node'ss relayout leaves.
            // The listing stays in source order
            // A moved run is listed at the marker where it originated with the addresses it
            // now has and skipped.
            // A deleted word has empty address and value columns,
            // on a label's line the label printed them.
            switch( nodeP->value.ival )
            {
            case RL_DELETED:
                if( !nodeP->value2.ival )
                {
                    output(outfP, doOutput, "%4d:               ", nodeP->lineNo);
                }
                else
                {
                    output(outfP, doOutput, " ");
                }

                listOperand(outfP, nodeP->exprP);
                break;

            case RL_MOVEDFROM:
                node2P = (PNodeP)(nodeP->value2.ptr);
                listStatements(outfP, node2P->leftP, (PNodeP)(node2P->value2.ptr));
                break;

            case RL_BEGIN:
                // Listed at its RL_MOVEDFROM; resume after the run's end.
                nodeP = (PNodeP)(nodeP->value2.ptr);
                break;

            default:
                break;
            }
            break;

        case COMMENT:
            if( nodeP->flags & PN_SOL )
            {
                // The comment was a line by itself
                output(outfP, doOutput, "%4d:               //%s\n", nodeP->lineNo, nodeP->value.strP);
            }
            else
            {
                output(outfP, doOutput, "      //%s\n", nodeP->value.strP);
            }
            break;

        case CSCOMMENT:
            formatCcomment(outfP, nodeP);
            break;

        case FILENAME:
            doOutput = !(nodeP->flags & PN_NOTEXT);
            mapFile(nodeP->value.strP);
            if( !dropIncludeText )
            {
                output(outfP, doOutput, "File %s\n", nodeP->value.strP);
            }
            break;

        case ORIGIN:
            startLine(true, outfP, nodeP);
            output(outfP, doOutput, "%o/", nodeP->value.ival);
            if( nodeP->rightP )
            {
                listOperand(outfP, nodeP->rightP);
            }
            else if( !(nodeP->leftP && (nodeP->leftP->type == SEMI) && !nodeP->leftP->value.ival) )
            {
                // A ';' the source wrote after the slash ends the line itself,
                // as it does after any other statement.
                output(outfP, doOutput,"\n");
            }
            break;

        case EXPR:
            startLine(false, outfP, nodeP);
            listOperand(outfP, nodeP->rightP);
            break;

        case LOCATION:
        case LCLLOCATION:
            startLine((nodeP->rightP)?false:true, outfP, nodeP);
            output(outfP, doOutput, "%s,", nodeP->value.symP->name);
            if( nodeP->rightP )
            {
                output(outfP, doOutput," ");
                // TEXT/ASCII/TYPE340 right children come from labelTrailer
                // matching a text directive on the same line as the label.
                // They cannot be passed to listOperand (which only handles
                // expression nodes and would verror on these types), so
                // dispatch to the appropriate text-listing function instead.
                switch( nodeP->rightP->type )
                {
                case TEXT:
                case TYPE340:
                    listText(outfP, nodeP->rightP, nodeP->rightP->value.flexText);
                    break;

                case ASCII:
                    listAscii(outfP, nodeP->rightP, nodeP->rightP->value.strP);
                    break;

                default:
                    listOperand(outfP, nodeP->rightP);
                    break;
                }
            }
            break;

        case VARS:
            output(outfP, doOutput,"// variables\n");
            mapPool(true);
            listVars(outfP, nodeP);
            mapPool(false);
            break;

        case BANK:
            startLine(true, outfP, nodeP);
            output(outfP, doOutput,"bank %d", nodeP->value.ival );
            break;

        case OPTIMIZE:
        case ENDOPTIMIZE:
            // An optimizer directive prints no listing line, and skipTerm drops
            // its line's terminator, so the listing, line numbers included, is
            // that of the source without it.
            skipTerm = true;
            break;

        case CONSTANTS:
            startLine(true, outfP, nodeP);
            output(outfP, doOutput,"constants\n");
            mapPool(true);
            listConstants(outfP, nodeP, nodeP->value.symP);
            mapPool(false);
            break;

        case TEXT:
            output(outfP, doOutput, "// Text table\n");
            listText(outfP, nodeP, nodeP->value.flexText);
            output(outfP, doOutput, "// End\n");
            break;

        case TYPE340:
            // Can reuse the flex code
            output(outfP, doOutput, "// Type 340 table\n");
            listText(outfP, nodeP, nodeP->value.flexText);
            output(outfP, doOutput, "// End\n");
            break;

        case TABLE:
            output(outfP, doOutput,"// table %o\n", nodeP->value.ival);
            if( nodeP->rightP )     // has initializer
            {
                j = evalExpr(nodeP->rightP);

                for( i = 0; i < nodeP->value.ival; ++i )
                {
                    startLine(false, outfP, nodeP);
                    nodeP->pc++;
                    output(outfP, doOutput, "    %o\n", j);
                }
            }
            else
            {
                startLine(false, outfP, nodeP);
                output(outfP, doOutput, "    . = .+%o\n", nodeP->value.ival);
            }

            output(outfP, doOutput, "// End");
            break;

        case ASCII:
            output(outfP, doOutput, "// Ascii table\n");
            listAscii(outfP, nodeP, nodeP->value.strP);
            output(outfP, doOutput, "// End");
            break;

        case SEMI:
            // The ';' the lexer puts after an origin is not in the source, and
            // the origin has ended its line.
            if( !nodeP->value.ival )
            {
                output(outfP, doOutput, ";\n");
            }
            break;

        case EMPTYLINE:
            // A constant reference left unclosed ("lac [5") is closed by the
            // newline, which the lexer hands back as an empty line, so this node
            // ends its statement's line, a relayout-deleted word's included.
            // maccodegen.c does the same.
            if( prevP && ((prevP->type == EXPR) ||
                          ((prevP->type == RELAYOUT) && (prevP->value.ival == RL_DELETED)) ||
                          (((prevP->type == LOCATION) || (prevP->type == LCLLOCATION) ||
                            (prevP->type == ORIGIN)) && prevP->rightP)) )
            {
                output(outfP, doOutput, "\n");
            }
            break;

        case TERMINATOR:
            // skipTerm is set only by an optimizer directive, whose line must
            // disappear whole.
            if( skipTerm )
            {
                skipTerm = false;
            }
            else
            {
                output(outfP, doOutput, "\n");   // a bare terminator doesn't get a line number if output
            }
            break;

        case VAR:
            startLine(true, outfP, nodeP);
            output(outfP, doOutput, "var ");
            listVar(outfP, nodeP->rightP);
            break;

        case IMPORT:
            startLine(true, outfP, nodeP);
            if( *(nodeP->value.strP) != '<' )
            {
                output(outfP, doOutput, "import \"%s\"", nodeP->value.strP);
            }
            else
            {
                output(outfP, doOutput, "import %s", nodeP->value.strP);
            }
            break;

        case EXPORT:
            startLine(true, outfP, nodeP);
            output(outfP, doOutput, "export ");
            for( node2P = nodeP->rightP; node2P; node2P = node2P->leftP )
            {
                cP = (node2P->type == NAME)?node2P->value.strP:node2P->value.symP->name;
                output(outfP, doOutput, "%s%s", cP, (node2P->leftP)?", ":"");
            }
            break;

        case DRUMRESERVE:
            startLine(true, outfP, nodeP);
            output(outfP, doOutput, "%%%%drumreserve ");
            listTracks(outfP, (uint32_t)nodeP->value.ival);
            break;

        case ASSERT:
            if( ignoreAsserts )
            {
                // Under -A the listing is that of the source without the line,
                // as for an optimizer directive.
                skipTerm = true;
                break;
            }

            startLine(true, outfP, nodeP);
            textP = assertText(nodeP);
            output(outfP, doOutput, "%s", textP);
            free(textP);
            break;

        case WINDOWDECL:
            // Listed at the window's first address, not the root's pc.
            winP = (WindowP)(nodeP->value.ptr);
            output(outfP, doOutput, "%4d: %02o%04o        %%%%window %s, %o, %o%s",
                nodeP->lineNo, winP->bank, winP->first, winP->nameP, winP->first, winP->last,
                (winP->twopass)?", twopass":"");
            break;

        case OVERLAYDECL:
            listOverlayHead(outfP, nodeP);
            break;

        case ENDOVERLAY:
            listOverlayEnd(outfP, nodeP);
            break;

        case OVTABLE:
            listOvTable(outfP, nodeP);
            break;

        case OVCALL:
            listOvCall(outfP, nodeP);
            break;

        default:
            // just ignore
            break;
        }

        // skipTerm lives only through the node after the directive; if that is a
        // SEMI or COMMENT rather than a TERMINATOR, it prints as it always does.
        if( (nodeP->type != OPTIMIZE) && (nodeP->type != ENDOPTIMIZE) &&
            !((nodeP->type == ASSERT) && ignoreAsserts) )
        {
            skipTerm = false;
        }

        prevP = nodeP;
        nodeP = nodeP->leftP;
    }
}

// Format and output an expression
static void
listOperand(FILE *outfP, PNodeP nodeP)
{
char *cP;
SymNodeP symP;
PNodeP node2P;

    if( !nodeP )
    {
        return;
    }

    switch( nodeP->type )
    {
    case BINOP:
        listOperand(outfP, nodeP->leftP);
        switch( nodeP->value.ival )
        {
        case XOR:
            cP = "^";
            break;
        case DIV:
            cP = "/";
            break;
        case MOD:
            cP = "%";
            break;
        case PLUS:
            cP = "+";
            break;
        case MINUS:
            cP = "-";
            break;
        case MUL:
            cP = "*";
            break;
        case AND:
            cP = "&";
            break;
        case OR:
            cP = "|";
            break;
        case LSHIFT:
            cP = "<<";
            break;
        case RSHIFT:
            cP = ">>";
            break;
        case SEPARATOR:
            cP = " ";
            break;
        default:
            verror("unknown binary op %d in listOperand",
                nodeP->value.ival);
            // never returns, just to shut up overly-picky c compilers
            return;
        }

        output(outfP, doOutput,"%s", cP);
        listOperand(outfP, nodeP->rightP);
        break;

    case UNOP:
        switch( nodeP->value.ival )
        {
        case PARENS:
            output(outfP, doOutput,"(");
            listOperand(outfP, nodeP->rightP);
            output(outfP, doOutput,")");
            break;
        case UMINUS:
            output(outfP, doOutput,"-");
            listOperand(outfP, nodeP->rightP);
            break;
        case CMPL:
            output(outfP, doOutput, "~");
            listOperand(outfP, nodeP->rightP);
            break;
        default:
            verror("unknown unary op %d in listOperand", nodeP->value.ival);
        }
        break;

    case CONSTANT:
        // Print the expression this reference has in value2.ptr.
        output(outfP, doOutput,"[");
        listOperand(outfP, (nodeP->value2.ptr)?(PNodeP)(nodeP->value2.ptr)
                                              :(PNodeP)(nodeP->value.symP->ptr));
        output(outfP, doOutput,"]");
        if( nodeP->rightP )
        {
            // can only be a comment
            output(outfP, doOutput,"  // %s", nodeP->rightP->value.strP);
        }

        // No line end here: the statement's own TERMINATOR, SEMI or COMMENT ends
        // the line, and an unclosed reference is ended by the EMPTYLINE after it.
        break;

    case DOT:
        output(outfP, doOutput,".");
        break;

    case LAW:
        output(outfP, doOutput,"law");
        listOperand(outfP, nodeP->rightP);
        break;

    case OPORABLE:
    case OPCODE:
    case OPADDR:
        output(outfP, doOutput,"%s", nodeP->value.symP->name );
        break;

    case BREF:
        output(outfP, doOutput,"%s:%d", nodeP->value.symP->name, nodeP->value2.ival );
        break;

    case LCLADDR:
        symP = nodeP->value.symP;
        output(outfP, doOutput, "%s", symP->name);
        break;

    case ADDR:
        symP = nodeP->value.symP;
        output(outfP, doOutput, "%s", symP->name );
        break;

    case LITCHAR:
        output(outfP, doOutput, "'\\%03o'", nodeP->value.ival);
        break;

    case CHAR:
        output(outfP, doOutput, "char '%c'", nodeP->value.ival);
        break;

    case FLEXO:
        output(outfP, doOutput, "flexo %06o", nodeP->value.ival);
        break;

    case INTEGER:
        output(outfP, doOutput, "%o", nodeP->value.ival & WRDMASK);
        break;

    case IMOD:
        output(outfP, doOutput, "i");
        break;

    case VALUESPEC:
        output(outfP, doOutput, "%s", nodeP->value.symP->name);
        break;

    case FORCELOC:
        output(outfP, doOutput, "%%%%forcelocal");     // prints "%%forcelocal"
        break;

    case LOCAL:
    case ADDLOCAL:
    case PRIVATE:
        if( nodeP->type == LOCAL )
        {
            output(outfP, doOutput, "local");
        }
        else if( nodeP->type == PRIVATE )
        {
            output(outfP, doOutput, "private");
        }
        else
        {
            output(outfP, doOutput, "addlocal");
        }

        if( (node2P = nodeP->rightP) )
        {
            while( node2P )
            {
                if( node2P->type == ADDR )
                {
                    cP = node2P->value.symP->name;      // this was a local override of a global
                }
                else
                {
                    cP = node2P->value.strP;
                }

                output(outfP, doOutput, " %s%s", cP, (node2P->leftP)?",":"");
                node2P = node2P->leftP;
            }
        } 
        break;

    case ENDLOC:
        output(outfP, doOutput, "endloc");
        if( nodeP->value.ival != -1 )
        {
            output(outfP, doOutput, " %d", nodeP->value.ival);
        }
        break;

    default:
        verror("unknown op %d in listOperand", nodeP->type);
    }
}

// Emit packed ascii
static void
listAscii(FILE *outfP, PNodeP nodeP, char *strP)
{
int i;

    output(outfP, doOutput,"// ascii \"%s\"\n", strP);
    for( i = 0; *strP != 0; i ^= 1 )
    {
        if( !i )
        {
            startLine(false, outfP, nodeP);
            nodeP->pc++;    // because we only get the initial node
        }

        output(outfP, doOutput, "%03o", *strP++);

        if( i )
        {
            output(outfP, doOutput, "\n");
        }
    }

    if( i )
    {
        output(outfP, doOutput, "000\n");
    }
    else
    {
        startLine(false, outfP, nodeP);
        output(outfP, doOutput, "000000\n");
    }
}

// Emit packed flexo code
static void
listText(FILE *outfP, PNodeP nodeP, FlexText flexText)
{
int i;
int val;
char *bufP;
char buf[256];

    if( nodeP->type == TEXT )
    {
        flxToA(flexText, buf);
        output(outfP, doOutput,"// text \"%s\"\n", buf);
    }

    bufP = flexText.bufP;

    // Node will only have the pc of the first word, adjust as we go
    for( val = i = 0; i < flexText.nchars; i++ )
    {
        if( i && !(i % 3) )
        {
            startLine(false, outfP, nodeP);
            nodeP->pc++;
            output(outfP, doOutput, " %06o\n", val);
            val = 0;
        }

        val <<= 6;
        val |= *bufP++;
    }

    if( i % 3 )     // had leftovers, finish the word
    {
        while( i++ % 3 )
        {
            val <<= 6;
        }

        startLine(false, outfP, nodeP);
        output(outfP, doOutput, " %06o\n", val);
    }
    else if( (i >= flexText.nchars) && !( i % 3) )
    {
        startLine(false, outfP, nodeP);
        output(outfP, doOutput, " %06o\n", val);      // didn't list the word yet
    }
}

// Variable, walk the list of names and list them.
// Each node's rightP is the next one, leftP is the optional initializer.
// However, the list is in reverse order, so handle that.
// Returns true if one was printed and a comma is needed.
static bool
listVar(FILE *fP, PNodeP nodeP)
{
bool needComma = false;
SymNodeP symP;

    if( !nodeP )
    {
        return(false);
    }

    needComma = listVar(fP, nodeP->rightP);

    symP = nodeP->value.symP;
    if( needComma )
    {
        fprintf(fP, ", ");
    }

    fprintf(fP, "%s", symP->name);
    if( nodeP->leftP )
    {
        fprintf(fP, "=");
        listOperand(fP,nodeP->leftP);
    }

    return(true);
}

// Variables, walk the variables, list the storage
static void
listVars(FILE *fP, PNodeP nodeP)
{
int lineNo;
PNodeListP listP;
SymNodeP symP;

    lineNo = nodeP->lineNo;
    listP = (PNodeListP)(nodeP->value.ptr);
    while( listP )
    {
        nodeP = listP->nodeP;
        nodeP->lineNo = lineNo;       // because these nodes were defined back in the var stmt
        symP = nodeP->value.symP;
        nodeP->value2.ival = (nodeP->leftP)?evalExpr(nodeP->leftP):0;
        startLine(false, fP, nodeP);
        fprintf(fP,"%s, ", symP->name);

        if( nodeP->leftP )
        {
            listOperand(fP,nodeP->leftP);
        }
        else
        {
            fprintf(fP,"0");
        }

        fprintf(fP,"\n");
        listP = listP->nextP;
    }
}

// Walk a symbol table of constants, list the values.
static void
listConstants(FILE *fP, PNodeP nodeP, SymNodeP symP)
{
    if( !symP )
    {
        return;
    }

    nodeP->value2.ival = symP->value2;  // set the value
    startLine(false, fP, nodeP);
    nodeP->pc++;    // because we only get the initial node
    fprintf(fP,"\n");

    listConstants(fP, nodeP, symP->leftP);
    listConstants(fP, nodeP, symP->rightP);
}

static void
startLine(bool noValue, FILE *outP, PNodeP nodeP)
{
    if( noValue )
    {
        // Line has no emitted code, don't print a value
        fprintf(outP, "%4d: %02o%04o        ", nodeP->lineNo, nodeP->bank, nodeP->pc);
    }
    else
    {
        fprintf(outP, "%4d: %02o%04o %06o ",  nodeP->lineNo, nodeP->bank, nodeP->pc, nodeP->value2.ival);
        mapWord(nodeP);     // the .map's record for this word's line
    }
}

// Convert a string containing flex chars into ascii
static void
flxToA(FlexText text, char *outP)
{
int i;
int shift = 0;
int ch;
char *cP;
    
    cP = text.bufP;

    for(i = 0; i < text.nchars; ++i )
    {
        ch = flexoToAscii(*cP++, &shift);
        if( ch == NONE )
        {
            continue;
        }

        *outP++ = ch;
        if( ch == '\\' )
        {
            *outP++ = ch;       // because it was originally two backslashes.
        }
    }

    *outP = 0;
}

// Deal with C-style comments which can span lines.
static void
formatCcomment(FILE *outfP, PNodeP nodeP)
{
int lineNo;
char *curP;
char *nextP;

    lineNo = nodeP->lineNo;
    curP = nextP = nodeP->value.strP;

    while( nextP )
    {
        ++lineNo;
        if( (nextP = strchr(curP, '\n')) )
        {
            *nextP++ = '\0';
        }

        output(outfP, doOutput, "%4d:           %s", lineNo, curP);
        curP = nextP;

        if( nextP )
        {
            output(outfP, doOutput,"\n");
        }
    }
    
    output(outfP, doOutput,"*/\n");
}

// List a set of drum tracks, bit n for track n, in octal, a run of them as a
// range: "0-17, 20".
static void
listTracks(FILE *outfP, uint32_t tracks)
{
int track;
int last;
bool first = true;

    for( track = 0; track < DRUMTRACKS; ++track )
    {
        if( !(tracks & (UINT32_C(1) << track)) )
        {
            continue;
        }

        for( last = track; ((last + 1) < DRUMTRACKS) && (tracks & (UINT32_C(1) << (last + 1))); ++last )
        {
            ;
        }

        output(outfP, doOutput, (last > track)?"%s%o-%o":"%s%o", (first)?"":", ", track, last);
        first = false;
        track = last;
    }
}

// An overlay's heading and its %%overlay line, at its window's first address,
// which every overlay of the window repeats.
static void
listOverlayHead(FILE *outfP, PNodeP nodeP)
{
PNode node;
OverlayContextP ovP;
WindowP winP;

    ovP = (OverlayContextP)(nodeP->value.ptr);
    winP = ovP->windowP;
    output(outfP, doOutput, "// Overlay %s, number %d, in window %s, bank %d, %04o-%04o, %s%s\n",
        ovP->nameP, ovP->number, winP->nameP, winP->bank, winP->first, winP->last,
        (ovP->persistent)?"persistent":"read-only", (ovP->reloadable)?", reloadable":"");
    startLine(true, outfP, nodeP);
    output(outfP, doOutput, "%%%%overlay %s, %s%s%s", ovP->nameP, winP->nameP,
        (ovP->persistent)?", persistent":"", (ovP->reloadable)?", reloadable":"");

    // The header words, which ovlcodegen.c made; the statement's terminator
    // ends the last line.
    node = *nodeP;
    node.value2.ival = ovStamp;
    output(outfP, doOutput, "\n");
    startLine(false, outfP, &node);
    output(outfP, doOutput, "    %o      // header: the build stamp", ovStamp);
    node.pc++;
    node.value2.ival = ovP->number;
    output(outfP, doOutput, "\n");
    startLine(false, outfP, &node);
    output(outfP, doOutput, "    %o      // header: overlay %s's number", ovP->number, ovP->nameP);
}

// The constants and variables an overlay left to its %%endoverlay, which placed
// them at its end, constants first, then the %%endoverlay line with the
// overlay's length.
static void
listOverlayEnd(FILE *outfP, PNodeP nodeP)
{
PNode node;
OverlayContextP ovP;

    ovP = (OverlayContextP)(nodeP->value.ptr);
    node.bank = ovP->ctx.bank;
    node.overlay = ovP->number;
    node.lineNo = nodeP->lineNo;

    if( ovP->ctx.constSymP )
    {
        node.pc = ovP->ctx.constPC;
        output(outfP, doOutput, "// Constants for overlay %s\n", ovP->nameP);
        mapPool(true);
        listConstants(outfP, &node, ovP->ctx.constSymP);
        mapPool(false);
    }

    if( ovP->ctx.varNodesP )
    {
        node.pc = ovP->ctx.varPC;
        node.value.ptr = ovP->ctx.varNodesP;
        output(outfP, doOutput, "// Variables for overlay %s\n", ovP->nameP);
        mapPool(true);
        listVars(outfP, &node);
        mapPool(false);
    }

    startLine(true, outfP, nodeP);
    output(outfP, doOutput, "%%%%endoverlay   // overlay %s: %o words of window %s's %o, the header included",
        ovP->nameP, (ovP->ctx.cur_pc - ovP->windowP->first), ovP->windowP->nameP,
        (ovP->windowP->last - ovP->windowP->first + 1));
}

// An %%ovcall, %%ovload or %%ovresident line, then each of its words on a line of its own,
// the last two saying what they hold: an %%ovcall's or %%ovload's data words, an
// %%ovresident's load of the window's word and test of the overlay's number.
// Bincodegen.c saved their values, the statement's terminator ends the last line.
static void
listOvCall(FILE *outfP, PNodeP nodeP)
{
PNodeP wordP;

    startLine(true, outfP, nodeP);
    output(outfP, doOutput, "%%%%%s %s%s%s", OVCALLNAME(nodeP), nodeP->value.strP, OVCALLSEP(nodeP),
        OVCALLENTRY(nodeP));

    for( wordP = nodeP->rightP; wordP; wordP = wordP->leftP )
    {
        output(outfP, doOutput, "\n");
        startLine(false, outfP, wordP);
        output(outfP, doOutput, "    ");
        listOperand(outfP, wordP->rightP);

        if( nodeP->flags & PN_OVRES )
        {
            if( wordP->leftP && !wordP->leftP->leftP )
            {
                output(outfP, doOutput, "      // the word of overlay %s's window", nodeP->value.strP);
            }
            else if( !wordP->leftP )
            {
                output(outfP, doOutput, "      // overlay %s's number, skip if resident", nodeP->value.strP);
            }
        }
        else if( wordP->leftP && !wordP->leftP->leftP )
        {
            output(outfP, doOutput, "      // overlay %s's entry in ovTable", nodeP->value.strP);
        }
        else if( !wordP->leftP )
        {
            output(outfP, doOutput, "      // %s", nodeP->value2.strP);
        }
    }
}

// The drum layout, then the %%ovtable line, then each of the table's words on a line of its own. 
static void
listOvTable(FILE *outfP, PNodeP nodeP)
{
int i;
char what[128];
PNode node;

    if( doOutput )
    {
        ovlPrintLayout(outfP, "// ");
    }

    startLine(true, outfP, nodeP);
    output(outfP, doOutput, "%%%%ovtable      // ovTable, %o words", nodeP->value.ival);
    node = *nodeP;

    for( i = 0; i < nodeP->value.ival; ++i )
    {
        ovlTableWordName(i, what, sizeof(what));
        node.value2.ival = ovTableWordsP[i];
        output(outfP, doOutput, "\n");
        startLine(false, outfP, &node);
        output(outfP, doOutput, "    %o      // %s", ovTableWordsP[i], what);
        node.pc++;
    }
}

// Conditionally output a line.
static void
output(FILE *fP, bool emit, char *fmtP,  ...)
{
va_list argP;

    if( emit )
    {
        va_start(argP, fmtP);
        vfprintf(fP,fmtP,argP);
        va_end(argP);
    }
}

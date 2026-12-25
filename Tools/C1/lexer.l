/*
 * lexer.l - c1's tokens, for flex.
 * The input is cpp's output, so comments and directives are gone.
 * What is left of the preprocessor is its line markers ("# 12 "file.c" 2"),
 * which set the location every token carries, and #pragma lines.
 * lexPragma passes each pragma to the file that handles it.
 * C99's STDC pragmas are accepted, and any unknown pragma is ignored with a
 * warning.
 * An identifier visible as a typedef name is returned as TYPE_NAME.
 * The grammar enters a typedef before it reads the token after the
 * declarator, so the answer is always current.
 * Constants are typed here, by C89's lists over the target's limits, so an
 * unsuffixed octal 0400000 is an unsigned int and a decimal 131072 a long.
 * The limits are int to 0377777, unsigned int to 0777777, long to
 * 0377777777777 and unsigned long to 0777777777777.
 * A floating constant is read and rounded by check.c's exprFloat.
 * The string literals right after "__type340 (" are kept as written, their
 * escapes left for t340lit.c to read by am1's rules.
 * C's rules would warn on \U and \L and take \u and \U as universal
 * character names.
 */

%option noyywrap nounput noinput never-interactive

%x T340

%{
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "diag.h"
#include "gen.h"
#include "placed.h"
#include "symbols.h"
#include "tree.h"
#include "y.tab.h"

#define YY_USER_ACTION \
    yylloc.fileP = gLexFileP; \
    yylloc.line = gLexLine;

const char *gLexFileP = NULL;
int gLexLine = 1;

static void lexLineMarker(const char *textP);
static int lexInteger(const char *textP);
static int lexCharConst(const char *textP);
static int lexString(const char *textP);
static int lexRawString(const char *textP);
static int lexIdentifier(const char *textP);
static void lexPragma(const char *textP);
static void lexBanksPragma(const char *pP);
static void lexHomebankPragma(const char *pP);
%}

D       [0-9]
L       [a-zA-Z_]
H       [a-fA-F0-9]
E       [Ee][+-]?{D}+
FS      [fFlL]
IS      [uUlL]*

%%

^[ \t]*"#"[ \t]*{D}+([ \t]+\"[^\"\n]*\")?[^\n]*\n  { lexLineMarker(yytext); }
^[ \t]*"#"[ \t]*"pragma"[^\n]*\n   { lexPragma(yytext); gLexLine++; }
^[ \t]*"#"[^\n]*\n                 { gLexLine++; }

"auto"          { return AUTO; }
"break"         { return BREAK; }
"case"          { return CASE; }
"char"          { return CHAR; }
"const"         { return CONST; }
"continue"      { return CONTINUE; }
"default"       { return DEFAULT; }
"do"            { return DO; }
"double"        { return DOUBLE; }
"else"          { return ELSE; }
"enum"          { return ENUM; }
"extern"        { return EXTERN; }
"float"         { return FLOAT; }
"for"           { return FOR; }
"goto"          { return GOTO; }
"if"            { return IF; }
"inline"        { return INLINE; }
"int"           { return INT; }
"long"          { return LONG; }
"register"      { return REGISTER; }
"restrict"      { return RESTRICT; }
"return"        { return RETURN; }
"short"         { return SHORT; }
"signed"        { return SIGNED; }
"sizeof"        { return SIZEOF; }
"static"        { return STATIC; }
"struct"        { return STRUCT; }
"switch"        { return SWITCH; }
"typedef"       { return TYPEDEF; }
"union"         { return UNION; }
"unsigned"      { return UNSIGNED; }
"void"          { return VOID; }
"volatile"      { return VOLATILE; }
"while"         { return WHILE; }
"_Bool"         { return BOOL; }
"__word"        { return WORD; }
"__fiodec"      { return FIODEC; }
"__type340"     { BEGIN(T340); return TYPE340; }
"__dpy"         { return DPY; }
"__dpyi"        { return DPYI; }
"__sbs"         { return SBS; }
"__builtin_stdc_rotate_left"    { return ROTL; }
"__builtin_stdc_rotate_right"   { return ROTR; }
"__asm"         { return ASM; }

{L}({L}|{D})*   { return lexIdentifier(yytext); }

{D}+{E}{FS}?            { yylval.nodeP = exprFloat(yytext, yylloc); return CONSTANT; }
{D}*"."{D}+({E})?{FS}?  { yylval.nodeP = exprFloat(yytext, yylloc); return CONSTANT; }
{D}+"."{D}*({E})?{FS}?  { yylval.nodeP = exprFloat(yytext, yylloc); return CONSTANT; }

0[xX]{H}+{IS}   { return lexInteger(yytext); }
{D}+{IS}        { return lexInteger(yytext); }
0[xX]           { diagError(yylloc, "invalid suffix \"x\" on integer constant"); yylval.nodeP = treeConst(yylloc, typeBasic(TY_INT), 0); return CONSTANT; }
{D}+{L}({L}|{D})*  { diagError(yylloc, "invalid suffix on integer constant %s", yytext); yylval.nodeP = treeConst(yylloc, typeBasic(TY_INT), 0); return CONSTANT; }

'(\\.|[^\\'\n])+'      { return lexCharConst(yytext); }
\"(\\.|[^\\"\n])*\"    { return lexString(yytext); }
'                      { diagError(yylloc, "missing terminating ' character"); }
\"                     { diagError(yylloc, "missing terminating \" character"); }

"..."           { return ELLIPSIS; }
">>="           { return RIGHT_ASSIGN; }
"<<="           { return LEFT_ASSIGN; }
"+="            { return ADD_ASSIGN; }
"-="            { return SUB_ASSIGN; }
"*="            { return MUL_ASSIGN; }
"/="            { return DIV_ASSIGN; }
"%="            { return MOD_ASSIGN; }
"&="            { return AND_ASSIGN; }
"^="            { return XOR_ASSIGN; }
"|="            { return OR_ASSIGN; }
">>"            { return RIGHT_OP; }
"<<"            { return LEFT_OP; }
"++"            { return INC_OP; }
"--"            { return DEC_OP; }
"->"            { return PTR_OP; }
"&&"            { return AND_OP; }
"||"            { return OR_OP; }
"<="            { return LE_OP; }
">="            { return GE_OP; }
"=="            { return EQ_OP; }
"!="            { return NE_OP; }
[;{},:=()\[\].&!~\-+*/%<>^|?]  { return yytext[0]; }

[ \t\v\f\r]+    { }
\n              { gLexLine++; }
.               { diagError(yylloc, "stray '\\%03o' in program", (unsigned char)yytext[0]); }

<T340>^[ \t]*"#"[ \t]*{D}+([ \t]+\"[^\"\n]*\")?[^\n]*\n  { lexLineMarker(yytext); }
<T340>[ \t\v\f\r]+      { }
<T340>\n                { gLexLine++; }
<T340>"("               { return '('; }
<T340>\"(\\.|[^\\"\n])*\"    { return lexRawString(yytext); }
<T340>.                 { yyless(0); BEGIN(INITIAL); }

%%

// Starts reading a new file's preprocessed text.
void
lexStart(FILE *inP, const char *fileP)
{
    gLexFileP = fileP;
    gLexLine = 1;
    yyrestart(inP);
    BEGIN(INITIAL);
}

// Takes the line number and file name from a cpp line marker.
// The marker names the line that follows it.
static void
lexLineMarker(const char *textP)
{
const char *pP;
const char *startP;
int line;

    pP = strchr(textP, '#') + 1;
    line = (int)strtol(pP, (char **)&pP, 10);
    startP = strchr(pP, '"');
    if( startP )
    {
        startP++;
        pP = strchr(startP, '"');
        gLexFileP = symIntern(startP, (int)(pP - startP));
    }
    gLexLine = line;
}

// Returns pP past any blanks.
static const char *
skipBlanks(const char *pP)
{
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    return pP;
}

// Returns pP past the word at it and the blanks after, when the word is
// wordP whole, else NULL.
static const char *
skipWord(const char *pP, const char *wordP)
{
size_t len;

    len = strlen(wordP);
    if( (strncmp(pP, wordP, len) != 0) || (isalnum((unsigned char)pP[len]) || (pP[len] == '_')) )
    {
        return NULL;
    }
    return skipBlanks(pP + len);
}

// Returns nonzero for one of C99's standard pragmas (6.10.6), STDC
// FENV_ACCESS, FP_CONTRACT or CX_LIMITED_RANGE, then ON, OFF or DEFAULT.
static int
stdcPragma(const char *pP)
{
const char *qP;

    pP = skipWord(pP, "STDC");
    if( !pP )
    {
        return 0;
    }
    qP = skipWord(pP, "FENV_ACCESS");
    if( !qP )
    {
        qP = skipWord(pP, "FP_CONTRACT");
    }
    if( !qP )
    {
        qP = skipWord(pP, "CX_LIMITED_RANGE");
    }
    if( !qP )
    {
        return 0;
    }
    pP = skipWord(qP, "ON");
    if( !pP )
    {
        pP = skipWord(qP, "OFF");
    }
    if( !pP )
    {
        pP = skipWord(qP, "DEFAULT");
    }
    // Each is accepted and changes nothing.
    // c1 runs every floating operation where the source has it, as
    // FENV_ACCESS ON asks, contracts none, and has no complex types.
    return ( pP && ((*pP == '\0') || (*pP == '\n')) );
}

// Passes a #pragma line to the file that handles it, or warns that it is
// ignored.
// Notes:
// - bank(n), bank(auto), banks(n) and homebank(n) are handled here.
// - window, overlay, endoverlay, drumreserve, drumtext, resident and nested
//   go to overlays.c, device, tmpdir, formats and console to devices.c, and
//   interrupt, sbs16, stack, heap, args, atstart and env to callgraph.c.
// - library goes to c1.c, complement to check.c and address to placed.c.
// - C99's STDC pragmas are accepted.
static void
lexPragma(const char *textP)
{
const char *pP;
long bank;

    pP = skipBlanks(strstr(textP, "pragma") + 6);
    if( ovlPragma(yylloc, pP) || devPragma(yylloc, pP) || devTmpdirPragma(yylloc, pP) || devFormatsPragma(yylloc, pP)
        || devConsolePragma(yylloc, pP)
        || progPragma(yylloc, pP) || pkgPragma(yylloc, pP) || checkComplementPragma(yylloc, pP) || placedPragma(yylloc, pP)
        || stdcPragma(pP) )
    {
        return;
    }
    // banks is tested first, since bank is its prefix.
    if( (strncmp(pP, "banks", 5) == 0) && ((pP[5] == '(') || (pP[5] == ' ') || (pP[5] == '\t') || (pP[5] == '\n') || (pP[5] == '\0')) )
    {
        lexBanksPragma(pP + 5);
        return;
    }
    if( (strncmp(pP, "homebank", 8) == 0) && ((pP[8] == '(') || (pP[8] == ' ') || (pP[8] == '\t') || (pP[8] == '\n') || (pP[8] == '\0')) )
    {
        lexHomebankPragma(pP + 8);
        return;
    }
    if( (strncmp(pP, "bank", 4) != 0) || ((pP[4] != '(') && (pP[4] != ' ') && (pP[4] != '\t') && (pP[4] != '\n') && (pP[4] != '\0')) )
    {
        diagWarning(yylloc, "#pragma ignored");
        return;
    }
    pP = skipBlanks(pP + 4);
    if( *pP != '(' )
    {
        diagError(yylloc, "#pragma bank needs a bank in parentheses, a number or auto");
        return;
    }
    pP = skipBlanks(pP + 1);
    if( strncmp(pP, "auto", 4) == 0 )
    {
        bank = -1;
        pP += 4;
    }
    else if( (*pP >= '0') && (*pP <= '9') )
    {
        bank = strtol(pP, (char **)&pP, 10);
        if( bank > 15 )
        {
            diagError(yylloc, "#pragma bank(%ld): banks are 0 to 15", bank);
            return;
        }
    }
    else
    {
        diagError(yylloc, "#pragma bank needs a bank in parentheses, a number or auto");
        return;
    }
    pP = skipBlanks(pP);
    if( *pP != ')' )
    {
        diagError(yylloc, "#pragma bank needs a bank in parentheses, a number or auto");
        return;
    }
    pP = skipBlanks(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(yylloc, "unexpected text after #pragma bank(...)");
        return;
    }
    bankPragma(yylloc, (int)bank);
}

// Reads #pragma banks(n) at pP, just past "banks", and passes its count to
// banks.c, or reports what is wrong with it.
// n is decimal, 1 to 16, the banks a PDP-1 can have.
static void
lexBanksPragma(const char *pP)
{
static const char needText[] = "#pragma banks needs a count of banks in parentheses, 1 to 16";
long count;

    pP = skipBlanks(pP);
    if( *pP != '(' )
    {
        diagError(yylloc, needText);
        return;
    }
    pP = skipBlanks(pP + 1);
    if( (*pP < '0') || (*pP > '9') )
    {
        diagError(yylloc, needText);
        return;
    }
    count = strtol(pP, (char **)&pP, 10);
    if( (count < 1) || (count > MAX_BANKS) )
    {
        diagError(yylloc, "#pragma banks(%ld): a PDP-1 has 1 to 16 banks", count);
        return;
    }
    pP = skipBlanks(pP);
    if( *pP != ')' )
    {
        diagError(yylloc, needText);
        return;
    }
    pP = skipBlanks(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(yylloc, "unexpected text after #pragma banks(...)");
        return;
    }
    bankCountPragma(yylloc, (int)count);
}

// Reads #pragma homebank(n) at pP, just past "homebank", and passes its bank
// to banks.c, or reports what is wrong with it.
// n is decimal, 0 to 15.
static void
lexHomebankPragma(const char *pP)
{
static const char needText[] = "#pragma homebank needs a bank in parentheses, 0 to 15";
long bank;

    pP = skipBlanks(pP);
    if( *pP != '(' )
    {
        diagError(yylloc, needText);
        return;
    }
    pP = skipBlanks(pP + 1);
    if( (*pP < '0') || (*pP > '9') )
    {
        diagError(yylloc, needText);
        return;
    }
    bank = strtol(pP, (char **)&pP, 10);
    if( bank >= MAX_BANKS )
    {
        diagError(yylloc, "#pragma homebank(%ld): banks are 0 to 15", bank);
        return;
    }
    pP = skipBlanks(pP);
    if( *pP != ')' )
    {
        diagError(yylloc, needText);
        return;
    }
    pP = skipBlanks(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(yylloc, "unexpected text after #pragma homebank(...)");
        return;
    }
    bankHomePragma(yylloc, (int)bank);
}

// Returns the token for an identifier, TYPE_NAME for a typedef name.
static int
lexIdentifier(const char *textP)
{
    yylval.nameP = symIntern(textP, (int)strlen(textP));
    if( symIsTypedefName(yylval.nameP) )
    {
        return TYPE_NAME;
    }
    return IDENTIFIER;
}

// Returns the token for an integer constant, typed by C89's rules over the
// target's limits.
static int
lexInteger(const char *textP)
{
const char *pP;
int base;
int digit;
unsigned long long value;
int tooLarge;
int sawUnsigned;
int sawLong;
Type *typeP;
TaBits bits;

    pP = textP;
    base = 10;
    if( (pP[0] == '0') && ((pP[1] == 'x') || (pP[1] == 'X')) )
    {
        base = 16;
        pP += 2;
    }
    else if( pP[0] == '0' )
    {
        base = 8;
    }
    value = 0;
    tooLarge = 0;
    for( ; *pP; pP++ )
    {
        if( (*pP >= '0') && (*pP <= '9') )
        {
            digit = (*pP - '0');
        }
        else if( (base == 16) && (*pP >= 'a') && (*pP <= 'f') )
        {
            digit = ((*pP - 'a') + 10);
        }
        else if( (base == 16) && (*pP >= 'A') && (*pP <= 'F') )
        {
            digit = ((*pP - 'A') + 10);
        }
        else
        {
            break;
        }
        if( digit >= base )
        {
            diagError(yylloc, "invalid digit \"%c\" in octal constant", *pP);
            digit = 0;
        }
        value = ((value * (unsigned long long)base) + (unsigned long long)digit);
        if( value > (unsigned long long)taMaxValue(TA_U36) )
        {
            tooLarge = 1;
            value = 0;
        }
    }

    sawUnsigned = 0;
    sawLong = 0;
    for( ; *pP; pP++ )
    {
        if( (*pP == 'u') || (*pP == 'U') )
        {
            sawUnsigned++;
        }
        else
        {
            sawLong++;
        }
    }
    if( (sawUnsigned > 1) || (sawLong > 1) )
    {
        diagError(yylloc, "invalid suffix on integer constant %s", textP);
    }

    if( tooLarge )
    {
        diagError(yylloc, "integer constant is too large for its type");
    }
    // C89's order is int, then unsigned int for an octal or hex constant
    // only, then long, then unsigned long.
    // u drops the signed types and l the one-word ones.
    if( !sawLong && !sawUnsigned && (value <= (unsigned long long)taMaxValue(TA_S18)) )
    {
        typeP = typeBasic(TY_INT);
    }
    else if( !sawLong && (sawUnsigned || (base != 10)) && (value <= (unsigned long long)taMaxValue(TA_U18)) )
    {
        typeP = typeBasic(TY_UINT);
    }
    else if( !sawUnsigned && (value <= (unsigned long long)taMaxValue(TA_S36)) )
    {
        typeP = typeBasic(TY_LONG);
    }
    else
    {
        typeP = typeBasic(TY_ULONG);
    }
    if( !taFromValue(typeTaKind(typeP), (long long)value, &bits) )
    {
        bits = 0;
    }
    yylval.nodeP = treeConst(yylloc, typeP, bits);
    return CONSTANT;
}

// Returns one character of a literal at *pPP, an escape sequence included,
// and leaves *pPP after it.
// The value is up to 9 bits, a char's width.
static unsigned
lexOneChar(const char **pPP)
{
const char *pP;
unsigned value;
int count;

    pP = *pPP;
    if( *pP != '\\' )
    {
        *pPP = (pP + 1);
        return (unsigned char)*pP;
    }
    pP++;
    switch( *pP )
    {
    case 'n':
        value = '\n';
        pP++;
        break;
    case 't':
        value = '\t';
        pP++;
        break;
    case 'v':
        value = '\v';
        pP++;
        break;
    case 'b':
        value = '\b';
        pP++;
        break;
    case 'r':
        value = '\r';
        pP++;
        break;
    case 'f':
        value = '\f';
        pP++;
        break;
    case 'a':
        value = 007;
        pP++;
        break;
    case 'x':
        pP++;
        value = 0;
        count = 0;
        while( ((*pP >= '0') && (*pP <= '9')) || ((*pP >= 'a') && (*pP <= 'f')) || ((*pP >= 'A') && (*pP <= 'F')) )
        {
            value = ((value * 16) + (unsigned)(((*pP >= '0') && (*pP <= '9'))?(*pP - '0'):(((*pP | 040) - 'a') + 10)));
            pP++;
            count++;
            if( value > 0777 )
            {
                value = 01000;
            }
        }
        if( count == 0 )
        {
            diagError(yylloc, "\\x used with no following hex digits");
        }
        if( value > 0777 )
        {
            diagError(yylloc, "hex escape sequence out of range");
            value = (value & 0777);
        }
        break;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
        value = 0;
        count = 0;
        while( (count < 3) && (*pP >= '0') && (*pP <= '7') )
        {
            value = ((value * 8) + (unsigned)(*pP - '0'));
            pP++;
            count++;
        }
        break;
    case '\\':
    case '\'':
    case '"':
    case '?':
        value = (unsigned char)*pP;
        pP++;
        break;
    default:
        diagWarning(yylloc, "unknown escape sequence: '\\%c'", *pP);
        value = (unsigned char)*pP;
        pP++;
        break;
    }
    *pPP = pP;
    return value;
}

// Decodes a pragma's string literal at pP, its opening quote, into outP's
// chars, escapes read as a string literal's, and leaves *endPP after its
// closing quote.
// Returns the count of chars, or -1 when the literal does not end on its
// line.
// Notes:
// - outP has room for as many chars as the line has after pP.
// - An escape's warning or error is at the pragma's line, the current
//   token's.
int
lexPragmaLiteral(const char *pP, unsigned short *outP, const char **endPP)
{
const char *qP;
int len;

    // The closing quote is found first, so lexOneChar never reads past
    // the line.
    for( qP = (pP + 1); (*qP != '"') && (*qP != '\0') && (*qP != '\n'); qP++ )
    {
        if( (*qP == '\\') && (qP[1] != '\0') && (qP[1] != '\n') )
        {
            qP++;
        }
    }
    if( *qP != '"' )
    {
        return -1;
    }
    pP++;
    len = 0;
    while( pP < qP )
    {
        outP[len] = (unsigned short)lexOneChar(&pP);
        len++;
    }
    *endPP = (qP + 1);
    return len;
}

// Returns the token for a character constant, an int.
// Two characters pack as two 9-bit halves, the first high, as am1 packs a
// word.
static int
lexCharConst(const char *textP)
{
const char *pP;
unsigned chars[3];
int count;

    pP = (textP + 1);
    count = 0;
    while( *pP != '\'' )
    {
        if( count < 3 )
        {
            chars[count] = lexOneChar(&pP);
        }
        else
        {
            (void)lexOneChar(&pP);
        }
        count++;
    }
    if( count > 2 )
    {
        diagError(yylloc, "character constant too long for its type");
        count = 1;
    }
    if( count == 2 )
    {
        diagWarning(yylloc, "multi-character character constant");
        yylval.nodeP = treeConst(yylloc, typeBasic(TY_INT), (TaBits)((chars[0] << 9) | chars[1]));
    }
    else
    {
        yylval.nodeP = treeConst(yylloc, typeBasic(TY_INT), (TaBits)chars[0]);
    }
    return CONSTANT;
}

// Returns the token for a string literal, its escapes decoded.
static int
lexString(const char *textP)
{
const char *pP;
StrLit *strP;
int len;

    strP = treeAlloc(sizeof(StrLit));
    strP->charsP = treeAlloc((strlen(textP) + 1) * sizeof(unsigned short));
    pP = (textP + 1);
    len = 0;
    while( *pP != '"' )
    {
        strP->charsP[len] = (unsigned short)lexOneChar(&pP);
        len++;
    }
    strP->len = len;
    yylval.strP = strP;
    return STRING_LITERAL;
}

// Returns the token for a string literal of __type340's, its characters as
// written between the quotes, escapes and all.
static int
lexRawString(const char *textP)
{
StrLit *strP;
int len;
int i;

    len = (int)(strlen(textP) - 2);
    strP = treeAlloc(sizeof(StrLit));
    strP->charsP = treeAlloc((size_t)(len + 1) * sizeof(unsigned short));
    for( i = 0; i < len; i++ )
    {
        strP->charsP[i] = (unsigned char)textP[i + 1];
    }
    strP->len = len;
    yylval.strP = strP;
    return STRING_LITERAL;
}

// Returns the concatenation of two adjacent string literals.
StrLit *
lexConcat(StrLit *aP, StrLit *bP)
{
StrLit *strP;

    strP = treeAlloc(sizeof(StrLit));
    strP->charsP = treeAlloc((size_t)(aP->len + bP->len + 1) * sizeof(unsigned short));
    memcpy(strP->charsP, aP->charsP, (size_t)aP->len * sizeof(unsigned short));
    memcpy(strP->charsP + aP->len, bP->charsP, (size_t)bP->len * sizeof(unsigned short));
    strP->len = (aP->len + bP->len);
    return strP;
}

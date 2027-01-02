// lex.h - lexemes, and the streams they come from.

#ifndef _LEX_H
#define _LEX_H

#include <stdbool.h>
#include <stddef.h>

#include "diag.h"
#include "source.h"

// The reserved words.
#define KEYWORDS(X) \
    X(ADDRESSING_MODE) X(ALIGN) X(ALWAYS) X(AND) X(BEGIN) X(BIND) X(BIT) X(BUILTIN) X(BY) X(BYTE) \
    X(CASE) X(CODECOMMENT) X(COMPILETIME) X(DECR) X(DECRA) X(DECRU) X(DO) X(ELSE) X(ELUDOM) X(ENABLE) \
    X(END) X(EQL) X(EQLA) X(EQLU) X(EQV) X(EXITLOOP) X(EXTERNAL) X(FIELD) X(FORWARD) X(FROM) \
    X(GEQ) X(GEQA) X(GEQU) X(GLOBAL) X(GTR) X(GTRA) X(GTRU) X(IF) X(INCR) X(INCRA) X(INCRU) \
    X(INITIAL) X(INRANGE) X(IOPAGE) X(KEYWORDMACRO) X(LABEL) X(LEAVE) X(LEQ) X(LEQA) X(LEQU) \
    X(LIBRARY) X(LINKAGE) X(LITERAL) X(LOCAL) X(LONG) X(LSS) X(LSSA) X(LSSU) X(MACRO) X(MAP) \
    X(MOD) X(MODULE) X(NEQ) X(NEQA) X(NEQU) X(NOT) X(NOVALUE) X(OF) X(OR) X(OTHERWISE) X(OUTRANGE) \
    X(OWN) X(PLIT) X(PRESET) X(PSECT) X(RECORD) X(REF) X(REGISTER) X(REP) X(REQUIRE) X(RETURN) \
    X(ROUTINE) X(SELECT) X(SELECTA) X(SELECTONE) X(SELECTONEA) X(SELECTONEU) X(SELECTU) X(SET) \
    X(SHOW) X(SIGNED) X(STACKLOCAL) X(STRUCTURE) X(SWITCHES) X(TES) X(THEN) X(TO) X(UNDECLARE) \
    X(UNSIGNED) X(UNTIL) X(UPLIT) X(VOLATILE) X(WEAK) X(WHILE) X(WITH) X(WORD) X(XOR)

// The reserved words that begin with a percent sign.
// The last two are BLISS-18's.
#define PERCENT_WORDS(X) \
    X(ALLOCATION) X(ASCIC) X(ASCID) X(ASCII) X(ASCIZ) X(ASSIGN) X(B) X(BLISS) X(BLISS16) X(BLISS32) \
    X(BLISS36) X(BPADDR) X(BPUNIT) X(BPVAL) X(C) X(CHAR) X(CHARCOUNT) X(COUNT) X(CTCE) X(D) X(DECIMAL) \
    X(DECLARED) X(E) X(ELSE) X(ERROR) X(ERRORMACRO) X(EXACTSTRING) X(EXITITERATION) X(EXITMACRO) \
    X(EXPAND) X(EXPLODE) X(FI) X(FIELDEXPAND) X(G) X(H) X(IDENTICAL) X(IF) X(INFORM) X(ISSTRING) \
    X(LENGTH) X(LTCE) X(MESSAGE) X(NAME) X(NBITS) X(NBITSU) X(NULL) X(NUMBER) X(O) X(P) X(PRINT) \
    X(QUOTE) X(QUOTENAME) X(RAD50_10) X(RAD50_11) X(REF) X(REMAINING) X(REMOVE) X(REQUIRE) X(SBTTL) \
    X(SIXBIT) X(SIZE) X(STRING) X(SWITCHES) X(THEN) X(TITLE) X(UNQUOTE) X(UPVAL) X(VARIANT) X(WARN) \
    X(X) X(BLISS18) X(FIODEC) X(RAD50_18)

// What a lexeme is.
// The code of a punctuation character is that character.
typedef enum LexCode
{
    LEX_END = 0,                    // the end of the last file
    LEX_NAME = 256,
    LEX_NUMBER,
    LEX_STRING,
    LEX_FORMAL,                     // only in the body of a macro, and value is the formal's number
    LEX_UNKNOWN,                    // a word with a percent sign that is not one of BLISS-18
    LEX_NOTHING,                    // from lexNext(), when the macro being read has been ended
#define X(word) KW_##word,
    KEYWORDS(X)
#undef X
#define X(word) PC_##word,
    PERCENT_WORDS(X)
#undef X
    LEX_CODES
} LexCode;

typedef enum StringKind
{
    STRING_PLAIN,                   // ASCII, since no type was given
    STRING_ASCII,
    STRING_ASCIZ,
    STRING_FIODEC,
    STRING_RAD50
} StringKind;

typedef struct Token
{
    int code;                       // a LexCode or a character
    SourcePos pos;
    const char *nameP;              // of a name or keyword, in upper case, and equal names have equal pointers
    int value;                      // of a number, its 18 bits
    bool isNegative;                // the number was written with a minus sign
    StringKind stringKind;
    const char *textP;              // of a string
    size_t length;
    struct Symbol *symbolP;         // what %UNQUOTE bound the name to, or NULL
    bool isQuoted;                  // the lexeme is taken as-is this time
} Token;

// One source of characters or of kept lexemes, and the source that it interrupted.
typedef struct Stream
{
    SourceFile *fileP;              // or NULL for kept lexemes
    size_t at;
    int line;
    const Token *tokensP;           // the last one is LEX_END
    SourcePos pos;                  // the place given to the kept lexemes, if this has a file
    struct MacroCall *callP;        // the macro call whose body this stream is, or NULL
    bool isWall;                    // a reader stops at the end of this stream
    int cuts;                       // how often part of the stream was left out, as by %EXITMACRO
    int ifs;                        // how many %IFs in the stream are not closed yet
    SourcePos ifPos;                // the place of the last %IF that is not closed
    struct Stream *belowP;
} Stream;

// The lexemes before the next one, which the default punctuation of a macro depends on.
typedef struct LexContext
{
    int last;
    int beforeLast;
    bool isRepeat;                  // the last REP has no OF yet, or its OF is the last lexeme
} LexContext;

// What reading or expanding something gives.
typedef enum LexResult
{
    RESULT_LEXEME,
    RESULT_NONE,                    // nothing, or a new stream, so the next lexeme must be read
    RESULT_CUT                      // the macro being read has been ended
} LexResult;

// A name in the table of names.
typedef struct NameEntry
{
    const char *textP;
    int code;                       // LEX_NAME or the reserved word's code
    struct NameEntry *nextP;
} NameEntry;

typedef struct Lexer
{
    Token token;                    // the current one
    SourcePos lastPos;              // the place of the lexeme before the current one
    int parens;                     // the parentheses that are open after the current lexeme
    Stream *streamP;
    const Stream *holdP;            // a file whose end is not passed, or NULL
    LexContext context;
    const char *endTextP;           // what a message calls LEX_END
    NameEntry **namesPP;            // a hash table
} Lexer;

// Where the lexer was before it turned to kept lexemes.
typedef struct LexState
{
    Token token;
    SourcePos lastPos;
    int parens;
    Stream *streamP;
    const Stream *holdP;
    LexContext context;
} LexState;

void lexStart(struct Compiler *compP);
void lexPush(struct Compiler *compP, SourceFile *fileP);
void lexPushTokens(struct Compiler *compP, const Token *tokensP, struct MacroCall *callP);
void lexUnread(struct Compiler *compP, const Token *tokenP);
void lexReplay(struct Compiler *compP, const Token *tokensP, SourcePos pos, LexState *savedP);
void lexRestore(struct Compiler *compP, const LexState *savedP);
const Stream *lexFileStream(const struct Compiler *compP);
void lexReadStream(struct Compiler *compP, Stream *streamP, Token *tokenP);
void lexRead(struct Compiler *compP, Token *tokenP);
LexResult lexPercent(struct Compiler *compP, Token *tokenP);
void lexNext(struct Compiler *compP, Token *tokenP);
void lexNote(struct Compiler *compP, int code);
void lexAdvance(struct Compiler *compP);
void lexSetToken(struct Compiler *compP, const Token *tokenP);
void lexRequire(struct Compiler *compP, SourcePos pos, const char *nameP);
bool readDecimal(struct Compiler *compP, Token *tokenP, const char *nameP);
void makeAscii(struct Compiler *compP, Token *tokenP);
Token newToken(int code, SourcePos pos);
bool isPercentWord(int code);
const char *lexWord(int code);
const char *lexIntern(struct Compiler *compP, const char *textP);
const char *lexCodeText(struct Compiler *compP, int code);
const char *lexTokenText(struct Compiler *compP);

#endif

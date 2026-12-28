// lex.h - the symbols of the source text.

#ifndef _LEX_H
#define _LEX_H

#include "a60.h"

typedef enum TokenKind
{
    TK_NONE,
    TK_EOF,
    TK_BAD,                         // text that is no symbol, already reported
    TK_NAME,
    TK_INTEGER,
    TK_REAL,
    TK_STRING,

    TK_PLUS,
    TK_MINUS,
    TK_TIMES,
    TK_SLASH,
    TK_DIV,
    TK_MOD,
    TK_POWER,
    TK_LESS,
    TK_LEQ,
    TK_EQUAL,
    TK_GEQ,
    TK_GREATER,
    TK_NEQ,
    TK_EQV,
    TK_IMP,
    TK_OR,
    TK_AND,
    TK_NOT,
    TK_JOIN,
    TK_COMMA,
    TK_COLON,
    TK_SEMICOLON,
    TK_ASSIGN,
    TK_LPAREN,
    TK_RPAREN,
    TK_LBRACKET,
    TK_RBRACKET,
    TK_DOT,                         // before a slice's field
    TK_HASH,                        // the end of a definition's text
    // Never read, only the operators check.c makes of the functions.
    TK_MAX,
    TK_MIN,

    TK_BEGIN,
    TK_END,
    TK_COMMENT,
    TK_GOTO,
    TK_IF,
    TK_THEN,
    TK_ELSE,
    TK_FOR,
    TK_DO,
    TK_STEP,
    TK_UNTIL,
    TK_WHILE,
    TK_TRUE,
    TK_FALSE,
    TK_OWN,
    TK_BOOLEANWORD,
    TK_INTEGERWORD,
    TK_REALWORD,
    TK_ARRAY,
    TK_SWITCH,
    TK_PROCEDURE,
    TK_STRINGWORD,
    TK_LABEL,
    TK_VALUE,

    TK_FILE,
    TK_FORMAT,
    TK_LISTWORD,
    TK_DEVICE,
    TK_IN,
    TK_OUT,
    TK_DEFINE,
    TK_FORWARD,
    TK_LONG,
    TK_CASE,
    TK_OF,
    TK_FILL,
    TK_WITH,
    TK_INCLUDE,
    TK_EXTERNAL,
    TK_ASM,
    TK_INTERRUPT
} TokenKind;

struct Symbol;

// The definitions a symbol came through, the innermost first.
typedef struct DefineChain
{
    const struct Symbol *symbolP;
    const struct DefineChain *outerP;
} DefineChain;

typedef struct Token
{
    TokenKind kind;
    // For a name that is also an operator where one is expected, such as
    // "and" or "div", the operator.
    // Otherwise TK_NONE.
    TokenKind wordKind;
    // For a name that is also an added word, such as "file" or "of", the
    // keyword.
    // Otherwise TK_NONE.
    TokenKind addedKind;
    SourcePos pos;
    const char *textP;              // as written, for messages and names
    long intValue;
    double realValue;
    const char *stringP;            // a string's characters
    size_t stringLength;
    bool isBroken;                  // a string with no end, already reported
    const DefineChain *chainP;      // NULL if it is in the program itself
    int parameter;                  // in a definition's text, the parameter it is, from 1, or 0
} Token;

typedef struct Lexer
{
    Compiler *compP;
    SourceFile *fileP;
    bool marked;                    // the file's keywords are in quotes
    const char *atP;
    const char *endP;
    int line;
    TokenKind lastKind;             // the symbol before, for comments
    bool inText;                    // a definition's text is being read, which "#" ends
    // The symbols read ahead, a ring.
    Token *aheadP;
    size_t capacity;
    size_t first;
    size_t count;
} Lexer;

void lexStart(Lexer *lexP, Compiler *compP, SourceFile *fileP);
void lexStop(Lexer *lexP);
Token *lexPeek(Lexer *lexP, size_t ahead);
Token lexNext(Lexer *lexP);
Token lexFormat(Lexer *lexP);
void lexReplace(Lexer *lexP, size_t at, size_t removed, const Token *tokensP, size_t count);
void lexAbandon(Lexer *lexP);
void lexEndComment(Lexer *lexP, SourcePos endPos, bool atUntil);
bool lexIsWord(const Token *tokenP);
const char *lexKindText(TokenKind kind);
void lexDump(Compiler *compP, SourceFile *fileP, FILE *outP);

#endif

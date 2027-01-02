// macro.h - the declarations of macros, and the expansion of calls.

#ifndef _MACRO_H
#define _MACRO_H

#include "lex.h"

typedef enum MacroKind
{
    MACRO_SIMPLE,
    MACRO_CONDITIONAL,
    MACRO_ITERATIVE,
    MACRO_KEYWORD
} MacroKind;

typedef struct MacroFormal
{
    const char *nameP;
    const Token *defaultP;          // of a keyword macro, or NULL
} MacroFormal;

typedef struct Macro
{
    const char *nameP;
    SourcePos pos;
    MacroKind kind;
    MacroFormal *formalsP;
    int fixedCount;                 // the formals before the brackets of an iterative macro, or all of them
    int formalCount;
    const Token *bodyP;             // ends with LEX_END
} Macro;

// What is between the brackets of a call, one list of lexemes for each parameter.
// Each ends with LEX_END.
typedef struct Parameters
{
    const Token **listsPP;
    int count;
    size_t capacity;
} Parameters;

// A call that is being expanded.
typedef struct MacroCall
{
    const Macro *macroP;
    MacroUse use;
    Parameters actuals;
    int length;                     // the number of actuals given
    int next;                       // the first actual of this iteration, or the first with no formal
    int count;                      // the value of %COUNT
    int separator;                  // the lexeme between iterations
    int closer;                     // the lexeme after the last iteration, or 0
} MacroCall;

// Lexemes that are being collected.
typedef struct TokenList
{
    Token *tokensP;
    size_t count;
    size_t capacity;
} TokenList;

void parseMacros(struct Compiler *compP, bool isKeyword);
void skipMacros(struct Compiler *compP);
LexResult callMacro(struct Compiler *compP, const Token *nameP, const Macro *macroP);
LexResult readParameters(struct Compiler *compP, const Token *ownerP, int opener, Parameters *parametersP);
LexResult quoteNext(struct Compiler *compP, Token *tokenP);
LexResult bindNext(struct Compiler *compP, Token *tokenP, const Macro *macroP);
void pushActual(struct Compiler *compP, const MacroCall *callP, int number);
bool endIteration(Stream *streamP, Token *tokenP);
const MacroCall *currentCall(const struct Compiler *compP);
void pushList(struct Compiler *compP, const Parameters *parametersP, int first, SourcePos pos);
LexResult pushRemaining(struct Compiler *compP, const MacroCall *callP, SourcePos pos);
LexResult leaveMacro(struct Compiler *compP, const Token *tokenP);
LexResult leaveIteration(struct Compiler *compP, const Token *tokenP);
LexResult leaveAllMacros(struct Compiler *compP);
void addToken(TokenList *listP, const Token *tokenP);
const Token *keepTokens(struct Compiler *compP, TokenList *listP, SourcePos pos);

#endif

// psect.c - program sections, which say what bank data and routines are in.
// The name of a program section belongs to its module, and is separate from every other kind
// of name.
// The current program sections, one for each storage class, belong to a scope.

#include <string.h>

#include "bliss.h"
#include "machine.h"
#include "parse.h"
#include "psect.h"

#define MAX_BANK 15

static const Psect gPsects[CLASS_COUNT] =
{
    { "$OWN$", { 0 }, ANY_BANK, NULL }, { "$GLOBAL$", { 0 }, ANY_BANK, NULL }, { "$PLIT$", { 0 }, ANY_BANK, NULL },
    { "$CODE$", { 0 }, ANY_BANK, NULL }
};

// Makes the predeclared program sections the current ones of the outermost scope.
void
declarePsects(Compiler *compP)
{
int i;

    for( i = 0; i < CLASS_COUNT; i++ )
    {
        compP->scopeP->psectsPP[i] = &gPsects[i];
    }
}

// Returns a module's program section, or NULL if it has none of this name.
static const Psect *
findPsect(const Module *moduleP, const char *nameP)
{
const Psect *psectP;
int i;

    for( psectP = moduleP->psectsP; psectP; psectP = psectP->nextP )
    {
        if( psectP->nameP == nameP )
        {
            return( psectP );
        }
    }
    for( i = 0; i < CLASS_COUNT; i++ )
    {
        if( !strcmp(gPsects[i].nameP, nameP) )
        {
            return( &gPsects[i] );
        }
    }
    return( NULL );
}

// Parses the name of a program section in parentheses.
// Returns NULL after reporting an error.
const Psect *
parsePsectName(Compiler *compP)
{
const Psect *psectP;
const char *nameP;
SourcePos pos;

    psectP = NULL;
    lexAdvance(compP);
    expectToken(compP, '(');
    if( (nameP = expectName(compP, &pos)) && !(psectP = findPsect(compP->moduleP, nameP)) )
    {
        reportError(compP, pos, "'%s' is not a PSECT", nameP);
    }
    expectToken(compP, ')');
    return( psectP );
}

// Returns true if a name is in a list that NULL ends.
static bool
isListed(const char *nameP, const char *const *listPP)
{
    for( ; *listPP; listPP++ )
    {
        if( !strcmp(nameP, *listPP) )
        {
            return( true );
        }
    }
    return( false );
}

// Parses the bank number of a BANK attribute.
static void
parseBank(Compiler *compP, int *bankP)
{
SourcePos pos;

    expectToken(compP, '(');
    pos = compP->lexer.token.pos;
    if( compP->lexer.token.nameP && !strcmp(compP->lexer.token.nameP, "AUTO") )
    {
        lexAdvance(compP);
        *bankP = ANY_BANK;
    }
    else if( parseNumber(compP, bankP) && ((*bankP < 0) || (*bankP > MAX_BANK)) )
    {
        reportError(compP, pos, "a bank is from 0 to %d, not %d", MAX_BANK, *bankP);
        *bankP = ANY_BANK;
    }
    expectToken(compP, ')');
}

// Parses the attributes of a program section after the opening parenthesis.
static void
parseAttributes(Compiler *compP, int *bankP)
{
// This machine has no protection, and c1 puts everything after what is there already.
static const char *const ignored[] =
{
    "READ", "NOREAD", "WRITE", "NOWRITE", "EXECUTE", "NOEXECUTE", "CONCATENATE", NULL
};
static const char *const others[] =
{
    "SHARE", "NOSHARE", "PIC", "NOPIC", "LOCAL", "GLOBAL", "VECTOR", "ALIGN", "ADDRESSING_MODE", NULL
};
const char *nameP;
SourcePos pos;

    do
    {
        pos = compP->lexer.token.pos;
        if( !(nameP = compP->lexer.token.nameP) )
        {
            syntaxError(compP, "an attribute of a PSECT");
            return;
        }
        lexAdvance(compP);
        if( !strcmp(nameP, "BANK") )
        {
            parseBank(compP, bankP);
        }
        else if( !isListed(nameP, ignored) )
        {
            reportError(compP, pos, isListed(nameP, others)?"'%s' is only in BLISS-16 and BLISS-32":
                ((!strcmp(nameP, "OVERLAY") || !strcmp(nameP, "ORIGIN"))?"c1 cannot place data as '%s' says":
                "'%s' is not an attribute of a PSECT"), nameP);
            compP->isRecovering = true;
        }
    } while( !compP->isRecovering && acceptToken(compP, ',') );
    expectToken(compP, ')');
}

// Reports a program section whose first declaration names a different bank.
static void
checkBank(Compiler *compP, SourcePos pos, const char *nameP, int bank)
{
const Module *moduleP;
const Psect *psectP;
bool isPlaced;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        if( (psectP = findPsect(moduleP, nameP)) && (psectP->bank != bank) )
        {
            isPlaced = psectP->pos.fileP;
            reportError(compP, pos, "the PSECT '%s' has another bank %s%s", nameP, isPlaced?"on ":"already",
                isPlaced?lineText(compP, pos, psectP->pos):"");
            return;
        }
    }
}

// Parses the program section of one storage class after the equals sign.
// The first declaration of a name in a module says what its attributes are.
static const Psect *
parsePsect(Compiler *compP)
{
const Psect *psectP;
Psect *newP;
const char *nameP;
SourcePos pos;
bool hasList;
int bank;

    if( !(nameP = expectName(compP, &pos)) )
    {
        return( NULL );
    }
    bank = ANY_BANK;
    if( (hasList = acceptToken(compP, '(')) )
    {
        parseAttributes(compP, &bank);
    }
    if( compP->isRecovering )
    {
        return( NULL );
    }
    psectP = findPsect(compP->moduleP, nameP);
    if( hasList || !psectP )
    {
        checkBank(compP, pos, nameP, bank);
    }
    if( !psectP )
    {
        newP = arenaAlloc(&compP->arena, sizeof(Psect));
        newP->nameP = nameP;
        newP->pos = pos;
        newP->bank = bank;
        newP->nextP = compP->moduleP->psectsP;
        compP->moduleP->psectsP = newP;
        psectP = newP;
    }
    return( psectP );
}

// Parses PSECT after the word itself.
void
parsePsects(Compiler *compP)
{
static const char *const classes[CLASS_COUNT + 1] = { "OWN", "GLOBAL", "PLIT", "CODE", "NODEFAULT" };
const Psect *psectP;
int class;

    do
    {
        for( class = 0; (class <= CLASS_COUNT)
            && (!compP->lexer.token.nameP || strcmp(compP->lexer.token.nameP, classes[class])); class++ )
        {
        }
        if( class > CLASS_COUNT )
        {
            syntaxError(compP, "a storage class, OWN, GLOBAL, PLIT, CODE or NODEFAULT");
            return;
        }
        lexAdvance(compP);
        if( !expectToken(compP, '=') || !(psectP = parsePsect(compP)) )
        {
            return;
        }
        if( class < CLASS_COUNT )
        {
            compP->scopeP->psectsPP[class] = psectP;
        }
    } while( acceptToken(compP, ',') );
}

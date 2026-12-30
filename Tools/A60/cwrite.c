// cwrite.c - writes a checked and analyzed program as c1 C.
//
// This is the only module that knows anything about C.
// It reads the tree and what analyze.c decided changing neither.
//
// An ALGOL name gets its scope's number, as in "count_12" so equal names in
// different blocks differ.
// No ALGOL name has an underscore so the names made here are safe.
// They begin with "a_" or add a word to a name, as in "f_3_value".
//
// Each C function's text is held in memory until its end since the
// temporaries it needs are known only then.
// The types and statics it needs are found the same way, the functions
// are held until those are written.
//
// The variables of a recursive procedure are in its activation, a structure
// on the stack which each C function that can use them has in a_f.
// The activation of the next such procedure outward is its a_upP.
//
// A parameter by name with a function has the function's address in the C
// parameter with its name and the activation that function needs in the one
// with "_env".
//
// The C for gcc, compP->isLinux, differs where only Linux reports a fault.
// An integer operation is a macro that is given the line and so is a real one
// under -check.
// A library function whose fault only Linux reports has a second form with
// "Line" after its name and the line as its last argument.
// With compP->isNative the library has main() and the stack and calls the
// program as a_program().

#include <stdlib.h>
#include <string.h>

#include "analyze.h"
#include "cwrite.h"
#include "devices.h"

#define INDENT 4

// A fault's line in an included file is the file's number times NAMED_LINES
// and the line, A_LINES in algol.h.
// A number past either limit gives only the line.
#define NAMED_LINES 4096
#define MAX_NAMED 31

typedef struct Buffer
{
    FILE *fileP;
    char *textP;
    size_t length;
} Buffer;

// A C type for array descriptors that has been written.
typedef struct Described
{
    Type type;
    int dimensions;
    struct Described *nextP;
} Described;

// The labels a C function's gotos to one switch choose from.
typedef struct Table
{
    const Symbol *switchP;
    const Scope *scopeP;            // of the gotos, whose arrays the jump gives back
    int number;
    struct Table *nextP;
} Table;

// A shorter table is written at each goto, which is quicker.
#define MIN_SHARED 8

// The least words c1's recursion stack is given and what is left for it when
// a60's stack is too large for BOTH_STACKS.
// It is otherwise as large as a60's.
// -callstack gives the words instead.
#define MIN_CALL_WORDS 256
#define LEAST_LEFT 4000

// What an address in a temporary is of.
typedef enum PointerKind
{
    POINTER_INTEGER,
    POINTER_REAL,
    POINTER_LONG,
    POINTER_MIXED,                  // known only when it is used
    POINTER_KINDS
} PointerKind;

static const char *const pointerNames[] = { "a_p", "a_q", "a_l", "a_r" };

// The temporary for a value of each kind but the last.
static const char *const valueNames[] = { "a_v", "a_w", "a_x" };

typedef struct Writer
{
    Compiler *compP;
    const WriteOptions *optionsP;
    const Unit *unitP;              // the function being written
    const Scope *scopeP;            // of the statement being written
    FILE *outP;                     // the function being written
    FILE *typesP;
    FILE *framesP;                  // the activations' structures
    FILE *staticsP;
    FILE *boxesP;                   // the statics that hold the addresses of functions
    FILE *fieldsP;                  // the function's activation
    FILE *localsP;                  // the function's variables and temporaries
    Described *describedP;
    int indent;
    int cLine;                      // the ALGOL line the next C line stands for, 0 if not known
    const SourceFile *cFileP;       // the file of the last #line, NULL before the first
    const char *namesPP[MAX_NAMED]; // the included files a fault can be in, by index
    int copies;                     // the function's copies of variables for am1
    int constants;                  // the statics made for constants by address
    // The temporaries of the statement being written and the most any
    // statement of the function has needed.
    int checks;
    int maxChecks;
    int pointers[POINTER_KINDS];    // by PointerKind
    int maxPointers[POINTER_KINDS];
    bool hasValue[POINTER_KINDS];   // of each type, a value to be assigned to several variables
    Table *tablesP;                 // the function's jump tables
    int tables;
    int loops;                      // the function's for statements that need a word
    int quits;                      // the lists written in the function
    int quit;                       // the one being written, whose end is a_quit and this
    bool isLast;                    // the call that ends the statement being written can be returned
    bool usesMoved;                 // the program uses channel 0 or 1, which -channel has moved
    bool setsChannels;              // the program calls "channel", which can move it back
} Writer;

// One C parameter or variable of those that stand for a formal parameter.
typedef struct Part
{
    const char *typeP;              // ready for its name
    const char *suffixP;            // what its name has after the formal's
} Part;

#define MAX_PARTS 3

// How a call of a standard procedure is written.
typedef struct StandardCall
{
    const char *nameP;
    const char *cNameP;
    bool takesLine;                 // the line for a fault is the last argument
    bool isConstant;                // a constant, not a function
    const char *integerP;           // the function to use for an integer actual, or NULL
    // A procedure that reads gives its value, which is assigned to its last
    // actual parameter.
    Type reads;
    bool faultsOnLinux;             // Linux has a form of it that takes the line
} StandardCall;

static const StandardCall standardCalls[] =
{
    { "abs", "a_abs", false, false, "(float)a_iabs", TYPE_NONE, false },
    { "iabs", "a_iabs", false, false, NULL, TYPE_NONE, false },
    { "sign", "a_sign", false, false, "a_isign", TYPE_NONE, false },
    { "entier", "a_entier", false, false, "", TYPE_NONE, true },
    { "sqrt", "a_sqrt", true, false, NULL, TYPE_NONE, false },
    { "sin", "sin", false, false, NULL, TYPE_NONE, false },
    { "cos", "cos", false, false, NULL, TYPE_NONE, false },
    { "arctan", "atan", false, false, NULL, TYPE_NONE, false },
    { "ln", "a_ln", true, false, NULL, TYPE_NONE, false },
    { "exp", "a_exp", true, false, NULL, TYPE_NONE, false },
    { "stop", "a_stop", false, false, NULL, TYPE_NONE, false },
    { "fault", "a_fault", true, false, NULL, TYPE_NONE, false },
    { "inchar", "a_inchar", true, false, NULL, TYPE_INTEGER, false },
    { "outchar", "a_outchar", true, false, NULL, TYPE_NONE, false },
    { "length", "a_length", false, false, NULL, TYPE_NONE, false },
    { "outstring", "a_outstring", true, false, NULL, TYPE_NONE, false },
    { "outterminator", "a_outterminator", true, false, NULL, TYPE_NONE, false },
    { "ininteger", "a_ininteger", true, false, NULL, TYPE_INTEGER, false },
    { "outinteger", "a_outinteger", true, false, NULL, TYPE_NONE, false },
    { "inreal", "a_inreal", true, false, NULL, TYPE_REAL, false },
    { "outreal", "a_outreal", true, false, NULL, TYPE_NONE, false },
    { "maxreal", "FLT_MAX", false, true, NULL, TYPE_NONE, false },
    { "minreal", "FLT_MIN", false, true, NULL, TYPE_NONE, false },
    { "maxint", "A_MAXINT", false, true, NULL, TYPE_NONE, false },
    { "epsilon", "FLT_EPSILON", false, true, NULL, TYPE_NONE, false },
    { "open", "a_open", true, false, NULL, TYPE_NONE, false },
    { "close", "a_close", true, false, NULL, TYPE_NONE, false },
    { "rewind", "a_close", true, false, NULL, TYPE_NONE, false },
    { "channel", "a_setChannel", true, false, NULL, TYPE_NONE, false },
    { "land", "a_land", false, false, NULL, TYPE_NONE, false },
    { "lor", "a_lor", false, false, NULL, TYPE_NONE, false },
    { "lxor", "a_lxor", false, false, NULL, TYPE_NONE, false },
    { "lnot", "a_lnot", false, false, NULL, TYPE_NONE, false },
    // Only as a procedure that is passed.
    // A call is an operation.
    { "max", "a_max", false, false, NULL, TYPE_NONE, false },
    { "min", "a_min", false, false, NULL, TYPE_NONE, false }
};

// What the library needs told and the files of it that are not in every
// program.
static const struct
{
    int needs;                      // any of these
    const char *textP;
} libraryNeeds[] =
{
    { NEEDS_REALS, "-DA_REALS" }, { NEEDS_FILES, "-DA_FILES" }, { NEEDS_PRINTER, "-DA_PRINTER" },
    { NEEDS_CHANNELS, "-DA_CHANNELS" }, { NEEDS_NAMES, "-DA_NAMES" }, { NEEDS_FORMATS, "-DA_FORMATS" },
    { NEEDS_CHECK, "-DA_CHECK" },
    { NEEDS_FILES | NEEDS_TEXT, "a_text.c" }, { NEEDS_FILES, "a_file.c" },
    { NEEDS_FREE, "a_free.c" }, { NEEDS_FORMATS, "a_form.c" }, { NEEDS_TIME, "a_time.c" }
};

// Adds to the list what the program needs of the library, the options or the
// files.
// Returns how many there are.
static int
listNeeds(int needs, bool isOption, const char **textsPP)
{
size_t i;
int count;

    count = 0;
    for( i = 0; i < (sizeof(libraryNeeds) / sizeof(libraryNeeds[0])); i++ )
    {
        if( (libraryNeeds[i].needs & needs) && ((libraryNeeds[i].textP[0] == '-') == isOption) )
        {
            textsPP[count++] = libraryNeeds[i].textP;
        }
    }
    return( count );
}

// Lists the options c1 or gcc must be given for the library and returns how many
// there are.
int
libraryOptions(int needs, const char **optionsPP)
{
    return( listNeeds(needs, true, optionsPP) );
}

// Lists the library's files that only some programs need and returns how
// many there are.
int
libraryFiles(int needs, const char **filesPP)
{
    return( listNeeds(needs, false, filesPP) );
}

static void writeExpression(Writer *writerP, const Node *nodeP);
static void writeSetting(Writer *writerP, const Node *nodeP);
static void writeStatement(Writer *writerP, const Node *nodeP);
static void writeLabelNumber(Writer *writerP, const Node *nodeP, bool isJump);
static void needClass(Writer *writerP, NameClass *classP);
static void writeTarget(Writer *writerP, const Node *nodeP);

// Opens a buffer.
// Ends the compiler if there is no memory for it.
static void
openBuffer(Buffer *bufferP)
{
    bufferP->textP = NULL;
    bufferP->length = 0;
    if( !(bufferP->fileP = open_memstream(&bufferP->textP, &bufferP->length)) )
    {
        fprintf(stderr, "a60: out of memory\n");
        exit(2);
    }
}

// Copies what a buffer holds to a file and frees the buffer.
static void
closeBuffer(Buffer *bufferP, FILE *outP)
{
    fclose(bufferP->fileP);
    fwrite(bufferP->textP, 1, bufferP->length, outP);
    free(bufferP->textP);
}

// Returns the C type for a variable's ALGOL type, ready for its name.
static const char *
cType(Type type)
{
    switch( type )
    {
    case TYPE_REAL:
        return( "float " );
    case TYPE_LONG:
        return( "double " );
    case TYPE_STRING:
        return( "const char *" );
    case TYPE_FILE:
        return( "a_file *" );
    case TYPE_FORMAT:
        return( "const int *" );
    default:
        return( "int " );
    }
}

// Returns the C type of an array's elements, for A_ELEMENT.
static const char *
elementType(Type type)
{
    return( (type == TYPE_REAL)?"float":((type == TYPE_LONG)?"double":"int") );
}

// Returns the cast of the address of an integer to that of a type, which is
// nothing for an integer or a Boolean.
static const char *
addressCast(Type type)
{
    return( (type == TYPE_REAL)?"(float *)":((type == TYPE_LONG)?"(double *)":"") );
}

// Returns what the library calls a variable of a type.
static const char *
typeCode(Type type)
{
    return( (type == TYPE_REAL)?"A_REAL":((type == TYPE_LONG)?"A_REAL | A_LONG":"0") );
}

// Writes a #line, with the file's name if it is not the one before's.
static void
writeSourceLine(Writer *writerP, FILE *outP, SourcePos pos)
{
const char *textP;

    fprintf(outP, "#line %d", pos.line);
    if( !writerP->cFileP || (writerP->cFileP->index != pos.fileP->index) )
    {
        fprintf(outP, " \"");
        for( textP = pos.fileP->nameP; *textP; textP++ )
        {
            fprintf(outP, "%s%c", ((*textP == '"') || (*textP == '\\'))?"\\":"", *textP);
        }
        fputc('"', outP);
        writerP->cFileP = pos.fileP;
    }
    fputc('\n', outP);
}

// Returns a place as the library is given it for a fault, a line of the
// program, or a negative number that also has the number of an included file.
static int
faultLine(Writer *writerP, SourcePos pos)
{
int index;

    index = pos.fileP->index;
    if( !index || (index >= MAX_NAMED) || (pos.line >= NAMED_LINES) )
    {
        return( pos.line );
    }
    writerP->namesPP[index] = pos.fileP->nameP;
    writerP->compP->needs |= NEEDS_NAMES;
    return( -((index * NAMED_LINES) + pos.line) );
}

// Begins a line of C that stands for an ALGOL line.
// A #line goes before it unless the lines already agree.
static void
startLine(Writer *writerP, SourcePos pos)
{
    if( (writerP->cLine != pos.line) || (writerP->cFileP->index != pos.fileP->index) )
    {
        writeSourceLine(writerP, writerP->outP, pos);
        writerP->cLine = pos.line;
    }
    fprintf(writerP->outP, "%*s", writerP->indent * INDENT, "");
}

// Ends a line of C.
static void
endLine(Writer *writerP)
{
    fputc('\n', writerP->outP);
    if( writerP->cLine )
    {
        writerP->cLine++;
    }
}

// Writes a line of C that needs no ALGOL line, such as a brace.
static void
writeLine(Writer *writerP, const char *textP)
{
    fprintf(writerP->outP, "%*s%s", writerP->indent * INDENT, "", textP);
    endLine(writerP);
}

// Writes an opening brace and indents what follows.
static void
openBrace(Writer *writerP)
{
    writeLine(writerP, "{");
    writerP->indent++;
}

// Writes a closing brace.
static void
closeBrace(Writer *writerP)
{
    writerP->indent--;
    writeLine(writerP, "}");
}

// Returns true if the function being written has the tests of -check.
// One that a break leads to has none, since a fault prints.
static bool
testsValues(const Writer *writerP)
{
    return( writerP->optionsP->check && !writerP->unitP->inBreak );
}

// Returns true if Linux tests the result of an operation of a type.
static bool
testsResult(const Writer *writerP, Type type)
{
    return( writerP->compP->isLinux && ((type == TYPE_INTEGER) || (isRealType(type) && writerP->optionsP->check)) );
}

// Begins a call of a library function whose fault only Linux reports.
static void
openLinuxCall(Writer *writerP, const char *nameP)
{
    fprintf(writerP->outP, "%s%s(", nameP, writerP->compP->isLinux?"Line":"");
}

// Ends what openLinuxCall() began.
static void
closeLinuxCall(Writer *writerP, SourcePos pos)
{
    if( writerP->compP->isLinux )
    {
        fprintf(writerP->outP, ", %d", faultLine(writerP, pos));
    }
    fputc(')', writerP->outP);
}

// Writes a symbol's C name.
static void
writeName(FILE *outP, const Symbol *symbolP)
{
    fprintf(outP, "%s_%d", symbolP->nameP, symbolP->scopeP->number);
}

// Returns the activation of the C function being written, or NULL.
static Symbol *
currentActivation(const Writer *writerP)
{
    return( activationOf(writerP->unitP->homeP) );
}

// Writes how the activation of a procedure is reached from the C function
// being written.
static void
writePath(Writer *writerP, Symbol *procedureP)
{
Symbol *atP;

    fprintf(writerP->outP, "a_f");
    for( atP = currentActivation(writerP); atP != procedureP; atP = activationOf(ownerOf(atP)) )
    {
        fprintf(writerP->outP, "->a_upP");
    }
}

// Writes the way to a variable that a procedure owns, up to its name.
static void
writeOwner(Writer *writerP, Symbol *ownerP)
{
    if( ownerP && ownerP->unitP->hasActivation )
    {
        writePath(writerP, ownerP);
        fprintf(writerP->outP, "->");
    }
}

// Writes the C variable that holds a symbol's value, address or function.
static void
writePlace(Writer *writerP, const Symbol *symbolP)
{
    if( !symbolP->isOwn && ((symbolP->kind != SYM_FORMAT) || symbolP->isFormal)
        && !((symbolP->kind == SYM_ARRAY) && !symbolP->isFormal && (symbolP->arrayPlace == ARRAY_STATIC)) )
    {
        writeOwner(writerP, ownerOf(symbolP));
    }
    writeName(writerP->outP, symbolP);
}

// Writes the variable that holds a function's value, or with another suffix
// what goes with it.
static void
writeResult(Writer *writerP, Symbol *procedureP, const char *suffixP)
{
    writeOwner(writerP, procedureP);
    writeName(writerP->outP, procedureP);
    fprintf(writerP->outP, "%s", suffixP);
}

// Returns the file for the declaration of a variable of the function being
// written, having begun its line.
// Notes:
// - It is a field of the activation, if there is one, a static or a local.
// - inFunction puts a static inside the function, where no other sees it.
static FILE *
placeVariable(Writer *writerP, bool isStatic, bool inFunction)
{
FILE *outP;

    if( writerP->unitP->hasActivation )
    {
        fprintf(writerP->fieldsP, "%*s", INDENT, "");
        return( writerP->fieldsP );
    }
    outP = (isStatic && !inFunction)?writerP->staticsP:writerP->localsP;
    fprintf(outP, "%s", isStatic?"static ":"");
    return( outP );
}

// Writes the structure's name for a procedure's activation.
static void
writeFrame(FILE *outP, const Symbol *procedureP)
{
    fprintf(outP, "struct ");
    writeName(outP, procedureP);
    fprintf(outP, "_frame");
}

// Returns the C type of an array's descriptor, having written it if it is
// new.
static const char *
describedType(Writer *writerP, Type type, int dimensions)
{
Described *describedP;
const char *nameP;

    type = isRealType(type)?type:TYPE_INTEGER;
    nameP = arenaPrint(&writerP->compP->arena, "a_%s%d",
        (type == TYPE_REAL)?"reals":((type == TYPE_LONG)?"longs":"ints"), dimensions);
    for( describedP = writerP->describedP; describedP; describedP = describedP->nextP )
    {
        if( (describedP->type == type) && (describedP->dimensions == dimensions) )
        {
            return( nameP );
        }
    }
    describedP = arenaAlloc(&writerP->compP->arena, sizeof(Described));
    describedP->type = type;
    describedP->dimensions = dimensions;
    describedP->nextP = writerP->describedP;
    writerP->describedP = describedP;
    fprintf(writerP->typesP,
        "typedef struct %s\n{\n    %s*a_originP;\n    %s*a_firstP;\n    a_dim a_dims[%d];\n} %s;\n\n", nameP,
        cType(type), cType(type), dimensions, nameP);
    return( nameP );
}

// Lists the C parameters for a formal parameter, or the variables that hold
// it if isStored is true and returns how many there are.
// Notes:
// - An array by value is passed as the actual's descriptor and a label by
//   value perhaps as a function.
//   The procedure makes a copy of each.
static int
listParts(Writer *writerP, const Symbol *formalP, bool isStored, Part *partsP)
{
Arena *arenaP;
NameClass *classP;
int count;

    arenaP = &writerP->compP->arena;
    count = 1;
    partsP[0].suffixP = "";
    if( formalP->kind == SYM_ARRAY )
    {
        partsP[0].typeP = arenaPrint(arenaP, "%s %s", describedType(writerP, formalP->type, formalP->dimensions),
            (isStored && formalP->byValue)?"":"*");
        if( !isStored && formalP->byValue && classOf(formalP)->isMixed )
        {
            partsP[count].typeP = "int ";
            partsP[count++].suffixP = "_type";
        }
        return( count );
    }
    classP = classOf(formalP);
    if( !classP || ((formalP->kind == SYM_VARIABLE) && (formalP->byValue || (classP->form == FORM_VALUE))) )
    {
        partsP[0].typeP = cType(formalP->type);
        return( count );
    }
    if( (formalP->kind == SYM_VARIABLE) && (classP->form == FORM_ADDRESS) )
    {
        partsP[0].typeP = arenaPrint(arenaP, "%s*", cType(formalP->type));
        return( count );
    }
    if( (formalP->kind == SYM_LABEL) && ((classP->form == FORM_LABEL) || (isStored && formalP->byValue)) )
    {
        partsP[0].typeP = "a_landing *";
        partsP[count].typeP = "int ";
        partsP[count++].suffixP = "_number";
        return( count );
    }
    needClass(writerP, classP);
    partsP[0].typeP = arenaPrint(arenaP, classP->isBoxed?"const struct a_B%d *":"a_T%d ", classP->number);
    partsP[count].typeP = arenaPrint(arenaP, "struct a_C%d *", classP->number);
    partsP[count++].suffixP = "_env";
    if( (formalP->kind == SYM_VARIABLE) && (classP->form == FORM_REFERENCE) )
    {
        partsP[count].typeP = "int ";
        partsP[count++].suffixP = "_type";
    }
    return( count );
}

// Returns the C type of a procedure's value, ready for a name.
static const char *
resultType(Type type)
{
    return( (type == TYPE_NONE)?"void ":(isRealType(type)?cType(type):"int ") );
}

// Writes the C types of a formal procedure's parameters, after the first.
static void
writePrototype(Writer *writerP, FILE *outP, const NameClass *classP)
{
const Symbol *formalP;
Part parts[MAX_PARTS];
int count;
int i;

    for( formalP = classP->prototypeP?classP->prototypeP->symbolsP:NULL; formalP; formalP = formalP->nextP )
    {
        count = listParts(writerP, formalP, false, parts);
        for( i = 0; i < count; i++ )
        {
            fprintf(outP, ", %s", parts[i].typeP);
        }
    }
}

// Writes the C type of a class's functions, unless it is written.
// Notes:
// - The structure in the first parameter is never defined.
//   It makes the type differ from every other class's.
static void
needClass(Writer *writerP, NameClass *classP)
{
Buffer text;
FILE *outP;

    if( classP->isWritten )
    {
        return;
    }
    classP->isWritten = true;
    fprintf(writerP->typesP, "struct a_C%d;\n", classP->number);
    if( classP->isBoxed )
    {
        fprintf(writerP->typesP, "struct a_B%d;\n", classP->number);
    }
    // The types this one needs are written while it is held here.
    openBuffer(&text);
    outP = text.fileP;
    if( classP->isBoxed )
    {
        fprintf(outP, "struct a_B%d\n{\n    %s(*a_function)(struct a_C%d *", classP->number, resultType(classP->type),
            classP->number);
        writePrototype(writerP, outP, classP);
        fprintf(outP, ");\n};\n\n");
        closeBuffer(&text, writerP->typesP);
        return;
    }
    fprintf(outP, "typedef ");
    if( classP->kind == SYM_PROCEDURE )
    {
        fprintf(outP, "%s", resultType(classP->type));
    }
    else if( (classP->kind == SYM_VARIABLE) && (classP->form != FORM_REFERENCE) )
    {
        fprintf(outP, "%s%s", cType(classP->type), (classP->form == FORM_ADDRESS_THUNK)?"*":"");
    }
    else
    {
        fprintf(outP, "int %s", (classP->kind == SYM_VARIABLE)?"*":"");
    }
    fprintf(outP, "(*a_T%d)(struct a_C%d *", classP->number, classP->number);
    if( classP->kind == SYM_PROCEDURE )
    {
        writePrototype(writerP, outP, classP);
    }
    else if( classP->kind == SYM_SWITCH )
    {
        fprintf(outP, ", int, int");
    }
    fprintf(outP, ");\n\n");
    closeBuffer(&text, writerP->typesP);
}

// Writes the name of the C function of a unit.
static void
writeUnitName(FILE *outP, const Unit *unitP)
{
    if( unitP->kind == UNIT_THUNK )
    {
        fprintf(outP, "a_thunk%d", unitP->number);
        return;
    }
    writeName(outP, unitP->symbolP);
    if( unitP->kind == UNIT_SWITCH_ADAPTER )
    {
        fprintf(outP, "_adapter%d", unitP->number);
    }
}

// Writes the activation that a function of a class is given.
static void
writeEnvironment(Writer *writerP, const NameClass *classP, Symbol *activationP)
{
    if( !activationP )
    {
        fputc('0', writerP->outP);
        return;
    }
    fprintf(writerP->outP, "(struct a_C%d *)", classP->number);
    writePath(writerP, activationP);
}

// Writes the call of a parameter by name's function, up to the arguments
// after its first.
static void
writeNameCall(Writer *writerP, const Symbol *formalP)
{
    writePlace(writerP, formalP);
    fprintf(writerP->outP, "%s(", classOf(formalP)->isBoxed?"->a_function":"");
    writePlace(writerP, formalP);
    fprintf(writerP->outP, "_env");
}

// Returns the form of a simple variable that is a parameter by name, or
// FORM_VALUE for any other.
static PassForm
formOf(const Symbol *symbolP)
{
    return( ((symbolP->kind == SYM_VARIABLE) && isByName(symbolP))?classOf(symbolP)->form:FORM_VALUE );
}

// Returns true if the symbol is a parameter that refers to variables of both
// arithmetic types.
static bool
isMixed(const Symbol *symbolP)
{
    return( (formOf(symbolP) == FORM_REFERENCE) && classOf(symbolP)->isMixed );
}

// Writes characters as they are in a C string.
// A question mark is escaped so that no three characters are a trigraph.
static void
writeCharacters(FILE *outP, const char *textP, size_t length)
{
unsigned char c;
size_t i;

    for( i = 0; i < length; i++ )
    {
        c = (unsigned char)textP[i];
        if( (c < ' ') || (c > '~') )
        {
            fprintf(outP, "\\%03o", c);
        }
        else if( (c == '"') || (c == '\\') || (c == '?') )
        {
            fprintf(outP, "\\%c", c);
        }
        else
        {
            fputc(c, outP);
        }
    }
}

// Writes a string as C, or 0 if it is NULL.
static void
writeText(FILE *outP, const char *textP)
{
    if( !textP )
    {
        fputc('0', outP);
        return;
    }
    fputc('"', outP);
    writeCharacters(outP, textP, strlen(textP));
    fputc('"', outP);
}

// Writes a real constant with the fewest digits that give the same value.
// Notes:
// - A real is a double on Linux, a real constant is also a double there.
static void
writeReal(const Writer *writerP, FILE *outP, double value, Type type)
{
char text[40];
int digits;

    for( digits = 1; digits <= 17; digits++ )
    {
        snprintf(text, sizeof(text), "%.*g", digits, value);
        if( strtod(text, NULL) == value )
        {
            break;
        }
    }
    fprintf(outP, "%s%s%s", text, strpbrk(text, ".e")?"":".0", ((type == TYPE_LONG) || writerP->compP->isLinux)?"":"f");
}

// Writes an integer constant.
// Notes:
// - Only an octal one can have the sign bit and is then what the PDP-1 takes
//   its bits for.
//   All of them set is a minus zero, which C cannot write, but c1 keeps the
//   bits.
//   Linux has only one zero.
static void
writeInteger(const Writer *writerP, FILE *outP, long value)
{
    if( (value == 0777777) && writerP->compP->isLinux )
    {
        value = 0;
    }
    if( (value > 0377777) && (value < 0777777) )
    {
        fprintf(outP, "(-%ld)", 0777777 - value);
        return;
    }
    fprintf(outP, "%ld", value);
}

// Returns true if an expression is written as one C primary so that it
// needs no parentheses as an operand.
// A power is a call or has parentheses already and so are some others.
static bool
isPrimary(const Node *nodeP)
{
    if( (nodeP->kind == NODE_BINARY) && ((nodeP->operator == TK_POWER) || (nodeP->operator == TK_JOIN)
        || (nodeP->operator == TK_MAX) || (nodeP->operator == TK_MIN)) )
    {
        return( true );
    }
    return( (nodeP->kind != NODE_UNARY) && (nodeP->kind != NODE_BINARY) && (nodeP->kind != NODE_CONDITIONAL) );
}

// Writes an expression in parentheses unless it is a primary.
static void
writeOperand(Writer *writerP, const Node *nodeP)
{
    if( isPrimary(nodeP) )
    {
        writeExpression(writerP, nodeP);
        return;
    }
    fputc('(', writerP->outP);
    writeExpression(writerP, nodeP);
    fputc(')', writerP->outP);
}

// Writes an expression converted to a type.
// Notes:
// - Only real to integer needs it, since C truncates and ALGOL rounds.
static void
writeConverted(Writer *writerP, const Node *nodeP, Type type)
{
Constant value;
long rounded;

    if( (type != TYPE_INTEGER) || !isRealType(nodeP->type) )
    {
        writeExpression(writerP, nodeP);
        return;
    }
    value = constantValue(nodeP);
    if( isRealType(value.type) && (value.realValue > -131071.0) && (value.realValue < 131071.0) )
    {
        rounded = roundReal(value.realValue);
        fprintf(writerP->outP, "%ld", rounded);
        return;
    }
    openLinuxCall(writerP, "a_round");
    writeExpression(writerP, nodeP);
    closeLinuxCall(writerP, nodeP->pos);
}

// Writes the value of a variable with no subscript, through its address or
// its function if it is a formal parameter that has one.
// pos is where the variable is used.
static void
writeVariable(Writer *writerP, Symbol *symbolP, SourcePos pos)
{
    if( symbolP->kind == SYM_PROCEDURE )
    {
        writeResult(writerP, symbolP, "_value");
        return;
    }
    if( (symbolP->kind == SYM_FILE) && !symbolP->isFormal )
    {
        fputc('&', writerP->outP);
        if( symbolP->isStandard )
        {
            writerP->compP->usesConsole = true;
            fprintf(writerP->outP, "a_console");
            return;
        }
    }
    switch( formOf(symbolP) )
    {
    case FORM_ADDRESS:
        fprintf(writerP->outP, "(*");
        writePlace(writerP, symbolP);
        fputc(')', writerP->outP);
        break;
    case FORM_VALUE_THUNK:
        writeNameCall(writerP, symbolP);
        fputc(')', writerP->outP);
        break;
    case FORM_ADDRESS_THUNK:
        fprintf(writerP->outP, "(*");
        writeNameCall(writerP, symbolP);
        fprintf(writerP->outP, "))");
        break;
    case FORM_REFERENCE:
        if( isMixed(symbolP) )
        {
            openLinuxCall(writerP, isRealType(symbolP->type)?"a_loadReal":"a_loadInteger");
            writeNameCall(writerP, symbolP);
            fprintf(writerP->outP, "), ");
            writePlace(writerP, symbolP);
            fprintf(writerP->outP, "_type");
            closeLinuxCall(writerP, pos);
            break;
        }
        fprintf(writerP->outP, "(*%s", addressCast(symbolP->type));
        writeNameCall(writerP, symbolP);
        fprintf(writerP->outP, "))");
        break;
    default:
        writePlace(writerP, symbolP);
        break;
    }
}

// Returns the number of a new temporary for a value that is tested.
static int
newCheck(Writer *writerP)
{
    if( ++writerP->checks > writerP->maxChecks )
    {
        writerP->maxChecks = writerP->checks;
        fprintf(writerP->localsP, "int a_t%d;\n", writerP->checks);
    }
    return( writerP->checks );
}

// Writes a bound of an array's subscript, isUpper telling which.
static void
writeBound(Writer *writerP, const Symbol *arrayP, int subscript, bool isUpper)
{
    if( arrayP->shapeP )
    {
        fprintf(writerP->outP, "%ld", isUpper?arrayP->shapeP->uppersP[subscript]:arrayP->shapeP->lowersP[subscript]);
        return;
    }
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, "%sa_dims[%d].%s", isByName(arrayP)?"->":".", subscript, isUpper?"a_upper":"a_lower");
}

// Writes one subscript as an operand, tested against its bounds if asked for.
static void
writeSubscript(Writer *writerP, const Node *nodeP, const Symbol *arrayP, int subscript)
{
const ArrayShape *shapeP;
Constant value;
int temporary;

    shapeP = arrayP->shapeP;
    value = constantValue(nodeP);
    if( !testsValues(writerP) || (shapeP && (value.type == TYPE_INTEGER)
        && (value.intValue >= shapeP->lowersP[subscript]) && (value.intValue <= shapeP->uppersP[subscript])) )
    {
        if( nodeP->type == TYPE_INTEGER )
        {
            writeOperand(writerP, nodeP);
        }
        else
        {
            writeConverted(writerP, nodeP, TYPE_INTEGER);
        }
        return;
    }
    temporary = newCheck(writerP);
    fprintf(writerP->outP, "((((a_t%d = ", temporary);
    writeConverted(writerP, nodeP, TYPE_INTEGER);
    fprintf(writerP->outP, ") < ");
    writeBound(writerP, arrayP, subscript, false);
    fprintf(writerP->outP, ") || (a_t%d > ", temporary);
    writeBound(writerP, arrayP, subscript, true);
    fprintf(writerP->outP, "))?a_subscript(a_t%d, %d):a_t%d)", temporary, faultLine(writerP, nodeP->pos), temporary);
}

// Writes the address from which an array's elements are counted.
// Notes:
// - It is where the element with all subscripts 0 is, or would be, so it can
//   be outside the array.
//   For a C array c1 makes it into one address.
static void
writeOrigin(Writer *writerP, const Symbol *arrayP)
{
long origin;

    if( arrayP->isFormal || (arrayP->arrayPlace == ARRAY_DESCRIBED) )
    {
        writePlace(writerP, arrayP);
        fprintf(writerP->outP, "%sa_originP", isByName(arrayP)?"->":".");
        return;
    }
    origin = arrayP->shapeP->fromLower?0:arrayP->shapeP->origin;
    if( (arrayP->arrayPlace == ARRAY_POINTER) || !origin )
    {
        writePlace(writerP, arrayP);
        return;
    }
    fputc('(', writerP->outP);
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, " %c %ld)", (origin > 0)?'-':'+', labs(origin));
}

// Writes an element of an array.
static void
writeElement(Writer *writerP, const Node *nodeP)
{
const Symbol *arrayP;
const ArrayShape *shapeP;
const Node *kidP;
bool isLast;
bool fromLower;
int i;

    arrayP = nodeP->symbolP;
    shapeP = arrayP->shapeP;
    fromLower = shapeP && shapeP->fromLower;
    writeOrigin(writerP, arrayP);
    fputc('[', writerP->outP);
    i = 0;
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        isLast = shapeP?(shapeP->stridesP[i] == 1):!kidP->nextP;
        fprintf(writerP->outP, "%s%s%s", i?" + ":"", isLast?"":"(", fromLower?"(":"");
        writeSubscript(writerP, kidP, arrayP, i);
        if( fromLower )
        {
            fprintf(writerP->outP, " %c %ld)", (shapeP->lowersP[i] < 0)?'+':'-', labs(shapeP->lowersP[i]));
        }
        if( !isLast && shapeP )
        {
            fprintf(writerP->outP, " * %ld)", shapeP->stridesP[i]);
        }
        else if( !isLast )
        {
            fprintf(writerP->outP, " * ");
            writePlace(writerP, arrayP);
            fprintf(writerP->outP, "%sa_dims[%d].a_step)", isByName(arrayP)?"->":".", i);
        }
        i++;
    }
    fputc(']', writerP->outP);
}

// Writes the address of a variable, with or without subscripts.
static void
writeAddress(Writer *writerP, const Node *nodeP)
{
    if( nodeP->symbolP->isVolatile )
    {
        fprintf(writerP->outP, "(%s*)", cType(nodeP->symbolP->type));
    }
    if( nodeP->kind == NODE_SUBSCRIPT )
    {
        fputc('&', writerP->outP);
        writeElement(writerP, nodeP);
        return;
    }
    switch( formOf(nodeP->symbolP) )
    {
    case FORM_ADDRESS:
        writePlace(writerP, nodeP->symbolP);
        break;
    case FORM_ADDRESS_THUNK:
    case FORM_REFERENCE:
        writeNameCall(writerP, nodeP->symbolP);
        fputc(')', writerP->outP);
        break;
    default:
        fputc('&', writerP->outP);
        writePlace(writerP, nodeP->symbolP);
        break;
    }
}

// Writes the address of an actual parameter for a formal that is passed as
// an address.
static void
writeActualAddress(Writer *writerP, const Node *nodeP, Type type)
{
Constant value;

    if( nodeP->kind == NODE_NAME )
    {
        writeAddress(writerP, nodeP);
        return;
    }
    // The procedure never assigns to it, one static serves every call.
    value = constantValue(nodeP);
    writerP->constants++;
    fprintf(writerP->staticsP, "static %sa_k%d = ", cType(type), writerP->constants);
    if( isRealType(type) )
    {
        writeReal(writerP, writerP->staticsP, value.realValue, type);
    }
    else
    {
        fprintf(writerP->staticsP, "%ld",
            isRealType(value.type)?roundReal(value.realValue):value.intValue);
    }
    fprintf(writerP->staticsP, ";\n");
    fprintf(writerP->outP, "&a_k%d", writerP->constants);
}

// Writes what a reference says of its actual parameter.
static void
writeTypeCode(Writer *writerP, const Node *nodeP, Type type)
{
    if( !isVariableNode(nodeP) )
    {
        // Its function converts it to the formal's type.
        fprintf(writerP->outP, "A_VALUE | %s", typeCode(type));
    }
    else if( (nodeP->kind == NODE_NAME) && (formOf(nodeP->symbolP) == FORM_REFERENCE) )
    {
        writePlace(writerP, nodeP->symbolP);
        fprintf(writerP->outP, "_type%s", (nodeP->type == TYPE_INTEGER)?" | A_ROUNDED":"");
    }
    else
    {
        fprintf(writerP->outP, "%s", typeCode(nodeP->type));
    }
}

// Writes the function passed for an actual parameter and the activation the
// function needs.
static void
writePassed(Writer *writerP, const Unit *unitP)
{
const NameClass *classP;
Symbol *homeP;

    classP = unitP->classP;
    needClass(writerP, unitP->classP);
    fprintf(writerP->outP, "%s", classP->isBoxed?"&a_box_":"");
    writeUnitName(writerP->outP, unitP);
    fprintf(writerP->outP, ", ");
    homeP = (unitP->kind == UNIT_ADAPTER)?ownerOf(unitP->symbolP):unitP->homeP;
    writeEnvironment(writerP, classP, activationOf(homeP));
}

// Writes the address of the descriptor of an array that is passed.
static void
writeDescriptor(Writer *writerP, const Symbol *arrayP)
{
    if( isByName(arrayP) )
    {
        writePlace(writerP, arrayP);
        return;
    }
    fputc('&', writerP->outP);
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, "%s", (arrayP->arrayPlace == ARRAY_STATIC)?"_array":"");
}

// Writes the address of a procedure's landing, the program's if it is NULL.
static void
writeLanding(Writer *writerP, Symbol *procedureP)
{
    fputc('&', writerP->outP);
    if( procedureP && procedureP->unitP->hasActivation )
    {
        writeOwner(writerP, procedureP);
        fprintf(writerP->outP, "a_land");
        return;
    }
    fprintf(writerP->outP, "a_land_");
    if( procedureP )
    {
        writeName(writerP->outP, procedureP);
        return;
    }
    fprintf(writerP->outP, "main");
}

// Writes an actual label's landing and number.
static void
writeLabelActual(Writer *writerP, const Symbol *labelP)
{
    if( labelP->isFormal )
    {
        writePlace(writerP, labelP);
        fprintf(writerP->outP, ", ");
        writePlace(writerP, labelP);
        fprintf(writerP->outP, "_number");
        return;
    }
    writeLanding(writerP, ownerOf(labelP));
    fprintf(writerP->outP, ", %d", labelP->number);
}

// Writes an actual parameter in the form its formal has, as one C argument
// or more.
static void
writeActual(Writer *writerP, const Node *nodeP, const Symbol *formalP)
{
Part parts[MAX_PARTS];
int count;
int i;

    if( isPassedOn(nodeP, formalP) )
    {
        count = listParts(writerP, formalP, false, parts);
        for( i = 0; i < count; i++ )
        {
            fprintf(writerP->outP, "%s", i?", ":"");
            writePlace(writerP, nodeP->symbolP);
            fprintf(writerP->outP, "%s", parts[i].suffixP);
        }
    }
    else if( nodeP->unitP )
    {
        writePassed(writerP, nodeP->unitP);
        if( formOf(formalP) == FORM_REFERENCE )
        {
            fprintf(writerP->outP, ", ");
            writeTypeCode(writerP, nodeP, formalP->type);
        }
    }
    else if( formalP->kind == SYM_ARRAY )
    {
        if( formalP->byValue && classOf(formalP)->isMixed )
        {
            fprintf(writerP->outP, "(%s *)", describedType(writerP, formalP->type, formalP->dimensions));
            writeDescriptor(writerP, nodeP->symbolP);
            fprintf(writerP->outP, ", %s", typeCode(nodeP->type));
            return;
        }
        writeDescriptor(writerP, nodeP->symbolP);
    }
    else if( formalP->kind == SYM_LABEL )
    {
        writeLabelActual(writerP, nodeP->symbolP);
    }
    else if( formOf(formalP) == FORM_ADDRESS )
    {
        writeActualAddress(writerP, nodeP, formalP->type);
    }
    else
    {
        writeConverted(writerP, nodeP, formalP->type);
    }
}

// Returns how a standard procedure is called.
static const StandardCall *
findStandard(const Symbol *symbolP)
{
size_t i;

    for( i = 0; strcmp(standardCalls[i].nameP, symbolP->nameP); i++ )
    {
    }
    return( &standardCalls[i] );
}

// Returns true if -channel gives a channel to the console and not to a device.
static bool
isConsole(const GivenChannel *givenP)
{
    return( !strcmp(givenP->fileNameP, CONSOLE_NAME) );
}

// Returns what -channel gives a channel to, or NULL if it does not name it.
static const GivenChannel *
findGiven(const Writer *writerP, long number)
{
int i;

    for( i = 0; i < writerP->optionsP->channelCount; i++ )
    {
        if( writerP->optionsP->channelsP[i].number == number )
        {
            return( &writerP->optionsP->channelsP[i] );
        }
    }
    return( NULL );
}

// Notes that a call of a standard procedure may use the console.
// Those that take a channel are named for "in" or "out" and only a constant
// channel is known not to be the console.
static void
noteConsole(Writer *writerP, const StandardCall *callP, const Node *nodeP)
{
Constant channel;
const GivenChannel *givenP;
bool isStandard;

    if( strncmp(callP->cNameP, "a_in", 4) && strncmp(callP->cNameP, "a_out", 5) )
    {
        return;
    }
    channel = constantValue(nodeP->kidP);
    if( channel.type != TYPE_INTEGER )
    {
        writerP->compP->usesConsole = true;
        return;
    }
    givenP = findGiven(writerP, channel.intValue);
    isStandard = (channel.intValue == 0) || (channel.intValue == 1);
    if( givenP?isConsole(givenP):isStandard )
    {
        writerP->compP->usesConsole = true;
    }
    else if( isStandard )
    {
        writerP->usesMoved = true;
    }
}

// Writes a call of a standard procedure, up to but not including the actual
// that lastP is, which is NULL to write them all.
static void
writeStandard(Writer *writerP, const Node *nodeP, const Node *lastP)
{
const StandardCall *callP;
const Symbol *formalP;
const Node *kidP;
const char *nameP;
const char *commaP;
bool faultsOnLinux;

    callP = findStandard(nodeP->symbolP);
    nameP = callP->cNameP;
    if( !strcmp(callP->nameP, "channel") )
    {
        writerP->compP->needs |= NEEDS_CHANNELS | NEEDS_FILES;
        writerP->setsChannels = true;
    }
    noteConsole(writerP, callP, nodeP);
    if( !strcmp(callP->nameP, "outreal") && (nodeP->lastKidP->type == TYPE_LONG) )
    {
        nameP = "a_outlong";
    }
    if( callP->isConstant )
    {
        fprintf(writerP->outP, "%s", nameP);
        return;
    }
    formalP = nodeP->symbolP->formalsP->symbolsP;
    faultsOnLinux = callP->faultsOnLinux;
    if( callP->integerP && (nodeP->kidP->type == TYPE_INTEGER) )
    {
        nameP = callP->integerP;
        faultsOnLinux = false;
    }
    if( faultsOnLinux )
    {
        openLinuxCall(writerP, nameP);
    }
    else
    {
        fprintf(writerP->outP, "%s(", nameP);
    }
    commaP = "";
    for( kidP = nodeP->kidP; kidP != lastP; kidP = kidP->nextP )
    {
        fprintf(writerP->outP, "%s", commaP);
        writeConverted(writerP, kidP, formalP->type);
        commaP = ", ";
        formalP = formalP->nextP;
    }
    if( callP->takesLine )
    {
        fprintf(writerP->outP, "%s%d", commaP, faultLine(writerP, nodeP->pos));
    }
    if( faultsOnLinux )
    {
        closeLinuxCall(writerP, nodeP->pos);
        return;
    }
    fputc(')', writerP->outP);
}

// Writes the address of an array's first element, for C.
static void
writeFirstElement(Writer *writerP, const Symbol *arrayP)
{
    if( arrayP->isFormal || (arrayP->arrayPlace == ARRAY_DESCRIBED) )
    {
        writePlace(writerP, arrayP);
        fprintf(writerP->outP, "%sa_firstP", isByName(arrayP)?"->":".");
        return;
    }
    if( arrayP->isVolatile )
    {
        fprintf(writerP->outP, "(%s*)", cType(arrayP->type));
    }
    writePlace(writerP, arrayP);
    if( (arrayP->arrayPlace == ARRAY_POINTER) && !arrayP->shapeP->fromLower && arrayP->shapeP->origin )
    {
        fprintf(writerP->outP, " + %ld", arrayP->shapeP->origin);
    }
}

// Writes a call of an external procedure.
// isValue says that its value is used.
// Notes:
// - C's true can be any number except 0 and an ALGOL Boolean's only 1.
//   A macro can give any arithmetic type.
static void
writeExternalCall(Writer *writerP, const Node *nodeP, bool isValue)
{
const Symbol *procedureP;
const Symbol *formalP;
const Node *kidP;

    procedureP = nodeP->symbolP;
    if( isValue )
    {
        fprintf(writerP->outP, (procedureP->type == TYPE_BOOLEAN)?"(":"((%.*s)",
            (int)strlen(cType(procedureP->type)) - 1, cType(procedureP->type));
    }
    fprintf(writerP->outP, "%s(", procedureP->cNameP);
    formalP = firstFormal(procedureP);
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( formalP->byAddress )
        {
            writeTarget(writerP, kidP);
        }
        else if( formalP->kind == SYM_ARRAY )
        {
            writeFirstElement(writerP, kidP->symbolP);
        }
        else
        {
            writeConverted(writerP, kidP, formalP->type);
        }
        fprintf(writerP->outP, "%s", kidP->nextP?", ":"");
        formalP = formalP->nextP;
    }
    fprintf(writerP->outP, ")%s", isValue?((procedureP->type == TYPE_BOOLEAN)?" != 0)":")"):"");
}

// Writes a call of a function or a procedure.
static void
writeCall(Writer *writerP, const Node *nodeP)
{
Symbol *procedureP;
Symbol *outerP;
const Symbol *formalP;
const Node *kidP;
const char *commaP;

    procedureP = nodeP->symbolP;
    if( procedureP->isStandard )
    {
        writeStandard(writerP, nodeP, NULL);
        return;
    }
    if( procedureP->cNameP )
    {
        writeExternalCall(writerP, nodeP, procedureP->type != TYPE_NONE);
        return;
    }
    commaP = "";
    if( procedureP->isFormal )
    {
        writeNameCall(writerP, procedureP);
        commaP = ", ";
    }
    else
    {
        writeName(writerP->outP, procedureP);
        fputc('(', writerP->outP);
        if( (outerP = activationOf(ownerOf(procedureP))) )
        {
            writePath(writerP, outerP);
            commaP = ", ";
        }
    }
    formalP = firstFormal(procedureP);
    for( kidP = nodeP->kidP; kidP && formalP; kidP = kidP->nextP )
    {
        fprintf(writerP->outP, "%s", commaP);
        writeActual(writerP, kidP, formalP);
        commaP = ", ";
        formalP = formalP->nextP;
    }
    fputc(')', writerP->outP);
}

// Returns true if an operand can be written twice, since nothing is called to
// find it.
// Notes:
// - A formal by name can call a function each time it is read and its actual
//   can change something.
static bool
canRepeat(const Node *nodeP)
{
PassForm form;

    if( nodeP->kind != NODE_NAME )
    {
        return( (nodeP->kind == NODE_INTEGER) || (nodeP->kind == NODE_REAL) );
    }
    form = formOf(nodeP->symbolP);
    return( (form == FORM_VALUE) || (form == FORM_ADDRESS) );
}

// Writes a power.
// Notes:
// - A square or a cube is a multiplication, by a function that finds the
//   operand once if it cannot be written twice.
// - Where Linux tests the result, the library finds every power, since it tests
//   each multiplication.
static void
writePower(Writer *writerP, const Node *nodeP)
{
const Node *baseP;
const Node *exponentP;
Constant value;
bool isInteger;

    baseP = nodeP->kidP;
    exponentP = nodeP->lastKidP;
    isInteger = (nodeP->type == TYPE_INTEGER);
    value = constantValue(exponentP);
    if( (value.type == TYPE_INTEGER) && ((value.intValue == 2) || (value.intValue == 3))
        && !testsResult(writerP, nodeP->type) )
    {
        if( !canRepeat(baseP) )
        {
            fprintf(writerP->outP, "a_%s%s(", isInteger?"i":"r", (value.intValue == 2)?"square":"cube");
            writeExpression(writerP, baseP);
            fputc(')', writerP->outP);
            return;
        }
        fputc('(', writerP->outP);
        writeExpression(writerP, baseP);
        fprintf(writerP->outP, " * ");
        writeExpression(writerP, baseP);
        if( value.intValue == 3 )
        {
            fprintf(writerP->outP, " * ");
            writeExpression(writerP, baseP);
        }
        fputc(')', writerP->outP);
        return;
    }
    fprintf(writerP->outP, "a_%s(", isInteger?"ipower":((exponentP->type == TYPE_INTEGER)?"npower":"rpower"));
    writeExpression(writerP, baseP);
    fprintf(writerP->outP, ", ");
    writeExpression(writerP, exponentP);
    fprintf(writerP->outP, ", %d)", faultLine(writerP, nodeP->pos));
}

// Writes a field of a word at another place in a word that is otherwise 0.
// Notes:
// - from is the leftmost bit of the field in the word, to is where that bit goes.
// - wordP is NULL for the word in the integer temporary.
static void
writeField(Writer *writerP, const Node *wordP, int from, int to, int bits)
{
unsigned mask;

    mask = ((1u << bits) - 1) << (from + 1 - bits);
    fprintf(writerP->outP, "((A_BITS(");
    if( wordP )
    {
        writeExpression(writerP, wordP);
    }
    else
    {
        fprintf(writerP->outP, "%s", valueNames[POINTER_INTEGER]);
    }
    fprintf(writerP->outP, ") & 0%o)", mask);
    if( from != to )
    {
        fprintf(writerP->outP, " %s %d", (from > to)?">>":"<<", abs(from - to));
    }
    fputc(')', writerP->outP);
}

// Returns the bits of a word that are not in a field, as a mask.
static unsigned
outsideField(int first, int bits)
{
    return( 0777777 & ~(((1u << bits) - 1) << (first + 1 - bits)) );
}

// Returns the C operator for an ALGOL one.
// The operands of "and" and "or" are both evaluated when the right one can
// change something.
static const char *
cOperator(const Node *nodeP)
{
    switch( nodeP->operator )
    {
    case TK_PLUS:
        return( "+" );
    case TK_MINUS:
        return( "-" );
    case TK_TIMES:
        return( "*" );
    case TK_SLASH:
    case TK_DIV:
        return( "/" );
    case TK_MOD:
        return( "%" );
    case TK_LESS:
        return( "<" );
    case TK_LEQ:
        return( "<=" );
    case TK_GEQ:
        return( ">=" );
    case TK_GREATER:
        return( ">" );
    case TK_NEQ:
        return( "!=" );
    case TK_AND:
        return( hasEffects(nodeP->lastKidP)?"&":"&&" );
    case TK_OR:
    case TK_IMP:
        return( hasEffects(nodeP->lastKidP)?"|":"||" );
    default:
        return( "==" );
    }
}

// Returns true if the left operand needs no parentheses, because C reads the
// row of operators from the left as ALGOL does.
static bool
continuesRow(const Node *nodeP)
{
const Node *leftP;

    leftP = nodeP->kidP;
    if( leftP->kind != NODE_BINARY )
    {
        return( false );
    }
    switch( nodeP->operator )
    {
    case TK_PLUS:
    case TK_MINUS:
        return( (leftP->operator == TK_PLUS) || (leftP->operator == TK_MINUS) );
    case TK_TIMES:
        return( leftP->operator == TK_TIMES );
    case TK_AND:
    case TK_OR:
        return( (leftP->operator == nodeP->operator) && !hasEffects(nodeP->lastKidP)
            && !hasEffects(leftP->lastKidP) );
    default:
        return( false );
    }
}

// Returns the macro with which Linux does an operation and tests the result,
// NULL if the operation is written with a C operator.
static const char *
testedOperation(const Writer *writerP, TokenKind operator, Type type)
{
bool isReal;

    if( !testsResult(writerP, type) )
    {
        return( NULL );
    }
    isReal = isRealType(type);
    switch( operator )
    {
    case TK_PLUS:
        return( isReal?"A_RADD":"A_ADD" );
    case TK_MINUS:
        return( isReal?"A_RSUB":"A_SUB" );
    case TK_TIMES:
        return( isReal?"A_RMUL":"A_MUL" );
    case TK_SLASH:
        return( "A_RDIV" );
    case TK_DIV:
        return( "A_DIV" );
    case TK_MOD:
        return( "A_MOD" );
    default:
        return( NULL );
    }
}

// Writes an operation with two operands.
static void
writeBinary(Writer *writerP, const Node *nodeP)
{
const char *nameP;

    if( nodeP->operator == TK_POWER )
    {
        writePower(writerP, nodeP);
        return;
    }
    if( nodeP->operator == TK_JOIN )
    {
        fprintf(writerP->outP, "A_INT((A_BITS(");
        writeExpression(writerP, nodeP->kidP);
        fprintf(writerP->outP, ") & 0%o) | ", outsideField(nodeP->first, nodeP->bits));
        writeField(writerP, nodeP->lastKidP, nodeP->from, nodeP->first, nodeP->bits);
        fputc(')', writerP->outP);
        return;
    }
    if( (nodeP->operator == TK_MAX) || (nodeP->operator == TK_MIN) )
    {
        // A function, so that each is evaluated once.
        fprintf(writerP->outP, "a_%s%s(", (nodeP->type == TYPE_INTEGER)?"i":"", (nodeP->operator == TK_MAX)?"max":"min");
        writeExpression(writerP, nodeP->kidP);
        fprintf(writerP->outP, ", ");
        writeExpression(writerP, nodeP->lastKidP);
        fputc(')', writerP->outP);
        return;
    }
    if( (nameP = testedOperation(writerP, nodeP->operator, nodeP->type)) )
    {
        fprintf(writerP->outP, "%s(", nameP);
        writeExpression(writerP, nodeP->kidP);
        fprintf(writerP->outP, ", ");
        writeExpression(writerP, nodeP->lastKidP);
        fprintf(writerP->outP, ", %d)", faultLine(writerP, nodeP->pos));
        return;
    }
    if( nodeP->operator == TK_IMP )
    {
        fputc('!', writerP->outP);
    }
    else if( (nodeP->operator == TK_SLASH) && (nodeP->kidP->type == TYPE_INTEGER)
        && (nodeP->lastKidP->type == TYPE_INTEGER) )
    {
        fprintf(writerP->outP, "(%s)", elementType(nodeP->type));
    }
    if( continuesRow(nodeP) )
    {
        writeExpression(writerP, nodeP->kidP);
    }
    else
    {
        writeOperand(writerP, nodeP->kidP);
    }
    fprintf(writerP->outP, " %s ", cOperator(nodeP));
    writeOperand(writerP, nodeP->lastKidP);
}

// Writes an expression, not in parentheses.
static void
writeExpression(Writer *writerP, const Node *nodeP)
{
    switch( nodeP->kind )
    {
    case NODE_INTEGER:
        writeInteger(writerP, writerP->outP, nodeP->intValue);
        break;
    case NODE_BOOLEAN:
        fprintf(writerP->outP, "%ld", nodeP->intValue);
        break;
    case NODE_REAL:
        writeReal(writerP, writerP->outP, nodeP->realValue, nodeP->type);
        break;
    case NODE_STRING:
        // No character of a string is a zero.
        writeText(writerP->outP, nodeP->stringP);
        break;
    case NODE_NAME:
        writeVariable(writerP, nodeP->symbolP, nodeP->pos);
        break;
    case NODE_SUBSCRIPT:
        writeElement(writerP, nodeP);
        break;
    case NODE_CALL:
        writeCall(writerP, nodeP);
        break;
    case NODE_UNARY:
        if( nodeP->operator != TK_PLUS )
        {
            fputc((nodeP->operator == TK_NOT)?'!':'-', writerP->outP);
        }
        writeOperand(writerP, nodeP->kidP);
        break;
    case NODE_BINARY:
        writeBinary(writerP, nodeP);
        break;
    case NODE_CONDITIONAL:
        writeOperand(writerP, nodeP->kidP);
        fputc('?', writerP->outP);
        writeOperand(writerP, nodeP->kidP->nextP);
        fputc(':', writerP->outP);
        writeOperand(writerP, nodeP->lastKidP);
        break;
    case NODE_SLICE:
        fprintf(writerP->outP, "A_INT(");
        writeField(writerP, nodeP->kidP, nodeP->first, nodeP->bits - 1, nodeP->bits);
        fputc(')', writerP->outP);
        break;
    case NODE_SETTING:
        writeSetting(writerP, nodeP);
        break;
    default:
        break;
    }
}

// Begins a statement, whose temporaries can be those of the one before.
static void
startStatement(Writer *writerP)
{
    writerP->checks = 0;
    memset(writerP->pointers, 0, sizeof(writerP->pointers));
}

// Returns the variable a destination is, or has the bits of.
static const Node *
wordOf(const Node *nodeP)
{
    return( (nodeP->kind == NODE_SLICE)?nodeP->kidP:nodeP );
}

// Returns true if a destination is reached through an address that must be
// worked out so that it matters when that is done.
static bool
isComputed(const Node *nodeP)
{
    nodeP = wordOf(nodeP);
    return( (nodeP->kind == NODE_SUBSCRIPT) || (formOf(nodeP->symbolP) == FORM_ADDRESS_THUNK)
        || (formOf(nodeP->symbolP) == FORM_REFERENCE) );
}

// Returns the kind of a value of a type.
static PointerKind
valueKind(Type type)
{
    return( (type == TYPE_REAL)?POINTER_REAL:((type == TYPE_LONG)?POINTER_LONG:POINTER_INTEGER) );
}

// Returns what the address of a variable is of.
static PointerKind
pointerKind(const Node *nodeP)
{
    nodeP = wordOf(nodeP);
    if( (nodeP->kind == NODE_NAME) && isMixed(nodeP->symbolP) )
    {
        return( POINTER_MIXED );
    }
    return( valueKind(nodeP->type) );
}

// Writes the address of a variable that is assigned to.
// One that is an expression, by a reference, is a fault, but a mixed one's
// is found when it is stored in.
static void
writeTarget(Writer *writerP, const Node *nodeP)
{
    if( (nodeP->kind == NODE_NAME) && (formOf(nodeP->symbolP) == FORM_REFERENCE) && !isMixed(nodeP->symbolP) )
    {
        fprintf(writerP->outP, "%sa_variable(", addressCast(nodeP->type));
        writeAddress(writerP, nodeP);
        fprintf(writerP->outP, ", ");
        writePlace(writerP, nodeP->symbolP);
        fprintf(writerP->outP, "_type, %d)", faultLine(writerP, nodeP->pos));
        return;
    }
    writeAddress(writerP, nodeP);
}

// Takes the address of a destination before anything else of its statement
// is evaluated and returns the number of the temporary that holds it.
static int
writePointer(Writer *writerP, const Node *nodeP)
{
PointerKind kind;
int number;

    nodeP = wordOf(nodeP);
    kind = pointerKind(nodeP);
    number = ++writerP->pointers[kind];
    if( number > writerP->maxPointers[kind] )
    {
        writerP->maxPointers[kind] = number;
        fprintf(writerP->localsP, "%s*%s%d;\n", (kind == POINTER_MIXED)?"int ":cType(nodeP->type), pointerNames[kind], number);
    }
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "%s%d = ", pointerNames[kind], number);
    writeTarget(writerP, nodeP);
    fputc(';', writerP->outP);
    endLine(writerP);
    return( number );
}

// Begins an assignment to a variable, up to the value.
// pointer is the number of the temporary with its address, or 0.
static void
openStore(Writer *writerP, const Node *nodeP, int pointer)
{
    if( pointerKind(nodeP) == POINTER_MIXED )
    {
        fprintf(writerP->outP, "a_store%s(", isRealType(nodeP->type)?"Real":"Integer");
        if( pointer )
        {
            fprintf(writerP->outP, "%s%d", pointerNames[POINTER_MIXED], pointer);
        }
        else
        {
            writeAddress(writerP, nodeP);
        }
        fprintf(writerP->outP, ", ");
        writePlace(writerP, nodeP->symbolP);
        fprintf(writerP->outP, "_type, ");
        return;
    }
    if( pointer )
    {
        fprintf(writerP->outP, "*%s%d", pointerNames[pointerKind(nodeP)], pointer);
    }
    else if( nodeP->kind == NODE_SUBSCRIPT )
    {
        writeElement(writerP, nodeP);
    }
    else if( formOf(nodeP->symbolP) == FORM_REFERENCE )
    {
        fputc('*', writerP->outP);
        writeTarget(writerP, nodeP);
    }
    else
    {
        writeVariable(writerP, nodeP->symbolP, nodeP->pos);
    }
    fprintf(writerP->outP, " = ");
}

// Ends what openStore() began.
static void
closeStore(Writer *writerP, const Node *nodeP)
{
    if( pointerKind(nodeP) == POINTER_MIXED )
    {
        fprintf(writerP->outP, ", %d)", faultLine(writerP, nodeP->pos));
    }
}

// Notes under -check that a function's name has been given a value.
static void
writeValueNote(Writer *writerP, const Node *nodeP)
{
    if( testsValues(writerP) && nodeP->symbolP && (nodeP->symbolP->kind == SYM_PROCEDURE) )
    {
        startLine(writerP, nodeP->pos);
        writeResult(writerP, nodeP->symbolP, "_set");
        fprintf(writerP->outP, " = 1;");
        endLine(writerP);
    }
}

// Declares the temporary for a value of a type unless the function has it and
// returns its name.
static const char *
needValue(Writer *writerP, Type type)
{
PointerKind kind;

    kind = valueKind(type);
    if( !writerP->hasValue[kind] )
    {
        writerP->hasValue[kind] = true;
        fprintf(writerP->localsP, "%s%s;\n", cType(type), valueNames[kind]);
    }
    return( valueNames[kind] );
}

// Writes the value a variable has, through the temporary with its address if
// pointer is not 0.
static void
writeHeld(Writer *writerP, const Node *nodeP, int pointer)
{
    if( !pointer )
    {
        writeExpression(writerP, nodeP);
        return;
    }
    if( pointerKind(nodeP) == POINTER_MIXED )
    {
        openLinuxCall(writerP, "a_loadInteger");
        fprintf(writerP->outP, "%s%d, ", pointerNames[POINTER_MIXED], pointer);
        writePlace(writerP, nodeP->symbolP);
        fprintf(writerP->outP, "_type");
        closeLinuxCall(writerP, nodeP->pos);
        return;
    }
    fprintf(writerP->outP, "*%s%d", pointerNames[pointerKind(nodeP)], pointer);
}

// Writes the assignment of some bits of a word.
// Their value is in valueP, or in the integer temporary if that is NULL.
static void
writeSliceStore(Writer *writerP, const Node *sliceP, const Node *valueP, int pointer)
{
    openStore(writerP, sliceP->kidP, pointer);
    fprintf(writerP->outP, "A_INT((A_BITS(");
    writeHeld(writerP, sliceP->kidP, pointer);
    fprintf(writerP->outP, ") & 0%o) | ", outsideField(sliceP->first, sliceP->bits));
    writeField(writerP, valueP, sliceP->bits - 1, sliceP->first, sliceP->bits);
    fputc(')', writerP->outP);
    closeStore(writerP, sliceP->kidP);
}

// Writes the assignments of one value to several variables, some of them
// parameters that refer to variables of both types, or bits of a word.
static void
writeSeparately(Writer *writerP, const Node *nodeP)
{
const Node *kidP;
const char *nameP;
int pointers[POINTER_KINDS] = { 0 };
int pointer;

    nameP = needValue(writerP, nodeP->kidP->type);
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "%s = ", nameP);
    writeConverted(writerP, nodeP->lastKidP, nodeP->kidP->type);
    fputc(';', writerP->outP);
    endLine(writerP);
    for( kidP = nodeP->kidP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
    {
        startLine(writerP, nodeP->pos);
        pointer = isComputed(kidP)?++pointers[pointerKind(kidP)]:0;
        if( kidP->kind == NODE_SLICE )
        {
            writeSliceStore(writerP, kidP, NULL, pointer);
        }
        else
        {
            openStore(writerP, kidP, pointer);
            fprintf(writerP->outP, "%s", nameP);
            closeStore(writerP, kidP);
        }
        fputc(';', writerP->outP);
        endLine(writerP);
    }
}

// Writes an assignment within an expression.
static void
writeSetting(Writer *writerP, const Node *nodeP)
{
const Node *variableP;

    variableP = nodeP->kidP;
    fputc('(', writerP->outP);
    if( testsValues(writerP) && (variableP->kind == NODE_NAME) && (variableP->symbolP->kind == SYM_PROCEDURE) )
    {
        writeResult(writerP, variableP->symbolP, "_set");
        fprintf(writerP->outP, " = 1, ");
    }
    openStore(writerP, variableP, 0);
    writeConverted(writerP, nodeP->lastKidP, variableP->type);
    closeStore(writerP, variableP);
    fputc(')', writerP->outP);
}

// Returns true if a later destination of an assignment is the same variable.
static bool
isRepeated(const Node *nodeP, const Node *assignP)
{
const Node *kidP;

    if( (nodeP->kind != NODE_NAME) || isComputed(nodeP) )
    {
        return( false );
    }
    for( kidP = nodeP->nextP; kidP != assignP->lastKidP; kidP = kidP->nextP )
    {
        if( (kidP->kind == NODE_NAME) && (kidP->symbolP == nodeP->symbolP) )
        {
            return( true );
        }
    }
    return( false );
}

// Returns true if an expression is a call of a recursive procedure, or is a
// conditional expression that can give the value of such a call.
// c1 makes no jump of a call whose value it converts, the types must match.
static bool
endsInCall(const Node *nodeP, Type type)
{
const Symbol *symbolP;

    if( nodeP->type != type )
    {
        return( false );
    }
    if( nodeP->kind == NODE_CONDITIONAL )
    {
        return( endsInCall(nodeP->kidP->nextP, type) || endsInCall(nodeP->lastKidP, type) );
    }
    symbolP = nodeP->symbolP;
    return( (nodeP->kind == NODE_CALL) && !symbolP->isFormal && symbolP->unitP && symbolP->unitP->isRecursive );
}

// Returns true if an assignment can be written as the return of a call.
static bool
isReturned(const Writer *writerP, const Node *nodeP)
{
const Node *targetP;

    targetP = nodeP->kidP;
    return( writerP->isLast && (targetP->nextP == nodeP->lastKidP) && (targetP->kind == NODE_NAME)
        && (targetP->symbolP == writerP->unitP->symbolP) && endsInCall(nodeP->lastKidP, targetP->type) );
}

// Writes the last assignment of a procedure's value.
// Each call that gives the value is returned directly.
// Notes:
// - c1 makes a returned call of a recursive procedure a jump, which uses no
//   recursion stack.
//   c1 does not make a call inside ?: a jump, a conditional expression with
//   such a call is written as if statements.
static void
writeReturned(Writer *writerP, const Node *targetP, const Node *valueP)
{
const char *prefixP;

    prefixP = "";
    while( (valueP->kind == NODE_CONDITIONAL) && endsInCall(valueP, targetP->type) )
    {
        startStatement(writerP);
        startLine(writerP, valueP->pos);
        fprintf(writerP->outP, "%sif( ", prefixP);
        writeExpression(writerP, valueP->kidP);
        fprintf(writerP->outP, " )");
        endLine(writerP);
        openBrace(writerP);
        writeReturned(writerP, targetP, valueP->kidP->nextP);
        closeBrace(writerP);
        valueP = valueP->lastKidP;
        prefixP = "else ";
        if( (valueP->kind != NODE_CONDITIONAL) || !endsInCall(valueP, targetP->type) )
        {
            writeLine(writerP, "else");
            openBrace(writerP);
            writeReturned(writerP, targetP, valueP);
            closeBrace(writerP);
            return;
        }
    }
    startStatement(writerP);
    startLine(writerP, valueP->pos);
    if( endsInCall(valueP, targetP->type) )
    {
        fprintf(writerP->outP, "return( ");
        writeExpression(writerP, valueP);
        fprintf(writerP->outP, " );");
        endLine(writerP);
        return;
    }
    openStore(writerP, targetP, 0);
    writeConverted(writerP, valueP, targetP->type);
    closeStore(writerP, targetP);
    fputc(';', writerP->outP);
    endLine(writerP);
    writeValueNote(writerP, targetP);
}

// Writes an assignment.
// Notes:
// - A variable given twice is written once, since C leaves v = v = 1 open.
// - The subscripts of the destinations come before the expression, from left
//   to right, by the Modified Report, 4.2.3.
//   C has no such order so the addresses are taken first where it can be
//   seen.
// - An address in which some bits are assigned to is worked out once, since
//   the word is both read and written.
static void
writeAssignment(Writer *writerP, const Node *nodeP)
{
const Node *kidP;
int pointers[POINTER_KINDS] = { 0 };
bool pointersFirst;
bool isSeparate;
bool isSingle;

    if( isReturned(writerP, nodeP) )
    {
        writeReturned(writerP, nodeP->kidP, nodeP->lastKidP);
        return;
    }
    isSingle = (nodeP->kidP->nextP == nodeP->lastKidP);
    pointersFirst = false;
    isSeparate = false;
    for( kidP = nodeP->kidP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
    {
        pointersFirst = pointersFirst || isComputed(kidP);
        isSeparate = isSeparate || (!isSingle && ((pointerKind(kidP) == POINTER_MIXED) || (kidP->kind == NODE_SLICE)))
            || ((kidP->kind == NODE_SLICE) && hasEffects(nodeP->lastKidP));
    }
    pointersFirst = pointersFirst && (!isSingle || (nodeP->kidP->kind == NODE_SLICE) || hasEffects(nodeP));
    for( kidP = nodeP->kidP; pointersFirst && (kidP != nodeP->lastKidP); kidP = kidP->nextP )
    {
        if( isComputed(kidP) )
        {
            writePointer(writerP, kidP);
        }
    }
    if( isSeparate )
    {
        writeSeparately(writerP, nodeP);
    }
    else if( nodeP->kidP->kind == NODE_SLICE )
    {
        startLine(writerP, nodeP->pos);
        writeSliceStore(writerP, nodeP->kidP, nodeP->lastKidP, pointersFirst?1:0);
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    else
    {
        startLine(writerP, nodeP->pos);
        for( kidP = nodeP->kidP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
        {
            if( isRepeated(kidP, nodeP) )
            {
                continue;
            }
            openStore(writerP, kidP, (pointersFirst && isComputed(kidP))?++pointers[pointerKind(kidP)]:0);
        }
        writeConverted(writerP, nodeP->lastKidP, nodeP->kidP->type);
        closeStore(writerP, nodeP->kidP);
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    for( kidP = nodeP->kidP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
    {
        writeValueNote(writerP, kidP);
    }
}

// Writes a call of a standard procedure that reads, whose value is assigned to
// the last actual parameter, whatever kind of variable that is.
// Reading into anything else is a fault, but only when it is reached.
static void
writeRead(Writer *writerP, const Node *nodeP, Type type)
{
const Node *intoP;
bool rounds;
int pointer;

    intoP = nodeP->lastKidP;
    if( !isVariableNode(intoP) )
    {
        startLine(writerP, nodeP->pos);
        writeStandard(writerP, nodeP, intoP);
        fputc(';', writerP->outP);
        endLine(writerP);
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "a_notVariable(%d);", faultLine(writerP, nodeP->pos));
        endLine(writerP);
        return;
    }
    pointer = 0;
    if( isComputed(intoP) && (hasEffects(nodeP->kidP) || hasEffects(intoP)) )
    {
        pointer = writePointer(writerP, intoP);
    }
    startLine(writerP, nodeP->pos);
    openStore(writerP, intoP, pointer);
    rounds = (type == TYPE_REAL) && (intoP->type == TYPE_INTEGER);
    if( rounds )
    {
        openLinuxCall(writerP, "a_round");
    }
    writeStandard(writerP, nodeP, intoP);
    if( rounds )
    {
        closeLinuxCall(writerP, nodeP->pos);
    }
    closeStore(writerP, intoP);
    fputc(';', writerP->outP);
    endLine(writerP);
}

// Writes a procedure statement.
static void
writeCallStatement(Writer *writerP, const Node *nodeP)
{
Type reads;

    reads = nodeP->symbolP->isStandard?findStandard(nodeP->symbolP)->reads:TYPE_NONE;
    if( reads != TYPE_NONE )
    {
        writeRead(writerP, nodeP, reads);
        return;
    }
    startLine(writerP, nodeP->pos);
    if( nodeP->symbolP->cNameP )
    {
        writeExternalCall(writerP, nodeP, false);
    }
    else
    {
        writeCall(writerP, nodeP);
    }
    fputc(';', writerP->outP);
    endLine(writerP);
}

// Returns true if am1 can use a variable by its C name, since it has a fixed
// place.
static bool
isFixed(const Symbol *symbolP)
{
const Symbol *ownerP;

    if( symbolP->isOwn || (symbolP->kind == SYM_ARRAY) )
    {
        return( true );
    }
    ownerP = ownerOf(symbolP);
    return( (formOf(symbolP) == FORM_VALUE) && !(ownerP && ownerP->unitP->hasActivation) );
}

// Returns the first of an asm's variables that is written as this one is.
static const Node *
firstAlike(const Node *asmP, const Node *nodeP)
{
const Node *kidP;

    for( kidP = asmP->kidP; (kidP->textLength != nodeP->textLength)
        || memcmp(asmP->stringP + kidP->textAt, asmP->stringP + nodeP->textAt, nodeP->textLength); kidP = kidP->nextP )
    {
    }
    return( kidP );
}

// Returns true if any of an asm's variables written as this one is stored in.
static bool
isStoredAlike(const Node *asmP, const Node *nodeP)
{
const Node *kidP;

    for( kidP = nodeP; kidP; kidP = kidP->nextP )
    {
        if( kidP->isStored && (firstAlike(asmP, kidP) == nodeP) )
        {
            return( true );
        }
    }
    return( false );
}

// Writes an asm statement.
// Notes:
// - A variable with no fixed place is copied to a C local, which has one, and
//   copied back if am1 can store in it.
static void
writeAsm(Writer *writerP, const Node *asmP)
{
const Node *kidP;
const Node *firstP;
int *copiesP;
int *pointersP;
int count;
int i;
size_t at;

    count = countKids(asmP);
    copiesP = arenaAlloc(&writerP->compP->arena, ((size_t)count + 1) * sizeof(int));
    pointersP = arenaAlloc(&writerP->compP->arena, ((size_t)count + 1) * sizeof(int));
    i = 0;
    for( kidP = asmP->kidP; kidP; kidP = kidP->nextP, i++ )
    {
        if( (firstAlike(asmP, kidP) != kidP) || ((kidP->kind == NODE_NAME) && isFixed(kidP->symbolP)) )
        {
            continue;
        }
        copiesP[i] = ++writerP->copies;
        fprintf(writerP->localsP, "%sa_s%d;\n", cType(kidP->type), copiesP[i]);
        pointersP[i] = (isStoredAlike(asmP, kidP) && isComputed(kidP))?writePointer(writerP, kidP):0;
        startLine(writerP, asmP->pos);
        fprintf(writerP->outP, "a_s%d = ", copiesP[i]);
        if( pointersP[i] && (pointerKind(kidP) == POINTER_MIXED) && isRealType(kidP->type) )
        {
            fprintf(writerP->outP, "a_loadReal(%s%d, ", pointerNames[POINTER_MIXED], pointersP[i]);
            writePlace(writerP, kidP->symbolP);
            fprintf(writerP->outP, "_type)");
        }
        else
        {
            writeHeld(writerP, kidP, pointersP[i]);
        }
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    startLine(writerP, asmP->pos);
    fprintf(writerP->outP, "__asm(\"");
    at = 0;
    for( kidP = asmP->kidP; kidP; kidP = kidP->nextP )
    {
        writeCharacters(writerP->outP, asmP->stringP + at, kidP->textAt - at);
        at = kidP->textAt + kidP->textLength;
        if( (kidP->kind == NODE_NAME) && isFixed(kidP->symbolP) )
        {
            writeName(writerP->outP, kidP->symbolP);
            continue;
        }
        i = 0;
        for( firstP = asmP->kidP; firstP != firstAlike(asmP, kidP); firstP = firstP->nextP )
        {
            i++;
        }
        fprintf(writerP->outP, "a_s%d", copiesP[i]);
    }
    writeCharacters(writerP->outP, asmP->stringP + at, asmP->stringLength - at);
    fprintf(writerP->outP, "\");");
    endLine(writerP);
    i = 0;
    for( kidP = asmP->kidP; kidP; kidP = kidP->nextP, i++ )
    {
        if( copiesP[i] && isStoredAlike(asmP, kidP) )
        {
            startLine(writerP, asmP->pos);
            openStore(writerP, kidP, pointersP[i]);
            fprintf(writerP->outP, "a_s%d", copiesP[i]);
            closeStore(writerP, kidP);
            fputc(';', writerP->outP);
            endLine(writerP);
        }
    }
}

// Declares a word that the function being written keeps from one statement to
// another.
static void
declareWord(Writer *writerP, const char *typeP, const char *nameP, int number, bool isSet)
{
bool isStatic;
FILE *outP;

    isStatic = (writerP->unitP->landingsP != NULL);
    outP = placeVariable(writerP, isStatic, true);
    fprintf(outP, "%s%s%d%s;\n", typeP, nameP, number,
        (isSet && !isStatic && !writerP->unitP->hasActivation)?" = 0":"");
}

// Writes the name of such a word.
static void
writeWord(Writer *writerP, const char *nameP, int number)
{
    writeOwner(writerP, writerP->unitP->homeP);
    fprintf(writerP->outP, "%s%d", nameP, number);
}

// Writes a jump to a label that another C function has, or that is not known
// until then.
static void
writeLongJump(Writer *writerP, const Node *nodeP)
{
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "a_goTo(");
    writeLabelNumber(writerP, nodeP, true);
    fprintf(writerP->outP, ");");
    endLine(writerP);
}

// Writes the closing of a block's files, the first of which is given.
static void
writeLeave(Writer *writerP, const Symbol *fileP, SourcePos pos)
{
    startLine(writerP, pos);
    fprintf(writerP->outP, "a_leave(");
    writePlace(writerP, fileP);
    fprintf(writerP->outP, ".a_outerP, %d);", faultLine(writerP, pos));
    endLine(writerP);
}

// Writes the jump to a label of the same C function.
// The stack goes back to what it was in the label's block and the files of
// the blocks that are left are closed.
static void
writeJump(Writer *writerP, const Symbol *labelP, SourcePos pos)
{
const Scope *scopeP;
const Scope *leftP;
const Symbol *fileP;

    leftP = NULL;
    fileP = NULL;
    for( scopeP = writerP->scopeP; scopeP && (scopeP != labelP->scopeP); scopeP = scopeP->outerP )
    {
        leftP = scopeP->takesStack?scopeP:leftP;
        fileP = scopeP->firstFileP?scopeP->firstFileP:fileP;
    }
    if( fileP )
    {
        writeLeave(writerP, fileP, pos);
    }
    if( leftP )
    {
        startLine(writerP, pos);
        fprintf(writerP->outP, "a_topP = ");
        writeWord(writerP, "a_b", leftP->number);
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    startLine(writerP, pos);
    fprintf(writerP->outP, "goto ");
    writeName(writerP->outP, labelP);
    fputc(';', writerP->outP);
    endLine(writerP);
}

// Writes the case of a C switch with the number.
static void
writeCase(Writer *writerP, int number)
{
    fprintf(writerP->outP, "%*scase %d:", writerP->indent * INDENT, "", number);
    endLine(writerP);
}

// Returns the number of a jump table of the function, which every goto from
// one scope to one switch shares, or 0 if it is short and written in place.
// isNewP is set if the table is still to be written.
static int
shareTable(Writer *writerP, const Symbol *switchP, int count, bool *isNewP)
{
const Table *tableP;
Table *newP;

    *isNewP = true;
    if( count < MIN_SHARED )
    {
        return( 0 );
    }
    for( tableP = writerP->tablesP; tableP; tableP = tableP->nextP )
    {
        if( (tableP->switchP == switchP) && (tableP->scopeP == writerP->scopeP) )
        {
            *isNewP = false;
            return( tableP->number );
        }
    }
    if( !writerP->tables )
    {
        fprintf(writerP->localsP, "int a_index;\nint a_line;\n");
    }
    newP = arenaAlloc(&writerP->compP->arena, sizeof(Table));
    newP->switchP = switchP;
    newP->scopeP = writerP->scopeP;
    newP->number = ++writerP->tables;
    newP->nextP = writerP->tablesP;
    writerP->tablesP = newP;
    return( newP->number );
}

// Writes the start of a C switch, whose value is the switch's index, or the
// label's number that its function gives.
// Returns false if the table is written already and this jumps to it.
static bool
openTable(Writer *writerP, const Node *nodeP, int count, int *tableP, int *temporaryP)
{
bool isNumber;
bool isNew;

    isNumber = nodeP->symbolP->needsFunction;
    *tableP = shareTable(writerP, nodeP->symbolP, count, &isNew);
    *temporaryP = (*tableP || isNumber)?0:newCheck(writerP);
    startLine(writerP, nodeP->pos);
    if( *tableP )
    {
        fprintf(writerP->outP, "a_index = ");
    }
    else
    {
        fprintf(writerP->outP, "switch( ");
        if( *temporaryP )
        {
            fprintf(writerP->outP, "a_t%d = ", *temporaryP);
        }
    }
    if( isNumber )
    {
        writeLabelNumber(writerP, nodeP, false);
    }
    else
    {
        writeConverted(writerP, nodeP->kidP, TYPE_INTEGER);
    }
    if( *tableP )
    {
        fputc(';', writerP->outP);
        endLine(writerP);
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "a_line = %d;", faultLine(writerP, nodeP->pos));
        endLine(writerP);
        startLine(writerP, nodeP->pos);
        if( !isNew )
        {
            fprintf(writerP->outP, "goto a_table%d;", *tableP);
            endLine(writerP);
            return( false );
        }
        fprintf(writerP->outP, "a_table%d: switch( a_index", *tableP);
    }
    fprintf(writerP->outP, " )");
    endLine(writerP);
    openBrace(writerP);
    return( true );
}

// Writes a goto to an element of a switch.
// A plain switch chooses its label here.
// Any other is a function that returns the label's number.
static void
writeSwitchJump(Writer *writerP, const Node *nodeP)
{
const Symbol *switchP;
const Node *kidP;
const LabelList *labelsP;
const LabelList *listP;
int count;
int table;
int temporary;
int number;

    switchP = nodeP->symbolP;
    if( switchP->needsFunction )
    {
        labelsP = reachableLabels(writerP->compP, nodeP);
        count = 0;
        for( listP = labelsP; listP; listP = listP->nextP )
        {
            count++;
        }
        if( !openTable(writerP, nodeP, count, &table, &temporary) )
        {
            return;
        }
        for( listP = labelsP; listP; listP = listP->nextP )
        {
            writeCase(writerP, listP->labelP->number);
            writerP->indent++;
            writeJump(writerP, listP->labelP, nodeP->pos);
            writerP->indent--;
        }
        closeBrace(writerP);
        return;
    }
    if( !openTable(writerP, nodeP, countKids(switchP->nodeP), &table, &temporary) )
    {
        return;
    }
    number = 0;
    for( kidP = switchP->nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        writeCase(writerP, ++number);
        writerP->indent++;
        writeJump(writerP, kidP->symbolP, nodeP->pos);
        writerP->indent--;
    }
    writeLine(writerP, "default:");
    writerP->indent++;
    startLine(writerP, nodeP->pos);
    if( table )
    {
        fprintf(writerP->outP, "a_badSwitch(a_index, a_line);");
    }
    else
    {
        fprintf(writerP->outP, "a_badSwitch(a_t%d, %d);", temporary, faultLine(writerP, nodeP->pos));
    }
    endLine(writerP);
    writerP->indent--;
    closeBrace(writerP);
}

// Writes a goto to what a designational expression gives.
static void
writeGoto(Writer *writerP, const Node *nodeP)
{
const Symbol *symbolP;

    symbolP = nodeP->symbolP;
    if( nodeP->kind == NODE_SUBSCRIPT )
    {
        if( symbolP->isFormal || symbolP->escapes )
        {
            writeLongJump(writerP, nodeP);
            return;
        }
        writeSwitchJump(writerP, nodeP);
        return;
    }
    if( nodeP->kind == NODE_NAME )
    {
        if( symbolP->isFormal || (ownerOf(symbolP) != writerP->unitP->homeP) )
        {
            writeLongJump(writerP, nodeP);
            return;
        }
        writeJump(writerP, symbolP, nodeP->pos);
        return;
    }
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "if( ");
    writeExpression(writerP, nodeP->kidP);
    fprintf(writerP->outP, " )");
    endLine(writerP);
    openBrace(writerP);
    writeGoto(writerP, nodeP->kidP->nextP);
    closeBrace(writerP);
    writeLine(writerP, "else");
    openBrace(writerP);
    writeGoto(writerP, nodeP->lastKidP);
    closeBrace(writerP);
}

// Writes the way to the end of the list being written, taken when a value
// could not be moved.
static void
writeQuit(Writer *writerP)
{
    openBrace(writerP);
    fprintf(writerP->outP, "%*sgoto a_quit%d;", writerP->indent * INDENT, "", writerP->quit);
    endLine(writerP);
    closeBrace(writerP);
}

// Returns true if an element of a list is a variable whose address can be
// given to the library.
static bool
hasAddress(const Node *nodeP)
{
    return( isVariableNode(nodeP)
        && ((nodeP->kind == NODE_SUBSCRIPT) || (formOf(nodeP->symbolP) != FORM_VALUE_THUNK)) );
}

// Writes the move of one element of a list.
// Notes:
// - One list can serve both READ and WRITE.
//   A value that is not a variable is given in a temporary and marked so that
//   reading it is a fault.
static void
writeItem(Writer *writerP, const Node *nodeP)
{
const Node *kidP;
const char *nameP;
bool isReal;
bool isReference;

    kidP = nodeP->kidP;
    if( (kidP->kind == NODE_CALL) && (kidP->type == TYPE_NONE) )
    {
        writeCallStatement(writerP, kidP);
        startLine(writerP, kidP->pos);
        fprintf(writerP->outP, "if( a_now.a_reason )");
        endLine(writerP);
        writeQuit(writerP);
        return;
    }
    isReal = isRealType(kidP->type);
    isReference = (kidP->kind == NODE_NAME) && (formOf(kidP->symbolP) == FORM_REFERENCE);
    if( isReal || (isReference && isMixed(kidP->symbolP)) )
    {
        writerP->compP->needs |= NEEDS_REALS;
    }
    if( !hasAddress(kidP) )
    {
        nameP = needValue(writerP, kidP->type);
        startLine(writerP, kidP->pos);
        fprintf(writerP->outP, "%s = ", nameP);
        writeExpression(writerP, kidP);
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    startLine(writerP, kidP->pos);
    fprintf(writerP->outP, "if( !a_now.a_moveP(");
    if( !hasAddress(kidP) )
    {
        fprintf(writerP->outP, "%s&%s, A_VALUE | %s", isReal?"(int *)":"", valueNames[valueKind(kidP->type)],
            typeCode(kidP->type));
    }
    else
    {
        fprintf(writerP->outP, "%s", (isReal && !isReference)?"(int *)":"");
        writeAddress(writerP, kidP);
        fprintf(writerP->outP, ", ");
        writeTypeCode(writerP, kidP, kidP->type);
    }
    fprintf(writerP->outP, "%s) )", (kidP->type == TYPE_BOOLEAN)?" | A_BOOLEAN":"");
    endLine(writerP);
    writeQuit(writerP);
}

// Writes the elements of a list and the place each goes to if it fails.
static void
writeList(Writer *writerP, const Node *listP)
{
int outer;

    if( !listP->kidP )
    {
        return;
    }
    outer = writerP->quit;
    writerP->quit = ++writerP->quits;
    writeStatement(writerP, listP);
    fprintf(writerP->outP, "a_quit%d: ;", writerP->quit);
    endLine(writerP);
    writerP->quit = outer;
}

// Writes the address of the first element of a row whose bounds are found as
// the program runs.
// The node's last subscript stands for the lower bound and is not used.
static void
writeDescribedRow(Writer *writerP, const Node *nodeP)
{
const Symbol *arrayP;
const Node *kidP;
int i;

    arrayP = nodeP->symbolP;
    fputc('(', writerP->outP);
    writeOrigin(writerP, arrayP);
    i = 0;
    for( kidP = nodeP->kidP; kidP->nextP; kidP = kidP->nextP )
    {
        fprintf(writerP->outP, " + (");
        writeSubscript(writerP, kidP, arrayP, i);
        fprintf(writerP->outP, " * ");
        writePlace(writerP, arrayP);
        fprintf(writerP->outP, "%sa_dims[%d].a_step)", isByName(arrayP)?"->":".", i);
        i++;
    }
    fprintf(writerP->outP, " + ");
    writeBound(writerP, arrayP, i, false);
    fputc(')', writerP->outP);
}

// Writes the address of the first element of an array's row.
// endP is what follows the row's subscripts among its kids, or NULL.
static void
writeRowStart(Writer *writerP, const Node *rowP, const Node *endP)
{
const Symbol *arrayP;
const Node *kidP;
Node *copyP;
Node *lastP;

    arrayP = rowP->symbolP;
    // The row's first element, as the program would write it if the lower
    // bound were a number.
    copyP = newNode(writerP->compP, NODE_SUBSCRIPT, rowP->pos);
    copyP->symbolP = rowP->symbolP;
    copyP->textP = rowP->textP;
    copyP->type = rowP->type;
    for( kidP = rowP->kidP; kidP != endP; kidP = kidP->nextP )
    {
        lastP = newNode(writerP->compP, NODE_ERROR, kidP->pos);
        *lastP = *kidP;
        lastP->nextP = NULL;
        addKid(copyP, lastP);
    }
    lastP = newNode(writerP->compP, NODE_INTEGER, rowP->pos);
    lastP->type = TYPE_INTEGER;
    if( arrayP->shapeP )
    {
        lastP->intValue = arrayP->shapeP->lowersP[arrayP->dimensions - 1];
    }
    addKid(copyP, lastP);
    fprintf(writerP->outP, "(int *)(");
    if( arrayP->shapeP )
    {
        fputc('&', writerP->outP);
        writeElement(writerP, copyP);
    }
    else
    {
        writeDescribedRow(writerP, copyP);
    }
    fputc(')', writerP->outP);
}

// Writes the number of elements in a row of an array.
static void
writeRowLength(Writer *writerP, const Symbol *arrayP)
{
    fprintf(writerP->outP, "((");
    writeBound(writerP, arrayP, arrayP->dimensions - 1, true);
    fprintf(writerP->outP, " - ");
    writeBound(writerP, arrayP, arrayP->dimensions - 1, false);
    fprintf(writerP->outP, ") + 1)");
}

// Writes the move of an array's row, whose last kid is the number of words.
static void
writeRow(Writer *writerP, const Node *rowP)
{
    startLine(writerP, rowP->pos);
    fprintf(writerP->outP, "a_moveRow(");
    writeRowStart(writerP, rowP, rowP->lastKidP);
    fprintf(writerP->outP, ", ");
    writeRowLength(writerP, rowP->symbolP);
    fprintf(writerP->outP, " * A_ELEMENT(%s), ", elementType(rowP->type));
    writeConverted(writerP, rowP->lastKidP, TYPE_INTEGER);
    fprintf(writerP->outP, ");");
    endLine(writerP);
}

// Writes a fill statement, the copy of a table into a row.
static void
writeFill(Writer *writerP, const Node *nodeP)
{
const Node *rowP;
const Node *kidP;
Constant value;
int count;

    rowP = nodeP->kidP;
    writerP->constants++;
    fprintf(writerP->staticsP, "static const %sa_k%d[] = {", cType(rowP->type), writerP->constants);
    count = 0;
    for( kidP = rowP->nextP; kidP; kidP = kidP->nextP )
    {
        fprintf(writerP->staticsP, "%s", (count % 10)?" ":(count?"\n    ":" "));
        value = constantValue(kidP);
        if( value.type == TYPE_ERROR )
        {
            // Only an octal number has no value there.
            writeInteger(writerP, writerP->staticsP, kidP->intValue);
        }
        else if( isRealType(rowP->type) )
        {
            writeReal(writerP, writerP->staticsP, value.realValue, rowP->type);
        }
        else
        {
            fprintf(writerP->staticsP, "%ld", isRealType(value.type)?roundReal(value.realValue):value.intValue);
        }
        fprintf(writerP->staticsP, "%s", kidP->nextP?",":" };\n");
        count++;
    }
    if( !rowP->symbolP->shapeP )
    {
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "if( ");
        writeRowLength(writerP, rowP->symbolP);
        fprintf(writerP->outP, " < %d )", count);
        endLine(writerP);
        openBrace(writerP);
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "a_shortRow(%d);", faultLine(writerP, nodeP->pos));
        endLine(writerP);
        closeBrace(writerP);
    }
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "a_copy(");
    writeRowStart(writerP, rowP, NULL);
    fprintf(writerP->outP, ", (const int *)a_k%d, %d * A_ELEMENT(%s));", writerP->constants, count,
        elementType(rowP->type));
    endLine(writerP);
}

// Writes the start of a READ or WRITE, which is true if the file is ready.
static void
writeStart(Writer *writerP, const Node *nodeP, bool isWriting, bool isWords)
{
static const char *const spacings[] = { "A_NOLINE", "A_DOUBLE", "A_PAGE" };
const Node *positionP;

    positionP = nodeP->kidP->nextP;
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "if( a_%s%s(", isWords?(isWriting?"write":"read"):(isWriting?"startWrite":"startRead"),
        isWords?"Record":"");
    writeExpression(writerP, nodeP->kidP);
    fprintf(writerP->outP, ", ");
    if( positionP->kind == NODE_SPACING )
    {
        fprintf(writerP->outP, "%s, ", spacings[(positionP->textP[0] == 'n')?0:((positionP->textP[0] == 'd')?1:2)]);
    }
    else if( positionP->kind != NODE_DUMMY )
    {
        writeConverted(writerP, positionP, TYPE_INTEGER);
        fprintf(writerP->outP, ", ");
    }
    else if( isWords || isWriting )
    {
        fprintf(writerP->outP, "%s, ", isWords?"A_NEXT":"A_ONELINE");
    }
    fprintf(writerP->outP, "%d) )", faultLine(writerP, nodeP->pos));
    endLine(writerP);
}

// Writes the state of the READ or WRITE around this C function being kept,
// or put back.
static void
writeOuterTransfer(Writer *writerP, bool isKept)
{
    fprintf(writerP->outP, "%*s", writerP->indent * INDENT, "");
    if( isKept )
    {
        writeWord(writerP, "a_outer", 0);
        fprintf(writerP->outP, " = a_now;");
    }
    else
    {
        fprintf(writerP->outP, "a_now = ");
        writeWord(writerP, "a_outer", 0);
        fputc(';', writerP->outP);
    }
    endLine(writerP);
}

// Returns true if a C function must keep the state of a READ or WRITE that
// can be going on around it.
static bool
keepsTransfer(const Writer *writerP, const Unit *unitP)
{
    return( writerP->compP->nestsTransfers && (unitP->hasTransfers || unitP->landingsP) && unitP->symbolP );
}

// Writes a READ or WRITE.
static void
writeTransfer(Writer *writerP, const Node *nodeP)
{
const Node *formP;
const Node *listP;
const Node *labelsP;
const char *endP;
bool isWriting;
bool isWords;
int labels;
int temporary;

    isWriting = !strcmp(nodeP->symbolP->nameP, "write");
    formP = nodeP->kidP->nextP->nextP;
    listP = formP->nextP;
    labelsP = listP->nextP;
    isWords = (formP->kind == NODE_WORDS) || (formP->kind == NODE_ROW);
    writerP->compP->needs |= isWords?NEEDS_FILES:NEEDS_TEXT;
    writeStart(writerP, nodeP, isWriting, isWords);
    openBrace(writerP);
    if( formP->kind == NODE_FREE )
    {
        writerP->compP->needs |= NEEDS_FREE;
        writeLine(writerP, isWriting?"a_now.a_moveP = a_writeFree;":"a_now.a_moveP = a_readFree;");
    }
    else if( formP->kind == NODE_NAME )
    {
        writerP->compP->needs |= NEEDS_FORMATS;
        if( listP->kidP )
        {
            writeLine(writerP, isWriting?"a_now.a_moveP = a_writeForm;":"a_now.a_moveP = a_readForm;");
        }
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "a_startForm(");
        writeExpression(writerP, formP);
        fprintf(writerP->outP, ");");
        endLine(writerP);
    }
    else if( formP->kind == NODE_ROW )
    {
        writeRow(writerP, formP);
    }
    writeList(writerP, listP);
    if( formP->kind == NODE_NAME )
    {
        writeLine(writerP, "a_endForm();");
    }
    closeBrace(writerP);
    labels = ((labelsP->kind == NODE_GOTO)?1:0) + ((labelsP->nextP->kind == NODE_GOTO)?2:0);
    startStatement(writerP);
    temporary = labels?newCheck(writerP):0;
    endP = isWords?(isWriting?"a_endRecord":"a_end"):(isWriting?"a_endWrite":"a_endRead");
    startLine(writerP, nodeP->pos);
    if( temporary )
    {
        fprintf(writerP->outP, "a_t%d = ", temporary);
    }
    fprintf(writerP->outP, "%s(%d);", endP, labels);
    endLine(writerP);
    if( keepsTransfer(writerP, writerP->unitP) )
    {
        writeOuterTransfer(writerP, false);
    }
    for( ; labelsP; labelsP = labelsP->nextP )
    {
        if( labelsP->kind == NODE_GOTO )
        {
            startLine(writerP, labelsP->pos);
            fprintf(writerP->outP, "if( a_t%d == %d )", temporary, labelsP->nextP?1:2);
            endLine(writerP);
            openBrace(writerP);
            writeGoto(writerP, labelsP->kidP);
            closeBrace(writerP);
        }
    }
}

// Writes a statement in braces.
static void
writeBody(Writer *writerP, const Node *nodeP)
{
    openBrace(writerP);
    writeStatement(writerP, nodeP);
    closeBrace(writerP);
}

// Writes an if statement, with a row of "else if" kept level.
static void
writeIf(Writer *writerP, const Node *nodeP)
{
const Node *elseP;
const char *prefixP;

    prefixP = "";
    for( ;; )
    {
        startStatement(writerP);
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "%sif( ", prefixP);
        writeExpression(writerP, nodeP->kidP);
        fprintf(writerP->outP, " )");
        endLine(writerP);
        writeBody(writerP, nodeP->kidP->nextP);
        elseP = nodeP->kidP->nextP->nextP;
        if( !elseP )
        {
            return;
        }
        if( elseP->kind != NODE_IF )
        {
            writeLine(writerP, "else");
            writeBody(writerP, elseP);
            return;
        }
        nodeP = elseP;
        prefixP = "else ";
    }
}

// Writes a while statement.
static void
writeWhile(Writer *writerP, const Node *nodeP)
{
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "while( ");
    writeExpression(writerP, nodeP->kidP);
    fprintf(writerP->outP, " )");
    endLine(writerP);
    writeBody(writerP, nodeP->lastKidP);
}

// Writes a do statement, which goes on until its condition is true.
static void
writeUntil(Writer *writerP, const Node *nodeP)
{
    writeLine(writerP, "do");
    writeBody(writerP, nodeP->kidP);
    startStatement(writerP);
    startLine(writerP, nodeP->lastKidP->pos);
    fprintf(writerP->outP, "while( !");
    writeOperand(writerP, nodeP->lastKidP);
    fprintf(writerP->outP, " );");
    endLine(writerP);
}

// Writes a case statement, whose first statement is number 0.
static void
writeCaseStatement(Writer *writerP, const Node *nodeP)
{
const Node *kidP;
int temporary;
int number;

    temporary = newCheck(writerP);
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "switch( a_t%d = ", temporary);
    writeConverted(writerP, nodeP->kidP, TYPE_INTEGER);
    fprintf(writerP->outP, " )");
    endLine(writerP);
    openBrace(writerP);
    number = 0;
    for( kidP = nodeP->kidP->nextP; kidP; kidP = kidP->nextP )
    {
        writeCase(writerP, number++);
        writerP->indent++;
        writeStatement(writerP, kidP);
        writeLine(writerP, "break;");
        writerP->indent--;
    }
    writeLine(writerP, "default:");
    writerP->indent++;
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "a_badCase(a_t%d, %d);", temporary, faultLine(writerP, nodeP->pos));
    endLine(writerP);
    writerP->indent--;
    closeBrace(writerP);
}

// What a for statement's step is known to be when it is compiled.
typedef enum StepSign
{
    STEP_UNKNOWN,
    STEP_NEGATIVE,
    STEP_ZERO,
    STEP_POSITIVE
} StepSign;

// Returns the sign of a step.
static StepSign
stepSign(const Node *stepP)
{
Constant value;

    value = constantValue(stepP);
    if( value.type == TYPE_ERROR )
    {
        return( STEP_UNKNOWN );
    }
    if( value.realValue == 0.0 )
    {
        return( STEP_ZERO );
    }
    return( (value.realValue < 0.0)?STEP_NEGATIVE:STEP_POSITIVE );
}

// Writes the assignment of an expression to a for statement's variable.
static void
writeControl(Writer *writerP, const Node *variableP, const Node *valueP)
{
    openStore(writerP, variableP, 0);
    writeConverted(writerP, valueP, variableP->type);
    closeStore(writerP, variableP);
}

// Writes the step being kept in its temporary, if it is not constant.
static void
writeStepKept(Writer *writerP, const Node *stepP, int temporary)
{
    if( stepSign(stepP) == STEP_UNKNOWN )
    {
        writeWord(writerP, "a_s", temporary);
        fprintf(writerP->outP, " = ");
        writeExpression(writerP, stepP);
    }
}

// Writes the step being added to the variable.
static void
writeAdvance(Writer *writerP, const Node *variableP, const Node *stepP, int temporary)
{
const char *nameP;
bool rounds;

    openStore(writerP, variableP, 0);
    rounds = (variableP->type == TYPE_INTEGER) && isRealType(stepP->type);
    nameP = NULL;
    if( rounds )
    {
        openLinuxCall(writerP, "a_round");
    }
    else if( (nameP = testedOperation(writerP, TK_PLUS, variableP->type)) )
    {
        fprintf(writerP->outP, "%s(", nameP);
    }
    writeVariable(writerP, variableP->symbolP, variableP->pos);
    fprintf(writerP->outP, "%s", nameP?", ":" + ");
    if( stepSign(stepP) == STEP_UNKNOWN )
    {
        writeWord(writerP, "a_s", temporary);
    }
    else
    {
        writeOperand(writerP, stepP);
    }
    if( rounds )
    {
        closeLinuxCall(writerP, stepP->pos);
    }
    else if( nameP )
    {
        fprintf(writerP->outP, ", %d)", faultLine(writerP, stepP->pos));
    }
    closeStore(writerP, variableP);
}

// Writes the comparison of a for statement's variable with its limit.
static void
writeLimit(Writer *writerP, const Node *variableP, const char *relationP, const Node *limitP)
{
    writeVariable(writerP, variableP->symbolP, variableP->pos);
    fprintf(writerP->outP, " %s ", relationP);
    writeOperand(writerP, limitP);
}

// Writes the test that a step element is not exhausted, by the sign of its
// step.
// Notes:
// - The Modified Report, 4.6.4.2, tests (V - C) * sign(step) > 0.
//   Comparing V with C cannot overflow as the subtraction can.
static void
writeStepTest(Writer *writerP, const Node *variableP, const Node *elementP, int temporary)
{
const Node *stepP;
const Node *limitP;

    stepP = elementP->kidP->nextP;
    limitP = elementP->lastKidP;
    switch( stepSign(stepP) )
    {
    case STEP_POSITIVE:
        writeLimit(writerP, variableP, "<=", limitP);
        break;
    case STEP_NEGATIVE:
        writeLimit(writerP, variableP, ">=", limitP);
        break;
    case STEP_ZERO:
        fputc('1', writerP->outP);
        break;
    default:
        fputc('(', writerP->outP);
        writeWord(writerP, "a_s", temporary);
        fprintf(writerP->outP, " > 0)?(");
        writeLimit(writerP, variableP, "<=", limitP);
        fprintf(writerP->outP, "):((");
        writeWord(writerP, "a_s", temporary);
        fprintf(writerP->outP, " == 0) || (");
        writeLimit(writerP, variableP, ">=", limitP);
        fprintf(writerP->outP, "))");
        break;
    }
}

// Returns the number of a new temporary for a step, or 0 if it is constant.
// Notes:
// - The several elements of a list are cases of a C switch and c1 cannot see
//   that the first case comes first.
//   A value at the start avoids its warning.
static int
newStep(Writer *writerP, const Node *stepP, bool isInList)
{
    if( stepSign(stepP) != STEP_UNKNOWN )
    {
        return( 0 );
    }
    writerP->loops++;
    declareWord(writerP, cType(stepP->type), "a_s", writerP->loops, isInList);
    return( writerP->loops );
}

// Writes a for statement with one element.
static void
writeSimpleFor(Writer *writerP, const Node *variableP, const Node *elementP, const Node *bodyP)
{
const Node *stepP;
int temporary;

    if( elementP->kind == NODE_FORSTEP )
    {
        stepP = elementP->kidP->nextP;
        temporary = newStep(writerP, stepP, false);
        startLine(writerP, elementP->pos);
        fprintf(writerP->outP, "for( ");
        writeControl(writerP, variableP, elementP->kidP);
        fprintf(writerP->outP, "%s", temporary?", ":"");
        writeStepKept(writerP, stepP, temporary);
        fprintf(writerP->outP, "; ");
        writeStepTest(writerP, variableP, elementP, temporary);
        fprintf(writerP->outP, "; ");
        writeStepKept(writerP, stepP, temporary);
        fprintf(writerP->outP, "%s", temporary?", ":"");
        writeAdvance(writerP, variableP, stepP, temporary);
        fprintf(writerP->outP, " )");
        endLine(writerP);
        writeBody(writerP, bodyP);
        return;
    }
    startLine(writerP, elementP->pos);
    if( elementP->kind == NODE_FORWHILE )
    {
        fprintf(writerP->outP, "while( ");
        writeControl(writerP, variableP, elementP->kidP);
        fprintf(writerP->outP, ", ");
        writeExpression(writerP, elementP->lastKidP);
        fprintf(writerP->outP, " )");
        endLine(writerP);
        writeBody(writerP, bodyP);
        return;
    }
    writeControl(writerP, variableP, elementP->kidP);
    fputc(';', writerP->outP);
    endLine(writerP);
    writeStatement(writerP, bodyP);
}

// Writes the choice of the element to run next and the break to the body.
static void
writeNext(Writer *writerP, int loop, int state)
{
    fprintf(writerP->outP, "%*s", writerP->indent * INDENT, "");
    writeWord(writerP, "a_e", loop);
    fprintf(writerP->outP, " = %d;", state);
    endLine(writerP);
}

// Writes a test with a break to the body of the loop when it is true.
// The next element follows when it is false.
static void
writeBreakTest(Writer *writerP, const Node *variableP, const Node *elementP, int temporary, int loop, int state)
{
    startLine(writerP, elementP->pos);
    fprintf(writerP->outP, "if( ");
    if( elementP->kind == NODE_FORSTEP )
    {
        writeStepTest(writerP, variableP, elementP, temporary);
    }
    else
    {
        writeExpression(writerP, elementP->lastKidP);
    }
    fprintf(writerP->outP, " )");
    endLine(writerP);
    openBrace(writerP);
    if( elementP->kind == NODE_FORWHILE )
    {
        writeNext(writerP, loop, state);
    }
    writeLine(writerP, "break;");
    closeBrace(writerP);
}

// Writes one element of a for statement that has several elements, and returns
// the number of the next element's case.
// Notes:
// - A step element has two cases, its first pass and the later ones.
//   The second is inside an if that is never true so the first skips it.
static int
writeElementCase(Writer *writerP, const Node *variableP, const Node *elementP, int loop, int state)
{
const Node *stepP;
int temporary;

    writeCase(writerP, state);
    writerP->indent++;
    startLine(writerP, elementP->pos);
    writeControl(writerP, variableP, elementP->kidP);
    fputc(';', writerP->outP);
    endLine(writerP);
    if( elementP->kind == NODE_FORVALUE )
    {
        writeNext(writerP, loop, state + 1);
        writeLine(writerP, "break;");
        writerP->indent--;
        return( state + 1 );
    }
    if( elementP->kind == NODE_FORWHILE )
    {
        writeBreakTest(writerP, variableP, elementP, 0, loop, state);
        writerP->indent--;
        return( state + 1 );
    }
    stepP = elementP->kidP->nextP;
    temporary = newStep(writerP, stepP, true);
    if( temporary )
    {
        startLine(writerP, elementP->pos);
        writeStepKept(writerP, stepP, temporary);
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    writeNext(writerP, loop, state + 1);
    writeLine(writerP, "if( 0 )");
    openBrace(writerP);
    writeCase(writerP, state + 1);
    startLine(writerP, elementP->pos);
    writeStepKept(writerP, stepP, temporary);
    fprintf(writerP->outP, "%s", temporary?", ":"");
    writeAdvance(writerP, variableP, stepP, temporary);
    fputc(';', writerP->outP);
    endLine(writerP);
    closeBrace(writerP);
    writeBreakTest(writerP, variableP, elementP, temporary, loop, state + 1);
    writerP->indent--;
    return( state + 2 );
}

// Writes a for statement with several elements as one loop.
// A word holds which element is running, a C switch at the loop's head
// continues with it.
static void
writeListFor(Writer *writerP, const Node *nodeP)
{
const Node *elementP;
int loop;
int state;

    loop = ++writerP->loops;
    declareWord(writerP, "int ", "a_e", loop, false);
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "for( ");
    writeWord(writerP, "a_e", loop);
    fprintf(writerP->outP, " = 1; ; )");
    endLine(writerP);
    openBrace(writerP);
    fprintf(writerP->outP, "%*sswitch( ", writerP->indent * INDENT, "");
    writeWord(writerP, "a_e", loop);
    fprintf(writerP->outP, " )");
    endLine(writerP);
    openBrace(writerP);
    state = 1;
    for( elementP = nodeP->kidP->nextP; elementP != nodeP->lastKidP; elementP = elementP->nextP )
    {
        startStatement(writerP);
        state = writeElementCase(writerP, nodeP->kidP, elementP, loop, state);
    }
    writeLine(writerP, "default:");
    fprintf(writerP->outP, "%*sgoto a_done%d;", (writerP->indent + 1) * INDENT, "", loop);
    endLine(writerP);
    closeBrace(writerP);
    writeStatement(writerP, nodeP->lastKidP);
    closeBrace(writerP);
    fprintf(writerP->outP, "a_done%d:\n", loop);
    writerP->cLine = 0;
    writeLine(writerP, ";");
}

// Writes the bounds of an array segment into the descriptor of one of its
// arrays.
static void
writeBounds(Writer *writerP, const Node *segmentP, const Symbol *arrayP)
{
const Node *kidP;
const Node *boundP;
int i;

    i = 0;
    for( kidP = segmentP->kidP; kidP; kidP = kidP->nextP )
    {
        if( kidP->kind != NODE_BOUNDS )
        {
            continue;
        }
        for( boundP = kidP->kidP; boundP; boundP = boundP->nextP )
        {
            startStatement(writerP);
            startLine(writerP, kidP->pos);
            writePlace(writerP, arrayP);
            fprintf(writerP->outP, ".a_dims[%d].%s = ", i, boundP->nextP?"a_lower":"a_upper");
            writeConverted(writerP, boundP, TYPE_INTEGER);
            fputc(';', writerP->outP);
            endLine(writerP);
        }
        i++;
    }
}

// Writes the working out of an array's origin from its descriptor.
static void
writeArrayOrigin(Writer *writerP, const Symbol *arrayP, SourcePos pos)
{
    startLine(writerP, pos);
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, ".a_originP = ");
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, ".a_firstP - a_origin(");
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, ".a_dims, %d);", arrayP->dimensions);
    endLine(writerP);
}

// Writes the taking of one array from the stack.
// firstP is the first array of its segment, which has the bounds.
static void
writeArray(Writer *writerP, const Symbol *arrayP, const Symbol *firstP)
{
const char *typeP;
SourcePos pos;

    pos = arrayP->pos;
    typeP = cType(arrayP->type);
    if( arrayP->arrayPlace == ARRAY_POINTER )
    {
        startLine(writerP, pos);
        writePlace(writerP, arrayP);
        fprintf(writerP->outP, " = (%s*)a_take(%ld * A_ELEMENT(%s), %d)", typeP, arrayP->shapeP->elements,
            elementType(arrayP->type), faultLine(writerP, pos));
        if( !arrayP->shapeP->fromLower && arrayP->shapeP->origin )
        {
            fprintf(writerP->outP, " %c %ld", (arrayP->shapeP->origin > 0)?'-':'+', labs(arrayP->shapeP->origin));
        }
        fputc(';', writerP->outP);
        endLine(writerP);
        return;
    }
    if( arrayP != firstP )
    {
        startLine(writerP, pos);
        writePlace(writerP, arrayP);
        fprintf(writerP->outP, " = ");
        writePlace(writerP, firstP);
        fputc(';', writerP->outP);
        endLine(writerP);
    }
    startLine(writerP, pos);
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, ".a_firstP = (%s*)a_array(", typeP);
    writePlace(writerP, arrayP);
    fprintf(writerP->outP, ".a_dims, %d, A_ELEMENT(%s), %d);", arrayP->dimensions,
        elementType(arrayP->type), faultLine(writerP, pos));
    endLine(writerP);
    writeArrayOrigin(writerP, arrayP, pos);
}

// Writes the taking of a block's arrays from the stack.
static void
writeArrays(Writer *writerP, const Node *blockP)
{
const Node *declarationP;
const Node *segmentP;
const Node *kidP;
const Symbol *firstP;

    for( declarationP = blockP->kidP; declarationP; declarationP = declarationP->nextP )
    {
        if( declarationP->kind != NODE_ARRAYS )
        {
            continue;
        }
        for( segmentP = declarationP->kidP; segmentP; segmentP = segmentP->nextP )
        {
            firstP = NULL;
            for( kidP = segmentP->kidP; kidP && (kidP->kind == NODE_DECLARED); kidP = kidP->nextP )
            {
                if( kidP->symbolP->arrayPlace == ARRAY_STATIC )
                {
                    continue;
                }
                if( !firstP && (kidP->symbolP->arrayPlace == ARRAY_DESCRIBED) )
                {
                    firstP = kidP->symbolP;
                    writeBounds(writerP, segmentP, firstP);
                }
                writeArray(writerP, kidP->symbolP, firstP);
            }
        }
    }
}

// Writes the stack's top being kept in a word, or put back from it.
static void
writeTop(Writer *writerP, const char *nameP, int number, bool isKept)
{
    fprintf(writerP->outP, "%*s", writerP->indent * INDENT, "");
    if( isKept )
    {
        writeWord(writerP, nameP, number);
        fprintf(writerP->outP, " = a_topP;");
    }
    else
    {
        fprintf(writerP->outP, "a_topP = ");
        writeWord(writerP, nameP, number);
        fputc(';', writerP->outP);
    }
    endLine(writerP);
}

// Writes the entry of a block's files into the list of those to close.
static void
writeFiles(Writer *writerP, const Node *blockP)
{
const Node *declarationP;
const Node *kidP;
const FileFacts *factsP;

    for( declarationP = blockP->kidP; declarationP; declarationP = declarationP->nextP )
    {
        if( declarationP->kind != NODE_FILES )
        {
            continue;
        }
        for( kidP = declarationP->kidP; kidP; kidP = kidP->nextP )
        {
            factsP = kidP->symbolP->fileP;
            startLine(writerP, kidP->pos);
            fprintf(writerP->outP, "a_enterFile(&");
            writePlace(writerP, kidP->symbolP);
            fprintf(writerP->outP, ", ");
            writeText(writerP->outP, factsP->nameP);
            fprintf(writerP->outP, ", ");
            writeText(writerP->outP, factsP->optionsP);
            fprintf(writerP->outP, ", %s, %ld, ", !factsP->canWrite?"A_IN":(!factsP->canRead?"A_OUT":"A_IN | A_OUT"),
                factsP->record);
            if( factsP->record )
            {
                writePlace(writerP, kidP->symbolP);
                fprintf(writerP->outP, "_record);");
            }
            else
            {
                fprintf(writerP->outP, "0);");
            }
            endLine(writerP);
        }
    }
}

// Returns true if a statement does nothing, not counting its labels.
static bool
isEmpty(const Node *nodeP)
{
    while( nodeP->kind == NODE_LABELED )
    {
        nodeP = nodeP->kidP;
    }
    return( nodeP->kind == NODE_DUMMY );
}

// Writes the statements of a block or a compound.
// A call can be returned only from the last statement that does anything.
static void
writeRowOfStatements(Writer *writerP, const Node *nodeP)
{
const Node *kidP;
const Node *lastP;
bool isLast;

    lastP = NULL;
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( !isEmpty(kidP) )
        {
            lastP = kidP;
        }
    }
    isLast = writerP->isLast;
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        writerP->isLast = isLast && (kidP == lastP);
        writeStatement(writerP, kidP);
    }
}

// Writes a block, taking its arrays from the stack and giving them back.
static void
writeBlock(Writer *writerP, const Node *nodeP)
{
const Scope *outerP;
int number;

    outerP = writerP->scopeP;
    writerP->scopeP = nodeP->scopeP;
    number = nodeP->scopeP->number;
    if( nodeP->scopeP->takesStack )
    {
        declareWord(writerP, "int *", "a_b", number, false);
        writeTop(writerP, "a_b", number, true);
        writeArrays(writerP, nodeP);
        if( writerP->unitP->landingsP )
        {
            declareWord(writerP, "int *", "a_end", number, false);
            writeTop(writerP, "a_end", number, true);
        }
    }
    writeFiles(writerP, nodeP);
    if( nodeP->scopeP->takesStack || nodeP->scopeP->firstFileP )
    {
        writerP->isLast = false;
    }
    writeRowOfStatements(writerP, nodeP);
    if( nodeP->scopeP->firstFileP )
    {
        writeLeave(writerP, nodeP->scopeP->firstFileP, nodeP->pos);
    }
    if( nodeP->scopeP->takesStack )
    {
        writeTop(writerP, "a_b", number, false);
    }
    writerP->scopeP = outerP;
}

// Writes a statement, or nothing for a declaration.
static void
writeStatement(Writer *writerP, const Node *nodeP)
{
const Scope *outerP;
bool isLast;

    isLast = writerP->isLast;
    startStatement(writerP);
    switch( nodeP->kind )
    {
    case NODE_BLOCK:
        writeBlock(writerP, nodeP);
        break;
    case NODE_COMPOUND:
        writeRowOfStatements(writerP, nodeP);
        break;
    case NODE_LABELED:
        // The semicolon is for a label with no statement after it.
        writeName(writerP->outP, nodeP->symbolP);
        fprintf(writerP->outP, ": ;");
        endLine(writerP);
        writeStatement(writerP, nodeP->kidP);
        break;
    case NODE_ASSIGN:
        writeAssignment(writerP, nodeP);
        break;
    case NODE_CALL:
        writeCallStatement(writerP, nodeP);
        break;
    case NODE_TRANSFER:
        writeTransfer(writerP, nodeP);
        break;
    case NODE_ITEM:
        writeItem(writerP, nodeP);
        break;
    case NODE_GOTO:
        writeGoto(writerP, nodeP->kidP);
        break;
    case NODE_IF:
        writeIf(writerP, nodeP);
        break;
    case NODE_WHILE:
        writerP->isLast = false;
        writeWhile(writerP, nodeP);
        break;
    case NODE_UNTIL:
        writerP->isLast = false;
        writeUntil(writerP, nodeP);
        break;
    case NODE_CASE:
        writeCaseStatement(writerP, nodeP);
        break;
    case NODE_FILL:
        writeFill(writerP, nodeP);
        break;
    case NODE_ASM:
        writeAsm(writerP, nodeP);
        break;
    case NODE_FOR:
        // No expression in the heading uses the scope.
        outerP = writerP->scopeP;
        writerP->scopeP = nodeP->scopeP;
        writerP->isLast = false;
        if( nodeP->kidP->nextP->nextP == nodeP->lastKidP )
        {
            writeSimpleFor(writerP, nodeP->kidP, nodeP->kidP->nextP, nodeP->lastKidP);
        }
        else
        {
            writeListFor(writerP, nodeP);
        }
        writerP->scopeP = outerP;
        break;
    default:
        break;
    }
    writerP->isLast = isLast;
}

// Writes the number of the label a designational expression gives.
// If isJump is true it also leaves the label's landing in a_landP.
static void
writeLabelNumber(Writer *writerP, const Node *nodeP, bool isJump)
{
Symbol *symbolP;
Symbol *outerP;

    symbolP = nodeP->symbolP;
    if( nodeP->kind == NODE_CONDITIONAL )
    {
        fputc('(', writerP->outP);
        writeOperand(writerP, nodeP->kidP);
        fputc('?', writerP->outP);
        writeLabelNumber(writerP, nodeP->kidP->nextP, isJump);
        fputc(':', writerP->outP);
        writeLabelNumber(writerP, nodeP->lastKidP, isJump);
        fputc(')', writerP->outP);
    }
    else if( nodeP->kind == NODE_SUBSCRIPT )
    {
        if( symbolP->isFormal )
        {
            writeNameCall(writerP, symbolP);
            fprintf(writerP->outP, ", ");
        }
        else
        {
            writeName(writerP->outP, symbolP);
            fputc('(', writerP->outP);
            if( (outerP = activationOf(ownerOf(symbolP))) )
            {
                writePath(writerP, outerP);
                fprintf(writerP->outP, ", ");
            }
        }
        writeConverted(writerP, nodeP->kidP, TYPE_INTEGER);
        // In a switch the line is that of the goto which uses it.
        fprintf(writerP->outP, (writerP->unitP->kind == UNIT_SWITCH)?", a_line)":", %d)", faultLine(writerP, nodeP->pos));
    }
    else if( !isJump )
    {
        fprintf(writerP->outP, "%d", symbolP->number);
    }
    else if( isByName(symbolP) && (classOf(symbolP)->form == FORM_LABEL_THUNK) )
    {
        writeNameCall(writerP, symbolP);
        fputc(')', writerP->outP);
    }
    else if( symbolP->isFormal )
    {
        fprintf(writerP->outP, "(a_landP = ");
        writePlace(writerP, symbolP);
        fprintf(writerP->outP, ", ");
        writePlace(writerP, symbolP);
        fprintf(writerP->outP, "_number)");
    }
    else
    {
        fprintf(writerP->outP, "(a_landP = ");
        writeLanding(writerP, ownerOf(symbolP));
        fprintf(writerP->outP, ", %d)", symbolP->number);
    }
}

// Writes the descriptor of a C array that is passed as a parameter.
static void
declareDescriptor(Writer *writerP, const Symbol *arrayP)
{
const ArrayShape *shapeP;
const char *typeP;
const char *castP;
int i;

    shapeP = arrayP->shapeP;
    typeP = describedType(writerP, arrayP->type, arrayP->dimensions);
    fprintf(writerP->staticsP, "static %s ", typeP);
    writeName(writerP->staticsP, arrayP);
    castP = arrayP->isVolatile?arenaPrint(&writerP->compP->arena, "(%s*)", cType(arrayP->type)):"";
    fprintf(writerP->staticsP, "_array = { %s", castP);
    writeName(writerP->staticsP, arrayP);
    if( shapeP->origin )
    {
        fprintf(writerP->staticsP, " %c %ld", (shapeP->origin > 0)?'-':'+', labs(shapeP->origin));
    }
    fprintf(writerP->staticsP, ", %s", castP);
    writeName(writerP->staticsP, arrayP);
    fprintf(writerP->staticsP, ", { ");
    for( i = 0; i < shapeP->dimensions; i++ )
    {
        fprintf(writerP->staticsP, "%s{ %ld, %ld, %ld }", i?", ":"", shapeP->lowersP[i], shapeP->uppersP[i],
            shapeP->stridesP[i]);
    }
    fprintf(writerP->staticsP, " } };\n");
}

// Declares a format's table.
static void
declareFormat(Writer *writerP, const Symbol *symbolP)
{
const FormatWord *wordP;
int count;

    fprintf(writerP->staticsP, "static const int ");
    writeName(writerP->staticsP, symbolP);
    fprintf(writerP->staticsP, "[] = {");
    count = 0;
    for( wordP = symbolP->formatP->wordsP; wordP; wordP = wordP->nextP )
    {
        fprintf(writerP->staticsP, "%s%s", (count % 16)?" ":(count?"\n    ":" "), wordP->textP);
        fprintf(writerP->staticsP, "%s", wordP->nextP?",":" };\n");
        count++;
    }
    if( symbolP->formatP->hasReals )
    {
        writerP->compP->needs |= NEEDS_REALS;
    }
}

// Declares one variable, in the activation, a static or one of the
// function's.
// Notes:
// - The variable of a for list has a value for newStep()'s reason.
static void
declareVariable(Writer *writerP, const Symbol *symbolP)
{
bool isLocal;
FILE *outP;

    if( symbolP->kind == SYM_FORMAT )
    {
        declareFormat(writerP, symbolP);
        return;
    }
    if( symbolP->kind == SYM_FILE )
    {
        outP = placeVariable(writerP, true, false);
        fprintf(outP, "a_file ");
        writeName(outP, symbolP);
        fprintf(outP, ";\n");
        if( symbolP->fileP->record )
        {
            outP = placeVariable(writerP, true, false);
            fprintf(outP, "int ");
            writeName(outP, symbolP);
            fprintf(outP, "_record[%ld];\n", symbolP->fileP->record);
        }
        return;
    }
    if( symbolP->isOwn || ((symbolP->kind == SYM_ARRAY) && (symbolP->arrayPlace == ARRAY_STATIC)) )
    {
        fprintf(writerP->staticsP, "static %s%s", symbolP->isVolatile?"volatile ":"", cType(symbolP->type));
        writeName(writerP->staticsP, symbolP);
        if( symbolP->kind == SYM_ARRAY )
        {
            fprintf(writerP->staticsP, "[%ld]", symbolP->shapeP->elements);
        }
        fprintf(writerP->staticsP, ";\n");
        if( symbolP->isPassed )
        {
            declareDescriptor(writerP, symbolP);
        }
        return;
    }
    isLocal = !writerP->unitP->hasActivation && !symbolP->isShared && (symbolP->kind != SYM_ARRAY);
    outP = placeVariable(writerP, !isLocal, false);
    if( symbolP->kind != SYM_ARRAY )
    {
        fprintf(outP, "%s%s", symbolP->isVolatile?"volatile ":"", cType(symbolP->type));
    }
    else if( symbolP->arrayPlace == ARRAY_POINTER )
    {
        fprintf(outP, "%s*", cType(symbolP->type));
    }
    else
    {
        fprintf(outP, "%s ", describedType(writerP, symbolP->type, symbolP->dimensions));
    }
    writeName(outP, symbolP);
    fprintf(outP, "%s;\n", (symbolP->controlsList && isLocal)?" = 0":"");
}

// Declares every variable under the node but those of procedures within it.
static void
declareVariables(Writer *writerP, const Node *nodeP)
{
const Node *kidP;

    if( nodeP->kind == NODE_DECLARED )
    {
        declareVariable(writerP, nodeP->symbolP);
        return;
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( (kidP->kind > NODE_CONDITIONAL) && (kidP->kind != NODE_PROCEDURE) )
        {
            declareVariables(writerP, kidP);
        }
    }
}

// Returns true if a formal parameter is copied when its procedure begins so
// the C parameter has another name.
static bool
isCopied(const Unit *unitP, const Symbol *formalP)
{
    return( unitP->hasActivation || formalP->isShared || ((formalP->kind == SYM_ARRAY) && formalP->byValue)
        || ((formalP->kind == SYM_LABEL) && formalP->byValue && (classOf(formalP)->form == FORM_LABEL_THUNK)) );
}

// Writes the C parameters for a procedure's formal parameters.
// commaP goes before the first.
static void
writeParameters(Writer *writerP, FILE *outP, const Unit *unitP, const char *commaP)
{
const Symbol *formalP;
Part parts[MAX_PARTS];
int count;
int i;

    for( formalP = firstFormal(unitP->symbolP); formalP; formalP = formalP->nextP )
    {
        count = listParts(writerP, formalP, false, parts);
        for( i = 0; i < count; i++ )
        {
            fprintf(outP, "%s%s", commaP, parts[i].typeP);
            writeName(outP, formalP);
            fprintf(outP, "%s%s", parts[i].suffixP, isCopied(unitP, formalP)?"_in":"");
            commaP = ", ";
        }
    }
    if( !*commaP )
    {
        fprintf(outP, "void");
    }
}

// Returns the C type of what a function gives, ready for its name.
static const char *
unitType(const Unit *unitP)
{
const NameClass *classP;

    classP = unitP->classP;
    if( (unitP->kind == UNIT_PROCEDURE) || (unitP->kind == UNIT_ADAPTER) )
    {
        return( resultType(unitP->symbolP->type) );
    }
    if( (unitP->kind != UNIT_THUNK) || (classP->kind == SYM_LABEL) )
    {
        return( "int " );
    }
    switch( classP->form )
    {
    case FORM_REFERENCE:
        return( "int *" );
    case FORM_ADDRESS_THUNK:
        return( (classP->type == TYPE_REAL)?"float *":((classP->type == TYPE_LONG)?"double *":"int *") );
    default:
        return( cType(classP->type) );
    }
}

// Writes the heading of a C function, on two lines, or on one for a prototype.
static void
writeHeading(Writer *writerP, FILE *outP, const Unit *unitP, bool isPrototype)
{
Symbol *outerP;
const char *commaP;

    // c1 finds a break's procedure only if it is not static.
    fprintf(outP, "%s%s%s", (unitP->symbolP && unitP->symbolP->isInterrupt)?"":"static ", unitType(unitP), isPrototype?"":"\n");
    writeUnitName(outP, unitP);
    fputc('(', outP);
    commaP = "";
    if( unitP->classP )
    {
        needClass(writerP, unitP->classP);
        fprintf(outP, "struct a_C%d *a_envP", unitP->classP->number);
        commaP = ", ";
    }
    else
    {
        // A procedure is given the activation outside it and a switch the one it is in.
        outerP = activationOf((unitP->kind == UNIT_SWITCH)?unitP->homeP:ownerOf(unitP->symbolP));
        if( outerP )
        {
            writeFrame(outP, outerP);
            fprintf(outP, " *%s", unitP->hasActivation?"a_outerP":"a_f");
            commaP = ", ";
        }
    }
    if( (unitP->kind == UNIT_PROCEDURE) || (unitP->kind == UNIT_ADAPTER) )
    {
        writeParameters(writerP, outP, unitP, commaP);
    }
    else if( unitP->kind != UNIT_THUNK )
    {
        fprintf(outP, "%sint a_index, int a_line", commaP);
    }
    fputc(')', outP);
}

// Writes the taking of the procedure's activation from the stack.
static void
writeTaking(Writer *writerP, const Unit *unitP)
{
Symbol *outerP;
SourcePos pos;

    pos = unitP->symbolP->pos;
    writeFrame(writerP->localsP, unitP->symbolP);
    fprintf(writerP->localsP, " *a_f;\n");
    startLine(writerP, pos);
    fprintf(writerP->outP, "a_f = (");
    writeFrame(writerP->outP, unitP->symbolP);
    fprintf(writerP->outP, " *)a_topP;");
    endLine(writerP);
    startLine(writerP, pos);
    fprintf(writerP->outP, "if( (a_topP = a_topP + A_WORDS(");
    writeFrame(writerP->outP, unitP->symbolP);
    fprintf(writerP->outP, ")) > a_limitP )");
    endLine(writerP);
    openBrace(writerP);
    startLine(writerP, pos);
    fprintf(writerP->outP, "a_full(%d);", faultLine(writerP, pos));
    endLine(writerP);
    closeBrace(writerP);
    if( (outerP = activationOf(ownerOf(unitP->symbolP))) )
    {
        fprintf(writerP->fieldsP, "%*s", INDENT, "");
        writeFrame(writerP->fieldsP, outerP);
        fprintf(writerP->fieldsP, " *a_upP;\n");
        startLine(writerP, pos);
        fprintf(writerP->outP, "a_f->a_upP = ");
        if( unitP->classP )
        {
            fputc('(', writerP->outP);
            writeFrame(writerP->outP, outerP);
            fprintf(writerP->outP, " *)a_envP;");
        }
        else
        {
            fprintf(writerP->outP, "a_outerP;");
        }
        endLine(writerP);
    }
}

// Writes the call that copies an array's elements.
// One whose actuals have several types is told which this one has.
static void
writeElementCopy(Writer *writerP, const Symbol *formalP, SourcePos pos)
{
bool isMixedArray;

    isMixedArray = classOf(formalP)->isMixed;
    startLine(writerP, pos);
    if( isMixedArray )
    {
        openLinuxCall(writerP, "a_copyMixed");
    }
    else
    {
        fprintf(writerP->outP, "a_copy(");
    }
    fprintf(writerP->outP, "(int *)");
    writePlace(writerP, formalP);
    fprintf(writerP->outP, ".a_firstP, ");
    if( isMixedArray )
    {
        fprintf(writerP->outP, "%s, ", typeCode(formalP->type));
    }
    fprintf(writerP->outP, "(const int *)");
    writeName(writerP->outP, formalP);
    fprintf(writerP->outP, "_in->a_firstP, ");
    if( isMixedArray )
    {
        writeName(writerP->outP, formalP);
        fprintf(writerP->outP, "_type_in, ");
    }
    fprintf(writerP->outP, "a_elements(");
    writePlace(writerP, formalP);
    fprintf(writerP->outP, ".a_dims, %d)", formalP->dimensions);
    if( !isMixedArray && isRealType(formalP->type) )
    {
        fprintf(writerP->outP, " * A_ELEMENT(%s)", elementType(formalP->type));
    }
    if( isMixedArray )
    {
        closeLinuxCall(writerP, pos);
    }
    else
    {
        fputc(')', writerP->outP);
    }
    fputc(';', writerP->outP);
    endLine(writerP);
}

// Writes the copy of an array that is passed by value, on the stack.
static void
writeArrayCopy(Writer *writerP, const Symbol *formalP, SourcePos pos)
{
    startLine(writerP, pos);
    fprintf(writerP->outP, "a_copy((int *)");
    writePlace(writerP, formalP);
    fprintf(writerP->outP, ".a_dims, (const int *)");
    writeName(writerP->outP, formalP);
    fprintf(writerP->outP, "_in->a_dims, %d * A_ELEMENT(a_dim));", formalP->dimensions);
    endLine(writerP);
    startLine(writerP, pos);
    writePlace(writerP, formalP);
    fprintf(writerP->outP, ".a_firstP = (%s*)a_take(a_elements(", cType(formalP->type));
    writePlace(writerP, formalP);
    fprintf(writerP->outP, ".a_dims, %d) * A_ELEMENT(%s), %d);", formalP->dimensions,
        elementType(formalP->type), faultLine(writerP, pos));
    endLine(writerP);
    writeArrayOrigin(writerP, formalP, pos);
    writeElementCopy(writerP, formalP, pos);
}

// Declares where one formal parameter is kept and writes the copy.
static void
writeCopy(Writer *writerP, const Unit *unitP, const Symbol *formalP)
{
Part parts[MAX_PARTS];
FILE *outP;
int count;
SourcePos pos;
int i;

    pos = unitP->symbolP->pos;
    count = listParts(writerP, formalP, true, parts);
    for( i = 0; i < count; i++ )
    {
        outP = placeVariable(writerP, formalP->isShared || (formalP->kind == SYM_ARRAY), false);
        fprintf(outP, "%s", parts[i].typeP);
        writeName(outP, formalP);
        fprintf(outP, "%s;\n", parts[i].suffixP);
    }
    if( (formalP->kind == SYM_ARRAY) && formalP->byValue )
    {
        writeArrayCopy(writerP, formalP, pos);
        return;
    }
    if( (formalP->kind == SYM_LABEL) && formalP->byValue && (classOf(formalP)->form == FORM_LABEL_THUNK) )
    {
        startLine(writerP, pos);
        writePlace(writerP, formalP);
        fprintf(writerP->outP, "_number = ");
        writeName(writerP->outP, formalP);
        fprintf(writerP->outP, "_in(");
        writeName(writerP->outP, formalP);
        fprintf(writerP->outP, "_env_in);");
        endLine(writerP);
        startLine(writerP, pos);
        writePlace(writerP, formalP);
        fprintf(writerP->outP, " = a_landP;");
        endLine(writerP);
        return;
    }
    for( i = 0; i < count; i++ )
    {
        startLine(writerP, pos);
        writePlace(writerP, formalP);
        fprintf(writerP->outP, "%s = ", parts[i].suffixP);
        writeName(writerP->outP, formalP);
        fprintf(writerP->outP, "%s_in;", parts[i].suffixP);
        endLine(writerP);
    }
}

// Writes the closing of the files that a jump to a landing leaves.
static void
writeLandingFiles(Writer *writerP, const Symbol *labelP)
{
const Scope *scopeP;

    for( scopeP = labelP->scopeP; scopeP && !scopeP->lastFileP && (scopeP->kind != SCOPE_FORMALS);
        scopeP = scopeP->outerP )
    {
    }
    fprintf(writerP->outP, "%*sa_leave(", writerP->indent * INDENT, "");
    if( scopeP && scopeP->lastFileP )
    {
        fputc('&', writerP->outP);
        writePlace(writerP, scopeP->lastFileP);
    }
    else
    {
        writeWord(writerP, "a_files", 0);
    }
    fprintf(writerP->outP, ", %d);", faultLine(writerP, labelP->pos));
    endLine(writerP);
}

// Writes the landing, to which a goto in another procedure comes back.
static void
writeLandings(Writer *writerP, const Unit *unitP)
{
const LabelList *listP;
const Scope *scopeP;
bool keeps;

    keeps = keepsTransfer(writerP, unitP);
    if( unitP->hasActivation )
    {
        fprintf(writerP->fieldsP, "%*sa_landing a_land;\n", INDENT, "");
    }
    else
    {
        fprintf(writerP->staticsP, "static a_landing a_land_");
        if( unitP->symbolP )
        {
            writeName(writerP->staticsP, unitP->symbolP);
        }
        fprintf(writerP->staticsP, "%s;\n", unitP->symbolP?"":"main");
    }
    if( writerP->compP->usesStack )
    {
        declareWord(writerP, "int *", "a_base", 0, false);
        writeTop(writerP, "a_base", 0, true);
    }
    if( writerP->compP->hasFiles )
    {
        declareWord(writerP, "a_file *", "a_files", 0, false);
        fprintf(writerP->outP, "%*s", writerP->indent * INDENT, "");
        writeWord(writerP, "a_files", 0);
        fprintf(writerP->outP, " = a_filesP;");
        endLine(writerP);
    }
    fprintf(writerP->outP, "%*sswitch( setjmp((", writerP->indent * INDENT, "");
    writeLanding(writerP, unitP->homeP);
    fprintf(writerP->outP, ")->a_where) )");
    endLine(writerP);
    openBrace(writerP);
    for( listP = unitP->landingsP; listP; listP = listP->nextP )
    {
        writeCase(writerP, listP->labelP->number);
        writerP->indent++;
        if( keeps )
        {
            writeOuterTransfer(writerP, false);
        }
        if( writerP->compP->hasFiles )
        {
            writeLandingFiles(writerP, listP->labelP);
        }
        if( writerP->compP->usesStack )
        {
            for( scopeP = listP->labelP->scopeP; scopeP && !scopeP->takesStack && (scopeP->kind != SCOPE_FORMALS);
                scopeP = scopeP->outerP )
            {
            }
            if( scopeP && scopeP->takesStack )
            {
                writeTop(writerP, "a_end", scopeP->number, false);
            }
            else
            {
                writeTop(writerP, "a_base", 0, false);
            }
        }
        fprintf(writerP->outP, "%*sgoto ", writerP->indent * INDENT, "");
        writeName(writerP->outP, listP->labelP);
        fputc(';', writerP->outP);
        endLine(writerP);
        writerP->indent--;
    }
    closeBrace(writerP);
}

// Declares what a procedure needs along with its variables and writes what it
// does before its body.
static void
writeEntry(Writer *writerP, const Unit *unitP)
{
Symbol *procedureP;
const Symbol *formalP;
FILE *outP;

    procedureP = unitP->symbolP;
    if( unitP->isRecursive && writerP->compP->isLinux )
    {
        startLine(writerP, procedureP->pos);
        fprintf(writerP->outP, "A_DEEP(%d);", faultLine(writerP, procedureP->pos));
        endLine(writerP);
    }
    if( unitP->hasActivation )
    {
        writeTaking(writerP, unitP);
    }
    if( procedureP->type != TYPE_NONE )
    {
        outP = placeVariable(writerP, procedureP->isShared, false);
        fprintf(outP, "%s", cType(procedureP->type));
        writeName(outP, procedureP);
        fprintf(outP, "_value;\n");
        if( testsValues(writerP) )
        {
            outP = placeVariable(writerP, procedureP->isShared, false);
            fprintf(outP, "int ");
            writeName(outP, procedureP);
            fprintf(outP, "_set;\n");
            startLine(writerP, procedureP->pos);
            writeResult(writerP, procedureP, "_set");
            fprintf(writerP->outP, " = 0;");
            endLine(writerP);
        }
    }
    if( unitP->hasValueArrays && !unitP->hasActivation )
    {
        declareWord(writerP, "int *", "a_start", 0, false);
        writeTop(writerP, "a_start", 0, true);
    }
    for( formalP = procedureP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
    {
        if( isCopied(unitP, formalP) )
        {
            writeCopy(writerP, unitP, formalP);
        }
    }
    if( keepsTransfer(writerP, unitP) )
    {
        declareWord(writerP, "a_transfer ", "a_outer", 0, false);
        writeOuterTransfer(writerP, true);
    }
    if( unitP->landingsP )
    {
        writeLandings(writerP, unitP);
    }
}

// Writes the stack being put back at a procedure's end.
static void
writeRelease(Writer *writerP, const Unit *unitP)
{
    if( unitP->hasActivation )
    {
        writeLine(writerP, "a_topP = (int *)a_f;");
    }
    else if( unitP->hasValueArrays )
    {
        writeTop(writerP, "a_start", 0, false);
    }
}

// Returns true if a call that ends a procedure can be returned, because the
// procedure has nothing to restore after the call.
static bool
canReturnCalls(const Writer *writerP, const Unit *unitP)
{
    return( unitP->isRecursive && (unitP->symbolP->type != TYPE_NONE) && !unitP->hasActivation
        && !unitP->hasValueArrays && !unitP->landingsP && !keepsTransfer(writerP, unitP) );
}

// Writes the return of a function's value.
static void
writeReturn(Writer *writerP, const Unit *unitP)
{
Symbol *procedureP;

    procedureP = unitP->symbolP;
    if( (procedureP->type != TYPE_NONE) && testsValues(writerP) )
    {
        startLine(writerP, procedureP->pos);
        fprintf(writerP->outP, "if( !");
        writeResult(writerP, procedureP, "_set");
        fprintf(writerP->outP, " )");
        endLine(writerP);
        openBrace(writerP);
        startLine(writerP, procedureP->pos);
        fprintf(writerP->outP, "a_noValue(\"%s\", %d);", procedureP->nameP, faultLine(writerP, procedureP->pos));
        endLine(writerP);
        closeBrace(writerP);
    }
    writeRelease(writerP, unitP);
    if( procedureP->type == TYPE_NONE )
    {
        return;
    }
    startLine(writerP, procedureP->pos);
    fprintf(writerP->outP, "return( ");
    writeVariable(writerP, procedureP, procedureP->pos);
    fprintf(writerP->outP, " );");
    endLine(writerP);
}

// Writes the body of an adapter, a call of the procedure it stands for.
static void
writeAdapter(Writer *writerP, const Unit *unitP)
{
const Symbol *formalP;
const Node *callP;
Type type;

    callP = unitP->nodeP->kidP;
    type = unitP->symbolP->type;
    if( unitP->isMismatched )
    {
        startLine(writerP, callP->pos);
        fprintf(writerP->outP, "a_badParameters(\"%s\", %d);", callP->textP, faultLine(writerP, callP->pos));
        endLine(writerP);
        if( type != TYPE_NONE )
        {
            writeLine(writerP, "return( 0 );");
        }
        return;
    }
    if( unitP->hasActivation )
    {
        writeTaking(writerP, unitP);
    }
    for( formalP = unitP->symbolP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
    {
        if( isCopied(unitP, formalP) )
        {
            writeCopy(writerP, unitP, formalP);
        }
    }
    if( type == TYPE_NONE )
    {
        writeStatement(writerP, callP);
        writeRelease(writerP, unitP);
        return;
    }
    if( unitP->hasActivation )
    {
        fprintf(writerP->localsP, "%sa_result;\n", cType(type));
    }
    startLine(writerP, callP->pos);
    fprintf(writerP->outP, "%s", unitP->hasActivation?"a_result = ":"return( ");
    writeConverted(writerP, callP, type);
    fprintf(writerP->outP, "%s;", unitP->hasActivation?"":" )");
    endLine(writerP);
    if( unitP->hasActivation )
    {
        writeRelease(writerP, unitP);
        writeLine(writerP, "return( a_result );");
    }
}

// Writes the body of a switch's function, which returns a label's number.
static void
writeSwitchBody(Writer *writerP, const Symbol *switchP)
{
const Node *kidP;
int number;

    startLine(writerP, switchP->pos);
    fprintf(writerP->outP, "switch( a_index )");
    endLine(writerP);
    openBrace(writerP);
    number = 0;
    for( kidP = switchP->nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        startStatement(writerP);
        writeCase(writerP, ++number);
        writerP->indent++;
        startLine(writerP, kidP->pos);
        fprintf(writerP->outP, "return( ");
        writeLabelNumber(writerP, kidP, switchP->escapes);
        fprintf(writerP->outP, " );");
        endLine(writerP);
        writerP->indent--;
    }
    closeBrace(writerP);
    writeLine(writerP, "a_badSwitch(a_index, a_line);");
    writeLine(writerP, "return( 0 );");
}

// Writes the body of a thunk, which evaluates an actual parameter.
static void
writeThunk(Writer *writerP, const Unit *unitP)
{
const NameClass *classP;
const Node *nodeP;

    classP = unitP->classP;
    nodeP = unitP->nodeP;
    if( (classP->kind == SYM_VARIABLE) && (classP->form == FORM_REFERENCE) && !isVariableNode(nodeP) )
    {
        // What is there is used before the thunk can be called again.
        fprintf(writerP->localsP, "static %sa_value;\n", cType(classP->type));
        startLine(writerP, nodeP->pos);
        fprintf(writerP->outP, "a_value = ");
        writeConverted(writerP, nodeP, classP->type);
        fputc(';', writerP->outP);
        endLine(writerP);
        writeLine(writerP, isRealType(classP->type)?"return( (int *)&a_value );":"return( &a_value );");
        return;
    }
    startLine(writerP, nodeP->pos);
    fprintf(writerP->outP, "return( ");
    if( classP->kind == SYM_LABEL )
    {
        writeLabelNumber(writerP, nodeP, true);
    }
    else if( classP->form == FORM_VALUE_THUNK )
    {
        writeConverted(writerP, nodeP, classP->type);
    }
    else
    {
        fprintf(writerP->outP, "%s", ((classP->form == FORM_REFERENCE) && isRealType(nodeP->type))?"(int *)":"");
        writeAddress(writerP, nodeP);
    }
    fprintf(writerP->outP, " );");
    endLine(writerP);
}

// Writes the call of a switch's function by the one that is passed for it.
static void
writeSwitchAdapter(Writer *writerP, const Unit *unitP)
{
Symbol *outerP;

    startLine(writerP, unitP->symbolP->pos);
    fprintf(writerP->outP, "return( ");
    writeName(writerP->outP, unitP->symbolP);
    fputc('(', writerP->outP);
    if( (outerP = currentActivation(writerP)) )
    {
        writePath(writerP, outerP);
        fprintf(writerP->outP, ", ");
    }
    fprintf(writerP->outP, "a_index, a_line) );");
    endLine(writerP);
}

// Declares a_f in a function that is passed, from the activation it is given.
static void
declareGiven(Writer *writerP, const Unit *unitP)
{
Symbol *outerP;

    outerP = currentActivation(writerP);
    if( unitP->classP && !unitP->hasActivation && outerP )
    {
        writeFrame(writerP->localsP, outerP);
        fprintf(writerP->localsP, " *a_f = (");
        writeFrame(writerP->localsP, outerP);
        fprintf(writerP->localsP, " *)a_envP;\n");
    }
}

// Writes the closing of the files that -channel gave channels.
// Notes:
// - Leaving the program would close them, but not report what a device could
//   not take.
static void
writeGivenLeave(Writer *writerP)
{
int i;

    for( i = 0; i < writerP->optionsP->channelCount; i++ )
    {
        if( !isConsole(&writerP->optionsP->channelsP[i]) )
        {
            startLine(writerP, writerP->compP->endPos);
            fprintf(writerP->outP, "a_leave(0, %d);", faultLine(writerP, writerP->compP->endPos));
            endLine(writerP);
            return;
        }
    }
}

// Writes the statements of a C function and declares its variables.
static void
writeUnitBody(Writer *writerP, const Unit *unitP)
{
    declareGiven(writerP, unitP);
    writerP->isLast = false;
    switch( unitP->kind )
    {
    case UNIT_PROGRAM:
        declareVariables(writerP, unitP->nodeP);
        if( writerP->compP->usesStack && writerP->compP->isNative )
        {
            fprintf(writerP->outP, "%*sa_startStack(%d);", INDENT, "", writerP->optionsP->stackWords);
            endLine(writerP);
        }
        else if( writerP->compP->usesStack )
        {
            fprintf(writerP->staticsP, "static int a_stack[%d]%s;\n", writerP->optionsP->stackWords,
                writerP->compP->isLinux?" A_ALIGNED":"");
            writeLine(writerP, "a_topP = a_stack;");
            fprintf(writerP->outP, "%*sa_limitP = a_stack + %d;", INDENT, "", writerP->optionsP->stackWords);
            endLine(writerP);
        }
        if( unitP->landingsP )
        {
            writeLandings(writerP, unitP);
        }
        writeStatement(writerP, unitP->nodeP);
        writeGivenLeave(writerP);
        writeLine(writerP, "return( 0 );");
        break;
    case UNIT_PROCEDURE:
        declareVariables(writerP, unitP->nodeP);
        writeEntry(writerP, unitP);
        if( unitP->symbolP->isList )
        {
            writeList(writerP, unitP->nodeP->kidP);
        }
        else
        {
            writerP->isLast = canReturnCalls(writerP, unitP);
            writeStatement(writerP, unitP->nodeP->kidP);
        }
        writeReturn(writerP, unitP);
        break;
    case UNIT_ADAPTER:
        writeAdapter(writerP, unitP);
        break;
    case UNIT_SWITCH:
        writeSwitchBody(writerP, unitP->symbolP);
        break;
    case UNIT_SWITCH_ADAPTER:
        writeSwitchAdapter(writerP, unitP);
        break;
    default:
        writeThunk(writerP, unitP);
        break;
    }
}

// Writes the structure of a procedure's activation.
static void
writeActivation(Writer *writerP, const Unit *unitP, Buffer *fieldsP)
{
    fflush(fieldsP->fileP);
    if( !unitP->hasActivation )
    {
        closeBuffer(fieldsP, writerP->framesP);
        return;
    }
    writeFrame(writerP->typesP, unitP->symbolP);
    fprintf(writerP->typesP, ";\n");
    writeFrame(writerP->framesP, unitP->symbolP);
    fprintf(writerP->framesP, "\n{\n");
    if( !fieldsP->length )
    {
        // C has no empty structure.
        fprintf(writerP->framesP, "%*sint a_none;\n", INDENT, "");
    }
    closeBuffer(fieldsP, writerP->framesP);
    fprintf(writerP->framesP, "};\n\n");
}

// Returns the place of a C function's ALGOL.
static SourcePos
placeOf(const Unit *unitP)
{
    return( (unitP->kind == UNIT_THUNK)?unitP->nodeP->pos:unitP->symbolP->pos );
}

// Writes the files that -channel gives channels, and gives them.
// They are entered before those of the program, so a goto never closes them.
static void
writeGivenChannels(const Writer *writerP, FILE *outP)
{
const GivenChannel *givenP;
int i;

    for( i = 0; i < writerP->optionsP->channelCount; i++ )
    {
        givenP = &writerP->optionsP->channelsP[i];
        if( isConsole(givenP) )
        {
            fprintf(outP, "%*sa_setChannel(%d, &a_console, 0);\n", INDENT, "", givenP->number);
            continue;
        }
        fprintf(writerP->staticsP, "static a_file a_given%d;\n", i);
        fprintf(outP, "%*sa_enterFile(&a_given%d, ", INDENT, "", i);
        writeText(outP, givenP->fileNameP);
        fprintf(outP, ", ");
        writeText(outP, givenP->optionsP);
        fprintf(outP, ", A_IN | A_OUT, 0, 0);\n");
        fprintf(outP, "%*sa_setChannel(%d, &a_given%d, 0);\n", INDENT, "", givenP->number, i);
    }
}

// Writes what -channel, -wait and -timing do at the start of the program.
// Every other function must have been written as well as the program's body since
// only then is it known whether the console is used.
static void
writeOpening(const Writer *writerP, FILE *outP)
{
    writeGivenChannels(writerP, outP);
    if( writerP->optionsP->wait
        && (writerP->compP->usesConsole || (writerP->usesMoved && writerP->setsChannels)) )
    {
        writerP->compP->needs |= NEEDS_TIME;
        fprintf(outP, "%*sa_wait();\n", INDENT, "");
    }
    if( writerP->optionsP->timing )
    {
        writerP->compP->needs |= NEEDS_TIME;
        fprintf(outP, "%*sa_startTiming();\n", INDENT, "");
    }
}

// Writes one C function to the file.
static void
writeFunction(Writer *writerP, const Unit *unitP, FILE *outP)
{
Buffer body;
Buffer locals;
Buffer fields;

    openBuffer(&body);
    openBuffer(&locals);
    openBuffer(&fields);
    writerP->unitP = unitP;
    writerP->scopeP = NULL;
    writerP->outP = body.fileP;
    writerP->localsP = locals.fileP;
    writerP->fieldsP = fields.fileP;
    writerP->indent = 1;
    writerP->cLine = 0;
    writerP->maxChecks = 0;
    memset(writerP->maxPointers, 0, sizeof(writerP->maxPointers));
    memset(writerP->hasValue, 0, sizeof(writerP->hasValue));
    writerP->tablesP = NULL;
    writerP->tables = 0;
    writerP->loops = 0;
    writerP->quits = 0;
    writerP->quit = 0;
    writerP->copies = 0;
    if( unitP->kind != UNIT_PROGRAM )
    {
        writeSourceLine(writerP, outP, placeOf(unitP));
    }
    startStatement(writerP);
    writeUnitBody(writerP, unitP);
    if( unitP->kind == UNIT_PROGRAM )
    {
        fprintf(outP, "int\n%s(void)", writerP->compP->isNative?"a_program":"main");
    }
    else
    {
        writeHeading(writerP, outP, unitP, false);
    }
    fprintf(outP, "\n{\n");
    fflush(locals.fileP);
    if( locals.length )
    {
        fputc('\n', locals.fileP);
    }
    closeBuffer(&locals, outP);
    if( unitP->kind == UNIT_PROGRAM )
    {
        writeOpening(writerP, outP);
    }
    closeBuffer(&body, outP);
    fprintf(outP, "}\n\n");
    writeActivation(writerP, unitP, &fields);
}

// Writes the structure that holds the address of an adapter whose class C
// cannot name.
static void
writeBox(Writer *writerP, const Unit *unitP)
{
    if( unitP->classP && unitP->classP->isBoxed )
    {
        fprintf(writerP->boxesP, "static const struct a_B%d a_box_", unitP->classP->number);
        writeUnitName(writerP->boxesP, unitP);
        fprintf(writerP->boxesP, " = { ");
        writeUnitName(writerP->boxesP, unitP);
        fprintf(writerP->boxesP, " };\n");
    }
}

// Copies a part of the file and frees it, with a blank line after it if it
// has anything.
static void
closePart(Buffer *bufferP, FILE *outP)
{
    fflush(bufferP->fileP);
    if( bufferP->length )
    {
        fputc('\n', bufferP->fileP);
    }
    closeBuffer(bufferP, outP);
}

// Returns the words to ask c1 for its recursion stack, when a60's has
// stackWords.
static int
callWords(int stackWords)
{
int left;

    left = BOTH_STACKS - stackWords;
    if( left < LEAST_LEFT )
    {
        left = LEAST_LEFT;
    }
    if( stackWords < MIN_CALL_WORDS )
    {
        return MIN_CALL_WORDS;
    }
    return (stackWords < left)?stackWords:left;
}

// Writes a comment with the parts of the library that c1 or gcc must be given.
// For c1 it also writes the pragma that gives the devices.
static void
writeNeeds(FILE *outP, const Compiler *compP)
{
const char *textsPP[MAX_LIBRARY];
const Device *devicesP;
const Device *deviceP;
int count;
int i;

    devicesP = compP->isLinux?NULL:compP->devicesP;
    if( compP->needs )
    {
        count = libraryOptions(compP->needs, textsPP);
        count += libraryFiles(compP->needs, textsPP + count);
        fprintf(outP, "// %s needs", compP->isLinux?"gcc":"c1");
        for( i = 0; i < count; i++ )
        {
            fprintf(outP, " %s", textsPP[i]);
        }
        fprintf(outP, "\n");
    }
    if( devicesP )
    {
        fprintf(outP, "#pragma device(");
        for( deviceP = devicesP; deviceP; deviceP = deviceP->nextP )
        {
            fprintf(outP, "%s", deviceP->nameP);
            if( deviceP->argumentsP )
            {
                fprintf(outP, "(%s)", deviceP->argumentsP);
            }
            fprintf(outP, "%s", deviceP->nextP?", ":"");
        }
        fprintf(outP, ")\n");
    }
    if( compP->needs || devicesP )
    {
        fprintf(outP, "\n");
    }
}

// Returns true if an external before this one in the list has the same C name,
// or if byHeader is true the same header.
static bool
isListed(const Symbol *firstP, const Symbol *symbolP, bool byHeader)
{
    for( ; firstP != symbolP; firstP = firstP->nextListedP )
    {
        if( byHeader?(firstP->headerP && !strcmp(firstP->headerP, symbolP->headerP)):
            !strcmp(firstP->cNameP, symbolP->cNameP) )
        {
            return( true );
        }
    }
    return( false );
}

// Writes the headers of the external procedures and the prototypes of those
// that have none.
// Notes:
// - A program for Linux cannot call a procedure of a device that Linux does not
//   have, that device's header is left out.
static void
writeExternals(FILE *outP, const Compiler *compP)
{
const Symbol *listP;
const Symbol *symbolP;
const Symbol *formalP;

    listP = compP->externalsP;
    for( symbolP = listP; symbolP; symbolP = symbolP->nextListedP )
    {
        if( symbolP->headerP && !isListed(listP, symbolP, true)
            && !(compP->isLinux && isDeviceHeader(symbolP->headerP)) )
        {
            fprintf(outP, "#include \"%s\"\n", symbolP->headerP);
        }
    }
    for( symbolP = listP; symbolP; symbolP = symbolP->nextListedP )
    {
        if( symbolP->headerP || isListed(listP, symbolP, false) )
        {
            continue;
        }
        fprintf(outP, "%s%s(", resultType(symbolP->type), symbolP->cNameP);
        for( formalP = firstFormal(symbolP); formalP; formalP = formalP->nextP )
        {
            fprintf(outP, "%s%s%s", cType(formalP->type), (formalP->byAddress || (formalP->kind == SYM_ARRAY))?"*":"",
                formalP->nextP?", ":"");
        }
        fprintf(outP, "%s);\n", firstFormal(symbolP)?"":"void");
    }
    if( listP )
    {
        fputc('\n', outP);
    }
}

// Tells c1 of the interrupt procedures.
static void
writeInterrupts(FILE *outP, const Symbol *listP)
{
    if( !listP )
    {
        return;
    }
    fprintf(outP, "%s", (listP->channel >= 0)?"#pragma sbs16\n":"");
    for( ; listP; listP = listP->nextListedP )
    {
        fprintf(outP, "#pragma interrupt(");
        writeName(outP, listP);
        fprintf(outP, (listP->channel >= 0)?", %d)\n":")\n", listP->channel);
    }
    fputc('\n', outP);
}

// Writes the names of the included files a fault can be in, for the library.
// They are without their directories, since they are printed on a console.
static void
writeFileNames(FILE *outP, const Writer *writerP)
{
const char *baseP;
int last;
int i;

    if( !(writerP->compP->needs & NEEDS_NAMES) )
    {
        return;
    }
    last = 0;
    for( i = 0; i < MAX_NAMED; i++ )
    {
        last = writerP->namesPP[i]?i:last;
    }
    fprintf(outP, "const char *const a_fileNames[] = { ");
    for( i = 0; i <= last; i++ )
    {
        baseP = writerP->namesPP[i]?strrchr(writerP->namesPP[i], '/'):NULL;
        writeText(outP, baseP?(baseP + 1):writerP->namesPP[i]);
        fprintf(outP, "%s", (i < last)?", ":" };\n\n");
    }
}

// Writes the program as C.
void
writeProgram(Compiler *compP, const WriteOptions *optionsP, FILE *outP)
{
Writer writer;
Buffer types;
Buffer frames;
Buffer statics;
Buffer prototypes;
Buffer boxes;
Buffer functions;
const Unit *unitP;
const Device *deviceP;
int i;

    memset(&writer, 0, sizeof(writer));
    writer.compP = compP;
    compP->needs = (compP->hasFiles?NEEDS_FILES:0) | ((compP->isLinux && optionsP->check)?NEEDS_CHECK:0)
        | (optionsP->channelCount?(NEEDS_CHANNELS | NEEDS_FILES):0);
    for( i = 0; i < optionsP->channelCount; i++ )
    {
        if( !isConsole(&optionsP->channelsP[i]) )
        {
            addFileDevices(compP, optionsP->channelsP[i].fileNameP);
        }
    }
    if( optionsP->buffered )
    {
        bufferHostFiles(compP);
    }
    for( deviceP = compP->devicesP; deviceP; deviceP = deviceP->nextP )
    {
        // "open" can also put the console's program on another device.
        compP->needs |= NEEDS_FILES | (strcmp(deviceP->nameP, "lpt")?0:NEEDS_PRINTER);
    }
    writer.optionsP = optionsP;
    openBuffer(&types);
    openBuffer(&frames);
    openBuffer(&statics);
    openBuffer(&prototypes);
    openBuffer(&boxes);
    openBuffer(&functions);
    writer.typesP = types.fileP;
    writer.framesP = frames.fileP;
    writer.staticsP = statics.fileP;
    writer.boxesP = boxes.fileP;
    for( unitP = compP->unitsP; unitP; unitP = unitP->nextP )
    {
        writeFunction(&writer, unitP, functions.fileP);
        writeHeading(&writer, prototypes.fileP, unitP, true);
        fprintf(prototypes.fileP, ";\n");
        writeBox(&writer, unitP);
    }
    writeFunction(&writer, compP->programUnitP, functions.fileP);

    fprintf(outP, WRITTEN_MARK "%s\n\n#include \"algol.h\"\n\n", optionsP->fileNameP);
    writeNeeds(outP, compP);
    if( compP->isRecursive && !compP->isLinux )
    {
        fprintf(outP, "#pragma stack(%d)\n\n",
            optionsP->callStackWords?optionsP->callStackWords:callWords(optionsP->stackWords));
    }
    writeExternals(outP, compP);
    writeFileNames(outP, &writer);
    closePart(&types, outP);
    closeBuffer(&frames, outP);
    closePart(&statics, outP);
    closePart(&prototypes, outP);
    writeInterrupts(outP, compP->interruptsP);
    closePart(&boxes, outP);
    closeBuffer(&functions, outP);
}

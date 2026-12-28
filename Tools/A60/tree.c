// tree.c - builds the program's tree and prints it.

#include <ctype.h>

#include "tree.h"

static const char *nodeNames[] =
{
    [NODE_ERROR] = "error", [NODE_INTEGER] = "integer", [NODE_REAL] = "real",
    [NODE_BOOLEAN] = "logical", [NODE_STRING] = "string", [NODE_NAME] = "name",
    [NODE_SUBSCRIPT] = "subscript", [NODE_CALL] = "call", [NODE_UNARY] = "unary",
    [NODE_BINARY] = "binary", [NODE_CONDITIONAL] = "conditional",
    [NODE_BLOCK] = "block", [NODE_COMPOUND] = "compound", [NODE_DUMMY] = "dummy",
    [NODE_ASSIGN] = "assign", [NODE_GOTO] = "goto", [NODE_IF] = "if",
    [NODE_FOR] = "for", [NODE_FORVALUE] = "value", [NODE_FORSTEP] = "step",
    [NODE_FORWHILE] = "while", [NODE_LABELED] = "label",
    [NODE_VARIABLES] = "variables", [NODE_ARRAYS] = "arrays",
    [NODE_SEGMENT] = "segment", [NODE_BOUNDS] = "bounds",
    [NODE_DECLARED] = "declare", [NODE_SWITCH] = "switch",
    [NODE_PROCEDURE] = "procedure", [NODE_ROW] = "row", [NODE_FREE] = "free",
    [NODE_WORDS] = "words", [NODE_SPACING] = "spacing",
    [NODE_SLICE] = "slice", [NODE_SETTING] = "setting",
    [NODE_WHILE] = "while", [NODE_UNTIL] = "until", [NODE_CASE] = "case",
    [NODE_FILL] = "fill", [NODE_ASM] = "asm", [NODE_EXTERNAL] = "external",
    [NODE_TRANSFER] = "transfer", [NODE_ITEM] = "item",
    [NODE_FILES] = "files", [NODE_FORMATS] = "formats", [NODE_LISTS] = "lists"
};

// Returns a new node with nothing under it.
Node *
newNode(Compiler *compP, NodeKind kind, SourcePos pos)
{
Node *nodeP;

    nodeP = arenaAlloc(&compP->arena, sizeof(Node));
    nodeP->kind = kind;
    nodeP->pos = pos;
    return( nodeP );
}

// Adds a node as the last one under its parent.
void
addKid(Node *parentP, Node *kidP)
{
    if( parentP->lastKidP )
    {
        parentP->lastKidP->nextP = kidP;
    }
    else
    {
        parentP->kidP = kidP;
    }
    parentP->lastKidP = kidP;
    if( parentP->depth <= kidP->depth )
    {
        parentP->depth = kidP->depth + 1;
    }
}

// Returns how many nodes are directly under the node.
int
countKids(const Node *nodeP)
{
int count;

    count = 0;
    for( nodeP = nodeP->kidP; nodeP; nodeP = nodeP->nextP )
    {
        count++;
    }
    return( count );
}

// Returns true for a type that is some kind of number.
bool
isArithmetic(Type type)
{
    return( (type == TYPE_INTEGER) || isRealType(type) );
}

// Returns true for a real or a long real type.
bool
isRealType(Type type)
{
    return( (type == TYPE_REAL) || (type == TYPE_LONG) );
}

// Returns the type of an operation on two arithmetic types.
Type
widerType(Type leftType, Type rightType)
{
    // The types are declared in this order.
    return( (leftType > rightType)?leftType:rightType );
}

// Returns the type as a message shows it.
const char *
typeText(Type type)
{
    switch( type )
    {
    case TYPE_INTEGER:
        return( "integer" );
    case TYPE_REAL:
        return( "real" );
    case TYPE_LONG:
        return( "long real" );
    case TYPE_BOOLEAN:
        return( "Boolean" );
    case TYPE_LABEL:
        return( "label" );
    case TYPE_STRING:
        return( "string" );
    case TYPE_FILE:
        return( "file" );
    case TYPE_FORMAT:
        return( "format" );
    case TYPE_LIST:
        return( "list" );
    case TYPE_NONE:
        return( "typeless" );
    default:
        return( "unknown" );
    }
}

// Returns what the symbol is, such as "an integer array", without its name.
const char *
symbolText(Compiler *compP, const Symbol *symbolP)
{
const char *nounP;

    switch( symbolP->kind )
    {
    case SYM_VARIABLE:
        nounP = "variable";
        break;
    case SYM_ARRAY:
        nounP = "array";
        break;
    case SYM_PROCEDURE:
        if( symbolP->type == TYPE_NONE )
        {
            return( "a procedure" );
        }
        nounP = "procedure";
        break;
    case SYM_SWITCH:
        return( "a switch" );
    case SYM_LABEL:
        return( "a label" );
    case SYM_STRING:
        return( "a string" );
    case SYM_FILE:
        return( "a file" );
    case SYM_FORMAT:
        return( "a format" );
    case SYM_LIST:
        return( "a list" );
    case SYM_DEFINE:
        return( "a definition" );
    default:
        return( "unknown" );
    }
    return( arenaPrint(&compP->arena, "%s %s %s", (symbolP->type == TYPE_INTEGER)?"an":"a",
        typeText(symbolP->type), nounP) );
}

// Prints a string's characters, the control characters in octal.
static void
dumpString(FILE *outP, const Node *nodeP)
{
size_t i;

    fprintf(outP, " \"");
    for( i = 0; i < nodeP->stringLength; i++ )
    {
        if( iscntrl((unsigned char)nodeP->stringP[i]) )
        {
            fprintf(outP, "\\%03o", (unsigned char)nodeP->stringP[i]);
        }
        else
        {
            fputc(nodeP->stringP[i], outP);
        }
    }
    fputc('"', outP);
}

// Prints a declared name with what is known of it.
// Its scope's number follows the name, as in "count_12".
static void
dumpSymbol(FILE *outP, const Symbol *symbolP)
{
const Symbol *formalP;

    fprintf(outP, " %s_%d", symbolP->nameP, symbolP->scopeP->number);
    if( symbolP->isOwn )
    {
        fprintf(outP, " own");
    }
    if( symbolP->kind == SYM_ARRAY )
    {
        fprintf(outP, " %d-dimensional", symbolP->dimensions);
    }
    if( (symbolP->kind != SYM_PROCEDURE) || !symbolP->formalsP )
    {
        return;
    }
    fprintf(outP, " (");
    for( formalP = symbolP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
    {
        fprintf(outP, "%s%s%s", (formalP == symbolP->formalsP->symbolsP)?"":", ", formalP->nameP,
            formalP->byValue?" value":(formalP->isAssigned?" assigned":""));
    }
    fprintf(outP, ")");
}

// Prints the node and everything under it, indented by depth.
void
dumpTree(FILE *outP, const Node *nodeP, int depth)
{
const Node *kidP;

    fprintf(outP, "%*s%s", depth * 2, "", nodeNames[nodeP->kind]);
    switch( nodeP->kind )
    {
    case NODE_INTEGER:
        fprintf(outP, " %ld", nodeP->intValue);
        break;
    case NODE_BOOLEAN:
        fprintf(outP, " %s", nodeP->intValue?"true":"false");
        break;
    case NODE_REAL:
        fprintf(outP, " %s", nodeP->textP);
        break;
    case NODE_STRING:
    case NODE_ASM:
        dumpString(outP, nodeP);
        break;
    case NODE_UNARY:
    case NODE_BINARY:
        fprintf(outP, " %s", lexKindText(nodeP->operator));
        if( nodeP->operator == TK_JOIN )
        {
            fprintf(outP, " %d:%d:%d", nodeP->first, nodeP->from, nodeP->bits);
        }
        break;
    case NODE_SLICE:
        fprintf(outP, " %d:%d", nodeP->first, nodeP->bits);
        break;
    default:
        if( nodeP->symbolP )
        {
            dumpSymbol(outP, nodeP->symbolP);
        }
        else if( nodeP->textP )
        {
            fprintf(outP, " %s", nodeP->textP);
        }
        break;
    }
    if( (nodeP->kind <= NODE_CONDITIONAL) && (nodeP->type != TYPE_NONE) )
    {
        fprintf(outP, " : %s", typeText(nodeP->type));
    }
    if( (nodeP->kind == NODE_DECLARED) && nodeP->symbolP )
    {
        fprintf(outP, " : %s", typeText(nodeP->symbolP->type));
    }
    fprintf(outP, "  [%d]\n", nodeP->pos.line);
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        dumpTree(outP, kidP, depth + 1);
    }
}

/*
 * grammar.y - c1's C89 grammar, for bison.
 * Each action hands its pieces to check.c, which enters declarations into
 * the scopes immediately and returns checked, typed tree nodes.
 * Nothing is deferred to a later pass.
 *
 * The lexer returns TYPE_NAME for a name visible as a typedef, so a
 * typedef must be entered before the token after its declarator is read.
 * Each init_declarator is entered when it is reduced, which bison does
 * before reading past the ',' or ';' that ends it.
 * Declaration specifiers come in two shapes, those that already name a
 * type (ds_basic, ds_tn) and those that do not (ds_nt).
 * After a type has been named, a TYPE_NAME can only be a declarator's
 * name, so the typed shapes take the declarator that accepts one.
 * This lets a block redeclare a typedef name, as in
 * "typedef int T; ... { int T; }".
 *
 * The specifiers of the declaration being read are pushed on a stack
 * (specPush) when their nonterminal is reduced, so each declarator's action
 * can reach them.
 * Every rule that consumes specifiers pops them.
 */

%{
#include <stdio.h>
#include <stdlib.h>

#include "check.h"
#include "diag.h"
#include "placed.h"
#include "tree.h"

int yylex(void);
void yyerror(const char *msgP);
StrLit *lexConcat(StrLit *aP, StrLit *bP);

Node *gUnitP = NULL;

// The file's item list and the innermost block's, each appended at its
// tail.
// A function's body then does not make the file's list walk again.
static TreeTail gUnitTail;
static TreeTail gBlockTail;

#define YYLLOC_DEFAULT(Cur, Rhs, N) \
    do \
    { \
        if( N ) \
        { \
            (Cur) = YYRHSLOC(Rhs, 1); \
        } \
        else \
        { \
            (Cur) = YYRHSLOC(Rhs, 0); \
        } \
    } while( 0 )
%}

%code requires {
#include "check.h"
}

%define api.location.type {SrcLoc}
%define parse.error verbose
%locations

%union {
    const char *nameP;
    Node *nodeP;
    StrLit *strP;
    DeclSpec *specP;
    Declarator *declP;
    Derive *deriveP;
    ParamList *paramsP;
    Param *paramP;
    Type *typeP;
    Symbol *symP;
    Tag *tagP;
    int ival;
}

%token <nameP> IDENTIFIER "identifier"
%token <nameP> TYPE_NAME "type name"
%token <nodeP> CONSTANT "constant"
%token <strP> STRING_LITERAL "string literal"

%token AUTO "auto" BREAK "break" CASE "case" CHAR "char" CONST "const"
%token CONTINUE "continue" DEFAULT "default" DO "do" DOUBLE "double"
%token ELSE "else" ENUM "enum" EXTERN "extern" FLOAT "float" FOR "for"
%token GOTO "goto" IF "if" INT "int" LONG "long" REGISTER "register"
%token RETURN "return" SHORT "short" SIGNED "signed" SIZEOF "sizeof"
%token STATIC "static" STRUCT "struct" SWITCH "switch" TYPEDEF "typedef"
%token UNION "union" UNSIGNED "unsigned" VOID "void" VOLATILE "volatile"
%token WHILE "while" WORD "__word" FIODEC "__fiodec" TYPE340 "__type340"
%token DPY "__dpy" DPYI "__dpyi"
%token SBS "__sbs" ASM "__asm"
%token ROTL "__builtin_stdc_rotate_left" ROTR "__builtin_stdc_rotate_right"
%token BOOL "_Bool" INLINE "inline" RESTRICT "restrict"

%token PTR_OP "->" INC_OP "++" DEC_OP "--" LEFT_OP "<<" RIGHT_OP ">>"
%token LE_OP "<=" GE_OP ">=" EQ_OP "==" NE_OP "!=" AND_OP "&&" OR_OP "||"
%token MUL_ASSIGN "*=" DIV_ASSIGN "/=" MOD_ASSIGN "%=" ADD_ASSIGN "+="
%token SUB_ASSIGN "-=" LEFT_ASSIGN "<<=" RIGHT_ASSIGN ">>=" AND_ASSIGN "&="
%token XOR_ASSIGN "^=" OR_ASSIGN "|=" ELLIPSIS "..."

%precedence LOWER_THAN_ELSE
%precedence ELSE

/* gcc's rotate named alone, refused as having no address, yields to the
   '(' of its call. */
%precedence ROTATE_NAME
%precedence '('

%type <nodeP> translation_unit external_declaration function_definition
%type <nodeP> declaration for_declaration init_declarator_list init_declarator
%type <nodeP> notype_init_declarator_list notype_init_declarator
%type <nodeP> initializer initializer_list designated_initializer
%type <nodeP> designation designator_list designator
%type <nodeP> statement labeled_statement compound_statement
%type <nodeP> expression_statement selection_statement iteration_statement
%type <nodeP> jump_statement block_item_list_opt block_item_list block_item
%type <nodeP> primary_expression postfix_expression argument_expression_list
%type <nodeP> unary_expression cast_expression multiplicative_expression
%type <nodeP> additive_expression shift_expression relational_expression
%type <nodeP> equality_expression and_expression exclusive_or_expression
%type <nodeP> inclusive_or_expression logical_and_expression
%type <nodeP> logical_or_expression conditional_expression
%type <nodeP> assignment_expression expression constant_expression expr_opt
%type <strP> string_literal
%type <specP> ds_nt ds_basic ds_tn decl_specs_typed decl_specs_nt
%type <specP> storage_or_qual storage_class type_qualifier type_spec_basic
%type <specP> sq_basic sq_tn qual_list specifier_qualifier_list
%type <specP> struct_or_union_specifier enum_specifier
%type <declP> declarator direct_declarator notype_declarator
%type <declP> notype_direct_declarator abstract_declarator
%type <declP> direct_abstract_declarator
%type <deriveP> pointer
%type <paramsP> parameter_type_list identifier_list
%type <paramP> parameter_list parameter_declaration identifier_params
%type <typeP> type_name
%type <ival> struct_or_union assign_op
%type <nameP> any_identifier

%start unit

%%

unit
    : translation_unit                  { gUnitP = checkUnitEnd($1); }
    ;

translation_unit
    : %empty                            { $$ = NULL; }
    | translation_unit external_declaration
                                        { $$ = treeAppendTail($1, $2, &gUnitTail); }
    ;

external_declaration
    : function_definition               { specClear(); placedNone(); $$ = $1; }
    | declaration                       { specClear(); placedNone(); $$ = $1; }
    | ';'                               { $$ = NULL; }
    | ASM '(' string_literal ')' ';'    { $$ = asmAtFileScope($3, @1); }
    | error ';'                         { specClear(); yyerrok; $$ = NULL; }
    | error '}'                         { specClear(); yyerrok; $$ = NULL; }
    ;

/* Declarations */

declaration
    : decl_specs_typed ';'              { $$ = checkTakePending(declEmpty($1, @1)); specPop(); }
    | decl_specs_typed init_declarator_list ';'
                                        { $$ = checkTakePending($2); specPop(); }
    | decl_specs_nt ';'                 { $$ = checkTakePending(declEmpty($1, @1)); specPop(); }
    | decl_specs_nt notype_init_declarator_list ';'
                                        { $$ = checkTakePending($2); specPop(); }
    ;

/* C99's declaration in a for (6.8.5) declares objects only, so there is
   no empty form.
   forDeclaration refuses any other storage class than auto and register. */
for_declaration
    : decl_specs_typed init_declarator_list ';'
                                        { $$ = forDeclaration($1, checkTakePending($2)); specPop(); }
    | decl_specs_nt notype_init_declarator_list ';'
                                        { $$ = forDeclaration($1, checkTakePending($2)); specPop(); }
    ;

decl_specs_typed
    : ds_basic                         { $$ = specPush($1); }
    | ds_tn                             { $$ = specPush($1); }
    ;

decl_specs_nt
    : ds_nt                             { $$ = specPush($1); }
    ;

ds_nt
    : storage_or_qual
    | ds_nt storage_or_qual             { $$ = specMerge($1, $2); }
    ;

ds_basic
    : type_spec_basic
    | ds_nt type_spec_basic             { $$ = specMerge($1, $2); }
    | ds_basic type_spec_basic          { $$ = specMerge($1, $2); }
    | ds_basic storage_or_qual          { $$ = specMerge($1, $2); }
    ;

ds_tn
    : TYPE_NAME                         { $$ = specTypedefName($1, @1); }
    | ds_nt TYPE_NAME                   { $$ = specMerge($1, specTypedefName($2, @2)); }
    | ds_tn storage_or_qual             { $$ = specMerge($1, $2); }
    ;

storage_or_qual
    : storage_class
    | type_qualifier
    | INLINE                            { $$ = specInline(@1); }
    ;

storage_class
    : TYPEDEF                           { $$ = specStorage(SC_TYPEDEF, @1); }
    | EXTERN                            { $$ = specStorage(SC_EXTERN, @1); }
    | STATIC                            { $$ = specStorage(SC_STATIC, @1); }
    | AUTO                              { $$ = specStorage(SC_AUTO, @1); }
    | REGISTER                          { $$ = specStorage(SC_REGISTER, @1); }
    ;

type_qualifier
    : CONST                             { $$ = specQual(Q_CONST, @1); }
    | VOLATILE                          { $$ = specQual(Q_VOLATILE, @1); }
    | RESTRICT                          { $$ = specQual(Q_RESTRICT, @1); }
    ;

type_spec_basic
    : VOID                              { $$ = specWord(TW_VOID, @1); }
    | CHAR                              { $$ = specWord(TW_CHAR, @1); }
    | SHORT                             { $$ = specWord(TW_SHORT, @1); }
    | INT                               { $$ = specWord(TW_INT, @1); }
    | LONG                              { $$ = specWord(TW_LONG, @1); }
    | SIGNED                            { $$ = specWord(TW_SIGNED, @1); }
    | UNSIGNED                          { $$ = specWord(TW_UNSIGNED, @1); }
    | WORD                              { $$ = specWord(TW_WORD, @1); }
    | BOOL                              { $$ = specWord(TW_BOOL, @1); }
    | FLOAT                             { $$ = specWord(TW_FLOAT, @1); }
    | DOUBLE                            { $$ = specWord(TW_DOUBLE, @1); }
    | struct_or_union_specifier
    | enum_specifier
    ;

specifier_qualifier_list
    : sq_basic                          { $$ = specPush($1); }
    | sq_tn                             { $$ = specPush($1); }
    ;

sq_basic
    : type_spec_basic
    | qual_list type_spec_basic         { $$ = specMerge($1, $2); }
    | sq_basic type_spec_basic          { $$ = specMerge($1, $2); }
    | sq_basic type_qualifier           { $$ = specMerge($1, $2); }
    ;

sq_tn
    : TYPE_NAME                         { $$ = specTypedefName($1, @1); }
    | qual_list TYPE_NAME               { $$ = specMerge($1, specTypedefName($2, @2)); }
    | sq_tn type_qualifier              { $$ = specMerge($1, $2); }
    ;

qual_list
    : type_qualifier
    | qual_list type_qualifier          { $$ = specMerge($1, $2); }
    ;

init_declarator_list
    : init_declarator
    | init_declarator_list ',' init_declarator
                                        { $$ = treeAppend($1, $3); }
    ;

init_declarator
    : declarator                        { $$ = declInit(declareSymbol(specTop(), $1, 0), NULL, @1); }
    | declarator '='
                                        { $<symP>$ = declareSymbol(specTop(), $1, 1); }
      initializer                       { $$ = declInit($<symP>3, $4, @2); }
    ;

notype_init_declarator_list
    : notype_init_declarator
    | notype_init_declarator_list ',' notype_init_declarator
                                        { $$ = treeAppend($1, $3); }
    ;

notype_init_declarator
    : notype_declarator                 { $$ = declInit(declareSymbol(specTop(), $1, 0), NULL, @1); }
    | notype_declarator '='
                                        { $<symP>$ = declareSymbol(specTop(), $1, 1); }
      initializer                       { $$ = declInit($<symP>3, $4, @2); }
    ;

any_identifier
    : IDENTIFIER
    | TYPE_NAME
    ;

struct_or_union_specifier
    : struct_or_union any_identifier '{'
                                        { $<tagP>$ = tagBegin((TypeKind)$1, $2, @2); }
      struct_declaration_list '}'       { $$ = tagEnd($<tagP>4, @1); }
    | struct_or_union '{'
                                        { $<tagP>$ = tagBegin((TypeKind)$1, NULL, @1); }
      struct_declaration_list '}'       { $$ = tagEnd($<tagP>3, @1); }
    | struct_or_union any_identifier    { $$ = tagReference((TypeKind)$1, $2, @2); }
    ;

struct_or_union
    : STRUCT                            { $$ = TY_STRUCT; }
    | UNION                             { $$ = TY_UNION; }
    ;

struct_declaration_list
    : struct_declaration
    | struct_declaration_list struct_declaration
    ;

struct_declaration
    : specifier_qualifier_list struct_declarator_list ';'
                                        { specPop(); }
    | specifier_qualifier_list ';'      { diagWarning(@1, "declaration does not declare anything"); specPop(); }
    ;

struct_declarator_list
    : struct_declarator
    | struct_declarator_list ',' struct_declarator
    ;

struct_declarator
    : declarator                        { memberDeclare(specTop(), $1, NULL, @1); }
    | declarator ':' constant_expression
                                        { memberDeclare(specTop(), $1, $3, @2); }
    | ':' constant_expression           { memberDeclare(specTop(), NULL, $2, @1); }
    ;

enum_specifier
    : ENUM '{'
                                        { $<tagP>$ = tagBegin(TY_ENUM, NULL, @1); }
      enumerator_list comma_opt '}'     { $$ = tagEnd($<tagP>3, @1); }
    | ENUM any_identifier '{'
                                        { $<tagP>$ = tagBegin(TY_ENUM, $2, @2); }
      enumerator_list comma_opt '}'     { $$ = tagEnd($<tagP>4, @1); }
    | ENUM any_identifier               { $$ = tagReference(TY_ENUM, $2, @2); }
    ;

comma_opt
    : %empty
    | ','
    ;

enumerator_list
    : enumerator
    | enumerator_list ',' enumerator
    ;

enumerator
    : IDENTIFIER                        { enumConstant($1, NULL, @1); }
    | IDENTIFIER '=' constant_expression
                                        { enumConstant($1, $3, @1); }
    ;

/* Declarators.
   A typed declarator may be named by a TYPE_NAME.
   Inside parentheses only an IDENTIFIER names one, so "int (T)" in a
   parameter list stays a function taking a T, as C requires. */

declarator
    : pointer direct_declarator         { $$ = declAddPointers($2, $1); }
    | direct_declarator
    ;

direct_declarator
    : IDENTIFIER                        { $$ = declNamed($1, @1); }
    | TYPE_NAME                         { $$ = declNamed($1, @1); }
    | '(' notype_declarator ')'         { $$ = $2; }
    | direct_declarator '[' ']'         { $$ = declAddArray($1, NULL, @2); }
    | direct_declarator '[' constant_expression ']'
                                        { $$ = declAddArray($1, $3, @2); }
    | direct_declarator '(' parameter_type_list ')'
                                        { $$ = declAddFunction($1, $3, @2); }
    | direct_declarator '(' identifier_list ')'
                                        { $$ = declAddFunction($1, $3, @2); }
    | direct_declarator '(' ')'         { $$ = declAddFunction($1, paramsNew(NULL, 0, 0), @2); }
    ;

notype_declarator
    : pointer notype_direct_declarator  { $$ = declAddPointers($2, $1); }
    | notype_direct_declarator
    ;

notype_direct_declarator
    : IDENTIFIER                        { $$ = declNamed($1, @1); }
    | '(' notype_declarator ')'         { $$ = $2; }
    | notype_direct_declarator '[' ']'  { $$ = declAddArray($1, NULL, @2); }
    | notype_direct_declarator '[' constant_expression ']'
                                        { $$ = declAddArray($1, $3, @2); }
    | notype_direct_declarator '(' parameter_type_list ')'
                                        { $$ = declAddFunction($1, $3, @2); }
    | notype_direct_declarator '(' identifier_list ')'
                                        { $$ = declAddFunction($1, $3, @2); }
    | notype_direct_declarator '(' ')'  { $$ = declAddFunction($1, paramsNew(NULL, 0, 0), @2); }
    ;

pointer
    : '*'                               { $$ = derivePointer(0, NULL, @1); }
    | '*' qual_list                     { $$ = derivePointer($2->quals, NULL, @1); }
    | '*' pointer                       { $$ = derivePointer(0, $2, @1); }
    | '*' qual_list pointer             { $$ = derivePointer($2->quals, $3, @1); }
    ;

parameter_type_list
    : parameter_list                    { $$ = paramsNew($1, 0, 1); }
    | parameter_list ',' ELLIPSIS       { $$ = paramsNew($1, 1, 1); }
    ;

parameter_list
    : parameter_declaration
    | parameter_list ',' parameter_declaration
                                        { $$ = paramAppend($1, $3); }
    ;

parameter_declaration
    : decl_specs_typed declarator       { $$ = paramDeclare($1, $2, @2); specPop(); }
    | decl_specs_typed abstract_declarator
                                        { $$ = paramDeclare($1, $2, @2); specPop(); }
    | decl_specs_typed                  { $$ = paramDeclare($1, NULL, @1); specPop(); }
    | decl_specs_nt notype_declarator   { $$ = paramDeclare($1, $2, @2); specPop(); }
    ;

identifier_list
    : identifier_params                 { $$ = paramsNew($1, 0, 0); }
    ;

identifier_params
    : IDENTIFIER                        { $$ = paramIdentifier($1, @1); }
    | identifier_params ',' IDENTIFIER  { $$ = paramAppend($1, paramIdentifier($3, @3)); }
    ;

type_name
    : specifier_qualifier_list          { $$ = typeFromName($1, NULL); specPop(); }
    | specifier_qualifier_list abstract_declarator
                                        { $$ = typeFromName($1, $2); specPop(); }
    ;

abstract_declarator
    : pointer                           { $$ = declAddPointers(declAbstract(@1), $1); }
    | direct_abstract_declarator
    | pointer direct_abstract_declarator
                                        { $$ = declAddPointers($2, $1); }
    ;

direct_abstract_declarator
    : '(' abstract_declarator ')'       { $$ = $2; }
    | '[' ']'                           { $$ = declAddArray(declAbstract(@1), NULL, @1); }
    | '[' constant_expression ']'       { $$ = declAddArray(declAbstract(@1), $2, @1); }
    | direct_abstract_declarator '[' ']'
                                        { $$ = declAddArray($1, NULL, @2); }
    | direct_abstract_declarator '[' constant_expression ']'
                                        { $$ = declAddArray($1, $3, @2); }
    | '(' ')'                           { $$ = declAddFunction(declAbstract(@1), paramsNew(NULL, 0, 0), @1); }
    | '(' parameter_type_list ')'       { $$ = declAddFunction(declAbstract(@1), $2, @1); }
    | direct_abstract_declarator '(' ')'
                                        { $$ = declAddFunction($1, paramsNew(NULL, 0, 0), @2); }
    | direct_abstract_declarator '(' parameter_type_list ')'
                                        { $$ = declAddFunction($1, $3, @2); }
    ;

initializer
    : assignment_expression
    | '{' initializer_list '}'          { $$ = initList($2, @1); }
    | '{' initializer_list ',' '}'      { $$ = initList($2, @1); }
    ;

initializer_list
    : designated_initializer
    | initializer_list ',' designated_initializer
                                        { $$ = treeAppend($1, $3); }
    ;

/* C99's designators (6.7.8).
   No expression starts with '[' or '.', so an element's first token tells
   a designated one from a plain one.
   gcc's range, "[low ... high]", is parsed only to be refused by name. */
designated_initializer
    : initializer
    | designation initializer           { $$ = initDesignated($1, $2, @1); }
    ;

designation
    : designator_list '='
    ;

designator_list
    : designator
    | designator_list designator        { $$ = treeAppend($1, $2); }
    ;

designator
    : '[' constant_expression ']'       { $$ = desigIndex($2, @1); }
    | '[' constant_expression ELLIPSIS constant_expression ']'
                                        { $$ = desigRange($2, $4, @1); }
    | '.' any_identifier                { $$ = desigMember($2, @1); }
    ;

/* Function definitions, old style included.
   In the old style the declarations between the declarator and the body
   give the parameters' types. */

function_definition
    : decl_specs_typed declarator
                                        { $<symP>$ = functionBegin($1, $2, @2); }
      old_param_decls_opt               { functionParamsDone(); }
      compound_statement                { $$ = functionEnd($<symP>3, $6); }
    | decl_specs_nt notype_declarator
                                        { $<symP>$ = functionBegin($1, $2, @2); }
      old_param_decls_opt               { functionParamsDone(); }
      compound_statement                { $$ = functionEnd($<symP>3, $6); }
    | notype_declarator
                                        { $<symP>$ = functionBegin(NULL, $1, @1); }
      old_param_decls_opt               { functionParamsDone(); }
      compound_statement                { $$ = functionEnd($<symP>2, $5); }
    ;

old_param_decls_opt
    : %empty
    | old_param_decls
    ;

old_param_decls
    : declaration
    | old_param_decls declaration
    ;

/* Statements */

statement
    : labeled_statement
    | compound_statement
    | expression_statement
    | selection_statement
    | iteration_statement
    | jump_statement
    | ASM '(' string_literal ')' ';'    { $$ = stmtAsm($3, @1); }
    ;

labeled_statement
    : IDENTIFIER ':' statement          { $$ = stmtLabel($1, $3, @1); }
    | CASE constant_expression ':' statement
                                        { $$ = stmtCase($2, $4, @1); }
    | DEFAULT ':' statement             { $$ = stmtDefault($3, @1); }
    ;

compound_statement
    : '{'                               { blockBegin(); }
      block_item_list_opt '}'           { blockEnd(); checkBraceClose(@4); $$ = stmtCompound($3, @1); }
    ;

block_item_list_opt
    : %empty                            { $$ = NULL; }
    | block_item_list
    ;

block_item_list
    : block_item
    | block_item_list block_item        { $$ = treeAppendTail($1, $2, &gBlockTail); }
    ;

block_item
    : declaration
    | statement                         { $$ = checkTakePending($1); }
    | error ';'                         { specClear(); yyerrok; $$ = NULL; }
    ;

expression_statement
    : ';'                               { $$ = stmtNull(@1); }
    | expression ';'                    { $$ = stmtExpr($1, @1); }
    ;

selection_statement
    : IF '(' expression ')' statement %prec LOWER_THAN_ELSE
                                        { $$ = stmtIf($3, $5, NULL, @1); }
    | IF '(' expression ')' statement ELSE statement
                                        { $$ = stmtIf($3, $5, $7, @1); }
    | SWITCH '(' expression ')'
                                        { $<nodeP>$ = switchBegin($3, @1); }
      statement                         { $$ = stmtSwitch($<nodeP>5, $6); }
    ;

iteration_statement
    : WHILE '(' expression ')'
                                        { loopBegin(); }
      statement                         { $$ = stmtWhile($3, $6, @1); }
    | DO
                                        { loopBegin(); }
      statement WHILE '(' expression ')' ';'
                                        { $$ = stmtDo($3, $6, @1); }
    | FOR '(' expr_opt ';' expr_opt ';' expr_opt ')'
                                        { loopBegin(); }
      statement                         { $$ = stmtFor($3, $5, $7, $10, @1); }
    | FOR '('
                                        { blockBegin(); }
      for_declaration expr_opt ';' expr_opt ')'
                                        { loopBegin(); }
      statement                         { blockEnd(); $$ = stmtForDecl($4, $5, $7, $10, @1); }
    ;

expr_opt
    : %empty                            { $$ = NULL; }
    | expression
    ;

jump_statement
    : GOTO any_identifier ';'           { $$ = stmtGoto($2, @1); }
    | CONTINUE ';'                      { $$ = stmtContinue(@1); }
    | BREAK ';'                         { $$ = stmtBreak(@1); }
    | RETURN ';'                        { $$ = stmtReturn(NULL, @1); }
    | RETURN expression ';'             { $$ = stmtReturn($2, @1); }
    ;

/* Expressions */

primary_expression
    : IDENTIFIER                        { $$ = exprIdent($1, @1); }
    | CONSTANT
    | string_literal                    { $$ = exprString($1, @1); }
    | FIODEC '(' string_literal ')'     { $$ = exprFiodec($3, @1); }
    | TYPE340 '(' assignment_expression ')'
                                        { $$ = exprType340($3, @1); }
    | DPY '(' ')'                       { $$ = exprDpy(NULL, 1, @1); }
    | DPY '(' argument_expression_list ')'
                                        { $$ = exprDpy($3, 1, @1); }
    | DPYI '(' ')'                      { $$ = exprDpy(NULL, 0, @1); }
    | DPYI '(' argument_expression_list ')'
                                        { $$ = exprDpy($3, 0, @1); }
    | SBS '(' ')'                       { $$ = exprSbs(NULL, @1); }
    | SBS '(' argument_expression_list ')'
                                        { $$ = exprSbs($3, @1); }
    | ROTL '(' ')'                      { $$ = exprRotate(NULL, N_ROTL, @1); }
    | ROTL '(' argument_expression_list ')'
                                        { $$ = exprRotate($3, N_ROTL, @1); }
    | ROTL %prec ROTATE_NAME            { $$ = exprRotateName(N_ROTL, @1); }
    | ROTR '(' ')'                      { $$ = exprRotate(NULL, N_ROTR, @1); }
    | ROTR '(' argument_expression_list ')'
                                        { $$ = exprRotate($3, N_ROTR, @1); }
    | ROTR %prec ROTATE_NAME            { $$ = exprRotateName(N_ROTR, @1); }
    | '(' expression ')'                { $$ = $2; }
    ;

string_literal
    : STRING_LITERAL
    | string_literal STRING_LITERAL     { $$ = lexConcat($1, $2); }
    ;

postfix_expression
    : primary_expression
    | postfix_expression '[' expression ']'
                                        { $$ = exprIndex($1, $3, @2); }
    | postfix_expression '(' ')'        { $$ = exprCall($1, NULL, @2); }
    | postfix_expression '(' argument_expression_list ')'
                                        { $$ = exprCall($1, $3, @2); }
    | postfix_expression '.' any_identifier
                                        { $$ = exprMember($1, $3, 0, @2); }
    | postfix_expression PTR_OP any_identifier
                                        { $$ = exprMember($1, $3, 1, @2); }
    | postfix_expression INC_OP         { $$ = exprIncDec(N_POSTINC, $1, @2); }
    | postfix_expression DEC_OP         { $$ = exprIncDec(N_POSTDEC, $1, @2); }
    | '(' type_name ')' '{' initializer_list '}'
                                        { $$ = exprCompoundLiteral($2, initList($5, @4), @1); }
    | '(' type_name ')' '{' initializer_list ',' '}'
                                        { $$ = exprCompoundLiteral($2, initList($5, @4), @1); }
    ;

argument_expression_list
    : assignment_expression
    | argument_expression_list ',' assignment_expression
                                        { $$ = treeAppend($1, $3); }
    ;

unary_expression
    : postfix_expression
    | INC_OP unary_expression           { $$ = exprIncDec(N_PREINC, $2, @1); }
    | DEC_OP unary_expression           { $$ = exprIncDec(N_PREDEC, $2, @1); }
    | '&' cast_expression               { $$ = exprUnary(N_ADDR, $2, @1); }
    | '*' cast_expression               { $$ = exprUnary(N_DEREF, $2, @1); }
    | '+' cast_expression               { $$ = exprUnaryPlus($2, @1); }
    | '-' cast_expression               { $$ = exprUnary(N_NEG, $2, @1); }
    | '~' cast_expression               { $$ = exprUnary(N_COMPL, $2, @1); }
    | '!' cast_expression               { $$ = exprUnary(N_NOT, $2, @1); }
    | SIZEOF unary_expression           { $$ = exprSizeofExpr($2, @1); }
    | SIZEOF '(' type_name ')'          { $$ = exprSizeofType($3, @1); }
    ;

cast_expression
    : unary_expression
    | '(' type_name ')' cast_expression { $$ = exprCast($2, $4, @1); }
    ;

multiplicative_expression
    : cast_expression
    | multiplicative_expression '*' cast_expression
                                        { $$ = exprBinary(N_MUL, $1, $3, @2); }
    | multiplicative_expression '/' cast_expression
                                        { $$ = exprBinary(N_DIV, $1, $3, @2); }
    | multiplicative_expression '%' cast_expression
                                        { $$ = exprBinary(N_MOD, $1, $3, @2); }
    ;

additive_expression
    : multiplicative_expression
    | additive_expression '+' multiplicative_expression
                                        { $$ = exprBinary(N_ADD, $1, $3, @2); }
    | additive_expression '-' multiplicative_expression
                                        { $$ = exprBinary(N_SUB, $1, $3, @2); }
    ;

shift_expression
    : additive_expression
    | shift_expression LEFT_OP additive_expression
                                        { $$ = exprBinary(N_SHL, $1, $3, @2); }
    | shift_expression RIGHT_OP additive_expression
                                        { $$ = exprBinary(N_SHR, $1, $3, @2); }
    ;

relational_expression
    : shift_expression
    | relational_expression '<' shift_expression
                                        { $$ = exprBinary(N_LT, $1, $3, @2); }
    | relational_expression '>' shift_expression
                                        { $$ = exprBinary(N_GT, $1, $3, @2); }
    | relational_expression LE_OP shift_expression
                                        { $$ = exprBinary(N_LE, $1, $3, @2); }
    | relational_expression GE_OP shift_expression
                                        { $$ = exprBinary(N_GE, $1, $3, @2); }
    ;

equality_expression
    : relational_expression
    | equality_expression EQ_OP relational_expression
                                        { $$ = exprBinary(N_EQ, $1, $3, @2); }
    | equality_expression NE_OP relational_expression
                                        { $$ = exprBinary(N_NE, $1, $3, @2); }
    ;

and_expression
    : equality_expression
    | and_expression '&' equality_expression
                                        { $$ = exprBinary(N_BAND, $1, $3, @2); }
    ;

exclusive_or_expression
    : and_expression
    | exclusive_or_expression '^' and_expression
                                        { $$ = exprBinary(N_BXOR, $1, $3, @2); }
    ;

inclusive_or_expression
    : exclusive_or_expression
    | inclusive_or_expression '|' exclusive_or_expression
                                        { $$ = exprBinary(N_BOR, $1, $3, @2); }
    ;

logical_and_expression
    : inclusive_or_expression
    | logical_and_expression AND_OP inclusive_or_expression
                                        { $$ = exprBinary(N_LAND, $1, $3, @2); }
    ;

logical_or_expression
    : logical_and_expression
    | logical_or_expression OR_OP logical_and_expression
                                        { $$ = exprBinary(N_LOR, $1, $3, @2); }
    ;

conditional_expression
    : logical_or_expression
    | logical_or_expression '?' expression ':' conditional_expression
                                        { $$ = exprCond($1, $3, $5, @2); }
    ;

assignment_expression
    : conditional_expression
    | unary_expression '=' assignment_expression
                                        { $$ = exprAssign($1, $3, @2); }
    | unary_expression assign_op assignment_expression
                                        { $$ = exprOpAssign((NodeKind)$2, $1, $3, @2); }
    ;

assign_op
    : MUL_ASSIGN                        { $$ = N_MUL; }
    | DIV_ASSIGN                        { $$ = N_DIV; }
    | MOD_ASSIGN                        { $$ = N_MOD; }
    | ADD_ASSIGN                        { $$ = N_ADD; }
    | SUB_ASSIGN                        { $$ = N_SUB; }
    | LEFT_ASSIGN                       { $$ = N_SHL; }
    | RIGHT_ASSIGN                      { $$ = N_SHR; }
    | AND_ASSIGN                        { $$ = N_BAND; }
    | XOR_ASSIGN                        { $$ = N_BXOR; }
    | OR_ASSIGN                         { $$ = N_BOR; }
    ;

expression
    : assignment_expression
    | expression ',' assignment_expression
                                        { $$ = exprComma($1, $3, @2); }
    ;

constant_expression
    : conditional_expression
    ;

%%

// Reports a syntax error at the token the parser stopped on.
void
yyerror(const char *msgP)
{
    diagError(yylloc, "%s", msgP);
}

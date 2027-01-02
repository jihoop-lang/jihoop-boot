#ifndef BOOT_H
#define BOOT_H
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Token Token;
typedef struct Module Module;
typedef struct Binding Binding;
typedef struct Type Type;
typedef struct Decl Decl;
typedef struct { Type *type; char *code; bool effect; char *text; } Expr;

struct Token {
    char *text, *file;
    int line;
    Token *next;
};
struct Module {
    char *path;
    int id;
    Binding *names;
    Module *next;
};
struct Binding {
    char *name, *code, *text;
    Type *type, *second;
    Module *alias;
    Decl *generic;
    char *variant;
    bool exported, is_type;
    Binding *next;
};
struct Type {
    char *c;
    Type *ptr, *base, *element, *result, *slice, *item;
    Binding *fields, *params;
    Decl *record;
    bool sum, payload, callback;
};
struct Decl {
    Module *module;
    Token *site, *start, *body;
    Binding *name, *params;
    char *param, *param2;
    Type *arg, *arg2;
    char *signature;
    int state;
    Decl *next;
};

extern Token *tok, *prev;
extern Module *mod;
extern Binding *locals, *capture_scope, *captures;
extern Type *word, *byte, *boolean, *nothing, *natural, *nil;
extern int serial;
extern Type *return_type;
extern FILE *bodies;
#define emit(...) fprintf(bodies, __VA_ARGS__)
#define eq(a,b) (strcmp((a),(b)) == 0)
#define NEW(T) ((T *)allocate(sizeof(T)))
void *allocate(size_t size);
char *fmt(const char *pattern, ...);
_Noreturn void fail(Token *at, const char *pattern, ...);
char *take(void);
bool eat(const char *s);
void need(const char *s);
char *identifier(void);
bool same_line(void);
Token *lex(char *path);
Token *tokens(char *path, unsigned char *p, int line);
Binding *find(Binding *list, char *name);
Binding *bind(Binding **list, char *name, Type *type, char *code);
Binding *resolve(void);
Type *pointer(Type *base);
Type *slice(Type *item);
Type *parse_type(void);
Type *callback_type(Type *fn, bool captures);
void layout(Decl *d);
Binding *specialize(Decl *d, Type *arg, Type *arg2);
Binding *applied(Binding *b);
Expr expression(int min);
Expr expression_block(void);
Expr typed_expression(Type *target);
int type_branch(void);
Expr type_arm(void);
void skip_block(void);
Expr adapt(Expr e, Type *target);
Expr propagate(Expr e);
Token *after_block(Token *open);
void function(Decl *d);
#endif

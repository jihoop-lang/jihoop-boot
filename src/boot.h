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
typedef struct { Type *type; char *code; bool effect; } Expr;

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
    char *name, *code;
    Type *type;
    Module *alias;
    Decl *generic;
    bool exported, is_type;
    Binding *next;
};
struct Type {
    char *c;
    Type *ptr, *base, *element, *result;
    Binding *fields;
    Decl *record;
    bool sum;
};
struct Decl {
    Module *module;
    Token *site, *start, *body;
    Binding *name, *params;
    Type *arg;
    char *signature;
    int state;
    Decl *next;
};

extern Token *tok, *prev;
extern Module *mod;
extern Binding *locals;
extern Type *word, *byte, *boolean, *nothing, *natural, *nil;
extern int serial;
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
Binding *find(Binding *list, char *name);
Binding *bind(Binding **list, char *name, Type *type, char *code);
Binding *resolve(void);
Type *pointer(Type *base);
Type *parse_type(void);
Binding *specialize(Decl *d, Type *arg);
Expr expression(int min);
void function(Decl *d);
#endif

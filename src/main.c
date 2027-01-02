#define _XOPEN_SOURCE 700
#include "boot.h"

Module *mod;
FILE *bodies;
Binding *locals, *capture_scope, *captures;
Type *word, *byte, *boolean, *nothing, *natural, *nil;
static Module *modules;
static Binding *builtins;
static Decl *first, **tail = &first;
static int module_id;

Binding *find(Binding *b, char *name) {
    for (; b; b = b->next) if (eq(b->name, name)) return b;
    return NULL;
}

Binding *bind(Binding **list, char *name, Type *type, char *code) {
    Binding *b = NEW(Binding);
    b->name = name;
    b->code = code;
    b->type = type;
    b->next = *list;
    *list = b;
    return b;
}

Binding *resolve(void) {
    Token *site = tok;
    char *name = identifier();
    Binding *b = find(locals, name);
    if (!b && capture_scope) {
        Binding *outer = find(capture_scope, name);
        if (outer) {
            if (outer->is_type || !outer->type->c || outer->type->element)
                fail(site, "expected a scalar or record capture");
            bind(&captures, name, outer->type, outer->code);
            b = bind(&locals, name, outer->type, fmt("env->c_%s", name));
        }
    }
    if (!b) b = find(mod->names, name);
    if (!b) b = find(builtins, name);
    if (b && b->alias) {
        need(".");
        name = identifier();
        b = find(b->alias->names, name);
        if (b && !b->exported) fail(site, "private name %s", name);
    }
    if (!b) fail(site, "unknown name %s", name);
    return b;
}

static Type *type(char *name) {
    Type *t = NEW(Type);
    t->c = name;
    return t;
}

static Type *scalar(char *name, char *c) {
    Type *t = type(c);
    bind(&builtins, name, t, c)->is_type = true;
    return t;
}

Type *pointer(Type *base) {
    if (!base->ptr) {
        base->ptr = type(fmt("%s*", base->c));
        base->ptr->base = base;
    }
    return base->ptr;
}

// Read-only and writable slices have the same two-word representation.
Type *slice(Type *item) {
    if (!item->slice) {
        Type *t = item->slice = type(fmt("Slice%d", ++serial));
        t->item = item;
        bind(&t->fields, "len", word, "len");
        bind(&t->fields, "data", pointer(item), "data");
        printf("typedef struct { %s *data; int64_t len; } %s;\n", item->c, t->c);
    }
    return item->slice;
}

Binding *applied(Binding *b) {
    if (!b->generic) return b;
    need("(");
    Type *a = parse_type(), *second = NULL;
    if (b->generic->param2) { need(","); second = parse_type(); }
    need(")");
    return specialize(b->generic, a, second);
}

// Named functions used as values and explicit callback parameters can
// share the same C function pointer declaration.
Type *callback_type(Type *fn, bool captures) {
    static Binding *signatures;
    char *params = "";
    for (Binding *p = fn->params; p && !p->is_type; p = p->next)
        params = fmt("%s%s%s", p->type->c, *params ? "," : "", params);
    char *key = fmt("%s(%s)%d", fn->result->c, params, captures);
    Binding *old = find(signatures, key);
    if (old) return old->type;
    Type *t = type(NULL);
    t->params = fn->params;
    t->result = fn->result;
    t->callback = captures;
    t->c = fmt("Callback%d", ++serial);
    bind(&signatures, key, t, t->c);
    if (captures)
        printf("typedef struct { %s (*call)(void*%s%s); void *env; } %s;\n",
               t->result->c, *params ? "," : "", params, t->c);
    else printf("typedef %s (*%s)(%s);\n", t->result->c, t->c, *params ? params : "void");
    return t;
}

static Type *callback(bool captures) {
    Type fn = {0};
    need("(");
    while (!eat(")")) {
        bind(&fn.params, NULL, parse_type(), NULL);
        if (!eat(",")) { need(")"); break; }
    }
    fn.result = eat("->") ? parse_type() : nothing;
    return callback_type(&fn, captures);
}

Type *parse_type(void) {
    if (eat("[")) {
        if (eat("var")) { need("]"); return slice(parse_type()); }
        if (eat("]")) return slice(parse_type());
        char *n = expression(1).code;
        need("]");
        Type *a = type(fmt("Array%d", ++serial));
        a->element = parse_type();
        layout(a->element->record);
        printf("typedef %s %s[%s];\n", a->element->c, a->c, n);
        return a;
    }
    if (eat("*")) return pointer(parse_type());
    if (eat("fn")) return callback(false);
    Binding *b = resolve();
    if (!b->is_type) fail(prev, "expected type, got %s", b->name);
    return applied(b)->type;
}

static void append(Decl *d) {
    *tail = d;
    tail = &d->next;
}

static Module *load(char *path);

static Binding *expose(Binding *b, bool pub) {
    if (!b || !b->exported) fail(prev, "invalid import");
    Binding *entry = bind(&mod->names, b->name, b->type, b->code);
    entry->is_type = b->is_type;
    entry->variant = b->variant;
    entry->generic = b->generic;
    entry->exported = pub;
    return entry;
}

static void scan(char *path, int depth) {
    if (depth > 128) { fprintf(stderr, "include cycle at %s\n", path); exit(1); }
    Token *saved = tok;
    tok = lex(path);
    while (tok->next) {
        bool pub = eat("pub");
        if (eat("verified") && !eq(tok->text, "fn")) fail(tok, "expected fn after verified");
        Token *site = tok;
        char *kind = take();
        if (eq(kind, "include") || eq(kind, "import")) {
            char *file = take();
            if (*file != '"') fail(prev, "expected relative path");
            char *target = fmt("%.*s%.*s", (int)(strrchr(path, '/')-path+1), path,
                               (int)strlen(file)-2, file+1);
            if (eq(kind, "include")) { scan(target, depth+1); continue; }
            Module *m = load(target);
            if (eat("as")) {
                bind(&mod->names, identifier(), NULL, NULL)->alias = m;
            } else if (eat("*")) {
                for (Binding *b = m->names; b; b = b->next)
                    if (b->exported) expose(b, pub);
            } else {
                need("{");
                while (!eat("}")) {
                    Binding *entry = expose(find(m->names, identifier()), pub);
                    if (eat("as")) entry->name = identifier();
                    if (!eat(",")) { need("}"); break; }
                }
            }
            continue;
        }
        // Signatures and conformance are compile-time metadata. The actual
        // functions and record layouts come from the imported implementation.
        if (eq(kind, "signature")) {
            identifier();
            Token *end = after_block(tok);
            while (tok != end) take();
            continue;
        }
        if (eq(kind, "implements")) {
            identifier();
            need("for");
            Binding *driver = find(mod->names, identifier());
            if (!driver || !driver->alias) fail(prev, "expected an imported implementation");
            continue;
        }
        Decl *d = NEW(Decl);
        d->module = mod;
        d->site = site;
        char *name = identifier();
        if (find(mod->names, name)) fail(site, "duplicate name %s", name);
        char *c = fmt("j%d_%s", mod->id, name);
        Binding *b = d->name = bind(&mod->names, name, NULL, c);
        b->exported = pub;
        d->start = tok;
        append(d);
        if (eq(kind, "const")) {
            b->type = word;
            while (tok->next && same_line()) take();
            continue;
        }
        if (eq(kind, "struct") || eq(kind, "union") || eq(kind, "type")) {
            b->is_type = true;
            b->type = type(c);
            b->type->record = d;
            if (eat("(")) {
                b->generic = d;
                d->param = identifier();
                if (eat(",")) d->param2 = identifier();
                need(")");
            }
            if (eq(kind, "type")) {
                b->type->sum = true;
                d->body = tok;
                need("=");
                do {
                    Binding *tag = bind(&mod->names, identifier(), b->type, NULL);
                    tag->variant = tag->name;
                    tag->exported = pub;
                    if (eat("(")) {
                        b->type->payload = true;
                        int level = 1;
                        while (level) {
                            if (eat("(")) level++;
                            else if (eat(")")) level--;
                            else take();
                        }
                    }
                } while (eat("|"));
                if (!b->type->payload) b->type->c = "int64_t";
                else if (!b->generic) printf("typedef struct %s %s;\n", c, c);
                continue;
            }
            if (!b->generic) printf("typedef %s %s %s;\n", kind, c, c);
        } else if (eq(kind, "fn")) {
            if (!eat("(")) fail(tok, "expected parameter list");
            if (eat("comptime")) {
                b->generic = d;
                d->param = identifier();
                need(":"); need("type");
                // Input and regex helpers infer T from the source argument.
                if (eat("=")) { need("*"); identifier(); }
                need(",");
                if (eat("comptime")) {
                    d->param2 = identifier();
                    need(":"); need("type"); need(",");
                }
            }
            d->start = tok;
            b->type = type(NULL);
            while (!eq(tok->text, "{") && !eq(tok->text, "=")) take();
            // The compiler's range constructors have single-line expression bodies.
            if (eat("=")) {
                d->body = prev;
                while (tok->next && same_line()) take();
                continue;
            }
        } else fail(site, "unsupported declaration %s", kind);
        d->body = tok;
        need("{");
        int level = 1;
        while (level) {
            if (eat("{")) level++;
            else if (eat("}")) level--;
            else take();
        }
    }
    tok = saved;
}

static Module *load(char *path) {
    char *abs = realpath(path, NULL);
    if (!abs) { perror(path); exit(1); }
    for (Module *m = modules; m; m = m->next)
        if (eq(m->path, abs)) return m;
    Module *outer = mod, *m = NEW(Module);
    m->path = abs;
    m->id = ++module_id;
    m->next = modules;
    modules = mod = m;
    scan(abs, 0);
    mod = outer;
    return m;
}

static void parameters(Decl *d) {
    locals = NULL;
    if (d->arg) bind(&locals, d->param, d->arg, d->arg->c)->is_type = true;
    if (d->arg2) bind(&locals, d->param2, d->arg2, d->arg2->c)->is_type = true;
}

// Nullary cases use only the tag. The compiler also uses sums with
// one or two values per case, such as Result(T, E) and regex character classes.
static void variants(Type *sum) {
    need("=");
    int index = 0;
    char *fields = "";
    do {
        char *name = identifier();
        Binding *tag = bind(&sum->fields, name, NULL, fmt("%d", index++));
        if (eat("(")) {
            tag->type = parse_type();
            layout(tag->type->record);
            if (eat(",")) {
                tag->second = parse_type();
                layout(tag->second->record);
                fields = fmt("%s struct { %s a; %s b; } v_%s;", fields, tag->type->c, tag->second->c, name);
            } else fields = fmt("%s %s v_%s;", fields, tag->type->c, name);
            need(")");
        }
    } while (eat("|"));
    if (sum->payload)
        printf("struct %s { int64_t tag; union {%s } data; };\n", sum->c, fields);
}

// Emit by-value dependencies before the record containing them.
void layout(Decl *d) {
    if (!d || d->state == 2) return;
    if (d->state) fail(d->site, "recursive record");
    d->state = 1;
    Module *outer = mod;
    Token *saved = tok, *before = prev;
    mod = d->module;
    tok = d->body;
    Binding *scope = locals;
    parameters(d);
    if (d->name->type->sum) variants(d->name->type);
    else {
        need("{");
        char *fields = "";
        while (!eat("}")) {
            eat("private");
            char *name = identifier();
            need(":");
            Type *t = parse_type();
            layout(t->record);
            fields = fmt("%s %s f_%s;\n", fields, t->c, name);
            bind(&d->name->type->fields, name, t, fmt("f_%s", name));
            eat(",");
        }
        printf("%s %s {\n%s};\n", d->site->text, d->name->code, fields);
    }
    d->state = 2;
    locals = scope;
    mod = outer;
    tok = saved;
    prev = before;
}

static void signature(Decl *d) {
    tok = d->start;
    mod = d->module;
    parameters(d);
    char *params = "";
    while (!eat(")")) {
        bool comptime = eat("comptime");
        char *name = identifier();
        need(":");
        if (comptime) need("fn");
        Type *t = comptime ? callback(true) : parse_type();
        char *code = fmt("v_%s", name);
        bind(&locals, name, t, code);
        params = fmt("%s%s%s %s", params, *params ? ", " : "", t->c, code);
        if (!eat(",")) { need(")"); break; }
    }
    Type *ret = eat("->") ? parse_type() : nothing;
    d->name->type->result = ret;
    // C returns arrays inside a wrapper. The caller extracts the field.
    char *result = ret->c;
    if (ret->element) {
        result = fmt("Result_%s", ret->c);
        printf("typedef struct { %s items; } %s;\n", ret->c, result);
    }
    d->signature = fmt("%s %s(%s)", result, d->name->code, *params ? params : "void");
    d->name->type->params = d->params = locals;
    locals = NULL;
    // Jihoop checks contracts. The bootstrap translator emits only the body.
    while (eat("requires") || eat("ensures")) {
        Token *start = tok;
        while (tok != d->body && !eq(tok->text, "requires") && !eq(tok->text, "ensures")) take();
        if (tok == start) fail(tok, "empty function contract");
    }
    if (tok != d->body) fail(tok, "unsupported function signature");
}

// Reuse the same instance for each ordered pair of argument types.
// A record's forward declaration precedes even its pointer dependencies.
Binding *specialize(Decl *generic, Type *arg, Type *arg2) {
    if (!arg || (arg2 == NULL) != (generic->param2 == NULL))
        fail(generic->site, "wrong number of type arguments");
    for (Decl *d = generic->next; d; d = d->next)
        if (d->body == generic->body && d->arg == arg && d->arg2 == arg2) return d->name;
    Decl *d = NEW(Decl);
    *d = *generic;
    d->next = NULL;
    d->arg = arg;
    d->arg2 = arg2;
    Binding *b = d->name = NEW(Binding);
    b->name = generic->name->name;
    b->code = fmt("%s_%d", generic->name->code, ++serial);
    append(d);
    if (generic->name->is_type) {
        b->is_type = true;
        b->type = type(b->code);
        b->type->record = d;
        b->type->sum = generic->name->type->sum;
        b->type->payload = generic->name->type->payload;
        printf("typedef struct %s %s;\n", b->code, b->code);
        layout(d);
    } else {
        b->type = type(NULL);
        Token *saved = tok, *before = prev;
        Module *outer = mod;
        Binding *scope = locals;
        signature(d);
        printf("%s;\n", d->signature);
        locals = scope;
        mod = outer;
        tok = saved;
        prev = before;
    }
    return b;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: jihoop-boot SOURCE.jhp [NEW.c]\n");
        return 2;
    }
    if (argc == 3 && !freopen(argv[2], "wx", stdout)) { perror(argv[2]); return 1; }
    word = scalar("i64", "int64_t");
    byte = scalar("u8", "uint8_t");
    boolean = scalar("bool", "_Bool");
    natural = scalar("u64", "uint64_t");
    scalar("i32", "int32_t"); scalar("u32", "uint32_t");
    scalar("i16", "int16_t"); scalar("u16", "uint16_t");
    scalar("i8", "int8_t"); scalar("f32", "float"); scalar("f64", "double");
    nothing = type("void");
    nil = type("void*");
    Type *sys = type(NULL), *quit = type(NULL);
    sys->result = word;
    quit->result = nothing;
    bind(&builtins, "__jihoop_syscall6", sys, "boot_syscall");
    bind(&builtins, "__jihoop_exit", quit, "_exit");
    puts("#include \"runtime.h\"");
    bind(&builtins, "str", slice(byte), NULL)->is_type = true;
    Module *root = load(argv[1]);
    for (Decl *d = first; d; d = d->next) {
        mod = d->module;
        if (eq(d->site->text, "const")) {
            tok = d->start;
            if (eat(":")) d->name->type = parse_type();
            need("=");
            Expr e = adapt(expression(1), d->name->type);
            if (same_line() && tok->next) fail(tok, "invalid constant");
            printf("#define %s (%s)\n", d->name->code, e.code);
        }
    }
    for (Decl *d = first; d; d = d->next) {
        if (d->name->generic || d->arg) continue;
        if (d->name->type->record) layout(d);
        if (eq(d->site->text, "fn")) {
            signature(d);
            printf("%s;\n", d->signature);
        }
    }

    Binding *entry = find(root->names, "main");
    Decl *d = first;
    while (d && d->name != entry) d = d->next;
    // Parameters are stored in reverse declaration order.
    Binding *args = d ? d->params : NULL;
    if (!args || !args->next || args->next->next || args->type != pointer(pointer(byte)) ||
        args->next->type != word || entry->type->result != word) {
        fprintf(stderr, "expected main(argc: i64, argv: **u8) -> i64\n");
        return 1;
    }
    // New generic types can be discovered inside functions. Keep all
    // type declarations and prototypes at file scope, before any bodies.
    char *code;
    size_t length;
    bodies = open_memstream(&code, &length);
    if (!bodies) { perror("open_memstream"); return 1; }
    for (Decl *fn = first; fn; fn = fn->next)
        if (fn->signature) function(fn);
    if (ferror(bodies) || fclose(bodies) || fwrite(code, 1, length, stdout) != length) return 1;
    printf("int main(int argc, char **argv) { return (int)%s(argc, (uint8_t**)argv); }\n", entry->code);
    return fflush(stdout) || ferror(stdout);
}

#define _XOPEN_SOURCE 700
#include "boot.h"

Module *mod;
Binding *locals;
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

static void layout(Decl *d);

Type *parse_type(void) {
    if (eat("[")) {
        char *n = expression(1).code;
        need("]");
        Type *a = type(fmt("Array%d", ++serial));
        a->element = parse_type();
        layout(a->element->record);
        printf("typedef %s %s[%s];\n", a->element->c, a->c, n);
        return a;
    }
    if (eat("*")) return pointer(parse_type());
    if (eat("fn")) {
        need("(");
        char *params = "";
        while (!eat(")")) {
            Type *arg = parse_type();
            params = fmt("%s%s%s", params, *params ? "," : "", arg->c);
            if (!eat(",")) { need(")"); break; }
        }
        Type *t = type(fmt("Callback%d", ++serial));
        t->result = eat("->") ? parse_type() : nothing;
        printf("typedef %s (*%s)(%s);\n", t->result->c, t->c, *params ? params : "void");
        return t;
    }
    Binding *b = resolve();
    if (!b->is_type) fail(prev, "expected type, got %s", b->name);
    return b->type;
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
        if (eq(kind, "const") || eq(kind, "type")) {
            b->type = word;
            if (eq(kind, "type")) {
                b->is_type = true;
                b->type = type("int64_t");
                b->type->sum = true;
                need("=");
                int index = 0;
                do {
                    char *tag = identifier();
                    bind(&b->type->fields, tag, b->type, fmt("%d", index++));
                } while (eat("|"));
            } else {
                while (tok->next && same_line()) take();
            }
            continue;
        }
        if (eq(kind, "struct") || eq(kind, "union")) {
            b->is_type = true;
            b->type = type(c);
            b->type->record = d;
            printf("typedef %s %s %s;\n", kind, c, c);
        } else if (eq(kind, "fn")) {
            if (!eq(tok->text, "(")) fail(tok, "expected parameter list");
            if (eq(tok->next->text, "comptime")) b->generic = d;
            b->type = type(NULL);
            while (!eq(tok->text, "{")) take();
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

// Emit by-value dependencies before the record containing them.
static void layout(Decl *d) {
    if (!d || d->state == 2) return;
    if (d->state) fail(d->site, "recursive record");
    d->state = 1;
    Module *outer = mod;
    Token *saved = tok, *before = prev;
    mod = d->module;
    tok = d->body;
    need("{");
    char *fields = "";
    while (!eat("}")) {
        char *name = identifier();
        need(":");
        Type *t = parse_type();
        layout(t->record);
        fields = fmt("%s %s f_%s;\n", fields, t->c, name);
        bind(&d->name->type->fields, name, t, fmt("f_%s", name));
        eat(",");
    }
    printf("%s %s {\n%s};\n", d->site->text, d->name->code, fields);
    d->state = 2;
    mod = outer;
    tok = saved;
    prev = before;
}

static void signature(Decl *d) {
    tok = d->start;
    mod = d->module;
    locals = NULL;
    need("(");
    if (d->arg) {
        need("comptime");
        bind(&locals, identifier(), d->arg, d->arg->c)->is_type = true;
        need(":"); need("type"); need(",");
    }
    char *params = "";
    while (!eat(")")) {
        char *name = identifier();
        need(":");
        Type *t = parse_type();
        char *code = fmt("v_%s", name);
        bind(&locals, name, t, code);
        params = fmt("%s%s%s %s", params, *params ? ", " : "", t->c, code);
        if (!eat(",")) { need(")"); break; }
    }
    Type *ret = eat("->") ? parse_type() : nothing;
    d->name->type->result = ret;
    d->signature = fmt("%s %s(%s)", ret->c, d->name->code, *params ? params : "void");
    d->params = locals;
    locals = NULL;
    if (tok != d->body) fail(tok, "unsupported function signature");
}

// The arena helpers have one leading comptime type parameter. Instantiate
// their original bodies on demand. Block-scope prototypes precede each use.
Binding *specialize(Decl *generic, Type *arg) {
    for (Decl *d = generic->next; d; d = d->next)
        if (d->body == generic->body && d->arg == arg) return d->name;
    Decl *d = NEW(Decl);
    *d = *generic;
    d->next = NULL;
    d->arg = arg;
    d->name = NEW(Binding);
    d->name->code = fmt("%s_%d", generic->name->code, ++serial);
    d->name->type = type(NULL);
    d->name->generic = d;
    append(d);
    Token *saved = tok, *before = prev;
    Module *outer = mod;
    Binding *scope = locals;
    signature(d);
    locals = scope;
    mod = outer;
    tok = saved;
    prev = before;
    return d->name;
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
    Module *root = load(argv[1]);
    for (Decl *d = first; d; d = d->next) {
        mod = d->module;
        if (eq(d->site->text, "const")) {
            tok = d->start;
            if (eat(":")) d->name->type = parse_type();
            need("=");
            Expr e = expression(1);
            if (same_line() && tok->next) fail(tok, "invalid constant");
            printf("#define %s (%s)\n", d->name->code, e.code);
        }
    }
    for (Decl *d = first; d; d = d->next) {
        if (d->name->type->record) layout(d);
        if (eq(d->site->text, "fn") && !d->name->generic) {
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
    // Specializations discovered while lowering bodies are appended to
    // the same queue and translated before the host entry point.
    for (Decl *fn = first; fn; fn = fn->next)
        if (fn->signature) function(fn);
    printf("int main(int argc, char **argv) { return (int)%s(argc, (uint8_t**)argv); }\n", entry->code);
    return fflush(stdout) || ferror(stdout);
}

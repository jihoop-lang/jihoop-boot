#define _XOPEN_SOURCE 700
#include "boot.h"
#include <errno.h>

static Expr value(Type *type, char *code) {
    return (Expr){type, code, false, NULL};
}

// A named function passed to a comptime callback needs the same calling
// convention as a capturing lambda. Its adapter ignores the environment.
static Expr direct_callback(Type *target, Expr fn) {
    char *params = "", *args = "";
    int n = 0, id = ++serial;
    for (Binding *p = target->params; p; p = p->next) {
        params = fmt(", %s a%d%s", p->type->c, n, params);
        args = fmt("a%d%s%s", n++, *args ? "," : "", args);
    }
    printf("static %s adapter%d(void *env%s) { (void)env; %s%s(%s); }\n",
           target->result->c, id, params, target->result == nothing ? "" : "return ", fn.code, args);
    return value(target, fmt("((%s){adapter%d,NULL})", target->c, id));
}

// String literals retain both representations until a parameter, result
// or peer operand selects counted bytes. A zero byte belongs to the text.
Expr adapt(Expr e, Type *target) {
    if (target == slice(byte) && e.type == pointer(byte) && e.text)
        return (Expr){target, e.text, e.effect, NULL};
    if (target && e.type->element && e.type->element == target->item && !e.effect)
        return value(target, fmt("((%s){%s,BOOT_LENGTH(%s)})", target->c, e.code, e.code));
    if (target && target->callback && !e.type->c && e.type->result)
        return direct_callback(target, e);
    return e;
}

// Declarations have no initializer. Comma expressions sequence each save
// at its actual evaluation site, including in loops and short-circuit arms.
static char *save(Expr e, char **prefix) {
    if (!bodies || !e.type->c || e.type->element || e.type == nothing)
        fail(prev, "cannot save this expression");
    char *name = fmt("tmp%d", ++serial);
    emit("%s %s;\n", e.type->c, name);
    *prefix = fmt("%s%s=(%s),", *prefix, name, e.code);
    return name;
}

// One argument supplies both K and V in *Map(K, V). Numeric parsers
// supply N explicitly, then infer T from the text argument.
static Binding *infer_types(Decl *d, Expr *args, int n, Type *first) {
    Token *saved = tok, *before = prev;
    tok = d->start;
    Type *a = NULL, *b = NULL;
    for (int i = 0; i < n; i++) {
        if (i) need(",");
        identifier(); need(":");
        Type *t = args[i].type;
        while (eat("*")) {
            if (!t->base) fail(prev, "cannot infer pointer parameter");
            t = t->base;
        }
        if (eat("[")) {
            eat("var"); need("]");
            if (!t->item) fail(prev, "cannot infer slice parameter");
            t = t->item;
        }
        char *name = identifier();
        if (first && d->param2 && eq(name, d->param2)) { a = first; b = t; break; }
        if (eq(name, d->param)) { a = t; break; }
        if (eat("(")) {
            Decl *instance = t->record;
            if (!instance || !instance->arg || !eq(name, instance->name->name))
                fail(prev, "cannot infer type arguments");
            need(d->param);
            if (d->param2) { need(","); need(d->param2); }
            need(")");
            a = instance->arg;
            b = instance->arg2;
            break;
        }
    }
    tok = saved;
    prev = before;
    if (!a) fail(d->site, "cannot infer type argument");
    return specialize(d, a, b);
}

// Distinguish a qualified type such as facts.Span from a nested call
// such as value_or(map.get(...), null).
static bool type_argument(void) {
    if (eq(tok->text, "*") || eq(tok->text, "[")) return true;
    if (!isalpha((unsigned char)*tok->text) && *tok->text != '_') return false;
    Token *saved = tok, *before = prev;
    bool type = resolve()->is_type;
    tok = saved;
    prev = before;
    return type;
}

// Parameter bindings are stored right to left.
static Type *parameter(Type *fn, int index) {
    int n = 0;
    for (Binding *b = fn->params; b && !b->is_type; b = b->next) n++;
    for (Binding *b = fn->params; b && !b->is_type; b = b->next)
        if (--n == index) return b->type;
    return NULL;
}

// Map and sort callbacks are ordinary function pointers. A comptime
// callback can also carry immutable locals from the calling block.
static Expr lambda(Type *t) {
    if (!t || !t->result || capture_scope || captures)
        fail(prev, "expected a callback parameter");
    int id = ++serial;
    capture_scope = locals;
    locals = NULL;
    char *params = "";
    bool group = eat("(");
    int count = 0;
    do {
        Type *arg = parameter(t, count++);
        if (!arg) fail(tok, "too many callback parameters");
        char *name = identifier();
        char *code = fmt("v_%s", name);
        bind(&locals, name, arg, code);
        params = fmt("%s%s%s %s", params, t->callback || *params ? ", " : "", arg->c, code);
    } while (group && eat(","));
    if (parameter(t, count)) fail(tok, "missing callback parameter");
    if (group) need(")");
    need("=>");
    FILE *outer = bodies;
    char *body;
    size_t size;
    bodies = open_memstream(&body, &size);
    if (!bodies) { perror("open_memstream"); exit(1); }
    Expr e = adapt(expression(1), t->result);
    if (ferror(bodies) || fclose(bodies)) fail(prev, "cannot translate callback");
    bodies = outer;
    locals = capture_scope;
    capture_scope = NULL;
    char *ret = t->result == nothing ? "" : "return ";
    if (!t->callback) {
        if (captures) fail(prev, "expected a noncapturing callback");
        printf("static %s lambda%d(%s) {\n%s%s%s;\n}\n", t->result->c, id, params, body, ret, e.code);
        return value(t, fmt("lambda%d", id));
    }
    char *fields = "", *values = "";
    for (Binding *b = captures; b; b = b->next) {
        fields = fmt("%s %s c_%s;", fields, b->type->c, b->name);
        values = fmt("%s .c_%s = %s,", values, b->name, b->code);
    }
    if (!captures) fail(prev, "expected a capturing callback");
    printf("typedef struct {%s } Env%d;\n", fields, id);
    printf("static %s lambda%d(void *p%s) { Env%d *env = p;\n%s%s%s;\n}\n",
           t->result->c, id, params, id, body, ret, e.code);
    captures = NULL;
    return value(t, fmt("((%s){lambda%d,&(Env%d){%s}})", t->c, id, id, values));
}

// Native emitter and proof fragments borrow short lists for the duration of
// one call. Assign each element at the call site in left-to-right order.
static Expr list_argument(Type *t) {
    if (!t || (t->item != word && t->item != slice(byte))) fail(prev, "expected an i64 or str slice parameter");
    char *name = fmt("args%d", ++serial), *prefix = "";
    int count = 0;
    do {
        Expr item = typed_expression(t->item);
        if (item.type != t->item)
            fail(prev, t->item == word ? "expected an i64 slice element" : "expected a str slice element");
        prefix = fmt("%s%s[%d]=%s,", prefix, name, count++, item.code);
    } while (eat(",") && !eq(tok->text, "]"));
    need("]");
    emit("%s %s[%d];\n", t->item->c, name, count);
    return (Expr){t, fmt("(%s(%s){%s,%d})", prefix, t->c, name, count), true, NULL};
}

static Expr call(Expr callee, bool syscall, Decl *infer, Expr *piped) {
    char *args = "", *prefix = "";
    Expr list[64];
    int n = 0;
    bool effects = false;
    if (piped) {
        list[n++] = *piped;
        effects = piped->effect;
    }
    while (!eat(")")) {
        if (n == 64) fail(tok, "too many arguments");
        if (infer && eq(tok->text, "fn")) {
            Binding *b = infer_types(infer, list, n, NULL);
            callee = value(b->type, b->code);
            infer = NULL;
        }
        if (eat("fn")) list[n] = lambda(parameter(callee.type, n));
        else if (eat("[")) list[n] = list_argument(parameter(callee.type, n));
        else list[n] = typed_expression(parameter(callee.type, n));
        effects |= list[n++].effect;
        if (!eat(",")) { need(")"); break; }
    }
    if (infer) {
        Binding *b = infer_types(infer, list, n, NULL);
        callee = value(b->type, b->code);
    }
    if (!callee.type->result) fail(prev, "not a function");
    if (syscall && (n < 1 || n > 7)) fail(prev, "invalid syscall");
    Binding *params = callee.type->params;
    for (int i = n - 1; i >= 0 && params; i--, params = params->next)
        list[i] = adapt(list[i], params->type);
    for (int i = 0; i < n; i++) {
        Expr e = list[i];
        char *arg = effects && n > 1 && e.type->c ? save(e, &prefix) : e.code;
        if (syscall) arg = fmt("((int64_t)(%s))", arg);
        args = fmt("%s%s%s", args, i ? "," : "", arg);
    }
    if (syscall) while (n++ < 7) args = fmt("%s,0", args);
    Type *result = callee.type->result;
    if (callee.type->callback) {
        args = fmt("%s.env%s%s", callee.code, n ? "," : "", args);
        callee.code = fmt("%s.call", callee.code);
    }
    return (Expr){result, fmt("(%s%s(%s))%s", prefix, callee.code, args,
                               result->element ? ".items" : ""), true, NULL};
}

static Expr literal(char *s) {
    if (isdigit((unsigned char)*s)) {
        char *copy = fmt("%s", s), *p = copy;
        for (; *s; s++) if (*s != '_') *p++ = *s;
        *p = 0;
        int base = 10;
        if (copy[0] == '0' && copy[1]) {
            if (copy[1] == 'x') base = 16;
            if (copy[1] == 'b') base = 2;
            if (copy[1] == 'o') base = 8;
            if (base != 10) copy += 2;
        }
        errno = 0;
        unsigned long long n = strtoull(copy, &p, base);
        if (!errno && p != copy && eq(p, "u8") && n <= 255)
            return value(byte, fmt("((uint8_t)%llu)", n));
        if (errno || p == copy || (*p && !eq(p, "u64") && !eq(p, "i64")))
            fail(prev, "unsupported integer %s", prev->text);
        if (eq(p, "u64")) return value(natural, fmt("%lluULL", n));
        return value(word, fmt("((int64_t)%lluULL)", n));
    }
    int quote = *s++;
    char *end = s + strlen(s) - 1;
    char *buf = allocate(4 * strlen(s) + 1), *out = buf;
    while (s < end) {
        unsigned char ch = *s++;
        if (ch == '\\' && quote != 96) {
            if (s == end) fail(prev, "invalid escape");
            ch = *s++;
            if (ch == 'n') ch = 10;
            else if (ch == 'r') ch = 13;
            else if (ch == 't') ch = 9;
            else if (ch == '0') ch = 0;
            else if (ch == 'x') {
                if (end-s < 2 || !isxdigit((unsigned char)s[0]) || !isxdigit((unsigned char)s[1]))
                    fail(prev, "invalid hex escape");
                ch = (unsigned char)strtoul(fmt("%.2s", s), NULL, 16);
                s += 2;
            } else if (ch != 39 && ch != '"' && ch != '\\') fail(prev, "unsupported escape");
        }
        if (quote == 39) {
            if (s != end) fail(prev, "expected one byte");
            return value(byte, fmt("((uint8_t)%u)", (unsigned)ch));
        }
        if (ch < 32 || ch > 126 || ch == '"' || ch == '\\' || ch == '?')
            out += sprintf(out, "\\%03o", (unsigned)ch);
        else *out++ = (char)ch;
    }
    if (quote == 39) fail(prev, "empty byte literal");
    Expr e = value(pointer(byte), fmt("((uint8_t*)\"%s\")", buf));
    e.text = fmt("((%s){%s,sizeof(\"%s\")-1})", slice(byte)->c, e.code, buf);
    return e;
}

// Native extraction uses format(arena, f"...") for its generated
// Jihoop. Build the same counted result with the source arena's public
// byte operations. Evaluate holes in order at the expression site.
static Expr formatted(void) {
    need("(");
    Expr mem = expression(1);
    if (!mem.type->base || !mem.type->base->record) fail(prev, "expected an arena");
    Binding *api = mem.type->base->record->module->names;
    Binding *buffer = find(api, "buffer"), *append = find(api, "append");
    Binding *integer = find(api, "append_int"), *cstring = find(api, "append_string");
    if (!buffer || !append || !integer || !cstring || !buffer->type->result)
        fail(prev, "missing arena formatting API");
    need(",");
    need("f");
    Token *site = tok;
    char *p = take();
    if (*p++ != '"') fail(site, "expected a quoted format");
    char *end = p + strlen(p)-1;
    char *buf = allocate(strlen(p)+1);
    char *id = fmt("format%d", ++serial);
    emit("%s %s;\n", buffer->type->result->c, id);
    char *prefix = fmt("%s=%s(%s),", id, buffer->code, mem.code);
    while (p < end) {
        Expr part;
        if (*p == '{' && p[1] != '{') {
            p++;
            char *close = strchr(p, '}');
            if (!close || close >= end) fail(site, "missing closing brace");
            Token *after = tok;
            tok = tokens(site->file, (unsigned char *)fmt("%.*s", (int)(close-p), p), site->line);
            part = expression(1);
            if (tok->next) fail(tok, "unsupported format expression");
            prev = site;
            tok = after;
            p = close+1;
        } else {
            char *out = buf;
            while (p < end) {
                if (*p == '{' && p[1] != '{') break;
                if (*p == '{' || *p == '}') {
                    if (p[1] != *p) fail(site, "invalid format brace");
                    p++;
                }
                *out++ = *p++;
            }
            *out = 0;
            part = literal(fmt("\"%s\"", buf));
        }
        part = adapt(part, slice(byte));
        if (part.type == slice(byte)) {
            char *s = save(part, &prefix);
            prefix = fmt("%s%s(%s,%s.data,%s.len),", prefix, append->code, id, s, s);
        } else if (part.type == word || part.type == pointer(byte)) {
            Binding *fn = part.type == word ? integer : cstring;
            prefix = fmt("%s%s(%s,%s),", prefix, fn->code, id, part.code);
        } else fail(site, "unsupported format value");
    }
    need(")");
    Type *t = slice(byte);
    return (Expr){t, fmt("(%s(%s){%s->f_data,%s->f_len})", prefix, t->c, id, id), true, NULL};
}

void skip_block(void) {
    Token *end = after_block(tok);
    while (tok != end) take();
}

// Inline assembly chooses a width only after parsing its qualifier.
Expr expression_block(void) {
    need("{");
    Binding *scope = locals;
    char *prefix = "";
    while (eat("let")) {
        char *name = identifier();
        need("=");
        Expr init = expression(1);
        bind(&locals, name, init.type, save(init, &prefix));
        if (!eat(";") && same_line()) fail(tok, "expected a branch value");
    }
    Expr e = expression(1);
    while (!eq(tok->text, "}")) {
        if (same_line() && eat("+=")) {
            Expr amount = expression(1);
            if (e.type != word || e.effect) fail(prev, "expected a simple integer destination");
            e.code = fmt("(%s=(int64_t)((uint64_t)(%s)+(%s)))", e.code, e.code, amount.code);
            e.effect = true;
        }
        if (!eat(";") && same_line()) fail(tok, "expected a branch value");
        Expr next = expression(1);
        if (next.text) next.text = fmt("(%s,%s)", e.code, next.text);
        next.code = fmt("(%s,%s)", e.code, next.code);
        next.effect |= e.effect;
        e = next;
    }
    need("}");
    if (*prefix) {
        if (e.text) e.text = fmt("(%s%s)", prefix, e.text);
        e.code = fmt("(%s%s)", prefix, e.code);
        e.effect = true;
    }
    locals = scope;
    return e;
}

// Only the chosen arm is well typed in a generic specialization.
int type_branch(void) {
    if (!eq(tok->text, "comptime") || !tok->next || !tok->next->next ||
        !eq(tok->next->next->text, "==")) return -1;
    take();
    Binding *parameter = find(locals, tok->text);
    Type *left = parse_type();
    need("==");
    Type *right = parse_type();
    if ((!parameter || !parameter->is_type) && right != pointer(byte))
        fail(prev, "expected a comptime comparison with *u8 or a type parameter");
    return left == right;
}

static Expr conditional(void) {
    int which = type_branch();
    if (which != -1) {
        Expr chosen;
        if (which) {
            chosen = type_arm();
            need("else");
            skip_block();
        } else {
            skip_block();
            need("else");
            chosen = type_arm();
        }
        return chosen;
    }
    Expr test = expression(1);
    Expr yes = expression_block();
    need("else");
    Expr no = eat("if") ? conditional() : expression_block();
    yes = adapt(yes, no.type);
    no = adapt(no, yes.type);
    Type *type = yes.type == nil ? no.type : yes.type;
    char *text = yes.text && no.text ? fmt("((%s)?(%s):(%s))", test.code, yes.text, no.text) : NULL;
    return (Expr){type, fmt("((%s)?(%s):(%s))", test.code, yes.code, no.code),
                  test.effect || yes.effect || no.effect, text};
}

static Type *expected;

Expr typed_expression(Type *target) {
    Type *saved = expected;
    expected = target;
    Expr e = adapt(expression(1), target);
    expected = saved;
    return e;
}

static Expr constructor(Type *t, char *name) {
    // Supply the generic arguments from the assignment or return context.
    if (t->record->name->generic) {
        Type *result = expected ? expected : return_type;
        if (!result || !result->record || result->record->body != t->record->body)
            fail(prev, "constructor needs a matching result type");
        t = result;
    }
    layout(t->record);
    Binding *tag = find(t->fields, name);
    if (!tag) fail(prev, "unknown variant");
    if (!t->payload) return value(t, tag->code);
    if (!tag->type) return value(t, fmt("((%s){.tag=%s})", t->c, tag->code));
    need("(");
    Expr e = typed_expression(tag->type);
    char *prefix = "";
    if (tag->second) {
        need(",");
        Expr second = adapt(expression(1), tag->second);
        if (e.effect || second.effect) e.code = save(e, &prefix);
        e.code = fmt("{%s,%s}", e.code, second.code);
        e.effect |= second.effect;
    }
    need(")");
    e.code = fmt("(%s(%s){.tag=%s,.data.v_%s=%s})", prefix, t->c, tag->code, name, e.code);
    e.type = t;
    e.text = NULL;
    return e;
}

static Expr atom(void) {
    // Outside type comparisons the compiler uses pure calls such as rex.
    if (eat("comptime")) return atom();
    if (eat("(")) { Expr e = expression(1); need(")"); return e; }
    if (eat("if")) return conditional();
    if (eat("null")) return value(nil, "NULL");
    if (eat("true")) return value(boolean, "1");
    if (eat("false")) return value(boolean, "0");
    unsigned char c = *tok->text;
    if (isdigit(c) || c == '"' || c == 39 || c == 96) return literal(take());
    if (eat("offset_of")) {
        need("(");
        Type *t = parse_type();
        need(",");
        Binding *field = find(t->fields, identifier());
        if (!field || !t->record || t->sum) fail(prev, "expected a record field");
        need(")");
        return value(word, fmt("((int64_t)offsetof(%s, %s))", t->c, field->code));
    }
    if (eat("size_of") || eat("zeroed")) {
        bool size = eq(prev->text, "size_of");
        need("(");
        Type *t = parse_type();
        need(")");
        if (size) return value(word, fmt("((int64_t)sizeof(%s))", t->c));
        return value(t, t->element ? "{0}" : fmt("((%s){0})", t->c));
    }
    if (tok->next && eq(tok->next->text, "(") && eat("format")) return formatted();
    if (eat("syscall")) {
        need("(");
        Type *t = NEW(Type);
        t->result = word;
        return call(value(t, "boot_syscall"), true, NULL, NULL);
    }
    if (eat("str")) {
        need("(");
        Expr data = expression(1);
        need(")");
        data = adapt(data, slice(byte));
        if (data.type == slice(byte)) return data;
        if (data.type != pointer(byte)) fail(prev, "expected a byte pointer for str");
        Type *t = slice(byte);
        char *prefix = "";
        char *s = save(data, &prefix);
        return (Expr){t, fmt("(%s(%s){%s,(int64_t)strlen((const char *)%s)})", prefix, t->c, s, s),
                      data.effect, NULL};
    }
    if (eat("slice_from")) {
        need("(");
        Expr data = expression(1);
        if (!data.type->base) fail(prev, "expected a slice pointer");
        need(",");
        Expr len = expression(1);
        need(")");
        Type *t = slice(data.type->base);
        char *prefix = "";
        if (data.effect || len.effect) data.code = save(data, &prefix);
        return (Expr){t, fmt("(%s(%s){%s,%s})", prefix, t->c, data.code, len.code),
                      data.effect || len.effect, NULL};
    }
    Binding *b = resolve();
    if (b->variant) return constructor(b->type, b->variant);
    if (b->is_type) b = applied(b);
    else if (b->generic) {
        need("(");
        if (!type_argument()) return call(value(b->type, b->code), false, b->generic, NULL);
        Type *a = parse_type(), *second = NULL;
        need(",");
        if (b->generic->param2) {
            if (!type_argument()) {
                Expr first = expression(1);
                if (!eq(tok->text, ")")) need(",");
                b = infer_types(b->generic, &first, 1, a);
                return call(value(b->type, b->code), false, NULL, &first);
            }
            second = parse_type(); need(",");
        }
        b = specialize(b->generic, a, second);
        return call(value(b->type, b->code), false, NULL, NULL);
    }
    if (!b->is_type) return (Expr){b->type, b->code, false, b->text};
    if (b->type->sum) {
        need(".");
        return constructor(b->type, identifier());
    }
    need("{");
    char *fields = "", *prefix = "";
    while (!eat("}")) {
        char *name = identifier();
        Expr v;
        if (eat(":")) v = expression(1);
        else {
            Binding *b = find(locals, name);
            if (!b || b->is_type) fail(prev, "no local for field %s", name);
            v = value(b->type, b->code);
        }
        Binding *field = find(b->type->fields, name);
        if (!field) fail(prev, "unknown record field %s", name);
        char *stored = save(adapt(v, field->type), &prefix);
        fields = fmt("%s.f_%s=%s,", fields, name, stored);
        if (!eat(",") && same_line()) { need("}"); break; }
    }
    return (Expr){b->type, fmt("(%s(%s){%s})", prefix, b->code, fields), true, NULL};
}

static Expr unary(void) {
    if (eat("&") || eat("*") || eat("-") || eat("!") || eat("~")) {
        char *op = prev->text;
        Expr e = unary();
        e.text = NULL;
        if (*op == '&') e.type = pointer(e.type);
        if (*op == '*') {
            if (!e.type->base) fail(prev, "dereference of non-pointer");
            e.type = e.type->base;
        }
        if (*op == '!') e.type = boolean;
        if (*op == '-') e.code = fmt("((%s)(0ULL-(uint64_t)(%s)))", e.type->c, e.code);
        else if (*op == '~') e.code = fmt("((%s)~(%s))", e.type->c, e.code);
        else e.code = fmt("(%s(%s))", op, e.code);
        return e;
    }
    Expr e = atom();
    for (;;) {
        if (eat(".")) {
            if (e.type->element && eat("len")) {
                if (e.effect) fail(prev, "expected a fixed array location");
                e = value(word, fmt("BOOT_LENGTH(%s)", e.code));
                continue;
            }
            Type *r = e.type->base ? e.type->base : e.type;
            Binding *field = find(r->fields, identifier());
            if (!field) fail(prev, "unknown field %s on %s", prev->text, r->c ? r->c : "array");
            e.code = fmt("((%s)%s%s)", e.code, e.type->base ? "->" : ".", field->code);
            e.type = field->type;
        } else if (same_line() && eat("[")) {
            e.text = NULL;
            Expr i = eq(tok->text, "..") ? value(word, "0") : expression(1);
            char *prefix = "";
            if (eat("..")) {
                if (e.type->element) {
                    Type *t = slice(e.type->element);
                    e.code = fmt("((%s){%s,BOOT_LENGTH(%s)})", t->c, e.code, e.code);
                    e.type = t;
                }
                if (!e.type->item) fail(prev, "expected a slice");
                char *s = save(e, &prefix);
                char *start = save(i, &prefix);
                Expr end = eq(tok->text, "]") ? value(word, fmt("%s.len", s)) : expression(1);
                need("]");
                // The length and pointer come from the same saved slice.
                // Avoid pointer arithmetic on an empty null slice.
                e.code = fmt("(%s(%s){%s ? %s.data+%s : %s.data,(%s)-%s})",
                             prefix, e.type->c, start, s, start, s, end.code, start);
                e.effect |= i.effect || end.effect;
                continue;
            }
            need("]");
            if (e.type->item) {
                e.code = fmt("(%s).data", e.code);
                e.type = pointer(e.type->item);
            }
            if (e.effect || i.effect) {
                if (e.type->element) e.type = pointer(e.type->element);
                e.code = save(e, &prefix);
            }
            e.type = e.type->base ? e.type->base : e.type->element;
            if (!e.type) fail(prev, "index of non-array");
            // A C subscript does not sequence its two operands. Make the
            // comma expression yield an address so indexing stays assignable.
            if (*prefix) e.code = fmt("(*(%s&(%s[%s])))", prefix, e.code, i.code);
            else e.code = fmt("((%s)[%s])", e.code, i.code);
            e.effect |= i.effect;
        } else if (same_line() && eat("(")) e = call(e, false, NULL, NULL);
        else if (same_line() && eat("?")) e = propagate(e);
        else return e;
    }
}

static int precedence(char *op) {
    if (eq(op, "||")) return 1;
    if (eq(op, "&&")) return 2;
    if (eq(op, "==") || eq(op, "!=") || eq(op, "<") || eq(op, ">") ||
        eq(op, "<=") || eq(op, ">=")) return 3;
    if (eq(op, "|")) return 4;
    if (eq(op, "^")) return 5;
    if (eq(op, "&")) return 6;
    if (eq(op, "<<") || eq(op, ">>")) return 7;
    if (eq(op, "+") || eq(op, "-")) return 8;
    if (eq(op, "*") || eq(op, "/") || eq(op, "%")) return 9;
    if (eq(op, "as")) return 10;
    return 0;
}

// Regex map keys contain integer and pointer slices. Compare their
// elements, including embedded zeroes, and allow empty null slices.
static char *slice_eq(Type *t, char *x, char *y) {
    Type *item = t->item;
    if (item->record || item->element || item->item)
        fail(prev, "expected scalar slice elements");
    return fmt("(%s.len==%s.len && (!%s.len || !memcmp(%s.data,%s.data,%s.len * sizeof(%s))))",
               x, y, x, x, y, x, item->c);
}

static char *component_eq(Type *field, char *x, char *y) {
    if (field->record || field->element) fail(prev, "record comparison needs scalar fields");
    return field->item ? slice_eq(field, x, y) : fmt("%s == %s", x, y);
}

// Compare scalar and slice fields. Snapshot operands in source order,
// ignoring padding and inactive variants.
static Expr record_comparison(Expr a, Expr b, char *op) {
    Type *t = a.type;
    if (t != b.type || (!t->sum && !eq(t->record->site->text, "struct")) ||
        (!eq(op, "==") && !eq(op, "!="))) fail(prev, "unsupported record comparison");
    char *prefix = "", *same = "1";
    char *x = save(a, &prefix);
    char *y = save(b, &prefix);
    if (t->sum) same = fmt("%s.tag == %s.tag", x, y);
    for (Binding *f = t->fields; f; f = f->next) {
        if (!f->type) continue;
        char *field = t->sum ? fmt("data.v_%s", f->name) : f->code;
        char *left = fmt("%s.%s", x, field), *right = fmt("%s.%s", y, field);
        char *test;
        if (f->second) {
            char *first = component_eq(f->type, fmt("%s.a", left), fmt("%s.a", right));
            char *second = component_eq(f->second, fmt("%s.b", left), fmt("%s.b", right));
            test = fmt("(%s && %s)", first, second);
        } else test = component_eq(f->type, left, right);
        if (t->sum) test = fmt("(%s.tag != %s || (%s))", x, f->code, test);
        same = fmt("%s && %s", same, test);
    }
    return (Expr){boolean, fmt("(%s%s(%s))", prefix, *op == '!' ? "!" : "", same),
                  a.effect || b.effect, NULL};
}

// Evaluate each scalar once and stop at the first failed comparison.
static Expr comparison_chain(Expr left, char *op, Expr right) {
    char *prefix = "";
    char *x = save(left, &prefix);
    char *y = save(right, &prefix);
    char *code = fmt("(%s%s %s %s)", prefix, x, op, y);
    bool effect = left.effect || right.effect;
    while (same_line() && precedence(tok->text) == 3) {
        op = take();
        right = expression(4);
        effect |= right.effect;
        x = y;
        prefix = "";
        y = save(right, &prefix);
        code = fmt("%s && (%s%s %s %s)", code, prefix, x, op, y);
    }
    return (Expr){boolean, fmt("(%s)", code), effect, NULL};
}

Expr expression(int min) {
    Expr e = unary();
    while (same_line()) {
        if (min == 1 && eat("|>")) {
            Binding *fn = resolve();
            need("(");
            e = call(value(fn->type, fn->code), false, fn->generic, &e);
            continue;
        }
        int p = precedence(tok->text);
        if (p < min) break;
        char *op = take();
        if (p == 10) {
            e.text = NULL;
            e.type = parse_type();
            e.code = fmt("((%s)(%s))", e.type->c, e.code);
            continue;
        }
        Expr b = expression(p+1);
        if (p == 3 && same_line() && precedence(tok->text) == 3) {
            e = comparison_chain(e, op, b);
            continue;
        }
        if (p == 3 && (e.type->item || b.type->item)) {
            e = adapt(e, b.type);
            b = adapt(b, e.type);
            if (e.type != b.type || (!eq(op, "==") && !eq(op, "!=")))
                fail(prev, "expected a slice comparison");
            char *prefix = "";
            char *x = save(e, &prefix);
            char *y = save(b, &prefix);
            char *test = slice_eq(e.type, x, y);
            e = (Expr){boolean, fmt("(%s%s(%s))", prefix, *op == '!' ? "!" : "", test),
                       e.effect || b.effect, NULL};
            continue;
        }
        if (p == 3 && e.type->record && (!e.type->sum || e.type->payload)) {
            e = record_comparison(e, b, op);
            continue;
        }
        e.text = NULL;
        char *prefix = "";
        if (p > 2 && (e.effect || b.effect)) e.code = save(e, &prefix);
        e.effect |= b.effect;
        char *x = e.code, *y = b.code;
        if (p <= 3) {
            e.type = boolean;
            e.code = fmt("(%s((%s)%s(%s)))", prefix, x, op, y);
        } else if (e.type->base) {
            if (p != 8) fail(prev, "unsupported pointer operation");
            e.code = fmt("(%s((%s)%s(%s)))", prefix, x, op, y);
            if (b.type->base) e.type = word;
        } else if (*op == '/' || *op == '%') {
            e.code = fmt("(%s((%s)boot_%sdiv(%s,%s,%d)))", prefix, e.type->c,
                         e.type == natural ? "u" : "", x, y, *op == '%');
        } else {
            // Unsigned intermediates implement modular arithmetic. Operands
            // of narrow shifts are widened to machine words.
            bool wide = e.type == natural || p == 8 || *op == '*' || eq(op, "<<");
            if (p == 7) y = fmt("((%s)&63)", y);
            e.code = fmt("(%s((%s)(((%s)(%s))%s(%s))))", prefix, e.type->c,
                         wide ? "uint64_t" : "int64_t", x, op, y);
        }
    }
    return e;
}

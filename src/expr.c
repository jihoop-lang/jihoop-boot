#include "boot.h"
#include <errno.h>

static Expr value(Type *type, char *code) {
    return (Expr){type, code, false};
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

// One argument supplies both K and V in *Map(K, V). Arena and sorting
// helpers infer T from a pointer or slice.
static Binding *infer_types(Decl *d, Expr *args, int n) {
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

static Expr call(Expr callee, bool syscall, Decl *infer) {
    char *args = "", *prefix = "";
    Expr list[64];
    int n = 0;
    bool effects = false;
    while (!eat(")")) {
        if (n == 64) fail(tok, "too many arguments");
        list[n] = expression(1);
        effects |= list[n++].effect;
        if (!eat(",")) { need(")"); break; }
    }
    if (infer) {
        Binding *b = infer_types(infer, list, n);
        callee = value(b->type, b->code);
    }
    if (!callee.type->result) fail(prev, "not a function");
    if (syscall && (n < 1 || n > 7)) fail(prev, "invalid syscall");
    for (int i = 0; i < n; i++) {
        Expr e = list[i];
        char *arg = effects && n > 1 && e.type->c ? save(e, &prefix) : e.code;
        if (syscall) arg = fmt("((int64_t)(%s))", arg);
        args = fmt("%s%s%s", args, i ? "," : "", arg);
    }
    if (syscall) while (n++ < 7) args = fmt("%s,0", args);
    return (Expr){callee.type->result, fmt("(%s%s(%s))", prefix, callee.code, args), true};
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
    return value(pointer(byte), fmt("((uint8_t*)\"%s\")", buf));
}

static void skip_block(void) {
    Token *end = after_block(tok);
    while (tok != end) take();
}

static Expr conditional(void) {
    // The UTF-8 decoder selects the length of a pointer or slice. Only
    // the selected arm is well typed in each specialization.
    if (eq(tok->text, "comptime") && tok->next && tok->next->next &&
        eq(tok->next->next->text, "==")) {
        take();
        Type *left = parse_type();
        need("==");
        Type *right = parse_type();
        if (right != pointer(byte)) fail(prev, "expected a comptime comparison with *u8");
        Expr chosen;
        if (left == right) {
            need("{"); chosen = expression(1); need("}"); need("else");
            skip_block();
        } else {
            skip_block();
            need("else"); need("{"); chosen = expression(1); need("}");
        }
        return chosen;
    }
    Expr test = expression(1);
    need("{");
    Expr yes = expression(1);
    need("}"); need("else");
    Expr no;
    if (eat("if")) no = conditional();
    else { need("{"); no = expression(1); need("}"); }
    Type *type = yes.type == nil ? no.type : yes.type;
    return (Expr){type, fmt("((%s)?(%s):(%s))", test.code, yes.code, no.code),
                  test.effect || yes.effect || no.effect};
}

static Expr constructor(Type *t, char *name) {
    // A generic Some or Err is always in a return position in the subset.
    if (t->record->name->generic) {
        if (!return_type || !return_type->record || return_type->record->body != t->record->body)
            fail(prev, "constructor needs a matching result type");
        t = return_type;
    }
    layout(t->record);
    Binding *tag = find(t->fields, name);
    if (!tag) fail(prev, "unknown variant");
    if (!t->payload) return value(t, tag->code);
    if (!tag->type) return value(t, fmt("((%s){.tag=%s})", t->c, tag->code));
    need("(");
    Expr e = expression(1);
    need(")");
    e.code = fmt("((%s){.tag=%s,.data.v_%s=%s})", t->c, tag->code, name, e.code);
    e.type = t;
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
    if (eat("size_of") || eat("zeroed")) {
        bool size = eq(prev->text, "size_of");
        need("(");
        Type *t = parse_type();
        need(")");
        if (size) return value(word, fmt("((int64_t)sizeof(%s))", t->c));
        return value(t, t->element ? "{0}" : fmt("((%s){0})", t->c));
    }
    if (eat("syscall")) {
        need("(");
        Type *t = NEW(Type);
        t->result = word;
        return call(value(t, "boot_syscall"), true, NULL);
    }
    if (eat("str")) {
        need("(");
        Expr data = expression(1);
        need(")");
        if (data.type != pointer(byte)) fail(prev, "expected a byte pointer for str");
        Type *t = slice(byte);
        char *prefix = "";
        char *s = save(data, &prefix);
        return (Expr){t, fmt("(%s(%s){%s,(int64_t)strlen((const char *)%s)})", prefix, t->c, s, s),
                      data.effect};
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
                      data.effect || len.effect};
    }
    Binding *b = resolve();
    if (b->variant) return constructor(b->type, b->name);
    if (b->is_type) b = applied(b);
    else if (b->generic) {
        need("(");
        if (!type_argument()) return call(value(b->type, b->code), false, b->generic);
        Type *a = parse_type(), *second = NULL;
        need(",");
        if (b->generic->param2) { second = parse_type(); need(","); }
        b = specialize(b->generic, a, second);
        return call(value(b->type, b->code), false, NULL);
    }
    if (!b->is_type) return value(b->type, b->code);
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
        char *stored = save(v, &prefix);
        fields = fmt("%s.f_%s=%s,", fields, name, stored);
        if (!eat(",")) { need("}"); break; }
    }
    return (Expr){b->type, fmt("(%s(%s){%s})", prefix, b->code, fields), true};
}

static Expr unary(void) {
    if (eat("&") || eat("*") || eat("-") || eat("!") || eat("~")) {
        char *op = prev->text;
        Expr e = unary();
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
        } else if (same_line() && eat("(")) e = call(e, false, NULL);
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

// LifeStep and LifeFacts compare scalar fields. Snapshot each operand
// once in source order and ignore padding, just as Jihoop does.
static Expr record_comparison(Expr a, Expr b, char *op) {
    Type *t = a.type;
    if (t != b.type || !eq(t->record->site->text, "struct") ||
        (!eq(op, "==") && !eq(op, "!="))) fail(prev, "unsupported record comparison");
    char *prefix = "", *same = "1";
    char *x = save(a, &prefix);
    char *y = save(b, &prefix);
    for (Binding *f = t->fields; f; f = f->next) {
        Type *field = f->type;
        if (field->record || field->element || field->item)
            fail(prev, "record comparison needs scalar fields");
        same = fmt("%s && %s.%s == %s.%s", same, x, f->code, y, f->code);
    }
    return (Expr){boolean, fmt("(%s%s(%s))", prefix, *op == '!' ? "!" : "", same),
                  a.effect || b.effect};
}

Expr expression(int min) {
    Expr e = unary();
    while (same_line()) {
        int p = precedence(tok->text);
        if (p < min) break;
        char *op = take();
        if (p == 10) {
            e.type = parse_type();
            e.code = fmt("((%s)(%s))", e.type->c, e.code);
            continue;
        }
        Expr b = expression(p+1);
        if (p == 3 && e.type->record && !e.type->sum) {
            e = record_comparison(e, b, op);
            continue;
        }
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

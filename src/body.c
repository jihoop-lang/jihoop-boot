#define _XOPEN_SOURCE 700
#include "boot.h"

Type *return_type;

static void statement(Type *result);
typedef struct Cleanup Cleanup;
struct Cleanup {
    char *code;
    int depth;
    Cleanup *next;
};
static Cleanup *cleanup;
static int depth, loop_depth;

static void release_from(int level) {
    for (Cleanup *c = cleanup; c && c->depth >= level; c = c->next)
        emit("%s\n", c->code);
}

// A direct release can belong to a function or a loop iteration.
// Save its argument now and the return value before running the release.
static void defer_call(void) {
    if ((depth != 1 && depth != loop_depth) || return_type->element)
        fail(prev, "unsupported defer scope");
    Binding *fn = resolve();
    if (!fn->type || fn->type->result != nothing || fn->type->callback)
        fail(prev, "expected a procedure");
    need("(");
    Expr arg = expression(1);
    need(")");
    Binding *param = fn->type->params;
    if (!arg.type->base || !param || param->next || param->type != arg.type)
        fail(prev, "expected a single matching pointer argument");
    char *name = fmt("cleanup%d", ++serial);
    emit("%s %s = %s;\n", arg.type->c, name, arg.code);
    Cleanup *c = NEW(Cleanup);
    *c = (Cleanup){fmt("%s(%s);", fn->code, name), depth, cleanup};
    cleanup = c;
}

static void result_value(Expr value) {
    value = adapt(value, return_type);
    if (!cleanup) emit("return %s;\n", value.code);
    else {
        int id = ++serial;
        emit("%s result%d = %s;\n", return_type->c, id, value.code);
        release_from(1);
        emit("return result%d;\n", id);
    }
}

// The compiler uses ? on calls in the current statement. A different
// success type can require a new wrapper around the same error value.
Expr propagate(Expr e) {
    if (!bodies || !return_type || !e.type->sum || !return_type->sum ||
        e.type->record->body != return_type->record->body)
        fail(prev, "expected matching Result or Option");
    Binding *ok = find(e.type->fields, "Ok");
    Binding *bad = find(e.type->fields, ok ? "Err" : "None");
    if (!ok) ok = find(e.type->fields, "Some");
    Binding *out = bad ? find(return_type->fields, bad->name) : NULL;
    if (!ok || !ok->type || !out || out->type != bad->type)
        fail(prev, "incompatible error type");
    char *id = fmt("check%d", ++serial);
    emit("%s %s = %s;\nif (%s.tag == %s) {\n", e.type->c, id, e.code, id, bad->code);
    char *error = bad->type ? fmt(",.data.v_%s=%s.data.v_%s", bad->name, id, bad->name) : "";
    result_value((Expr){return_type, fmt("((%s){.tag=%s%s})", return_type->c, out->code, error), false, NULL});
    emit("}\n");
    return (Expr){ok->type, fmt("%s.data.v_%s", id, ok->name), false, NULL};
}

static void block(Type *result) {
    Binding *scope = locals;
    depth++;
    need("{");
    emit("{\n");
    while (!eat("}")) {
        if (eat(";")) continue;
        statement(result);
        if (!eat(";") && !eq(tok->text, "}") && same_line())
            fail(tok, "unexpected token %s after statement", tok->text);
    }
    if (result == nothing) release_from(depth);
    while (cleanup && cleanup->depth == depth) cleanup = cleanup->next;
    depth--;
    emit("}\n");
    locals = scope;
}

static void loop_block(void) {
    int outer = loop_depth;
    loop_depth = depth + 1;
    block(nothing);
    loop_depth = outer;
}

// A final if/else or match can return the value of the chosen arm.
Token *after_block(Token *open) {
    if (!eq(open->text, "{")) fail(open, "expected block");
    int depth = 0;
    for (Token *p = open; p->next; p = p->next) {
        if (eq(p->text, "{")) depth++;
        if (eq(p->text, "}") && --depth == 0) return p->next;
    }
    fail(open, "unclosed block");
}

typedef struct {
    char *name, *first, *second;
    Binding *variant;
} Pattern;

// Parse the pattern before binding any names. The initializer to the
// right of "if let" can refer to locals that the pattern will shadow.
static Pattern pattern(void) {
    Pattern p = {0};
    if (tok->next && eq(tok->next->text, ".")) {
        p.variant = resolve();
        if (!p.variant->variant) fail(prev, "expected a constructor pattern");
    } else {
        p.name = identifier();
        p.variant = find(mod->names, p.name);
        if (p.variant && !p.variant->variant) p.variant = NULL;
    }
    if (p.variant) p.name = p.variant->variant;
    if (eat("(")) {
        p.first = identifier();
        if (eat(",")) p.second = identifier();
        need(")");
    }
    return p;
}

static char *bind_pattern(Pattern p, Type *sum, char *id) {
    if (!sum->sum || (p.variant && p.variant->type->record->body != sum->record->body))
        fail(prev, "invalid constructor pattern");
    Binding *tag = find(sum->fields, p.name);
    if (!tag) fail(prev, "unknown case");
    if ((p.first == NULL) != (tag->type == NULL) || (p.second == NULL) != (tag->second == NULL))
        fail(prev, "invalid pattern arity");
    char *field = fmt("%s.data.v_%s", id, p.name);
    if (p.first && !eq(p.first, "_"))
        bind(&locals, p.first, tag->type, p.second ? fmt("%s.a", field) : field);
    if (p.second && !eq(p.second, "_"))
        bind(&locals, p.second, tag->second, fmt("%s.b", field));
    return fmt("%s%s == %s", id, sum->payload ? ".tag" : "", tag->code);
}

static Expr condition(void) {
    if (!eat("let")) return expression(1);
    Pattern p = pattern();
    need("=");
    Expr e = expression(1);
    char *id = fmt("test%d", ++serial);
    emit("%s %s = %s;\n", e.type->c, id, e.code);
    return (Expr){boolean, bind_pattern(p, e.type, id), false, NULL};
}

static bool tail_branch(Token *open) {
    Token *end = after_block(open);
    while (eq(end->text, "else") && eq(end->next->text, "if")) {
        Token *arm = end->next;
        while (arm->next && !eq(arm->text, "{")) arm = arm->next;
        end = after_block(arm);
    }
    return eq(end->text, "else") && eq(end->next->text, "{") &&
           eq(after_block(end->next)->text, "}");
}

static void branch(Type *result) {
    int which = type_branch();
    if (which != -1) {
        if (which) block(result);
        else skip_block();
        if (eat("else")) {
            if (which) skip_block();
            else block(result);
        }
        return;
    }
    Binding *scope = locals;
    Expr test = condition();
    if (result != nothing && !tail_branch(tok)) result = nothing;
    emit("if ((_Bool)(%s))\n", test.code);
    block(result);
    locals = scope;
    if (eat("else")) {
        emit("else {\n");
        if (eat("if")) branch(result);
        else block(result);
        emit("}\n");
    }
}

// The selected branch of a generic initializer may reject null input
// before producing the value used by the rest of the function.
Expr type_arm(void) {
    need("{");
    if (eq(tok->text, "if")) {
        Token *p = tok;
        while (p->next && !eq(p->text, "{")) p = p->next;
        if (p->next && eq(p->next->text, "return") && !eq(after_block(p)->text, "else")) {
            take();
            branch(nothing);
        }
    }
    Expr e = expression(1);
    need("}");
    return e;
}

static Type *match(Type *result, char *dest) {
    Expr e = expression(1);
    Type *inferred = NULL;
    if (!e.type->sum) fail(prev, "expected tag");
    char *id = fmt("match%d", ++serial);
    // A source break inside a match belongs to the enclosing loop. A
    // C switch would consume it, so use a chain of mutually exclusive arms.
    emit("%s %s = %s;\n", e.type->c, id, e.code);
    if (result != nothing && !eq(after_block(tok)->text, "}")) result = nothing;
    need("{");
    bool first = true, wildcard = false;
    while (!eat("}")) {
        Binding *scope = locals;
        if (wildcard) fail(tok, "unexpected arm after wildcard");
        if (!first) emit("else ");
        first = false;
        wildcard = eat("_");
        if (!wildcard) emit("if (%s) ", bind_pattern(pattern(), e.type, id));
        emit("{\n");
        need("=>");
        if (dest && !(eq(tok->text, "{") && eq(tok->next->text, "return"))) {
            Expr v = eq(tok->text, "{") ? expression_block() : expression(1);
            if (!inferred || inferred == nil) inferred = v.type;
            v = adapt(v, inferred);
            emit("%s = %s;\n", dest, v.code);
        } else if (eq(tok->text, "{")) block(result);
        else if (eat("match")) match(result, NULL);
        else if (result == nothing || eq(tok->text, "return")) statement(nothing);
        else result_value(expression(1));
        emit("}\n");
        locals = scope;
        eat(",");
    }
    if (result != nothing) emit("abort();\n");
    return inferred;
}

// Bare strings in a for-in list are counted bytes. Ordinary local
// argv arrays keep their NUL-terminated pointer representation.
static Type *array_literal(char *id, bool text) {
    Type *array = NEW(Type);
    char *items = "";
    int count = 0;
    do {
        Expr item = expression(1);
        if (text) item = adapt(item, slice(byte));
        if (!array->element) array->element = item.type;
        // C does not specify the evaluation order of initializer expressions.
        items = fmt("%s%s[%d] = %s;\n", items, id, count++, item.code);
    } while (eat(",") && !eq(tok->text, "]"));
    need("]");
    emit("%s %s[%d];\n%s", array->element->c, id, count, items);
    return array;
}

static void local(void) {
    bool immutable = eq(prev->text, "let");
    char *name = identifier();
    Type *t = eat(":") ? parse_type() : NULL;
    need("=");
    char *id = fmt("v%d_%s", ++serial, name);
    if (eat("match")) {
        // Delay the switch until its value arms have supplied the local type.
        FILE *outer = bodies;
        char *code;
        size_t size;
        bodies = open_memstream(&code, &size);
        if (!bodies) { perror("open_memstream"); exit(1); }
        Type *found = match(nothing, id);
        if (!t) t = found;
        if (!t || !t->c || t == nothing) fail(prev, "expected a value arm");
        if (ferror(bodies) || fclose(bodies)) fail(prev, "cannot translate match");
        bodies = outer;
        emit("%s %s;\n%s", t->c, id, code);
        free(code);
    } else if (eat("[")) t = array_literal(id, false);
    else {
        Expr e = typed_expression(t);
        // An inferred constant string can supply either a byte pointer
        // or counted text. Save the chosen branch once, including its size.
        if (immutable && !t && e.text) {
            emit("%s text_%s = %s; uint8_t *%s = text_%s.data;\n",
                 slice(byte)->c, id, e.text, id, id);
            bind(&locals, name, pointer(byte), id)->text = fmt("text_%s", id);
            return;
        }
        if (!t) t = e.type;
        if (!t->c && t->result) t = callback_type(t, false);
        if (!t->c || t == nothing) fail(prev, "unsupported local type");
        // zeroed([N]T) supplies a C initializer. Other array values
        // need a full copy, even when the source is a record field.
        if (t->element && e.code[0] != '{') {
            emit("%s %s;\nmemmove(%s, %s, sizeof(%s));\n", t->c, id, id, e.code, id);
        } else emit("%s %s = %s;\n", t->c, id, e.code);
    }
    bind(&locals, name, t, id);
}

// Capture the range once, left to right. A C for loop also
// advances the counter on continue and keeps it local to this block.
static void for_loop(void) {
    Binding *scope = locals;
    char *name = identifier(), *index = NULL;
    if (eat(",")) { index = name; name = identifier(); }
    need("in");
    int id = ++serial;
    emit("{\n");
    Expr first;
    if (eat("[")) {
        char *list = fmt("list%d", id);
        first = (Expr){array_literal(list, true), list, false, NULL};
    } else first = expression(1);
    bool range = eat("..");
    if (range) {
        bool inclusive = eat("=");
        if (index) fail(prev, "expected a slice or array");
        if (first.type != word) fail(prev, "expected i64 range start");
        emit("int64_t i%d = %s;\n", id, first.code);
        Expr stop = expression(1);
        if (stop.type != word) fail(prev, "expected i64 range end");
        emit("int64_t end%d = %s;\n", id, stop.code);
        if (inclusive) {
            // Stop before incrementing INT64_MAX, including on continue.
            emit("for (int more = i%d <= end%d; more; more = i%d < end%d, i%d += more)\n",
                 id, id, id, id, id);
        } else emit("for (; i%d < end%d; ++i%d)\n", id, id, id);
        bind(&locals, name, word, fmt("i%d", id));
    } else if (first.type->record) {
        Binding *next = find(first.type->record->module->names, "next");
        if (!next || !next->type || !next->type->result || !next->type->params || next->type->params->next ||
            next->type->params->type != pointer(first.type)) fail(prev, "expected an iterator");
        Type *option = next->type->result;
        Binding *some = find(option->fields, "Some");
        if (!option->sum || !some || !some->type || some->second || !find(option->fields, "None"))
            fail(prev, "expected next to return Option");
        emit("%s cursor%d = %s;\n", first.type->c, id, first.code);
        emit("for (int64_t i%d = 0; ; i%d++) {\n", id, id);
        emit("%s item%d = %s(&cursor%d);\n", option->c, id, next->code, id);
        emit("if (item%d.tag != %s) break;\n", id, some->code);
        if (index) bind(&locals, index, word, fmt("i%d", id));
        bind(&locals, name, some->type, fmt("item%d.data.v_Some", id));
    } else {
        Type *item = first.type->element;
        if (first.type->item) {
            item = first.type->item;
            emit("%s view%d = %s;\n", first.type->c, id, first.code);
            emit("%s *items%d = view%d.data;\n", item->c, id, id);
            emit("int64_t end%d = view%d.len;\n", id, id);
        } else {
            if (!item || item->element) fail(prev, "expected a range, slice or fixed array");
            if (first.effect) {
                // A returned wrapper's array only lives through this expression.
                emit("%s array%d;\nmemcpy(array%d,%s,sizeof(array%d));\n", first.type->c, id, id, first.code, id);
                first.code = fmt("array%d", id);
            }
            emit("%s *items%d = %s;\n", item->c, id, first.code);
            emit("int64_t end%d = BOOT_LENGTH(%s);\n", id, first.code);
        }
        emit("for (int64_t i%d = 0; i%d < end%d; ++i%d) {\n", id, id, id, id);
        emit("%s item%d = items%d[i%d];\n", item->c, id, id, id);
        if (index) bind(&locals, index, word, fmt("i%d", id));
        bind(&locals, name, item, fmt("item%d", id));
    }
    loop_block();
    if (!range) emit("}\n");
    emit("}\n");
    locals = scope;
}

// A named array result copies every element. A final array literal
// evaluates once in source order and can initialize the wrapper directly.
static void array_result(Expr *tail) {
    char *id = fmt("result%d", ++serial);
    emit("Result_%s %s;\n", return_type->c, id);
    if (!tail && eat("[")) {
        int count = 0;
        while (!eat("]")) {
            Expr item = expression(1);
            emit("%s.items[%d] = %s;\n", id, count++, item.code);
            if (!eat(",")) { need("]"); break; }
        }
        emit("_Static_assert(BOOT_LENGTH(%s.items)==%d, \"array result length\");\n", id, count);
    } else {
        Expr arr = tail ? *tail : expression(1);
        if (arr.type->element != return_type->element || eq(arr.code, "{0}"))
            fail(prev, "expected a named array result");
        emit("_Static_assert(sizeof(%s)==sizeof(%s.items), \"array result size\");\n",
             arr.code, id);
        emit("memcpy(%s.items,%s,sizeof(%s.items));\n", id, arr.code, id);
    }
    emit("return %s;\n", id);
}

static void statement(Type *result) {
    if (eat("var") || eat("let")) local();
    else if (eat("defer")) defer_call();
    else if (eat("if")) branch(result);
    else if (eat("match")) match(result, NULL);
    else if (eat("for")) for_loop();
    else if (eat("while")) {
        emit("for (;;) {\n");
        Binding *scope = locals;
        Expr test = condition();
        emit("if (!(%s)) break;\n", test.code);
        loop_block();
        locals = scope;
        emit("}\n");
    } else if (eat("break") || eat("continue")) {
        if (!loop_depth) fail(prev, "expected an enclosing loop");
        release_from(loop_depth);
        emit("%s;\n", prev->text);
    } else if (eat("return")) {
        if (!same_line() || eq(tok->text, "}") || eq(tok->text, ";")) {
            release_from(1);
            emit("return;\n");
        } else if (return_type->element) array_result(NULL);
        else result_value(expression(1));
    } else if (result->element && eq(tok->text, "[")) array_result(NULL);
    else {
        Expr lhs = expression(1);
        if (same_line() && (eat("=") || eat("+=") || eat("-=") || eat("*="))) {
            char *op = prev->text;
            char *dst = fmt("dst%d", ++serial);
            if (lhs.type->element) {
                if (*op != '=') fail(prev, "invalid array assignment");
                emit("void *%s = &(%s);\n", dst, lhs.code);
                Expr rhs = expression(1);
                if (rhs.type->element && eq(rhs.code, "{0}"))
                    emit("memset(%s, 0, sizeof(%s));\n", dst, lhs.code);
                else emit("memmove(%s, %s, sizeof(%s));\n", dst, rhs.code, lhs.code);
                return;
            }
            emit("%s *%s = &(%s);\n", lhs.type->c, dst, lhs.code);
            if (*op != '=') emit("%s old_%s = *%s;\n", lhs.type->c, dst, dst);
            Expr rhs = typed_expression(lhs.type);
            if (*op == '=') emit("*%s = %s;\n", dst, rhs.code);
            else emit("*%s = (%s)(%sold_%s %c (%s));\n", dst, lhs.type->c,
                        lhs.type->base ? "" : "(uint64_t)", dst, *op, rhs.code);
        } else if (result != nothing && eq(tok->text, "}")) {
            // A final call such as fatal() cannot return in a well-typed
            // value body. The C declaration alone has no such information.
            if (lhs.type == nothing) emit("%s; abort();\n", lhs.code);
            else if (result->element) array_result(&lhs);
            else result_value(lhs);
        }
        else emit("%s;\n", lhs.code);
    }
}

void function(Decl *d) {
    tok = d->body;
    mod = d->module;
    locals = d->params;
    emit("%s\n", d->signature);
    return_type = d->name->type->result;
    if (eat("=")) {
        if (return_type == nothing || !same_line() || !tok->next)
            fail(prev, "expected a typed single-line expression body");
        emit("{\n");
        Expr result = adapt(expression(1), return_type);
        if (prev->line != d->body->line || (same_line() && tok->next))
            fail(tok, "invalid expression body");
        emit("return %s;\n}\n", result.code);
    } else block(return_type);
    locals = NULL;
}

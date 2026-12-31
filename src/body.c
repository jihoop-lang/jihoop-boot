#include "boot.h"

Type *return_type;

static void statement(Type *result);
static char *cleanup;
static int depth;

// The terminal editor defers a single direct, one-argument release in
// the outer function block. Save the argument now and the result on exit.
static void defer_call(void) {
    if (depth != 1 || cleanup || return_type->element) fail(prev, "unsupported defer scope");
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
    cleanup = fmt("%s(%s);", fn->code, name);
}

static void result_value(Expr value) {
    value = adapt(value, return_type);
    if (!cleanup) emit("return %s;\n", value.code);
    else {
        int id = ++serial;
        emit("%s result%d = %s;\n%s\nreturn result%d;\n",
             return_type->c, id, value.code, cleanup, id);
    }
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
    if (--depth == 0 && cleanup) {
        if (result == nothing) emit("%s\n", cleanup);
        cleanup = NULL;
    }
    emit("}\n");
    locals = scope;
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

static void branch(Type *result) {
    Expr condition = expression(1);
    if (result != nothing) {
        Token *end = after_block(tok);
        if (!eq(end->text, "else") || !eq(end->next->text, "{") ||
            !eq(after_block(end->next)->text, "}")) result = nothing;
    }
    emit("if ((_Bool)(%s))\n", condition.code);
    block(result);
    if (eat("else")) {
        emit("else {\n");
        if (eat("if")) branch(result);
        else block(result);
        emit("}\n");
    }
}

static void match(Type *result) {
    Expr e = expression(1);
    if (!e.type->sum) fail(prev, "expected tag");
    char *id = fmt("match%d", ++serial);
    if (e.type->payload) {
        emit("%s %s = %s;\n", e.type->c, id, e.code);
        emit("switch (%s.tag) {\n", id);
    } else emit("switch (%s) {\n", e.code);
    if (result != nothing && !eq(after_block(tok)->text, "}")) result = nothing;
    need("{");
    while (!eat("}")) {
        Binding *scope = locals;
        if (eat("_")) emit("default: {\n");
        else {
            char *name;
            if (tok->next && eq(tok->next->text, ".")) {
                Binding *tag = resolve();
                if (!tag->variant || tag->type->record->body != e.type->record->body)
                    fail(prev, "invalid qualified case");
                name = tag->name;
            } else name = identifier();
            Binding *tag = find(e.type->fields, name);
            if (!tag) fail(prev, "unknown case");
            emit("case %s: {\n", tag->code);
            if (tag->type) {
                need("(");
                if (!eat("_")) bind(&locals, identifier(), tag->type, fmt("%s.data.v_%s", id, name));
                need(")");
            }
        }
        need("=>");
        if (eq(tok->text, "{")) block(result);
        else if (eat("match")) match(result);
        else if (result == nothing || eq(tok->text, "return")) statement(nothing);
        else result_value(expression(1));
        emit("break; }\n");
        locals = scope;
        eat(",");
    }
    emit("}\n");
    if (result != nothing) emit("abort();\n");
}

// Bare strings in a for-in list are counted bytes. Ordinary local
// argv arrays keep their NUL-terminated pointer representation.
static Type *array_literal(char *id, bool text) {
    Type *array = NEW(Type);
    char *items = "";
    do {
        Expr item = expression(1);
        if (item.effect) fail(prev, "effectful array literal");
        if (text) item = adapt(item, slice(byte));
        if (!array->element) array->element = item.type;
        items = fmt("%s%s,", items, item.code);
    } while (eat(","));
    need("]");
    emit("%s %s[] = {%s};\n", array->element->c, id, items);
    return array;
}

static void local(void) {
    bool immutable = eq(prev->text, "let");
    char *name = identifier();
    Type *t = eat(":") ? parse_type() : NULL;
    need("=");
    char *id = fmt("v%d_%s", ++serial, name);
    if (eat("[")) t = array_literal(id, false);
    else {
        Expr e = adapt(expression(1), t);
        // An inferred constant string can supply either a byte pointer
        // or counted text. Save the chosen branch once, including its size.
        if (immutable && !t && e.text) {
            emit("%s text_%s = %s; uint8_t *%s = text_%s.data;\n",
                 slice(byte)->c, id, e.text, id, id);
            bind(&locals, name, pointer(byte), id)->text = fmt("text_%s", id);
            return;
        }
        if (!t) t = e.type;
        if (!t->c || t == nothing) fail(prev, "unsupported local type");
        // zeroed([N]T) supplies a C initializer. Other array values
        // need a full copy, even when the source is a record field.
        if (t->element && e.code[0] != '{') {
            emit("%s %s;\nmemmove(%s, %s, sizeof(%s));\n", t->c, id, id, e.code, id);
        } else emit("%s %s = %s;\n", t->c, id, e.code);
    }
    bind(&locals, name, t, id);
}

// Capture the half-open range once, left to right. A C for loop also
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
        if (index) fail(prev, "expected a slice or array");
        if (first.type != word) fail(prev, "expected i64 range start");
        emit("int64_t i%d = %s;\n", id, first.code);
        Expr stop = expression(1);
        if (stop.type != word) fail(prev, "expected i64 range end");
        emit("int64_t end%d = %s;\n", id, stop.code);
        emit("for (; i%d < end%d; ++i%d)\n", id, id, id);
        bind(&locals, name, word, fmt("i%d", id));
    } else {
        Type *item = first.type->element;
        if (first.type->item) {
            item = first.type->item;
            emit("%s view%d = %s;\n", first.type->c, id, first.code);
            emit("%s *items%d = view%d.data;\n", item->c, id, id);
            emit("int64_t end%d = view%d.len;\n", id, id);
        } else {
            if (!item || item->element) fail(prev, "expected a range, slice or fixed array");
            emit("%s *items%d = %s;\n", item->c, id, first.code);
            emit("int64_t end%d = BOOT_LENGTH(%s);\n", id, first.code);
        }
        emit("for (int64_t i%d = 0; i%d < end%d; ++i%d) {\n", id, id, id, id);
        emit("%s item%d = items%d[i%d];\n", item->c, id, id, id);
        if (index) bind(&locals, index, word, fmt("i%d", id));
        bind(&locals, name, item, fmt("item%d", id));
    }
    block(nothing);
    if (!range) emit("}\n");
    emit("}\n");
    locals = scope;
}

// A named array result copies every element. A final array literal
// evaluates once in source order and can initialize the wrapper directly.
static void array_result(void) {
    char *id = fmt("result%d", ++serial);
    emit("Result_%s %s;\n", return_type->c, id);
    if (eat("[")) {
        int count = 0;
        while (!eat("]")) {
            Expr item = expression(1);
            emit("%s.items[%d] = %s;\n", id, count++, item.code);
            if (!eat(",")) { need("]"); break; }
        }
        emit("_Static_assert(BOOT_LENGTH(%s.items)==%d, \"array result length\");\n", id, count);
    } else {
        Expr arr = expression(1);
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
    else if (eat("match")) match(result);
    else if (eat("for")) for_loop();
    else if (eat("while")) {
        emit("for (;;) {\n");
        Expr condition = expression(1);
        emit("if (!(%s)) break;\n", condition.code);
        block(nothing);
        emit("}\n");
    } else if (eat("break") || eat("continue")) emit("%s;\n", prev->text);
    else if (eat("return")) {
        if (!same_line() || eq(tok->text, "}") || eq(tok->text, ";"))
            emit("%s return;\n", cleanup ? cleanup : "");
        else if (return_type->element) array_result();
        else result_value(expression(1));
    } else if (result->element && eq(tok->text, "[")) array_result();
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
            Expr rhs = adapt(expression(1), lhs.type);
            if (*op == '=') emit("*%s = %s;\n", dst, rhs.code);
            else emit("*%s = (%s)(%sold_%s %c (%s));\n", dst, lhs.type->c,
                        lhs.type->base ? "" : "(uint64_t)", dst, *op, rhs.code);
        } else if (result != nothing && eq(tok->text, "}")) {
            // A final call such as fatal() cannot return in a well-typed
            // value body. The C declaration alone has no such information.
            if (lhs.type == nothing) emit("%s; abort();\n", lhs.code);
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

#include "boot.h"

Type *return_type;

static void statement(Type *result);

static void block(Type *result) {
    Binding *scope = locals;
    need("{");
    emit("{\n");
    while (!eat("}")) {
        if (eat(";")) continue;
        statement(result);
        if (!eat(";") && !eq(tok->text, "}") && same_line())
            fail(tok, "unexpected token %s after statement", tok->text);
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
        else emit("return %s;\n", expression(1).code);
        emit("break; }\n");
        locals = scope;
        eat(",");
    }
    emit("}\n");
    if (result != nothing) emit("abort();\n");
}

static void local(void) {
    char *name = identifier();
    Type *t = eat(":") ? parse_type() : NULL;
    need("=");
    char *id = fmt("v%d_%s", ++serial, name);
    if (eat("[")) {
        Type *array = NEW(Type);
        char *items = "";
        do {
            Expr item = expression(1);
            if (item.effect) fail(prev, "effectful array literal");
            // The first item fixes the element type, even with a final null.
            if (!array->element) array->element = item.type;
            items = fmt("%s%s,", items, item.code);
        } while (eat(","));
        need("]");
        emit("%s %s[] = {%s};\n", array->element->c, id, items);
        t = array;
    } else {
        Expr e = expression(1);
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
    char *name = identifier();
    need("in");
    int id = ++serial;
    emit("{\n");
    Expr first = expression(1);
    if (eat("..")) {
        if (first.type != word) fail(prev, "expected i64 range start");
        emit("int64_t i%d = %s;\n", id, first.code);
        Expr stop = expression(1);
        if (stop.type != word) fail(prev, "expected i64 range end");
        emit("int64_t end%d = %s;\n", id, stop.code);
        emit("for (; i%d < end%d; ++i%d)\n", id, id, id);
        bind(&locals, name, word, fmt("i%d", id));
    } else {
        Type *item = first.type->element;
        if (!item || item->element) fail(prev, "expected a range or fixed array");
        emit("%s *items%d = %s;\n", item->c, id, first.code);
        emit("for (int64_t i%d = 0; i%d < BOOT_LENGTH(%s); ++i%d) {\n",
             id, id, first.code, id);
        emit("%s item%d = items%d[i%d];\n", item->c, id, id, id);
        bind(&locals, name, item, fmt("item%d", id));
    }
    block(nothing);
    if (first.type->element) emit("}\n");
    emit("}\n");
    locals = scope;
}

static void statement(Type *result) {
    if (eat("var") || eat("let")) local();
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
        if (!same_line() || eq(tok->text, "}") || eq(tok->text, ";")) emit("return;\n");
        else {
            Expr e = expression(1);
            emit("return %s;\n", e.code);
        }
    } else {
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
            Expr rhs = expression(1);
            if (*op == '=') emit("*%s = %s;\n", dst, rhs.code);
            else emit("*%s = (%s)(%sold_%s %c (%s));\n", dst, lhs.type->c,
                        lhs.type->base ? "" : "(uint64_t)", dst, *op, rhs.code);
        } else if (result != nothing && eq(tok->text, "}")) {
            // A final call such as fatal() cannot return in a well-typed
            // value body. The C declaration alone has no such information.
            if (lhs.type == nothing) emit("%s; abort();\n", lhs.code);
            else emit("return %s;\n", lhs.code);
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
        Expr result = expression(1);
        if (prev->line != d->body->line || (same_line() && tok->next))
            fail(tok, "invalid expression body");
        emit("return %s;\n}\n", result.code);
    } else block(return_type);
    locals = NULL;
}

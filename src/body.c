#include "boot.h"

static void statement(Type *result);

static void block(Type *result) {
    Binding *scope = locals;
    need("{");
    puts("{");
    while (!eat("}")) {
        if (eat(";")) continue;
        statement(result);
        if (!eat(";") && !eq(tok->text, "}") && same_line())
            fail(tok, "unexpected token %s after statement", tok->text);
    }
    puts("}");
    locals = scope;
}

static void branch(void) {
    Expr condition = expression(1);
    printf("if ((_Bool)(%s))\n", condition.code);
    block(nothing);
    if (eat("else")) {
        puts("else {");
        if (eat("if")) branch();
        else block(nothing);
        puts("}");
    }
}

static void match(void) {
    Expr e = expression(1);
    if (!e.type->sum) fail(prev, "expected tag");
    printf("switch (%s) {\n", e.code);
    need("{");
    while (!eat("}")) {
        Binding *tag = find(e.type->fields, identifier());
        if (!tag) fail(prev, "unknown case");
        need("=>");
        printf("case %s: {\n", tag->code);
        if (eq(tok->text, "{")) block(nothing);
        else statement(nothing);
        puts("break; }");
        eat(",");
    }
    puts("}");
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
        printf("%s %s[] = {%s};\n", array->element->c, id, items);
        t = array;
    } else {
        Expr e = expression(1);
        if (!t) t = e.type;
        if (!t->c || t == nothing) fail(prev, "unsupported local type");
        printf("%s %s = %s;\n", t->c, id, e.code);
    }
    bind(&locals, name, t, id);
}

static void statement(Type *result) {
    if (eat("var") || eat("let")) local();
    else if (eat("if")) branch();
    else if (eat("match")) match();
    else if (eat("while")) {
        puts("for (;;) {");
        Expr condition = expression(1);
        printf("if (!(%s)) break;\n", condition.code);
        block(nothing);
        puts("}");
    } else if (eat("break") || eat("continue")) printf("%s;\n", prev->text);
    else if (eat("return")) {
        if (!same_line() || eq(tok->text, "}") || eq(tok->text, ";")) puts("return;");
        else {
            Expr e = expression(1);
            printf("return %s;\n", e.code);
        }
    } else {
        Expr lhs = expression(1);
        if (same_line() && (eat("=") || eat("+=") || eat("-=") || eat("*="))) {
            char *op = prev->text;
            char *dst = fmt("dst%d", ++serial);
            if (lhs.type->element) {
                if (*op != '=') fail(prev, "invalid array assignment");
                printf("void *%s = &(%s);\n", dst, lhs.code);
                Expr rhs = expression(1);
                printf("memmove(%s, %s, sizeof(%s));\n", dst, rhs.code, lhs.code);
                return;
            }
            printf("%s *%s = &(%s);\n", lhs.type->c, dst, lhs.code);
            if (*op != '=') printf("%s old_%s = *%s;\n", lhs.type->c, dst, dst);
            Expr rhs = expression(1);
            if (*op == '=') printf("*%s = %s;\n", dst, rhs.code);
            else printf("*%s = (%s)(%sold_%s %c (%s));\n", dst, lhs.type->c,
                        lhs.type->base ? "" : "(uint64_t)", dst, *op, rhs.code);
        } else if (result != nothing && eq(tok->text, "}")) printf("return %s;\n", lhs.code);
        else printf("%s;\n", lhs.code);
    }
}

void function(Decl *d) {
    tok = d->body;
    mod = d->module;
    locals = d->params;
    puts(d->signature);
    block(d->name->type->result);
    locals = NULL;
}

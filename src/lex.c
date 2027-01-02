#include "boot.h"

Token *tok, *prev;
int serial;

// All objects live until the translator exits.
void *allocate(size_t size) {
    void *p = calloc(1, size);
    if (!p) { perror("calloc"); exit(1); }
    return p;
}

char *fmt(const char *pattern, ...) {
    va_list ap;
    va_start(ap, pattern);
    int n = vsnprintf(NULL, 0, pattern, ap);
    va_end(ap);
    if (n < 0) { perror("format"); exit(1); }
    char *s = allocate((size_t)n + 1);
    va_start(ap, pattern);
    vsnprintf(s, (size_t)n + 1, pattern, ap);
    va_end(ap);
    return s;
}

_Noreturn void fail(Token *at, const char *pattern, ...) {
    fprintf(stderr, "%s:%d: ", at->file, at->line);
    va_list ap;
    va_start(ap, pattern);
    vfprintf(stderr, pattern, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

char *take(void) {
    if (!tok->next) fail(tok, "unexpected end of file");
    prev = tok;
    tok = tok->next;
    return prev->text;
}

bool eat(const char *s) {
    if (!eq(tok->text, s)) return false;
    take();
    return true;
}

void need(const char *s) {
    if (!eat(s)) fail(tok, "expected %s, got %s", s, tok->text);
}

char *identifier(void) {
    if (!isalpha((unsigned char)*tok->text) && *tok->text != '_')
        fail(tok, "expected name, got %s", tok->text);
    return take();
}

bool same_line(void) { return tok->line == prev->line; }

Token *lex(char *path) {
    FILE *f = fopen(path, "rb");
    if (!f || fseek(f, 0, SEEK_END)) { perror(path); exit(1); }
    long n = ftell(f);
    if (n < 0 || n > 16777216) { fprintf(stderr, "%s: invalid size\n", path); exit(1); }
    rewind(f);
    unsigned char *p = allocate(n + 2);
    if (fread(p, 1, n, f) != (size_t)n || memchr(p, 0, n)) {
        fprintf(stderr, "%s: invalid source\n", path);
        exit(1);
    }
    fclose(f);
    return tokens(path, p, 1);
}

Token *tokens(char *path, unsigned char *p, int line) {
    Token head = {0}, *last = &head;
    for (;;) {
        if (isspace(*p)) { if (*p++ == '\n') line++; continue; }
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n') p++;
            continue;
        }
        last->next = NEW(Token);
        last = last->next;
        last->file = path;
        last->line = line;
        unsigned char *start = p;
        if (!*p) { last->text = "<eof>"; return head.next; }
        if (isalnum(*p) || *p == '_') {
            while (isalnum(*p) || *p == '_') p++;
        } else if (*p == '"' || *p == 39 || *p == 96) {
            int quote = *p++;
            while (*p && *p != quote) {
                if (*p == '\n') line++;
                if (*p == '\\' && quote != 96 && p[1]) p++;
                p++;
            }
            if (!*p) fail(last, "unterminated literal");
            p++;
        } else {
            int c = *p++;
            if ((*p == '=' && strchr("=<>!+-*", c)) ||
                (*p == c && strchr("<>&|.", c)) ||
                (*p == '>' && (c == '=' || c == '-' || c == '|'))) p++;
        }
        last->text = fmt("%.*s", (int)(p-start), (char *)start);
    }
}

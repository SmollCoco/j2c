#include "j2c.h"

void *xcalloc(size_t n, size_t sz) {
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) { fprintf(stderr, "j2c: mémoire épuisée\n"); exit(1); }
    return p;
}

char *xstrdup(const char *s) {
    size_t n = strlen(s);
    char *p = xcalloc(n + 1, 1);
    memcpy(p, s, n);
    return p;
}

char *xsprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *p = xcalloc(n + 1, 1);
    va_start(ap, fmt);
    vsnprintf(p, n + 1, fmt, ap);
    va_end(ap);
    return p;
}

void vpush(Vec *v, void *x) {
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->v = realloc(v->v, v->cap * sizeof(void *));
    }
    v->v[v->n++] = x;
}

void bputn(Buf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->s = realloc(b->s, b->cap);
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}

void bput(Buf *b, const char *s) { bputn(b, s, strlen(s)); }

void bprintf(Buf *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char tmp[256];
    char *p = n < (int)sizeof tmp ? tmp : xcalloc(n + 1, 1);
    va_start(ap, fmt);
    vsnprintf(p, n + 1, fmt, ap);
    va_end(ap);
    bputn(b, p, n);
    if (p != tmp) free(p);
}

char *bdone(Buf *b) {
    char *s = b->s ? b->s : xstrdup("");
    b->s = NULL;
    b->n = b->cap = 0;
    return s;
}

/* table de hachage pour interner les chaînes : comparaison par pointeur ensuite */
static struct { const char **v; size_t cap, n; } itab;

static uint64_t hash(const char *s, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 1099511628211ull;
    return h;
}

const char *internn(const char *s, size_t n) {
    if (itab.n * 2 >= itab.cap) {
        size_t ncap = itab.cap ? itab.cap * 2 : 1024;
        const char **nv = xcalloc(ncap, sizeof *nv);
        for (size_t i = 0; i < itab.cap; i++) {
            const char *e = itab.v[i];
            if (!e) continue;
            size_t j = hash(e, strlen(e)) & (ncap - 1);
            while (nv[j]) j = (j + 1) & (ncap - 1);
            nv[j] = e;
        }
        free(itab.v);
        itab.v = nv;
        itab.cap = ncap;
    }
    size_t j = hash(s, n) & (itab.cap - 1);
    while (itab.v[j]) {
        if (strlen(itab.v[j]) == n && memcmp(itab.v[j], s, n) == 0) return itab.v[j];
        j = (j + 1) & (itab.cap - 1);
    }
    char *p = xcalloc(n + 1, 1);
    memcpy(p, s, n);
    itab.v[j] = p;
    itab.n++;
    return p;
}

const char *intern(const char *s) { return internn(s, strlen(s)); }

char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *p = xcalloc(n + 1, 1);
    if (fread(p, 1, n, f) != (size_t)n) { fclose(f); free(p); return NULL; }
    fclose(f);
    return p;
}

void fatal(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (file) fprintf(stderr, "%s:%d: erreur: ", file, line);
    else fprintf(stderr, "j2c: erreur: ");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

Node *new_node(int kind, const char *file, int line) {
    Node *n = xcalloc(1, sizeof *n);
    n->kind = kind;
    n->file = file;
    n->line = line;
    return n;
}

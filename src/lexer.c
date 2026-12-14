/* Analyse lexicale : texte source -> tableau de tokens terminé par TK_EOF. */
#include "j2c.h"
#include <ctype.h>

static const char *keywords[] = {
    "abstract", "boolean", "break", "byte", "case", "catch", "char", "class", "continue",
    "default", "do", "double", "else", "extends", "false", "final", "finally", "float", "for",
    "if", "implements", "import", "instanceof", "int", "interface", "long", "native", "new",
    "null", "package", "private", "protected", "public", "return", "short", "static", "super",
    "switch", "synchronized", "this", "throw", "throws", "transient", "true", "try", "void",
    "volatile", "while", NULL
};

/* du plus long au plus court : on prend toujours le plus long qui colle.
 * ">>" et ">>>" ne sont pas des tokens : le parser recolle les ">" adjacents,
 * ce qui permet de fermer List<List<X>> sans cas particulier. */
static const char *ops[] = {
    ">>>=", "<<=", ">>=", "...", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=",
    "*=", "/=", "%=", "&=", "|=", "^=", "<<", "(", ")", "{", "}", "[", "]", ";", ",", ".",
    "@", "=", ">", "<", "!", "~", "?", ":", "+", "-", "*", "/", "&", "|", "^", "%", NULL
};

typedef struct { Token *v; int n, cap; } TokVec;

static void push(TokVec *tv, Token t) {
    if (tv->n == tv->cap) {
        tv->cap = tv->cap ? tv->cap * 2 : 1024;
        tv->v = realloc(tv->v, tv->cap * sizeof(Token));
    }
    tv->v[tv->n++] = t;
}

static void put_utf8(Buf *b, unsigned cp) {
    char c[4];
    if (cp < 0x80) { c[0] = cp; bputn(b, c, 1); }
    else if (cp < 0x800) { c[0] = 0xC0 | cp >> 6; c[1] = 0x80 | (cp & 63); bputn(b, c, 2); }
    else { c[0] = 0xE0 | cp >> 12; c[1] = 0x80 | (cp >> 6 & 63); c[2] = 0x80 | (cp & 63); bputn(b, c, 3); }
}

/* décode une séquence d'échappement ; p pointe après le '\' */
static unsigned escape(const char **pp, const char *file, int line) {
    const char *p = *pp;
    unsigned c;
    switch (*p) {
    case 'n': c = '\n'; p++; break;
    case 't': c = '\t'; p++; break;
    case 'r': c = '\r'; p++; break;
    case 'b': c = '\b'; p++; break;
    case 'f': c = '\f'; p++; break;
    case 's': c = ' '; p++; break;
    case '\\': case '\'': case '"': c = *p++; break;
    case 'u':
        while (*p == 'u') p++;
        c = 0;
        for (int i = 0; i < 4; i++, p++) {
            if (!isxdigit((unsigned char)*p)) fatal(file, line, "échappement \\u invalide");
            c = c * 16 + (isdigit((unsigned char)*p) ? *p - '0' : (tolower(*p) - 'a' + 10));
        }
        break;
    default:
        if (*p >= '0' && *p <= '7') {
            c = 0;
            for (int i = 0; i < 3 && *p >= '0' && *p <= '7'; i++) c = c * 8 + (*p++ - '0');
            break;
        }
        fatal(file, line, "échappement inconnu \\%c", *p);
    }
    *pp = p;
    return c;
}

Token *lex(const char *file, const char *src) {
    TokVec tv = {0};
    const char *p = src;
    int line = 1;
    bool ws = true; /* un blanc précède le token courant */

    for (;;) {
        /* blancs et commentaires */
        if (*p == '\n') { line++; p++; ws = true; continue; }
        if (isspace((unsigned char)*p)) { p++; ws = true; continue; }
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; ws = true; continue; }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/')) { if (*p == '\n') line++; p++; }
            if (!*p) fatal(file, line, "commentaire non terminé");
            p += 2;
            ws = true;
            continue;
        }

        Token t = {0};
        t.file = file;
        t.line = line;
        t.adj = !ws;
        ws = false;

        if (!*p) { t.k = TK_EOF; t.s = ""; push(&tv, t); break; }

        if (isalpha((unsigned char)*p) || *p == '_' || *p == '$') {
            const char *s = p;
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '$') p++;
            t.s = internn(s, p - s);
            t.k = TK_ID;
            for (int i = 0; keywords[i]; i++)
                if (strcmp(keywords[i], t.s) == 0) { t.k = TK_KW; break; }
            push(&tv, t);
            continue;
        }

        if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
            const char *s = p;
            char digits[128];
            int nd = 0;
            bool is_float = false;
            if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
                p += 2;
                uint64_t v = 0;
                while (isxdigit((unsigned char)*p) || *p == '_') {
                    if (*p != '_') v = v * 16 + (isdigit((unsigned char)*p) ? *p - '0' : tolower(*p) - 'a' + 10);
                    p++;
                }
                t.iv = v;
            } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
                p += 2;
                uint64_t v = 0;
                while (*p == '0' || *p == '1' || *p == '_') { if (*p != '_') v = v * 2 + (*p - '0'); p++; }
                t.iv = v;
            } else {
                while (isdigit((unsigned char)*p) || *p == '_') { if (*p != '_' && nd < 120) digits[nd++] = *p; p++; }
                if (*p == '.' && isdigit((unsigned char)p[1])) {
                    is_float = true;
                    digits[nd++] = *p++;
                    while (isdigit((unsigned char)*p) || *p == '_') { if (*p != '_' && nd < 120) digits[nd++] = *p; p++; }
                } else if (*p == '.' && !isalpha((unsigned char)p[1])) {
                    /* "1." */
                    is_float = true;
                    digits[nd++] = *p++;
                }
                if (*p == 'e' || *p == 'E') {
                    is_float = true;
                    digits[nd++] = *p++;
                    if (*p == '+' || *p == '-') digits[nd++] = *p++;
                    while (isdigit((unsigned char)*p)) { if (nd < 120) digits[nd++] = *p; p++; }
                }
                digits[nd] = 0;
                if (is_float) t.dv = strtod(digits, NULL);
                else if (digits[0] == '0' && nd > 1) t.iv = strtoull(digits, NULL, 8);
                else t.iv = strtoull(digits, NULL, 10);
            }
            if (*p == 'L' || *p == 'l') { p++; t.k = TK_LONG; }
            else if (*p == 'f' || *p == 'F') { p++; t.k = TK_FLOAT; if (!is_float) t.dv = (double)t.iv; t.dv = (float)t.dv; }
            else if (*p == 'd' || *p == 'D') { p++; t.k = TK_DOUBLE; if (!is_float) t.dv = (double)t.iv; }
            else t.k = is_float ? TK_DOUBLE : TK_INT;
            if (t.k == TK_INT && t.iv > 0xFFFFFFFFull) fatal(file, line, "littéral entier trop grand: %.*s", (int)(p - s), s);
            t.s = internn(s, p - s);
            push(&tv, t);
            continue;
        }

        if (*p == '"') {
            Buf b = {0};
            p++;
            while (*p != '"') {
                if (!*p || *p == '\n') fatal(file, line, "chaîne non terminée");
                if (*p == '\\') { p++; put_utf8(&b, escape(&p, file, line)); }
                else bputn(&b, p++, 1);
            }
            p++;
            t.k = TK_STR;
            t.slen = (int)b.n;
            t.str = bdone(&b);
            t.s = "\"";
            push(&tv, t);
            continue;
        }

        if (*p == '\'') {
            p++;
            unsigned c;
            if (*p == '\\') { p++; c = escape(&p, file, line); }
            else c = (unsigned char)*p++;
            if (*p != '\'') fatal(file, line, "caractère littéral invalide");
            p++;
            t.k = TK_CHAR;
            t.iv = c;
            t.s = "'";
            push(&tv, t);
            continue;
        }

        bool found = false;
        for (int i = 0; ops[i]; i++) {
            size_t n = strlen(ops[i]);
            if (strncmp(p, ops[i], n) == 0) {
                t.k = TK_OP;
                t.s = intern(ops[i]);
                p += n;
                found = true;
                break;
            }
        }
        if (!found) fatal(file, line, "caractère inattendu '%c'", *p);
        push(&tv, t);
    }
    return tv.v;
}

/* j2c: compilateur d'un sous-ensemble de Java vers C.
 * Ce fichier regroupe les structures partagées par toutes les phases. */
#ifndef J2C_H
#define J2C_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- utilitaires (util.c) ---------- */

typedef struct { void **v; int n, cap; } Vec;
void vpush(Vec *v, void *x);
#define VAT(vec, i) ((vec).v[i])

typedef struct { char *s; size_t n, cap; } Buf;
void bput(Buf *b, const char *s);
void bputn(Buf *b, const char *s, size_t n);
void bprintf(Buf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
char *bdone(Buf *b); /* rend la chaîne et remet le buffer à zéro */

void *xcalloc(size_t n, size_t sz);
char *xstrdup(const char *s);
char *xsprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
const char *intern(const char *s);
const char *internn(const char *s, size_t n);
char *read_file(const char *path);
_Noreturn void fatal(const char *file, int line, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

/* ---------- lexer (lexer.c) ---------- */

enum { TK_EOF, TK_ID, TK_KW, TK_OP, TK_INT, TK_LONG, TK_FLOAT, TK_DOUBLE, TK_CHAR, TK_STR };

typedef struct {
    int k;
    const char *s;  /* texte interné (identifiant, mot-clé, opérateur) */
    uint64_t iv;    /* valeur des littéraux entiers et caractères */
    double dv;      /* valeur des littéraux flottants */
    char *str;      /* contenu décodé des chaînes */
    int slen;
    bool adj;       /* collé au token précédent (sert à recoller ">" ">") */
    const char *file;
    int line;
} Token;

Token *lex(const char *file, const char *src);

/* ---------- AST et modèle sémantique ---------- */

typedef struct Type Type;
typedef struct JClass JClass;
typedef struct Field Field;
typedef struct Method Method;
typedef struct Local Local;
typedef struct Node Node;

/* type tel qu'écrit dans le source, résolu par sema */
typedef struct TypeRef {
    const char *name; /* "int", "String", "java.awt.Point"... */
    int dims;
    Vec args;         /* TypeRef* : arguments génériques */
    const char *file;
    int line;
} TypeRef;

enum TypeKind { T_VOID, T_BOOL, T_BYTE, T_SHORT, T_CHAR, T_INT, T_LONG, T_FLOAT, T_DOUBLE, T_NULL, T_CLASS, T_ARRAY };

struct Type {
    int k;
    JClass *cls;   /* T_CLASS */
    Type *elem;   /* T_ARRAY */
    Type *arr;    /* cache du type tableau de ce type */
    Vec args;     /* Type* : arguments génériques (T_CLASS) */
};

typedef struct {
    int k;        /* T_BOOL..T_DOUBLE, ou T_CLASS pour une chaîne */
    int64_t i;
    double d;
    const char *s;
    int slen;
} Const;

enum {
    M_PUBLIC = 1, M_PRIVATE = 2, M_PROTECTED = 4, M_STATIC = 8, M_FINAL = 16, M_ABSTRACT = 32,
    M_NATIVE = 64, M_VOLATILE = 128, M_SYNCHRONIZED = 256, M_TRANSIENT = 512
};

struct Local {
    const char *name;
    TypeRef *tref;
    Type *ty;
    char *cname;
    bool is_param;
    bool assigned;  /* réaffecté dans le corps (paramètres : il faut alors le posséder) */
};

struct Field {
    const char *name;   /* NULL pour un bloc d'initialisation static { } ou { } */
    TypeRef *tref;
    int mods;
    Node *init;
    JClass *owner;
    Type *ty;
    int line;
    int cstate;         /* 0 = pas évalué, 1 = en cours, 2 = fait */
    bool is_const;
    Const cv;
};

struct Method {
    const char *name;
    TypeRef *ret_ref;
    Vec params;        /* Local* */
    int mods;
    Node *body;        /* N_BLOCK ou NULL */
    JClass *owner;
    Type *ret;
    bool is_ctor;
    int sel;           /* sélecteur virtuel, -1 si appel direct */
    char *cname;
    int line;
    bool checked;
};

struct JClass {
    const char *name;
    int mods;
    bool is_iface;
    bool is_lib;
    const char *file;
    int line;
    TypeRef *super_ref;
    Vec iface_refs;    /* TypeRef* */
    Vec tvars;         /* const char* : paramètres de type */
    Vec static_imports;/* const char* : classes importées en "import static X.*" */
    JClass *super;
    Vec ifaces;        /* JClass* */
    Vec fields;        /* Field* (dans l'ordre du source, blocs d'init compris) */
    Vec methods;       /* Method* (constructeurs compris) */
    Type *type;
    bool resolved;
    Method **vtab;     /* tableau [nsel] calculé par sema */
};

enum NodeKind {
    /* expressions */
    N_INT, N_LONG, N_FLOAT, N_DOUBLE, N_CHAR, N_STR, N_BOOL, N_NULL,
    N_NAME, N_FIELD, N_CALL, N_NEW, N_NEWARRAY, N_ARRAYINIT, N_INDEX,
    N_UNARY, N_PREINC, N_POSTINC, N_BINARY, N_ASSIGN, N_COND, N_CAST, N_INSTANCEOF,
    N_THIS, N_SUPER, N_CLASSREF, N_PKG, N_BOX, N_UNBOX, N_LENGTH,
    /* instructions */
    N_BLOCK, N_LOCALVAR, N_VARDECL, N_EXPRSTMT, N_IF, N_WHILE, N_DO, N_FOR, N_FOREACH,
    N_SWITCH, N_CASE, N_BREAK, N_CONTINUE, N_RETURN, N_LABELED, N_TRY, N_THROW, N_EMPTY,
    N_CTORCALL /* this(...) ou super(...) en tête de constructeur */
};

struct Node {
    int kind;
    const char *file;
    int line;
    Node *a, *b, *c, *d;
    Vec list, list2;
    const char *name;
    const char *op;
    TypeRef *tref;
    uint64_t ival;
    double dval;
    char *sval;
    int slen;
    bool flag;          /* N_CTORCALL : super ; N_CAST : implicite ; N_CALL : appel via super */
    /* rempli par sema */
    Type *ty;
    Field *field;
    Method *method;
    Local *local;
    JClass *cls;
    Vec locals;         /* Local* déclarés dans ce bloc / for / switch */
    bool is_const;
    Const cv;
};

/* ---------- parser (parser.c) ---------- */

void parse_file(const char *file, Token *toks, bool is_lib, Vec *classes);

/* ---------- sema (sema.c) ---------- */

extern Vec g_classes;       /* JClass* dans l'ordre : bibliothèque puis programme */
extern Vec g_selectors;     /* char* : nom C de chaque sélecteur */
extern Type *ty_void, *ty_bool, *ty_byte, *ty_short, *ty_char, *ty_int, *ty_long, *ty_float, *ty_double, *ty_null;

JClass *find_class(const char *name);
Type *array_of(Type *t);
bool is_ref(Type *t);
bool is_numeric(Type *t);
const char *type_str(Type *t);
void sema(void);

/* ---------- codegen (codegen.c) ---------- */

char *codegen(JClass *main_cls);

Node *new_node(int kind, const char *file, int line);

#endif

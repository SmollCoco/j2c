/* Analyse syntaxique par descente récursive.
 * Produit les JClass/Field/Method et l'AST des corps de méthodes. */
#include "j2c.h"

typedef struct {
    Token *t;
    int pos;
    const char *file;
    bool is_lib;
    Vec static_imports;
} P;

static Token *peek(P *p) { return &p->t[p->pos]; }
static Token *peekn(P *p, int n) {
    int i = p->pos;
    for (int k = 0; k < n && p->t[i].k != TK_EOF; k++) i++;
    return &p->t[i];
}
static Token *next(P *p) { Token *t = &p->t[p->pos]; if (t->k != TK_EOF) p->pos++; return t; }
static bool is(P *p, const char *s) { Token *t = peek(p); return (t->k == TK_OP || t->k == TK_KW) && t->s == intern(s); }
static bool isn(P *p, int n, const char *s) { Token *t = peekn(p, n); return (t->k == TK_OP || t->k == TK_KW) && t->s == intern(s); }
static bool accept(P *p, const char *s) { if (is(p, s)) { next(p); return true; } return false; }

_Noreturn static void err(P *p, const char *msg) {
    Token *t = peek(p);
    fatal(t->file, t->line, "%s (près de '%s')", msg, t->k == TK_EOF ? "fin de fichier" : t->s);
}

static void expect(P *p, const char *s) {
    if (!accept(p, s)) { char m[64]; snprintf(m, sizeof m, "'%s' attendu", s); err(p, m); }
}

static const char *ident(P *p) {
    if (peek(p)->k != TK_ID) err(p, "identifiant attendu");
    return next(p)->s;
}

static Node *node(P *p, int kind) { Token *t = peek(p); return new_node(kind, t->file, t->line); }

/* ---------- types ---------- */

static bool is_prim_kw(Token *t) {
    static const char *prims[] = { "boolean", "byte", "short", "char", "int", "long", "float", "double", "void", NULL };
    if (t->k != TK_KW) return false;
    for (int i = 0; prims[i]; i++) if (t->s == intern(prims[i])) return true;
    return false;
}

/* consomme un ">" ; si le token est ">>=" etc. ce cas n'arrive pas dans le sous-ensemble */
static bool close_angle(P *p) { return accept(p, ">"); }

static TypeRef *try_type(P *p);

static bool type_args(P *p, Vec *out) {
    if (!accept(p, "<")) return true;
    if (accept(p, ">")) return true; /* diamant <> */
    do {
        if (accept(p, "?")) {
            /* joker : ? extends T -> T, ? seul -> Object */
            if (accept(p, "extends") || accept(p, "super")) {
                TypeRef *t = try_type(p);
                if (!t) return false;
                vpush(out, t);
            } else {
                TypeRef *t = xcalloc(1, sizeof *t);
                t->name = intern("Object");
                vpush(out, t);
            }
            continue;
        }
        TypeRef *t = try_type(p);
        if (!t) return false;
        vpush(out, t);
    } while (accept(p, ","));
    return close_angle(p);
}

/* essaie de lire un type ; renvoie NULL (sans restaurer pos) si impossible */
static TypeRef *try_type(P *p) {
    Token *t = peek(p);
    TypeRef *tr = xcalloc(1, sizeof *tr);
    tr->file = t->file;
    tr->line = t->line;
    if (is_prim_kw(t)) {
        tr->name = next(p)->s;
    } else if (t->k == TK_ID) {
        Buf b = {0};
        bput(&b, next(p)->s);
        if (!type_args(p, &tr->args)) return NULL;
        while (is(p, ".") && peekn(p, 1)->k == TK_ID) {
            next(p);
            bput(&b, ".");
            bput(&b, next(p)->s);
            tr->args.n = 0;
            if (!type_args(p, &tr->args)) return NULL;
        }
        tr->name = intern(bdone(&b));
    } else {
        return NULL;
    }
    while (is(p, "[") && isn(p, 1, "]")) { next(p); next(p); tr->dims++; }
    return tr;
}

static TypeRef *type(P *p) {
    TypeRef *t = try_type(p);
    if (!t) err(p, "type attendu");
    return t;
}

/* "Type ident" commence ici ? (sans rien consommer) */
static bool looks_like_decl(P *p) {
    int save = p->pos;
    bool ok = false;
    TypeRef *t = try_type(p);
    if (t && peek(p)->k == TK_ID) {
        Token *n = peekn(p, 1);
        ok = n->k == TK_OP && (n->s == intern("=") || n->s == intern(";") || n->s == intern(",") ||
                               n->s == intern("[") || n->s == intern(":"));
    }
    p->pos = save;
    return ok;
}

/* ---------- expressions ---------- */

static Node *expr(P *p);
static Node *unary(P *p);
static Node *block(P *p);
static Node *statement(P *p);

static Node *array_init(P *p) {
    Node *n = node(p, N_ARRAYINIT);
    expect(p, "{");
    while (!is(p, "}")) {
        vpush(&n->list, is(p, "{") ? array_init(p) : expr(p));
        if (!accept(p, ",")) break;
    }
    expect(p, "}");
    return n;
}

static void args(P *p, Vec *out) {
    expect(p, "(");
    if (!accept(p, ")")) {
        do vpush(out, expr(p)); while (accept(p, ","));
        expect(p, ")");
    }
}

static Node *creator(P *p) {
    Node *n = node(p, N_NEW);
    expect(p, "new");
    TypeRef *t = xcalloc(1, sizeof *t);
    t->file = peek(p)->file;
    t->line = peek(p)->line;
    if (is_prim_kw(peek(p))) {
        t->name = next(p)->s;
    } else {
        Buf b = {0};
        bput(&b, ident(p));
        type_args(p, &t->args);
        while (accept(p, ".")) { bput(&b, "."); bput(&b, ident(p)); t->args.n = 0; type_args(p, &t->args); }
        t->name = intern(bdone(&b));
    }
    n->tref = t;
    if (is(p, "[")) {
        n->kind = N_NEWARRAY;
        /* dimensions données puis dimensions vides */
        while (is(p, "[") && !isn(p, 1, "]")) { next(p); vpush(&n->list, expr(p)); expect(p, "]"); t->dims++; }
        while (is(p, "[") && isn(p, 1, "]")) { next(p); next(p); t->dims++; }
        if (n->list.n == 0) n->a = array_init(p);
        return n;
    }
    args(p, &n->list);
    if (is(p, "{")) err(p, "classes anonymes non supportées");
    return n;
}

static Node *primary(P *p) {
    Token *t = peek(p);
    Node *n;
    switch (t->k) {
    case TK_INT: n = node(p, N_INT); n->ival = next(p)->iv; return n;
    case TK_LONG: n = node(p, N_LONG); n->ival = next(p)->iv; return n;
    case TK_FLOAT: n = node(p, N_FLOAT); n->dval = next(p)->dv; return n;
    case TK_DOUBLE: n = node(p, N_DOUBLE); n->dval = next(p)->dv; return n;
    case TK_CHAR: n = node(p, N_CHAR); n->ival = next(p)->iv; return n;
    case TK_STR: n = node(p, N_STR); n->sval = t->str; n->slen = t->slen; next(p); return n;
    case TK_ID:
        n = node(p, N_NAME);
        n->name = next(p)->s;
        if (is(p, "(")) { n->kind = N_CALL; args(p, &n->list); }
        return n;
    default: break;
    }
    if (accept(p, "true")) { n = node(p, N_BOOL); n->ival = 1; return n; }
    if (accept(p, "false")) { n = node(p, N_BOOL); return n; }
    if (accept(p, "null")) return node(p, N_NULL);
    if (is(p, "this")) {
        n = node(p, N_THIS);
        next(p);
        if (is(p, "(")) { n->kind = N_CTORCALL; args(p, &n->list); }
        return n;
    }
    if (is(p, "super")) {
        n = node(p, N_SUPER);
        next(p);
        if (is(p, "(")) { n->kind = N_CTORCALL; n->flag = true; args(p, &n->list); }
        return n;
    }
    if (is(p, "new")) return creator(p);
    if (accept(p, "(")) {
        n = expr(p);
        expect(p, ")");
        return n;
    }
    err(p, "expression attendue");
}

static Node *postfix(P *p, Node *n) {
    for (;;) {
        if (is(p, ".")) {
            next(p);
            if (is(p, "new")) err(p, "classes internes non supportées");
            Node *m = node(p, N_FIELD);
            m->a = n;
            m->name = ident(p);
            if (is(p, "(")) { m->kind = N_CALL; args(p, &m->list); }
            n = m;
        } else if (is(p, "[")) {
            Node *m = node(p, N_INDEX);
            next(p);
            m->a = n;
            m->b = expr(p);
            expect(p, "]");
            n = m;
        } else if (is(p, "++") || is(p, "--")) {
            Node *m = node(p, N_POSTINC);
            m->op = next(p)->s;
            m->a = n;
            n = m;
        } else {
            return n;
        }
    }
}

/* "(" Type ")" suivi d'un début d'opérande : c'est un cast */
static bool try_cast(P *p, TypeRef **out) {
    if (!is(p, "(")) return false;
    int save = p->pos;
    next(p);
    bool prim = is_prim_kw(peek(p));
    TypeRef *t = try_type(p);
    if (t && accept(p, ")")) {
        Token *n = peek(p);
        bool ok;
        if (prim) ok = !(n->k == TK_OP && (n->s == intern(")") || n->s == intern(";") || n->s == intern(".")));
        else ok = n->k == TK_ID || n->k == TK_INT || n->k == TK_LONG || n->k == TK_FLOAT ||
                  n->k == TK_DOUBLE || n->k == TK_CHAR || n->k == TK_STR ||
                  (n->k == TK_OP && (n->s == intern("(") || n->s == intern("!") || n->s == intern("~"))) ||
                  (n->k == TK_KW && (n->s == intern("this") || n->s == intern("new") || n->s == intern("super") ||
                                     n->s == intern("true") || n->s == intern("false") || n->s == intern("null")));
        if (ok) { *out = t; return true; }
    }
    p->pos = save;
    return false;
}

static Node *unary(P *p) {
    Token *t = peek(p);
    if (t->k == TK_OP && (t->s == intern("+") || t->s == intern("-") || t->s == intern("!") || t->s == intern("~"))) {
        Node *n = node(p, N_UNARY);
        n->op = next(p)->s;
        /* -2147483648 et -9223372036854775808L */
        if (n->op == intern("-") && (peek(p)->k == TK_INT || peek(p)->k == TK_LONG)) {
            Node *lit = primary(p);
            lit->ival = (uint64_t)(-(int64_t)lit->ival);
            return postfix(p, lit);
        }
        n->a = unary(p);
        return n;
    }
    if (t->k == TK_OP && (t->s == intern("++") || t->s == intern("--"))) {
        Node *n = node(p, N_PREINC);
        n->op = next(p)->s;
        n->a = unary(p);
        return n;
    }
    TypeRef *ct;
    if (try_cast(p, &ct)) {
        Node *n = new_node(N_CAST, t->file, t->line);
        n->tref = ct;
        n->a = unary(p);
        return n;
    }
    return postfix(p, primary(p));
}

/* opérateurs binaires par niveau de priorité croissante */
static const char *levels[][6] = {
    { "||" }, { "&&" }, { "|" }, { "^" }, { "&" }, { "==", "!=" },
    { "<", ">", "<=", ">=", "instanceof" }, { "<<", ">>", ">>>" }, { "+", "-" }, { "*", "/", "%" },
};
#define NLEVELS ((int)(sizeof levels / sizeof levels[0]))

/* reconnaît l'opérateur du niveau à la position courante, en recollant ">" ">" */
static const char *match_op(P *p, int lv, int *ntok) {
    Token *t = peek(p);
    if (t->k != TK_OP && t->k != TK_KW) return NULL;
    const char *s = t->s;
    *ntok = 1;
    if (s == intern(">")) {
        Token *t2 = peekn(p, 1), *t3 = peekn(p, 2);
        if (t2->k == TK_OP && t2->s == intern(">") && t2->adj) {
            if (t3->k == TK_OP && t3->s == intern(">") && t3->adj) { s = intern(">>>"); *ntok = 3; }
            else { s = intern(">>"); *ntok = 2; }
        }
    }
    for (int i = 0; i < 6 && levels[lv][i]; i++)
        if (s == intern(levels[lv][i])) return s;
    return NULL;
}

static Node *binary(P *p, int lv) {
    if (lv == NLEVELS) return unary(p);
    Node *l = binary(p, lv + 1);
    int ntok;
    const char *op;
    while ((op = match_op(p, lv, &ntok))) {
        Node *n = node(p, N_BINARY);
        for (int i = 0; i < ntok; i++) next(p);
        n->op = op;
        n->a = l;
        if (op == intern("instanceof")) {
            n->kind = N_INSTANCEOF;
            n->tref = type(p);
        } else {
            n->b = binary(p, lv + 1);
        }
        l = n;
    }
    return l;
}

static Node *ternary(P *p) {
    Node *c = binary(p, 0);
    if (!is(p, "?")) return c;
    Node *n = node(p, N_COND);
    next(p);
    n->a = c;
    n->b = expr(p);
    expect(p, ":");
    n->c = ternary(p);
    return n;
}

static Node *expr(P *p) {
    Node *l = ternary(p);
    static const char *aops[] = { "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", ">>>=", NULL };
    Token *t = peek(p);
    if (t->k != TK_OP) return l;
    for (int i = 0; aops[i]; i++) {
        if (t->s == intern(aops[i])) {
            Node *n = node(p, N_ASSIGN);
            n->op = next(p)->s;
            n->a = l;
            n->b = expr(p);
            return n;
        }
    }
    return l;
}

/* ---------- instructions ---------- */

static int modifiers(P *p) {
    int m = 0;
    for (;;) {
        if (accept(p, "@")) { ident(p); if (is(p, "(")) err(p, "annotations avec arguments non supportées"); continue; }
        if (accept(p, "public")) m |= M_PUBLIC;
        else if (accept(p, "private")) m |= M_PRIVATE;
        else if (accept(p, "protected")) m |= M_PROTECTED;
        else if (accept(p, "static")) m |= M_STATIC;
        else if (accept(p, "final")) m |= M_FINAL;
        else if (accept(p, "abstract")) m |= M_ABSTRACT;
        else if (accept(p, "native")) m |= M_NATIVE;
        else if (accept(p, "volatile")) m |= M_VOLATILE;
        else if (accept(p, "synchronized")) m |= M_SYNCHRONIZED;
        else if (accept(p, "transient")) m |= M_TRANSIENT;
        else return m;
    }
}

static TypeRef *with_dims(TypeRef *base, int extra) {
    if (!extra) return base;
    TypeRef *t = xcalloc(1, sizeof *t);
    *t = *base;
    t->dims += extra;
    return t;
}

/* Type a = 1, b[] = {..} ; (le type est déjà lu) */
static Node *local_decl(P *p, TypeRef *t, bool need_semi) {
    Node *n = node(p, N_LOCALVAR);
    n->tref = t;
    do {
        Node *d = node(p, N_VARDECL);
        d->name = ident(p);
        int extra = 0;
        while (accept(p, "[")) { expect(p, "]"); extra++; }
        d->tref = with_dims(t, extra);
        if (accept(p, "=")) d->a = is(p, "{") ? array_init(p) : expr(p);
        vpush(&n->list, d);
    } while (accept(p, ","));
    if (need_semi) expect(p, ";");
    return n;
}

static Node *expr_stmt(P *p) {
    Node *n = node(p, N_EXPRSTMT);
    n->a = expr(p);
    return n;
}

static Node *statement(P *p) {
    Token *t = peek(p);
    Node *n;
    if (is(p, "{")) return block(p);
    if (accept(p, ";")) return new_node(N_EMPTY, t->file, t->line);
    if (t->k == TK_ID && isn(p, 1, ":")) {
        n = node(p, N_LABELED);
        n->name = next(p)->s;
        next(p);
        n->a = statement(p);
        return n;
    }
    if (accept(p, "if")) {
        n = new_node(N_IF, t->file, t->line);
        expect(p, "(");
        n->a = expr(p);
        expect(p, ")");
        n->b = statement(p);
        if (accept(p, "else")) n->c = statement(p);
        return n;
    }
    if (accept(p, "while")) {
        n = new_node(N_WHILE, t->file, t->line);
        expect(p, "(");
        n->a = expr(p);
        expect(p, ")");
        n->b = statement(p);
        return n;
    }
    if (accept(p, "do")) {
        n = new_node(N_DO, t->file, t->line);
        n->b = statement(p);
        expect(p, "while");
        expect(p, "(");
        n->a = expr(p);
        expect(p, ")");
        expect(p, ";");
        return n;
    }
    if (accept(p, "for")) {
        n = new_node(N_FOR, t->file, t->line);
        expect(p, "(");
        int save = p->pos;
        modifiers(p);
        if (looks_like_decl(p)) {
            TypeRef *ty = type(p);
            if (isn(p, 1, ":")) {
                n->kind = N_FOREACH;
                n->tref = ty;
                n->name = ident(p);
                expect(p, ":");
                n->a = expr(p);
                expect(p, ")");
                n->b = statement(p);
                return n;
            }
            vpush(&n->list, local_decl(p, ty, false));
        } else {
            p->pos = save;
            if (!is(p, ";")) do vpush(&n->list, expr_stmt(p)); while (accept(p, ","));
        }
        expect(p, ";");
        if (!is(p, ";")) n->a = expr(p);
        expect(p, ";");
        if (!is(p, ")")) do vpush(&n->list2, expr_stmt(p)); while (accept(p, ","));
        expect(p, ")");
        n->b = statement(p);
        return n;
    }
    if (accept(p, "switch")) {
        n = new_node(N_SWITCH, t->file, t->line);
        expect(p, "(");
        n->a = expr(p);
        expect(p, ")");
        expect(p, "{");
        while (!accept(p, "}")) {
            Node *c = node(p, N_CASE);
            if (accept(p, "default")) {
                c->flag = true;
            } else {
                expect(p, "case");
                c->a = ternary(p);
            }
            expect(p, ":");
            while (!is(p, "case") && !is(p, "default") && !is(p, "}")) vpush(&c->list, statement(p));
            vpush(&n->list, c);
        }
        return n;
    }
    if (accept(p, "break")) {
        n = new_node(N_BREAK, t->file, t->line);
        if (peek(p)->k == TK_ID) n->name = next(p)->s;
        expect(p, ";");
        return n;
    }
    if (accept(p, "continue")) {
        n = new_node(N_CONTINUE, t->file, t->line);
        if (peek(p)->k == TK_ID) n->name = next(p)->s;
        expect(p, ";");
        return n;
    }
    if (accept(p, "return")) {
        n = new_node(N_RETURN, t->file, t->line);
        if (!is(p, ";")) n->a = expr(p);
        expect(p, ";");
        return n;
    }
    if (accept(p, "throw")) {
        n = new_node(N_THROW, t->file, t->line);
        n->a = expr(p);
        expect(p, ";");
        return n;
    }
    if (accept(p, "try")) {
        n = new_node(N_TRY, t->file, t->line);
        if (is(p, "(")) err(p, "try-with-resources non supporté");
        n->a = block(p);
        /* les blocs catch sont lus puis ignorés : aucune exception n'est levée à l'exécution */
        while (accept(p, "catch")) {
            expect(p, "(");
            modifiers(p);
            type(p);
            while (accept(p, "|")) type(p);
            ident(p);
            expect(p, ")");
            vpush(&n->list, block(p));
        }
        if (accept(p, "finally")) n->b = block(p);
        return n;
    }
    if (accept(p, "synchronized")) {
        /* ponytail: synchronized(x) { } exécute le bloc sans verrou */
        expect(p, "(");
        expr(p);
        expect(p, ")");
        return block(p);
    }
    if (is(p, "class") || is(p, "interface")) err(p, "classes locales non supportées");

    int save = p->pos;
    int mods = modifiers(p);
    if (looks_like_decl(p)) return local_decl(p, type(p), true);
    if (mods) err(p, "déclaration attendue");
    p->pos = save;

    if (is(p, "this") && isn(p, 1, "(")) { n = primary(p); expect(p, ";"); return n; }
    if (is(p, "super") && isn(p, 1, "(")) { n = primary(p); expect(p, ";"); return n; }

    n = expr_stmt(p);
    expect(p, ";");
    return n;
}

static Node *block(P *p) {
    Node *n = node(p, N_BLOCK);
    expect(p, "{");
    while (!accept(p, "}")) {
        if (peek(p)->k == TK_EOF) err(p, "'}' attendu");
        vpush(&n->list, statement(p));
    }
    return n;
}

/* ---------- déclarations ---------- */

static void class_body(P *p, JClass *c) {
    expect(p, "{");
    while (!accept(p, "}")) {
        if (accept(p, ";")) continue;
        Token *start = peek(p);
        int mods = modifiers(p);
        if (c->is_iface) mods |= M_PUBLIC;

        if (is(p, "{")) {
            /* bloc d'initialisation */
            Field *f = xcalloc(1, sizeof *f);
            f->mods = mods;
            f->init = block(p);
            f->owner = c;
            f->line = start->line;
            vpush(&c->fields, f);
            continue;
        }
        if (is(p, "class") || is(p, "interface") || is(p, "enum")) err(p, "classes imbriquées non supportées");
        if (is(p, "<")) err(p, "méthodes génériques non supportées");

        Method *m = xcalloc(1, sizeof *m);
        m->line = peek(p)->line;
        m->owner = c;
        m->sel = -1;

        if (peek(p)->k == TK_ID && peek(p)->s == c->name && isn(p, 1, "(")) {
            next(p);
            m->is_ctor = true;
            m->name = intern("<init>");
        } else {
            TypeRef *t = type(p);
            const char *name = ident(p);
            if (!is(p, "(")) {
                /* champ(s) */
                if (c->is_iface) mods |= M_STATIC | M_FINAL;
                p->pos--;
                for (;;) {
                    Field *f = xcalloc(1, sizeof *f);
                    f->line = peek(p)->line;
                    f->name = ident(p);
                    int extra = 0;
                    while (accept(p, "[")) { expect(p, "]"); extra++; }
                    f->tref = with_dims(t, extra);
                    f->mods = mods;
                    f->owner = c;
                    if (accept(p, "=")) f->init = is(p, "{") ? array_init(p) : expr(p);
                    vpush(&c->fields, f);
                    if (!accept(p, ",")) break;
                }
                expect(p, ";");
                continue;
            }
            m->name = name;
            m->ret_ref = t;
        }
        m->mods = mods;
        expect(p, "(");
        if (!accept(p, ")")) {
            do {
                modifiers(p);
                Local *l = xcalloc(1, sizeof *l);
                l->tref = type(p);
                if (accept(p, "...")) err(p, "varargs non supportés");
                l->name = ident(p);
                int extra = 0;
                while (accept(p, "[")) { expect(p, "]"); extra++; }
                l->tref = with_dims(l->tref, extra);
                l->is_param = true;
                vpush(&m->params, l);
            } while (accept(p, ","));
            expect(p, ")");
        }
        while (accept(p, "[")) { expect(p, "]"); m->ret_ref = with_dims(m->ret_ref, 1); }
        if (accept(p, "throws")) { do type(p); while (accept(p, ",")); }
        if (is(p, "{")) m->body = block(p);
        else {
            expect(p, ";");
            if (c->is_iface) m->mods |= M_ABSTRACT;
        }
        vpush(&c->methods, m);
    }
}

static void type_decl(P *p, Vec *classes) {
    int mods = modifiers(p);
    JClass *c = xcalloc(1, sizeof *c);
    c->mods = mods;
    c->file = p->file;
    c->line = peek(p)->line;
    c->is_lib = p->is_lib;
    c->static_imports = p->static_imports;
    if (accept(p, "interface")) c->is_iface = true;
    else if (!accept(p, "class")) err(p, "'class' ou 'interface' attendu (enum non supporté)");
    c->name = ident(p);
    if (accept(p, "<")) {
        do {
            vpush(&c->tvars, (void *)ident(p));
            if (accept(p, "extends")) type(p);
        } while (accept(p, ","));
        expect(p, ">");
    }
    if (accept(p, "extends")) {
        if (c->is_iface) { do vpush(&c->iface_refs, type(p)); while (accept(p, ",")); }
        else c->super_ref = type(p);
    }
    if (accept(p, "implements")) { do vpush(&c->iface_refs, type(p)); while (accept(p, ",")); }
    class_body(p, c);
    vpush(classes, c);
}

void parse_file(const char *file, Token *toks, bool is_lib, Vec *classes) {
    P p = { .t = toks, .file = file, .is_lib = is_lib };
    if (accept(&p, "package")) { ident(&p); while (accept(&p, ".")) ident(&p); expect(&p, ";"); }
    while (accept(&p, "import")) {
        bool st = accept(&p, "static");
        Vec parts = {0};
        vpush(&parts, (void *)ident(&p));
        bool star = false;
        while (accept(&p, ".")) {
            if (accept(&p, "*")) { star = true; break; }
            vpush(&parts, (void *)ident(&p));
        }
        expect(&p, ";");
        /* import static a.b.C.* : on retient C. Les autres imports sont inutiles :
         * les classes sont désignées par leur nom simple. */
        if (st && star) vpush(&p.static_imports, parts.v[parts.n - 1]);
        else if (st) fatal(file, peek(&p)->line, "seul 'import static X.*' est supporté");
    }
    while (peek(&p)->k != TK_EOF) {
        if (accept(&p, ";")) continue;
        type_decl(&p, classes);
    }
}

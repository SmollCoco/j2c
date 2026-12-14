#define _GNU_SOURCE
/* Génération de C.
 *
 * Mémoire : comptage de références.
 *  - une expression de type référence est soit "possédée" (+1 : new, appel, concaténation),
 *    soit "empruntée" (variable, champ, case de tableau) ;
 *  - les variables locales, les champs et les cases de tableau possèdent leur valeur ;
 *  - les paramètres sont empruntés (sauf s'ils sont réaffectés : on les retient à l'entrée) ;
 *  - une méthode rend toujours une référence possédée ;
 *  - les valeurs possédées utilisées comme opérandes vont dans des temporaires libérés
 *    à la fin de l'instruction. */
#include "j2c.h"

static Buf body;        /* corps des fonctions */
static int indent;
static int uid;         /* compteur pour les noms uniques */
static Method *cur_m;
static Vec strlits;     /* Node* N_STR, l'indice sert de nom */

/* ---------- utilitaires d'émission ---------- */

static void emit(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void emit(const char *fmt, ...) {
    for (int i = 0; i < indent; i++) bput(&body, "    ");
    va_list ap;
    va_start(ap, fmt);
    char *s;
    if (vasprintf(&s, fmt, ap) < 0) exit(1);
    va_end(ap);
    bput(&body, s);
    bput(&body, "\n");
    free(s);
}

static bool is_objectish(JClass *c) { return c->is_iface || c->name == intern("Object"); }

static const char *cname_class(JClass *c) { return is_objectish(c) ? "jobj" : xsprintf("struct C_%s", c->name); }

static const char *ctype(Type *t) {
    switch (t->k) {
    case T_VOID: return "void";
    case T_BOOL: return "bool";
    case T_BYTE: return "int8_t";
    case T_SHORT: return "int16_t";
    case T_CHAR: return "uint16_t";
    case T_INT: return "int32_t";
    case T_LONG: return "int64_t";
    case T_FLOAT: return "float";
    case T_DOUBLE: return "double";
    case T_NULL: return "void *";
    case T_ARRAY: return "jarray *";
    case T_CLASS: return is_objectish(t->cls) ? "jobj *" : xsprintf("struct C_%s *", t->cls->name);
    }
    return "?";
}

static const char *self_ctype(JClass *c) { return is_objectish(c) ? "jobj *" : xsprintf("struct C_%s *", c->name); }

static char *lit(Const cv, Type *t) {
    switch (t->k) {
    case T_BOOL: return xstrdup(cv.i ? "true" : "false");
    case T_BYTE: return xsprintf("((int8_t)%d)", (int)cv.i);
    case T_SHORT: return xsprintf("((int16_t)%d)", (int)cv.i);
    case T_CHAR: return xsprintf("((uint16_t)%d)", (int)cv.i);
    case T_INT:
        if (cv.i == INT32_MIN) return xstrdup("(-2147483647-1)");
        return cv.i < 0 ? xsprintf("(%d)", (int)cv.i) : xsprintf("%d", (int)cv.i);
    case T_LONG:
        if (cv.i == INT64_MIN) return xstrdup("(-9223372036854775807LL-1)");
        return cv.i < 0 ? xsprintf("(%lldLL)", (long long)cv.i) : xsprintf("%lldLL", (long long)cv.i);
    case T_FLOAT:
    case T_DOUBLE: {
        bool f = t->k == T_FLOAT;
        double d = cv.d;
        if (d != d) return xstrdup(f ? "__builtin_nanf(\"\")" : "__builtin_nan(\"\")");
        if (d == 1.0 / 0.0) return xstrdup(f ? "__builtin_inff()" : "__builtin_inf()");
        if (d == -1.0 / 0.0) return xstrdup(f ? "(-__builtin_inff())" : "(-__builtin_inf())");
        char buf[64];
        snprintf(buf, sizeof buf, f ? "%.9g" : "%.17g", d);
        if (!strpbrk(buf, ".eEn")) strcat(buf, ".0");
        if (f) strcat(buf, "f");
        return d < 0 || (d == 0 && 1 / d < 0) ? xsprintf("(%s)", buf) : xstrdup(buf);
    }
    default: return xstrdup("0");
    }
}

/* ---------- temporaires ---------- */

typedef struct Temps { Vec decl, names; struct Temps *prev; } Temps;
static Temps *temps;

static void temps_push(void) {
    Temps *t = xcalloc(1, sizeof *t);
    t->prev = temps;
    temps = t;
}

static Temps *temps_pop(void) {
    Temps *t = temps;
    temps = t->prev;
    return t;
}

static char *new_temp(const char *ct) {
    if (!temps) fatal(NULL, 0, "interne: temporaire hors instruction");
    char *n = xsprintf("t%d", ++uid);
    vpush(&temps->decl, xsprintf("%s %s = 0;", ct, n));
    vpush(&temps->names, n);
    return n;
}

static char *temps_decls(Temps *t) {
    Buf b = {0};
    for (int i = 0; i < t->decl.n; i++) { bput(&b, t->decl.v[i]); bput(&b, " "); }
    return bdone(&b);
}

static char *temps_rel(Temps *t) {
    Buf b = {0};
    for (int i = 0; i < t->names.n; i++) bprintf(&b, "jv_release(%s); ", (char *)t->names.v[i]);
    return bdone(&b);
}

/* ---------- expressions ---------- */

typedef struct { char *s; bool owned; } E;

static E gen(Node *n);

static char *val(Node *n) {
    E e = gen(n);
    if (is_ref(n->ty) && e.owned) {
        char *t = new_temp(ctype(n->ty));
        return xsprintf("(%s = %s)", t, e.s);
    }
    return e.s;
}

static char *own(Node *n) {
    E e = gen(n);
    if (is_ref(n->ty) && !e.owned && n->ty->k != T_NULL) return xsprintf("((%s)jv_retain(%s))", ctype(n->ty), e.s);
    return e.s;
}

static char *discard(Node *n) {
    E e = gen(n);
    if (is_ref(n->ty) && e.owned) return xsprintf("jv_release(%s)", e.s);
    return xsprintf("(void)(%s)", e.s);
}

static bool is_simple(const char *s) {
    for (const char *p = s; *p; p++)
        if (!(*p == '_' || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) return false;
    return true;
}

static char *num_conv(const char *code, Type *from, Type *to) {
    if (from->k == to->k) return xstrdup(code);
    bool ffrom = from->k == T_FLOAT || from->k == T_DOUBLE;
    if (ffrom && to->k == T_LONG) return xsprintf("jv_f2l(%s)", code);
    if (ffrom && (to->k == T_INT || to->k == T_SHORT || to->k == T_BYTE || to->k == T_CHAR))
        return xsprintf("((%s)jv_f2i(%s))", ctype(to), code);
    return xsprintf("((%s)(%s))", ctype(to), code);
}

static int str_index(Node *n) {
    for (int i = 0; i < strlits.n; i++) {
        Node *s = strlits.v[i];
        if (s->slen == n->slen && memcmp(s->sval, n->sval, n->slen) == 0) return i;
    }
    vpush(&strlits, n);
    return strlits.n - 1;
}

/* code d'un opérateur binaire sur des opérandes de type pt (déjà promus) */
static char *binop(const char *op, Type *pt, const char *a, const char *b) {
    bool is64 = pt->k == T_LONG;
    if (op == intern("<<"))
        return is64 ? xsprintf("((int64_t)((uint64_t)(%s) << ((%s) & 63)))", a, b)
                    : xsprintf("((int32_t)((uint32_t)(%s) << ((%s) & 31)))", a, b);
    if (op == intern(">>")) return xsprintf("((%s)(%s) >> ((%s) & %d))", ctype(pt), a, b, is64 ? 63 : 31);
    if (op == intern(">>>"))
        return is64 ? xsprintf("((int64_t)((uint64_t)(%s) >> ((%s) & 63)))", a, b)
                    : xsprintf("((int32_t)((uint32_t)(%s) >> ((%s) & 31)))", a, b);
    if (op == intern("%") && pt->k == T_FLOAT) return xsprintf("fmodf(%s, %s)", a, b);
    if (op == intern("%") && pt->k == T_DOUBLE) return xsprintf("fmod(%s, %s)", a, b);
    if ((op == intern("/") || op == intern("%")) && (pt->k == T_INT || pt->k == T_LONG))
        return xsprintf("jv_%s%s(%s, %s)", op == intern("/") ? "div" : "rem", is64 ? "64" : "32", a, b);
    return xsprintf("(%s %s %s)", a, op, b);
}

static char *gen_str(Node *n);

/* l'expression peut-elle avoir un effet de bord ? (Java évalue de gauche à droite,
 * C ne fixe pas l'ordre des arguments ni des opérandes) */
static bool side_effects(Node *n) {
    if (!n) return false;
    if (n->is_const) return false;
    switch (n->kind) {
    case N_CALL: case N_NEW: case N_ASSIGN: case N_PREINC: case N_POSTINC: return true;
    default: break;
    }
    if (side_effects(n->a) || side_effects(n->b) || side_effects(n->c)) return true;
    for (int i = 0; i < n->list.n; i++) if (side_effects(n->list.v[i])) return true;
    return false;
}

/* évalue e dans une variable C nommée pour figer l'ordre ; rend le nom */
static char *sequence(Buf *pre, Node *e, const char *code) {
    char *name = xsprintf("_q%d", ++uid);
    bprintf(pre, "%s %s = %s; ", ctype(e->ty), name, code);
    return name;
}

/* arguments d'appel ; si l'ordre compte, *pre reçoit les évaluations préalables */
static char *args_code_seq(Vec *args, bool lead_comma, Buf *pre) {
    int effects = 0;
    for (int i = 0; i < args->n; i++) effects += side_effects(args->v[i]);
    bool seq = pre && effects && args->n > 1;
    Buf b = {0};
    for (int i = 0; i < args->n; i++) {
        if (i || lead_comma) bput(&b, ", ");
        char *v = val(args->v[i]);
        bput(&b, seq ? sequence(pre, args->v[i], v) : v);
    }
    return bdone(&b);
}

static char *args_code(Vec *args, bool lead_comma) { return args_code_seq(args, lead_comma, NULL); }

/* enveloppe code dans ({ pre code; }) si des évaluations préalables existent */
static char *with_pre(Buf *pre, char *code) {
    if (!pre->n) return code;
    return xsprintf("({ %s%s; })", bdone(pre), code);
}

static char *fnptr_type(Method *m) {
    Buf b = {0};
    bprintf(&b, "%s (*)(void *", ctype(m->ret));
    for (int i = 0; i < m->params.n; i++) bprintf(&b, ", %s", ctype(((Local *)m->params.v[i])->ty));
    bput(&b, ")");
    return bdone(&b);
}

/* appel virtuel : recv est du code emprunté ; args déjà formés (avec virgule de tête) */
static char *vcall(Method *m, const char *recv, const char *args) {
    const char *sel = g_selectors.v[m->sel];
    if (is_simple(recv))
        return xsprintf("((%s)(((jobj *)%s)->vt->tab[%s]))(%s%s)", fnptr_type(m), recv, sel, recv, args);
    int id = ++uid;
    return xsprintf("({ jobj *_r%d = (jobj *)(%s); ((%s)(_r%d->vt->tab[%s]))(_r%d%s); })", id, recv, fnptr_type(m), id, sel, id, args);
}

static Method *find_method(JClass *c, const char *name, int nparams) {
    for (JClass *k = c; k; k = k->super)
        for (int i = 0; i < k->methods.n; i++) {
            Method *m = k->methods.v[i];
            if (m->name == intern(name) && m->params.n == nparams && !m->is_ctor) return m;
        }
    fatal(NULL, 0, "interne: méthode %s.%s introuvable", c->name, name);
}

static Field *find_own_field(JClass *c, const char *name) {
    for (int i = 0; i < c->fields.n; i++) {
        Field *f = c->fields.v[i];
        if (f->name == intern(name)) return f;
    }
    fatal(NULL, 0, "interne: champ %s.%s introuvable", c->name, name);
}

static char *field_lv(Node *n) {
    Field *f = n->field;
    if (f->mods & M_STATIC) return xsprintf("S_%s_%s", f->owner->name, f->name);
    const char *recv = n->a ? val(n->a) : "this_";
    return xsprintf("((%s *)(%s))->f_%s_%s", cname_class(f->owner), recv, f->owner->name, f->name);
}

static char *index_lv(Node *n) {
    return xsprintf("JV_AE(%s, %s, %s)", val(n->a), ctype(n->ty), val(n->b));
}

static char *lvalue(Node *n) {
    if (n->kind == N_NAME) return xstrdup(n->local->cname);
    if (n->kind == N_FIELD) return field_lv(n);
    if (n->kind == N_INDEX) return index_lv(n);
    fatal(n->file, n->line, "interne: lvalue");
}

static char *array_new(Type *t, int count) {
    Type *e = t->elem;
    return xsprintf("jv_newarray(%d, sizeof(%s), %d)", count, ctype(e), is_ref(e));
}

static E gen_assign(Node *n) {
    Type *lt = n->a->ty;
    int id = ++uid;
    if (n->op == intern("=")) {
        if (is_ref(lt)) {
            const char *ct = ctype(lt);
            char *rhs = own(n->b);
            char *lv = lvalue(n->a);
            if (n->a->kind == N_NAME)
                return (E){ xsprintf("({ %s _n%d = %s; %s _o%d = %s; %s = _n%d; jv_release(_o%d); _n%d; })", ct, id, rhs, ct, id, lv, lv, id, id, id), false };
            return (E){ xsprintf("({ %s _n%d = %s; __typeof__(%s) *_p%d = &(%s); %s _o%d = *_p%d; *_p%d = _n%d; jv_release(_o%d); _n%d; })",
                                 ct, id, rhs, lv, id, lv, ct, id, id, id, id, id, id), false };
        }
        char *rhs = val(n->b);
        return (E){ xsprintf("(%s = %s)", lvalue(n->a), rhs), false };
    }
    if (n->op == intern("+=") && lt->k == T_CLASS) {
        /* chaîne += x */
        char *lv = lvalue(n->a);
        char *rhs = gen_str(n->b);
        return (E){ xsprintf("({ __typeof__(%s) *_p%d = &(%s); struct C_String *_o%d = *_p%d; struct C_String *_n%d = jv_concat(jv_retain(_o%d), %s); *_p%d = _n%d; jv_release(_o%d); _n%d; })",
                             lv, id, lv, id, id, id, id, rhs, id, id, id, id), false };
    }
    /* opérateur composé numérique : x op= y  <=>  x = (T)(x op y) */
    char op[4] = {0};
    memcpy(op, n->op, strlen(n->op) - 1);
    const char *iop = intern(op);
    Type *rt = n->b->ty;
    Type *pt;
    if (lt->k == T_BOOL) pt = ty_bool;
    else if (iop == intern("<<") || iop == intern(">>") || iop == intern(">>>"))
        pt = (lt->k == T_LONG) ? ty_long : ty_int;
    else {
        int k = lt->k > rt->k ? lt->k : rt->k;
        if (k < T_INT) k = T_INT;
        pt = k == T_INT ? ty_int : k == T_LONG ? ty_long : k == T_FLOAT ? ty_float : ty_double;
    }
    char *rhs = val(n->b);
    char *lv = lvalue(n->a);
    if (n->a->kind == N_NAME) {
        char *opc = binop(iop, pt, num_conv(lv, lt, pt), num_conv(rhs, rt, pt));
        return (E){ xsprintf("(%s = %s)", lv, num_conv(opc, pt, lt)), false };
    }
    char *p = xsprintf("(*_p%d)", id);
    char *opc = binop(iop, pt, num_conv(p, lt, pt), num_conv(rhs, rt, pt));
    return (E){ xsprintf("({ __typeof__(%s) *_p%d = &(%s); *_p%d = %s; })", lv, id, lv, id, num_conv(opc, pt, lt)), false };
}

static char *gen_new(Node *n) {
    JClass *c = n->ty->cls;
    int id = ++uid;
    Buf pre = {0};
    char *args = args_code_seq(&n->list, true, &pre);
    if (pre.n) return with_pre(&pre, xsprintf("({ %s *_o%d = jv_alloc(sizeof(%s), &vt_%s); %s(_o%d%s); _o%d; })",
                                              cname_class(c), id, cname_class(c), c->name, n->method->cname, id, args, id));
    return xsprintf("({ %s *_o%d = jv_alloc(sizeof(%s), &vt_%s); %s(_o%d%s); _o%d; })",
                    cname_class(c), id, cname_class(c), c->name, n->method->cname, id, args, id);
}

static char *gen_arrayinit(Node *n) {
    int id = ++uid;
    Buf b = {0};
    bprintf(&b, "({ jarray *_a%d = %s; ", id, array_new(n->ty, n->list.n));
    for (int i = 0; i < n->list.n; i++)
        bprintf(&b, "JV_AE(_a%d, %s, %d) = %s; ", id, ctype(n->ty->elem), i, own(n->list.v[i]));
    bprintf(&b, "_a%d; })", id);
    return bdone(&b);
}

static E gen_call(Node *n) {
    Method *m = n->method;
    char *code;
    Buf pre = {0};
    if (m->mods & M_STATIC) {
        if (n->a) gen(n->a); /* ponytail: receveur d'un appel statique ignoré (pas d'effet de bord attendu) */
        code = with_pre(&pre, xsprintf("%s(%s)", m->cname, args_code_seq(&n->list, false, &pre)));
    } else {
        const char *recv = n->a && !n->flag ? val(n->a) : "this_";
        if (n->list.n && side_effects(n->a) && !is_simple(recv)) recv = sequence(&pre, n->a, recv);
        char *args = args_code_seq(&n->list, true, &pre);
        if (m->sel >= 0 && !n->flag) code = vcall(m, recv, args);
        else code = xsprintf("%s((%s)(%s)%s)", m->cname, self_ctype(m->owner), recv, args);
        code = with_pre(&pre, code);
    }
    if (is_ref(m->ret) && strcmp(ctype(m->ret), ctype(n->ty)) != 0) code = xsprintf("((%s)%s)", ctype(n->ty), code);
    return (E){ code, is_ref(m->ret) };
}

static E gen_binop_code(Node *n, const char *op, const char *a, const char *b) {
    if ((op == intern("==") || op == intern("!=")) && is_ref(n->a->ty))
        return (E){ xsprintf("((void *)(%s) %s (void *)(%s))", a, op, b), false };
    if (op == intern("&&") || op == intern("||") || n->ty->k == T_BOOL)
        return (E){ xsprintf("(%s %s %s)", a, op, b), false };
    return (E){ binop(op, n->ty, a, b), false };
}

static E gen(Node *n) {
    if (n->is_const && n->ty->k >= T_BOOL && n->ty->k <= T_DOUBLE) return (E){ lit(n->cv, n->ty), false };
    switch (n->kind) {
    case N_STR: return (E){ xsprintf("jstr_%d", str_index(n)), false };
    case N_NULL: return (E){ xstrdup("((void *)0)"), false };
    case N_THIS: return (E){ xstrdup("this_"), false };
    case N_NAME: return (E){ xstrdup(n->local->cname), false };
    case N_FIELD: return (E){ field_lv(n), false };
    case N_LENGTH: return (E){ xsprintf("((jarray *)(%s))->len", val(n->a)), false };
    case N_INDEX: return (E){ index_lv(n), false };
    case N_CALL: return gen_call(n);
    case N_NEW: return (E){ gen_new(n), true };
    case N_ARRAYINIT: return (E){ gen_arrayinit(n), true };
    case N_NEWARRAY: {
        if (n->a) return (E){ gen_arrayinit(n->a), true };
        if (n->list.n == 1) return (E){ xsprintf("jv_newarray(%s, sizeof(%s), %d)", val(n->list.v[0]), ctype(n->ty->elem), is_ref(n->ty->elem)), true };
        Type *leaf = n->ty;
        for (int i = 0; i < n->list.n; i++) leaf = leaf->elem;
        return (E){ xsprintf("jv_newmulti(%d, (int32_t[]){%s}, sizeof(%s), %d)", n->list.n, args_code(&n->list, false), ctype(leaf), is_ref(leaf)), true };
    }
    case N_UNARY: return (E){ xsprintf("(%s(%s))", n->op, val(n->a)), false };
    case N_PREINC: return (E){ xsprintf("(%s%s)", n->op, lvalue(n->a)), false };
    case N_POSTINC: return (E){ xsprintf("(%s%s)", lvalue(n->a), n->op), false };
    case N_BINARY: {
        const char *op = n->op;
        if (n->ty->k == T_CLASS) return (E){ gen_str(n), true };
        char *a = val(n->a), *b = val(n->b);
        Buf pre = {0};
        if (op != intern("&&") && op != intern("||") && side_effects(n->a) && side_effects(n->b)) {
            a = sequence(&pre, n->a, a);
            E r = gen_binop_code(n, op, a, b);
            return (E){ with_pre(&pre, r.s), false };
        }
        return gen_binop_code(n, op, a, b);
    }
    case N_ASSIGN: return gen_assign(n);
    case N_COND:
        if (is_ref(n->ty)) return (E){ xsprintf("(%s ? %s : %s)", val(n->a), own(n->b), own(n->c)), true };
        return (E){ xsprintf("(%s ? %s : %s)", val(n->a), val(n->b), val(n->c)), false };
    case N_CAST: {
        if (is_ref(n->ty)) {
            E e = gen(n->a);
            if (n->a->ty->k == T_NULL) return (E){ xsprintf("((%s)0)", ctype(n->ty)), false };
            if (strcmp(ctype(n->ty), ctype(n->a->ty)) == 0) return e;
            return (E){ xsprintf("((%s)%s)", ctype(n->ty), e.s), e.owned };
        }
        if (n->ty->k == T_BOOL) return gen(n->a);
        return (E){ num_conv(val(n->a), n->a->ty, n->ty), false };
    }
    case N_BOX: {
        JClass *b = n->ty->cls;
        Method *m = NULL;
        for (int i = 0; i < b->methods.n; i++) {
            Method *x = b->methods.v[i];
            if (x->name == intern("valueOf") && (x->mods & M_STATIC) && x->params.n == 1 && ((Local *)x->params.v[0])->ty->k == n->a->ty->k) m = x;
        }
        if (!m) fatal(n->file, n->line, "boxing: %s.valueOf(%s) absent de la bibliothèque", b->name, type_str(n->a->ty));
        return (E){ xsprintf("%s(%s)", m->cname, val(n->a)), true };
    }
    case N_UNBOX: {
        JClass *b = n->a->ty->cls;
        find_own_field(b, "value");
        return (E){ xsprintf("(((%s *)(%s))->f_%s_value)", cname_class(b), val(n->a), b->name), false };
    }
    case N_INSTANCEOF:
        return (E){ xsprintf("jv_instanceof((jobj *)(%s), &ci_%s)", val(n->a), n->cls->name), false };
    default:
        fatal(n->file, n->line, "interne: génération d'expression (%d)", n->kind);
    }
}

/* convertit n'importe quelle expression en chaîne possédée */
static char *gen_str(Node *n) {
    if (n->kind == N_BINARY && n->ty->k == T_CLASS && n->op == intern("+")) {
        char *l = gen_str(n->a), *r = gen_str(n->b);
        if (side_effects(n->a) && side_effects(n->b)) {
            int id = ++uid;
            return xsprintf("({ struct C_String *_s%d = %s; jv_concat(_s%d, %s); })", id, l, id, r);
        }
        return xsprintf("jv_concat(%s, %s)", l, r);
    }
    Type *t = n->ty;
    switch (t->k) {
    case T_BOOL: return xsprintf("jv_str_bool(%s)", val(n));
    case T_CHAR: return xsprintf("jv_str_char(%s)", val(n));
    case T_BYTE: case T_SHORT: case T_INT: return xsprintf("jv_str_int(%s)", val(n));
    case T_LONG: return xsprintf("jv_str_long(%s)", val(n));
    case T_FLOAT: return xsprintf("jv_str_float(%s)", val(n));
    case T_DOUBLE: return xsprintf("jv_str_double(%s)", val(n));
    case T_NULL: return xstrdup("jv_str_obj(0)");
    default:
        if (t->k == T_CLASS && t->cls->name == intern("String")) return own(n);
        return xsprintf("jv_str_obj((jobj *)(%s))", val(n));
    }
}

/* ---------- instructions ---------- */

enum { F_BLOCK, F_LOOP, F_SWITCH, F_LABEL };
typedef struct { int kind; Vec *locals; const char *label; int id; } Frame;
static Frame frames[256];
static int nframes;
static const char *pending_label;

static void push_frame(int kind, Vec *locals, int id) {
    if (nframes == 256) fatal(NULL, 0, "imbrication trop profonde");
    frames[nframes++] = (Frame){ kind, locals, pending_label, id };
    pending_label = NULL;
}

static void emit_decls(Vec *locals) {
    for (int i = 0; i < locals->n; i++) {
        Local *l = locals->v[i];
        emit("%s %s = 0;", ctype(l->ty), l->cname);
    }
}

static void emit_release(Vec *locals) {
    if (!locals) return;
    for (int i = 0; i < locals->n; i++) {
        Local *l = locals->v[i];
        if (is_ref(l->ty)) emit("jv_release(%s);", l->cname);
    }
}

/* libère les locaux des cadres au-dessus de l'indice 'to' */
static void unwind(int to) {
    for (int i = nframes - 1; i > to; i--) emit_release(frames[i].locals);
}

static void release_owned_params(void) {
    for (int i = 0; i < cur_m->params.n; i++) {
        Local *l = cur_m->params.v[i];
        if (l->assigned && is_ref(l->ty)) emit("jv_release(%s);", l->cname);
    }
}

/* émet "code;" en déclarant et libérant les temporaires créés pendant sa génération */
static void emit_with_temps(Temps *t, const char *code) {
    if (!t->decl.n) emit("%s;", code);
    else emit("{ %s%s; %s}", temps_decls(t), code, temps_rel(t));
}

static char *cond_code(Node *n) {
    temps_push();
    char *c = val(n);
    Temps *t = temps_pop();
    if (!t->decl.n) return c;
    int id = ++uid;
    return xsprintf("({ %sbool _c%d = %s; %s_c%d; })", temps_decls(t), id, c, temps_rel(t), id);
}

static char *expr_stmt_code(Node *n) {
    temps_push();
    char *c = discard(n);
    Temps *t = temps_pop();
    if (!t->decl.n) return c;
    return xsprintf("({ %s%s; %s})", temps_decls(t), c, temps_rel(t));
}

static void gen_stmt(Node *n);

static void gen_block(Node *n, int skip) {
    emit("{");
    indent++;
    push_frame(F_BLOCK, &n->locals, 0);
    emit_decls(&n->locals);
    for (int i = skip; i < n->list.n; i++) gen_stmt(n->list.v[i]);
    emit_release(&n->locals);
    nframes--;
    indent--;
    emit("}");
}

static void gen_sub(Node *n) {
    if (n->kind == N_BLOCK) gen_block(n, 0);
    else {
        emit("{");
        indent++;
        gen_stmt(n);
        indent--;
        emit("}");
    }
}

static int find_frame(const char *label, bool loop_only, Node *n) {
    for (int i = nframes - 1; i >= 0; i--) {
        Frame *f = &frames[i];
        if (label) { if (f->label == label) return i; }
        else if (f->kind == F_LOOP || (!loop_only && f->kind == F_SWITCH)) return i;
    }
    fatal(n->file, n->line, label ? "étiquette inconnue: %s" : "break/continue hors boucle", label);
}

static void assign_ref_local(Local *l, const char *owned_code) {
    int id = ++uid;
    emit("{ %s _n%d = %s; jv_release(%s); %s = _n%d; }", ctype(l->ty), id, owned_code, l->cname, l->cname, id);
}

static void gen_stmt(Node *n) {
    switch (n->kind) {
    case N_BLOCK:
        gen_block(n, 0);
        break;
    case N_EMPTY:
        break;
    case N_LOCALVAR:
        for (int i = 0; i < n->list.n; i++) {
            Node *d = n->list.v[i];
            if (!d->a) continue;
            temps_push();
            char *v = own(d->a);
            emit_with_temps(temps_pop(), xsprintf("%s = %s", d->local->cname, v));
        }
        break;
    case N_EXPRSTMT: {
        temps_push();
        char *c = discard(n->a);
        emit_with_temps(temps_pop(), c);
        break;
    }
    case N_IF:
        emit("if (%s)", cond_code(n->a));
        gen_sub(n->b);
        if (n->c) {
            emit("else");
            gen_sub(n->c);
        }
        break;
    case N_WHILE: {
        int id = ++uid;
        push_frame(F_LOOP, NULL, id);
        emit("while (%s) {", cond_code(n->a));
        indent++;
        gen_sub(n->b);
        emit("Lc_%d:;", id);
        indent--;
        emit("}");
        emit("Lb_%d:;", id);
        nframes--;
        break;
    }
    case N_DO: {
        int id = ++uid;
        push_frame(F_LOOP, NULL, id);
        emit("do {");
        indent++;
        gen_sub(n->b);
        emit("Lc_%d:;", id);
        indent--;
        emit("} while (%s);", cond_code(n->a));
        emit("Lb_%d:;", id);
        nframes--;
        break;
    }
    case N_FOR: {
        int id = ++uid;
        emit("{");
        indent++;
        push_frame(F_LOOP, &n->locals, id);
        emit_decls(&n->locals);
        for (int i = 0; i < n->list.n; i++) gen_stmt(n->list.v[i]);
        Buf up = {0};
        for (int i = 0; i < n->list2.n; i++) {
            if (i) bput(&up, ", ");
            bput(&up, expr_stmt_code(((Node *)n->list2.v[i])->a));
        }
        emit("for (; %s; %s) {", n->a ? cond_code(n->a) : "1", up.s ? up.s : "");
        indent++;
        gen_sub(n->b);
        emit("Lc_%d:;", id);
        indent--;
        emit("}");
        emit("Lb_%d:;", id);
        emit_release(&n->locals);
        nframes--;
        indent--;
        emit("}");
        break;
    }
    case N_FOREACH: {
        int id = ++uid;
        Local *var = n->locals.v[0];
        Local *h = n->locals.v[1];
        emit("{");
        indent++;
        push_frame(F_LOOP, &n->locals, id);
        emit_decls(&n->locals);
        temps_push();
        char *coll = n->a->ty->k == T_ARRAY ? own(n->a) : NULL;
        if (!coll) {
            char *recv = val(n->a);
            coll = vcall(n->method, recv, "");
        }
        emit_with_temps(temps_pop(), xsprintf("%s = %s", h->cname, coll));
        if (n->a->ty->k == T_ARRAY) {
            Local *idx = n->locals.v[2];
            Type *et = n->a->ty->elem;
            emit("for (; %s < %s->len; %s++) {", idx->cname, h->cname, idx->cname);
            indent++;
            char *elem = xsprintf("JV_AE(%s, %s, %s)", h->cname, ctype(et), idx->cname);
            if (is_ref(var->ty)) assign_ref_local(var, xsprintf("(%s)jv_retain(%s)", ctype(var->ty), elem));
            else emit("%s = %s;", var->cname, num_conv(elem, et, var->ty));
        } else {
            JClass *itc = find_class("Iterator");
            Method *has = find_method(itc, "hasNext", 0), *nx = find_method(itc, "next", 0);
            emit("while (%s) {", vcall(has, h->cname, ""));
            indent++;
            assign_ref_local(var, xsprintf("(%s)%s", ctype(var->ty), vcall(nx, h->cname, "")));
        }
        gen_sub(n->b);
        emit("Lc_%d:;", id);
        indent--;
        emit("}");
        emit("Lb_%d:;", id);
        emit_release(&n->locals);
        nframes--;
        indent--;
        emit("}");
        break;
    }
    case N_SWITCH: {
        int id = ++uid;
        emit("{");
        indent++;
        push_frame(F_SWITCH, &n->locals, id);
        emit_decls(&n->locals);
        temps_push();
        char *sel = val(n->a);
        Temps *t = temps_pop();
        if (t->decl.n) sel = xsprintf("({ %sint32_t _s%d = %s; %s_s%d; })", temps_decls(t), id, sel, temps_rel(t), id);
        emit("switch (%s) {", sel);
        for (int i = 0; i < n->list.n; i++) {
            Node *cs = n->list.v[i];
            if (cs->flag) emit("default:;");
            else emit("case %s:;", lit(cs->cv, ty_int));
            indent++;
            for (int j = 0; j < cs->list.n; j++) gen_stmt(cs->list.v[j]);
            indent--;
        }
        emit("}");
        emit("Lb_%d:;", id);
        emit_release(&n->locals);
        nframes--;
        indent--;
        emit("}");
        break;
    }
    case N_LABELED: {
        int k = n->a->kind;
        if (k == N_WHILE || k == N_DO || k == N_FOR || k == N_FOREACH) {
            pending_label = n->name;
            gen_stmt(n->a);
        } else {
            int id = ++uid;
            pending_label = n->name;
            push_frame(F_LABEL, NULL, id);
            gen_sub(n->a);
            emit("Lb_%d:;", id);
            nframes--;
        }
        break;
    }
    case N_BREAK: {
        int f = find_frame(n->name, false, n);
        unwind(f);
        emit("goto Lb_%d;", frames[f].id);
        break;
    }
    case N_CONTINUE: {
        int f = find_frame(n->name, true, n);
        if (frames[f].kind != F_LOOP) fatal(n->file, n->line, "continue vers une étiquette qui n'est pas une boucle");
        unwind(f);
        emit("goto Lc_%d;", frames[f].id);
        break;
    }
    case N_RETURN:
        emit("{");
        indent++;
        if (n->a) {
            temps_push();
            char *v = own(n->a);
            Temps *t = temps_pop();
            emit("%s%s _ret = %s;", temps_decls(t), ctype(cur_m->ret), v);
            if (t->names.n) emit("%s", temps_rel(t));
            unwind(-1);
            release_owned_params();
            emit("return _ret;");
        } else {
            unwind(-1);
            release_owned_params();
            emit("return;");
        }
        indent--;
        emit("}");
        break;
    case N_TRY:
        gen_sub(n->a);
        if (n->b) gen_sub(n->b);
        break;
    case N_THROW: {
        temps_push();
        char *v = val(n->a);
        emit_with_temps(temps_pop(), xsprintf("jv_throw((jobj *)(%s))", v));
        break;
    }
    default:
        fatal(n->file, n->line, "interne: génération d'instruction (%d)", n->kind);
    }
}

/* ---------- méthodes et classes ---------- */

static char *proto(Method *m) {
    Buf b = {0};
    bprintf(&b, "%s %s(", ctype(m->ret), m->cname);
    bool first = true;
    if (!(m->mods & M_STATIC)) { bprintf(&b, "%s this_", self_ctype(m->owner)); first = false; }
    for (int i = 0; i < m->params.n; i++) {
        Local *l = m->params.v[i];
        bprintf(&b, "%s%s %s", first ? "" : ", ", ctype(l->ty), l->cname);
        first = false;
    }
    if (first) bput(&b, "void");
    bput(&b, ")");
    return bdone(&b);
}

static void gen_field_inits(JClass *c, bool statics) {
    for (int i = 0; i < c->fields.n; i++) {
        Field *f = c->fields.v[i];
        if (((f->mods & M_STATIC) != 0) != statics || !f->init) continue;
        if (!f->name) { gen_block(f->init, 0); continue; }
        if (statics && f->is_const) continue; /* initialisé statiquement */
        temps_push();
        char *v = own(f->init);
        char *lv = statics ? xsprintf("S_%s_%s", c->name, f->name) : xsprintf("this_->f_%s_%s", c->name, f->name);
        emit_with_temps(temps_pop(), xsprintf("%s = %s", lv, v));
    }
}

static void gen_method(Method *m) {
    if (!m->body) return;
    cur_m = m;
    nframes = 0;
    emit("%s {", proto(m));
    indent++;
    for (int i = 0; i < m->params.n; i++) {
        Local *l = m->params.v[i];
        if (l->assigned && is_ref(l->ty)) emit("jv_retain(%s);", l->cname);
    }
    int skip = 0;
    if (m->is_ctor) {
        JClass *c = m->owner;
        Node *first = m->body->list.n ? m->body->list.v[0] : NULL;
        bool delegated = false;
        if (first && first->kind == N_CTORCALL) {
            skip = 1;
            Method *t = first->method;
            temps_push();
            char *args = args_code(&first->list, true);
            emit_with_temps(temps_pop(), xsprintf("%s((%s)this_%s)", t->cname, self_ctype(t->owner), args));
            delegated = !first->flag;
        } else if (c->super) {
            Method *t = NULL;
            for (int i = 0; i < c->super->methods.n; i++) {
                Method *x = c->super->methods.v[i];
                if (x->is_ctor && x->params.n == 0) t = x;
            }
            if (!t) fatal(c->file, m->line, "%s : pas de constructeur sans argument dans %s", c->name, c->super->name);
            emit("%s((%s)this_);", t->cname, self_ctype(c->super));
        }
        if (!delegated) gen_field_inits(c, false);
    }
    gen_block(m->body, skip);
    release_owned_params();
    if (m->ret->k != T_VOID) emit("__builtin_unreachable();");
    indent--;
    emit("}");
    emit("");
}

static void emit_struct_fields(Buf *b, JClass *c) {
    if (c->super) emit_struct_fields(b, c->super);
    for (int i = 0; i < c->fields.n; i++) {
        Field *f = c->fields.v[i];
        if (!f->name || (f->mods & M_STATIC)) continue;
        bprintf(b, "    %s%s f_%s_%s;\n", ctype(f->ty), (f->mods & M_VOLATILE) ? " volatile" : "", c->name, f->name);
    }
}

static void topo(JClass *c, Vec *out, Vec *seen) {
    for (int i = 0; i < seen->n; i++) if (seen->v[i] == c) return;
    vpush(seen, c);
    if (c->super) topo(c->super, out, seen);
    vpush(out, c);
}

static bool is_builtin_struct(JClass *c) { return c->name == intern("Object") || c->name == intern("String"); }

static void c_string(Buf *b, const char *s, int n) {
    bput(b, "\"");
    for (int i = 0; i < n; i++) {
        unsigned char ch = s[i];
        if (ch == '"' || ch == '\\') bprintf(b, "\\%c", ch);
        else if (ch >= 32 && ch < 127 && ch != '?') bputn(b, (char *)&ch, 1);
        else bprintf(b, "\\%03o", ch);
    }
    bput(b, "\"");
}

char *codegen(JClass *main_cls) {
    Method *main_m = NULL;
    for (int i = 0; i < main_cls->methods.n; i++) {
        Method *m = main_cls->methods.v[i];
        if (m->name == intern("main") && (m->mods & M_STATIC) && m->params.n == 1) main_m = m;
    }
    if (!main_m) fatal(main_cls->file, main_cls->line, "pas de 'static void main(String[])' dans %s", main_cls->name);

    Vec order = {0}, seen = {0};
    for (int i = 0; i < g_classes.n; i++) topo(g_classes.v[i], &order, &seen);

    /* corps des fonctions d'abord : on connaît ensuite les littéraux de chaîne */
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        for (int j = 0; j < c->methods.n; j++) gen_method(c->methods.v[j]);
    }
    cur_m = main_m;
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        emit("static void CI_%s(void) {", c->name);
        indent++;
        gen_field_inits(c, true);
        indent--;
        emit("}");
    }
    char *bodies = bdone(&body);

    Buf o = {0};
    bput(&o, "/* Généré par j2c. Ne pas modifier. */\n#include \"jrt.h\"\n\n");
    for (int i = 0; i < g_selectors.n; i++) bprintf(&o, "#define %s %d\n", (char *)g_selectors.v[i], i);
    bprintf(&o, "#define NSEL %d\n\n", g_selectors.n ? g_selectors.n : 1);
    bput(&o, "struct jvt { const jclass *cls; void (*dtor)(jobj *); void *tab[NSEL]; };\n\n");

    for (int i = 0; i < order.n; i++) {
        JClass *c = order.v[i];
        if (!c->is_iface && !is_builtin_struct(c)) bprintf(&o, "struct C_%s;\n", c->name);
    }
    for (int i = 0; i < order.n; i++) {
        JClass *c = order.v[i];
        if (c->is_iface || is_builtin_struct(c)) continue;
        bprintf(&o, "struct C_%s {\n    jobj h;\n", c->name);
        emit_struct_fields(&o, c);
        bput(&o, "};\n");
    }
    bput(&o, "\nextern const jclass ci_array;\nextern const struct jvt vt_array;\n");
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        bprintf(&o, "extern const jclass ci_%s;\n", c->name);
        if (!c->is_iface) bprintf(&o, "extern const struct jvt vt_%s;\nstatic void D_%s(jobj *o);\n", c->name, c->name);
    }
    bput(&o, "\n");
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        for (int j = 0; j < c->fields.n; j++) {
            Field *f = c->fields.v[j];
            if (!f->name || !(f->mods & M_STATIC)) continue;
            if (f->is_const) bprintf(&o, "static %s S_%s_%s = %s;\n", ctype(f->ty), c->name, f->name, lit(f->cv, f->ty));
            else bprintf(&o, "static %s%s S_%s_%s;\n", ctype(f->ty), (f->mods & M_VOLATILE) ? " volatile" : "", c->name, f->name);
        }
        for (int j = 0; j < c->methods.n; j++) {
            Method *m = c->methods.v[j];
            if (m->body || (m->mods & M_NATIVE)) bprintf(&o, "%s%s;\n", (m->mods & M_NATIVE) ? "" : "static ", proto(m));
        }
    }
    for (int i = 0; i < strlits.n; i++) bprintf(&o, "static struct C_String *jstr_%d;\n", i);
    bput(&o, "\n#include \"natives.c\"\n\n");
    bput(&o, bodies);

    /* destructeurs, descripteurs de classe, tables virtuelles */
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        if (c->is_iface) continue;
        bprintf(&o, "static void D_%s(jobj *o) {\n", c->name);
        for (int j = 0; j < c->fields.n; j++) {
            Field *f = c->fields.v[j];
            if (f->name && !(f->mods & M_STATIC) && is_ref(f->ty))
                bprintf(&o, "    jv_release(((%s *)o)->f_%s_%s);\n", cname_class(c), c->name, f->name);
        }
        if (c->super) bprintf(&o, "    D_%s(o);\n", c->super->name);
        else bput(&o, "    (void)o;\n");
        bput(&o, "}\n");
    }
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        bprintf(&o, "static const jclass *const ci_%s_if[] = { ", c->name);
        for (int j = 0; j < c->ifaces.n; j++) bprintf(&o, "&ci_%s, ", ((JClass *)c->ifaces.v[j])->name);
        bput(&o, "0 };\n");
        bprintf(&o, "const jclass ci_%s = { \"%s\", %s, ci_%s_if };\n", c->name, c->name,
                c->super ? xsprintf("&ci_%s", c->super->name) : "0", c->name);
    }
    bput(&o, "const jclass ci_array = { \"Array\", &ci_Object, ci_Object_if };\n");
    JClass *obj = find_class("Object");
    for (int i = 0; i <= g_classes.n; i++) {
        JClass *c = i < g_classes.n ? g_classes.v[i] : obj;
        if (c->is_iface) continue;
        if (i < g_classes.n) bprintf(&o, "const struct jvt vt_%s = { &ci_%s, D_%s, {", c->name, c->name, c->name);
        else bput(&o, "const struct jvt vt_array = { &ci_array, D_array, {");
        for (int s = 0; s < g_selectors.n; s++)
            if (c->vtab[s]) bprintf(&o, " [%s] = (void *)%s,", (char *)g_selectors.v[s], c->vtab[s]->cname);
        bput(&o, " } };\n");
    }

    bput(&o, "\nint main(int argc, char **argv) {\n    jv_init(argc, argv);\n");
    for (int i = 0; i < strlits.n; i++) {
        Node *s = strlits.v[i];
        bprintf(&o, "    jstr_%d = jv_str_lit(", i);
        c_string(&o, s->sval, s->slen);
        bprintf(&o, ", %d);\n", s->slen);
    }
    for (int i = 0; i < g_classes.n; i++) bprintf(&o, "    CI_%s();\n", ((JClass *)g_classes.v[i])->name);
    bprintf(&o, "    jarray *args = jv_args(argc, argv);\n    %s(args);\n    jv_release(args);\n    jv_main_exit();\n}\n", main_m->cname);
    return bdone(&o);
}

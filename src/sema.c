/* Analyse sémantique : résolution des noms et des types, surcharge,
 * conversions implicites, constantes, sélecteurs virtuels. */
#include "j2c.h"
#include <math.h>

Vec g_classes;
Vec g_selectors;
static Vec sel_keys; /* clé "nom(desc)" de chaque sélecteur */

static Type tv_void = { T_VOID }, tv_bool = { T_BOOL }, tv_byte = { T_BYTE }, tv_short = { T_SHORT },
            tv_char = { T_CHAR }, tv_int = { T_INT }, tv_long = { T_LONG }, tv_float = { T_FLOAT },
            tv_double = { T_DOUBLE }, tv_null = { T_NULL };
Type *ty_void = &tv_void, *ty_bool = &tv_bool, *ty_byte = &tv_byte, *ty_short = &tv_short, *ty_char = &tv_char,
     *ty_int = &tv_int, *ty_long = &tv_long, *ty_float = &tv_float, *ty_double = &tv_double, *ty_null = &tv_null;

static JClass *cls_object, *cls_string;

/* ---------- types ---------- */

JClass *find_class(const char *name) {
    const char *dot = strrchr(name, '.');
    name = intern(dot ? dot + 1 : name);
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        if (c->name == name) return c;
    }
    return NULL;
}

static Type *class_type(JClass *c) {
    if (!c->type) {
        c->type = xcalloc(1, sizeof(Type));
        c->type->k = T_CLASS;
        c->type->cls = c;
    }
    return c->type;
}

Type *array_of(Type *t) {
    if (!t->arr) {
        t->arr = xcalloc(1, sizeof(Type));
        t->arr->k = T_ARRAY;
        t->arr->elem = t;
    }
    return t->arr;
}

bool is_ref(Type *t) { return t->k == T_CLASS || t->k == T_ARRAY || t->k == T_NULL; }
bool is_numeric(Type *t) { return t->k >= T_BYTE && t->k <= T_DOUBLE; }
static bool is_integral(Type *t) { return t->k >= T_BYTE && t->k <= T_LONG; }
static bool is_string(Type *t) { return t->k == T_CLASS && t->cls == cls_string; }

static bool same_type(Type *a, Type *b) {
    if (a == b) return true;
    if (a->k != b->k) return false;
    if (a->k == T_CLASS) return a->cls == b->cls;
    if (a->k == T_ARRAY) return same_type(a->elem, b->elem);
    return true;
}

const char *type_str(Type *t) {
    switch (t->k) {
    case T_VOID: return "void";
    case T_BOOL: return "boolean";
    case T_BYTE: return "byte";
    case T_SHORT: return "short";
    case T_CHAR: return "char";
    case T_INT: return "int";
    case T_LONG: return "long";
    case T_FLOAT: return "float";
    case T_DOUBLE: return "double";
    case T_NULL: return "null";
    case T_CLASS: return t->cls->name;
    case T_ARRAY: return xsprintf("%s[]", type_str(t->elem));
    }
    return "?";
}

static Type *prim_by_name(const char *n) {
    static const char *names[] = { "void", "boolean", "byte", "short", "char", "int", "long", "float", "double" };
    Type *types[] = { ty_void, ty_bool, ty_byte, ty_short, ty_char, ty_int, ty_long, ty_float, ty_double };
    for (int i = 0; i < 9; i++) if (strcmp(n, names[i]) == 0) return types[i];
    return NULL;
}

static Type *resolve_tref(TypeRef *tr, JClass *ctx) {
    Type *t = prim_by_name(tr->name);
    if (!t) {
        bool tvar = false;
        if (ctx && !strchr(tr->name, '.'))
            for (int i = 0; i < ctx->tvars.n; i++)
                if (ctx->tvars.v[i] == tr->name) tvar = true;
        if (tvar) {
            t = class_type(cls_object); /* effacement des génériques */
        } else {
            JClass *c = find_class(tr->name);
            if (!c) fatal(tr->file, tr->line, "classe inconnue: %s", tr->name);
            t = class_type(c);
            if (tr->args.n) {
                Type *p = xcalloc(1, sizeof *p);
                *p = *t;
                p->arr = NULL;
                p->args = (Vec){0};
                for (int i = 0; i < tr->args.n; i++) vpush(&p->args, resolve_tref(tr->args.v[i], ctx));
                t = p;
            }
        }
    }
    for (int i = 0; i < tr->dims; i++) t = array_of(t);
    return t;
}

static bool is_subclass(JClass *a, JClass *b) {
    if (!a) return false;
    if (a == b || b == cls_object) return true;
    if (is_subclass(a->super, b)) return true;
    for (int i = 0; i < a->ifaces.n; i++)
        if (is_subclass(a->ifaces.v[i], b)) return true;
    return false;
}

static bool prim_widen(int from, int to) {
    if (from == to) return true;
    switch (from) {
    case T_BYTE: return to == T_SHORT || to == T_INT || to == T_LONG || to == T_FLOAT || to == T_DOUBLE;
    case T_SHORT:
    case T_CHAR: return to == T_INT || to == T_LONG || to == T_FLOAT || to == T_DOUBLE;
    case T_INT: return to == T_LONG || to == T_FLOAT || to == T_DOUBLE;
    case T_LONG: return to == T_FLOAT || to == T_DOUBLE;
    case T_FLOAT: return to == T_DOUBLE;
    }
    return false;
}

static bool ref_assignable(Type *from, Type *to) {
    if (from->k == T_NULL) return is_ref(to);
    if (to->k == T_CLASS && to->cls == cls_object) return is_ref(from);
    if (from->k == T_CLASS && to->k == T_CLASS) return is_subclass(from->cls, to->cls);
    if (from->k == T_ARRAY && to->k == T_ARRAY) {
        if (!is_ref(from->elem) || !is_ref(to->elem)) return same_type(from->elem, to->elem);
        return ref_assignable(from->elem, to->elem);
    }
    return false;
}

static const char *box_names[] = { [T_BOOL] = "Boolean", [T_BYTE] = "Byte", [T_SHORT] = "Short", [T_CHAR] = "Character",
                                   [T_INT] = "Integer", [T_LONG] = "Long", [T_FLOAT] = "Float", [T_DOUBLE] = "Double" };

static JClass *box_class(Type *t) {
    if (t->k < T_BOOL || t->k > T_DOUBLE) return NULL;
    return find_class(box_names[t->k]);
}

static Type *unbox_type(Type *t) {
    if (t->k != T_CLASS) return NULL;
    Type *prims[] = { [T_BOOL] = ty_bool, [T_BYTE] = ty_byte, [T_SHORT] = ty_short, [T_CHAR] = ty_char,
                      [T_INT] = ty_int, [T_LONG] = ty_long, [T_FLOAT] = ty_float, [T_DOUBLE] = ty_double };
    for (int k = T_BOOL; k <= T_DOUBLE; k++)
        if (t->cls->name == intern(box_names[k])) return prims[k];
    return NULL;
}

/* phase 1 : élargissement et sous-typage ; phase 2 : + boxing/unboxing */
static bool assignable(Type *from, Type *to, int phase) {
    if (same_type(from, to)) return true;
    if (is_numeric(from) && is_numeric(to)) return prim_widen(from->k, to->k);
    if (is_ref(from) && is_ref(to)) return ref_assignable(from, to);
    if (phase < 2) return false;
    if (!is_ref(from) && from->k != T_VOID && is_ref(to)) {
        JClass *b = box_class(from);
        return b && ref_assignable(class_type(b), to);
    }
    if (from->k == T_CLASS && !is_ref(to)) {
        Type *u = unbox_type(from);
        return u && (u == to || (is_numeric(u) && is_numeric(to) && prim_widen(u->k, to->k)));
    }
    return false;
}

static Type *binary_promote(Type *a, Type *b) {
    if (a->k == T_DOUBLE || b->k == T_DOUBLE) return ty_double;
    if (a->k == T_FLOAT || b->k == T_FLOAT) return ty_float;
    if (a->k == T_LONG || b->k == T_LONG) return ty_long;
    return ty_int;
}

static Type *unary_promote(Type *a) {
    if (a->k == T_BYTE || a->k == T_SHORT || a->k == T_CHAR) return ty_int;
    return a;
}

/* ---------- constantes ---------- */

static int32_t java_f2i(double d) {
    if (d != d) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (int32_t)d;
}

static int64_t java_f2l(double d) {
    if (d != d) return 0;
    if (d >= 9223372036854775807.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)d;
}

static bool cfloat(int k) { return k == T_FLOAT || k == T_DOUBLE; }

static Const cconv(Const v, int to) {
    Const r = { .k = to };
    bool f = cfloat(v.k);
    switch (to) {
    case T_BOOL: r.i = v.i; break;
    case T_BYTE: r.i = (int8_t)(f ? java_f2i(v.d) : (int32_t)v.i); break;
    case T_SHORT: r.i = (int16_t)(f ? java_f2i(v.d) : (int32_t)v.i); break;
    case T_CHAR: r.i = (uint16_t)(f ? java_f2i(v.d) : (int32_t)v.i); break;
    case T_INT: r.i = f ? java_f2i(v.d) : (int32_t)v.i; break;
    case T_LONG: r.i = f ? java_f2l(v.d) : v.i; break;
    case T_FLOAT: r.d = (float)(f ? v.d : (double)v.i); break;
    case T_DOUBLE: r.d = f ? v.d : (double)v.i; break;
    }
    return r;
}

static bool fold_binary(const char *op, Const a, Const b, Const *out) {
    int k = a.k;
    Const r = { .k = k };
    bool cmp = false;
    int c = 0;
#define OP(s) (op == intern(s))
    if (k == T_BOOL) {
        if (OP("&") || OP("&&")) r.i = a.i && b.i;
        else if (OP("|") || OP("||")) r.i = a.i || b.i;
        else if (OP("^") || OP("!=")) r.i = a.i != b.i;
        else if (OP("==")) r.i = a.i == b.i;
        else return false;
        *out = r;
        return true;
    }
    if (k == T_INT || k == T_LONG) {
        bool is64 = k == T_LONG;
        uint64_t x = a.i, y = b.i;
        int64_t sx = a.i, sy = b.i;
        if (OP("+")) r.i = x + y;
        else if (OP("-")) r.i = x - y;
        else if (OP("*")) r.i = x * y;
        else if (OP("/")) { if (!sy) return false; r.i = is64 ? sx / sy : (int32_t)sx / (int32_t)sy; }
        else if (OP("%")) { if (!sy) return false; r.i = is64 ? sx % sy : (int32_t)sx % (int32_t)sy; }
        else if (OP("&")) r.i = x & y;
        else if (OP("|")) r.i = x | y;
        else if (OP("^")) r.i = x ^ y;
        else if (OP("<<")) r.i = is64 ? (int64_t)(x << (y & 63)) : (int32_t)((uint32_t)x << (y & 31));
        else if (OP(">>")) r.i = is64 ? sx >> (y & 63) : (int32_t)sx >> (y & 31);
        else if (OP(">>>")) r.i = is64 ? (int64_t)(x >> (y & 63)) : (int32_t)((uint32_t)x >> (y & 31));
        else { cmp = true; c = sx < sy ? -1 : sx > sy; }
        if (!cmp && !is64) r.i = (int32_t)r.i;
    } else {
        double x = a.d, y = b.d;
        if (OP("+")) r.d = x + y;
        else if (OP("-")) r.d = x - y;
        else if (OP("*")) r.d = x * y;
        else if (OP("/")) r.d = x / y;
        else if (OP("%")) r.d = fmod(x, y);
        else { cmp = true; c = x < y ? -1 : x > y ? 1 : x == y ? 0 : 2; }
        if (!cmp && k == T_FLOAT) r.d = (float)r.d;
    }
    if (cmp) {
        r.k = T_BOOL;
        if (OP("<")) r.i = c == -1;
        else if (OP(">")) r.i = c == 1;
        else if (OP("<=")) r.i = c == -1 || c == 0;
        else if (OP(">=")) r.i = c == 1 || c == 0;
        else if (OP("==")) r.i = c == 0;
        else if (OP("!=")) r.i = c != 0;
        else return false;
    }
#undef OP
    *out = r;
    return true;
}

/* ---------- membres ---------- */

static Field *find_field(JClass *c, const char *name) {
    for (; c; c = c->super) {
        for (int i = 0; i < c->fields.n; i++) {
            Field *f = c->fields.v[i];
            if (f->name == name) return f;
        }
        for (int i = 0; i < c->ifaces.n; i++) {
            Field *f = find_field(c->ifaces.v[i], name);
            if (f) return f;
        }
    }
    return NULL;
}

static bool same_params(Method *a, Method *b) {
    if (a->params.n != b->params.n) return false;
    for (int i = 0; i < a->params.n; i++)
        if (!same_type(((Local *)a->params.v[i])->ty, ((Local *)b->params.v[i])->ty)) return false;
    return true;
}

static void collect_methods(JClass *c, const char *name, Vec *out) {
    for (JClass *k = c; k; k = k->super) {
        for (int i = 0; i < k->methods.n; i++) {
            Method *m = k->methods.v[i];
            if (m->name != name || m->is_ctor) continue;
            bool dup = false;
            for (int j = 0; j < out->n; j++) if (same_params(out->v[j], m)) dup = true;
            if (!dup) vpush(out, m);
        }
        for (int i = 0; i < k->ifaces.n; i++) collect_methods(k->ifaces.v[i], name, out);
    }
    if (c->is_iface) collect_methods(cls_object, name, out);
}

static Type *param_type(Method *m, int i) { return ((Local *)m->params.v[i])->ty; }

static bool applicable(Method *m, Vec *args, int phase) {
    if (m->params.n != args->n) return false;
    for (int i = 0; i < args->n; i++)
        if (!assignable(((Node *)args->v[i])->ty, param_type(m, i), phase)) return false;
    return true;
}

static bool more_specific(Method *a, Method *b) {
    for (int i = 0; i < a->params.n; i++)
        if (!assignable(param_type(a, i), param_type(b, i), 1)) return false;
    return true;
}

static Method *resolve_overload(Vec *cands, Vec *args, const char *file, int line, const char *what) {
    for (int phase = 1; phase <= 2; phase++) {
        Method *best = NULL;
        for (int i = 0; i < cands->n; i++) {
            Method *m = cands->v[i];
            if (!applicable(m, args, phase)) continue;
            if (!best || more_specific(m, best)) best = m;
        }
        if (best) return best;
    }
    Buf b = {0};
    for (int i = 0; i < args->n; i++) bprintf(&b, "%s%s", i ? ", " : "", type_str(((Node *)args->v[i])->ty));
    fatal(file, line, "aucune méthode applicable: %s(%s)", what, b.s ? b.s : "");
}

/* ---------- vérification des expressions ---------- */

typedef struct {
    JClass *cls;
    Method *m;
    bool is_static;
    Vec locals;  /* pile des Local* visibles */
    Vec owners;  /* pile des noeuds qui possèdent les locaux déclarés */
} Ctx;

static int local_counter;

static Local *lookup_local(Ctx *c, const char *name) {
    for (int i = c->locals.n - 1; i >= 0; i--) {
        Local *l = c->locals.v[i];
        if (l->name == name) return l;
    }
    return NULL;
}

static Local *declare_local(Ctx *c, const char *name, Type *t, const char *file, int line) {
    if (lookup_local(c, name)) fatal(file, line, "variable déjà déclarée: %s", name);
    Local *l = xcalloc(1, sizeof *l);
    l->name = name;
    l->ty = t;
    l->cname = xsprintf("l_%s_%d", name, ++local_counter);
    vpush(&c->locals, l);
    if (c->owners.n) vpush(&((Node *)c->owners.v[c->owners.n - 1])->locals, l);
    return l;
}

static Local *hidden_local(Ctx *c, const char *hint, Type *t) {
    Local *l = xcalloc(1, sizeof *l);
    l->name = intern(hint);
    l->ty = t;
    l->cname = xsprintf("h_%s_%d", hint, ++local_counter);
    vpush(&((Node *)c->owners.v[c->owners.n - 1])->locals, l);
    return l;
}

static Type *check(Ctx *c, Node *n);
static void check_stmt(Ctx *c, Node *n);
static void check_field_init(Field *f);

enum { CV_ASSIGN, CV_CALL, CV_CAST };

static Node *wrap(Node *inner, int kind, Type *t) {
    Node *w = new_node(kind, inner->file, inner->line);
    w->a = inner;
    w->ty = t;
    if (kind == N_CAST) {
        w->flag = true;
        if (inner->is_const && t->k >= T_BOOL && t->k <= T_DOUBLE) {
            w->is_const = true;
            w->cv = cconv(inner->cv, t->k);
        }
    }
    return w;
}

static void coerce(Node **pn, Type *to, int ctx) {
    Node *n = *pn;
    Type *from = n->ty;
    if (to->k == T_VOID || from->k == T_VOID) fatal(n->file, n->line, "valeur void utilisée");
    if (same_type(from, to)) {
        if (from != to && is_ref(to)) *pn = wrap(n, N_CAST, to); /* garde les arguments génériques */
        return;
    }
    /* int constant vers byte/short/char si la valeur tient */
    if (ctx == CV_ASSIGN && n->is_const && (from->k == T_INT || from->k == T_SHORT || from->k == T_CHAR || from->k == T_BYTE) &&
        (to->k == T_BYTE || to->k == T_SHORT || to->k == T_CHAR)) {
        int64_t v = n->cv.i;
        bool fits = to->k == T_BYTE ? v >= -128 && v <= 127 : to->k == T_SHORT ? v >= -32768 && v <= 32767 : v >= 0 && v <= 65535;
        if (fits) { *pn = wrap(n, N_CAST, to); return; }
    }
    if (is_numeric(from) && is_numeric(to)) {
        if (ctx == CV_CAST || prim_widen(from->k, to->k)) { *pn = wrap(n, N_CAST, to); return; }
    } else if (is_ref(from) && is_ref(to)) {
        if (ctx == CV_CAST || ref_assignable(from, to)) {
            if (to->k == T_NULL) return;
            *pn = wrap(n, N_CAST, to);
            return;
        }
    } else if (!is_ref(from) && is_ref(to)) {
        JClass *b = box_class(from);
        if (b && (ctx == CV_CAST || ref_assignable(class_type(b), to))) {
            Node *bx = wrap(n, N_BOX, class_type(b));
            *pn = same_type(class_type(b), to) ? bx : wrap(bx, N_CAST, to);
            return;
        }
    } else if (is_ref(from) && !is_ref(to)) {
        Type *u = unbox_type(from);
        if (!u && ctx == CV_CAST && from->k == T_CLASS && from->cls == cls_object) {
            /* (int) obj : on passe par Integer */
            JClass *b = box_class(to);
            if (b) { n = wrap(n, N_CAST, class_type(b)); u = to; }
        }
        if (u) {
            Node *ub = wrap(n, N_UNBOX, u);
            if (u == to) { *pn = ub; return; }
            if (is_numeric(u) && is_numeric(to) && (ctx == CV_CAST || prim_widen(u->k, to->k))) { *pn = wrap(ub, N_CAST, to); return; }
        }
    } else if (from->k == T_BOOL && to->k == T_BOOL) {
        return;
    }
    fatal(n->file, n->line, "types incompatibles: %s vers %s", type_str(from), type_str(to));
}

static Type *check_cond(Ctx *c, Node **pn) {
    check(c, *pn);
    coerce(pn, ty_bool, CV_ASSIGN);
    return ty_bool;
}

static void check_args(Ctx *c, Vec *args) {
    for (int i = 0; i < args->n; i++) check(c, args->v[i]);
}

static void coerce_args(Method *m, Vec *args) {
    for (int i = 0; i < args->n; i++) coerce((Node **)&args->v[i], param_type(m, i), CV_CALL);
}

static void check_array_init(Ctx *c, Node *n, Type *t) {
    if (t->k != T_ARRAY) fatal(n->file, n->line, "initialiseur de tableau pour un type non tableau");
    n->kind = N_ARRAYINIT;
    n->ty = t;
    for (int i = 0; i < n->list.n; i++) {
        Node *e = n->list.v[i];
        if (e->kind == N_ARRAYINIT) check_array_init(c, e, t->elem);
        else { check(c, e); coerce((Node **)&n->list.v[i], t->elem, CV_ASSIGN); }
    }
}

/* initialisation d'une variable ou d'un champ */
static void check_init(Ctx *c, Node **pn, Type *t) {
    if ((*pn)->kind == N_ARRAYINIT) check_array_init(c, *pn, t);
    else { check(c, *pn); coerce(pn, t, CV_ASSIGN); }
}

static void mark_assigned(Node *lv) {
    if (lv->kind == N_NAME && lv->local) lv->local->assigned = true;
}

static bool is_lvalue(Node *n) {
    return (n->kind == N_NAME && n->local) || (n->kind == N_FIELD && n->field) || n->kind == N_INDEX;
}

static void field_ref(Ctx *c, Node *n, Field *f, Node *recv) {
    n->kind = N_FIELD;
    n->field = f;
    n->a = (f->mods & M_STATIC) ? NULL : recv;
    if (!(f->mods & M_STATIC) && !recv) {
        if (c->is_static) fatal(n->file, n->line, "champ d'instance '%s' utilisé dans un contexte statique", f->name);
    }
    n->ty = f->ty;
    if ((f->mods & M_FINAL) && f->init && f->ty->k >= T_BOOL && f->ty->k <= T_DOUBLE) {
        check_field_init(f);
        if (f->is_const) { n->is_const = true; n->cv = f->cv; }
    }
}

/* nom qui peut désigner une variable, un champ, une classe ou un paquetage */
static void check_ambig(Ctx *c, Node *n) {
    if (n->kind == N_NAME) {
        Local *l = lookup_local(c, n->name);
        if (l) { n->local = l; n->ty = l->ty; return; }
        Field *f = find_field(c->cls, n->name);
        if (f) { field_ref(c, n, f, NULL); return; }
        for (int i = 0; i < c->cls->static_imports.n; i++) {
            JClass *k = find_class(c->cls->static_imports.v[i]);
            if (!k) continue;
            f = find_field(k, n->name);
            if (f && (f->mods & M_STATIC)) { field_ref(c, n, f, NULL); return; }
        }
        JClass *k = find_class(n->name);
        if (k) { n->kind = N_CLASSREF; n->cls = k; return; }
        n->kind = N_PKG;
        return;
    }
    /* N_FIELD */
    Node *a = n->a;
    if (a->kind == N_NAME || (a->kind == N_FIELD && !a->field)) check_ambig(c, a);
    else check(c, a);
    if (a->kind == N_PKG) {
        JClass *k = find_class(n->name);
        if (k) { n->kind = N_CLASSREF; n->cls = k; n->a = NULL; }
        else { n->kind = N_PKG; n->name = intern(xsprintf("%s.%s", a->name, n->name)); n->a = NULL; }
        return;
    }
    if (a->kind == N_CLASSREF) {
        Field *f = find_field(a->cls, n->name);
        if (!f || !(f->mods & M_STATIC)) fatal(n->file, n->line, "pas de champ statique '%s' dans %s", n->name, a->cls->name);
        field_ref(c, n, f, NULL);
        return;
    }
    Type *t = a->ty;
    if (t->k == T_ARRAY && n->name == intern("length")) {
        n->kind = N_LENGTH;
        n->ty = ty_int;
        return;
    }
    if (t->k != T_CLASS) fatal(n->file, n->line, "accès au champ '%s' sur le type %s", n->name, type_str(t));
    Field *f = find_field(t->cls, n->name);
    if (!f) fatal(n->file, n->line, "pas de champ '%s' dans %s", n->name, t->cls->name);
    field_ref(c, n, f, a);
}

static Type *subst_ret(Method *m, Type *recv) {
    if (m->ret_ref && m->ret_ref->dims == 0 && recv && recv->k == T_CLASS && recv->args.n) {
        JClass *o = m->owner;
        for (int i = 0; i < o->tvars.n && i < recv->args.n; i++)
            if (o->tvars.v[i] == m->ret_ref->name) return recv->args.v[i];
    }
    return m->ret;
}

static Type *check_call(Ctx *c, Node *n) {
    check_args(c, &n->list);
    Vec cands = {0};
    Type *recv_t = NULL;
    bool need_instance = false;
    if (!n->a) {
        collect_methods(c->cls, n->name, &cands);
        if (cands.n) need_instance = true;
        else {
            for (int i = 0; i < c->cls->static_imports.n; i++) {
                JClass *k = find_class(c->cls->static_imports.v[i]);
                if (k) collect_methods(k, n->name, &cands);
            }
        }
    } else if (n->a->kind == N_SUPER) {
        if (c->is_static || !c->cls->super) fatal(n->file, n->line, "super invalide ici");
        collect_methods(c->cls->super, n->name, &cands);
        n->flag = true;
    } else {
        Node *a = n->a;
        if (a->kind == N_NAME || a->kind == N_FIELD) check_ambig(c, a);
        else check(c, a);
        if (a->kind == N_PKG) fatal(n->file, n->line, "nom inconnu: %s", a->name);
        if (a->kind == N_CLASSREF) {
            collect_methods(a->cls, n->name, &cands);
        } else {
            recv_t = a->ty;
            if (recv_t->k == T_ARRAY) recv_t = class_type(cls_object);
            if (recv_t->k != T_CLASS) fatal(n->file, n->line, "appel de méthode sur le type %s", type_str(a->ty));
            collect_methods(recv_t->cls, n->name, &cands);
        }
    }
    if (!cands.n) fatal(n->file, n->line, "méthode inconnue: %s", n->name);
    Method *m = resolve_overload(&cands, &n->list, n->file, n->line, n->name);
    n->method = m;
    if (n->a && n->a->kind == N_CLASSREF && !(m->mods & M_STATIC))
        fatal(n->file, n->line, "méthode d'instance '%s' appelée sur une classe", m->name);
    if (need_instance && !(m->mods & M_STATIC) && c->is_static)
        fatal(n->file, n->line, "méthode d'instance '%s' appelée dans un contexte statique", m->name);
    if (n->a && n->a->kind == N_CLASSREF) n->a = NULL;
    coerce_args(m, &n->list);
    return n->ty = subst_ret(m, recv_t);
}

static Method *find_ctor(JClass *k, Vec *args, const char *file, int line) {
    Vec cands = {0};
    for (int i = 0; i < k->methods.n; i++) {
        Method *m = k->methods.v[i];
        if (m->is_ctor) vpush(&cands, m);
    }
    if (!cands.n) fatal(file, line, "pas de constructeur dans %s", k->name);
    Method *m = resolve_overload(&cands, args, file, line, k->name);
    coerce_args(m, args);
    return m;
}

static Type *check(Ctx *c, Node *n) {
    if (n->ty) return n->ty; /* déjà vérifié : check est idempotent */
    switch (n->kind) {
    case N_INT: n->is_const = true; n->cv = (Const){ .k = T_INT, .i = (int32_t)(uint32_t)n->ival }; return n->ty = ty_int;
    case N_LONG: n->is_const = true; n->cv = (Const){ .k = T_LONG, .i = (int64_t)n->ival }; return n->ty = ty_long;
    case N_CHAR: n->is_const = true; n->cv = (Const){ .k = T_CHAR, .i = (uint16_t)n->ival }; return n->ty = ty_char;
    case N_BOOL: n->is_const = true; n->cv = (Const){ .k = T_BOOL, .i = n->ival != 0 }; return n->ty = ty_bool;
    case N_FLOAT: n->is_const = true; n->cv = (Const){ .k = T_FLOAT, .d = (float)n->dval }; return n->ty = ty_float;
    case N_DOUBLE: n->is_const = true; n->cv = (Const){ .k = T_DOUBLE, .d = n->dval }; return n->ty = ty_double;
    case N_STR: return n->ty = class_type(cls_string);
    case N_NULL: return n->ty = ty_null;
    case N_THIS:
        if (c->is_static) fatal(n->file, n->line, "'this' dans un contexte statique");
        return n->ty = class_type(c->cls);
    case N_NAME:
    case N_FIELD:
        check_ambig(c, n);
        if (n->kind == N_CLASSREF || n->kind == N_PKG) fatal(n->file, n->line, "nom inconnu: %s", n->kind == N_CLASSREF ? n->cls->name : n->name);
        return n->ty;
    case N_LENGTH:
        return n->ty;
    case N_CALL:
        return check_call(c, n);
    case N_NEW: {
        Type *t = resolve_tref(n->tref, c->cls);
        if (t->k != T_CLASS) fatal(n->file, n->line, "new sur un type non classe");
        if (t->cls->is_iface || (t->cls->mods & M_ABSTRACT)) fatal(n->file, n->line, "impossible d'instancier %s", t->cls->name);
        check_args(c, &n->list);
        n->method = find_ctor(t->cls, &n->list, n->file, n->line);
        return n->ty = t;
    }
    case N_NEWARRAY: {
        Type *t = resolve_tref(n->tref, c->cls);
        for (int i = 0; i < n->list.n; i++) {
            check(c, n->list.v[i]);
            Node **pd = (Node **)&n->list.v[i];
            if (!is_integral(unary_promote((*pd)->ty)) || (*pd)->ty->k == T_LONG) fatal(n->file, n->line, "dimension de tableau non entière");
            coerce(pd, ty_int, CV_ASSIGN);
        }
        if (n->a) check_array_init(c, n->a, t);
        return n->ty = t;
    }
    case N_ARRAYINIT:
        fatal(n->file, n->line, "initialiseur de tableau inattendu");
    case N_INDEX: {
        Type *at = check(c, n->a);
        if (at->k != T_ARRAY) fatal(n->file, n->line, "indexation d'un non-tableau (%s)", type_str(at));
        check(c, n->b);
        coerce(&n->b, ty_int, CV_ASSIGN);
        return n->ty = at->elem;
    }
    case N_UNARY: {
        if (n->op == intern("!")) {
            check_cond(c, &n->a);
            n->ty = ty_bool;
            if (n->a->is_const) { n->is_const = true; n->cv = (Const){ .k = T_BOOL, .i = !n->a->cv.i }; }
            return n->ty;
        }
        Type *t = check(c, n->a);
        if (t->k == T_CLASS && unbox_type(t)) { coerce(&n->a, unbox_type(t), CV_ASSIGN); t = n->a->ty; }
        if (!is_numeric(t) || (n->op == intern("~") && !is_integral(t))) fatal(n->file, n->line, "opérande invalide pour %s", n->op);
        Type *pt = unary_promote(t);
        coerce(&n->a, pt, CV_ASSIGN);
        n->ty = pt;
        if (n->a->is_const) {
            Const v = n->a->cv, r = v;
            if (n->op == intern("-")) { if (cfloat(v.k)) r.d = v.k == T_FLOAT ? (float)-v.d : -v.d; else r.i = pt->k == T_INT ? (int32_t)(0u - (uint32_t)v.i) : (int64_t)(0ull - (uint64_t)v.i); }
            else if (n->op == intern("~")) r.i = pt->k == T_INT ? (int32_t)~v.i : ~v.i;
            n->is_const = true;
            n->cv = r;
        }
        return n->ty;
    }
    case N_PREINC:
    case N_POSTINC: {
        Type *t = check(c, n->a);
        if (!is_lvalue(n->a) || !is_numeric(t)) fatal(n->file, n->line, "%s sur une expression invalide", n->op);
        mark_assigned(n->a);
        return n->ty = t;
    }
    case N_BINARY: {
        const char *op = n->op;
        Type *l = check(c, n->a), *r = check(c, n->b);
#define OP(s) (op == intern(s))
        if (OP("+") && (is_string(l) || is_string(r))) {
            if (l->k == T_VOID || r->k == T_VOID) fatal(n->file, n->line, "void dans une concaténation");
            return n->ty = class_type(cls_string);
        }
        if (OP("&&") || OP("||")) {
            check_cond(c, &n->a);
            check_cond(c, &n->b);
            n->ty = ty_bool;
        } else if (OP("==") || OP("!=")) {
            if (is_ref(l) && is_ref(r)) {
                n->ty = ty_bool;
                return n->ty;
            }
            if (l->k == T_CLASS && unbox_type(l)) { coerce(&n->a, unbox_type(l), CV_ASSIGN); l = n->a->ty; }
            if (r->k == T_CLASS && unbox_type(r)) { coerce(&n->b, unbox_type(r), CV_ASSIGN); r = n->b->ty; }
            if (l->k == T_BOOL && r->k == T_BOOL) n->ty = ty_bool;
            else if (is_numeric(l) && is_numeric(r)) {
                Type *pt = binary_promote(l, r);
                coerce(&n->a, pt, CV_ASSIGN);
                coerce(&n->b, pt, CV_ASSIGN);
                n->ty = ty_bool;
            } else fatal(n->file, n->line, "comparaison invalide entre %s et %s", type_str(l), type_str(r));
        } else {
            if (l->k == T_CLASS && unbox_type(l)) { coerce(&n->a, unbox_type(l), CV_ASSIGN); l = n->a->ty; }
            if (r->k == T_CLASS && unbox_type(r)) { coerce(&n->b, unbox_type(r), CV_ASSIGN); r = n->b->ty; }
            bool bitop = OP("&") || OP("|") || OP("^");
            if (bitop && l->k == T_BOOL && r->k == T_BOOL) {
                n->ty = ty_bool;
            } else if (OP("<<") || OP(">>") || OP(">>>")) {
                if (!is_integral(l) || !is_integral(r)) fatal(n->file, n->line, "décalage sur des non-entiers");
                coerce(&n->a, unary_promote(l), CV_ASSIGN);
                coerce(&n->b, unary_promote(r), CV_ASSIGN);
                n->ty = n->a->ty;
            } else {
                if (!is_numeric(l) || !is_numeric(r)) fatal(n->file, n->line, "opérandes invalides pour %s: %s et %s", op, type_str(l), type_str(r));
                if (bitop && (!is_integral(l) || !is_integral(r))) fatal(n->file, n->line, "%s sur des flottants", op);
                Type *pt = binary_promote(l, r);
                coerce(&n->a, pt, CV_ASSIGN);
                coerce(&n->b, pt, CV_ASSIGN);
                bool cmp = OP("<") || OP(">") || OP("<=") || OP(">=");
                n->ty = cmp ? ty_bool : pt;
            }
        }
#undef OP
        if (n->a->is_const && n->b->is_const && n->ty->k != T_CLASS) {
            Const v;
            if (fold_binary(op, n->a->cv, n->b->cv, &v)) { n->is_const = true; n->cv = v; }
        }
        return n->ty;
    }
    case N_ASSIGN: {
        Type *l = check(c, n->a);
        if (!is_lvalue(n->a)) fatal(n->file, n->line, "affectation à une expression invalide");
        /* ponytail: les affectations aux champs final ne sont pas vérifiées */
        mark_assigned(n->a);
        check(c, n->b);
        if (n->op == intern("=")) {
            coerce(&n->b, l, CV_ASSIGN);
        } else if (n->op == intern("+=") && is_string(l)) {
            /* concaténation */
        } else {
            Type *r = n->b->ty;
            if (r->k == T_CLASS && unbox_type(r)) { coerce(&n->b, unbox_type(r), CV_ASSIGN); r = n->b->ty; }
            bool bitop = n->op == intern("&=") || n->op == intern("|=") || n->op == intern("^=");
            if (bitop && l->k == T_BOOL && r->k == T_BOOL) return n->ty = l;
            if (!is_numeric(l) || !is_numeric(r)) fatal(n->file, n->line, "opérandes invalides pour %s", n->op);
            if (n->op == intern("<<=") || n->op == intern(">>=") || n->op == intern(">>>=")) coerce(&n->b, unary_promote(r), CV_ASSIGN);
        }
        return n->ty = l;
    }
    case N_COND: {
        check_cond(c, &n->a);
        Type *x = check(c, n->b), *y = check(c, n->c);
        Type *t;
        if (same_type(x, y)) t = x;
        else if (is_numeric(x) && is_numeric(y)) {
            /* constante int qui tient dans l'autre type (byte, short, char) */
            if (n->c->is_const && y->k == T_INT && (x->k == T_BYTE || x->k == T_SHORT || x->k == T_CHAR)) t = x;
            else if (n->b->is_const && x->k == T_INT && (y->k == T_BYTE || y->k == T_SHORT || y->k == T_CHAR)) t = y;
            else t = binary_promote(x, y);
        } else if (x->k == T_NULL && is_ref(y)) t = y;
        else if (y->k == T_NULL && is_ref(x)) t = x;
        else if (is_ref(x) && is_ref(y)) t = ref_assignable(x, y) ? y : ref_assignable(y, x) ? x : class_type(cls_object);
        else if (unbox_type(x) && is_numeric(y)) t = binary_promote(unbox_type(x), y);
        else if (unbox_type(y) && is_numeric(x)) t = binary_promote(x, unbox_type(y));
        else fatal(n->file, n->line, "types incompatibles dans ?: (%s, %s)", type_str(x), type_str(y));
        if (t->k == T_NULL) t = class_type(cls_object);
        coerce(&n->b, t, CV_ASSIGN);
        coerce(&n->c, t, CV_ASSIGN);
        n->ty = t;
        if (n->a->is_const && n->b->is_const && n->c->is_const) { n->is_const = true; n->cv = n->a->cv.i ? n->b->cv : n->c->cv; }
        return t;
    }
    case N_CAST: {
        Type *t = resolve_tref(n->tref, c->cls);
        check(c, n->a);
        coerce(&n->a, t, CV_CAST);
        n->ty = t;
        if (n->a->is_const) { n->is_const = true; n->cv = n->a->cv; }
        return t;
    }
    case N_INSTANCEOF: {
        Type *t = check(c, n->a);
        if (!is_ref(t)) fatal(n->file, n->line, "instanceof sur un type primitif");
        n->cls = resolve_tref(n->tref, c->cls)->cls;
        if (!n->cls) fatal(n->file, n->line, "instanceof sur un tableau non supporté");
        return n->ty = ty_bool;
    }
    case N_CLASSREF:
    case N_PKG:
        fatal(n->file, n->line, "nom inconnu: %s", n->kind == N_CLASSREF ? n->cls->name : n->name);
    case N_SUPER:
        fatal(n->file, n->line, "'super' doit être suivi d'un appel de méthode");
    case N_CTORCALL:
        fatal(n->file, n->line, "this(...)/super(...) doit être la première instruction d'un constructeur");
    default:
        fatal(n->file, n->line, "expression non supportée (%d)", n->kind);
    }
}

/* ---------- instructions ---------- */

static void push_owner(Ctx *c, Node *n) { vpush(&c->owners, n); }
static void pop_owner(Ctx *c) { c->owners.n--; }

static void check_body_list(Ctx *c, Vec *stmts) {
    for (int i = 0; i < stmts->n; i++) check_stmt(c, stmts->v[i]);
}

static void check_stmt(Ctx *c, Node *n) {
    int mark = c->locals.n;
    switch (n->kind) {
    case N_BLOCK:
        push_owner(c, n);
        check_body_list(c, &n->list);
        pop_owner(c);
        break;
    case N_LOCALVAR:
        for (int i = 0; i < n->list.n; i++) {
            Node *d = n->list.v[i];
            Type *t = resolve_tref(d->tref, c->cls);
            if (d->a) check_init(c, &d->a, t);
            d->local = declare_local(c, d->name, t, d->file, d->line);
        }
        return; /* les locaux restent visibles jusqu'à la fin du bloc */
    case N_EXPRSTMT:
        check(c, n->a);
        break;
    case N_IF:
        check_cond(c, &n->a);
        check_stmt(c, n->b);
        if (n->c) check_stmt(c, n->c);
        break;
    case N_WHILE:
    case N_DO:
        check_cond(c, &n->a);
        check_stmt(c, n->b);
        break;
    case N_FOR:
        push_owner(c, n);
        check_body_list(c, &n->list);
        if (n->a) check_cond(c, &n->a);
        check_body_list(c, &n->list2);
        check_stmt(c, n->b);
        pop_owner(c);
        break;
    case N_FOREACH: {
        push_owner(c, n);
        Type *it = check(c, n->a);
        Type *vt = resolve_tref(n->tref, c->cls);
        Local *var = declare_local(c, n->name, vt, n->file, n->line);
        if (it->k == T_ARRAY) {
            if (!assignable(it->elem, vt, 2) || (is_ref(it->elem) != is_ref(vt)))
                fatal(n->file, n->line, "type de variable incompatible avec le tableau");
            hidden_local(c, "arr", it);
            hidden_local(c, "i", ty_int);
        } else if (it->k == T_CLASS) {
            JClass *iterable = find_class("Iterable");
            if (!iterable || !is_subclass(it->cls, iterable)) fatal(n->file, n->line, "for-each sur un type non Iterable");
            if (!is_ref(vt)) fatal(n->file, n->line, "for-each sur Iterable avec une variable primitive non supporté");
            Vec cands = {0};
            collect_methods(it->cls, intern("iterator"), &cands);
            n->method = cands.v[0];
            hidden_local(c, "it", n->method->ret);
        } else fatal(n->file, n->line, "for-each sur %s", type_str(it));
        n->local = var;
        check_stmt(c, n->b);
        pop_owner(c);
        break;
    }
    case N_SWITCH: {
        Type *t = check(c, n->a);
        if (t->k == T_CLASS && unbox_type(t)) { coerce(&n->a, unbox_type(t), CV_ASSIGN); t = n->a->ty; }
        if (!is_integral(t) || t->k == T_LONG) fatal(n->file, n->line, "switch sur %s non supporté", type_str(t));
        coerce(&n->a, ty_int, CV_ASSIGN);
        push_owner(c, n);
        for (int i = 0; i < n->list.n; i++) {
            Node *cs = n->list.v[i];
            if (cs->a) {
                check(c, cs->a);
                if (!cs->a->is_const) fatal(cs->file, cs->line, "étiquette case non constante");
                cs->cv = cconv(cs->a->cv, T_INT);
            }
            check_body_list(c, &cs->list);
        }
        pop_owner(c);
        break;
    }
    case N_RETURN:
        if (n->a) {
            if (!c->m || c->m->ret->k == T_VOID) fatal(n->file, n->line, "return avec valeur dans une méthode void");
            check_init(c, &n->a, c->m->ret);
        } else if (c->m && c->m->ret->k != T_VOID) fatal(n->file, n->line, "return sans valeur");
        break;
    case N_LABELED:
        check_stmt(c, n->a);
        break;
    case N_TRY:
        check_stmt(c, n->a);
        if (n->b) check_stmt(c, n->b);
        break;
    case N_THROW:
        if (!is_ref(check(c, n->a))) fatal(n->file, n->line, "throw d'une valeur primitive");
        break;
    case N_BREAK:
    case N_CONTINUE:
    case N_EMPTY:
        break;
    case N_CTORCALL:
        fatal(n->file, n->line, "this(...)/super(...) doit être la première instruction d'un constructeur");
    default:
        fatal(n->file, n->line, "instruction non supportée");
    }
    c->locals.n = mark;
}

static void check_field_init(Field *f) {
    if (f->cstate) return;
    f->cstate = 1;
    Ctx c = { .cls = f->owner, .is_static = (f->mods & M_STATIC) != 0 };
    if (!f->name) {
        check_stmt(&c, f->init);
    } else if (f->init) {
        check_init(&c, &f->init, f->ty);
        if ((f->mods & M_FINAL) && f->init->is_const && f->ty->k >= T_BOOL && f->ty->k <= T_DOUBLE) {
            f->is_const = true;
            f->cv = f->init->cv;
        }
    }
    f->cstate = 2;
}

static void check_method(Method *m) {
    if (!m->body) return;
    Ctx c = { .cls = m->owner, .m = m, .is_static = (m->mods & M_STATIC) != 0 };
    for (int i = 0; i < m->params.n; i++) vpush(&c.locals, m->params.v[i]);
    Vec *stmts = &m->body->list;
    if (m->is_ctor && stmts->n && ((Node *)stmts->v[0])->kind == N_CTORCALL) {
        Node *cc = stmts->v[0];
        JClass *target = cc->flag ? m->owner->super : m->owner;
        if (!target) fatal(cc->file, cc->line, "super(...) sans superclasse");
        /* les arguments sont évalués avant que l'objet soit construit : contexte statique */
        c.is_static = true;
        check_args(&c, &cc->list);
        c.is_static = false;
        cc->method = find_ctor(target, &cc->list, cc->file, cc->line);
    }
    push_owner(&c, m->body);
    for (int i = 0; i < stmts->n; i++) {
        Node *s = stmts->v[i];
        if (i == 0 && s->kind == N_CTORCALL && m->is_ctor) continue;
        check_stmt(&c, s);
    }
    pop_owner(&c);
}

/* ---------- préparation des classes ---------- */

static void resolve_class(JClass *c) {
    if (c->resolved) return;
    c->resolved = true;
    if (c != cls_object && !c->is_iface) {
        Type *st = c->super_ref ? resolve_tref(c->super_ref, c) : class_type(cls_object);
        if (st->k != T_CLASS || st->cls->is_iface) fatal(c->file, c->line, "superclasse invalide pour %s", c->name);
        c->super = st->cls;
        resolve_class(c->super);
        for (JClass *k = c->super; k; k = k->super)
            if (k == c) fatal(c->file, c->line, "héritage cyclique");
    }
    for (int i = 0; i < c->iface_refs.n; i++) {
        Type *it = resolve_tref(c->iface_refs.v[i], c);
        if (it->k != T_CLASS || !it->cls->is_iface) fatal(c->file, c->line, "%s n'est pas une interface", type_str(it));
        vpush(&c->ifaces, it->cls);
        resolve_class(it->cls);
    }
}

static void desc(Buf *b, Type *t) {
    switch (t->k) {
    case T_BOOL: bput(b, "Z"); break;
    case T_BYTE: bput(b, "B"); break;
    case T_SHORT: bput(b, "S"); break;
    case T_CHAR: bput(b, "C"); break;
    case T_INT: bput(b, "I"); break;
    case T_LONG: bput(b, "J"); break;
    case T_FLOAT: bput(b, "F"); break;
    case T_DOUBLE: bput(b, "D"); break;
    case T_CLASS: bput(b, t->cls->name); break;
    case T_ARRAY: bput(b, "A"); desc(b, t->elem); break;
    default: bput(b, "V");
    }
}

static void assign_selector(Method *m) {
    Buf k = {0}, cn = {0};
    bprintf(&k, "%s(", m->name);
    bprintf(&cn, "SEL_%s_", m->name);
    for (int i = 0; i < m->params.n; i++) {
        bput(&k, i ? "," : "");
        desc(&k, param_type(m, i));
        bput(&cn, "_");
        desc(&cn, param_type(m, i));
    }
    bput(&k, ")");
    const char *key = intern(k.s);
    for (int i = 0; i < sel_keys.n; i++)
        if (sel_keys.v[i] == key) { m->sel = i; return; }
    m->sel = sel_keys.n;
    vpush(&sel_keys, (void *)key);
    vpush(&g_selectors, bdone(&cn));
}

static void build_vtab(JClass *c) {
    if (c->vtab) return;
    c->vtab = xcalloc(g_selectors.n + 1, sizeof(Method *));
    if (c->super) {
        build_vtab(c->super);
        memcpy(c->vtab, c->super->vtab, g_selectors.n * sizeof(Method *));
    }
    for (int i = 0; i < c->methods.n; i++) {
        Method *m = c->methods.v[i];
        if (m->sel >= 0 && !(m->mods & M_ABSTRACT)) c->vtab[m->sel] = m;
    }
}

void sema(void) {
    cls_object = find_class("Object");
    cls_string = find_class("String");
    if (!cls_object || !cls_string) fatal(NULL, 0, "la bibliothèque doit définir Object et String");

    /* vérifie les doublons */
    for (int i = 0; i < g_classes.n; i++)
        for (int j = 0; j < i; j++)
            if (((JClass *)g_classes.v[i])->name == ((JClass *)g_classes.v[j])->name)
                fatal(((JClass *)g_classes.v[i])->file, ((JClass *)g_classes.v[i])->line, "classe définie deux fois: %s", ((JClass *)g_classes.v[i])->name);

    for (int i = 0; i < g_classes.n; i++) resolve_class(g_classes.v[i]);

    /* types des membres, constructeur par défaut, noms C */
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        for (int j = 0; j < c->fields.n; j++) {
            Field *f = c->fields.v[j];
            if (f->name) f->ty = resolve_tref(f->tref, c);
        }
        bool has_ctor = false;
        for (int j = 0; j < c->methods.n; j++) if (((Method *)c->methods.v[j])->is_ctor) has_ctor = true;
        if (!has_ctor && !c->is_iface) {
            Method *m = xcalloc(1, sizeof *m);
            m->name = intern("<init>");
            m->is_ctor = true;
            m->mods = M_PUBLIC;
            m->owner = c;
            m->sel = -1;
            m->body = new_node(N_BLOCK, c->file, c->line);
            vpush(&c->methods, m);
        }
        for (int j = 0; j < c->methods.n; j++) {
            Method *m = c->methods.v[j];
            m->ret = m->ret_ref ? resolve_tref(m->ret_ref, c) : ty_void;
            for (int k = 0; k < m->params.n; k++) {
                Local *l = m->params.v[k];
                l->ty = resolve_tref(l->tref, c);
                l->cname = xsprintf("p_%s", l->name);
            }
            if (m->mods & M_NATIVE) m->cname = xsprintf("N_%s_%s", c->name, m->name);
            else if (m->is_ctor) m->cname = xsprintf("K_%s_%d", c->name, j);
            else m->cname = xsprintf("M_%s_%s_%d", c->name, m->name, j);
            if (!m->body && !(m->mods & (M_NATIVE | M_ABSTRACT)))
                fatal(c->file, m->line, "méthode sans corps: %s.%s", c->name, m->name);
        }
        for (int j = 0; j < c->methods.n; j++)
            for (int k = 0; k < j; k++) {
                Method *a = c->methods.v[j], *b = c->methods.v[k];
                if (a->name == b->name && same_params(a, b)) fatal(c->file, a->line, "méthode définie deux fois: %s", a->name);
                if ((a->mods & M_NATIVE) && (b->mods & M_NATIVE) && a->name == b->name)
                    fatal(c->file, a->line, "méthode native surchargée non supportée: %s", a->name);
            }
    }

    /* sélecteurs : un par signature effacée de méthode d'instance */
    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        for (int j = 0; j < c->methods.n; j++) {
            Method *m = c->methods.v[j];
            if (!m->is_ctor && !(m->mods & (M_STATIC | M_PRIVATE))) assign_selector(m);
        }
    }
    for (int i = 0; i < g_classes.n; i++) build_vtab(g_classes.v[i]);

    for (int i = 0; i < g_classes.n; i++) {
        JClass *c = g_classes.v[i];
        for (int j = 0; j < c->fields.n; j++) check_field_init(c->fields.v[j]);
        for (int j = 0; j < c->methods.n; j++) check_method(c->methods.v[j]);
        /* une classe concrète doit implémenter toutes les méthodes abstraites */
        if (!c->is_iface && !(c->mods & M_ABSTRACT)) {
            for (int k = 0; k < g_classes.n; k++) {
                JClass *s = g_classes.v[k];
                if (!is_subclass(c, s)) continue;
                for (int j = 0; j < s->methods.n; j++) {
                    Method *m = s->methods.v[j];
                    if ((m->mods & M_ABSTRACT) && !c->vtab[m->sel])
                        fatal(c->file, c->line, "%s n'implémente pas %s.%s", c->name, s->name, m->name);
                }
            }
        }
    }
}

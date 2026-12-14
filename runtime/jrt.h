/* Runtime de j2c : modèle objet commun au code généré et aux méthodes natives. */
#ifndef JRT_H
#define JRT_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct jvt; /* table virtuelle, définie par le code généré (sa taille dépend du programme) */

typedef struct jclass {
    const char *name;
    const struct jclass *super;
    const struct jclass *const *ifaces; /* terminé par NULL */
} jclass;

/* en-tête de tout objet */
typedef struct jobj {
    const struct jvt *vt;
    int32_t rc;   /* compteur de références */
    int32_t pad_; /* tableaux : taille d'un élément */
} jobj;

typedef struct jarray {
    jobj h;
    int32_t len;
    int32_t elem_ref; /* 1 si les éléments sont des références à libérer */
    int64_t data[];   /* int64_t pour l'alignement */
} jarray;

struct C_String {
    jobj h;
    int32_t len;
    int32_t hash;
    char chars[]; /* octets, terminés par 0 */
};

/* les littéraux ne sont jamais libérés : leur compteur ne peut pas atteindre 0 */
#define JV_IMMORTAL (1 << 30)

void jv_destroy(jobj *o);

static inline void *jv_retain(void *p) {
    if (p) __atomic_add_fetch(&((jobj *)p)->rc, 1, __ATOMIC_RELAXED);
    return p;
}

static inline void jv_release(void *p) {
    if (p && __atomic_sub_fetch(&((jobj *)p)->rc, 1, __ATOMIC_ACQ_REL) == 0) jv_destroy((jobj *)p);
}

_Noreturn void jv_fail(const char *what);
void jv_check(jarray *a, int32_t i);

#ifdef JV_CHECKS
#define JV_AE(a, T, i) (*({ jarray *_ja = (jarray *)(a); int32_t _ji = (i); jv_check(_ja, _ji); &((T *)_ja->data)[_ji]; }))
#else
#define JV_AE(a, T, i) (((T *)((jarray *)(a))->data)[i])
#endif

/* conversions flottant -> entier selon les règles de Java (saturation, NaN -> 0) */
static inline int32_t jv_f2i(double d) {
    if (d != d) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (int32_t)d;
}

static inline int64_t jv_f2l(double d) {
    if (d != d) return 0;
    if (d >= 9223372036854775807.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)d;
}

/* division entière : Java lève une exception sur /0 et rend MIN sur MIN / -1 */
static inline int32_t jv_div32(int32_t a, int32_t b) {
    if (__builtin_expect(b == 0, 0)) jv_fail("ArithmeticException: / by zero");
    return b == -1 ? (int32_t)(0u - (uint32_t)a) : a / b;
}
static inline int32_t jv_rem32(int32_t a, int32_t b) {
    if (__builtin_expect(b == 0, 0)) jv_fail("ArithmeticException: / by zero");
    return b == -1 ? 0 : a % b;
}
static inline int64_t jv_div64(int64_t a, int64_t b) {
    if (__builtin_expect(b == 0, 0)) jv_fail("ArithmeticException: / by zero");
    return b == -1 ? (int64_t)(0ull - (uint64_t)a) : a / b;
}
static inline int64_t jv_rem64(int64_t a, int64_t b) {
    if (__builtin_expect(b == 0, 0)) jv_fail("ArithmeticException: / by zero");
    return b == -1 ? 0 : a % b;
}

void *jv_alloc(size_t size, const struct jvt *vt);
jarray *jv_newarray(int32_t n, size_t esz, int elem_ref);
jarray *jv_newmulti(int nd, const int32_t *dims, size_t leaf_esz, int leaf_ref);
bool jv_instanceof(jobj *o, const jclass *c);
_Noreturn void jv_throw(jobj *o);

struct C_String *jv_str_lit(const char *s, int32_t n);
struct C_String *jv_concat(struct C_String *a, struct C_String *b); /* consomme a et b */
struct C_String *jv_str_int(int32_t v);
struct C_String *jv_str_long(int64_t v);
struct C_String *jv_str_char(uint16_t v);
struct C_String *jv_str_bool(bool v);
struct C_String *jv_str_float(float v);
struct C_String *jv_str_double(double v);
struct C_String *jv_str_obj(jobj *o);

void jv_init(int argc, char **argv);
jarray *jv_args(int argc, char **argv);
_Noreturn void jv_main_exit(void);

#endif

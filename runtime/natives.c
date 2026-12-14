/* Méthodes natives de la bibliothèque et fonctions du runtime.
 * Ce fichier est inclus dans le C généré, après les définitions de structures :
 * il peut donc utiliser struct C_PrintStream, SEL_toString_, vt_String, etc. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

/* ---------- objets et tableaux ---------- */

void jv_fail(const char *what) {
    fprintf(stderr, "Exception in thread \"main\" java.lang.%s\n", what);
    exit(1);
}

void jv_destroy(jobj *o) {
    ((void (*)(jobj *))o->vt->dtor)(o);
    free(o);
}

void *jv_alloc(size_t size, const struct jvt *vt) {
    jobj *o = calloc(1, size);
    if (!o) jv_fail("OutOfMemoryError");
    o->vt = vt;
    o->rc = 1;
    return o;
}

void jv_check(jarray *a, int32_t i) {
    if (!a) jv_fail("NullPointerException");
    if (i < 0 || i >= a->len) {
        fprintf(stderr, "Exception: java.lang.ArrayIndexOutOfBoundsException: Index %d out of bounds for length %d\n", i, a->len);
        exit(1);
    }
}

jarray *jv_newarray(int32_t n, size_t esz, int elem_ref) {
    if (n < 0) jv_fail("NegativeArraySizeException");
    jarray *a = jv_alloc(sizeof(jarray) + (size_t)n * esz, &vt_array);
    a->len = n;
    a->elem_ref = elem_ref;
    a->h.pad_ = (int32_t)esz;
    return a;
}

jarray *jv_newmulti(int nd, const int32_t *dims, size_t leaf_esz, int leaf_ref) {
    if (nd == 1) return jv_newarray(dims[0], leaf_esz, leaf_ref);
    jarray *a = jv_newarray(dims[0], sizeof(void *), 1);
    for (int32_t i = 0; i < dims[0]; i++) JV_AE(a, jarray *, i) = jv_newmulti(nd - 1, dims + 1, leaf_esz, leaf_ref);
    return a;
}

static void D_array(jobj *o) {
    jarray *a = (jarray *)o;
    if (a->elem_ref)
        for (int32_t i = 0; i < a->len; i++) jv_release(JV_AE(a, jobj *, i));
}

static bool class_is(const jclass *k, const jclass *c) {
    for (; k; k = k->super) {
        if (k == c) return true;
        for (const jclass *const *i = k->ifaces; *i; i++)
            if (class_is(*i, c)) return true;
    }
    return false;
}

bool jv_instanceof(jobj *o, const jclass *c) { return o && class_is(o->vt->cls, c); }

void jv_throw(jobj *o) {
    fprintf(stderr, "Exception in thread \"main\" %s\n", o ? o->vt->cls->name : "NullPointerException");
    exit(1);
}

/* ---------- chaînes ---------- */

static struct C_String *str_new(const char *s, int32_t n) {
    struct C_String *r = jv_alloc(sizeof(struct C_String) + n + 1, &vt_String);
    r->len = n;
    memcpy(r->chars, s, n);
    return r;
}

struct C_String *jv_str_lit(const char *s, int32_t n) {
    struct C_String *r = str_new(s, n);
    r->h.rc = JV_IMMORTAL;
    return r;
}

struct C_String *jv_concat(struct C_String *a, struct C_String *b) {
    int32_t na = a ? a->len : 4, nb = b ? b->len : 4;
    struct C_String *r = jv_alloc(sizeof(struct C_String) + na + nb + 1, &vt_String);
    r->len = na + nb;
    memcpy(r->chars, a ? a->chars : "null", na);
    memcpy(r->chars + na, b ? b->chars : "null", nb);
    jv_release(a);
    jv_release(b);
    return r;
}

static struct C_String *str_fmt(const char *fmt, ...) {
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return str_new(buf, n);
}

struct C_String *jv_str_int(int32_t v) { return str_fmt("%d", v); }
struct C_String *jv_str_long(int64_t v) { return str_fmt("%lld", (long long)v); }
struct C_String *jv_str_bool(bool v) { return str_fmt("%s", v ? "true" : "false"); }

struct C_String *jv_str_char(uint16_t c) {
    char b[3];
    if (c < 0x80) { b[0] = c; return str_new(b, 1); }
    if (c < 0x800) { b[0] = 0xC0 | c >> 6; b[1] = 0x80 | (c & 63); return str_new(b, 2); }
    b[0] = 0xE0 | c >> 12; b[1] = 0x80 | (c >> 6 & 63); b[2] = 0x80 | (c & 63);
    return str_new(b, 3);
}

/* Float.toString / Double.toString : plus courte écriture qui relit la même valeur,
 * en notation décimale si 1e-3 <= |v| < 1e7, sinon "1.5E10". */
static struct C_String *str_real(double v, bool is_float) {
    if (v != v) return str_fmt("NaN");
    if (isinf(v)) return str_fmt(v > 0 ? "Infinity" : "-Infinity");
    if (v == 0) return str_fmt(signbit(v) ? "-0.0" : "0.0");
    char e[64];
    int maxp = is_float ? 9 : 17;
    for (int p = 1; p <= maxp; p++) {
        snprintf(e, sizeof e, "%.*e", p - 1, v);
        if (is_float ? strtof(e, NULL) == (float)v : strtod(e, NULL) == v) break;
    }
    /* e = "-d.ddde+XX" */
    bool neg = e[0] == '-';
    char digits[32];
    int nd = 0;
    char *p = e + neg;
    for (; *p && *p != 'e'; p++) if (*p != '.') digits[nd++] = *p;
    int exp = atoi(p + 1);
    while (nd > 1 && digits[nd - 1] == '0') nd--;
    digits[nd] = 0;
    char out[64];
    int o = 0;
    if (neg) out[o++] = '-';
    double a = fabs(v);
    if (a >= 1e-3 && a < 1e7) {
        if (exp < 0) {
            out[o++] = '0';
            out[o++] = '.';
            for (int i = -1; i > exp; i--) out[o++] = '0';
            for (int i = 0; i < nd; i++) out[o++] = digits[i];
        } else {
            for (int i = 0; i <= exp; i++) out[o++] = i < nd ? digits[i] : '0';
            out[o++] = '.';
            if (nd > exp + 1) for (int i = exp + 1; i < nd; i++) out[o++] = digits[i];
            else out[o++] = '0';
        }
    } else {
        out[o++] = digits[0];
        out[o++] = '.';
        if (nd > 1) for (int i = 1; i < nd; i++) out[o++] = digits[i];
        else out[o++] = '0';
        o += sprintf(out + o, "E%d", exp);
    }
    return str_new(out, o);
}

struct C_String *jv_str_float(float v) { return str_real(v, true); }
struct C_String *jv_str_double(double v) { return str_real(v, false); }

struct C_String *jv_str_obj(jobj *o) {
    if (!o) return str_fmt("null");
    struct C_String *s = ((struct C_String * (*)(jobj *)) o->vt->tab[SEL_toString_])(o);
    return s ? s : str_fmt("null");
}

int32_t N_Object_hashCode(jobj *this_) { return (int32_t)((uintptr_t)this_ >> 4); }

struct C_String *N_Object_toString(jobj *this_) {
    return str_fmt("%s@%x", this_->vt->cls->name, (unsigned)N_Object_hashCode(this_));
}

int32_t N_String_length(struct C_String *this_) { return this_->len; }

uint16_t N_String_charAt(struct C_String *this_, int32_t i) {
    if (i < 0 || i >= this_->len) jv_fail("StringIndexOutOfBoundsException");
    return (unsigned char)this_->chars[i];
}

bool N_String_equals(struct C_String *this_, jobj *o) {
    if (!o || o->vt != &vt_String) return false;
    struct C_String *s = (struct C_String *)o;
    return s->len == this_->len && memcmp(s->chars, this_->chars, s->len) == 0;
}

int32_t N_String_hashCode(struct C_String *this_) {
    uint32_t h = 0;
    for (int32_t i = 0; i < this_->len; i++) h = 31 * h + (unsigned char)this_->chars[i];
    return (int32_t)h;
}

struct C_String *N_String_substring(struct C_String *this_, int32_t a, int32_t b) {
    if (a < 0 || b > this_->len || a > b) jv_fail("StringIndexOutOfBoundsException");
    return str_new(this_->chars + a, b - a);
}

struct C_String *N_Integer_toHexString(int32_t v) { return str_fmt("%x", (unsigned)v); }

/* ---------- java.lang.Math ---------- */

double N_Math_sin(double a) { return sin(a); }
double N_Math_cos(double a) { return cos(a); }
double N_Math_tan(double a) { return tan(a); }
double N_Math_sqrt(double a) { return sqrt(a); }
double N_Math_pow(double a, double b) { return pow(a, b); }
double N_Math_floor(double a) { return floor(a); }
double N_Math_ceil(double a) { return ceil(a); }
double N_Math_atan2(double y, double x) { return atan2(y, x); }
double N_Math_exp(double a) { return exp(a); }
double N_Math_log(double a) { return log(a); }

/* ---------- System, Runtime, PrintStream ---------- */

static int64_t clock_ms(clockid_t id, int64_t div) {
    struct timespec ts;
    clock_gettime(id, &ts);
    return (int64_t)ts.tv_sec * (1000000000 / div) + ts.tv_nsec / div;
}

int64_t N_System_currentTimeMillis(void) { return clock_ms(CLOCK_REALTIME, 1000000); }
int64_t N_System_nanoTime(void) { return clock_ms(CLOCK_MONOTONIC, 1); }

void N_System_arraycopy(jobj *src, int32_t sp, jobj *dst, int32_t dp, int32_t n) {
    jarray *s = (jarray *)src, *d = (jarray *)dst;
    if (!s || !d) jv_fail("NullPointerException");
    if (n < 0 || sp < 0 || dp < 0 || sp + n > s->len || dp + n > d->len) jv_fail("ArrayIndexOutOfBoundsException");
    if (s->elem_ref != d->elem_ref) jv_fail("ArrayStoreException");
    if (!d->elem_ref) {
        if (s->h.pad_ != d->h.pad_) jv_fail("ArrayStoreException");
        size_t esz = (size_t)s->h.pad_;
        memmove((char *)d->data + (size_t)dp * esz, (char *)s->data + (size_t)sp * esz, (size_t)n * esz);
        return;
    }
    jobj **tmp = malloc(sizeof(jobj *) * (n ? n : 1));
    for (int32_t i = 0; i < n; i++) tmp[i] = jv_retain(JV_AE(s, jobj *, sp + i));
    for (int32_t i = 0; i < n; i++) {
        jobj *old = JV_AE(d, jobj *, dp + i);
        JV_AE(d, jobj *, dp + i) = tmp[i];
        jv_release(old);
    }
    free(tmp);
}

void N_System_exit(int32_t status) { exit(status); }

int32_t N_Runtime_availableProcessors(struct C_Runtime *this_) {
    (void)this_;
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int32_t)n : 1;
}

void N_PrintStream_write(struct C_PrintStream *this_, struct C_String *s) {
    const char *p = s ? s->chars : "null";
    size_t n = s ? (size_t)s->len : 4;
    while (n) {
        ssize_t w = write(this_->f_PrintStream_fd, p, n);
        if (w <= 0) { if (errno == EINTR) continue; return; }
        p += w;
        n -= w;
    }
}

/* ---------- Thread ---------- */

static void *thread_main(void *arg) {
    jobj *t = arg;
    ((void (*)(jobj *))t->vt->tab[SEL_run_])(t);
    jv_release(t);
    return NULL;
}

void N_Thread_start(struct C_Thread *this_) {
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    jv_retain(this_); /* le thread garde une référence sur son objet */
    if (pthread_create(&th, &at, thread_main, this_) != 0) jv_fail("InternalError: pthread_create");
    pthread_attr_destroy(&at);
}

void N_Thread_sleep(int64_t ms) {
    if (ms < 0) jv_fail("IllegalArgumentException: timeout value is negative");
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000 };
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
}

/* ponytail: un seul verrou global (récursif) pour les collections partagées entre threads */
static pthread_mutex_t global_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
void N_Lock_enter(void) { pthread_mutex_lock(&global_lock); }
void N_Lock_exit(void) { pthread_mutex_unlock(&global_lock); }

/* ---------- démarrage ---------- */

void jv_init(int argc, char **argv) {
    (void)argc;
    (void)argv;
    signal(SIGPIPE, SIG_IGN);
}

jarray *jv_args(int argc, char **argv) {
    jarray *a = jv_newarray(argc > 0 ? argc - 1 : 0, sizeof(void *), 1);
    for (int i = 1; i < argc; i++) JV_AE(a, struct C_String *, i - 1) = str_new(argv[i], (int32_t)strlen(argv[i]));
    return a;
}

void jv_main_exit(void) {
    /* comme la JVM : le processus se termine quand le dernier thread s'arrête */
    pthread_exit(NULL);
}

#include "x11.c"

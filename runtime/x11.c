/* Client X11 minimal qui parle directement le protocole sur un socket Unix (sans libX11).
 *
 * Deux connexions au serveur :
 *  - "ev"  : crée la fenêtre et reçoit les événements (lue uniquement par le thread d'événements) ;
 *  - "req" : PutImage, QueryPointer, WarpPointer, curseur (thread principal, protégée par un mutex).
 * Ainsi chaque connexion n'a qu'un seul lecteur et les réponses ne se mélangent pas aux événements.
 *
 * Mode sans affichage : J2C_DUMP=fichier.ppm écrit l'image numéro J2C_DUMP_FRAME (30 par défaut)
 * puis quitte. Utile pour les tests automatiques. */
#include <stddef.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/un.h>

typedef struct {
    int fd;
    uint32_t id_base, id_inc, next_id;
    uint32_t root;
    uint8_t root_depth;
    uint32_t max_req_bytes;
    uint8_t min_kc, max_kc;
} XConn;

static XConn xev, xreq;
static pthread_mutex_t xlock = PTHREAD_MUTEX_INITIALIZER;
static bool x_open, x_cursor_hidden;
static uint32_t x_win, x_gc, x_cursor;
static uint32_t a_protocols, a_delete, a_net_name, a_utf8;
static uint32_t keysyms[256];
static int x_w, x_h;

static const char *dump_path;
static int dump_frame = 30, frame_no;

static _Noreturn void xdie(const char *msg) {
    fprintf(stderr, "j2c runtime: X11: %s\n", msg);
    exit(1);
}

static void xwrite(XConn *c, const void *buf, size_t n) {
    const char *p = buf;
    while (n) {
        ssize_t w = write(c->fd, p, n);
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; xdie("écriture impossible (serveur fermé ?)"); }
        p += w;
        n -= w;
    }
}

static void xread(XConn *c, void *buf, size_t n) {
    char *p = buf;
    while (n) {
        ssize_t r = read(c->fd, p, n);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; if (r == 0) exit(0); xdie("lecture impossible"); }
        p += r;
        n -= r;
    }
}

static uint16_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* construction de requêtes (petit-boutiste, mots de 4 octets) */
typedef struct { uint8_t b[512]; int n; } Req;
static void r8(Req *r, uint32_t v) { r->b[r->n++] = v; }
static void r16(Req *r, uint32_t v) { r8(r, v & 255); r8(r, v >> 8 & 255); }
static void r32(Req *r, uint32_t v) { r16(r, v & 0xffff); r16(r, v >> 16); }
static void rbytes(Req *r, const void *p, int n) {
    memcpy(r->b + r->n, p, n);
    r->n += n;
    while (r->n & 3) r->b[r->n++] = 0;
}
static void rbegin(Req *r, uint8_t op, uint8_t data) { r->n = 0; r8(r, op); r8(r, data); r16(r, 0); }
static void rsend(XConn *c, Req *r) {
    r->b[2] = (r->n / 4) & 255;
    r->b[3] = (r->n / 4) >> 8;
    xwrite(c, r->b, r->n);
}

static uint32_t xnewid(XConn *c) { return c->id_base | (c->next_id++ * c->id_inc); }

/* lit jusqu'à la prochaine réponse ; ignore événements et erreurs (signalées) */
static uint8_t *xreply(XConn *c, uint8_t head[32]) {
    for (;;) {
        xread(c, head, 32);
        if (head[0] == 1) {
            uint32_t extra = rd32(head + 4) * 4;
            uint8_t *data = malloc(32 + extra);
            memcpy(data, head, 32);
            if (extra) xread(c, data + 32, extra);
            return data;
        }
        if (head[0] == 0) fprintf(stderr, "j2c runtime: X11: erreur %d (requête %d)\n", head[1], head[10]);
        if ((head[0] & 0x7f) == 35) { /* GenericEvent : longueur variable */
            uint32_t extra = rd32(head + 4) * 4;
            uint8_t *skip = malloc(extra + 1);
            xread(c, skip, extra);
            free(skip);
        }
    }
}

/* lit $XAUTHORITY (ou ~/.Xauthority) pour trouver un cookie MIT-MAGIC-COOKIE-1 */
static bool xauth(int dpy, uint8_t *cookie) {
    const char *path = getenv("XAUTHORITY");
    char buf[512];
    if (!path) {
        const char *home = getenv("HOME");
        if (!home) return false;
        snprintf(buf, sizeof buf, "%s/.Xauthority", home);
        path = buf;
    }
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char want[16];
    snprintf(want, sizeof want, "%d", dpy);
    bool found = false;
    for (;;) {
        uint8_t h[2];
        char fields[4][256];
        int len[4];
        if (fread(h, 1, 2, f) != 2) break;
        bool ok = true;
        for (int i = 0; i < 4 && ok; i++) {
            uint8_t l[2];
            if (fread(l, 1, 2, f) != 2) { ok = false; break; }
            len[i] = l[0] << 8 | l[1];
            if (len[i] > 255 || fread(fields[i], 1, len[i], f) != (size_t)len[i]) ok = false;
            else fields[i][len[i]] = 0;
        }
        if (!ok) break;
        bool num_ok = len[1] == 0 || strcmp(fields[1], want) == 0;
        if (num_ok && strcmp(fields[2], "MIT-MAGIC-COOKIE-1") == 0 && len[3] == 16) {
            memcpy(cookie, fields[3], 16);
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
}

static void xconnect(XConn *c) {
    const char *d = getenv("DISPLAY");
    if (!d) xdie("DISPLAY non défini");
    const char *colon = strrchr(d, ':');
    if (!colon) xdie("DISPLAY invalide");
    int dpy = atoi(colon + 1);

    c->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof sa.sun_path, "/tmp/.X11-unix/X%d", dpy);
    if (connect(c->fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        /* socket abstrait (Linux) */
        memset(sa.sun_path, 0, sizeof sa.sun_path);
        int n = snprintf(sa.sun_path + 1, sizeof sa.sun_path - 1, "/tmp/.X11-unix/X%d", dpy);
        if (connect(c->fd, (struct sockaddr *)&sa, offsetof(struct sockaddr_un, sun_path) + 1 + n) < 0)
            xdie("connexion au serveur impossible");
    }

    uint8_t cookie[16];
    bool auth = xauth(dpy, cookie);
    Req r = { .n = 0 };
    r8(&r, 'l'); r8(&r, 0); r16(&r, 11); r16(&r, 0);
    r16(&r, auth ? 18 : 0); r16(&r, auth ? 16 : 0); r16(&r, 0);
    if (auth) { rbytes(&r, "MIT-MAGIC-COOKIE-1", 18); rbytes(&r, cookie, 16); }
    xwrite(c, r.b, r.n);

    uint8_t h[8];
    xread(c, h, 8);
    uint32_t extra = rd16(h + 6) * 4;
    uint8_t *s = malloc(extra);
    xread(c, s, extra);
    if (h[0] != 1) {
        fprintf(stderr, "j2c runtime: X11: connexion refusée: %.*s\n", h[1], (char *)s);
        exit(1);
    }
    c->id_base = rd32(s + 4);
    uint32_t mask = rd32(s + 8);
    c->id_inc = mask & -mask;
    c->next_id = 1;
    uint16_t vlen = rd16(s + 16);
    c->max_req_bytes = rd16(s + 18) * 4;
    uint8_t nformats = s[21];
    c->min_kc = s[26];
    c->max_kc = s[27];
    const uint8_t *scr = s + 32 + ((vlen + 3) & ~3) + 8 * nformats;
    c->root = rd32(scr);
    c->root_depth = scr[38];
    const uint8_t *fmt = s + 32 + ((vlen + 3) & ~3);
    bool ok = false;
    for (int i = 0; i < nformats; i++)
        if (fmt[i * 8] == c->root_depth && fmt[i * 8 + 1] == 32) ok = true;
    if (c->root_depth != 24 || !ok) xdie("il faut un écran 24 bits en 32 bits par pixel");
    free(s);
}

static uint32_t xatom(XConn *c, const char *name) {
    Req r;
    rbegin(&r, 16, 0);
    r16(&r, strlen(name)); r16(&r, 0);
    rbytes(&r, name, strlen(name));
    rsend(c, &r);
    uint8_t h[32];
    uint8_t *rep = xreply(c, h);
    uint32_t a = rd32(rep + 8);
    free(rep);
    return a;
}

static void xprop(XConn *c, uint32_t prop, uint32_t type, int format, const void *data, int n) {
    Req r;
    rbegin(&r, 18, 0); /* ChangeProperty, Replace */
    r32(&r, x_win); r32(&r, prop); r32(&r, type);
    r8(&r, format); r8(&r, 0); r16(&r, 0);
    r32(&r, n);
    rbytes(&r, data, n * format / 8);
    rsend(c, &r);
}

static void xtitle(XConn *c, struct C_String *t) {
    int n = t->len > 400 ? 400 : t->len;
    xprop(c, 39 /* WM_NAME */, 31 /* STRING */, 8, t->chars, n);
    xprop(c, a_net_name, a_utf8, 8, t->chars, n);
}

static void xcursor_apply(void) {
    Req r;
    rbegin(&r, 2, 0); /* ChangeWindowAttributes, CWCursor */
    r32(&r, x_win); r32(&r, 0x4000); r32(&r, x_cursor_hidden ? x_cursor : 0);
    rsend(&xreq, &r);
}

void N_X11_open(int32_t w, int32_t h, struct C_String *title) {
    x_w = w;
    x_h = h;
    dump_path = getenv("J2C_DUMP");
    if (dump_path) {
        const char *f = getenv("J2C_DUMP_FRAME");
        if (f) dump_frame = atoi(f);
        return;
    }
    xconnect(&xev);
    xconnect(&xreq);
    a_protocols = xatom(&xev, "WM_PROTOCOLS");
    a_delete = xatom(&xev, "WM_DELETE_WINDOW");
    a_net_name = xatom(&xev, "_NET_WM_NAME");
    a_utf8 = xatom(&xev, "UTF8_STRING");

    Req r;
    int count = xev.max_kc - xev.min_kc + 1;
    rbegin(&r, 101, 0); /* GetKeyboardMapping */
    r8(&r, xev.min_kc); r8(&r, count); r16(&r, 0);
    rsend(&xev, &r);
    uint8_t hd[32];
    uint8_t *km = xreply(&xev, hd);
    int per = km[1];
    for (int i = 0; i < count && xev.min_kc + i < 256; i++) keysyms[xev.min_kc + i] = rd32(km + 32 + 4 * i * per);
    free(km);

    x_win = xnewid(&xev);
    rbegin(&r, 1, 0); /* CreateWindow, profondeur héritée */
    r32(&r, x_win); r32(&r, xev.root);
    r16(&r, 0); r16(&r, 0); r16(&r, w); r16(&r, h); r16(&r, 0);
    r16(&r, 1); r32(&r, 0);
    r32(&r, 0x2 | 0x800); /* CWBackPixel | CWEventMask */
    r32(&r, 0);
    /* KeyPress KeyRelease ButtonPress ButtonRelease Enter Leave Motion Exposure StructureNotify FocusChange */
    r32(&r, 0x1 | 0x2 | 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x8000 | 0x20000 | 0x200000);
    rsend(&xev, &r);

    xtitle(&xev, title);
    xprop(&xev, a_protocols, 4 /* ATOM */, 32, &a_delete, 1);
    uint32_t hints[18] = { (1 << 4) | (1 << 5), 0, 0, 0, 0, w, h, w, h };
    xprop(&xev, 40 /* WM_NORMAL_HINTS */, 41 /* WM_SIZE_HINTS */, 32, hints, 18);

    rbegin(&r, 8, 0); /* MapWindow */
    r32(&r, x_win);
    rsend(&xev, &r);

    /* aller-retour : la fenêtre existe avant que l'autre connexion s'en serve */
    rbegin(&r, 43, 0); /* GetInputFocus */
    rsend(&xev, &r);
    free(xreply(&xev, hd));

    pthread_mutex_lock(&xlock);
    x_gc = xnewid(&xreq);
    rbegin(&r, 55, 0); /* CreateGC */
    r32(&r, x_gc); r32(&r, x_win); r32(&r, 0);
    rsend(&xreq, &r);

    /* curseur invisible : pixmap 1x1 de profondeur 1, effacé, utilisé comme source et masque */
    uint32_t pm = xnewid(&xreq), gc2 = xnewid(&xreq);
    x_cursor = xnewid(&xreq);
    rbegin(&r, 53, 1); /* CreatePixmap */
    r32(&r, pm); r32(&r, x_win); r16(&r, 1); r16(&r, 1);
    rsend(&xreq, &r);
    rbegin(&r, 55, 0);
    r32(&r, gc2); r32(&r, pm); r32(&r, 0x4); r32(&r, 0); /* GCForeground = 0 */
    rsend(&xreq, &r);
    rbegin(&r, 70, 0); /* PolyFillRectangle */
    r32(&r, pm); r32(&r, gc2); r16(&r, 0); r16(&r, 0); r16(&r, 1); r16(&r, 1);
    rsend(&xreq, &r);
    rbegin(&r, 93, 0); /* CreateCursor */
    r32(&r, x_cursor); r32(&r, pm); r32(&r, pm);
    for (int i = 0; i < 6; i++) r16(&r, 0);
    r16(&r, 0); r16(&r, 0);
    rsend(&xreq, &r);
    x_open = true;
    xcursor_apply();
    pthread_mutex_unlock(&xlock);
}

void N_X11_setTitle(struct C_String *t) {
    if (!x_open) return;
    pthread_mutex_lock(&xlock);
    xtitle(&xreq, t);
    pthread_mutex_unlock(&xlock);
}

static void dump_ppm(jarray *px, int w, int h) {
    FILE *f = fopen(dump_path, "wb");
    if (!f) xdie("J2C_DUMP: écriture impossible");
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        uint32_t c = JV_AE(px, uint32_t, i);
        uint8_t rgb[3] = { c >> 16, c >> 8, c };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static int64_t stat_put_ns, stat_last_ns;
static int stat_frames = -1;

/* J2C_STATS=1 : affiche toutes les 100 images le temps par image et la part passée dans PutImage */
static void stats(int64_t put_ns) {
    if (stat_frames < 0) stat_frames = getenv("J2C_STATS") ? 0 : -2;
    if (stat_frames == -2) return;
    int64_t now = N_System_nanoTime();
    if (stat_frames == 0) stat_last_ns = now;
    stat_put_ns += put_ns;
    if (++stat_frames == 101) {
        fprintf(stderr, "j2c stats: %.1f ms/image, dont %.1f ms dans PutImage\n",
                (now - stat_last_ns) / 100e6, stat_put_ns / 101e6);
        stat_frames = 0;
        stat_put_ns = 0;
    }
}

void N_X11_putImage(jarray *px, int32_t w, int32_t h) {
    int64_t t0 = N_System_nanoTime();
    if (dump_path) {
        stats(0);
        if (++frame_no == dump_frame) {
            dump_ppm(px, w, h);
            exit(0);
        }
        return;
    }
    if (!x_open) return;
    pthread_mutex_lock(&xlock);
    int rows = (xreq.max_req_bytes - 24) / (w * 4);
    if (rows < 1) rows = 1;
    for (int y = 0; y < h; y += rows) {
        int n = h - y < rows ? h - y : rows;
        Req r;
        rbegin(&r, 72, 2); /* PutImage, ZPixmap */
        r32(&r, x_win); r32(&r, x_gc);
        r16(&r, w); r16(&r, n); r16(&r, 0); r16(&r, y);
        r8(&r, 0); r8(&r, 24); r16(&r, 0);
        uint32_t words = (24 + (uint32_t)w * n * 4) / 4;
        r.b[2] = words & 255;
        r.b[3] = words >> 8;
        struct iovec iov[2] = { { r.b, 24 }, { (char *)px->data + (size_t)y * w * 4, (size_t)w * n * 4 } };
        size_t total = iov[0].iov_len + iov[1].iov_len;
        while (total) {
            ssize_t k = writev(xreq.fd, iov, 2);
            if (k <= 0) { if (k < 0 && errno == EINTR) continue; xdie("écriture impossible"); }
            total -= k;
            for (int i = 0; i < 2 && k; i++) {
                size_t m = (size_t)k < iov[i].iov_len ? (size_t)k : iov[i].iov_len;
                iov[i].iov_base = (char *)iov[i].iov_base + m;
                iov[i].iov_len -= m;
                k -= m;
            }
        }
    }
    pthread_mutex_unlock(&xlock);
    stats(N_System_nanoTime() - t0);
}

static int vk_from_keysym(uint32_t ks) {
    if (ks >= 'a' && ks <= 'z') return ks - 32;
    if ((ks >= 'A' && ks <= 'Z') || (ks >= '0' && ks <= '9')) return ks;
    switch (ks) {
    case 0xff1b: return 27;             /* Escape */
    case 0xff0d: return 10;             /* Return */
    case 0xff09: return 9;              /* Tab */
    case 0xff08: return 8;              /* BackSpace */
    case 0xffe1: case 0xffe2: return 16; /* Shift */
    case 0xffe3: case 0xffe4: return 17; /* Control */
    case 0xffe9: case 0xffea: return 18; /* Alt */
    case 0xff51: return 37;             /* flèches */
    case 0xff52: return 38;
    case 0xff53: return 39;
    case 0xff54: return 40;
    }
    return ks < 0x100 ? (int)ks : 0;
}

/* ev[0] : 1 touche enfoncée, 2 relâchée, 3 bouton enfoncé, 4 relâché, 5 mouvement,
 *         6 entrée, 7 sortie, 8 focus gagné, 9 perdu, 10 molette, 11 fermeture
 * ev[1] : code de touche Java / bouton / crans de molette ; ev[2], ev[3] : position */
void N_X11_nextEvent(jarray *ev) {
    int32_t *out = (int32_t *)ev->data;
    if (!x_open) {
        for (;;) pause(); /* sans affichage : aucun événement */
    }
    for (;;) {
        uint8_t e[32];
        xread(&xev, e, 32);
        int code = e[0] & 0x7f;
        int x = (int16_t)rd16(e + 24), y = (int16_t)rd16(e + 26);
        memset(out, 0, 4 * sizeof(int32_t));
        out[2] = x;
        out[3] = y;
        switch (code) {
        case 0:
            fprintf(stderr, "j2c runtime: X11: erreur %d (requête %d)\n", e[1], e[10]);
            continue;
        case 1: {
            uint32_t extra = rd32(e + 4) * 4;
            uint8_t *skip = malloc(extra + 1);
            xread(&xev, skip, extra);
            free(skip);
            continue;
        }
        case 2:
        case 3: {
            int vk = vk_from_keysym(keysyms[e[1]]);
            if (!vk) continue;
            out[0] = code == 2 ? 1 : 2;
            out[1] = vk;
            return;
        }
        case 4:
            if (e[1] == 4 || e[1] == 5) { out[0] = 10; out[1] = e[1] == 4 ? -3 : 3; return; }
            if (e[1] > 5) continue;
            out[0] = 3;
            out[1] = e[1];
            return;
        case 5:
            if (e[1] >= 4) continue;
            out[0] = 4;
            out[1] = e[1];
            return;
        case 6: out[0] = 5; return;
        case 7: out[0] = 6; return;
        case 8: out[0] = 7; return;
        case 9:
        case 10:
            if (e[8] == 1 || e[8] == 2) continue; /* focus dû à une capture du pointeur */
            out[0] = code == 9 ? 8 : 9;
            return;
        case 33:
            if (rd32(e + 12) == a_delete) { out[0] = 11; return; }
            continue;
        case 35: {
            uint32_t extra = rd32(e + 4) * 4;
            uint8_t *skip = malloc(extra + 1);
            xread(&xev, skip, extra);
            free(skip);
            continue;
        }
        default:
            continue;
        }
    }
}

void N_X11_warpPointer(int32_t x, int32_t y) {
    if (!x_open) return;
    pthread_mutex_lock(&xlock);
    Req r;
    rbegin(&r, 41, 0); /* WarpPointer */
    r32(&r, 0); r32(&r, x_win);
    r16(&r, 0); r16(&r, 0); r16(&r, 0); r16(&r, 0);
    r16(&r, x); r16(&r, y);
    rsend(&xreq, &r);
    pthread_mutex_unlock(&xlock);
}

void N_X11_queryPointer(jarray *out) {
    int32_t *o = (int32_t *)out->data;
    if (!x_open) { o[0] = x_w / 2; o[1] = x_h / 2; return; }
    pthread_mutex_lock(&xlock);
    Req r;
    rbegin(&r, 38, 0); /* QueryPointer */
    r32(&r, x_win);
    rsend(&xreq, &r);
    uint8_t h[32];
    uint8_t *rep = xreply(&xreq, h);
    o[0] = (int16_t)rd16(rep + 20);
    o[1] = (int16_t)rd16(rep + 22);
    free(rep);
    pthread_mutex_unlock(&xlock);
}

void N_X11_setCursorHidden(bool hidden) {
    x_cursor_hidden = hidden;
    if (!x_open) return;
    pthread_mutex_lock(&xlock);
    xcursor_apply();
    pthread_mutex_unlock(&xlock);
}

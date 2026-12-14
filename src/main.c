/* Pilote du compilateur : lit la bibliothèque et les sources, enchaîne les phases,
 * écrit le C puis appelle gcc pour produire l'exécutable. */
#define _GNU_SOURCE
#include "j2c.h"
#include <dirent.h>
#include <libgen.h>
#include <limits.h>
#include <sys/wait.h>
#include <unistd.h>

static void usage(void) {
    fprintf(stderr,
            "usage: j2c [options] fichier.java...\n"
            "  -o FICHIER   nom de l'exécutable (défaut: a.out)\n"
            "  -S           écrire seulement le C (dans FICHIER, défaut: stdout)\n"
            "  -k           garder le C généré (FICHIER.c)\n"
            "  -g           compiler sans optimisation, avec symboles de débogage\n"
            "  --checks     vérifier les indices de tableau à l'exécution\n"
            "  -v           afficher la commande gcc\n");
    exit(2);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void load(const char *path, bool is_lib) {
    char *src = read_file(path);
    if (!src) fatal(NULL, 0, "lecture impossible: %s", path);
    parse_file(intern(path), lex(intern(path), src), is_lib, &g_classes);
}

static void load_lib(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) fatal(NULL, 0, "bibliothèque introuvable: %s (définir J2C_HOME)", dir);
    Vec files = {0};
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n > 5 && strcmp(e->d_name + n - 5, ".java") == 0) vpush(&files, xsprintf("%s/%s", dir, e->d_name));
    }
    closedir(d);
    /* ordre stable : les initialisations statiques suivent l'ordre des fichiers */
    qsort(files.v, files.n, sizeof(void *), cmp_str);
    for (int i = 0; i < files.n; i++) load(files.v[i], true);
}

static const char *home_dir(void) {
    const char *h = getenv("J2C_HOME");
    if (h) return h;
    static char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return ".";
    buf[n] = 0;
    return dirname(buf);
}

int main(int argc, char **argv) {
    const char *out = NULL;
    bool only_c = false, keep = false, debug = false, checks = false, verbose = false;
    Vec inputs = {0};
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-o") == 0 && i + 1 < argc) out = argv[++i];
        else if (strcmp(a, "-S") == 0) only_c = true;
        else if (strcmp(a, "-k") == 0) keep = true;
        else if (strcmp(a, "-g") == 0) debug = true;
        else if (strcmp(a, "--checks") == 0) checks = true;
        else if (strcmp(a, "-v") == 0) verbose = true;
        else if (a[0] == '-') usage();
        else vpush(&inputs, (void *)a);
    }
    if (!inputs.n) usage();

    const char *home = xstrdup(home_dir());
    load_lib(xsprintf("%s/lib", home));
    int first_user = g_classes.n;
    for (int i = 0; i < inputs.n; i++) load(inputs.v[i], false);

    sema();

    JClass *main_cls = NULL;
    for (int i = first_user; i < g_classes.n && !main_cls; i++) {
        JClass *c = g_classes.v[i];
        for (int j = 0; j < c->methods.n; j++) {
            Method *m = c->methods.v[j];
            if (m->name == intern("main") && (m->mods & M_STATIC)) { main_cls = c; break; }
        }
    }
    if (!main_cls) fatal(NULL, 0, "aucune classe avec une méthode main");

    char *code = codegen(main_cls);

    if (only_c) {
        FILE *f = out ? fopen(out, "w") : stdout;
        if (!f) fatal(NULL, 0, "écriture impossible: %s", out);
        fputs(code, f);
        if (out) fclose(f);
        return 0;
    }

    if (!out) out = "a.out";
    char *cfile = keep ? xsprintf("%s.c", out) : xsprintf("/tmp/j2c-%d.c", (int)getpid());
    FILE *f = fopen(cfile, "w");
    if (!f) fatal(NULL, 0, "écriture impossible: %s", cfile);
    fputs(code, f);
    fclose(f);

    const char *cc = getenv("CC") ? getenv("CC") : "gcc";
    char *cmd = xsprintf("%s %s -fwrapv -fno-strict-aliasing -w %s -I'%s/runtime' '%s' -o '%s' -lm -lpthread",
                         cc, debug ? "-O0 -g" : "-O2", checks ? "-DJV_CHECKS" : "", home, cfile, out);
    if (verbose) fprintf(stderr, "%s\n", cmd);
    int st = system(cmd);
    if (!keep) unlink(cfile);
    if (st != 0) fatal(NULL, 0, "échec de la compilation C (relancer avec -k -v pour voir le C généré)");
    return 0;
}

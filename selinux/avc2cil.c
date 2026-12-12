/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * avc2cil.c — конвертер AVC-отказов SELinux из dmesg в CIL allow-правила.
 *
 * C11, без внешних зависимостей. Сборка: см. Makefile (цель avc2cil).
 *
 * ВХОД:  файл с логом dmesg, содержащий строки вида
 *          ... avc:  denied  { read open } for ... scontext=u:r:recovery:s0
 *              tcontext=u:object_r:proc_version:s0 tclass=file permissive=1
 *        и маркеры сценариев:
 *          === SCENARIO A ===
 *
 * ВЫХОД: CIL-правила, сгруппированные по сценарию и паре (src,tgt,class),
 *        с объединением набора прав и дедупликацией:
 *          ; === SCENARIO A ===
 *          (allow recovery proc_version (file (open read)))
 *
 * ИСКЛЮЧЕНИЯ (шум от собственных диагностических утилит — не политика):
 *   pkill, ps, dmesg, netstat, grep, wc, ls, cat, sh, top, free, df,
 *   id, uname, getprop, setprop, ip, ifconfig, toybox, busybox-аплеты
 *   вызываются почти всегда из recovery-контекста при отладке; их отказы
 *   относятся к инструментам, а не к целевой функциональности (PTY, configfs,
 *   USB-гаджет). Список редактируется в EXCLUDE_COMM[] ниже.
 *
 * Использование:
 *   avc2cil [--all] [--no-exclude] <avc_log> > rules.cil
 *     --all         включать все scontext, не только recovery
 *     --no-exclude  не отфильтровывать шумовые comm
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PERMS 64
#define MAX_RULES 4096
#define MAX_SCEN 64
#define LINE_MAX_LEN 8192

/* Команды, чьи отказы считаются шумом диагностики, а не недостатком политики. */
static const char *EXCLUDE_COMM[] = {
    /* Только утилиты, чьи отказы заведомо являются побочным эффектом
     * диагностики, а не недостатком политики для целевой функциональности.
     * ВАЖНО: busybox/mount/losetup/sh/ls/cat/ln/mkdir НЕ исключаются —
     * именно через них приходят отказы configfs, devpts, loop-устройств
     * и sysfs_udc, то есть та функциональность, ради которой собирается
     * минимальная политика. */
    "dmesg", "pkill", "kill", "ps", "netstat", "ss",
    NULL
};

/* Набор прав для одного (src,tgt,class). */
typedef struct {
    char src[128];
    char tgt[128];
    char cls[64];
    char perms[MAX_PERMS][48];
    int nperms;
} Rule;

/* Набор правил одного сценария. */
typedef struct {
    char name[128];
    Rule rules[MAX_RULES];
    int nrules;
} Scenario;

static Scenario g_scen[MAX_SCEN];
static int g_nscen = 0;

static int g_all_ctx = 0;
static int g_no_exclude = 0;

/* ── утилиты ────────────────────────────────────────────────── */

static void trim(char *s)
{
    char *p = s;
    size_t n;

    while (*p && isspace((unsigned char)*p))
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
}

static int is_excluded(const char *comm)
{
    int i;

    if (g_no_exclude || comm[0] == '\0')
        return 0;
    for (i = 0; EXCLUDE_COMM[i] != NULL; i++)
        if (strcmp(comm, EXCLUDE_COMM[i]) == 0)
            return 1;
    return 0;
}

/* Извлечь значение атрибута вида key=value из строки; копирует в out до пробела. */
static int get_attr(const char *line, const char *key, char *out, size_t outsz)
{
    const char *p;
    size_t klen = strlen(key);
    size_t i;

    for (p = line; (p = strstr(p, key)) != NULL; p += klen) {
        if (p != line && p[-1] != ' ' && p[-1] != '\t')
            continue;
        p += klen;
        if (*p == '[')  /* формат scontext=[u:r:recovery:s0] */
            p++;
        for (i = 0; i < outsz - 1 && *p && !isspace((unsigned char)*p) && *p != ']'; i++)
            out[i] = *p++;
        out[i] = '\0';
        return i > 0;
    }
    return 0;
}

/* Извлечь контекстную часть типа: u:r:recovery:s0 -> recovery */
static const char *type_of(const char *ctx, char *buf, size_t bufsz)
{
    const char *p1, *p2;

    p1 = strchr(ctx, ':');
    if (!p1) { snprintf(buf, bufsz, "%s", ctx); return buf; }
    p1 = strchr(p1 + 1, ':');
    if (!p1) { snprintf(buf, bufsz, "%s", ctx); return buf; }
    p1++;
    p2 = strchr(p1, ':');
    if (!p2) { snprintf(buf, bufsz, "%s", ctx); return buf; }
    if ((size_t)(p2 - p1) >= bufsz)
        p2 = p1 + bufsz - 1;
    memcpy(buf, p1, (size_t)(p2 - p1));
    buf[p2 - p1] = '\0';
    return buf;
}

/* ── сценарии и правила ─────────────────────────────────────── */

static Scenario *cur_scenario(void)
{
    if (g_nscen == 0) {
        if (g_nscen >= MAX_SCEN)
            return &g_scen[MAX_SCEN - 1];
        snprintf(g_scen[0].name, sizeof(g_scen[0].name), "(no scenario)");
        g_scen[0].nrules = 0;
        g_nscen = 1;
    }
    return &g_scen[g_nscen - 1];
}

static void new_scenario(const char *name)
{
    if (g_nscen >= MAX_SCEN) {
        fprintf(stderr, "avc2cil: too many scenarios, ignoring '%s'\n", name);
        return;
    }
    snprintf(g_scen[g_nscen].name, sizeof(g_scen[g_nscen].name), "%s", name);
    g_scen[g_nscen].nrules = 0;
    g_nscen++;
}

static void add_perm(Rule *r, const char *perm)
{
    int i;

    for (i = 0; i < r->nperms; i++)
        if (strcmp(r->perms[i], perm) == 0)
            return;
    if (r->nperms >= MAX_PERMS)
        return;
    snprintf(r->perms[r->nperms], sizeof(r->perms[r->nperms]), "%s", perm);
    r->nperms++;
}

static void add_denial(const char *src, const char *tgt, const char *cls,
                       const char *perm_list)
{
    Scenario *s = cur_scenario();
    char buf[LINE_MAX_LEN];
    char *tok, *save = NULL;
    Rule *r = NULL;
    int i;

    for (i = 0; i < s->nrules; i++) {
        Rule *c = &s->rules[i];

        if (strcmp(c->src, src) == 0 && strcmp(c->tgt, tgt) == 0 &&
            strcmp(c->cls, cls) == 0) {
            r = c;
            break;
        }
    }
    if (!r) {
        if (s->nrules >= MAX_RULES) {
            fprintf(stderr, "avc2cil: too many rules in scenario '%s'\n", s->name);
            return;
        }
        r = &s->rules[s->nrules++];
        snprintf(r->src, sizeof(r->src), "%s", src);
        snprintf(r->tgt, sizeof(r->tgt), "%s", tgt);
        snprintf(r->cls, sizeof(r->cls), "%s", cls);
        r->nperms = 0;
    }

    snprintf(buf, sizeof(buf), "%s", perm_list);
    for (tok = strtok_r(buf, " \t,", &save); tok; tok = strtok_r(NULL, " \t,", &save))
        add_perm(r, tok);
}

/* ── разбор строки avc ──────────────────────────────────────── */

static int parse_avc(const char *line)
{
    const char *p, *q;
    char perms[512];
    char sctx[128], tctx[128], tclass[64], comm[64];
    char sbuf[128], tbuf[128];
    size_t plen;

    p = strstr(line, "avc:");
    if (!p)
        return 0;
    p = strstr(p, "denied");
    if (!p)
        return 0;
    p = strchr(p, '{');
    if (!p)
        return 0;
    q = strchr(p, '}');
    if (!q)
        return 0;
    plen = (size_t)(q - p - 1);
    if (plen >= sizeof(perms))
        plen = sizeof(perms) - 1;
    memcpy(perms, p + 1, plen);
    perms[plen] = '\0';
    trim(perms);

    if (!get_attr(line, "scontext=", sctx, sizeof(sctx)))
        return 0;
    if (!get_attr(line, "tcontext=", tctx, sizeof(tctx)))
        return 0;
    if (!get_attr(line, "tclass=", tclass, sizeof(tclass)))
        return 0;

    comm[0] = '\0';
    get_attr(line, "comm=", comm, sizeof(comm));
    /* comm в кавычках: comm="sshd" */
    if (comm[0] == '"') {
        memmove(comm, comm + 1, strlen(comm));
        q = strchr(comm, '"');
        if (q)
            *((char *)q) = '\0';
    }

    if (!g_all_ctx && strstr(sctx, "recovery") == NULL)
        return 0;
    if (is_excluded(comm))
        return 0;

    type_of(sctx, sbuf, sizeof(sbuf));
    type_of(tctx, tbuf, sizeof(tbuf));
    add_denial(sbuf, tbuf, tclass, perms);
    return 1;
}

/* ── main ───────────────────────────────────────────────────── */

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [--all] [--no-exclude] <avc_log>\n"
            "  --all         include every scontext, not only recovery\n"
            "  --no-exclude  keep denials from diagnostic tools\n", prog);
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    FILE *f;
    char line[LINE_MAX_LEN];
    long denials = 0, kept = 0;
    int i, j, k;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--all") == 0)
            g_all_ctx = 1;
        else if (strcmp(argv[i], "--no-exclude") == 0)
            g_no_exclude = 1;
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return 0;
        } else if (path == NULL)
            path = argv[i];
        else {
            usage(argv[0]);
            return 2;
        }
    }
    if (path == NULL) {
        usage(argv[0]);
        return 2;
    }

    f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "avc2cil: cannot open %s: %s\n", path, strerror(errno));
        return 1;
    }

    while (fgets(line, sizeof(line), f)) {
        char *s;

        trim(line);
        if (line[0] == '\0')
            continue;

        if (strncmp(line, "=== SCENARIO", 12) == 0) {
            char name[128];
            size_t cp = strlen(line);

            /* отрезать ведущие "=== " и хвостовые " ===" */
            {
                char *n0 = line;
                while (*n0 == '=')
                    n0++;
                while (*n0 == ' ')
                    n0++;
                cp = strlen(n0);
                if (cp >= sizeof(name))
                    cp = sizeof(name) - 1;
                memcpy(name, n0, cp);
                name[cp] = '\0';
            }
            /* убрать хвостовые '=' и пробелы */
            s = name + strlen(name);
            while (s > name && (*--s == '=' || isspace((unsigned char)*s)))
                *s = '\0';
            new_scenario(name);
            continue;
        }

        if (strstr(line, "avc:")) {
            denials++;
            if (parse_avc(line))
                kept++;
        }
    }
    fclose(f);

    printf("; avc2cil: %ld denials scanned, %ld kept\n", denials, kept);
    if (g_nscen == 0) {
        printf("; no scenarios found\n");
        return 0;
    }

    for (i = 0; i < g_nscen; i++) {
        Scenario *sc = &g_scen[i];

        if (sc->nrules == 0)
            continue;
        printf("\n; === %s (%d rules) ===\n", sc->name, sc->nrules);
        for (j = 0; j < sc->nrules; j++) {
            Rule *r = &sc->rules[j];

            printf("(allow %s %s (%s (", r->src, r->tgt, r->cls);
            for (k = 0; k < r->nperms; k++)
                printf("%s%s", k ? " " : "", r->perms[k]);
            printf(")))\n");
        }
    }
    return 0;
}

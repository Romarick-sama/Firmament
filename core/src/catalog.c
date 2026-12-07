/* Chargement des données (générées par tools/build_data.py), noms et recherche. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

const astro_body_t FM_BODIES[FM_NBODIES] = {
    BODY_SUN, BODY_MOON, BODY_MERCURY, BODY_VENUS, BODY_MARS,
    BODY_JUPITER, BODY_SATURN, BODY_URANUS, BODY_NEPTUNE};

static const char *BODY_FR[FM_NBODIES] = {
    "Soleil", "Lune", "Mercure", "Vénus", "Mars", "Jupiter", "Saturne", "Uranus", "Neptune"};
static const char *BODY_EN[FM_NBODIES] = {
    "Sun", "Moon", "Mercury", "Venus", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune"};

/* ---- Lecture ligne à ligne ------------------------------------------------------------- */

typedef struct {
    const char *p, *end;
} reader;

/* Ligne suivante (sans '\n'), en ignorant lignes vides et commentaires '#'. */
static int next_line(reader *r, const char **line, size_t *len)
{
    while (r->p < r->end) {
        const char *s = r->p;
        const char *nl = memchr(s, '\n', (size_t)(r->end - s));
        const char *e = nl ? nl : r->end;
        r->p = nl ? nl + 1 : r->end;
        if (e > s && e[-1] == '\r') e--;
        if (e == s || *s == '#') continue;
        *line = s;
        *len = (size_t)(e - s);
        return 1;
    }
    return 0;
}

/* Découpe une ligne sur sep ; renvoie le nombre de champs (copiés, terminés par 0). */
static int split(const char *line, size_t len, char sep, char **fields, int max)
{
    int n = 0;
    const char *s = line, *end = line + len;
    while (n < max) {
        const char *q = memchr(s, sep, (size_t)(end - s));
        const char *e = q ? q : end;
        fields[n++] = fm_strndup(s, (size_t)(e - s));
        if (!q) break;
        s = q + 1;
    }
    return n;
}

static void free_fields(char **f, int n)
{
    for (int i = 0; i < n; i++) free(f[i]);
}

/* ---- Noms et clés de recherche -------------------------------------------------------- */

static void keys_add(fm_buf *k, const char *s)
{
    char folded[256];
    fm_fold(s, folded, sizeof folded);
    if (!folded[0]) return;
    if (k->len) fm_bprintf(k, "|");
    fm_bprintf(k, "%s", folded);
}

/* name + liste d'alias séparés par des virgules. */
static void names_init(fm_names *n, const char *name, const char *aliases_csv, const char *extra)
{
    char keys[1024] = {0}, al[512] = {0};
    fm_buf k = {keys, sizeof keys, 0}, a = {al, sizeof al, 0};
    keys_add(&k, name);
    const char *s = aliases_csv ? aliases_csv : "";
    while (*s) {
        const char *c = strchr(s, ',');
        size_t l = c ? (size_t)(c - s) : strlen(s);
        while (l && *s == ' ') { s++; l--; }
        while (l && s[l - 1] == ' ') l--;
        if (l) {
            char *one = fm_strndup(s, l);
            keys_add(&k, one);
            fm_bprintf(&a, "%s%s", a.len ? ", " : "", one);
            free(one);
        }
        if (!c) break;
        s = c + 1;
    }
    if (extra && *extra) {
        keys_add(&k, extra);
        fm_bprintf(&a, "%s%s", a.len ? ", " : "", extra);
    }
    n->name = fm_strdup(name);
    n->aliases = fm_strdup(al);
    n->keys = fm_strdup(keys);
}

static void names_free(fm_names *n)
{
    free(n->name);
    free(n->aliases);
    free(n->keys);
}

void fm_catalog_init_bodies(fm_catalog *c)
{
    for (int i = 0; i < FM_NBODIES; i++) names_init(&c->body_names[i], BODY_FR[i], BODY_EN[i], NULL);
}

void fm_catalog_free(fm_catalog *c)
{
    for (int i = 0; i < c->n; i++) {
        free(c->desig[i]);
        if (c->sp) free(c->sp[i]);
        if (c->stype) free(c->stype[i]);
        if (c->star_facts) free(c->star_facts[i]);
    }
    free(c->sp); free(c->stype); free(c->plx); free(c->star_facts);
    for (int i = 0; i < FM_NBODIES; i++) { free(c->body_type[i]); free(c->body_facts[i]); }
    free(c->hr); free(c->ra); free(c->dec); free(c->eqj); free(c->mag); free(c->rgb);
    free(c->con); free(c->desig); free(c->name);
    for (int i = 0; i < c->nnames; i++) names_free(&c->star_names[i]);
    free(c->star_names); free(c->name_star); free(c->star_order);
    for (int i = 0; i < c->ncon; i++) {
        fm_constellation *k = &c->con_list[i];
        free(k->latin); free(k->fr); free(k->seg); free(k->stars); free(k->type); free(k->facts);
        free(k->opath_len); free(k->opts);
        names_free(&k->names);
    }
    free(c->con_list);
    for (int i = 0; i < c->ndso; i++) {
        free(c->dso[i].type); free(c->dso[i].facts);
        names_free(&c->dso[i].names);
    }
    free(c->dso);
    for (int i = 0; i < FM_NBODIES; i++) names_free(&c->body_names[i]);
    memset(c, 0, sizeof *c);
}

/* ---- Couleur des étoiles (indice B-V → RVB) ------------------------------------------------ */

static uint32_t bv_rgb(double bv)
{
    static const double stops[] = {-0.4, 0.0, 0.4, 0.8, 1.2, 1.6, 2.0};
    static const int rgb[7][3] = {{155, 176, 255}, {202, 215, 255}, {248, 247, 255}, {255, 244, 234},
                                  {255, 214, 165}, {255, 184, 120}, {255, 155, 95}};
    if (bv < stops[0]) bv = stops[0];
    if (bv > stops[6]) bv = stops[6];
    int i = 0;
    while (i < 5 && bv > stops[i + 1]) i++;
    double t = (bv - stops[i]) / (stops[i + 1] - stops[i]);
    uint32_t out = 0;
    for (int k = 0; k < 3; k++) {
        int v = (int)(rgb[i][k] + (rgb[i + 1][k] - rgb[i][k]) * t);
        out = (out << 8) | (uint32_t)v;
    }
    return out;
}

/* ---- Chargement ---------------------------------------------------------------------- */

int fm_load_stars(fm_engine *e, const char *text, size_t len)
{
    fm_catalog *c = &e->cat;
    reader r = {text, text + len};
    const char *line;
    size_t l;
    int cap = 0;
    while (next_line(&r, &line, &l)) cap++;

    c->hr = calloc((size_t)cap, sizeof *c->hr);
    c->ra = calloc((size_t)cap, sizeof *c->ra);
    c->dec = calloc((size_t)cap, sizeof *c->dec);
    c->eqj = calloc((size_t)cap * 3, sizeof *c->eqj);
    c->mag = calloc((size_t)cap, sizeof *c->mag);
    c->rgb = calloc((size_t)cap, sizeof *c->rgb);
    c->con = calloc((size_t)cap, sizeof *c->con);
    c->desig = calloc((size_t)cap, sizeof *c->desig);
    c->sp = calloc((size_t)cap, sizeof *c->sp);
    c->stype = calloc((size_t)cap, sizeof *c->stype);
    c->plx = calloc((size_t)cap, sizeof *c->plx);
    c->star_facts = calloc((size_t)cap, sizeof *c->star_facts);
    c->name = calloc((size_t)cap, sizeof *c->name);
    for (int i = 0; i < FM_MAX_HR; i++) c->hr_index[i] = -1;

    r.p = text;
    int n = 0;
    while (next_line(&r, &line, &l) && n < cap) {
        char *f[10];
        int nf = split(line, l, ';', f, 10);
        if (nf >= 7) {
            int hr = atoi(f[0]);
            double ra = atof(f[1]), dec = atof(f[2]);
            c->hr[n] = hr;
            c->ra[n] = ra;
            c->dec[n] = dec;
            c->mag[n] = (float)atof(f[3]);
            c->rgb[n] = bv_rgb(atof(f[4]));
            snprintf(c->con[n], 4, "%s", f[5]);
            c->desig[n] = fm_strdup(f[6]);
            c->sp[n] = fm_strdup(nf > 7 ? f[7] : "");
            c->stype[n] = fm_strdup(nf > 8 && f[8][0] ? f[8] : "Étoile");
            c->plx[n] = nf > 9 ? (float)atof(f[9]) : 0;
            c->name[n] = -1;
            c->eqj[3 * n] = cos(dec * DEG) * cos(ra * DEG);
            c->eqj[3 * n + 1] = cos(dec * DEG) * sin(ra * DEG);
            c->eqj[3 * n + 2] = sin(dec * DEG);
            if (hr > 0 && hr < FM_MAX_HR) c->hr_index[hr] = n;
            n++;
        }
        free_fields(f, nf);
    }
    c->n = n;
    for (int i = 0; i < 2; i++) {
        e->snaps[i].star_vec = calloc((size_t)n * 3, sizeof(float));
    }
    return n;
}

static int by_hr(const fm_catalog *c, int hr) { return (hr > 0 && hr < FM_MAX_HR) ? c->hr_index[hr] : -1; }

int fm_load_names(fm_engine *e, const char *text, size_t len)
{
    fm_catalog *c = &e->cat;
    reader r = {text, text + len};
    const char *line;
    size_t l;
    int cap = 0;
    while (next_line(&r, &line, &l)) cap++;
    c->star_names = calloc((size_t)cap, sizeof *c->star_names);
    c->name_star = calloc((size_t)cap, sizeof *c->name_star);
    c->star_order = calloc((size_t)cap, sizeof *c->star_order);
    r.p = text;
    int n = 0;
    while (next_line(&r, &line, &l) && n < cap) {
        char *f[3];
        int nf = split(line, l, '|', f, 3);
        int s = nf >= 2 ? by_hr(c, atoi(f[0])) : -1;
        if (s >= 0) {
            names_init(&c->star_names[n], f[1], nf >= 3 ? f[2] : "", c->desig[s]);
            c->name_star[n] = s;
            c->name[s] = n;
            n++;
        }
        free_fields(f, nf);
    }
    c->nnames = n;
    /* tri par éclat (tri par insertion : ~200 éléments) */
    for (int i = 0; i < n; i++) c->star_order[i] = i;
    for (int i = 1; i < n; i++) {
        int v = c->star_order[i], j = i - 1;
        while (j >= 0 && c->mag[c->name_star[c->star_order[j]]] > c->mag[c->name_star[v]]) {
            c->star_order[j + 1] = c->star_order[j];
            j--;
        }
        c->star_order[j + 1] = v;
    }
    return n;
}

int fm_load_constellations(fm_engine *e, const char *text, size_t len)
{
    fm_catalog *c = &e->cat;
    reader r = {text, text + len};
    const char *line;
    size_t l;
    int cap = 0;
    while (next_line(&r, &line, &l)) cap++;
    c->con_list = calloc((size_t)cap, sizeof *c->con_list);
    r.p = text;
    int n = 0;
    while (next_line(&r, &line, &l) && n < cap) {
        char *f[5];
        int nf = split(line, l, '|', f, 5);
        if (nf == 5) {
            fm_constellation *k = &c->con_list[n];
            snprintf(k->abbr, sizeof k->abbr, "%s", f[0]);
            k->latin = fm_strdup(f[1]);
            k->fr = fm_strdup(f[2]);
            char al[512];
            snprintf(al, sizeof al, "%s%s%s, %s", f[3], f[3][0] ? ", " : "", f[1], f[0]);
            names_init(&k->names, f[2], al, NULL);

            /* segments « hr-hr hr-hr … » */
            int nseg = 0;
            for (const char *p = f[4]; *p; p++) if (*p == '-') nseg++;
            k->seg = calloc((size_t)nseg * 2 + 1, sizeof(int));
            k->stars = calloc((size_t)nseg * 2 + 1, sizeof(int));
            const char *p = f[4];
            while (*p) {
                char *endp;
                long a = strtol(p, &endp, 10);
                if (endp == p || *endp != '-') break;
                long b = strtol(endp + 1, &endp, 10);
                int ia = by_hr(c, (int)a), ib = by_hr(c, (int)b);
                if (ia >= 0 && ib >= 0) {
                    k->seg[2 * k->nseg] = ia;
                    k->seg[2 * k->nseg + 1] = ib;
                    k->nseg++;
                    for (int t = 0; t < 2; t++) {
                        int s = t ? ib : ia, found = 0;
                        for (int u = 0; u < k->nstars; u++) if (k->stars[u] == s) found = 1;
                        if (!found) k->stars[k->nstars++] = s;
                    }
                }
                p = endp;
                while (*p == ' ') p++;
            }
            /* centre = moyenne des vecteurs unitaires (évite le passage 23 h → 0 h) */
            double v[3] = {0, 0, 0};
            for (int u = 0; u < k->nstars; u++)
                for (int j = 0; j < 3; j++) v[j] += c->eqj[3 * k->stars[u] + j];
            double norm = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            for (int j = 0; j < 3; j++) k->center[j] = norm > 0 ? v[j] / norm : 0;
            k->center_ra_h = fm_wrap360(atan2(k->center[1], k->center[0]) * RAD) / 15.0;
            if (k->center_ra_h >= 24.0) k->center_ra_h = 0;
            k->center_dec = asin(k->center[2]) * RAD;
            n++;
        }
        free_fields(f, nf);
    }
    c->ncon = n;
    for (int i = 0; i < 2; i++) e->snaps[i].con_vec = calloc((size_t)n * 3 + 3, sizeof(float));
    return n;
}

/* facts.txt : « clé|type|fait|fait… », clé = body:Mars, hr:2491 ou con:Ori. */
int fm_load_facts(fm_engine *e, const char *text, size_t len)
{
    fm_catalog *c = &e->cat;
    reader r = {text, text + len};
    const char *line;
    size_t l;
    int n = 0;
    while (next_line(&r, &line, &l)) {
        const char *bar = memchr(line, '|', l);
        if (!bar) continue;
        const char *bar2 = memchr(bar + 1, '|', (size_t)(line + l - bar - 1));
        char *key = fm_strndup(line, (size_t)(bar - line));
        char *type = fm_strndup(bar + 1, bar2 ? (size_t)(bar2 - bar - 1) : (size_t)(line + l - bar - 1));
        char *facts = bar2 ? fm_strndup(bar2 + 1, (size_t)(line + l - bar2 - 1)) : fm_strdup("");
        for (char *p = facts; *p; p++) if (*p == '|') *p = '\n';
        char **dst_type = NULL, **dst_facts = NULL;
        if (strncmp(key, "body:", 5) == 0) {
            for (int b = 0; b < FM_NBODIES; b++)
                if (strcmp(key + 5, BODY_EN[b]) == 0) { dst_type = &c->body_type[b]; dst_facts = &c->body_facts[b]; }
        } else if (strncmp(key, "hr:", 3) == 0) {
            int s = by_hr(c, atoi(key + 3));
            if (s >= 0) dst_facts = &c->star_facts[s];
        } else if (strncmp(key, "con:", 4) == 0) {
            for (int k = 0; k < c->ncon; k++)
                if (strcmp(key + 4, c->con_list[k].abbr) == 0) { dst_type = &c->con_list[k].type; dst_facts = &c->con_list[k].facts; }
        }
        if (dst_facts) {
            if (dst_type && type[0]) { free(*dst_type); *dst_type = type; type = NULL; }
            free(*dst_facts);
            *dst_facts = facts;
            facts = NULL;
            n++;
        }
        free(key); free(type); free(facts);
    }
    return n;
}

/* messier.txt : « n|ra|dec|mag|taille|forme|constellation|nom|alias|type|distance|fait|fait… ». */
int fm_load_messier(fm_engine *e, const char *text, size_t len)
{
    static const char *SHAPES[] = {"G", "GC", "OC", "NB", "PN"};
    fm_catalog *c = &e->cat;
    reader r = {text, text + len};
    const char *line;
    size_t l;
    int cap = 0;
    while (next_line(&r, &line, &l)) cap++;
    c->dso = calloc((size_t)cap + 1, sizeof *c->dso);
    r.p = text;
    int n = 0;
    while (next_line(&r, &line, &l) && n < cap) {
        char *f[11];
        int nf = split(line, l, '|', f, 11);
        if (nf == 11) {
            fm_dso *d = &c->dso[n];
            snprintf(d->label, sizeof d->label, "M%d", atoi(f[0]));
            d->ra = atof(f[1]);
            d->dec = atof(f[2]);
            d->mag = (float)atof(f[3]);
            d->size = (float)atof(f[4]);
            d->shape = FM_DSO_OPEN;
            for (int k = 0; k < 5; k++) if (strcmp(f[5], SHAPES[k]) == 0) d->shape = k;
            snprintf(d->con, sizeof d->con, "%s", f[6]);
            names_init(&d->names, f[7], f[8], NULL);
            d->type = fm_strdup(f[9]);
            d->dist_ly = atof(f[10]);
            /* le reste de la ligne : faits séparés par '|' */
            const char *rest = line;
            for (int k = 0; k < 11 && rest; k++) {
                rest = memchr(rest, '|', (size_t)(line + l - rest));
                if (rest) rest++;
            }
            d->facts = rest ? fm_strndup(rest, (size_t)(line + l - rest)) : fm_strdup("");
            for (char *p = d->facts; *p; p++) if (*p == '|') *p = '\n';
            d->eqj[0] = cos(d->dec * DEG) * cos(d->ra * DEG);
            d->eqj[1] = cos(d->dec * DEG) * sin(d->ra * DEG);
            d->eqj[2] = sin(d->dec * DEG);
            n++;
        }
        free_fields(f, nf);
    }
    c->ndso = n;
    for (int i = 0; i < 2; i++) {
        free(e->snaps[i].dso_vec);
        e->snaps[i].dso_vec = calloc((size_t)n * 3 + 3, sizeof(float));
    }
    return n;
}

/* outlines.txt : « abbr|ad,déc ad,déc …|… », un tracé par champ. Renvoie le nombre de contours. */
int fm_load_outlines(fm_engine *e, const char *text, size_t len)
{
    fm_catalog *c = &e->cat;
    reader r = {text, text + len};
    const char *line;
    size_t l;
    int n = 0;
    while (next_line(&r, &line, &l)) {
        const char *bar = memchr(line, '|', l);
        if (!bar || bar - line > 3) continue;
        fm_constellation *k = NULL;
        for (int i = 0; i < c->ncon; i++)
            if (strncmp(c->con_list[i].abbr, line, (size_t)(bar - line)) == 0 && c->con_list[i].abbr[bar - line] == 0)
                k = &c->con_list[i];
        if (!k) continue;
        int npaths = 0, npts = 0;
        for (const char *p = bar; p < line + l; p++) {
            if (*p == '|') npaths++;
            else if (*p == ',') npts++;
        }
        free(k->opath_len); free(k->opts);
        k->opath_len = calloc((size_t)npaths, sizeof *k->opath_len);
        k->opts = calloc((size_t)npts * 3 + 3, sizeof *k->opts);
        k->nopath = 0;
        char *buf = fm_strndup(bar, (size_t)(line + l - bar));
        int m = 0;
        for (char *p = buf; *p && k->nopath < npaths;) {
            if (*p != '|') { p++; continue; }
            p++;
            int count = 0;
            while (*p && *p != '|' && m < npts) {
                char *end;
                double ra = strtod(p, &end);
                if (end == p || *end != ',') break;
                double dec = strtod(end + 1, &end);
                k->opts[3 * m] = (float)(cos(dec * DEG) * cos(ra * DEG));
                k->opts[3 * m + 1] = (float)(cos(dec * DEG) * sin(ra * DEG));
                k->opts[3 * m + 2] = (float)sin(dec * DEG);
                m++; count++;
                p = end;
                while (*p == ' ') p++;
            }
            k->opath_len[k->nopath++] = count;
        }
        free(buf);
        n++;
    }
    return n;
}

int fm_star_count(const fm_engine *e) { return e->cat.n; }
int fm_constellation_count(const fm_engine *e) { return e->cat.ncon; }
int fm_dso_count(const fm_engine *e) { return e->cat.ndso; }

/* ---- Noms et recherche ------------------------------------------------------------------ */

static const fm_names *names_of(fm_engine *e, fm_id id)
{
    fm_catalog *c = &e->cat;
    int k = FM_ID_KIND(id), i = FM_ID_INDEX(id);
    switch (k) {
    case FM_KIND_SUN: return &c->body_names[0];
    case FM_KIND_MOON: return &c->body_names[1];
    case FM_KIND_PLANET: return (i >= 0 && i < 7) ? &c->body_names[2 + i] : NULL;
    case FM_KIND_CONSTELLATION: return (i >= 0 && i < c->ncon) ? &c->con_list[i].names : NULL;
    case FM_KIND_STAR: return (i >= 0 && i < c->n && c->name[i] >= 0) ? &c->star_names[c->name[i]] : NULL;
    case FM_KIND_DSO: return (i >= 0 && i < c->ndso) ? &c->dso[i].names : NULL;
    default: return NULL;
    }
}

const char *fm_name(fm_engine *e, fm_id id)
{
    const fm_names *n = names_of(e, id);
    if (n) return n->name;
    if (FM_ID_KIND(id) == FM_KIND_STAR && FM_ID_INDEX(id) < e->cat.n) return e->cat.desig[FM_ID_INDEX(id)];
    return "";
}

const char *fm_kind_label(int kind)
{
    switch (kind) {
    case FM_KIND_SUN: return "Étoile du système solaire";
    case FM_KIND_MOON: return "Satellite naturel de la Terre";
    case FM_KIND_PLANET: return "Planète";
    case FM_KIND_STAR: return "Étoile";
    case FM_KIND_CONSTELLATION: return "Constellation";
    case FM_KIND_DSO: return "Ciel profond";
    default: return "";
    }
}

int fm_describe_short(fm_engine *e, fm_id id, char *out, int size)
{
    fm_buf b = {out, size, 0};
    if (size > 0) out[0] = 0;
    const fm_names *n = names_of(e, id);
    if (FM_ID_KIND(id) == FM_KIND_DSO && n) {
        /* « Galaxie spirale · M31 » (ou « · NGC 7089 » quand le nom est déjà « M2 ») */
        fm_bprintf(&b, "%s", e->cat.dso[FM_ID_INDEX(id)].type);
    } else {
        fm_bprintf(&b, "%s", fm_kind_label(FM_ID_KIND(id)));
    }
    if (n && n->aliases[0]) {
        const char *c = strchr(n->aliases, ',');
        int l = c ? (int)(c - n->aliases) : (int)strlen(n->aliases);
        fm_bprintf(&b, " · %.*s", l, n->aliases);
    }
    return b.len;
}

/* 2 = une clé (ou un de ses mots) commence par q ; 1 = une clé contient q ; 0 = rien. */
static int match(const char *keys, const char *q)
{
    size_t ql = strlen(q);
    int best = 0;
    const char *s = keys;
    while (*s) {
        const char *e = strchr(s, '|');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        for (size_t i = 0; i + ql <= l; i++) {
            if (memcmp(s + i, q, ql) == 0) {
                int score = (i == 0 || s[i - 1] == ' ') ? 2 : 1;
                if (score > best) best = score;
            }
        }
        if (!e) break;
        s = e + 1;
    }
    return best;
}

int fm_search(fm_engine *e, const char *query, fm_id *out, int max)
{
    fm_catalog *c = &e->cat;
    char q[256];
    fm_fold(query ? query : "", q, sizeof q);
    int total = FM_NBODIES + c->ncon + c->ndso + c->nnames;
    int n = 0;
    for (int pass = 2; pass >= (q[0] ? 1 : 2); pass--) {
        for (int t = 0; t < total && n < max; t++) {
            fm_id id;
            if (t == 0) id = FM_ID(FM_KIND_SUN, 0);
            else if (t == 1) id = FM_ID(FM_KIND_MOON, 0);
            else if (t < FM_NBODIES) id = FM_ID(FM_KIND_PLANET, t - 2);
            else if (t < FM_NBODIES + c->ncon) id = FM_ID(FM_KIND_CONSTELLATION, t - FM_NBODIES);
            else if (t < FM_NBODIES + c->ncon + c->ndso) id = FM_ID(FM_KIND_DSO, t - FM_NBODIES - c->ncon);
            else id = FM_ID(FM_KIND_STAR, c->name_star[c->star_order[t - FM_NBODIES - c->ncon - c->ndso]]);
            const fm_names *nm = names_of(e, id);
            if (!nm) continue;
            int m = q[0] ? match(nm->keys, q) : 2;
            if (m == pass) out[n++] = id;
        }
    }
    return n;
}

/*
 * Projection du ciel à l'écran et production des commandes de dessin.
 *
 * Projection sténopé : d = Rᵀ·v (repère capteur → écran), puis
 *   x = cx + f·dx/(-dz),  y = cy − f·dy/(-dz)   (la caméra vise -z).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

typedef struct {
    float *ops;
    int cap, n;
    float r[9];
    float f, cx, cy, w, h, dp;
    float view[3];
    fm_engine *e;
} frame;

static inline void put(frame *F, float v)
{
    if (F->n < F->cap) F->ops[F->n] = v;
    F->n++;
}

static inline void to_device(const frame *F, const float v[3], float d[3])
{
    d[0] = F->r[0] * v[0] + F->r[3] * v[1] + F->r[6] * v[2];
    d[1] = F->r[1] * v[0] + F->r[4] * v[1] + F->r[7] * v[2];
    d[2] = F->r[2] * v[0] + F->r[5] * v[1] + F->r[8] * v[2];
}

static inline int project(const frame *F, const float v[3], float *x, float *y, float min_depth)
{
    float d[3];
    to_device(F, v, d);
    float depth = -d[2];
    if (depth < min_depth) return 0;
    *x = F->cx + F->f * d[0] / depth;
    *y = F->cy - F->f * d[1] / depth;
    return 1;
}

static inline int on_screen(const frame *F, float x, float y, float m)
{
    return x >= -m && y >= -m && x <= F->w + m && y <= F->h + m;
}

/* Composante « Haut » de la direction passant par le pixel (px, py). */
static inline float up_at(const frame *F, float px, float py)
{
    float dx = (px - F->cx) / F->f, dy = -(py - F->cy) / F->f;
    return F->r[6] * dx + F->r[7] * dy - F->r[8];
}

static int label(fm_engine *e, const char *s)
{
    size_t l = strlen(s);
    if (e->labels_len + l + 2 > e->labels_cap) {
        size_t cap = (e->labels_cap + l + 2) * 2;
        char *p = realloc(e->labels, cap);
        if (!p) return -1;
        e->labels = p;
        e->labels_cap = cap;
    }
    memcpy(e->labels + e->labels_len, s, l);
    e->labels_len += l;
    e->labels[e->labels_len++] = '\n';
    e->labels[e->labels_len] = 0;
    return e->nlabels++;
}

static void text(frame *F, int style, float x, float y, const char *s)
{
    int idx = label(F->e, s);
    if (idx < 0) return;
    put(F, FM_OP_TEXT); put(F, (float)style); put(F, x); put(F, y); put(F, (float)idx);
}

/* ---- Éléments ------------------------------------------------------------------------ */

static uint32_t sky_rgb(const fm_snapshot *s)
{
    double a = s->valid ? s->body[0].alt : -90;
    if (a > 0) return 0x264880;
    if (a > -6) return 0x18264E;
    if (a > -12) return 0x0C122C;
    return 0x03050E;
}

/* Sol = demi-plan de l'écran où la direction regardée pointe sous l'horizon. */
static void ground(frame *F, int camera)
{
    float xs[4] = {0, F->w, F->w, 0}, ys[4] = {0, 0, F->h, F->h};
    float px[8], py[8], hx[2] = {0, 0}, hy[2] = {0, 0};
    int n = 0, nh = 0;
    for (int i = 0; i < 4; i++) {
        int j = (i + 1) & 3;
        float ui = up_at(F, xs[i], ys[i]), uj = up_at(F, xs[j], ys[j]);
        if (ui < 0) { px[n] = xs[i]; py[n] = ys[i]; n++; }
        if ((ui < 0) != (uj < 0)) {
            float t = ui / (ui - uj);
            px[n] = xs[i] + (xs[j] - xs[i]) * t;
            py[n] = ys[i] + (ys[j] - ys[i]) * t;
            if (nh < 2) { hx[nh] = px[n]; hy[nh] = py[n]; nh++; }
            n++;
        }
    }
    if (n >= 3) {
        put(F, FM_OP_GROUND);
        put(F, camera ? (float)0x1E3219 : (float)0x141C12);
        put(F, camera ? 90.f : 235.f);
        put(F, (float)n);
        for (int i = 0; i < n; i++) { put(F, px[i]); put(F, py[i]); }
    }
    if (nh == 2) { put(F, FM_OP_HORIZON); put(F, hx[0]); put(F, hy[0]); put(F, hx[1]); put(F, hy[1]); }
}

static void constellations(frame *F, const fm_snapshot *s, float cos_limit)
{
    fm_catalog *c = &F->e->cat;
    float coarse = cos_limit - 0.45f;   /* une figure peut dépasser du champ */
    for (int style = 0; style < 2; style++) {
        int head = F->n;
        put(F, FM_OP_LINES); put(F, (float)style); put(F, 0);
        int count = 0;
        for (int ci = 0; ci < c->ncon; ci++) {
            const float *cv = &s->con_vec[3 * ci];
            if (cv[0] * F->view[0] + cv[1] * F->view[1] + cv[2] * F->view[2] < coarse) continue;
            const fm_constellation *k = &c->con_list[ci];
            for (int g = 0; g < k->nseg; g++) {
                const float *a = &s->star_vec[3 * k->seg[2 * g]], *b = &s->star_vec[3 * k->seg[2 * g + 1]];
                int low = a[2] < 0 && b[2] < 0;      /* segment entièrement sous l'horizon */
                if (low != style) continue;
                float x0, y0, x1, y1;
                if (!project(F, a, &x0, &y0, 0.05f) || !project(F, b, &x1, &y1, 0.05f)) continue;
                put(F, x0); put(F, y0); put(F, x1); put(F, y1);
                count++;
            }
        }
        if (count == 0) F->n = head;
        else if (head + 2 < F->cap) F->ops[head + 2] = (float)count;
    }
    for (int ci = 0; ci < c->ncon; ci++) {
        const float *cv = &s->con_vec[3 * ci];
        float x, y;
        if (project(F, cv, &x, &y, 0.01f) && on_screen(F, x, y, 0))
            text(F, FM_TEXT_CONSTELLATION, x, y, c->con_list[ci].fr);
    }
}

/* Ciel profond : symbole à la taille apparente de l'objet (au moins 5 dp) et son numéro. */
static void deep_sky(frame *F, const fm_snapshot *s, float cos_limit)
{
    fm_catalog *c = &F->e->cat;
    if (!c->ndso || !s->dso_vec) return;
    int head = F->n;
    put(F, FM_OP_DSO); put(F, 0);
    int count = 0;
    int li[128], nl = 0;
    float lx[128], ly[128];
    float rmax = 0.5f * fmaxf(F->w, F->h);
    for (int i = 0; i < c->ndso; i++) {
        const float *v = &s->dso_vec[3 * i];
        if (v[0] * F->view[0] + v[1] * F->view[1] + v[2] * F->view[2] < cos_limit) continue;
        float x, y;
        if (!project(F, v, &x, &y, 0.01f) || !on_screen(F, x, y, 20 * F->dp)) continue;
        float r = c->dso[i].size / 120.0f * (float)DEG * F->f;
        r = fminf(fmaxf(r, 5 * F->dp), rmax);
        put(F, x); put(F, y); put(F, r); put(F, (float)c->dso[i].shape); put(F, v[2] < 0 ? 70.f : 170.f);
        count++;
        float tx = x + r * 0.7f + 3 * F->dp, ty = y - r * 0.7f;
        int clash = 0;      /* numéro déjà écrit tout près (M31/M32/M110, M42/M43) */
        for (int k = 0; k < nl && !clash; k++) clash = hypotf(lx[k] - tx, ly[k] - ty) < 16 * F->dp;
        if (!clash && nl < 128) { li[nl] = i; lx[nl] = tx; ly[nl] = ty; nl++; }
    }
    if (count == 0) F->n = head;
    else if (head + 1 < F->cap) F->ops[head + 1] = (float)count;
    for (int k = 0; k < nl; k++) text(F, FM_TEXT_DSO, lx[k], ly[k], c->dso[li[k]].label);
}

static void stars(frame *F, const fm_snapshot *s, float cos_limit, int camera)
{
    fm_catalog *c = &F->e->cat;
    float limit = camera ? 5.5f : 6.2f;
    int head = F->n;
    put(F, FM_OP_STARS); put(F, 0);
    int count = 0;
    /* noms à écrire après les points */
    int named[64], nnamed = 0;
    float nx[64], ny[64], nr[64];
    for (int i = 0; i < c->n; i++) {
        float m = c->mag[i];
        if (m > limit) continue;
        const float *v = &s->star_vec[3 * i];
        if (v[0] * F->view[0] + v[1] * F->view[1] + v[2] * F->view[2] < cos_limit) continue;
        float x, y;
        if (!project(F, v, &x, &y, 0.01f) || !on_screen(F, x, y, 4 * F->dp)) continue;
        float r = 0.7f + (6.2f - m) * 0.55f;
        if (r < 0.7f) r = 0.7f;
        if (r > 4.8f) r = 4.8f;
        r *= F->dp;
        float alpha = 110 + (limit - m) * 50;
        if (alpha > 255) alpha = 255;
        if (v[2] < 0) alpha *= 0.4f;    /* sous l'horizon */
        put(F, x); put(F, y); put(F, r); put(F, (float)c->rgb[i]); put(F, alpha);
        count++;
        if (c->name[i] >= 0 && m < 2.2f && nnamed < 64) {
            named[nnamed] = i; nx[nnamed] = x; ny[nnamed] = y; nr[nnamed] = r; nnamed++;
        }
    }
    if (count == 0) F->n = head;
    else if (head + 1 < F->cap) F->ops[head + 1] = (float)count;
    for (int k = 0; k < nnamed; k++)
        text(F, FM_TEXT_LABEL, nx[k] + nr[k] + 3 * F->dp, ny[k] - nr[k], c->star_names[c->name[named[k]]].name);
}

static void cardinals(frame *F, const fm_snapshot *s)
{
    static const char *names[8] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    for (int k = 0; k < 8; k++) {
        float v[3], x, y;
        fm_enu(k * 45.0 - s->theta, 0, v);
        if (!project(F, v, &x, &y, 0.01f) || !on_screen(F, x, y, 0)) continue;
        text(F, k % 2 ? FM_TEXT_CARDINAL_MINOR : FM_TEXT_CARDINAL, x, y - 6 * F->dp, names[k]);
    }
}

static const uint32_t PLANET_RGB[7] = {0xCDC3B9, 0xFFFAD7, 0xFF8755, 0xF0DCB4, 0xEBD091, 0xAAE6EB, 0x82A0FF};

/*
 * Lune : partie éclairée = demi-disque côté Soleil + terminateur elliptique. Le côté
 * éclairé est orienté en projetant un point décalé de la Lune vers le Soleil.
 */
static float moon(frame *F, const fm_snapshot *s, float x, float y)
{
    const fm_body *m = &s->body[1];
    float r = (float)(m->radius_deg * DEG * F->f);
    if (r < 12 * F->dp) r = 12 * F->dp;
    const float *mv = m->vec, *sv = s->body[0].vec;
    float d = mv[0] * sv[0] + mv[1] * sv[1] + mv[2] * sv[2];
    float t[3] = {sv[0] - d * mv[0], sv[1] - d * mv[1], sv[2] - d * mv[2]};
    fm_normalize3(t);
    float p[3] = {mv[0] + 0.02f * t[0], mv[1] + 0.02f * t[1], mv[2] + 0.02f * t[2]};
    float px, py;
    float ang = project(F, p, &px, &py, 0.01f) ? atan2f(py - y, px - x) : 0;
    float ca = cosf(ang), sa = sinf(ang);
    float k = (float)m->phase_fraction;
    float wt = r * (1 - 2 * k);

    put(F, FM_OP_MOON); put(F, x); put(F, y); put(F, r);
    put(F, 62);   /* 31 points sur le limbe + 31 sur le terminateur */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i <= 30; i++) {
            double a = (pass == 0 ? -90 + 6 * i : 90 - 6 * i) * DEG;
            float lx = (float)((pass == 0 ? r : wt) * cos(a)), ly = (float)(r * sin(a));
            put(F, x + lx * ca - ly * sa);
            put(F, y + lx * sa + ly * ca);
        }
    }
    return r;
}

static void bodies(frame *F, const fm_snapshot *s)
{
    fm_catalog *c = &F->e->cat;
    for (int b = 0; b < FM_NBODIES; b++) {
        const fm_body *o = &s->body[b];
        float x, y;
        if (!project(F, o->vec, &x, &y, 0.01f) || !on_screen(F, x, y, 60 * F->dp)) continue;
        float r;
        if (b == 0) {
            r = (float)(o->radius_deg * DEG * F->f);
            if (r < 10 * F->dp) r = 10 * F->dp;
            put(F, FM_OP_SUN); put(F, x); put(F, y); put(F, r);
        } else if (b == 1) {
            r = moon(F, s, x, y);
        } else {
            r = (4.2f - (float)o->mag * 0.5f);
            if (r < 2.5f) r = 2.5f;
            if (r > 7) r = 7;
            r *= F->dp;
            put(F, FM_OP_PLANET); put(F, x); put(F, y); put(F, r);
            put(F, (float)PLANET_RGB[b - 2]); put(F, o->alt < 0 ? 110.f : 255.f);
            put(F, b == 6 ? 1.f : 0.f);
        }
        text(F, FM_TEXT_LABEL, x + r + 4 * F->dp, y - r, c->body_names[b].name);
    }
}

/* Flèche de guidage, ou cercle autour de la cible quand elle est à l'écran. */
static void guide(frame *F, const fm_snapshot *s, const fm_view *view)
{
    fm_engine *e = F->e;
    float v[3], d[3];
    if (!e->target || !fm_target_vec(e, s, e->target, v)) return;
    to_device(F, v, d);
    float depth = -d[2];
    e->target_off_axis = acosf(depth > 1 ? 1 : depth < -1 ? -1 : depth) * (float)RAD;

    float margin = 28 * F->dp, sx = 0, sy = 0;
    int visible = 0;
    if (depth > 0.01f) {
        sx = F->cx + F->f * d[0] / depth;
        sy = F->cy - F->f * d[1] / depth;
        visible = sx > margin && sx < F->w - margin && sy > margin && sy < F->h - margin;
    }
    if (visible && !e->target_visible) e->flags |= FM_FLAG_TARGET_ENTERED;
    e->target_visible = visible;
    const char *name = fm_name(e, e->target);

    if (visible) {
        put(F, FM_OP_TARGET); put(F, sx); put(F, sy); put(F, 26 * F->dp);
        text(F, FM_TEXT_GUIDE, sx, sy + 46 * F->dp, name);
        e->flags |= FM_FLAG_ANIMATING;
        return;
    }

    /*
     * Direction à l'écran = (dx, −dy) dans le repère de l'écran : valable que la cible soit
     * devant, derrière ou sous le sol. Pile derrière : on garde la dernière direction.
     */
    float len = hypotf(d[0], d[1]);
    float wanted = (len < 0.02f && e->arrow_init) ? e->arrow_angle : atan2f(-d[1], d[0]);
    if (!e->arrow_init) { e->arrow_angle = wanted; e->arrow_init = 1; }
    float diff = atan2f(sinf(wanted - e->arrow_angle), cosf(wanted - e->arrow_angle));
    e->arrow_angle += diff * 0.25f;
    if (fabsf(diff) > 0.01f) e->flags |= FM_FLAG_ANIMATING;

    float c = cosf(e->arrow_angle), sn = sinf(e->arrow_angle);
    float hw = F->w / 2 - 44 * F->dp, hh = F->h / 2 - 150 * F->dp;
    if (hh < 40 * F->dp) hh = 40 * F->dp;
    float kx = hw / fmaxf(fabsf(c), 1e-4f), ky = hh / fmaxf(fabsf(sn), 1e-4f);
    float k = fminf(kx, ky);
    float ax = F->cx + k * c, ay = F->cy + k * sn;
    float size = (16 + 14 * (1 - e->target_off_axis / 180)) * F->dp;

    /* pointe de flèche : 4 sommets dans le repère de la flèche, tournés de arrow_angle */
    static const float shape[4][2] = {{1, 0}, {-0.6f, -0.7f}, {-0.25f, 0}, {-0.6f, 0.7f}};
    put(F, FM_OP_ARROW); put(F, ax); put(F, ay); put(F, size * 1.25f);
    for (int i = 0; i < 4; i++) {
        float lx = shape[i][0] * size, ly = shape[i][1] * size;
        put(F, ax + lx * c - ly * sn);
        put(F, ay + lx * sn + ly * c);
    }
    float lx = ax - c * size * 2.6f, ly = ay - sn * size * 2.6f;
    char deg[16];
    snprintf(deg, sizeof deg, "%d°", (int)e->target_off_axis);
    text(F, FM_TEXT_GUIDE, lx, ly - 4 * F->dp, name);
    text(F, FM_TEXT_GUIDE, lx, ly + 18 * F->dp, deg);
    (void)view;
}

/*
 * Constellation visée : celle de l'étoile brillante la plus proche de l'axe (≤ 15°), faute
 * de frontières officielles. -1 si aucune.
 */
static int aimed_constellation(frame *F, const fm_snapshot *s)
{
    fm_catalog *c = &F->e->cat;
    /* L'étoile de figure la plus proche (même faible : Table, Octant…), à moins de 15°. */
    float best_dot = cosf(15 * (float)DEG);
    int best = -1;
    for (int k = 0; k < c->ncon; k++) {
        const fm_constellation *con = &c->con_list[k];
        for (int j = 0; j < con->nstars; j++) {
            const float *v = &s->star_vec[3 * con->stars[j]];
            float dot = v[0] * F->view[0] + v[1] * F->view[1] + v[2] * F->view[2];
            if (dot > best_dot) { best_dot = dot; best = k; }
        }
    }
    return best;
}

/*
 * Contour dessiné de la constellation visée, en fondu d'apparition (0,5 s) quand on change
 * de constellation. Sans horloge (now_ms ≤ 0 : tests, aperçus), pas de fondu.
 */
static void outline(frame *F, const fm_snapshot *s, double now_ms)
{
    fm_engine *e = F->e;
    int ci = aimed_constellation(F, s);
    if (ci < 0 || !e->cat.con_list[ci].nopath) { e->outline_con = -1; return; }
    if (ci != e->outline_con) { e->outline_con = ci; e->outline_t0 = now_ms; }
    float t = now_ms > 0 ? (float)((now_ms - e->outline_t0) / 500.0) : 1;
    if (t < 1) e->flags |= FM_FLAG_ANIMATING;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const fm_constellation *k = &e->cat.con_list[ci];
    float alpha = 200 * t * (s->con_vec[3 * ci + 2] < 0 ? 0.45f : 1.f);   /* atténué sous l'horizon */
    int head = F->n;
    put(F, FM_OP_OUTLINE); put(F, alpha); put(F, 0);
    int count = 0, m = 0;
    for (int p = 0; p < k->nopath; p++) {
        float px = 0, py = 0;
        int prev = 0;
        for (int j = 0; j < k->opath_len[p]; j++, m++) {
            const float *u = &k->opts[3 * m];
            float v[3], x, y;
            fm_eqj_to_sensor(&s->conv, u[0], u[1], u[2], v);
            int ok = project(F, v, &x, &y, 0.05f);
            if (ok && prev) { put(F, px); put(F, py); put(F, x); put(F, y); count++; }
            prev = ok; px = x; py = y;
        }
    }
    if (count == 0) F->n = head;
    else if (head + 2 < F->cap) F->ops[head + 2] = (float)count;
}

/*
 * Objet dans le viseur : astre le plus proche du centre de l'écran (rayon 36 dp), en
 * favorisant le Soleil, la Lune, les planètes et les étoiles brillantes. À défaut, la
 * constellation de l'étoile brillante la plus proche de la direction visée.
 */
static void center_object(frame *F, const fm_snapshot *s)
{
    fm_engine *e = F->e;
    fm_catalog *c = &e->cat;
    fm_id best = 0;
    float best_d = 36 * F->dp, x, y;
    for (int b = 0; b < FM_NBODIES; b++) {
        if (!project(F, s->body[b].vec, &x, &y, 0.01f)) continue;
        float d = hypotf(x - F->cx, y - F->cy) - 12 * F->dp;
        if (d < best_d) {
            best_d = d;
            best = b == 0 ? FM_ID(FM_KIND_SUN, 0) : b == 1 ? FM_ID(FM_KIND_MOON, 0) : FM_ID(FM_KIND_PLANET, b - 2);
        }
    }
    float cos_near = 0.995f;   /* ≈ 5,7° autour de l'axe : présélection rapide */
    for (int i = 0; i < c->n; i++) {
        if (c->mag[i] > 5.0f) continue;
        const float *v = &s->star_vec[3 * i];
        if (v[0] * F->view[0] + v[1] * F->view[1] + v[2] * F->view[2] < cos_near) continue;
        if (!project(F, v, &x, &y, 0.01f)) continue;
        float d = hypotf(x - F->cx, y - F->cy) - (5.0f - c->mag[i]) * 2 * F->dp;
        if (d < best_d) { best_d = d; best = FM_ID(FM_KIND_STAR, i); }
    }
    for (int i = 0; s->dso_vec && i < c->ndso; i++) {
        const float *v = &s->dso_vec[3 * i];
        if (v[0] * F->view[0] + v[1] * F->view[1] + v[2] * F->view[2] < cos_near) continue;
        if (!project(F, v, &x, &y, 0.01f)) continue;
        float d = hypotf(x - F->cx, y - F->cy) - 6 * F->dp;
        if (d < best_d) { best_d = d; best = FM_ID(FM_KIND_DSO, i); }
    }
    e->center_area = 0;
    if (!best) {
        int k = aimed_constellation(F, s);
        if (k >= 0) { best = FM_ID(FM_KIND_CONSTELLATION, k); e->center_area = 1; }
    }
    e->center_id = best;
}

fm_id fm_center(fm_engine *e) { return e->center_id; }

/* ---- Image complète ------------------------------------------------------------------- */

static float focal_px(const fm_view *v)
{
    float lng = fmaxf(v->width, v->height), sht = fminf(v->width, v->height);
    float fov = v->fov_long_deg > 1 ? v->fov_long_deg : 80;
    if (v->camera_active && v->camera_aspect > 0) {
        /* L'aperçu (4:3) remplit l'écran en étant rogné (FILL_CENTER). */
        float displayed = fmaxf(lng, sht * v->camera_aspect);
        return displayed / 2 / tanf(fov / 2 * (float)DEG);
    }
    return lng / 2 / tanf(fov / 2 * (float)DEG);
}

int fm_frame(fm_engine *e, const fm_view *view, float *ops, int capacity)
{
    frame F = {0};
    F.ops = ops;
    F.cap = ops ? capacity : 0;
    F.e = e;
    F.w = view->width;
    F.h = view->height;
    F.cx = F.w / 2;
    F.cy = F.h / 2;
    F.dp = view->density > 0 ? view->density : 1;
    F.f = focal_px(view);

    fm_mutex_lock(&e->mu);
    memcpy(F.r, e->rot, sizeof F.r);
    F.view[0] = -F.r[2]; F.view[1] = -F.r[5]; F.view[2] = -F.r[8];
    e->labels_len = 0;
    e->labels[0] = 0;
    e->nlabels = 0;
    e->flags &= FM_FLAG_TARGET_ENTERED;   /* conservé jusqu'à lecture */
    e->last_f = F.f; e->last_cx = F.cx; e->last_cy = F.cy; e->last_dp = F.dp;

    fm_snapshot *s = fm_front(e);
    if (s->valid) {
        e->view_az = fm_wrap360(fm_azimuth(F.view[0], F.view[1]) + s->theta);
        e->view_alt = fm_altitude(F.view[2]);
    }
    if (!view->camera_active) { put(&F, FM_OP_BACKGROUND); put(&F, (float)sky_rgb(s)); }
    ground(&F, view->camera_active);
    if (s->valid) {
        float half_diag = atan2f(hypotf(F.w, F.h) / 2, F.f);
        float cos_limit = cosf(half_diag + 0.05f);
        if (view->show_lines) { outline(&F, s, view->time_ms); constellations(&F, s, cos_limit); }
        deep_sky(&F, s, cos_limit);
        stars(&F, s, cos_limit, view->camera_active);
        cardinals(&F, s);
        bodies(&F, s);
        guide(&F, s, view);
        center_object(&F, s);
    } else {
        e->center_id = 0;
    }
    put(&F, FM_OP_RETICLE); put(&F, F.cx); put(&F, F.cy); put(&F, 14 * F.dp);
    put(&F, (e->center_id && !e->center_area) ? 1.f : 0.f);
    put(&F, FM_OP_END);
    fm_mutex_unlock(&e->mu);
    return F.n;
}

const char *fm_frame_labels(fm_engine *e) { return e->labels; }

int fm_frame_flags(fm_engine *e)
{
    int f = e->flags;
    e->flags &= ~FM_FLAG_TARGET_ENTERED;
    return f;
}

double fm_view_azimuth(fm_engine *e) { return e->view_az; }
double fm_view_altitude(fm_engine *e) { return e->view_alt; }

/* ---- Sélection au toucher ---------------------------------------------------------------- */

fm_id fm_pick(fm_engine *e, float x, float y)
{
    fm_mutex_lock(&e->mu);
    fm_snapshot *s = fm_front(e);
    frame F = {0};
    memcpy(F.r, e->rot, sizeof F.r);
    F.f = e->last_f; F.cx = e->last_cx; F.cy = e->last_cy;
    F.dp = 1;
    F.view[0] = -F.r[2]; F.view[1] = -F.r[5]; F.view[2] = -F.r[8];
    fm_id best = 0;
    if (!s->valid || F.f <= 0) { fm_mutex_unlock(&e->mu); return 0; }
    float dp = e->last_dp > 0 ? e->last_dp : 1;
    float best_d = 44 * dp, px, py;     /* rayon de sélection : 44 dp */

#define CONSIDER(ID, V, BONUS) do { \
        if (project(&F, (V), &px, &py, 0.01f)) { \
            float dd = hypotf(px - x, py - y) - (BONUS); \
            if (dd < best_d) { best_d = dd; best = (ID); } \
        } } while (0)

    for (int b = 0; b < FM_NBODIES; b++) {
        fm_id id = b == 0 ? FM_ID(FM_KIND_SUN, 0) : b == 1 ? FM_ID(FM_KIND_MOON, 0) : FM_ID(FM_KIND_PLANET, b - 2);
        CONSIDER(id, s->body[b].vec, 14 * dp);
    }
    fm_catalog *c = &e->cat;
    for (int i = 0; i < c->n; i++) {
        if (c->mag[i] > 4.5f) continue;
        const float *v = &s->star_vec[3 * i];
        if (v[0] * F.view[0] + v[1] * F.view[1] + v[2] * F.view[2] < 0.3f) continue;
        CONSIDER(FM_ID(FM_KIND_STAR, i), v, (4.5f - c->mag[i]) * 2 * dp);
    }
    for (int i = 0; s->dso_vec && i < c->ndso; i++) {
        const float *v = &s->dso_vec[3 * i];
        if (v[0] * F.view[0] + v[1] * F.view[1] + v[2] * F.view[2] < 0.3f) continue;
        CONSIDER(FM_ID(FM_KIND_DSO, i), v, 8 * dp);
    }
    if (!best) {
        /* Toucher dans une figure : constellation dont le centre est le plus proche. */
        best_d = 140 * dp;
        for (int ci = 0; ci < c->ncon; ci++) CONSIDER(FM_ID(FM_KIND_CONSTELLATION, ci), &s->con_vec[3 * ci], 0);
    }
#undef CONSIDER
    fm_mutex_unlock(&e->mu);
    return best;
}

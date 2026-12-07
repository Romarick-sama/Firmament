/* Moteur : positions des astres, orientation du téléphone, cibles, recalage. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

void fm_catalog_init_bodies(fm_catalog *c);
void fm_catalog_free(fm_catalog *c);

fm_engine *fm_create(void)
{
    fm_engine *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    fm_mutex_init(&e->mu);
    fm_catalog_init_bodies(&e->cat);
    e->lat = 48.8566; e->lon = 2.3522; e->alt_m = 35; e->loc_default = 1;
    e->rot[0] = e->rot[4] = e->rot[8] = 1;
    e->guide_rise_ms = -1;
    e->outline_con = -1;
    e->labels_cap = 4096;
    e->labels = calloc(1, e->labels_cap);
    return e;
}

void fm_destroy(fm_engine *e)
{
    if (!e) return;
    fm_catalog_free(&e->cat);
    for (int i = 0; i < 2; i++) { free(e->snaps[i].star_vec); free(e->snaps[i].con_vec); free(e->snaps[i].dso_vec); }
    free(e->labels);
    fm_mutex_destroy(&e->mu);
    free(e);
}

void fm_set_location(fm_engine *e, double lat, double lon, double alt_m, int is_default)
{
    fm_mutex_lock(&e->mu);
    e->lat = lat; e->lon = lon; e->alt_m = alt_m; e->loc_default = is_default;
    fm_mutex_unlock(&e->mu);
}

void fm_set_declination(fm_engine *e, double deg)
{
    fm_mutex_lock(&e->mu);
    e->decl = deg;
    fm_mutex_unlock(&e->mu);
}

void fm_set_azimuth_offset(fm_engine *e, double deg)
{
    fm_mutex_lock(&e->mu);
    e->offset = fm_wrap180(deg);
    fm_mutex_unlock(&e->mu);
}

double fm_get_azimuth_offset(fm_engine *e)
{
    fm_mutex_lock(&e->mu);
    double v = e->offset;
    fm_mutex_unlock(&e->mu);
    return v;
}

/* ---- Calcul des positions ------------------------------------------------------------- */

/* Vecteur J2000 → repère capteur, avec réfraction atmosphérique. */
void fm_eqj_to_sensor(const fm_conv *k, double x, double y, double z, float *out)
{
    double hn = k->r[0][0] * x + k->r[1][0] * y + k->r[2][0] * z;
    double hw = k->r[0][1] * x + k->r[1][1] * y + k->r[2][1] * z;
    double hu = k->r[0][2] * x + k->r[1][2] * y + k->r[2][2] * z;
    double e = -hw, n = hn;
    /* Même modèle de réfraction qu'Astronomy_Horizon() (utilisé pour le Soleil et les planètes). */
    double alt = fm_altitude(hu);
    double alt2 = alt + Astronomy_Refraction(REFRACTION_NORMAL, alt);
    if (alt2 > 90) alt2 = 90;
    double h = sqrt(e * e + n * n);
    if (h > 1e-9) { double s = cos(alt2 * DEG) / h; e *= s; n *= s; }
    hu = sin(alt2 * DEG);
    /* azimut capteur = azimut vrai - theta */
    out[0] = (float)(e * k->ct - n * k->st);
    out[1] = (float)(n * k->ct + e * k->st);
    out[2] = (float)hu;
}

void fm_update(fm_engine *e, double unix_ms)
{
    fm_catalog *c = &e->cat;
    fm_mutex_lock(&e->mu);
    fm_snapshot *s = &e->snaps[1 - e->front];
    s->lat = e->lat; s->lon = e->lon; s->alt_m = e->alt_m; s->loc_default = e->loc_default;
    s->decl = e->decl;
    s->theta = e->decl + e->offset;
    fm_mutex_unlock(&e->mu);

    s->unix_ms = unix_ms;
    s->time = fm_time(unix_ms);
    s->observer = Astronomy_MakeObserver(s->lat, s->lon, s->alt_m);

    fm_conv k;
    astro_rotation_t rot = Astronomy_Rotation_EQJ_HOR(&s->time, s->observer);
    memcpy(k.r, rot.rot, sizeof k.r);
    k.ct = cos(s->theta * DEG);
    k.st = sin(s->theta * DEG);

    for (int i = 0; i < c->n; i++)
        fm_eqj_to_sensor(&k, c->eqj[3 * i], c->eqj[3 * i + 1], c->eqj[3 * i + 2], &s->star_vec[3 * i]);
    for (int i = 0; i < c->ncon; i++) {
        const double *v = c->con_list[i].center;
        fm_eqj_to_sensor(&k, v[0], v[1], v[2], &s->con_vec[3 * i]);
    }
    for (int i = 0; i < c->ndso; i++) {
        const double *v = c->dso[i].eqj;
        fm_eqj_to_sensor(&k, v[0], v[1], v[2], &s->dso_vec[3 * i]);
    }

    for (int b = 0; b < FM_NBODIES; b++) {
        fm_body *o = &s->body[b];
        astro_equatorial_t eq = Astronomy_Equator(FM_BODIES[b], &s->time, s->observer, EQUATOR_OF_DATE, ABERRATION);
        astro_horizon_t hor = Astronomy_Horizon(&s->time, s->observer, eq.ra, eq.dec, REFRACTION_NORMAL);
        astro_illum_t ill = Astronomy_Illumination(FM_BODIES[b], s->time);
        o->az = hor.azimuth;
        o->alt = hor.altitude;
        fm_enu(hor.azimuth - s->theta, hor.altitude, o->vec);
        o->mag = ill.status == ASTRO_SUCCESS ? ill.mag : 0;
        o->phase_fraction = ill.status == ASTRO_SUCCESS ? ill.phase_fraction : 1;
        o->phase_angle = ill.status == ASTRO_SUCCESS ? ill.phase_angle : 0;
        o->dist_au = eq.dist;
        double km = eq.dist * KM_PER_AU;
        o->radius_deg = b == 0 ? atan(695700.0 / km) * RAD : b == 1 ? atan(1737.4 / km) * RAD : 0;
    }
    s->conv = k;
    astro_angle_result_t ph = Astronomy_MoonPhase(s->time);
    s->moon_phase_deg = ph.angle;
    s->valid = 1;

    fm_mutex_lock(&e->mu);
    e->front = 1 - e->front;
    fm_mutex_unlock(&e->mu);
}

/* ---- Objets ------------------------------------------------------------------------- */

static int body_slot(fm_id id)
{
    switch (FM_ID_KIND(id)) {
    case FM_KIND_SUN: return 0;
    case FM_KIND_MOON: return 1;
    case FM_KIND_PLANET: return FM_ID_INDEX(id) < 7 ? 2 + FM_ID_INDEX(id) : -1;
    default: return -1;
    }
}

int fm_target_vec(fm_engine *e, const fm_snapshot *s, fm_id id, float out[3])
{
    if (!s->valid) return 0;
    int k = FM_ID_KIND(id), i = FM_ID_INDEX(id);
    const float *v = NULL;
    if (k == FM_KIND_STAR && i < e->cat.n) v = &s->star_vec[3 * i];
    else if (k == FM_KIND_CONSTELLATION && i < e->cat.ncon) v = &s->con_vec[3 * i];
    else if (k == FM_KIND_DSO && i < e->cat.ndso && s->dso_vec) v = &s->dso_vec[3 * i];
    else if (body_slot(id) >= 0) v = s->body[body_slot(id)].vec;
    if (!v) return 0;
    out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
    return 1;
}

static int altaz_locked(fm_engine *e, fm_id id, double *az, double *alt)
{
    fm_snapshot *s = fm_front(e);
    int b = body_slot(id);
    if (b >= 0 && s->valid) { *az = s->body[b].az; *alt = s->body[b].alt; return 1; }
    float v[3];
    if (!fm_target_vec(e, s, id, v)) return 0;
    *az = fm_wrap360(fm_azimuth(v[0], v[1]) + s->theta);
    *alt = fm_altitude(v[2]);
    return 1;
}

int fm_altaz(fm_engine *e, fm_id id, double *az, double *alt)
{
    fm_mutex_lock(&e->mu);
    int ok = altaz_locked(e, id, az, alt);
    fm_mutex_unlock(&e->mu);
    return ok;
}

void fm_set_target(fm_engine *e, fm_id id)
{
    fm_mutex_lock(&e->mu);
    if (id != e->target) {
        e->target = id;
        e->target_visible = 0;
        e->arrow_init = 0;
        e->guide_rise_ms = -1;
        e->guide_rise_for = 0;
    }
    fm_mutex_unlock(&e->mu);
}

fm_id fm_get_target(fm_engine *e) { return e->target; }
int fm_target_visible(fm_engine *e) { return e->target_visible; }
float fm_target_off_axis(fm_engine *e) { return e->target_off_axis; }

/* ---- Orientation ------------------------------------------------------------------------ */

/* Adapte le repère si l'écran n'est pas dans son orientation naturelle. */
static void remap(const float in[9], int rotation, float out[9])
{
    for (int r = 0; r < 3; r++) {
        float c0 = in[3 * r], c1 = in[3 * r + 1], c2 = in[3 * r + 2];
        switch (rotation & 3) {
        case 1: out[3 * r] = c1; out[3 * r + 1] = -c0; break;    /* AXIS_Y, AXIS_MINUS_X */
        case 2: out[3 * r] = -c0; out[3 * r + 1] = -c1; break;   /* AXIS_MINUS_X, AXIS_MINUS_Y */
        case 3: out[3 * r] = -c1; out[3 * r + 1] = c0; break;    /* AXIS_MINUS_Y, AXIS_X */
        default: out[3 * r] = c0; out[3 * r + 1] = c1; break;
        }
        out[3 * r + 2] = c2;
    }
}

void fm_orient_matrix(fm_engine *e, const float raw[9], int display_rotation)
{
    float m[9];
    remap(raw, display_rotation, m);
    fm_mutex_lock(&e->mu);
    memcpy(e->rot, m, sizeof m);
    e->has_rot = 1;
    fm_mutex_unlock(&e->mu);
}

/*
 * Quaternion du capteur TYPE_ROTATION_VECTOR, lissé : fort au repos (supprime le
 * tremblement), faible pendant les mouvements rapides (pas de retard).
 */
void fm_orient_rotation_vector(fm_engine *e, float x, float y, float z, float w, int display_rotation)
{
    float *q = e->q;
    if (!e->q_init) {
        q[0] = x; q[1] = y; q[2] = z; q[3] = w;
        e->q_init = 1;
    } else {
        float dot = q[0] * x + q[1] * y + q[2] * z + q[3] * w;
        if (dot < 0) { x = -x; y = -y; z = -z; w = -w; dot = -dot; }
        float angle = 2.0f * acosf(dot > 1 ? 1 : dot);
        float a = 0.08f + angle / 0.15f;
        if (a > 1) a = 1;
        q[0] += a * (x - q[0]); q[1] += a * (y - q[1]); q[2] += a * (z - q[2]); q[3] += a * (w - q[3]);
        float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (int i = 0; i < 4; i++) q[i] /= n;
    }
    /* Même formule que SensorManager.getRotationMatrixFromVector */
    float q1 = q[0], q2 = q[1], q3 = q[2], q0 = q[3];
    float r[9] = {
        1 - 2 * q2 * q2 - 2 * q3 * q3, 2 * q1 * q2 - 2 * q3 * q0, 2 * q1 * q3 + 2 * q2 * q0,
        2 * q1 * q2 + 2 * q3 * q0, 1 - 2 * q1 * q1 - 2 * q3 * q3, 2 * q2 * q3 - 2 * q1 * q0,
        2 * q1 * q3 - 2 * q2 * q0, 2 * q2 * q3 + 2 * q1 * q0, 1 - 2 * q1 * q1 - 2 * q2 * q2};
    fm_orient_matrix(e, r, display_rotation);
}

static void cross(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
    fm_normalize3(o);
}

void fm_orient_aim(fm_engine *e, double az_true, double alt, double roll)
{
    fm_mutex_lock(&e->mu);
    double theta = fm_front(e)->valid ? fm_front(e)->theta : e->decl + e->offset;
    fm_mutex_unlock(&e->mu);
    float v[3], up[3], back[3], right[3];
    fm_enu(az_true - theta, alt, v);
    up[0] = -v[2] * v[0]; up[1] = -v[2] * v[1]; up[2] = 1 - v[2] * v[2];
    fm_normalize3(up);
    back[0] = -v[0]; back[1] = -v[1]; back[2] = -v[2];
    cross(up, back, right);
    float c = (float)cos(roll * DEG), s = (float)sin(roll * DEG);
    float r2[3], u2[3];
    for (int i = 0; i < 3; i++) { r2[i] = right[i] * c + up[i] * s; u2[i] = up[i] * c - right[i] * s; }
    float m[9] = {r2[0], u2[0], back[0], r2[1], u2[1], back[1], r2[2], u2[2], back[2]};
    fm_orient_matrix(e, m, 0);
}

int fm_has_orientation(fm_engine *e) { return e->has_rot; }

/* ---- Recalage de la boussole ---------------------------------------------------------- */

int fm_calibrate(fm_engine *e, char *msg, int size)
{
    fm_buf b = {msg, size, 0};
    if (size > 0) msg[0] = 0;
    fm_mutex_lock(&e->mu);
    fm_snapshot *s = fm_front(e);
    fm_catalog *c = &e->cat;
    float view[3] = {-e->rot[2], -e->rot[5], -e->rot[8]};
    fm_id best = 0;
    double best_ang = 25.0;
    float best_v[3] = {0, 0, 0};

    /* Candidats : cible guidée, Soleil, Lune, planètes brillantes, étoiles de magnitude < 1,6. */
    int total = 1 + FM_NBODIES + c->n;
    for (int t = 0; s->valid && t < total; t++) {
        fm_id id;
        if (t == 0) {
            id = e->target;
            if (!id || FM_ID_KIND(id) == FM_KIND_CONSTELLATION || FM_ID_KIND(id) == FM_KIND_DSO) continue;
        } else if (t <= FM_NBODIES) {
            int bi = t - 1;
            if (s->body[bi].mag > 3.0) continue;
            id = bi == 0 ? FM_ID(FM_KIND_SUN, 0) : bi == 1 ? FM_ID(FM_KIND_MOON, 0) : FM_ID(FM_KIND_PLANET, bi - 2);
        } else {
            int si = t - 1 - FM_NBODIES;
            if (c->mag[si] >= 1.6f) continue;
            id = FM_ID(FM_KIND_STAR, si);
        }
        float v[3];
        if (!fm_target_vec(e, s, id, v)) continue;
        double d = v[0] * view[0] + v[1] * view[1] + v[2] * view[2];
        double ang = acos(d > 1 ? 1 : d < -1 ? -1 : d) * RAD;
        if (ang < best_ang) { best_ang = ang; best = id; memcpy(best_v, v, sizeof v); }
    }
    if (!best) {
        fm_mutex_unlock(&e->mu);
        fm_bprintf(&b, "Placez le Soleil, la Lune, une planète ou une étoile brillante au centre du viseur, puis touchez Recaler.");
        return 0;
    }
    double delta = fm_wrap180(fm_azimuth(best_v[0], best_v[1]) - fm_azimuth(view[0], view[1]));
    e->offset = fm_wrap180(e->offset + delta);
    fm_mutex_unlock(&e->mu);
    fm_bprintf(&b, "Recalé sur %s (correction ", fm_name(e, best));
    fm_bnum(&b, delta, 1);
    fm_bprintf(&b, "°). Appui long pour annuler.");
    return 1;
}

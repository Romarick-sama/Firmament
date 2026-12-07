/* Fiches d'information, lever/coucher, textes de la barre d'état et du guidage. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "internal.h"

/* Instant et observateur de l'instantané courant, copiés sous verrou. */
typedef struct {
    int valid;
    astro_time_t time;
    astro_observer_t observer;
    double unix_ms;
    fm_body body[FM_NBODIES];
    double moon_phase;
} ctx;

static ctx take(fm_engine *e)
{
    ctx c;
    fm_mutex_lock(&e->mu);
    fm_snapshot *s = fm_front(e);
    c.valid = s->valid;
    c.time = s->time;
    c.observer = s->observer;
    c.unix_ms = s->unix_ms;
    memcpy(c.body, s->body, sizeof c.body);
    c.moon_phase = s->moon_phase_deg;
    fm_mutex_unlock(&e->mu);
    return c;
}

static astro_body_t astro_body_for(fm_engine *e, fm_id id)
{
    fm_catalog *c = &e->cat;
    int i = FM_ID_INDEX(id);
    switch (FM_ID_KIND(id)) {
    case FM_KIND_SUN: return BODY_SUN;
    case FM_KIND_MOON: return BODY_MOON;
    case FM_KIND_PLANET: return FM_BODIES[2 + i];
    case FM_KIND_STAR:
        Astronomy_DefineStar(BODY_STAR1, c->ra[i] / 15.0, c->dec[i], 1000.0);
        return BODY_STAR1;
    case FM_KIND_CONSTELLATION:
        Astronomy_DefineStar(BODY_STAR1, c->con_list[i].center_ra_h, c->con_list[i].center_dec, 1000.0);
        return BODY_STAR1;
    case FM_KIND_DSO:
        Astronomy_DefineStar(BODY_STAR1, c->dso[i].ra / 15.0, c->dso[i].dec, 1000.0);
        return BODY_STAR1;
    default: return BODY_INVALID;
    }
}

/* rise/set en ms Unix, 0 si aucun dans les 24 h. */
static void rise_set(fm_engine *e, const ctx *c, fm_id id, double *rise, double *set)
{
    *rise = *set = 0;
    astro_body_t b = astro_body_for(e, id);
    if (b == BODY_INVALID) return;
    astro_search_result_t r = Astronomy_SearchRiseSet(b, c->observer, DIRECTION_RISE, c->time, 1.0);
    astro_search_result_t s = Astronomy_SearchRiseSet(b, c->observer, DIRECTION_SET, c->time, 1.0);
    if (r.status == ASTRO_SUCCESS) *rise = fm_unix_ms(r.time);
    if (s.status == ASTRO_SUCCESS) *set = fm_unix_ms(s.time);
}

static const char *phase_name(double deg)
{
    if (deg < 10 || deg >= 350) return "Nouvelle lune";
    if (deg < 80) return "Premier croissant";
    if (deg < 100) return "Premier quartier";
    if (deg < 170) return "Gibbeuse croissante";
    if (deg < 190) return "Pleine lune";
    if (deg < 260) return "Gibbeuse décroissante";
    if (deg < 280) return "Dernier quartier";
    return "Dernier croissant";
}

/* Ajoute au plus max faits (séparés par '\n'), chacun sur sa ligne. */
static void bfacts(fm_buf *b, const char *facts, int max)
{
    if (!facts) return;
    const char *p = facts;
    for (int n = 0; *p && n < max; n++) {
        const char *e = strchr(p, '\n');
        int l = e ? (int)(e - p) : (int)strlen(p);
        fm_bprintf(b, "%.*s\n", l, p);
        if (!e) break;
        p = e + 1;
    }
}

/*
 * Distance d'après la parallaxe du BSC5. Ces parallaxes (antérieures à Hipparcos) ne sont
 * fiables que pour les étoiles proches : au-delà d'environ 80 années-lumière, on n'affiche
 * rien (les étoiles célèbres ont leur distance dans facts.json).
 */
#define MIN_PLX 0.04f

static void bdistance(fm_buf *b, float plx)
{
    if (plx < MIN_PLX) return;
    double ly = 3.2616 / plx;
    if (ly >= 100) ly = floor(ly / 10 + 0.5) * 10;
    fm_bprintf(b, "Distance : ≈ ");
    fm_bthousands(b, (long long)(ly + 0.5));
    fm_bprintf(b, " années-lumière\n");
}

static const char *con_name(fm_catalog *cat, const char *abbr)
{
    for (int k = 0; k < cat->ncon; k++)
        if (strcmp(cat->con_list[k].abbr, abbr) == 0) return cat->con_list[k].fr;
    return NULL;
}

/* « 37 500 années-lumière », « 2,5 millions d'années-lumière » */
static void blight_years(fm_buf *b, double ly)
{
    if (ly >= 1e6) {
        fm_bnum(b, ly / 1e6, ly >= 1e7 ? 0 : 1);
        fm_bprintf(b, " millions d'années-lumière");
    } else {
        fm_bthousands(b, (long long)(ly + 0.5));
        fm_bprintf(b, " années-lumière");
    }
}

/* Instrument nécessaire, d'après la magnitude (approximatif pour les objets étendus). */
static const char *dso_visibility(float mag)
{
    if (mag < 4.5f) return "Visible à l'œil nu";
    if (mag < 6.5f) return "À l'œil nu sous un ciel noir, facile aux jumelles";
    if (mag < 8.5f) return "Visible aux jumelles";
    return "Petit télescope conseillé";
}

static void bkm(fm_buf *b, double km)
{
    if (km > 1e8) { fm_bnum(b, km / 1e6, 1); fm_bprintf(b, " millions de km"); }
    else { fm_bthousands(b, (long long)(km / 100 + 0.5) * 100); fm_bprintf(b, " km"); }
}

int fm_info(fm_engine *e, fm_id id, char *out, int size)
{
    fm_buf b = {out, size, 0};
    if (size > 0) out[0] = 0;
    ctx c = take(e);
    if (!c.valid || !id) return 0;
    fm_catalog *cat = &e->cat;
    int kind = FM_ID_KIND(id), idx = FM_ID_INDEX(id);
    double az = 0, alt = 0;
    fm_altaz(e, id, &az, &alt);
    double rise, set;
    rise_set(e, &c, id, &rise, &set);

    /* Titre et sous-titre */
    fm_bprintf(&b, "%s\n", fm_name(e, id));
    if (kind == FM_KIND_MOON) {
        fm_bprintf(&b, "Lune · %s\n", phase_name(c.moon_phase));
    } else if (kind == FM_KIND_STAR) {
        fm_bprintf(&b, "Étoile");
        if (cat->name[idx] >= 0) fm_bprintf(&b, " · %s", cat->desig[idx]);
        for (int k = 0; k < cat->ncon; k++)
            if (strcmp(cat->con_list[k].abbr, cat->con[idx]) == 0) fm_bprintf(&b, " · %s", cat->con_list[k].fr);
        fm_bprintf(&b, "\n");
    } else if (kind == FM_KIND_CONSTELLATION) {
        const fm_constellation *k = &cat->con_list[idx];
        fm_bprintf(&b, "%s · %s (%s)\n", k->type ? k->type : "Constellation", k->latin, k->abbr);
    } else if (kind == FM_KIND_DSO) {
        const fm_dso *d = &cat->dso[idx];
        const char *cn = con_name(cat, d->con);
        fm_bprintf(&b, "%s", d->type);
        if (strcmp(d->names.name, d->label) != 0) fm_bprintf(&b, " · %s", d->label);
        if (cn) fm_bprintf(&b, " · %s", cn);
        fm_bprintf(&b, "\n");
    } else {
        int slot = kind == FM_KIND_SUN ? 0 : 2 + idx;
        fm_bprintf(&b, "%s\n", cat->body_type[slot] ? cat->body_type[slot] : fm_kind_label(kind));
    }

    /* Position, lever et coucher */
    fm_bprintf(&b, "Direction : %.0f° (%s) · hauteur %+.0f°\n", az, fm_compass(az), alt);
    if (!rise && !set) {
        fm_bprintf(&b, alt > 0 ? "Toujours au-dessus de l'horizon aujourd'hui\n"
                               : "Ne se lève pas aujourd'hui depuis votre position\n");
    } else {
        if (rise) { fm_bprintf(&b, "Lever "); fm_bwhen(&b, rise, c.unix_ms); }
        if (rise && set) fm_bprintf(&b, " · ");
        if (set) { fm_bprintf(&b, "Coucher "); fm_bwhen(&b, set, c.unix_ms); }
        fm_bprintf(&b, "\n");
    }

    switch (kind) {
    case FM_KIND_SUN: {
        fm_bprintf(&b, "Distance : ");
        bkm(&b, c.body[0].dist_au * KM_PER_AU);
        fm_bprintf(&b, "\n");
        bfacts(&b, cat->body_facts[0], 10);
        fm_bprintf(&b, "⚠ Ne regardez jamais le Soleil directement, ni à travers un instrument.\n");
        break;
    }
    case FM_KIND_MOON: {
        const fm_body *m = &c.body[1];
        fm_bprintf(&b, "Éclairée à %.0f %% · âge ", m->phase_fraction * 100);
        fm_bnum(&b, c.moon_phase / 360.0 * 29.530588, 1);
        fm_bprintf(&b, " j\nDistance : ");
        bkm(&b, m->dist_au * KM_PER_AU);
        fm_bprintf(&b, "\nMagnitude : ");
        fm_bnum(&b, m->mag, 1);
        fm_bprintf(&b, "\n");
        astro_search_result_t full = Astronomy_SearchMoonPhase(180, c.time, 40);
        astro_search_result_t nw = Astronomy_SearchMoonPhase(0, c.time, 40);
        if (full.status == ASTRO_SUCCESS) {
            fm_bprintf(&b, "Prochaine pleine lune : ");
            fm_bdate(&b, fm_unix_ms(full.time));
            fm_bprintf(&b, "\n");
        }
        if (nw.status == ASTRO_SUCCESS) {
            fm_bprintf(&b, "Prochaine nouvelle lune : ");
            fm_bdate(&b, fm_unix_ms(nw.time));
            fm_bprintf(&b, "\n");
        }
        bfacts(&b, cat->body_facts[1], 10);
        break;
    }
    case FM_KIND_PLANET: {
        const fm_body *p = &c.body[2 + idx];
        fm_bprintf(&b, "Magnitude : ");
        fm_bnum(&b, p->mag, 1);
        fm_bprintf(&b, " · éclairée à %.0f %%\nDistance : ", p->phase_fraction * 100);
        fm_bnum(&b, p->dist_au, 2);
        fm_bprintf(&b, " UA (");
        bkm(&b, p->dist_au * KM_PER_AU);
        double minutes = p->dist_au * 499.005 / 60.0;
        fm_bprintf(&b, ")\nLumière partie il y a ");
        if (minutes < 120) fm_bprintf(&b, "%.0f min\n", minutes);
        else { fm_bnum(&b, minutes / 60, 1); fm_bprintf(&b, " h\n"); }
        bfacts(&b, cat->body_facts[2 + idx], 10);
        break;
    }
    case FM_KIND_STAR:
        fm_bprintf(&b, "Magnitude : ");
        fm_bnum(&b, cat->mag[idx], 1);
        fm_bprintf(&b, " · HR %d\n", cat->hr[idx]);
        fm_bprintf(&b, "Type : %s%s%s%s\n", cat->stype[idx], cat->sp[idx][0] ? " (" : "", cat->sp[idx], cat->sp[idx][0] ? ")" : "");
        bdistance(&b, cat->plx[idx]);
        bfacts(&b, cat->star_facts[idx], 10);
        break;
    case FM_KIND_CONSTELLATION: {
        const fm_constellation *k = &cat->con_list[idx];
        int best = -1;
        for (int i = 0; i < k->nstars; i++)
            if (best < 0 || cat->mag[k->stars[i]] < cat->mag[best]) best = k->stars[i];
        if (best >= 0) {
            fm_bprintf(&b, "Étoile la plus brillante : %s (mag ", fm_name(e, FM_ID(FM_KIND_STAR, best)));
            fm_bnum(&b, cat->mag[best], 1);
            fm_bprintf(&b, ")\n");
        }
        fm_bprintf(&b, "%d étoiles dans la figure\n", k->nstars);
        bfacts(&b, k->facts, 10);
        break;
    }
    case FM_KIND_DSO: {
        const fm_dso *d = &cat->dso[idx];
        fm_bprintf(&b, "Magnitude : ");
        fm_bnum(&b, d->mag, 1);
        fm_bprintf(&b, " · %s\nTaille apparente : ", dso_visibility(d->mag));
        fm_bnum(&b, d->size, d->size < 10 ? 1 : 0);
        fm_bprintf(&b, "′");
        if (d->size >= 60) { fm_bprintf(&b, " (≈ "); fm_bnum(&b, d->size / 60, 1); fm_bprintf(&b, "°)"); }
        if (d->dist_ly > 0) { fm_bprintf(&b, "\nDistance : ≈ "); blight_years(&b, d->dist_ly); }
        fm_bprintf(&b, "\n");
        bfacts(&b, d->facts, 10);
        break;
    }
    }
    if (b.len > 0 && out[b.len - 1] == '\n') out[--b.len] = 0;
    return b.len;
}

/* Lever de la cible guidée : recalculé quand la cible change, puis chaque minute. */
void fm_refresh_guide(fm_engine *e)
{
    fm_id id = e->target;
    if (!id) return;
    ctx c = take(e);
    if (!c.valid) return;
    if (id == e->guide_rise_for && c.unix_ms - e->guide_rise_at < 60000) return;
    double rise, set, az, alt;
    rise_set(e, &c, id, &rise, &set);
    fm_altaz(e, id, &az, &alt);
    fm_mutex_lock(&e->mu);
    if (e->target == id) {
        e->guide_rise_ms = rise;
        e->guide_alt = alt;
        e->guide_rise_for = id;
        e->guide_rise_at = c.unix_ms;
    }
    fm_mutex_unlock(&e->mu);
}

int fm_guide_text(fm_engine *e, double now_ms, char *out, int size)
{
    fm_buf b = {out, size, 0};
    if (size > 0) out[0] = 0;
    fm_id id = e->target;
    if (!id) return 0;
    double az, alt;
    if (!fm_altaz(e, id, &az, &alt)) return 0;
    const char *name = fm_name(e, id);
    int off = (int)e->target_off_axis;
    double rise = e->guide_rise_for == id ? e->guide_rise_ms : -1;

    if (e->target_visible) {
        fm_bprintf(&b, "◎ %s est dans le champ", name);
        if (alt < 0) fm_bprintf(&b, ", sous l'horizon");
    } else if (alt < 0) {
        fm_bprintf(&b, "➤ %s · %d° · sous l'horizon", name, off);
    } else {
        fm_bprintf(&b, "➤ %s · tournez de %d° en suivant la flèche", name, off);
    }
    if (alt < 0) {
        if (rise > 0) { fm_bprintf(&b, " · se lève "); fm_bwhen(&b, rise, now_ms); }
        else if (rise == 0) fm_bprintf(&b, " · ne se lève pas dans les 24 h");
    }
    return b.len;
}

int fm_status_text(fm_engine *e, double now_ms, char *out, int size)
{
    fm_buf b = {out, size, 0};
    if (size > 0) out[0] = 0;
    fm_mutex_lock(&e->mu);
    double lat = e->lat, lon = e->lon, az = e->view_az, alt = e->view_alt;
    int def = e->loc_default;
    fm_mutex_unlock(&e->mu);
    fm_bprintf(&b, "Visée %3.0f° %-3s · hauteur %+3.0f°\n", az, fm_compass(az), alt);
    fm_bnum(&b, fabs(lat), 3);
    fm_bprintf(&b, "°%s ", lat >= 0 ? "N" : "S");
    fm_bnum(&b, fabs(lon), 3);
    fm_bprintf(&b, "°%s%s · ", lon >= 0 ? "E" : "O", def ? " (position par défaut)" : "");
    time_t t = (time_t)(now_ms / 1000);
    struct tm tm;
    fm_localtime(&t, &tm);
    fm_bprintf(&b, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    return b.len;
}

int fm_center_text(fm_engine *e, char *out, int size)
{
    fm_buf b = {out, size, 0};
    if (size > 0) out[0] = 0;
    fm_id id = e->center_id;
    if (!id) return 0;
    fm_catalog *cat = &e->cat;
    int kind = FM_ID_KIND(id), idx = FM_ID_INDEX(id);
    fm_bprintf(&b, "%s\n", fm_name(e, id));
    switch (kind) {
    case FM_KIND_SUN:
    case FM_KIND_PLANET: {
        int slot = kind == FM_KIND_SUN ? 0 : 2 + idx;
        fm_bprintf(&b, "%s\n", cat->body_type[slot] ? cat->body_type[slot] : fm_kind_label(kind));
        bfacts(&b, cat->body_facts[slot], 3);
        break;
    }
    case FM_KIND_MOON: {
        fm_mutex_lock(&e->mu);
        double phase = fm_front(e)->moon_phase_deg, frac = fm_front(e)->body[1].phase_fraction;
        fm_mutex_unlock(&e->mu);
        fm_bprintf(&b, "%s · %s\nÉclairée à %.0f %%\n", cat->body_type[1] ? cat->body_type[1] : "Lune",
                   phase_name(phase), frac * 100);
        bfacts(&b, cat->body_facts[1], 2);
        break;
    }
    case FM_KIND_STAR: {
        fm_bprintf(&b, "%s", cat->stype[idx]);
        if (cat->sp[idx][0]) fm_bprintf(&b, " · %s", cat->sp[idx]);
        const char *cn = con_name(cat, cat->con[idx]);
        if (cn) fm_bprintf(&b, " · %s", cn);
        fm_bprintf(&b, "\nMagnitude ");
        fm_bnum(&b, cat->mag[idx], 1);
        if (cat->plx[idx] >= MIN_PLX) {
            double ly = 3.2616 / cat->plx[idx];
            if (ly >= 100) ly = floor(ly / 10 + 0.5) * 10;
            fm_bprintf(&b, " · à ≈ ");
            fm_bthousands(&b, (long long)(ly + 0.5));
            fm_bprintf(&b, " années-lumière");
        }
        fm_bprintf(&b, "\n");
        bfacts(&b, cat->star_facts[idx], 2);
        break;
    }
    case FM_KIND_CONSTELLATION: {
        const fm_constellation *k = &cat->con_list[idx];
        fm_bprintf(&b, "%s%s\n", e->center_area ? "Vous visez · " : "", k->type ? k->type : "Constellation");
        bfacts(&b, k->facts, 3);
        break;
    }
    case FM_KIND_DSO: {
        const fm_dso *d = &cat->dso[idx];
        const char *cn = con_name(cat, d->con);
        fm_bprintf(&b, "%s", d->type);
        if (strcmp(d->names.name, d->label) != 0) fm_bprintf(&b, " · %s", d->label);
        if (cn) fm_bprintf(&b, " · %s", cn);
        fm_bprintf(&b, "\nMagnitude ");
        fm_bnum(&b, d->mag, 1);
        if (d->dist_ly > 0) { fm_bprintf(&b, " · à ≈ "); blight_years(&b, d->dist_ly); }
        fm_bprintf(&b, "\n%s\n", dso_visibility(d->mag));
        bfacts(&b, d->facts, 2);
        break;
    }
    }
    if (b.len > 0 && out[b.len - 1] == '\n') out[--b.len] = 0;
    return b.len;
}

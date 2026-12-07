/* Structures internes et utilitaires partagés du cœur Firmament. */
#ifndef FM_INTERNAL_H
#define FM_INTERNAL_H

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* Portabilité : mutex et heure locale (POSIX sur Android/Linux, Win32 sous Windows). */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
typedef CRITICAL_SECTION fm_mutex;
#define fm_mutex_init(m) InitializeCriticalSection(m)
#define fm_mutex_destroy(m) DeleteCriticalSection(m)
#define fm_mutex_lock(m) EnterCriticalSection(m)
#define fm_mutex_unlock(m) LeaveCriticalSection(m)
#define fm_localtime(t, tm) localtime_s((tm), (t))
#else
#include <pthread.h>
typedef pthread_mutex_t fm_mutex;
#define fm_mutex_init(m) pthread_mutex_init((m), NULL)
#define fm_mutex_destroy(m) pthread_mutex_destroy(m)
#define fm_mutex_lock(m) pthread_mutex_lock(m)
#define fm_mutex_unlock(m) pthread_mutex_unlock(m)
#define fm_localtime(t, tm) localtime_r((t), (tm))
#endif

#include "firmament.h"
#include "astronomy.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define DEG (M_PI / 180.0)
#define RAD (180.0 / M_PI)
#define FM_NBODIES 9          /* Soleil, Lune, 7 planètes */
#define FM_MAX_HR 10000

/* ---- Catalogue -------------------------------------------------------------------- */

typedef struct {
    char *name;     /* nom affiché */
    char *aliases;  /* autres noms, séparés par ", " (peut être vide) */
    char *keys;     /* clés de recherche normalisées, séparées par '|' */
} fm_names;

typedef struct {
    char abbr[4];
    char *latin, *fr;
    fm_names names;
    int nseg;       /* nombre de segments */
    int *seg;       /* 2*nseg indices d'étoiles */
    int nstars;
    int *stars;
    double center[3];   /* vecteur unitaire J2000 */
    double center_ra_h, center_dec;
    char *type, *facts; /* fiche de connaissances (facts.txt), faits séparés par '\n' */
    int nopath;         /* contour dessiné (outlines.txt) : nombre de tracés */
    int *opath_len;     /* points par tracé */
    float *opts;        /* 3 × points, vecteurs unitaires J2000 */
} fm_constellation;

typedef struct {
    char label[8];          /* « M31 » */
    int shape;              /* FM_DSO_* */
    char con[4];
    double ra, dec;         /* degrés, J2000 */
    double eqj[3];
    float mag, size;        /* taille : minutes d'arc */
    double dist_ly;
    char *type, *facts;
    fm_names names;
} fm_dso;

typedef struct {
    int n;
    int *hr;
    double *ra, *dec;       /* degrés, J2000 */
    double *eqj;            /* vecteurs unitaires, 3n */
    float *mag;
    uint32_t *rgb;
    char (*con)[4];
    char **desig;           /* « α Ori », « 41 Ari », « HR 1234 » */
    char **sp;              /* type spectral court, « M1 Ia » */
    char **stype;           /* « Supergéante rouge » */
    float *plx;             /* parallaxe (seconde d'arc), 0 si inconnue */
    char **star_facts;      /* faits remarquables (NULL si aucun) */
    int *name;              /* index dans star_names, ou -1 */
    int hr_index[FM_MAX_HR];

    int nnames;
    int *name_star;
    fm_names *star_names;

    int ncon;
    fm_constellation *con_list;

    int ndso;
    fm_dso *dso;

    int *star_order;        /* étoiles nommées, de la plus brillante à la plus faible */
    fm_names body_names[FM_NBODIES];
    char *body_type[FM_NBODIES];
    char *body_facts[FM_NBODIES];
} fm_catalog;

/* ---- Instantané (recalculé chaque seconde) --------------------------------------------- */

typedef struct {
    float vec[3];           /* repère capteur */
    double az, alt, mag, radius_deg, dist_au, phase_fraction, phase_angle;
} fm_body;

/* Passage J2000 → repère capteur (avec réfraction), valable pour un instantané. */
typedef struct {
    double r[3][3];     /* J2000 → horizontal (x = Nord, y = Ouest, z = Zénith) */
    double ct, st;      /* rotation nord vrai → repère capteur */
} fm_conv;

typedef struct {
    int valid;
    double unix_ms;
    double lat, lon, alt_m;
    int loc_default;
    double decl, theta;
    astro_time_t time;
    astro_observer_t observer;
    float *star_vec;        /* 3 × nstars */
    float *con_vec;         /* 3 × ncon */
    float *dso_vec;         /* 3 × ndso */
    fm_body body[FM_NBODIES];
    double moon_phase_deg;
    fm_conv conv;
} fm_snapshot;

/* ---- Moteur --------------------------------------------------------------------------- */

struct fm_engine {
    fm_mutex mu;
    fm_catalog cat;
    fm_snapshot snaps[2];
    int front;

    /* paramètres */
    double lat, lon, alt_m, decl, offset;
    int loc_default;

    /* orientation */
    float q[4];
    int q_init;
    float rot[9];           /* écran → capteur, ligne par ligne */
    int has_rot;

    /* cible et guidage */
    fm_id target;
    int target_visible;
    float target_off_axis;
    float arrow_angle;
    int arrow_init;
    double guide_rise_ms;   /* <0 : inconnu ; 0 : pas de lever dans les 24 h */
    double guide_alt;
    fm_id guide_rise_for;
    double guide_rise_at;

    /* dernière image */
    char *labels;
    size_t labels_len, labels_cap;
    int nlabels;
    int flags;
    double view_az, view_alt;
    float last_f, last_cx, last_cy, last_dp;
    int outline_con;        /* constellation dont le contour est affiché (-1 : aucune) */
    double outline_t0;      /* début du fondu d'apparition */
    fm_id center_id;        /* objet dans le viseur */
    int center_area;        /* 1 : pas d'objet précis, seulement la constellation visée */
};

/* ---- Utilitaires (util.c) ------------------------------------------------------------- */

typedef struct {
    char *p;
    int cap, len;
} fm_buf;

void fm_bprintf(fm_buf *b, const char *fmt, ...);
void fm_bnum(fm_buf *b, double v, int decimals);    /* virgule décimale française */
void fm_bthousands(fm_buf *b, long long v);          /* 365 700 */
void fm_bwhen(fm_buf *b, double ms, double now_ms);  /* « à 21:43 », « demain à 05:12 », date */
void fm_bdate(fm_buf *b, double ms);                 /* « jeu. 24 déc. à 01:28 » */

double fm_wrap360(double x);
double fm_wrap180(double x);
void fm_enu(double az, double alt, float out[3]);
double fm_azimuth(double e, double n);
double fm_altitude(double u);
const char *fm_compass(double az);
void fm_normalize3(float v[3]);
/* Normalise une chaîne UTF-8 pour la recherche (minuscules ASCII, sans accents). */
void fm_fold(const char *in, char *out, size_t cap);
char *fm_strdup(const char *s);
char *fm_strndup(const char *s, size_t n);

astro_time_t fm_time(double unix_ms);
double fm_unix_ms(astro_time_t t);

/* ---- Accès partagés ----------------------------------------------------------------------- */

static inline fm_snapshot *fm_front(fm_engine *e) { return &e->snaps[e->front]; }
/* Vecteur (repère capteur) d'un objet ; 0 si inconnu. Verrou tenu par l'appelant. */
int fm_target_vec(fm_engine *e, const fm_snapshot *s, fm_id id, float out[3]);
void fm_eqj_to_sensor(const fm_conv *k, double x, double y, double z, float *out);
const char *fm_kind_label(int kind);
extern const astro_body_t FM_BODIES[FM_NBODIES];

#endif

/*
 * Firmament : cœur de calcul du ciel en réalité augmentée (C99, sans dépendance Android).
 *
 * Utilisé par l'application Android (via JNI) et par les outils Python (via ctypes).
 *
 * Conventions :
 *  - Repère local ENU : x = Est, y = Nord, z = Haut. Azimut 0 = Nord, 90 = Est.
 *  - Repère « capteur » : ENU tourné de theta = déclinaison magnétique + recalage, c'est-à-dire
 *    le repère dans lequel Android exprime l'orientation (nord magnétique).
 *  - Repère « écran » : x = droite, y = haut, z = vers l'utilisateur. La caméra arrière vise -z.
 *
 * Fils d'exécution : fm_update(), fm_info() et fm_refresh_guide() utilisent astronomy-engine
 * (état global) et doivent être appelées depuis un même fil. Les autres fonctions peuvent être
 * appelées depuis le fil d'interface ; un verrou interne protège les données partagées.
 */
#ifndef FIRMAMENT_H
#define FIRMAMENT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Identifiant d'objet : (genre << 24) | index. 0 = aucun. */
typedef int32_t fm_id;

enum {
    FM_KIND_NONE = 0,
    FM_KIND_SUN = 1,
    FM_KIND_MOON = 2,
    FM_KIND_PLANET = 3,           /* index 0..6 : Mercure..Neptune */
    FM_KIND_STAR = 4,             /* index dans le catalogue d'étoiles */
    FM_KIND_CONSTELLATION = 5,    /* index dans la liste des constellations */
    FM_KIND_DSO = 6               /* ciel profond : index dans le catalogue de Messier (M1 = 0) */
};
#define FM_ID(kind, index) ((fm_id)(((kind) << 24) | (index)))
#define FM_ID_KIND(id) ((int)((id) >> 24))
#define FM_ID_INDEX(id) ((int)((id) & 0xFFFFFF))

/* Commandes de dessin produites par fm_frame() (flux de floats). */
enum {
    FM_OP_END = 0,
    FM_OP_BACKGROUND = 1,   /* rgb                                                   */
    FM_OP_GROUND = 2,       /* rgb, alpha, n, n×(x, y)                               */
    FM_OP_HORIZON = 3,      /* x0, y0, x1, y1                                        */
    FM_OP_LINES = 4,        /* style (0 normal, 1 sous l'horizon), n, n×(x0,y0,x1,y1) */
    FM_OP_STARS = 5,        /* n, n×(x, y, rayon, rgb, alpha)                         */
    FM_OP_TEXT = 6,         /* style, x, y, index du libellé (voir fm_frame_labels)  */
    FM_OP_SUN = 7,          /* x, y, rayon                                           */
    FM_OP_MOON = 8,         /* x, y, rayon, n, n×(x, y) = polygone de la partie éclairée */
    FM_OP_PLANET = 9,       /* x, y, rayon, rgb, alpha, anneaux (0/1)                 */
    FM_OP_TARGET = 10,      /* x, y, rayon : cible visible à l'écran                 */
    FM_OP_ARROW = 11,       /* x, y, rayon du fond, 4×(x, y) = pointe de flèche      */
    FM_OP_RETICLE = 12,     /* x, y, rayon, verrouillé (1 = un objet est dans le viseur) */
    FM_OP_DSO = 13,         /* n, n×(x, y, rayon, forme FM_DSO_*, alpha)              */
    FM_OP_OUTLINE = 14      /* alpha, n, n×(x0, y0, x1, y1) : contour dessiné de la constellation visée */
};

/* Formes de dessin du ciel profond (FM_OP_DSO). */
enum {
    FM_DSO_GALAXY = 0,          /* ellipse                                           */
    FM_DSO_GLOBULAR = 1,        /* cercle barré d'une croix                          */
    FM_DSO_OPEN = 2,            /* cercle pointillé                                  */
    FM_DSO_NEBULA = 3,          /* carré aux coins arrondis                          */
    FM_DSO_PLANETARY = 4        /* cercle à quatre branches                          */
};

/* Styles de texte de FM_OP_TEXT. */
enum {
    FM_TEXT_LABEL = 0,          /* nom d'astre, aligné à gauche                      */
    FM_TEXT_CONSTELLATION = 1,  /* nom de constellation, centré, en capitales        */
    FM_TEXT_CARDINAL = 2,       /* N, E, S, O : centré, grand                        */
    FM_TEXT_CARDINAL_MINOR = 3, /* NE, SE… : centré                                  */
    FM_TEXT_GUIDE = 4,          /* texte de guidage, centré, ambre                   */
    FM_TEXT_DSO = 5             /* nom d'objet du ciel profond (« M31 »), discret     */
};

/* Indicateurs renvoyés par fm_frame_flags(). */
enum {
    FM_FLAG_ANIMATING = 1,        /* redessiner à l'image suivante (flèche, pulsation) */
    FM_FLAG_TARGET_ENTERED = 2    /* la cible vient d'entrer dans le champ (vibration) */
};

typedef struct {
    float width, height;     /* taille de la vue en pixels                                */
    float density;           /* pixels par dp                                              */
    float fov_long_deg;      /* champ de vision sur le grand côté de l'image               */
    float camera_aspect;     /* rapport largeur/hauteur de l'image caméra (4/3), 0 = aucun */
    int camera_active;       /* 1 = image caméra derrière (fond transparent)              */
    int show_lines;          /* 1 = figures et noms des constellations                    */
    double time_ms;          /* horloge, pour les animations                               */
} fm_view;

typedef struct fm_engine fm_engine;

fm_engine *fm_create(void);
void fm_destroy(fm_engine *e);

/* Données générées par tools/build_data.py (texte UTF-8). Renvoient le nombre d'éléments, ou -1. */
int fm_load_stars(fm_engine *e, const char *text, size_t len);
int fm_load_constellations(fm_engine *e, const char *text, size_t len);
int fm_load_names(fm_engine *e, const char *text, size_t len);
int fm_load_facts(fm_engine *e, const char *text, size_t len);   /* après les trois autres */
int fm_load_messier(fm_engine *e, const char *text, size_t len); /* après les constellations */
int fm_load_outlines(fm_engine *e, const char *text, size_t len);/* après les constellations */
int fm_star_count(const fm_engine *e);
int fm_constellation_count(const fm_engine *e);
int fm_dso_count(const fm_engine *e);

/* Observateur. La déclinaison magnétique vient du modèle WMM (GeomagneticField sur Android). */
void fm_set_location(fm_engine *e, double lat, double lon, double alt_m, int is_default);
void fm_set_declination(fm_engine *e, double deg);
void fm_set_azimuth_offset(fm_engine *e, double deg);
double fm_get_azimuth_offset(fm_engine *e);

/* Calcule toutes les positions (≈ 1 fois par seconde). */
void fm_update(fm_engine *e, double unix_ms);

/* Orientation du téléphone. display_rotation : 0, 1, 2, 3 (Surface.ROTATION_*). */
void fm_orient_rotation_vector(fm_engine *e, float x, float y, float z, float w, int display_rotation);
void fm_orient_matrix(fm_engine *e, const float raw[9], int display_rotation);
/* Oriente directement la visée (tests, aperçus) : azimut vrai, hauteur, roulis en degrés. */
void fm_orient_aim(fm_engine *e, double az_true, double alt, double roll);
int fm_has_orientation(fm_engine *e);

/*
 * Produit les commandes de dessin d'une image. Renvoie le nombre de floats nécessaires ;
 * si ce nombre dépasse capacity, rien n'est garanti dans ops et il faut rappeler avec un
 * tampon plus grand.
 */
int fm_frame(fm_engine *e, const fm_view *view, float *ops, int capacity);
/* Libellés de la dernière image, séparés par '\n' (référencés par FM_OP_TEXT). */
const char *fm_frame_labels(fm_engine *e);
int fm_frame_flags(fm_engine *e);
double fm_view_azimuth(fm_engine *e);
double fm_view_altitude(fm_engine *e);

/* Cibles, recherche, sélection. */
void fm_set_target(fm_engine *e, fm_id id);
fm_id fm_get_target(fm_engine *e);
int fm_target_visible(fm_engine *e);
float fm_target_off_axis(fm_engine *e);
fm_id fm_pick(fm_engine *e, float x, float y);
int fm_search(fm_engine *e, const char *query, fm_id *out, int max);
const char *fm_name(fm_engine *e, fm_id id);
/* Seconde ligne d'un résultat de recherche (« Planète », « Constellation · Cancer »…). */
int fm_describe_short(fm_engine *e, fm_id id, char *buf, int size);
int fm_altaz(fm_engine *e, fm_id id, double *az, double *alt);

/* Objet au centre du viseur lors de la dernière image (0 = aucun). */
fm_id fm_center(fm_engine *e);
/* Fiche courte de l'objet visé : nom\ntype\nfaits… (rapide, appelable depuis l'interface). */
int fm_center_text(fm_engine *e, char *buf, int size);

/* Textes en français (UTF-8). Renvoient la longueur écrite. */
int fm_info(fm_engine *e, fm_id id, char *buf, int size);        /* titre\nsous-titre\nlignes… */
void fm_refresh_guide(fm_engine *e);                              /* lever de la cible guidée */
int fm_guide_text(fm_engine *e, double now_ms, char *buf, int size);
int fm_status_text(fm_engine *e, double now_ms, char *buf, int size);
/* Recale la boussole sur l'astre brillant le plus proche du centre. 1 = réussi. */
int fm_calibrate(fm_engine *e, char *msg, int size);

#ifdef __cplusplus
}
#endif

#endif

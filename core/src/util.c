/* Petites fonctions utilitaires : formatage français, angles, normalisation de texte. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "internal.h"

void fm_bprintf(fm_buf *b, const char *fmt, ...)
{
    if (b->len >= b->cap) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->p + b->len, (size_t)(b->cap - b->len), fmt, ap);
    va_end(ap);
    if (n > 0) b->len = (b->len + n < b->cap) ? b->len + n : b->cap - 1;
}

void fm_bnum(fm_buf *b, double v, int decimals)
{
    char tmp[64];
    snprintf(tmp, sizeof tmp, "%.*f", decimals, v);
    for (char *c = tmp; *c; c++) if (*c == '.') *c = ',';
    fm_bprintf(b, "%s", tmp);
}

void fm_bthousands(fm_buf *b, long long v)
{
    char digits[32];
    snprintf(digits, sizeof digits, "%lld", v < 0 ? -v : v);
    if (v < 0) fm_bprintf(b, "-");
    int n = (int)strlen(digits);
    for (int i = 0; i < n; i++) {
        if (i > 0 && (n - i) % 3 == 0) fm_bprintf(b, "\xE2\x80\xAF");   /* espace fine insécable */
        fm_bprintf(b, "%c", digits[i]);
    }
}

static const char *DAYS[] = {"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam."};
static const char *MONTHS[] = {"janv.", "févr.", "mars", "avr.", "mai", "juin",
                               "juil.", "août", "sept.", "oct.", "nov.", "déc."};

static void local_tm(double ms, struct tm *out)
{
    time_t t = (time_t)floor(ms / 1000.0);
    fm_localtime(&t, out);
}

void fm_bdate(fm_buf *b, double ms)
{
    struct tm t;
    local_tm(ms, &t);
    fm_bprintf(b, "%s %d %s à %02d:%02d", DAYS[t.tm_wday], t.tm_mday, MONTHS[t.tm_mon], t.tm_hour, t.tm_min);
}

void fm_bwhen(fm_buf *b, double ms, double now_ms)
{
    struct tm a, t;
    local_tm(now_ms, &a);
    local_tm(ms, &t);
    int days = (t.tm_year - a.tm_year) * 366 + t.tm_yday - a.tm_yday;
    if (days == 0) fm_bprintf(b, "à %02d:%02d", t.tm_hour, t.tm_min);
    else if (days == 1) fm_bprintf(b, "demain à %02d:%02d", t.tm_hour, t.tm_min);
    else fm_bdate(b, ms);
}

double fm_wrap360(double x)
{
    double v = fmod(x, 360.0);
    return v < 0 ? v + 360.0 : v;
}

double fm_wrap180(double x)
{
    double v = fmod(x, 360.0);
    if (v > 180.0) v -= 360.0;
    if (v < -180.0) v += 360.0;
    return v;
}

void fm_enu(double az, double alt, float out[3])
{
    double a = az * DEG, h = alt * DEG;
    out[0] = (float)(cos(h) * sin(a));
    out[1] = (float)(cos(h) * cos(a));
    out[2] = (float)sin(h);
}

double fm_azimuth(double e, double n) { return fm_wrap360(atan2(e, n) * RAD); }

double fm_altitude(double u)
{
    if (u > 1) u = 1;
    if (u < -1) u = -1;
    return asin(u) * RAD;
}

static const char *COMPASS[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                "S", "SSO", "SO", "OSO", "O", "ONO", "NO", "NNO"};

const char *fm_compass(double az) { return COMPASS[(int)((fm_wrap360(az) + 11.25) / 22.5) % 16]; }

void fm_normalize3(float v[3])
{
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n > 0) { v[0] /= n; v[1] /= n; v[2] /= n; }
}

/* Repli des lettres latines accentuées (U+00C0..U+00FF). */
static const char *LATIN1[64] = {
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", " ", "o", "u", "u", "u", "u", "y", "th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", " ", "o", "u", "u", "u", "u", "y", "th", "y"};

static const char *GREEK[25] = {
    "alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta", "iota", "kappa", "lambda",
    "mu", "nu", "xi", "omicron", "pi", "rho", "sigma", "sigma", "tau", "upsilon", "phi", "chi", "psi", "omega"};

void fm_fold(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    int space = 1;   /* évite les espaces en tête et les doublons */
    const unsigned char *s = (const unsigned char *)in;
    while (*s && o + 3 < cap) {
        unsigned cp;
        int len;
        if (*s < 0x80) { cp = *s; len = 1; }
        else if ((*s & 0xE0) == 0xC0 && s[1]) { cp = ((*s & 0x1Fu) << 6) | (s[1] & 0x3Fu); len = 2; }
        else if ((*s & 0xF0) == 0xE0 && s[1] && s[2]) { cp = ((*s & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu); len = 3; }
        else { cp = ' '; len = 1; while (s[len] && (s[len] & 0xC0) == 0x80) len++; }
        s += len;

        const char *rep = NULL;
        char one[2] = {0, 0};
        if (cp < 0x80) {
            if (cp >= 'A' && cp <= 'Z') cp += 32;
            if ((cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9')) { one[0] = (char)cp; rep = one; }
            else rep = " ";
        } else if (cp >= 0xC0 && cp <= 0xFF) {
            rep = LATIN1[cp - 0xC0];
        } else if (cp == 0x152 || cp == 0x153) {
            rep = "oe";
        } else if (cp >= 0x3B1 && cp <= 0x3C9) {
            rep = GREEK[cp - 0x3B1];     /* α → « alpha » : « α CMa » = « alpha cma » */
        } else {
            rep = " ";
        }
        for (const char *r = rep; *r && o + 2 < cap; r++) {
            if (*r == ' ') {
                if (!space) { out[o++] = ' '; space = 1; }
            } else {
                out[o++] = *r;
                space = 0;
            }
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
}

char *fm_strndup(const char *s, size_t n)
{
    char *p = malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

char *fm_strdup(const char *s) { return fm_strndup(s, strlen(s)); }

/* astronomy-engine compte les jours depuis le 1er janvier 2000 à midi (UT). */
astro_time_t fm_time(double unix_ms) { return Astronomy_TimeFromDays((unix_ms - 946728000000.0) / 86400000.0); }

double fm_unix_ms(astro_time_t t) { return t.ut * 86400000.0 + 946728000000.0; }

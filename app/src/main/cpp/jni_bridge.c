/*
 * Pont JNI entre l'application Kotlin (app.firmament.Native) et le cœur C (core/).
 * Aucune logique ici : uniquement la conversion des types Java ↔ C.
 */
#include <jni.h>
#include <stdlib.h>
#include <string.h>

#include "firmament.h"

#define FN(name) Java_app_firmament_Native_##name
#define E(h) ((fm_engine *)(intptr_t)(h))

static jstring str(JNIEnv *env, const char *s) { return (*env)->NewStringUTF(env, s ? s : ""); }

typedef int (*loader)(fm_engine *, const char *, size_t);

static jint load(JNIEnv *env, jlong h, jbyteArray data, loader fn)
{
    jsize n = (*env)->GetArrayLength(env, data);
    jbyte *p = (*env)->GetByteArrayElements(env, data, NULL);
    int r = fn(E(h), (const char *)p, (size_t)n);
    (*env)->ReleaseByteArrayElements(env, data, p, JNI_ABORT);
    return r;
}

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass c) { return (jlong)(intptr_t)fm_create(); }
JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass c, jlong h) { fm_destroy(E(h)); }

JNIEXPORT jint JNICALL FN(loadStars)(JNIEnv *env, jclass c, jlong h, jbyteArray d) { return load(env, h, d, fm_load_stars); }
JNIEXPORT jint JNICALL FN(loadConstellations)(JNIEnv *env, jclass c, jlong h, jbyteArray d) { return load(env, h, d, fm_load_constellations); }
JNIEXPORT jint JNICALL FN(loadNames)(JNIEnv *env, jclass c, jlong h, jbyteArray d) { return load(env, h, d, fm_load_names); }
JNIEXPORT jint JNICALL FN(loadFacts)(JNIEnv *env, jclass c, jlong h, jbyteArray d) { return load(env, h, d, fm_load_facts); }
JNIEXPORT jint JNICALL FN(loadMessier)(JNIEnv *env, jclass c, jlong h, jbyteArray d) { return load(env, h, d, fm_load_messier); }
JNIEXPORT jint JNICALL FN(loadOutlines)(JNIEnv *env, jclass c, jlong h, jbyteArray d) { return load(env, h, d, fm_load_outlines); }

JNIEXPORT void JNICALL FN(setLocation)(JNIEnv *env, jclass c, jlong h, jdouble lat, jdouble lon, jdouble alt, jboolean def)
{
    fm_set_location(E(h), lat, lon, alt, def);
}
JNIEXPORT void JNICALL FN(setDeclination)(JNIEnv *env, jclass c, jlong h, jdouble d) { fm_set_declination(E(h), d); }
JNIEXPORT void JNICALL FN(setAzimuthOffset)(JNIEnv *env, jclass c, jlong h, jdouble d) { fm_set_azimuth_offset(E(h), d); }
JNIEXPORT jdouble JNICALL FN(getAzimuthOffset)(JNIEnv *env, jclass c, jlong h) { return fm_get_azimuth_offset(E(h)); }
JNIEXPORT void JNICALL FN(update)(JNIEnv *env, jclass c, jlong h, jdouble ms) { fm_update(E(h), ms); }

JNIEXPORT void JNICALL FN(orientRotationVector)(JNIEnv *env, jclass c, jlong h, jfloat x, jfloat y, jfloat z, jfloat w, jint rot)
{
    fm_orient_rotation_vector(E(h), x, y, z, w, rot);
}

JNIEXPORT void JNICALL FN(orientMatrix)(JNIEnv *env, jclass c, jlong h, jfloatArray m, jint rot)
{
    float r[9];
    (*env)->GetFloatArrayRegion(env, m, 0, 9, r);
    fm_orient_matrix(E(h), r, rot);
}

JNIEXPORT jboolean JNICALL FN(hasOrientation)(JNIEnv *env, jclass c, jlong h) { return fm_has_orientation(E(h)) != 0; }

JNIEXPORT jint JNICALL FN(frame)(JNIEnv *env, jclass c, jlong h, jfloat w, jfloat ht, jfloat density, jfloat fov,
                                 jfloat aspect, jboolean camera, jboolean lines, jdouble time_ms, jfloatArray ops)
{
    fm_view v = {w, ht, density, fov, aspect, camera, lines, time_ms};
    jsize cap = (*env)->GetArrayLength(env, ops);
    float *buf = (*env)->GetPrimitiveArrayCritical(env, ops, NULL);
    int n = fm_frame(E(h), &v, buf, cap);
    (*env)->ReleasePrimitiveArrayCritical(env, ops, buf, 0);
    return n;
}

JNIEXPORT jstring JNICALL FN(frameLabels)(JNIEnv *env, jclass c, jlong h) { return str(env, fm_frame_labels(E(h))); }
JNIEXPORT jint JNICALL FN(frameFlags)(JNIEnv *env, jclass c, jlong h) { return fm_frame_flags(E(h)); }
JNIEXPORT jdouble JNICALL FN(viewAzimuth)(JNIEnv *env, jclass c, jlong h) { return fm_view_azimuth(E(h)); }
JNIEXPORT jdouble JNICALL FN(viewAltitude)(JNIEnv *env, jclass c, jlong h) { return fm_view_altitude(E(h)); }

JNIEXPORT void JNICALL FN(setTarget)(JNIEnv *env, jclass c, jlong h, jint id) { fm_set_target(E(h), id); }
JNIEXPORT jint JNICALL FN(getTarget)(JNIEnv *env, jclass c, jlong h) { return fm_get_target(E(h)); }
JNIEXPORT jint JNICALL FN(pick)(JNIEnv *env, jclass c, jlong h, jfloat x, jfloat y) { return fm_pick(E(h), x, y); }

JNIEXPORT jintArray JNICALL FN(search)(JNIEnv *env, jclass c, jlong h, jstring q, jint max)
{
    const char *s = (*env)->GetStringUTFChars(env, q, NULL);
    fm_id *ids = calloc((size_t)max, sizeof *ids);
    int n = fm_search(E(h), s, ids, max);
    (*env)->ReleaseStringUTFChars(env, q, s);
    jintArray out = (*env)->NewIntArray(env, n);
    (*env)->SetIntArrayRegion(env, out, 0, n, ids);
    free(ids);
    return out;
}

JNIEXPORT jstring JNICALL FN(name)(JNIEnv *env, jclass c, jlong h, jint id) { return str(env, fm_name(E(h), id)); }

#define TEXT_CALL(call)        \
    char buf[4096];            \
    buf[0] = 0;                \
    call;                      \
    return str(env, buf)

JNIEXPORT jstring JNICALL FN(describeShort)(JNIEnv *env, jclass c, jlong h, jint id) { TEXT_CALL(fm_describe_short(E(h), id, buf, sizeof buf)); }
JNIEXPORT jstring JNICALL FN(info)(JNIEnv *env, jclass c, jlong h, jint id) { TEXT_CALL(fm_info(E(h), id, buf, sizeof buf)); }
JNIEXPORT jint JNICALL FN(center)(JNIEnv *env, jclass c, jlong h) { return fm_center(E(h)); }
JNIEXPORT jstring JNICALL FN(centerText)(JNIEnv *env, jclass c, jlong h) { TEXT_CALL(fm_center_text(E(h), buf, sizeof buf)); }
JNIEXPORT void JNICALL FN(refreshGuide)(JNIEnv *env, jclass c, jlong h) { fm_refresh_guide(E(h)); }
JNIEXPORT jstring JNICALL FN(guideText)(JNIEnv *env, jclass c, jlong h, jdouble now) { TEXT_CALL(fm_guide_text(E(h), now, buf, sizeof buf)); }
JNIEXPORT jstring JNICALL FN(statusText)(JNIEnv *env, jclass c, jlong h, jdouble now) { TEXT_CALL(fm_status_text(E(h), now, buf, sizeof buf)); }

/* Renvoie « 1|message » si le recalage a réussi, sinon « 0|message ». */
JNIEXPORT jstring JNICALL FN(calibrate)(JNIEnv *env, jclass c, jlong h)
{
    char msg[512], out[520];
    int ok = fm_calibrate(E(h), msg, sizeof msg);
    out[0] = ok ? '1' : '0';
    out[1] = '|';
    strncpy(out + 2, msg, sizeof out - 3);
    out[sizeof out - 1] = 0;
    return str(env, out);
}

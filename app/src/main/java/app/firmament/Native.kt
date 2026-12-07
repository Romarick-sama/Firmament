package app.firmament

/** Fonctions du cœur C (core/include/firmament.h), via app/src/main/cpp/jni_bridge.c. */
object Native {
    init {
        System.loadLibrary("firmament")
    }

    // Commandes de dessin (FM_OP_*) et styles de texte (FM_TEXT_*)
    const val OP_END = 0; const val OP_BACKGROUND = 1; const val OP_GROUND = 2; const val OP_HORIZON = 3
    const val OP_LINES = 4; const val OP_STARS = 5; const val OP_TEXT = 6; const val OP_SUN = 7
    const val OP_MOON = 8; const val OP_PLANET = 9; const val OP_TARGET = 10; const val OP_ARROW = 11
    const val OP_RETICLE = 12; const val OP_DSO = 13; const val OP_OUTLINE = 14
    const val TEXT_LABEL = 0; const val TEXT_CONSTELLATION = 1; const val TEXT_CARDINAL = 2
    const val TEXT_CARDINAL_MINOR = 3; const val TEXT_GUIDE = 4; const val TEXT_DSO = 5
    const val DSO_GALAXY = 0; const val DSO_GLOBULAR = 1; const val DSO_OPEN = 2; const val DSO_NEBULA = 3
    const val FLAG_ANIMATING = 1; const val FLAG_TARGET_ENTERED = 2

    @JvmStatic external fun create(): Long
    @JvmStatic external fun destroy(h: Long)
    @JvmStatic external fun loadStars(h: Long, data: ByteArray): Int
    @JvmStatic external fun loadConstellations(h: Long, data: ByteArray): Int
    @JvmStatic external fun loadNames(h: Long, data: ByteArray): Int
    @JvmStatic external fun loadFacts(h: Long, data: ByteArray): Int
    @JvmStatic external fun loadMessier(h: Long, data: ByteArray): Int
    @JvmStatic external fun loadOutlines(h: Long, data: ByteArray): Int

    @JvmStatic external fun setLocation(h: Long, lat: Double, lon: Double, altM: Double, isDefault: Boolean)
    @JvmStatic external fun setDeclination(h: Long, deg: Double)
    @JvmStatic external fun setAzimuthOffset(h: Long, deg: Double)
    @JvmStatic external fun getAzimuthOffset(h: Long): Double
    @JvmStatic external fun update(h: Long, unixMs: Double)

    @JvmStatic external fun orientRotationVector(h: Long, x: Float, y: Float, z: Float, w: Float, displayRotation: Int)
    @JvmStatic external fun orientMatrix(h: Long, m: FloatArray, displayRotation: Int)
    @JvmStatic external fun hasOrientation(h: Long): Boolean

    @JvmStatic external fun frame(
        h: Long, width: Float, height: Float, density: Float, fovLongDeg: Float, cameraAspect: Float,
        camera: Boolean, lines: Boolean, timeMs: Double, ops: FloatArray,
    ): Int
    @JvmStatic external fun frameLabels(h: Long): String
    @JvmStatic external fun frameFlags(h: Long): Int
    @JvmStatic external fun viewAzimuth(h: Long): Double
    @JvmStatic external fun viewAltitude(h: Long): Double

    @JvmStatic external fun setTarget(h: Long, id: Int)
    @JvmStatic external fun getTarget(h: Long): Int
    @JvmStatic external fun pick(h: Long, x: Float, y: Float): Int
    @JvmStatic external fun search(h: Long, query: String, max: Int): IntArray
    @JvmStatic external fun name(h: Long, id: Int): String
    @JvmStatic external fun describeShort(h: Long, id: Int): String
    @JvmStatic external fun info(h: Long, id: Int): String
    /** Objet au centre du viseur (0 = aucun) et sa fiche courte « nom\ntype\nfaits… ». */
    @JvmStatic external fun center(h: Long): Int
    @JvmStatic external fun centerText(h: Long): String
    @JvmStatic external fun refreshGuide(h: Long)
    @JvmStatic external fun guideText(h: Long, nowMs: Double): String
    @JvmStatic external fun statusText(h: Long, nowMs: Double): String
    @JvmStatic external fun calibrate(h: Long): String
}

package app.firmament

import org.junit.AfterClass
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.BeforeClass
import org.junit.Test
import java.io.File
import java.time.Instant

/**
 * Vérifie le pont JNI (signatures Kotlin ↔ C) en appelant chaque fonction native depuis la JVM,
 * avec la bibliothèque compilée pour l'ordinateur. Une erreur de signature JNI ferait planter
 * l'application au lancement : ce test la détecte sans téléphone.
 */
class NativeJniTest {

    companion object {
        private var h = 0L
        private val now = Instant.parse("2026-12-15T22:00:00Z").toEpochMilli().toDouble()

        @BeforeClass @JvmStatic
        fun setUp() {
            val dirs = (System.getProperty("java.library.path") ?: "").split(File.pathSeparator)
            assumeTrue("Bibliothèque hôte absente (voir app/build.gradle.kts)",
                dirs.any { File(it, System.mapLibraryName("firmament")).exists() })
            h = Native.create()
            val assets = File(System.getProperty("firmament.assets")!!)
            assertEquals(9096, Native.loadStars(h, File(assets, "stars.csv").readBytes()))
            assertEquals(88, Native.loadConstellations(h, File(assets, "constellations.txt").readBytes()))
            assertEquals(216, Native.loadNames(h, File(assets, "names.txt").readBytes()))
            assertTrue(Native.loadFacts(h, File(assets, "facts.txt").readBytes()) > 100)
            assertEquals(110, Native.loadMessier(h, File(assets, "messier.txt").readBytes()))
            assertEquals(88, Native.loadOutlines(h, File(assets, "outlines.txt").readBytes()))
            Native.setLocation(h, 48.8566, 2.3522, 35.0, false)
            Native.setDeclination(h, 2.0)
            Native.update(h, now)
        }

        @AfterClass @JvmStatic
        fun tearDown() {
            if (h != 0L) Native.destroy(h)
        }
    }

    @Test
    fun everyNativeFunctionIsCallable() {
        // Téléphone vertical, caméra vers le nord (quaternion +90° autour de x).
        val s = Math.sin(Math.toRadians(45.0)).toFloat()
        Native.orientRotationVector(h, s, 0f, 0f, s, 0)
        assertTrue(Native.hasOrientation(h))
        Native.orientMatrix(h, floatArrayOf(1f, 0f, 0f, 0f, 0f, -1f, 0f, 1f, 0f), 0)

        val saturn = Native.search(h, "satur", 10).first()
        assertEquals("Saturne", Native.name(h, saturn))
        assertEquals("Planète · Saturn", Native.describeShort(h, saturn))
        assertTrue(Native.info(h, saturn).contains("Planète géante gazeuse"))
        Native.setTarget(h, saturn)
        assertEquals(saturn, Native.getTarget(h))
        Native.refreshGuide(h)

        val ops = FloatArray(100_000)
        val n = Native.frame(h, 1080f, 2340f, 2.75f, 80f, 0f, false, true, now, ops)
        assertTrue(n in 10..ops.size)
        assertEquals(Native.OP_BACKGROUND, ops[0].toInt())
        assertTrue(Native.frameLabels(h).contains("Saturne"))
        Native.frameFlags(h)
        assertEquals(0.0, Native.viewAltitude(h), 0.5)
        Native.viewAzimuth(h)

        assertTrue(Native.guideText(h, now).contains("Saturne"))
        assertTrue(Native.statusText(h, now).startsWith("Visée"))
        val info = Native.info(h, saturn).split('\n')
        assertEquals("Saturne", info[0])
        assertTrue(info.any { it.startsWith("Distance") })
        Native.pick(h, 540f, 1170f)
        Native.center(h)
        Native.centerText(h)

        Native.setAzimuthOffset(h, 3.0)
        assertEquals(3.0, Native.getAzimuthOffset(h), 1e-9)
        Native.setAzimuthOffset(h, 0.0)
        val cal = Native.calibrate(h)
        assertTrue(cal.startsWith("0|") || cal.startsWith("1|"))
        assertTrue(cal.length > 10)
    }

    @Test
    fun accentsSurviveTheBridge() {
        val id = Native.search(h, "bételgeuse", 5).first()
        assertEquals("Bételgeuse", Native.name(h, id))
        assertTrue(Native.info(h, id).contains("Étoile · α Ori · Orion"))
    }
}

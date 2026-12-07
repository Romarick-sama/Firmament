package app.firmament

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.SharedPreferences
import android.content.pm.PackageManager
import android.graphics.ColorMatrix
import android.graphics.ColorMatrixColorFilter
import android.graphics.Paint
import android.hardware.GeomagneticField
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.view.View
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.CameraSelector
import androidx.camera.core.Preview
import androidx.camera.core.resolutionselector.AspectRatioStrategy
import androidx.camera.core.resolutionselector.ResolutionSelector
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.core.content.ContextCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import app.firmament.databinding.ActivityMainBinding
import app.firmament.ui.SearchDialog
import kotlin.math.atan
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sqrt

/**
 * Couche Android de l'application : permissions, caméra, GPS, capteurs et boutons.
 * Les calculs (astronomie, projection, guidage, textes) sont dans le cœur C (dossier core/).
 */
class MainActivity : ComponentActivity(), SensorEventListener, LocationListener {

    private lateinit var b: ActivityMainBinding
    private lateinit var prefs: SharedPreferences
    private lateinit var sensors: SensorManager
    private lateinit var locations: LocationManager

    private var engine = 0L
    @Volatile private var ready = false

    /** Fil de calcul : toutes les fonctions d'astronomy-engine y sont appelées. */
    private val astroThread = HandlerThread("astro").apply { start() }
    private val astro = Handler(astroThread.looper)
    private val main = Handler(Looper.getMainLooper())

    private var resumed = false
    private var cameraEnabled = true
    private var nightMode = false
    private var cameraProvider: ProcessCameraProvider? = null
    private var infoTarget = 0
    private var magneticAccuracy = SensorManager.SENSOR_STATUS_ACCURACY_HIGH
    private var headingAccuracyDeg = -1f
    private val acc = FloatArray(3)
    private val mag = FloatArray(3)
    private val raw = FloatArray(9)

    private val permissionLauncher =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
            if (resumed) { startLocation(); startCamera() }
        }

    // --- Cycle de vie ---------------------------------------------------------------------

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        b = ActivityMainBinding.inflate(layoutInflater)
        setContentView(b.root)
        applyInsets()
        prefs = getSharedPreferences("firmament", Context.MODE_PRIVATE)
        sensors = getSystemService(SENSOR_SERVICE) as SensorManager
        locations = getSystemService(LOCATION_SERVICE) as LocationManager
        cameraEnabled = prefs.getBoolean("camera", true)
        // TextureView : nécessaire pour que le filtre rouge du mode nuit s'applique aussi à la caméra.
        b.preview.implementationMode = PreviewView.ImplementationMode.COMPATIBLE

        engine = Native.create()
        b.sky.engine = engine
        Native.setAzimuthOffset(engine, prefs.getFloat("azimuth_offset", 0f).toDouble())
        if (prefs.contains("lat")) {
            setLocation(prefs.getFloat("lat", 0f).toDouble(), prefs.getFloat("lon", 0f).toDouble(),
                prefs.getFloat("alt", 0f).toDouble(), isDefault = false)
        } else {
            setLocation(48.8566, 2.3522, 35.0, isDefault = true)   // Paris, en attendant le GPS
        }
        astro.post {
            Native.loadStars(engine, assets.open("stars.csv").readBytes())
            Native.loadConstellations(engine, assets.open("constellations.txt").readBytes())
            Native.loadNames(engine, assets.open("names.txt").readBytes())
            Native.loadFacts(engine, assets.open("facts.txt").readBytes())
            Native.loadMessier(engine, assets.open("messier.txt").readBytes())
            Native.loadOutlines(engine, assets.open("outlines.txt").readBytes())
            Native.update(engine, System.currentTimeMillis().toDouble())
            ready = true
            main.post { b.sky.invalidate() }
        }
        setupButtons()

        val missing = listOf(Manifest.permission.CAMERA, Manifest.permission.ACCESS_FINE_LOCATION,
            Manifest.permission.ACCESS_COARSE_LOCATION).filter { !granted(it) }
        if (missing.isNotEmpty()) permissionLauncher.launch(missing.toTypedArray())
    }

    override fun onResume() {
        super.onResume()
        resumed = true
        val rv = sensors.getDefaultSensor(Sensor.TYPE_ROTATION_VECTOR)
        if (rv != null) sensors.registerListener(this, rv, SensorManager.SENSOR_DELAY_GAME)
        else sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)?.let { sensors.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME) }
        sensors.getDefaultSensor(Sensor.TYPE_MAGNETIC_FIELD)?.let { sensors.registerListener(this, it, SensorManager.SENSOR_DELAY_UI) }
        startLocation()
        startCamera()
        astro.post(tick)
        main.post(statusLoop)
    }

    override fun onPause() {
        super.onPause()
        resumed = false
        sensors.unregisterListener(this)
        runCatching { locations.removeUpdates(this) }
        astro.removeCallbacks(tick)
        main.removeCallbacks(statusLoop)
    }

    override fun onDestroy() {
        super.onDestroy()
        b.sky.engine = 0L
        val h = engine
        astro.post { Native.destroy(h) }
        astroThread.quitSafely()
    }

    private fun applyInsets() {
        val dp = resources.displayMetrics.density
        ViewCompat.setOnApplyWindowInsetsListener(b.root) { _, insets ->
            val s = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            b.topBar.setPadding((16 * dp).toInt() + s.left, (8 * dp).toInt() + s.top, (16 * dp).toInt() + s.right, (16 * dp).toInt())
            b.bottomPanel.setPadding((12 * dp).toInt() + s.left, 0, (12 * dp).toInt() + s.right, (12 * dp).toInt() + s.bottom)
            insets
        }
    }

    private fun granted(p: String) = ContextCompat.checkSelfPermission(this, p) == PackageManager.PERMISSION_GRANTED

    @Suppress("DEPRECATION")
    private fun displayRotation(): Int =
        if (Build.VERSION.SDK_INT >= 30) display?.rotation ?: 0 else windowManager.defaultDisplay.rotation

    // --- Calcul périodique (1 Hz) et barre d'état (4 Hz) -------------------------------------

    private val tick = object : Runnable {
        override fun run() {
            if (ready) {
                Native.update(engine, System.currentTimeMillis().toDouble())
                Native.refreshGuide(engine)
                main.post { b.sky.invalidate() }
            }
            if (resumed) astro.postDelayed(this, 1000L)
        }
    }

    private val statusLoop = object : Runnable {
        override fun run() {
            if (ready) updateStatus()
            if (resumed) main.postDelayed(this, 250L)
        }
    }

    private fun updateStatus() {
        val now = System.currentTimeMillis().toDouble()
        b.status.text = Native.statusText(engine, now)
        val guide = Native.guideText(engine, now)
        b.guideStatus.text = guide
        b.guideStatus.visibility = if (guide.isEmpty()) View.GONE else View.VISIBLE
        updateCenterCard()
        b.warning.text = when {
            sensors.getDefaultSensor(Sensor.TYPE_MAGNETIC_FIELD) == null ->
                "Pas de boussole sur cet appareil : l'orientation est approximative."
            magneticAccuracy <= SensorManager.SENSOR_STATUS_ACCURACY_LOW ->
                "Boussole imprécise : décrivez un « 8 » avec le téléphone, ou utilisez Recaler."
            headingAccuracyDeg > 15f ->
                "Précision du cap : ±${headingAccuracyDeg.toInt()}°. Éloignez-vous des objets métalliques."
            !Native.hasOrientation(engine) -> "En attente des capteurs…"
            else -> ""
        }
        b.warning.visibility = if (b.warning.text.isEmpty()) View.GONE else View.VISIBLE
    }

    // --- Capteurs : transmis tels quels au cœur C (lissage et projection en C) -------------

    override fun onSensorChanged(e: SensorEvent) {
        when (e.sensor.type) {
            Sensor.TYPE_ROTATION_VECTOR -> {
                val v = e.values
                val w = if (v.size >= 4) v[3] else sqrt(max(0f, 1f - v[0] * v[0] - v[1] * v[1] - v[2] * v[2]))
                if (v.size >= 5 && v[4] >= 0f) headingAccuracyDeg = Math.toDegrees(v[4].toDouble()).toFloat()
                Native.orientRotationVector(engine, v[0], v[1], v[2], w, displayRotation())
                b.sky.invalidate()
            }
            Sensor.TYPE_ACCELEROMETER -> {
                for (i in 0..2) acc[i] += 0.15f * (e.values[i] - acc[i])
                if (SensorManager.getRotationMatrix(raw, null, acc, mag)) {
                    Native.orientMatrix(engine, raw, displayRotation())
                    b.sky.invalidate()
                }
            }
            Sensor.TYPE_MAGNETIC_FIELD -> {
                magneticAccuracy = e.accuracy
                e.values.copyInto(mag, 0, 0, 3)
            }
        }
    }

    override fun onAccuracyChanged(sensor: Sensor, accuracy: Int) {
        if (sensor.type == Sensor.TYPE_MAGNETIC_FIELD) magneticAccuracy = accuracy
    }

    // --- Position --------------------------------------------------------------------------

    @SuppressLint("MissingPermission")
    private fun startLocation() {
        if (!granted(Manifest.permission.ACCESS_FINE_LOCATION) && !granted(Manifest.permission.ACCESS_COARSE_LOCATION)) return
        locations.getProviders(true)
            .mapNotNull { runCatching { locations.getLastKnownLocation(it) }.getOrNull() }
            .maxByOrNull { it.time }?.let { onLocationChanged(it) }
        for (p in listOf(LocationManager.GPS_PROVIDER, LocationManager.NETWORK_PROVIDER)) {
            if (runCatching { locations.isProviderEnabled(p) }.getOrDefault(false))
                runCatching { locations.requestLocationUpdates(p, 30_000L, 50f, this, Looper.getMainLooper()) }
        }
    }

    override fun onLocationChanged(l: Location) {
        val alt = if (l.hasAltitude()) l.altitude else 0.0
        setLocation(l.latitude, l.longitude, alt, isDefault = false)
        prefs.edit().putFloat("lat", l.latitude.toFloat()).putFloat("lon", l.longitude.toFloat())
            .putFloat("alt", alt.toFloat()).apply()
        astro.post(tick)
    }

    @Deprecated("Requis sur les anciennes versions d'Android")
    override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) = Unit
    override fun onProviderEnabled(provider: String) = Unit
    override fun onProviderDisabled(provider: String) = Unit

    /** La déclinaison magnétique (modèle WMM) est fournie par Android. */
    private fun setLocation(lat: Double, lon: Double, alt: Double, isDefault: Boolean) {
        Native.setLocation(engine, lat, lon, alt, isDefault)
        val field = GeomagneticField(lat.toFloat(), lon.toFloat(), alt.toFloat(), System.currentTimeMillis())
        Native.setDeclination(engine, field.declination.toDouble())
    }

    // --- Boutons et fiches ---------------------------------------------------------------

    private fun setupButtons() {
        b.btnSearch.setOnClickListener {
            if (!ready) return@setOnClickListener
            SearchDialog.show(this, engine) { id -> setGuide(id); showInfo(id) }
        }
        b.btnCalibrate.setOnClickListener {
            val r = Native.calibrate(engine)
            if (r.startsWith("1")) {
                prefs.edit().putFloat("azimuth_offset", Native.getAzimuthOffset(engine).toFloat()).apply()
                astro.post(tick)
            }
            toast(r.substringAfter('|'))
        }
        b.btnCalibrate.setOnLongClickListener {
            Native.setAzimuthOffset(engine, 0.0)
            prefs.edit().putFloat("azimuth_offset", 0f).apply()
            astro.post(tick)
            toast("Recalage annulé : retour à la boussole seule.")
            true
        }
        b.btnLines.isSelected = true
        b.btnLines.setOnClickListener {
            b.sky.showLines = !b.sky.showLines
            b.btnLines.isSelected = b.sky.showLines
        }
        b.btnCamera.isSelected = cameraEnabled
        b.btnCamera.setOnClickListener {
            cameraEnabled = !cameraEnabled
            prefs.edit().putBoolean("camera", cameraEnabled).apply()
            b.btnCamera.isSelected = cameraEnabled
            if (cameraEnabled) startCamera() else { stopCamera(); toast("Mode ciel seul : pincez pour zoomer.") }
        }
        b.btnNight.setOnClickListener { setNightMode(!nightMode) }
        b.sky.onTap = { id -> if (id != 0) showInfo(id) else hideInfo() }
        b.infoClose.setOnClickListener { hideInfo() }
        b.centerCard.setOnClickListener { if (centerShown != 0) showInfo(centerShown) }
    }

    private var centerShown = 0
    private var centerTextShown = ""

    /** Fiche courte de l'objet dans le viseur, mise à jour en continu. */
    private fun updateCenterCard() {
        val id = Native.center(engine)
        val text = if (id != 0) Native.centerText(engine) else ""
        val show = id != 0 && text.isNotEmpty() && b.infoCard.visibility != View.VISIBLE
        b.centerCard.visibility = if (show) View.VISIBLE else View.GONE
        if (!show || (id == centerShown && text == centerTextShown)) return
        centerShown = id
        centerTextShown = text
        val lines = text.split('\n')
        b.centerTitle.text = lines[0]
        b.centerSubtitle.text = lines.getOrElse(1) { "" }
        b.centerBody.text = lines.drop(2).joinToString("\n")
        b.centerBody.visibility = if (lines.size > 2) View.VISIBLE else View.GONE
    }

    private fun showInfo(id: Int) {
        infoTarget = id
        astro.post {
            val lines = Native.info(engine, id).split('\n')
            main.post {
                if (infoTarget != id || lines.size < 2) return@post
                b.infoTitle.text = lines[0]
                b.infoSubtitle.text = lines[1]
                b.infoBody.text = lines.drop(2).joinToString("\n")
                refreshGuideButton()
                b.infoCard.visibility = View.VISIBLE
                b.centerCard.visibility = View.GONE
            }
        }
    }

    private fun refreshGuideButton() {
        val id = infoTarget
        val guiding = Native.getTarget(engine) == id
        b.infoGuide.text = getString(if (guiding) R.string.stop_guide else R.string.guide_me)
        b.infoGuide.setOnClickListener {
            setGuide(if (guiding) 0 else id)
            refreshGuideButton()
        }
    }

    private fun hideInfo() {
        infoTarget = 0
        b.infoCard.visibility = View.GONE
    }

    private fun setGuide(id: Int) {
        Native.setTarget(engine, id)
        astro.post { Native.refreshGuide(engine) }
        b.sky.invalidate()
    }

    private fun setNightMode(on: Boolean) {
        nightMode = on
        b.btnNight.isSelected = on
        if (on) {
            val m = ColorMatrix(floatArrayOf(0.30f, 0.59f, 0.11f, 0f, 0f, 0f, 0f, 0f, 0f, 0f,
                0f, 0f, 0f, 0f, 0f, 0f, 0f, 0f, 1f, 0f))
            b.root.setLayerType(View.LAYER_TYPE_HARDWARE, Paint().apply { colorFilter = ColorMatrixColorFilter(m) })
        } else {
            b.root.setLayerType(View.LAYER_TYPE_NONE, null)
        }
    }

    // --- Caméra ----------------------------------------------------------------------------

    private fun startCamera() {
        if (!cameraEnabled || !granted(Manifest.permission.CAMERA)) { b.sky.cameraActive = false; return }
        val future = ProcessCameraProvider.getInstance(this)
        future.addListener({
            val provider = runCatching { future.get() }.getOrNull() ?: return@addListener
            cameraProvider = provider
            if (!cameraEnabled || !resumed) return@addListener
            val preview = Preview.Builder().setResolutionSelector(
                ResolutionSelector.Builder().setAspectRatioStrategy(AspectRatioStrategy.RATIO_4_3_FALLBACK_AUTO_STRATEGY).build()
            ).build()
            preview.setSurfaceProvider(b.preview.surfaceProvider)
            runCatching {
                provider.unbindAll()
                provider.bindToLifecycle(this, CameraSelector.DEFAULT_BACK_CAMERA, preview)
            }.onSuccess {
                readCameraFov()
                b.preview.visibility = View.VISIBLE
                b.sky.cameraActive = true
            }.onFailure {
                b.sky.cameraActive = false
                toast("Caméra indisponible : affichage du ciel seul.")
            }
        }, ContextCompat.getMainExecutor(this))
    }

    private fun stopCamera() {
        cameraProvider?.unbindAll()
        b.preview.visibility = View.INVISIBLE
        b.sky.cameraActive = false
    }

    /** Champ de vision réel de la caméra arrière (taille du capteur et focale). */
    private fun readCameraFov() {
        val cm = getSystemService(CAMERA_SERVICE) as CameraManager
        runCatching {
            val id = cm.cameraIdList.first {
                cm.getCameraCharacteristics(it).get(CameraCharacteristics.LENS_FACING) == CameraCharacteristics.LENS_FACING_BACK
            }
            val ch = cm.getCameraCharacteristics(id)
            val focal = ch.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS)!!.first()
            val size = ch.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE)!!
            val pixels = ch.get(CameraCharacteristics.SENSOR_INFO_PIXEL_ARRAY_SIZE)!!
            val active = ch.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE)!!
            val wMm = size.width * active.width() / pixels.width
            val hMm = size.height * active.height() / pixels.height
            b.sky.cameraFovDeg = Math.toDegrees(2.0 * atan(max(wMm, hMm) / (2.0 * focal))).toFloat()
            b.sky.cameraAspect = max(active.width(), active.height()).toFloat() / min(active.width(), active.height())
        }.onFailure { b.sky.cameraFovDeg = 66f }
    }

    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_LONG).show()
}

package app.firmament.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.os.Build
import android.util.AttributeSet
import android.util.TypedValue
import android.view.GestureDetector
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import app.firmament.Native

/**
 * Peint les commandes de dessin calculées par le cœur C (fm_frame). Toute la logique
 * (projection, sol, flèche de guidage, phase de la Lune…) est en C ; ici on ne fait que dessiner.
 */
class SkyView @JvmOverloads constructor(context: Context, attrs: AttributeSet? = null) : View(context, attrs) {

    var engine = 0L
    var cameraActive = false
        set(v) { field = v; invalidate() }
    var cameraFovDeg = 0f
    var cameraAspect = 4f / 3f
    /** Champ de vision sans caméra, modifiable par pincement. */
    var manualFovDeg = 80f
    var showLines = true
        set(v) { field = v; invalidate() }
    var onTap: ((Int) -> Unit)? = null

    private val dp = resources.displayMetrics.density
    private var ops = FloatArray(65536)

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val path = Path()
    private val textPaints = arrayOf(
        textPaint(12f, Color.WHITE, Paint.Align.LEFT),
        textPaint(11f, Color.argb(170, 160, 190, 255), Paint.Align.CENTER).apply { letterSpacing = 0.12f },
        textPaint(18f, Color.rgb(170, 240, 170), Paint.Align.CENTER).apply { isFakeBoldText = true },
        textPaint(13f, Color.rgb(170, 240, 170), Paint.Align.CENTER).apply { isFakeBoldText = true },
        textPaint(14f, Color.rgb(255, 200, 80), Paint.Align.CENTER).apply { isFakeBoldText = true },
        textPaint(11f, Color.argb(200, 190, 170, 255), Paint.Align.LEFT),
    )
    private val outline = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val dashed = android.graphics.DashPathEffect(floatArrayOf(3f * dp, 3f * dp), 0f)

    private fun textPaint(size: Float, color: Int, align: Paint.Align) = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, size, resources.displayMetrics); this.color = color; textAlign = align
        setShadowLayer(3 * dp, 0f, 0f, Color.BLACK)
    }

    private val tap = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent) = true
        override fun onSingleTapUp(e: MotionEvent): Boolean {
            if (engine != 0L) onTap?.invoke(Native.pick(engine, e.x, e.y))
            return true
        }
    })
    private val pinch = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(d: ScaleGestureDetector): Boolean {
            if (cameraActive) return false
            manualFovDeg = (manualFovDeg / d.scaleFactor).coerceIn(15f, 130f)
            invalidate()
            return true
        }
    })

    override fun onTouchEvent(event: MotionEvent): Boolean {
        pinch.onTouchEvent(event)
        if (!pinch.isInProgress) tap.onTouchEvent(event)
        return true
    }

    override fun onDraw(canvas: Canvas) {
        val h = engine
        if (h == 0L || !Native.hasOrientation(h)) return
        val camera = cameraActive && cameraFovDeg > 0f
        val fov = if (camera) cameraFovDeg else manualFovDeg
        val aspect = if (camera) cameraAspect else 0f
        val now = System.currentTimeMillis().toDouble()
        var n = Native.frame(h, width.toFloat(), height.toFloat(), dp, fov, aspect, camera, showLines, now, ops)
        if (n > ops.size) {
            ops = FloatArray(n * 2)
            n = Native.frame(h, width.toFloat(), height.toFloat(), dp, fov, aspect, camera, showLines, now, ops)
        }
        paint(canvas, n, Native.frameLabels(h).split('\n'))

        val flags = Native.frameFlags(h)
        if (flags and Native.FLAG_TARGET_ENTERED != 0) {
            performHapticFeedback(
                if (Build.VERSION.SDK_INT >= 30) HapticFeedbackConstants.CONFIRM else HapticFeedbackConstants.LONG_PRESS
            )
        }
        if (flags and Native.FLAG_ANIMATING != 0) postInvalidateOnAnimation()
    }

    private fun rgb(v: Float, alpha: Int = 255): Int {
        val c = v.toInt()
        return Color.argb(alpha, (c shr 16) and 255, (c shr 8) and 255, c and 255)
    }

    private fun polygon(start: Int, count: Int) {
        path.reset()
        for (k in 0 until count) {
            val x = ops[start + 2 * k]
            val y = ops[start + 2 * k + 1]
            if (k == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        path.close()
    }

    private fun paint(canvas: Canvas, n: Int, labels: List<String>) {
        val o = ops
        var i = 0
        while (i < n) {
            when (o[i++].toInt()) {
                Native.OP_END -> return
                Native.OP_BACKGROUND -> canvas.drawColor(rgb(o[i++]))
                Native.OP_GROUND -> {
                    fill.color = rgb(o[i], o[i + 1].toInt())
                    val count = o[i + 2].toInt()
                    polygon(i + 3, count)
                    canvas.drawPath(path, fill)
                    i += 3 + 2 * count
                }
                Native.OP_HORIZON -> {
                    stroke.color = Color.argb(220, 140, 220, 140); stroke.strokeWidth = 1.6f * dp
                    canvas.drawLine(o[i], o[i + 1], o[i + 2], o[i + 3], stroke)
                    i += 4
                }
                Native.OP_LINES -> {
                    val low = o[i].toInt() == 1
                    val count = o[i + 1].toInt()
                    stroke.color = Color.argb(if (low) 55 else 120, 120, 170, 255)
                    stroke.strokeWidth = 1.1f * dp
                    canvas.drawLines(o, i + 2, count * 4, stroke)
                    i += 2 + 4 * count
                }
                Native.OP_STARS -> {
                    val count = o[i++].toInt()
                    repeat(count) {
                        fill.color = rgb(o[i + 3], o[i + 4].toInt())
                        canvas.drawCircle(o[i], o[i + 1], o[i + 2], fill)
                        i += 5
                    }
                }
                Native.OP_TEXT -> {
                    val style = o[i].toInt().coerceIn(0, textPaints.size - 1)
                    var s = labels.getOrElse(o[i + 3].toInt()) { "" }
                    if (style == Native.TEXT_CONSTELLATION) s = s.uppercase()
                    canvas.drawText(s, o[i + 1], o[i + 2], textPaints[style])
                    i += 4
                }
                Native.OP_SUN -> {
                    val x = o[i]; val y = o[i + 1]; val r = o[i + 2]
                    fill.color = Color.argb(40, 255, 220, 120)
                    for (g in 3 downTo 1) canvas.drawCircle(x, y, r * (1 + g * 0.6f), fill)
                    fill.color = Color.rgb(255, 236, 150)
                    canvas.drawCircle(x, y, r, fill)
                    i += 3
                }
                Native.OP_MOON -> {
                    val x = o[i]; val y = o[i + 1]; val r = o[i + 2]
                    val count = o[i + 3].toInt()
                    fill.color = Color.argb(225, 48, 50, 62)
                    canvas.drawCircle(x, y, r, fill)
                    polygon(i + 4, count)
                    fill.color = Color.rgb(246, 243, 226)
                    canvas.drawPath(path, fill)
                    stroke.color = Color.argb(110, 255, 255, 255); stroke.strokeWidth = dp
                    canvas.drawCircle(x, y, r, stroke)
                    i += 4 + 2 * count
                }
                Native.OP_PLANET -> {
                    val x = o[i]; val y = o[i + 1]; val r = o[i + 2]
                    fill.color = rgb(o[i + 3], o[i + 4].toInt())
                    canvas.drawCircle(x, y, r, fill)
                    if (o[i + 5] != 0f) {
                        stroke.color = fill.color; stroke.strokeWidth = 1.2f * dp
                        canvas.drawOval(x - 2 * r, y - 0.6f * r, x + 2 * r, y + 0.6f * r, stroke)
                    }
                    i += 6
                }
                Native.OP_TARGET -> {
                    val x = o[i]; val y = o[i + 1]; val r = o[i + 2]
                    val pulse = (System.currentTimeMillis() % 1200L) / 1200f
                    stroke.strokeWidth = 2.5f * dp
                    stroke.color = Color.rgb(255, 200, 80)
                    canvas.drawCircle(x, y, r, stroke)
                    stroke.color = Color.argb((180 * (1 - pulse)).toInt(), 255, 200, 80)
                    canvas.drawCircle(x, y, r * (1 + 0.7f * pulse), stroke)
                    i += 3
                }
                Native.OP_ARROW -> {
                    fill.color = Color.argb(170, 0, 0, 0)
                    canvas.drawCircle(o[i], o[i + 1], o[i + 2], fill)
                    polygon(i + 3, 4)
                    fill.color = Color.rgb(255, 200, 80)
                    canvas.drawPath(path, fill)
                    i += 11
                }
                Native.OP_RETICLE -> {
                    val x = o[i]; val y = o[i + 1]; val r = o[i + 2]
                    val locked = o[i + 3] != 0f      // un objet est dans le viseur
                    stroke.color = if (locked) Color.argb(230, 255, 200, 80) else Color.argb(150, 255, 255, 255)
                    stroke.strokeWidth = (if (locked) 2f else 1.2f) * dp
                    canvas.drawCircle(x, y, r, stroke)
                    canvas.drawLine(x - 1.57f * r, y, x - 0.57f * r, y, stroke)
                    canvas.drawLine(x + 0.57f * r, y, x + 1.57f * r, y, stroke)
                    canvas.drawLine(x, y - 1.57f * r, x, y - 0.57f * r, stroke)
                    canvas.drawLine(x, y + 0.57f * r, x, y + 1.57f * r, stroke)
                    i += 4
                }
                Native.OP_OUTLINE -> {
                    val count = o[i + 1].toInt()
                    outline.color = Color.argb(o[i].toInt(), 176, 190, 214)
                    outline.strokeWidth = 2.2f * dp
                    canvas.drawLines(o, i + 2, count * 4, outline)
                    i += 2 + 4 * count
                }
                Native.OP_DSO -> {
                    val count = o[i++].toInt()
                    stroke.strokeWidth = 1.2f * dp
                    repeat(count) {
                        val x = o[i]; val y = o[i + 1]; val r = o[i + 2]
                        stroke.color = Color.argb(o[i + 4].toInt(), 190, 170, 255)
                        when (o[i + 3].toInt()) {
                            Native.DSO_GALAXY -> canvas.drawOval(x - r, y - 0.5f * r, x + r, y + 0.5f * r, stroke)
                            Native.DSO_GLOBULAR -> {
                                canvas.drawCircle(x, y, r, stroke)
                                canvas.drawLine(x - r, y, x + r, y, stroke)
                                canvas.drawLine(x, y - r, x, y + r, stroke)
                            }
                            Native.DSO_OPEN -> {
                                stroke.pathEffect = dashed
                                canvas.drawCircle(x, y, r, stroke)
                                stroke.pathEffect = null
                            }
                            Native.DSO_NEBULA -> canvas.drawRoundRect(x - r, y - r, x + r, y + r, 0.4f * r, 0.4f * r, stroke)
                            else -> {   // nébuleuse planétaire
                                canvas.drawCircle(x, y, 0.6f * r, stroke)
                                canvas.drawLine(x - r, y, x - 0.6f * r, y, stroke)
                                canvas.drawLine(x + 0.6f * r, y, x + r, y, stroke)
                                canvas.drawLine(x, y - r, x, y - 0.6f * r, stroke)
                                canvas.drawLine(x, y + 0.6f * r, x, y + r, stroke)
                            }
                        }
                        i += 5
                    }
                }
                else -> return   // commande inconnue : on s'arrête proprement
            }
        }
    }
}

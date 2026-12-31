package com.aether.studio

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.util.AttributeSet
import android.view.View
import kotlin.math.min

data class DrawCmd(
    val op: String,
    val a: Float,
    val b: Float,
    val c: Float,
    val d: Float,
    val s: String,
    val color: String
)

class AetherCanvasView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyleAttr: Int = 0
) : View(context, attrs, defStyleAttr) {

    private var commands: List<DrawCmd> = emptyList()
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

    fun setCommands(cmds: List<DrawCmd>) {
        commands = cmds
        invalidate()
    }

    private fun parseColorSafe(raw: String, fallback: Int): Int {
        return try {
            if (raw.isNotBlank()) Color.parseColor(raw) else fallback
        } catch (_: IllegalArgumentException) {
            fallback
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        canvas.drawColor(Color.parseColor("#0A0F1A"))
        if (commands.isEmpty()) return

        var logicalW = 400f
        var logicalH = 400f
        for (cmd in commands) {
            if (cmd.op == "canvas" && cmd.a > 0f && cmd.b > 0f) {
                logicalW = cmd.a
                logicalH = cmd.b
            }
        }

        val scale = min(width / logicalW, height / logicalH)
        val offsetX = (width - logicalW * scale) / 2f
        val offsetY = (height - logicalH * scale) / 2f

        canvas.save()
        canvas.translate(offsetX, offsetY)
        canvas.scale(scale, scale)
        canvas.clipRect(0f, 0f, logicalW, logicalH)

        for (cmd in commands) {
            when (cmd.op) {
                "clear" -> {
                    canvas.drawColor(parseColorSafe(cmd.color, Color.parseColor("#0B1020")))
                }
                "rect" -> {
                    paint.style = Paint.Style.FILL
                    paint.color = parseColorSafe(cmd.color, Color.parseColor("#2DD4BF"))
                    canvas.drawRect(cmd.a, cmd.b, cmd.a + cmd.c, cmd.b + cmd.d, paint)
                }
                "circle" -> {
                    paint.style = Paint.Style.FILL
                    paint.color = parseColorSafe(cmd.color, Color.parseColor("#2DD4BF"))
                    canvas.drawCircle(cmd.a, cmd.b, cmd.c, paint)
                }
                "line" -> {
                    paint.style = Paint.Style.STROKE
                    paint.strokeWidth = 2.5f
                    paint.color = parseColorSafe(cmd.color, Color.parseColor("#E2E8F0"))
                    canvas.drawLine(cmd.a, cmd.b, cmd.c, cmd.d, paint)
                }
                "text" -> {
                    paint.style = Paint.Style.FILL
                    paint.color = parseColorSafe(cmd.color, Color.parseColor("#E2E8F0"))
                    paint.textSize = if (cmd.c > 0f) cmd.c else 16f
                    canvas.drawText(cmd.s, cmd.a, cmd.b, paint)
                }
            }
        }
        canvas.restore()
    }
}

package com.waderaid.abyssalgarden.vr

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import java.nio.ByteBuffer

data class MenuButton(val id: String, val rect: RectF, val label: String, val active: Boolean = false, val accent: Boolean = false)

data class MenuSnapshot(
    val loadingProgress: Float = 0.05f,
    val loadingLabel: String = "Diving into Abyssal Garden…",
    val sceneReady: Boolean = false,
    val depthM: Float = 41f,
    val speedMs: Float = 0f,
    val fps: Float = 72f,
    val zoneName: String = "Kelp Canyon",
    val viewpoint: Int = 0,
    val tourActive: Boolean = false,
    val audioMode: Int = 0,
    val muted: Boolean = false,
    val volume: Float = 0.85f,
    val audioBadge: String = "Atmos 7.1.4",
    val quality: Int = 1,
    val smoothTurn: Boolean = false,
    val updateState: UpdateState = UpdateState(),
)

class VrMenuRenderer(
    private val width: Int = 1024,
    private val height: Int = 768,
    private val onAction: (buttonId: String) -> Unit,
) {
    private val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
    private val canvas = Canvas(bitmap)
    private val rgbaBytes = ByteArray(width * height * 4)
    private val rgbaBuffer = ByteBuffer.wrap(rgbaBytes)
    private val buttons = mutableListOf<MenuButton>()
    private var hoverId: String? = null
    private var lastSnapshot = MenuSnapshot()

    private val bgPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val cardPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(200, 5, 24, 38) }
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE; strokeWidth = 2.5f; color = Color.argb(130, 127, 243, 255)
    }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(232, 251, 255) }
    private val subPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(127, 243, 255) }
    private val btnPaint = Paint(Paint.ANTI_ALIAS_FLAG)

    @Synchronized
    fun onPointerMove(u: Float, v: Float): Boolean {
        val x = u * width
        val y = v * height
        val hit = buttons.firstOrNull { it.rect.contains(x, y) }?.id
        if (hit != hoverId) {
            hoverId = hit
            return true
        }
        return false
    }

    @Synchronized
    fun onPointerClick(u: Float, v: Float) {
        val x = u * width
        val y = v * height
        val hit = buttons.firstOrNull { it.rect.contains(x, y) }
        if (hit != null) onAction(hit.id)
    }

    @Synchronized
    fun render(snap: MenuSnapshot): ByteArray {
        lastSnapshot = snap
        buttons.clear()

        // Deep-ocean glassmorphic panel background
        bgPaint.shader = LinearGradient(
            0f, 0f, width.toFloat(), height.toFloat(),
            Color.argb(238, 4, 22, 34),
            Color.argb(238, 6, 36, 52),
            Shader.TileMode.CLAMP
        )
        canvas.drawColor(Color.TRANSPARENT, android.graphics.PorterDuff.Mode.CLEAR)
        val panelRect = RectF(10f, 10f, width - 10f, height - 10f)
        canvas.drawRoundRect(panelRect, 34f, 34f, bgPaint)
        strokePaint.color = Color.argb(170, 127, 243, 255)
        canvas.drawRoundRect(panelRect, 34f, 34f, strokePaint)

        // Header
        textPaint.typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        textPaint.textSize = 42f
        canvas.drawText("ABYSSAL GARDEN", 44f, 68f, textPaint)
        subPaint.typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        subPaint.textSize = 20f
        canvas.drawText("QUEST 3 VR  •  SPATIAL ATMOS  •  v${snap.updateState.currentVersion}", 46f, 98f, subPaint)

        // Telemetry pill top-right
        val telRect = RectF(640f, 32f, 980f, 98f)
        canvas.drawRoundRect(telRect, 18f, 18f, cardPaint)
        textPaint.textSize = 20f
        canvas.drawText("%.1fm depth  •  %.0f FPS".format(snap.depthM, snap.fps), 662f, 61f, textPaint)
        subPaint.textSize = 16f
        canvas.drawText("${snap.zoneName}  •  %.1f m/s".format(snap.speedMs), 662f, 84f, subPaint)

        // Loading bar overlay if scene is still baking
        if (!snap.sceneReady) {
            val lRect = RectF(44f, 140f, 980f, 250f)
            canvas.drawRoundRect(lRect, 20f, 20f, cardPaint)
            textPaint.textSize = 26f
            canvas.drawText(snap.loadingLabel, 72f, 185f, textPaint)
            val barBg = RectF(72f, 206f, 952f, 228f)
            btnPaint.color = Color.argb(220, 3, 15, 24)
            canvas.drawRoundRect(barBg, 11f, 11f, btnPaint)
            val fillW = (barBg.width() * snap.loadingProgress.coerceIn(0.03f, 1f))
            btnPaint.shader = LinearGradient(72f, 206f, 72f + fillW, 228f,
                Color.rgb(20, 169, 196), Color.rgb(159, 246, 255), Shader.TileMode.CLAMP)
            canvas.drawRoundRect(RectF(72f, 206f, 72f + fillW, 228f), 11f, 11f, btnPaint)
            btnPaint.shader = null
        } else {
            // Primary Dive / Resume & Tour buttons
            drawButton(MenuButton("dive", RectF(44f, 126f, 490f, 192f), "DIVE IN / RESUME", accent = true))
            drawButton(MenuButton("tour", RectF(510f, 126f, 980f, 192f),
                if (snap.tourActive) "STOP GUIDED TOUR" else "GUIDED 60s TOUR", active = snap.tourActive))

            // Viewpoints row
            subPaint.textSize = 17f
            canvas.drawText("VIEWPOINTS", 44f, 224f, subPaint)
            val names = arrayOf("1 Kelp", "2 Wreck", "3 Arch", "4 Sponge", "5 Basin", "6 Grotto")
            val bw = 149f
            for (i in 0..5) {
                val x0 = 44f + i * (bw + 8.5f)
                drawButton(MenuButton("vp_$i", RectF(x0, 234f, x0 + bw, 286f), names[i], active = !snap.tourActive && snap.viewpoint == i))
            }
        }

        // Spatial Atmos Audio Card
        val audioCard = RectF(44f, 308f, 980f, 474f)
        canvas.drawRoundRect(audioCard, 22f, 22f, cardPaint)
        strokePaint.color = Color.argb(90, 127, 243, 255)
        canvas.drawRoundRect(audioCard, 22f, 22f, strokePaint)
        subPaint.textSize = 18f
        canvas.drawText("SPATIAL ATMOS OCEAN AUDIO", 68f, 340f, subPaint)
        textPaint.textSize = 17f
        canvas.drawText("HW: ${snap.audioBadge}", 460f, 340f, textPaint)

        drawButton(MenuButton("audio_0", RectF(68f, 356f, 352f, 408f), "Atmos 7.1.4 VR", active = snap.audioMode == 0))
        drawButton(MenuButton("audio_1", RectF(366f, 356f, 658f, 408f), "Horizon Spatializer", active = snap.audioMode == 1))
        drawButton(MenuButton("audio_2", RectF(672f, 356f, 956f, 408f), "Dolby DD+ + 3D", active = snap.audioMode == 2))

        drawButton(MenuButton("mute", RectF(68f, 420f, 246f, 460f), if (snap.muted) "UNMUTE" else "MUTE AUDIO", active = snap.muted))
        drawButton(MenuButton("vol_down", RectF(268f, 420f, 352f, 460f), "VOL -"))
        textPaint.textSize = 20f
        canvas.drawText("VOL ${(snap.volume * 100).toInt()}%", 380f, 447f, textPaint)
        drawButton(MenuButton("vol_up", RectF(504f, 420f, 588f, 460f), "VOL +"))

        // Controls / Quality Card
        val ctrlCard = RectF(44f, 490f, 980f, 578f)
        canvas.drawRoundRect(ctrlCard, 22f, 22f, cardPaint)
        canvas.drawRoundRect(ctrlCard, 22f, 22f, strokePaint)
        subPaint.textSize = 17f
        canvas.drawText("GRAPHICS", 68f, 518f, subPaint)
        drawButton(MenuButton("q_2", RectF(68f, 526f, 198f, 566f), "LOW", active = snap.quality == 2))
        drawButton(MenuButton("q_1", RectF(208f, 526f, 348f, 566f), "MEDIUM", active = snap.quality == 1))
        drawButton(MenuButton("q_0", RectF(358f, 526f, 488f, 566f), "HIGH", active = snap.quality == 0))

        canvas.drawText("TURN MODE", 530f, 518f, subPaint)
        drawButton(MenuButton("turn_snap", RectF(530f, 526f, 738f, 566f), "SNAP 30°", active = !snap.smoothTurn))
        drawButton(MenuButton("turn_smooth", RectF(748f, 526f, 956f, 566f), "SMOOTH", active = snap.smoothTurn))

        // Check for Updates Card
        val updCard = RectF(44f, 594f, 980f, 736f)
        canvas.drawRoundRect(updCard, 22f, 22f, cardPaint)
        strokePaint.color = if (snap.updateState.status == UpdateState.Status.UPDATE_AVAILABLE ||
            snap.updateState.status == UpdateState.Status.READY_TO_INSTALL) {
            Color.argb(210, 80, 255, 190)
        } else {
            Color.argb(90, 127, 243, 255)
        }
        canvas.drawRoundRect(updCard, 22f, 22f, strokePaint)

        subPaint.textSize = 17f
        canvas.drawText("UPDATES  •  GITHUB RELEASES", 68f, 624f, subPaint)
        textPaint.textSize = 21f
        canvas.drawText(snap.updateState.message.take(56), 68f, 658f, textPaint)

        if (snap.updateState.status == UpdateState.Status.DOWNLOADING) {
            val pbBg = RectF(68f, 676f, 640f, 698f)
            btnPaint.color = Color.argb(220, 3, 15, 24)
            canvas.drawRoundRect(pbBg, 10f, 10f, btnPaint)
            val fw = pbBg.width() * snap.updateState.downloadProgress.coerceIn(0.02f, 1f)
            btnPaint.color = Color.rgb(66, 245, 188)
            canvas.drawRoundRect(RectF(68f, 676f, 68f + fw, 698f), 10f, 10f, btnPaint)
        } else {
            val notes = snap.updateState.latestRelease?.notes?.lineSequence()?.firstOrNull()?.take(58)
                ?: "L-Stick: Swim  •  R-Stick: Turn / Up-Down  •  Trigger: Boost  •  X: Menu"
            subPaint.textSize = 16f
            canvas.drawText(notes, 68f, 692f, subPaint)
        }

        val checkBtnLabel = if (snap.updateState.status == UpdateState.Status.CHECKING) "CHECKING…" else "CHECK FOR UPDATES"
        drawButton(MenuButton("upd_check", RectF(660f, 616f, 956f, 666f), checkBtnLabel))
        when (snap.updateState.status) {
            UpdateState.Status.UPDATE_AVAILABLE -> {
                if (snap.updateState.latestRelease?.apkUrl != null) {
                    drawButton(MenuButton("upd_install", RectF(660f, 674f, 956f, 720f), "DOWNLOAD & INSTALL", accent = true))
                }
            }
            UpdateState.Status.READY_TO_INSTALL -> {
                drawButton(MenuButton("upd_install", RectF(660f, 674f, 956f, 720f), "INSTALL APK NOW", accent = true))
            }
            else -> {
                subPaint.textSize = 15f
                canvas.drawText("A: Next View  •  B: Guided Tour", 666f, 704f, subPaint)
            }
        }

        rgbaBuffer.rewind()
        bitmap.copyPixelsToBuffer(rgbaBuffer)
        return rgbaBytes
    }

    private fun drawButton(btn: MenuButton) {
        buttons.add(btn)
        val hovered = (btn.id == hoverId)
        when {
            btn.accent -> btnPaint.color = if (hovered) Color.rgb(175, 250, 255) else Color.rgb(74, 214, 232)
            btn.active -> btnPaint.color = if (hovered) Color.rgb(64, 198, 224) else Color.rgb(28, 152, 178)
            hovered -> btnPaint.color = Color.argb(230, 32, 92, 118)
            else -> btnPaint.color = Color.argb(210, 14, 46, 66)
        }
        canvas.drawRoundRect(btn.rect, 14f, 14f, btnPaint)
        if (hovered || btn.active) {
            strokePaint.color = if (btn.accent) Color.WHITE else Color.rgb(159, 246, 255)
            canvas.drawRoundRect(btn.rect, 14f, 14f, strokePaint)
        }
        textPaint.color = if (btn.accent) Color.rgb(3, 30, 42) else Color.rgb(232, 251, 255)
        textPaint.textSize = if (btn.rect.height() >= 58f) 22f else 18f
        val tw = textPaint.measureText(btn.label)
        val tx = btn.rect.centerX() - tw * 0.5f
        val ty = btn.rect.centerY() - (textPaint.descent() + textPaint.ascent()) * 0.5f
        canvas.drawText(btn.label, tx, ty, textPaint)
        textPaint.color = Color.rgb(232, 251, 255)
    }
}

package com.waderaid.abyssalgarden.vr

import android.app.NativeActivity
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log

class MainActivity : NativeActivity() {
    companion object {
        init {
            System.loadLibrary("abyssal_vr")
        }
    }

    private lateinit var audioBridge: AtmosAudioBridge
    private lateinit var menuRenderer: VrMenuRenderer
    private lateinit var updateManager: UpdateManager
    private val mainHandler = Handler(Looper.getMainLooper())

    @Volatile
    private var snapshot = MenuSnapshot()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Log.i("AbyssalMain", "MainActivity onCreate v${BuildConfig.VERSION_NAME}")

        audioBridge = AtmosAudioBridge(
            context = this,
            onStemDecoded = { name, ch, sr, pcm -> nativeSetStem(name, ch, sr, pcm) },
            onRender714 = { out12, frames -> nativeRender714(out12, frames) },
            onNativeModeChange = { mode -> nativeSetAudioMode(mode) },
            onNativeMuteChange = { m -> nativeSetMuted(m) },
            onNativeVolumeChange = { v -> nativeSetVolume(v) },
        )

        snapshot = snapshot.copy(audioBadge = audioBridge.capabilities.badgeText())

        menuRenderer = VrMenuRenderer { buttonId -> handleMenuAction(buttonId) }
        updateManager = UpdateManager(this) { updState ->
            snapshot = snapshot.copy(updateState = updState)
            pushMenuBitmap()
        }

        pushMenuBitmap()
        audioBridge.loadAllStemsAsync {
            // Once all real ocean stems are decoded into native SpatialAtmosEngine, refresh badge
            pushMenuBitmap()
        }
        // Perform a silent background release check shortly after launch
        mainHandler.postDelayed({ updateManager.checkForUpdates() }, 4_500L)
    }

    private fun handleMenuAction(id: String) {
        when {
            id == "dive" -> nativeSetMenuVisible(false)
            id == "tour" -> {
                val next = !snapshot.tourActive
                snapshot = snapshot.copy(tourActive = next)
                nativeSetTourActive(next)
                if (next) nativeSetMenuVisible(false)
            }
            id.startsWith("vp_") -> {
                val idx = id.removePrefix("vp_").toIntOrNull() ?: 0
                snapshot = snapshot.copy(viewpoint = idx, tourActive = false)
                nativeJumpViewpoint(idx)
                nativeSetMenuVisible(false)
            }
            id.startsWith("audio_") -> {
                val mode = id.removePrefix("audio_").toIntOrNull() ?: 0
                audioBridge.setMode(mode)
                snapshot = snapshot.copy(audioMode = audioBridge.currentMode)
            }
            id == "mute" -> {
                audioBridge.setMuted(!audioBridge.muted)
                snapshot = snapshot.copy(muted = audioBridge.muted)
            }
            id == "vol_down" -> {
                audioBridge.adjustVolume(-0.1f)
                snapshot = snapshot.copy(volume = audioBridge.volume)
            }
            id == "vol_up" -> {
                audioBridge.adjustVolume(0.1f)
                snapshot = snapshot.copy(volume = audioBridge.volume)
            }
            id.startsWith("q_") -> {
                val q = id.removePrefix("q_").toIntOrNull() ?: 1
                snapshot = snapshot.copy(quality = q)
                nativeSetQuality(q)
            }
            id == "turn_snap" -> {
                snapshot = snapshot.copy(smoothTurn = false)
                nativeSetSmoothTurn(false)
            }
            id == "turn_smooth" -> {
                snapshot = snapshot.copy(smoothTurn = true)
                nativeSetSmoothTurn(true)
            }
            id == "upd_check" -> updateManager.checkForUpdates()
            id == "upd_install" -> {
                when (updateManager.state.status) {
                    UpdateState.Status.READY_TO_INSTALL -> updateManager.launchInstaller()
                    UpdateState.Status.UPDATE_AVAILABLE -> updateManager.downloadAndInstall()
                    else -> {}
                }
            }
        }
        pushMenuBitmap()
    }

    private val menuLock = Any()

    private fun pushMenuBitmap() {
        synchronized(menuLock) {
            val bytes = menuRenderer.render(snapshot)
            nativeUploadMenuBitmap(bytes, 1024, 768)
        }
    }

    // Called from native OpenXR thread via JNI
    @Suppress("unused")
    fun onVrPointerMove(u: Float, v: Float) {
        if (menuRenderer.onPointerMove(u, v)) pushMenuBitmap()
    }

    @Suppress("unused")
    fun onVrPointerClick(u: Float, v: Float) {
        menuRenderer.onPointerClick(u, v)
    }

    @Suppress("unused")
    fun onVrTelemetry(depthM: Float, speedMs: Float, fps: Float, zone: Int, viewpoint: Int, tourActive: Boolean) {
        snapshot = snapshot.copy(
            depthM = depthM,
            speedMs = speedMs,
            fps = fps,
            zoneName = if (zone == 1) "Purple Grotto" else "Kelp Canyon",
            viewpoint = viewpoint,
            tourActive = tourActive,
        )
        pushMenuBitmap()
    }

    @Suppress("unused")
    fun onVrLoadingProgress(progress: Float, label: String) {
        snapshot = snapshot.copy(
            loadingProgress = progress,
            loadingLabel = label,
            sceneReady = progress >= 1.0f,
        )
        pushMenuBitmap()
    }

    override fun onDestroy() {
        audioBridge.release()
        super.onDestroy()
    }

    private external fun nativeUploadMenuBitmap(rgba: ByteArray, width: Int, height: Int)
    private external fun nativeSetStem(name: String, channels: Int, sampleRate: Int, samples: FloatArray)
    private external fun nativeRender714(outInterleaved12: FloatArray, numFrames: Int): Int
    private external fun nativeSetMenuVisible(visible: Boolean)
    private external fun nativeJumpViewpoint(index: Int)
    private external fun nativeSetTourActive(active: Boolean)
    private external fun nativeSetQuality(level: Int)
    private external fun nativeSetSmoothTurn(smooth: Boolean)
    private external fun nativeSetAudioMode(mode: Int)
    private external fun nativeSetMuted(muted: Boolean)
    private external fun nativeSetVolume(vol: Float)
}

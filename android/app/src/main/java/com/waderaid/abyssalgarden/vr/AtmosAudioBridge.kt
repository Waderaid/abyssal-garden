package com.waderaid.abyssalgarden.vr

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioTrack
import android.media.MediaCodec
import android.media.MediaCodecList
import android.media.MediaExtractor
import android.media.MediaFormat
import android.media.Spatializer
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log
import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import androidx.media3.exoplayer.ExoPlayer
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.concurrent.thread

data class AudioCapabilities(
    val hasDolbyAtmosJoc: Boolean,
    val hasDolbyDdpEac3: Boolean,
    val hasSystemSpatializer: Boolean,
    val spatializerHeadTracker: Boolean,
) {
    fun badgeText(): String = when {
        hasDolbyAtmosJoc && hasSystemSpatializer -> "Atmos E-AC-3 JOC + Spatializer 7.1.4"
        hasDolbyDdpEac3 -> "Dolby DD+ (E-AC-3) + 3D Objects"
        hasSystemSpatializer -> "Horizon Spatializer 7.1.4"
        else -> "7.1.4 VR HRTF Binaural"
    }
}

object AtmosCodecDetector {
    fun detectFromMimeTypes(decoderMimes: List<String>, hasSpatializer: Boolean, headTracker: Boolean): AudioCapabilities {
        val lower = decoderMimes.map { it.lowercase() }
        val joc = lower.any { it == "audio/eac3-joc" || it.contains("eac3-joc") }
        val eac3 = joc || lower.any { it == "audio/eac3" || it.contains("eac3") }
        return AudioCapabilities(joc, eac3, hasSpatializer, headTracker)
    }

    fun probe(context: Context): AudioCapabilities {
        val mimes = mutableListOf<String>()
        runCatching {
            val list = MediaCodecList(MediaCodecList.ALL_CODECS)
            for (info in list.codecInfos) {
                if (!info.isEncoder) mimes.addAll(info.supportedTypes)
            }
        }
        var hasSp = false
        var hasHt = false
        runCatching {
            val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
            val sp: Spatializer = am.spatializer
            hasSp = sp.isAvailable && sp.isEnabled && sp.immersiveAudioLevel != Spatializer.SPATIALIZER_IMMERSIVE_LEVEL_NONE
            hasHt = sp.isHeadTrackerAvailable
        }
        return detectFromMimeTypes(mimes, hasSp, hasHt)
    }
}

class AtmosAudioBridge(
    private val context: Context,
    private val onStemDecoded: (name: String, channels: Int, sampleRate: Int, samples: FloatArray) -> Unit,
    private val onRender714: (outInterleaved12: FloatArray, numFrames: Int) -> Int,
    private val onNativeModeChange: (mode: Int) -> Unit,
    private val onNativeMuteChange: (muted: Boolean) -> Unit,
    private val onNativeVolumeChange: (volume: Float) -> Unit,
) {
    val capabilities: AudioCapabilities = AtmosCodecDetector.probe(context)
    var currentMode: Int = MODE_BINAURAL_714
        private set
    var muted: Boolean = false
        private set
    var volume: Float = 0.85f
        private set

    private val mainHandler = Handler(Looper.getMainLooper())
    private var exoPlayer: ExoPlayer? = null
    @Volatile
    private var trackRunning = false
    private var track714: AudioTrack? = null
    private var trackThread: Thread? = null

    fun loadAllStemsAsync(onComplete: () -> Unit) {
        thread(name = "abyssal-audio-decode") {
            val stemNames = listOf(
                "ocean_deep_bed",
                "ocean_surround_bed",
                "ocean_surface_waves",
                "reef_hydrophone",
                "bubbles_underwater",
                "shipwreck_creak",
                "water_rush_swim",
                "whale_humpback",
                "whale_blue",
                "whale_52hz",
            )
            for (name in stemNames) {
                runCatching {
                    val decoded = decodeAssetOggToFloat("audio/stems/$name.ogg")
                    if (decoded != null) {
                        onStemDecoded(name, decoded.channels, decoded.sampleRate, decoded.samples)
                        Log.i("AbyssalAudio", "Loaded stem $name (${decoded.channels}ch @ ${decoded.sampleRate}Hz, ${decoded.samples.size} floats)")
                    }
                }.onFailure { e ->
                    Log.e("AbyssalAudio", "Failed decoding stem $name", e)
                }
            }
            mainHandler.post { onComplete() }
        }
    }

    fun setMode(mode: Int) {
        currentMode = mode.coerceIn(0, 2)
        // Stop modes not active
        if (currentMode != MODE_HORIZON_714) stop714Track()
        if (currentMode != MODE_DDP_EAC3) stopExoPlayer()

        if (currentMode == MODE_HORIZON_714) {
            if (!start714Track()) {
                // Gracefully fall back to Binaural 7.1.4 if headset refuses 12-ch PCM AudioTrack
                currentMode = MODE_BINAURAL_714
                Log.w("AbyssalAudio", "12-ch CHANNEL_OUT_7POINT1POINT4 unavailable; falling back to HRTF Binaural 7.1.4")
            }
        } else if (currentMode == MODE_DDP_EAC3) {
            startExoPlayer()
        }
        onNativeModeChange(currentMode)
    }

    fun setMuted(m: Boolean) {
        muted = m
        onNativeMuteChange(m)
        mainHandler.post { exoPlayer?.volume = if (m) 0f else volume * 0.72f }
    }

    fun adjustVolume(delta: Float) {
        volume = (volume + delta).coerceIn(0f, 1.25f)
        onNativeVolumeChange(volume)
        mainHandler.post { exoPlayer?.volume = if (muted) 0f else volume * 0.72f }
    }

    fun release() {
        stop714Track()
        stopExoPlayer()
    }

    private fun start714Track(): Boolean {
        if (trackRunning) return true
        return runCatching {
            val sr = 48_000
            val mask = AudioFormat.CHANNEL_OUT_7POINT1POINT4
            val minBuf = AudioTrack.getMinBufferSize(sr, mask, AudioFormat.ENCODING_PCM_FLOAT)
            if (minBuf <= 0) return false
            val attrs = AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                .setSpatializationBehavior(AudioAttributes.SPATIALIZATION_BEHAVIOR_AUTO)
                .build()
            val fmt = AudioFormat.Builder()
                .setSampleRate(sr)
                .setChannelMask(mask)
                .setEncoding(AudioFormat.ENCODING_PCM_FLOAT)
                .build()
            val track = AudioTrack.Builder()
                .setAudioAttributes(attrs)
                .setAudioFormat(fmt)
                .setBufferSizeInBytes(maxOf(minBuf * 2, 1024 * 12 * 4))
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
            track.play()
            track714 = track
            trackRunning = true
            trackThread = thread(name = "abyssal-714-track") {
                val block = 512
                val pcm = FloatArray(block * 12)
                while (trackRunning) {
                    val got = onRender714(pcm, block)
                    if (got > 0) {
                        track.write(pcm, 0, got * 12, AudioTrack.WRITE_BLOCKING)
                    } else {
                        Thread.sleep(5)
                    }
                }
            }
            true
        }.getOrElse { e ->
            Log.e("AbyssalAudio", "start714Track failed", e)
            false
        }
    }

    private fun stop714Track() {
        trackRunning = false
        val track = track714
        track?.runCatching {
            pause()
            flush()
        }
        runCatching { trackThread?.join(250) }
        trackThread = null
        track?.runCatching { release() }
        track714 = null
    }

    private fun startExoPlayer() {
        mainHandler.post {
            if (exoPlayer != null) return@post
            runCatching {
                val player = ExoPlayer.Builder(context).build().apply {
                    setMediaItem(MediaItem.fromUri(Uri.parse("asset:///audio/abyssal_ocean_ddp.mp4")))
                    repeatMode = Player.REPEAT_MODE_ALL
                    volume = if (muted) 0f else this@AtmosAudioBridge.volume * 0.72f
                    prepare()
                    play()
                }
                exoPlayer = player
                Log.i("AbyssalAudio", "ExoPlayer E-AC-3 5.1 bed started")
            }.onFailure { e ->
                Log.e("AbyssalAudio", "Failed starting ExoPlayer DD+ bed", e)
            }
        }
    }

    private fun stopExoPlayer() {
        mainHandler.post {
            exoPlayer?.release()
            exoPlayer = null
        }
    }

    private data class DecodedPcm(val channels: Int, val sampleRate: Int, val samples: FloatArray)

    private fun decodeAssetOggToFloat(assetPath: String): DecodedPcm? {
        val afd = context.assets.openFd(assetPath)
        val extractor = MediaExtractor()
        extractor.setDataSource(afd.fileDescriptor, afd.startOffset, afd.length)
        afd.close()

        var audioTrack = -1
        var format: MediaFormat? = null
        for (i in 0 until extractor.trackCount) {
            val f = extractor.getTrackFormat(i)
            val mime = f.getString(MediaFormat.KEY_MIME) ?: continue
            if (mime.startsWith("audio/")) {
                audioTrack = i
                format = f
                break
            }
        }
        if (audioTrack < 0 || format == null) {
            extractor.release()
            return null
        }
        extractor.selectTrack(audioTrack)
        val mime = format.getString(MediaFormat.KEY_MIME)!!
        val codec = MediaCodec.createDecoderByType(mime)
        codec.configure(format, null, null, 0)
        codec.start()

        val pcmBytes = ByteArrayOutputStream(1 shl 20)
        val info = MediaCodec.BufferInfo()
        var outChannels = format.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
        var outSr = format.getInteger(MediaFormat.KEY_SAMPLE_RATE)
        var inputDone = false
        var outputDone = false

        while (!outputDone) {
            if (!inputDone) {
                val inIdx = codec.dequeueInputBuffer(10_000)
                if (inIdx >= 0) {
                    val inBuf = codec.getInputBuffer(inIdx)!!
                    val sz = extractor.readSampleData(inBuf, 0)
                    if (sz < 0) {
                        codec.queueInputBuffer(inIdx, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                        inputDone = true
                    } else {
                        codec.queueInputBuffer(inIdx, 0, sz, extractor.sampleTime, 0)
                        extractor.advance()
                    }
                }
            }
            val outIdx = codec.dequeueOutputBuffer(info, 10_000)
            if (outIdx >= 0) {
                if (info.size > 0) {
                    val ob = codec.getOutputBuffer(outIdx)!!
                    ob.position(info.offset)
                    ob.limit(info.offset + info.size)
                    val chunk = ByteArray(info.size)
                    ob.get(chunk)
                    pcmBytes.write(chunk)
                }
                codec.releaseOutputBuffer(outIdx, false)
                if ((info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) outputDone = true
            } else if (outIdx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                val nf = codec.outputFormat
                if (nf.containsKey(MediaFormat.KEY_CHANNEL_COUNT)) outChannels = nf.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
                if (nf.containsKey(MediaFormat.KEY_SAMPLE_RATE)) outSr = nf.getInteger(MediaFormat.KEY_SAMPLE_RATE)
            }
        }
        codec.stop()
        codec.release()
        extractor.release()

        val raw = pcmBytes.toByteArray()
        val sbuf = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN).asShortBuffer()
        val floats = FloatArray(sbuf.remaining())
        for (i in floats.indices) floats[i] = sbuf.get(i) / 32768.0f
        return DecodedPcm(outChannels, outSr, floats)
    }

    companion object {
        const val MODE_BINAURAL_714 = 0
        const val MODE_HORIZON_714 = 1
        const val MODE_DDP_EAC3 = 2
    }
}

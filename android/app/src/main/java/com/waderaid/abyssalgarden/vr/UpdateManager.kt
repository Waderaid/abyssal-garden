package com.waderaid.abyssalgarden.vr

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.Settings
import androidx.core.content.FileProvider
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import kotlin.concurrent.thread

data class ReleaseInfo(
    val tagName: String,
    val version: String,
    val title: String,
    val notes: String,
    val htmlUrl: String,
    val apkName: String?,
    val apkUrl: String?,
    val apkSizeBytes: Long,
    val sha256Url: String?,
)

data class UpdateState(
    val status: Status = Status.IDLE,
    val currentVersion: String = BuildConfig.VERSION_NAME,
    val latestRelease: ReleaseInfo? = null,
    val message: String = "Up to date check ready",
    val downloadProgress: Float = 0f,
    val downloadedApk: File? = null,
) {
    enum class Status { IDLE, CHECKING, UP_TO_DATE, UPDATE_AVAILABLE, DOWNLOADING, READY_TO_INSTALL, ERROR }
}

object SemVer {
    private val regex = Regex("""^v?(\d+)(?:\.(\d+))?(?:\.(\d+))?(?:[-+].*)?$""")

    fun parse(raw: String): Triple<Int, Int, Int>? {
        val m = regex.matchEntire(raw.trim()) ?: return null
        val maj = m.groupValues[1].toIntOrNull() ?: return null
        val min = m.groupValues[2].toIntOrNull() ?: 0
        val pat = m.groupValues[3].toIntOrNull() ?: 0
        return Triple(maj, min, pat)
    }

    /** Returns >0 if [a] is newer than [b], 0 if equal, <0 if older. */
    fun compare(a: String, b: String): Int {
        val pa = parse(a) ?: return a.compareTo(b)
        val pb = parse(b) ?: return a.compareTo(b)
        if (pa.first != pb.first) return pa.first.compareTo(pb.first)
        if (pa.second != pb.second) return pa.second.compareTo(pb.second)
        return pa.third.compareTo(pb.third)
    }
}

object UpdateParser {
    fun parseReleaseJson(jsonText: String): ReleaseInfo {
        val obj = JSONObject(jsonText)
        val tag = obj.optString("tag_name", "").trim()
        val version = tag.removePrefix("v").removePrefix("V")
        val title = obj.optString("name", tag).ifBlank { tag }
        val notes = obj.optString("body", "").trim()
        val htmlUrl = obj.optString("html_url", "")
        var apkName: String? = null
        var apkUrl: String? = null
        var apkSize = 0L
        var shaUrl: String? = null

        val assets = obj.optJSONArray("assets")
        if (assets != null) {
            for (i in 0 until assets.length()) {
                val a = assets.getJSONObject(i)
                val name = a.optString("name", "")
                val dl = a.optString("browser_download_url", "")
                when {
                    name.equals("SHA256SUMS.txt", ignoreCase = true) ||
                        name.endsWith(".sha256", ignoreCase = true) -> shaUrl = dl
                    name.endsWith(".apk", ignoreCase = true) -> {
                        // Prefer release APK over debug APK if both exist
                        val prefer = apkName == null ||
                            (name.contains("release", true) && !apkName!!.contains("release", true))
                        if (prefer) {
                            apkName = name
                            apkUrl = dl
                            apkSize = a.optLong("size", 0L)
                        }
                    }
                }
            }
        }
        return ReleaseInfo(tag, version, title, notes, htmlUrl, apkName, apkUrl, apkSize, shaUrl)
    }

    fun findExpectedSha256(sumsText: String, targetFileName: String): String? {
        for (rawLine in sumsText.lineSequence()) {
            val line = rawLine.trim()
            if (line.isEmpty() || line.startsWith("#")) continue
            val parts = line.split(Regex("""\s+"""))
            if (parts.size >= 2) {
                val hash = parts[0].lowercase()
                val fname = parts.last().removePrefix("*").substringAfterLast('/')
                if (hash.length == 64 && fname == targetFileName) {
                    return hash
                }
            } else if (parts.size == 1 && parts[0].length == 64) {
                return parts[0].lowercase()
            }
        }
        return null
    }
}

class UpdateManager(
    private val context: Context,
    private val githubRepo: String = BuildConfig.GITHUB_REPO,
    private val currentVersion: String = BuildConfig.VERSION_NAME,
    private val onStateChanged: (UpdateState) -> Unit,
) {
    @Volatile
    var state: UpdateState = UpdateState(currentVersion = currentVersion)
        private set

    private val mainHandler = android.os.Handler(android.os.Looper.getMainLooper())

    private fun update(newState: UpdateState) {
        state = newState
        onStateChanged(newState)
    }

    fun checkForUpdates() {
        if (state.status == UpdateState.Status.CHECKING || state.status == UpdateState.Status.DOWNLOADING) return
        update(state.copy(status = UpdateState.Status.CHECKING, message = "Checking GitHub releases…"))

        thread(name = "abyssal-update-check") {
            try {
                val url = URL("https://api.github.com/repos/$githubRepo/releases/latest")
                val conn = (url.openConnection() as HttpURLConnection).apply {
                    requestMethod = "GET"
                    connectTimeout = 10_000
                    readTimeout = 10_000
                    setRequestProperty("Accept", "application/vnd.github+json")
                    setRequestProperty("User-Agent", "AbyssalGardenQuestVR/$currentVersion")
                }
                val code = conn.responseCode
                if (code == 404) {
                    update(UpdateState(
                        status = UpdateState.Status.UP_TO_DATE,
                        currentVersion = currentVersion,
                        message = "v$currentVersion (no GitHub releases published yet)"
                    ))
                    return@thread
                }
                if (code == 403 || code == 429) {
                    update(UpdateState(
                        status = UpdateState.Status.ERROR,
                        currentVersion = currentVersion,
                        message = "GitHub rate limit reached (HTTP $code). Try again shortly."
                    ))
                    return@thread
                }
                if (code !in 200..299) {
                    update(UpdateState(
                        status = UpdateState.Status.ERROR,
                        currentVersion = currentVersion,
                        message = "Update check failed (HTTP $code)"
                    ))
                    return@thread
                }
                val body = conn.inputStream.bufferedReader().use { it.readText() }
                conn.disconnect()
                val release = UpdateParser.parseReleaseJson(body)
                if (release.version.isNotBlank() && SemVer.compare(release.version, currentVersion) > 0) {
                    val msg = if (release.apkUrl != null) {
                        "Update v${release.version} available (${formatMb(release.apkSizeBytes)})"
                    } else {
                        "Release v${release.version} found (no APK asset attached)"
                    }
                    update(UpdateState(
                        status = UpdateState.Status.UPDATE_AVAILABLE,
                        currentVersion = currentVersion,
                        latestRelease = release,
                        message = msg,
                    ))
                } else {
                    update(UpdateState(
                        status = UpdateState.Status.UP_TO_DATE,
                        currentVersion = currentVersion,
                        latestRelease = release,
                        message = "You are up to date (v$currentVersion)",
                    ))
                }
            } catch (e: Exception) {
                update(UpdateState(
                    status = UpdateState.Status.ERROR,
                    currentVersion = currentVersion,
                    message = "Offline or check failed: ${e.message ?: "network error"}",
                ))
            }
        }
    }

    private fun openFollowingRedirects(
        urlStr: String,
        connectTimeoutMs: Int,
        readTimeoutMs: Int,
        accept: String? = null,
    ): HttpURLConnection {
        var current = URL(urlStr)
        repeat(6) {
            val conn = (current.openConnection() as HttpURLConnection).apply {
                requestMethod = "GET"
                instanceFollowRedirects = false
                connectTimeout = connectTimeoutMs
                readTimeout = readTimeoutMs
                setRequestProperty("User-Agent", "AbyssalGardenQuestVR/$currentVersion")
                if (accept != null) setRequestProperty("Accept", accept)
            }
            val code = conn.responseCode
            if (code == HttpURLConnection.HTTP_MOVED_PERM ||
                code == HttpURLConnection.HTTP_MOVED_TEMP ||
                code == HttpURLConnection.HTTP_SEE_OTHER ||
                code == 307 || code == 308
            ) {
                val loc = conn.getHeaderField("Location")
                conn.disconnect()
                if (loc.isNullOrBlank()) throw IllegalStateException("Redirect (HTTP $code) missing Location header")
                current = URL(current, loc)
            } else {
                return conn
            }
        }
        throw IllegalStateException("Too many HTTP redirects while downloading update")
    }

    fun downloadAndInstall() {
        val rel = state.latestRelease ?: return
        val apkUrl = rel.apkUrl ?: run {
            update(state.copy(status = UpdateState.Status.ERROR, message = "No APK download URL in release"))
            return
        }
        val apkName = rel.apkName ?: "abyssal-garden-${rel.version}.apk"
        update(state.copy(status = UpdateState.Status.DOWNLOADING, downloadProgress = 0f, message = "Downloading v${rel.version}…"))

        thread(name = "abyssal-update-dl") {
            try {
                val updatesDir = File(context.cacheDir, "updates").apply { mkdirs() }
                val outFile = File(updatesDir, "abyssal-garden-update.apk")

                // Optional SHA256SUMS.txt fetch
                val expectedSha = rel.sha256Url?.let { shaUrl ->
                    runCatching {
                        val sc = openFollowingRedirects(shaUrl, connectTimeoutMs = 8_000, readTimeoutMs = 8_000)
                        try {
                            if (sc.responseCode in 200..299) {
                                val txt = sc.inputStream.bufferedReader().use { it.readText() }
                                UpdateParser.findExpectedSha256(txt, apkName)
                            } else null
                        } finally {
                            sc.disconnect()
                        }
                    }.getOrNull()
                }

                val conn = openFollowingRedirects(apkUrl, connectTimeoutMs = 15_000, readTimeoutMs = 30_000)
                val code = conn.responseCode
                if (code !in 200..299) {
                    conn.disconnect()
                    update(state.copy(status = UpdateState.Status.ERROR, message = "Download failed (HTTP $code)"))
                    return@thread
                }
                val total = conn.contentLengthLong.takeIf { it > 0 } ?: rel.apkSizeBytes
                val digest = MessageDigest.getInstance("SHA-256")
                var readTotal = 0L
                val buf = ByteArray(32 * 1024)
                var lastEmit = 0L

                conn.inputStream.use { input ->
                    FileOutputStream(outFile).use { output ->
                        while (true) {
                            val n = input.read(buf)
                            if (n < 0) break
                            output.write(buf, 0, n)
                            digest.update(buf, 0, n)
                            readTotal += n
                            val now = System.currentTimeMillis()
                            if (now - lastEmit > 150) {
                                lastEmit = now
                                val p = if (total > 0) (readTotal.toFloat() / total.toFloat()).coerceIn(0f, 1f) else 0f
                                update(state.copy(
                                    status = UpdateState.Status.DOWNLOADING,
                                    downloadProgress = p,
                                    message = "Downloading v${rel.version}: ${(p * 100).toInt()}% (${formatMb(readTotal)})",
                                ))
                            }
                        }
                    }
                }
                conn.disconnect()

                // Verify APK magic header (ZIP 'PK') and SHA-256 when provided
                val magic = outFile.inputStream().use { ByteArray(2).also { b -> it.read(b) } }
                if (outFile.length() < 65_536 || magic[0] != 'P'.code.toByte() || magic[1] != 'K'.code.toByte()) {
                    outFile.delete()
                    update(state.copy(status = UpdateState.Status.ERROR, message = "Downloaded file is not a valid APK"))
                    return@thread
                }
                if (expectedSha != null) {
                    val actualSha = digest.digest().joinToString("") { "%02x".format(it) }
                    if (!actualSha.equals(expectedSha, ignoreCase = true)) {
                        outFile.delete()
                        update(state.copy(status = UpdateState.Status.ERROR, message = "SHA-256 checksum mismatch!"))
                        return@thread
                    }
                }

                update(state.copy(
                    status = UpdateState.Status.READY_TO_INSTALL,
                    downloadProgress = 1f,
                    downloadedApk = outFile,
                    message = "Ready to install v${rel.version}",
                ))
                launchInstaller(outFile)
            } catch (e: Exception) {
                update(state.copy(
                    status = UpdateState.Status.ERROR,
                    message = "Download failed: ${e.message ?: "error"}",
                ))
            }
        }
    }

    fun launchInstaller(apkFile: File? = state.downloadedApk) {
        if (apkFile == null || !apkFile.exists()) return
        mainHandler.post {
            runCatching {
                if (!context.packageManager.canRequestPackageInstalls()) {
                    val permIntent = Intent(
                        Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                        Uri.parse("package:${context.packageName}")
                    ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                    context.startActivity(permIntent)
                    update(state.copy(message = "Allow 'Install unknown apps', then click Install"))
                    return@post
                }
                val uri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", apkFile)
                val intent = Intent(Intent.ACTION_VIEW).apply {
                    setDataAndType(uri, "application/vnd.android.package-archive")
                    addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_ACTIVITY_NEW_TASK)
                }
                context.startActivity(intent)
            }.onFailure { e ->
                update(state.copy(
                    status = UpdateState.Status.ERROR,
                    message = "Install launch failed: ${e.message ?: "error"}",
                ))
            }
        }
    }

    private fun formatMb(bytes: Long): String =
        if (bytes <= 0L) "size unknown" else "%.1f MB".format(bytes / (1024f * 1024f))
}

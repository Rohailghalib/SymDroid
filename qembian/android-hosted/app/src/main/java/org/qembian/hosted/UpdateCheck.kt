package org.qembian.hosted

import org.json.JSONObject
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL

data class SemVer(val major: Int, val minor: Int, val patch: Int, val raw: String) : Comparable<SemVer> {
    override fun compareTo(other: SemVer): Int {
        if (major != other.major) return major.compareTo(other.major)
        if (minor != other.minor) return minor.compareTo(other.minor)
        return patch.compareTo(other.patch)
    }
}

object Versions {
    private val PATTERN = Regex("""^[vV]?(\d+)\.(\d+)\.(\d+)(?:[-+].*)?$""")

    fun parse(text: String?): SemVer? {
        val value = text?.trim().orEmpty()
        val m = PATTERN.matchEntire(value) ?: return null
        return SemVer(m.groupValues[1].toInt(), m.groupValues[2].toInt(), m.groupValues[3].toInt(), value)
    }

    fun isNewer(latest: String?, current: String?): Boolean {
        val a = parse(latest) ?: return false
        val b = parse(current) ?: return false
        return a > b
    }
}

data class ReleaseInfo(
    val version: String,
    val notes: String,
    val pageUrl: String,
    val downloadUrl: String,
)

sealed class UpdateResult {
    data class Available(val release: ReleaseInfo) : UpdateResult()
    data class Current(val version: String) : UpdateResult()
    data class Unavailable(val message: String) : UpdateResult()
}

object UpdateCheck {
    fun parseRelease(json: String): ReleaseInfo? {
        return try {
            val o = JSONObject(json)
            val tag = o.optString("tag_name").ifBlank { o.optString("name") }
            if (Versions.parse(tag) == null) return null
            val notes = o.optString("body").ifBlank { "No release notes were published." }
            val page = o.optString("html_url").ifBlank { AppIdentity.GITHUB }
            var download = page
            val assets = o.optJSONArray("assets")
            if (assets != null) {
                for (i in 0 until assets.length()) {
                    val a = assets.getJSONObject(i)
                    val name = a.optString("name")
                    val url = a.optString("browser_download_url")
                    if (url.isNotBlank() && name.lowercase().endsWith(".apk")) {
                        download = url
                        break
                    }
                }
            }
            ReleaseInfo(tag, notes, page, download)
        } catch (e: Exception) {
            null
        }
    }

    fun evaluate(current: String, httpCode: Int, body: String): UpdateResult {
        if (httpCode == 404) return UpdateResult.Unavailable("No published release was found.")
        if (httpCode !in 200..299) return UpdateResult.Unavailable("The update server returned HTTP $httpCode.")
        val release = parseRelease(body) ?: return UpdateResult.Unavailable("The latest release could not be read.")
        return if (Versions.isNewer(release.version, current)) UpdateResult.Available(release)
        else UpdateResult.Current(release.version)
    }

    fun fetch(current: String = AppIdentity.VERSION): UpdateResult {
        var conn: HttpURLConnection? = null
        return try {
            conn = (URL(AppIdentity.RELEASES_LATEST).openConnection() as HttpURLConnection).apply {
                connectTimeout = 8000
                readTimeout = 8000
                instanceFollowRedirects = true
                setRequestProperty("Accept", "application/vnd.github+json")
                setRequestProperty("User-Agent", "SymDroid/${AppIdentity.VERSION}")
            }
            val code = conn.responseCode
            val stream = if (code in 200..299) conn.inputStream else conn.errorStream
            val body = stream?.bufferedReader()?.use { it.readText() }.orEmpty()
            evaluate(current, code, body)
        } catch (e: IOException) {
            UpdateResult.Unavailable("Could not reach the update server.")
        } catch (e: Exception) {
            UpdateResult.Unavailable("The update check failed.")
        } finally {
            conn?.disconnect()
        }
    }
}

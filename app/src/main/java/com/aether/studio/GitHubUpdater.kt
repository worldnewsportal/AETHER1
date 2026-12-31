package com.aether.studio

import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL

data class UpdateInfo(
    val hasUpdate: Boolean,
    val latestTag: String,
    val notes: String,
    val downloadUrl: String,
    val error: String = ""
)

object GitHubUpdater {
    const val REPO = "worldnewsportal/AETHER1"
    const val CURRENT_VERSION = "2.2.0"

    private fun normalize(v: String): String =
        v.trim().removePrefix("v").removePrefix("V")

    private fun isNewer(latest: String, current: String): Boolean {
        val a = normalize(latest).split(".").map { it.toIntOrNull() ?: 0 }
        val b = normalize(current).split(".").map { it.toIntOrNull() ?: 0 }
        val n = maxOf(a.size, b.size)
        for (i in 0 until n) {
            val av = a.getOrElse(i) { 0 }
            val bv = b.getOrElse(i) { 0 }
            if (av != bv) return av > bv
        }
        return false
    }

    fun checkLatestRelease(): UpdateInfo {
        return try {
            val url = URL("https://api.github.com/repos/$REPO/releases/latest")
            val conn = (url.openConnection() as HttpURLConnection).apply {
                requestMethod = "GET"
                connectTimeout = 7000
                readTimeout = 7000
                setRequestProperty("Accept", "application/vnd.github+json")
                setRequestProperty("User-Agent", "AETHER-Studio/$CURRENT_VERSION")
            }
            val code = conn.responseCode
            if (code !in 200..299) {
                return UpdateInfo(false, "", "", "", "لم يُنشر إصدار (Release) بعد أو تعذر الاتصال (HTTP $code)")
            }
            val body = conn.inputStream.bufferedReader().use { it.readText() }
            conn.disconnect()
            val obj = JSONObject(body)
            val tag = obj.optString("tag_name", "")
            val notes = obj.optString("body", "").take(500)
            var apkUrl = obj.optString("html_url", "https://github.com/$REPO/releases/latest")
            val assets = obj.optJSONArray("assets")
            if (assets != null) {
                for (i in 0 until assets.length()) {
                    val a = assets.getJSONObject(i)
                    val name = a.optString("name", "")
                    if (name.endsWith(".apk", ignoreCase = true)) {
                        apkUrl = a.optString("browser_download_url", apkUrl)
                        break
                    }
                }
            }
            UpdateInfo(
                hasUpdate = tag.isNotBlank() && isNewer(tag, CURRENT_VERSION),
                latestTag = tag,
                notes = notes,
                downloadUrl = apkUrl
            )
        } catch (e: Exception) {
            UpdateInfo(false, "", "", "", e.message ?: "خطأ في الاتصال بـ GitHub")
        }
    }
}

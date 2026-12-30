package org.qembian.hosted

import android.app.Activity
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color

enum class Appearance { LIGHT, DARK, SYSTEM }

object ThemePrefs {
    private const val PREFS = "appearance"
    private const val KEY = "theme"

    fun get(ctx: Context): Appearance = when (ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(KEY, "system")) {
        "light" -> Appearance.LIGHT
        "dark" -> Appearance.DARK
        else -> Appearance.SYSTEM
    }

    fun set(ctx: Context, appearance: Appearance) {
        val value = when (appearance) {
            Appearance.LIGHT -> "light"
            Appearance.DARK -> "dark"
            Appearance.SYSTEM -> "system"
        }
        ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putString(KEY, value).apply()
    }

    fun isDark(ctx: Context): Boolean = when (get(ctx)) {
        Appearance.LIGHT -> false
        Appearance.DARK -> true
        Appearance.SYSTEM -> {
            val night = ctx.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK
            night == Configuration.UI_MODE_NIGHT_YES
        }
    }

    fun apply(activity: Activity) {
        activity.setTheme(if (isDark(activity)) R.style.Theme_SymDroid_Dark else R.style.Theme_SymDroid_Light)
    }

    fun background(ctx: Context) = if (isDark(ctx)) Color.parseColor("#070B16") else Color.parseColor("#F4F7FB")
    fun surface(ctx: Context) = if (isDark(ctx)) Color.parseColor("#10182A") else Color.WHITE
    fun text(ctx: Context) = if (isDark(ctx)) Color.parseColor("#E8F4FF") else Color.parseColor("#0B1220")
    fun muted(ctx: Context) = if (isDark(ctx)) Color.parseColor("#9BB0C7") else Color.parseColor("#4B5C70")
    fun accent(ctx: Context) = Color.parseColor("#00C2E0")
    fun ok(ctx: Context) = Color.parseColor("#2E9E4F")
    fun warn(ctx: Context) = Color.parseColor("#D08A00")
    fun error(ctx: Context) = Color.parseColor("#D03030")
}

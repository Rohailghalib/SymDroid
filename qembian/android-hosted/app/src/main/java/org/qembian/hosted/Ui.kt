package org.qembian.hosted

import android.app.Activity
import android.content.Intent
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView

object Ui {
    fun dp(activity: Activity, v: Int) = (v * activity.resources.displayMetrics.density).toInt()

    fun page(activity: Activity): LinearLayout = LinearLayout(activity).apply {
        orientation = LinearLayout.VERTICAL
        setBackgroundColor(ThemePrefs.background(activity))
        setPadding(dp(activity, 20), dp(activity, 20), dp(activity, 20), dp(activity, 20))
    }

    fun title(activity: Activity, text: String, size: Float = 22f) = TextView(activity).apply {
        this.text = text
        textSize = size
        setTypeface(typeface, Typeface.BOLD)
        setTextColor(ThemePrefs.text(activity))
    }

    fun body(activity: Activity, text: String, size: Float = 15f) = TextView(activity).apply {
        this.text = text
        textSize = size
        setTextColor(ThemePrefs.text(activity))
        setPadding(0, dp(activity, 6), 0, dp(activity, 6))
    }

    fun muted(activity: Activity, text: String, size: Float = 13f) = TextView(activity).apply {
        this.text = text
        textSize = size
        setTextColor(ThemePrefs.muted(activity))
        setPadding(0, dp(activity, 4), 0, dp(activity, 4))
    }

    fun button(activity: Activity, label: String, filled: Boolean = true, onClick: () -> Unit) = Button(activity).apply {
        text = label
        isAllCaps = false
        textSize = 16f
        setTextColor(if (filled) ColorWhite else ThemePrefs.accent(activity))
        background = GradientDrawable().apply {
            cornerRadius = dp(activity, 12).toFloat()
            if (filled) setColor(ThemePrefs.accent(activity))
            else {
                setColor(ThemePrefs.surface(activity))
                setStroke(dp(activity, 1), ThemePrefs.accent(activity))
            }
        }
        setOnClickListener { onClick() }
        val lp = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT)
        lp.topMargin = dp(activity, 10)
        layoutParams = lp
        minHeight = dp(activity, 48)
    }

    fun rowButton(activity: Activity, label: String, onClick: () -> Unit) = TextView(activity).apply {
        text = label
        textSize = 16f
        setTextColor(ThemePrefs.text(activity))
        gravity = Gravity.CENTER_VERTICAL
        setPadding(dp(activity, 16), dp(activity, 16), dp(activity, 16), dp(activity, 16))
        background = GradientDrawable().apply {
            cornerRadius = dp(activity, 12).toFloat()
            setColor(ThemePrefs.surface(activity))
        }
        setOnClickListener { onClick() }
        val lp = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT)
        lp.topMargin = dp(activity, 10)
        layoutParams = lp
    }

    fun openUrl(activity: Activity, url: String) {
        activity.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
    }

    fun applyInsets(activity: Activity, view: View) {
        view.setOnApplyWindowInsetsListener { v, ins ->
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                val b = ins.getInsets(android.view.WindowInsets.Type.systemBars() or android.view.WindowInsets.Type.displayCutout())
                v.setPadding(b.left, b.top, b.right, b.bottom)
            } else {
                @Suppress("DEPRECATION")
                v.setPadding(ins.systemWindowInsetLeft, ins.systemWindowInsetTop, ins.systemWindowInsetRight, ins.systemWindowInsetBottom)
            }
            ins
        }
    }

    private const val ColorWhite = 0xFF041018.toInt()
}

package org.qembian.hosted

import android.app.Activity
import android.graphics.Typeface
import android.os.Bundle
import android.widget.ScrollView
import android.widget.TextView

class LicensesActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        ThemePrefs.apply(this)
        super.onCreate(savedInstanceState)
        val text = try {
            assets.open("licenses.txt").bufferedReader().use { it.readText() }
        } catch (e: Exception) {
            "License text is unavailable."
        }
        val view = TextView(this).apply {
            this.text = text
            textSize = 13f
            typeface = Typeface.SANS_SERIF
            setTextColor(ThemePrefs.text(this@LicensesActivity))
            setPadding(Ui.dp(this@LicensesActivity, 20), Ui.dp(this@LicensesActivity, 20),
                Ui.dp(this@LicensesActivity, 20), Ui.dp(this@LicensesActivity, 20))
            setBackgroundColor(ThemePrefs.background(this@LicensesActivity))
        }
        val scroll = ScrollView(this).apply { addView(view) }
        Ui.applyInsets(this, scroll)
        setContentView(scroll)
    }
}

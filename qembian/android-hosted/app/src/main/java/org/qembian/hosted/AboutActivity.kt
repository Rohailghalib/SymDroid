package org.qembian.hosted

import android.app.Activity
import android.graphics.Paint
import android.os.Bundle
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView

class AboutActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        ThemePrefs.apply(this)
        super.onCreate(savedInstanceState)
        val col = Ui.page(this)
        col.addView(ImageView(this).apply {
            setImageResource(R.drawable.symdroid_logo)
            adjustViewBounds = true
            layoutParams = LinearLayout.LayoutParams(Ui.dp(this@AboutActivity, 96), Ui.dp(this@AboutActivity, 96))
        })
        col.addView(Ui.title(this, "SymDroid"))
        col.addView(Ui.body(this, "Bringing Symbian back to life."))
        col.addView(Ui.body(this, "Version 0.1.0"))
        col.addView(Ui.body(this, "Created by Muhammad Rohail Akhtar"))
        col.addView(Ui.body(this, "GitHub: https://github.com/Rohailghalib/SymDroid").apply {
            setTextColor(ThemePrefs.accent(this@AboutActivity))
            paintFlags = paintFlags or Paint.UNDERLINE_TEXT_FLAG
            setOnClickListener { Ui.openUrl(this@AboutActivity, AppIdentity.GITHUB) }
        })
        col.addView(Ui.muted(this, "SymDroid is built on Qembian and the work of its contributors. Qembian provides the hosted Symbian runtime used by this app."))
        val scroll = ScrollView(this).apply { addView(col) }
        Ui.applyInsets(this, scroll)
        setContentView(scroll)
    }
}

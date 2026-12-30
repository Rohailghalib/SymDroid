package org.qembian.hosted

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.os.Bundle
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.RadioGroup
import android.widget.ScrollView
import android.widget.TextView

class SettingsActivity : Activity() {
    private lateinit var updateStatus: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        ThemePrefs.apply(this)
        super.onCreate(savedInstanceState)
        val col = Ui.page(this)
        col.addView(Ui.title(this, "Settings"))
        col.addView(Ui.muted(this, AppIdentity.NAME))

        col.addView(Ui.title(this, "Appearance", 16f).apply { setPadding(0, Ui.dp(this@SettingsActivity, 18), 0, 0) })
        val group = RadioGroup(this).apply { orientation = RadioGroup.VERTICAL }
        fun radio(label: String, value: Appearance) = RadioButton(this).apply {
            text = label
            textSize = 16f
            setTextColor(ThemePrefs.text(this@SettingsActivity))
            id = value.ordinal + 1
            isChecked = ThemePrefs.get(this@SettingsActivity) == value
        }
        group.addView(radio("Light", Appearance.LIGHT))
        group.addView(radio("Dark", Appearance.DARK))
        group.addView(radio("System Default", Appearance.SYSTEM))
        group.setOnCheckedChangeListener { _, checked ->
            val next = when (checked) {
                Appearance.LIGHT.ordinal + 1 -> Appearance.LIGHT
                Appearance.DARK.ordinal + 1 -> Appearance.DARK
                else -> Appearance.SYSTEM
            }
            if (ThemePrefs.get(this) != next) {
                ThemePrefs.set(this, next)
                recreate()
            }
        }
        col.addView(group)

        updateStatus = Ui.muted(this, "")
        col.addView(Ui.button(this, "Check for Updates") { checkUpdates() })
        col.addView(updateStatus)
        col.addView(Ui.rowButton(this, "Advanced Settings") {
            startActivity(Intent(this, AdvancedSettingsActivity::class.java))
        })
        col.addView(Ui.rowButton(this, "Runtime Diagnostics and Logs") {
            startActivity(Intent(this, DiagnosticsActivity::class.java))
        })
        col.addView(Ui.rowButton(this, "About SymDroid") {
            startActivity(Intent(this, AboutActivity::class.java))
        })
        col.addView(Ui.rowButton(this, "Open Source Licenses") {
            startActivity(Intent(this, LicensesActivity::class.java))
        })

        val scroll = ScrollView(this).apply { addView(col) }
        Ui.applyInsets(this, scroll)
        setContentView(scroll)
    }

    private fun checkUpdates() {
        updateStatus.text = "Checking for updates…"
        Thread({
            val result = UpdateCheck.fetch()
            runOnUiThread { showUpdate(result) }
        }, "update-check").start()
    }

    private fun showUpdate(result: UpdateResult) {
        when (result) {
            is UpdateResult.Available -> {
                updateStatus.text = "Version ${result.release.version} is available."
                AlertDialog.Builder(this)
                    .setTitle("Update available")
                    .setMessage("SymDroid ${result.release.version}\n\n${result.release.notes}")
                    .setPositiveButton("Download Update") { _, _ -> Ui.openUrl(this, result.release.downloadUrl) }
                    .setNegativeButton("Later", null)
                    .show()
            }
            is UpdateResult.Current -> updateStatus.text = "SymDroid ${AppIdentity.VERSION} is up to date."
            is UpdateResult.Unavailable -> updateStatus.text = result.message
        }
    }
}

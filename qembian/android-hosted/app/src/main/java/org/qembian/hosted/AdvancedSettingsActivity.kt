package org.qembian.hosted

import android.app.Activity
import android.content.Context
import android.os.Bundle
import android.widget.ArrayAdapter
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.TextView

class AdvancedSettingsActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        ThemePrefs.apply(this)
        super.onCreate(savedInstanceState)
        val device = Devices.selected(this)
        val fw = MainActivity.firmware(this)
        val col = Ui.page(this)
        col.addView(Ui.title(this, "Advanced Settings"))
        col.addView(Ui.muted(this, "These options affect how ${device.title} runs."))

        val facts = DeviceFacts.engineFacts(this, fw.rom)
        val nativeHere = Engines.choose(facts).engine == Engine.NATIVE32
        val translate = CheckBox(this).apply {
            text = MainActivity.TRANSLATE_TEXT
            textSize = 14f
            setTextColor(ThemePrefs.text(this@AdvancedSettingsActivity))
            isEnabled = nativeHere && facts.has64
            isChecked = enginePrefs().getBoolean(translateKey(device), false) || (!nativeHere && facts.has64)
            setOnCheckedChangeListener { _, on ->
                enginePrefs().edit().putBoolean(translateKey(device), on).apply()
            }
        }
        col.addView(translate)

        col.addView(Ui.body(this, "Anti-aliasing (OpenVG MSAA)"))
        val aa = Spinner(this)
        aa.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item,
            GlArgs.MSAA_CHOICES.map { if (it == 0) "off" else "${it}x" })
        aa.setSelection(maxOf(0, GlArgs.MSAA_CHOICES.indexOf(GlArgs.msaa(this))))
        aa.onItemSelectedListener = object : android.widget.AdapterView.OnItemSelectedListener {
            override fun onItemSelected(p: android.widget.AdapterView<*>?, v: android.view.View?, pos: Int, id: Long) {
                GlArgs.setMsaa(this@AdvancedSettingsActivity, GlArgs.MSAA_CHOICES[pos])
            }
            override fun onNothingSelected(p: android.widget.AdapterView<*>?) {}
        }
        col.addView(aa)
        col.addView(Ui.muted(this, "Anti-aliasing changes when the app restarts."))

        col.addView(Ui.title(this, "This phone", 16f).apply { setPadding(0, Ui.dp(this@AdvancedSettingsActivity, 18), 0, 0) })
        val checks = Checks.evaluate(DeviceFacts.gather(this, fw))
        for (c in checks) {
            col.addView(TextView(this).apply {
                text = "${c.title}: ${c.detail}"
                textSize = 13f
                setTextColor(
                    when (c.level) {
                        Level.OK -> ThemePrefs.ok(this@AdvancedSettingsActivity)
                        Level.INFO -> ThemePrefs.muted(this@AdvancedSettingsActivity)
                        Level.WARN -> ThemePrefs.warn(this@AdvancedSettingsActivity)
                        Level.ERROR -> ThemePrefs.error(this@AdvancedSettingsActivity)
                    }
                )
                setPadding(0, Ui.dp(this@AdvancedSettingsActivity, 6), 0, Ui.dp(this@AdvancedSettingsActivity, 6))
            })
        }

        val scroll = ScrollView(this).apply { addView(col) }
        Ui.applyInsets(this, scroll)
        setContentView(scroll)
    }

    private fun enginePrefs() = getSharedPreferences("engine", Context.MODE_PRIVATE)
    private fun translateKey(device: SymbianDevice) =
        if (device.id == Devices.N808.id) "translate" else "translate-${device.id}"
}

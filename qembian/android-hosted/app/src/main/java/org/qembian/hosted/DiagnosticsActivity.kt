package org.qembian.hosted

import android.app.Activity
import android.graphics.Typeface
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.widget.ScrollView
import android.widget.TextView

class DiagnosticsActivity : Activity() {
    private lateinit var body: TextView
    private val ui = Handler(Looper.getMainLooper())
    private val tick = object : Runnable {
        override fun run() {
            body.text = diagnosticsText()
            ui.postDelayed(this, 700)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        ThemePrefs.apply(this)
        super.onCreate(savedInstanceState)
        val col = Ui.page(this)
        col.addView(Ui.title(this, "Runtime Diagnostics and Logs"))
        col.addView(Ui.muted(this, "Technical details for the current phone session."))
        body = TextView(this).apply {
            textSize = 12f
            typeface = Typeface.MONOSPACE
            setTextColor(ThemePrefs.text(this@DiagnosticsActivity))
            setPadding(0, Ui.dp(this@DiagnosticsActivity, 12), 0, 0)
        }
        col.addView(body)
        val scroll = ScrollView(this).apply { addView(col) }
        Ui.applyInsets(this, scroll)
        setContentView(scroll)
    }

    override fun onResume() {
        super.onResume()
        ui.post(tick)
    }

    override fun onPause() {
        super.onPause()
        ui.removeCallbacks(tick)
    }

    private fun diagnosticsText(): String {
        val fw = MainActivity.firmware(this)
        val facts = DeviceFacts.gather(this, fw)
        val checks = Checks.evaluate(facts)
        val s = Phone.summary()
        val sb = StringBuilder()
        sb.append(DeviceFacts.describe()).append("\n\n")
        sb.append("Device: ").append(Devices.selected(this).title).append('\n')
        sb.append("Firmware: ").append(fw.facts().state).append('\n')
        sb.append("Phone state: ").append(Phone.state.name.lowercase())
        if (Phone.state == Phone.State.RUNNING) sb.append(" pid ").append(Phone.pid)
        sb.append('\n')
        if (Phone.state == Phone.State.ENDED) sb.append("Ended: ").append(Phone.endText).append('\n')
        Phone.reportFile?.let { sb.append("Report: ").append(it.path).append('\n') }
        s.milestones["wserv"]?.let { sb.append("WSERV after ").append(it).append(" ms\n") }
        sb.append("\nChecks\n")
        for (c in checks) sb.append(c.level.name).append("  ").append(c.title).append(": ").append(c.detail).append('\n')
        sb.append("\nProbe lines\n")
        sb.append(Phone.lines.filter { !it.contains(" lowmap ") }.takeLast(40).joinToString("\n").ifEmpty { "(none)" })
        sb.append("\n\nSerial log (tail)\n")
        sb.append(Phone.logTail().ifEmpty { "(none)" })
        return sb.toString()
    }
}

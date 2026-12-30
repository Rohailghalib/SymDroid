// MainActivity.kt: the SymDroid home screen and the separate phone runtime view.
package org.qembian.hosted

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.TextView

class MainActivity : Activity() {
    private lateinit var fw: Firmware
    private lateinit var status: TextView
    private lateinit var deviceInfo: TextView
    private lateinit var firmwareStatus: TextView
    private lateinit var startCheckStatus: TextView
    private lateinit var importBtn: Button
    private lateinit var preflightBtn: Button
    private lateinit var bootBtn: Button
    private lateinit var settingsBtn: Button
    private lateinit var showScreenBtn: Button
    private lateinit var details: ScrollView
    private lateinit var screen: FrameLayout
    private lateinit var screenStatus: TextView
    private lateinit var keyStrip: KeyStrip
    private lateinit var keypad: Keypad
    private lateinit var deviceSpinner: Spinner
    private lateinit var device: SymbianDevice
    private var keys: List<HwKey> = emptyList()
    private var showScreen = true
    private var screenPid = 0
    private val ui = Handler(Looper.getMainLooper())
    private var checks: List<Check> = emptyList()
    private var engineForce: String? = null
    private var engine = EngineChoice(Engine.XLAT64, "", emptyList(), 0)
    private var importing: String? = null
    private var preflightPassed = false
    private var autoPreflight = true
    private var appliedDark = false
    private var askedStartupUpdate = false
    private var spinnerReady = false

    companion object {
        const val PICK_FIRMWARE_ZIP = 41
        fun firmware(ctx: Context): Firmware {
            val id = Devices.selectedId(ctx)
            return Firmware(ctx.filesDir, ctx.getExternalFilesDir(null), id,
                bundle = AssetSource(ctx.assets, id))
        }

        const val TRANSLATE_TEXT = "Translate to arm64 instead (can use the fastest cores; stores translated code, uses more power)"
        val STEP_NAMES = mapOf(
            "start" to "Program started", "host" to "Page size and CPU", "maps" to "Address space read",
            "reserve" to "Low 4 GB reserved", "memfd" to "Shared memory (two views)", "thread" to "Thread started",
            "affinity" to "CPU affinity", "futex" to "Thread wake-up (futex)", "fault-signal" to "Fault signal handled",
            "thread-signal" to "Signal to a thread", "jit-run" to "Generated code runs", "unit-store" to "Code store",
            "jit-chain" to "Code loaded, linked, run on another thread", "image" to "Kernel image loaded",
            "preflight" to "Start check complete", "boot" to "Kernel running", "wserv" to "Window server (WSERV) started",
            "probe" to "Start check", "view" to "Guest view reserved (8 GB)", "jit-map" to "Memory for generated code",
            "layout" to "Memory layout regions free (32-bit)",
        )
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        ThemePrefs.apply(this)
        super.onCreate(savedInstanceState)
        appliedDark = ThemePrefs.isDark(this)
        device = Devices.selected(this)
        fw = firmware(this)
        keys = fw.keys()

        val col = Ui.page(this)
        col.gravity = Gravity.CENTER_HORIZONTAL
        col.addView(ImageView(this).apply {
            setImageResource(R.drawable.symdroid_logo)
            adjustViewBounds = true
            layoutParams = LinearLayout.LayoutParams(dp(112), dp(112)).apply { gravity = Gravity.CENTER_HORIZONTAL }
        })
        col.addView(Ui.title(this, AppIdentity.NAME, 28f).apply { gravity = Gravity.CENTER_HORIZONTAL })
        col.addView(Ui.muted(this, AppIdentity.TAGLINE).apply { gravity = Gravity.CENTER_HORIZONTAL })

        col.addView(Ui.body(this, "Device").apply { setPadding(0, dp(18), 0, dp(6)) })
        deviceSpinner = Spinner(this)
        deviceSpinner.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, Devices.all.map { it.title })
        deviceSpinner.setSelection(Devices.all.indexOfFirst { it.id == device.id }.coerceAtLeast(0))
        deviceSpinner.onItemSelectedListener = object : android.widget.AdapterView.OnItemSelectedListener {
            override fun onItemSelected(p: android.widget.AdapterView<*>?, v: View?, pos: Int, id: Long) {
                if (!spinnerReady) return
                val next = Devices.all.getOrNull(pos) ?: return
                if (next.id != device.id) switchDevice(next.id)
            }
            override fun onNothingSelected(p: android.widget.AdapterView<*>?) {}
        }
        col.addView(deviceSpinner)
        spinnerReady = true

        deviceInfo = Ui.body(this, "")
        firmwareStatus = Ui.body(this, "")
        startCheckStatus = Ui.muted(this, "")
        status = Ui.muted(this, "")
        col.addView(deviceInfo)
        col.addView(firmwareStatus)
        col.addView(startCheckStatus)
        col.addView(status)

        importBtn = Ui.button(this, "Import Firmware") { pickFirmwareZip() }
        preflightBtn = Ui.button(this, "Start Check", filled = false) { startPreflight() }
        bootBtn = Ui.button(this, "Boot Device") { boot() }
        settingsBtn = Ui.button(this, "Settings", filled = false) {
            startActivity(Intent(this, SettingsActivity::class.java))
        }
        showScreenBtn = Ui.button(this, "Show phone screen", filled = false) { showScreen = true; refresh() }
        col.addView(importBtn)
        col.addView(preflightBtn)
        col.addView(bootBtn)
        col.addView(settingsBtn)
        col.addView(showScreenBtn)

        details = ScrollView(this).apply {
            addView(col)
            setBackgroundColor(ThemePrefs.background(this@MainActivity))
            setOnApplyWindowInsetsListener { v, ins ->
                if (Build.VERSION.SDK_INT >= 30) {
                    val b = ins.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
                    v.setPadding(b.left, b.top, b.right, b.bottom)
                } else {
                    @Suppress("DEPRECATION")
                    v.setPadding(ins.systemWindowInsetLeft, ins.systemWindowInsetTop, ins.systemWindowInsetRight,
                        ins.systemWindowInsetBottom)
                }
                ins
            }
        }
        screen = phoneScreen()
        setContentView(FrameLayout(this).apply {
            setBackgroundColor(Color.BLACK)
            addView(details)
            addView(screen)
        })
        if (intent?.getStringExtra("action") in setOf("preflight", "boot")) autoPreflight = false
        recheck()
        if (fw.bundleNeedsImport()) importFirmware()
        handle(intent)
        checkUpdatesOnStartup()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handle(intent)
    }

    private fun handle(i: Intent?) {
        i?.getStringExtra("engine")?.let { engineForce = it; recheck() }
        i?.getStringExtra("device")?.let { id ->
            if (Devices.byId(id) != null && id != device.id) {
                switchDevice(id)
                return
            }
        }
        when (i?.getStringExtra("action")) {
            "import" -> importFirmware()
            "preflight" -> { recheck(); startPreflight() }
            "boot" -> {
                autoPreflight = false
                recheck()
                if (Phone.state == Phone.State.RUNNING) { android.util.Log.i(Phone.TAG, "boot action: already running"); return }
                val app = applicationContext
                val e = engine
                askRuntimePermissions()
                Phone.afterCheck = { startForegroundServiceFrom(app, e) }
                startPreflight()
            }
            "stop" -> Phone.stop()
        }
    }

    override fun onResume() {
        super.onResume()
        if (ThemePrefs.isDark(this) != appliedDark) {
            recreate()
            return
        }
        deviceSpinner.setSelection(Devices.all.indexOfFirst { it.id == Devices.selectedId(this) }.coerceAtLeast(0))
        ui.post(tick)
    }

    override fun onPause() {
        super.onPause()
        ui.removeCallbacks(tick)
    }

    private val tick = object : Runnable {
        override fun run() {
            refresh()
            ui.postDelayed(this, 500)
        }
    }

    private fun recheck() {
        device = Devices.selected(this)
        fw = firmware(this)
        checks = Checks.evaluate(DeviceFacts.gather(this, fw))
        val k = fw.keys()
        if (k != keys) { keys = k; keyStrip.keys = frontKeys(k); keyStrip.invalidate(); keypad.keys = k; keypad.invalidate() }
        val ef = DeviceFacts.engineFacts(this, fw.rom)
        val nativeHere = Engines.choose(ef).engine == Engine.NATIVE32
        val wantXlat = nativeHere && ef.has64 && enginePrefs().getBoolean(translateKey(), false)
        engine = Engines.choose(ef, engineForce ?: if (wantXlat) Engine.XLAT64.id else null)
        if (autoPreflight && Checks.canBoot(checks) && Phone.state != Phone.State.RUNNING) {
            autoPreflight = false
            startPreflight()
        }
        refresh()
    }

    private fun phoneScreen(): FrameLayout {
        val sv = SurfaceView(this)
        val slotOf = HashMap<Int, Int>()
        sv.setOnTouchListener { v, e ->
            fun send(i: Int, down: Boolean): Int {
                if (!device.touch) return 0
                return Gl.touch(v.width, v.height, e.getX(i).toInt(), e.getY(i).toInt(), down, slotOf[e.getPointerId(i)] ?: 0)
            }
            when (e.actionMasked) {
                android.view.MotionEvent.ACTION_DOWN, android.view.MotionEvent.ACTION_POINTER_DOWN -> {
                    val i = e.actionIndex
                    val free = (0 until 8).firstOrNull { it !in slotOf.values }
                    if (free != null) {
                        slotOf[e.getPointerId(i)] = free
                        if (send(i, true) != 1) {
                            send(i, false)
                            slotOf.remove(e.getPointerId(i))
                        }
                    }
                }
                android.view.MotionEvent.ACTION_MOVE ->
                    for (i in 0 until e.pointerCount) if (e.getPointerId(i) in slotOf) send(i, true)
                android.view.MotionEvent.ACTION_UP, android.view.MotionEvent.ACTION_POINTER_UP -> {
                    val i = e.actionIndex
                    if (e.getPointerId(i) in slotOf) { send(i, false); slotOf.remove(e.getPointerId(i)) }
                }
                android.view.MotionEvent.ACTION_CANCEL -> {
                    for (i in 0 until e.pointerCount) if (e.getPointerId(i) in slotOf) send(i, false)
                    slotOf.clear()
                }
            }
            true
        }
        sv.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(h: SurfaceHolder) { Gl.setWindow(h.surface) }
            override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, hh: Int) { Gl.setWindow(h.surface) }
            override fun surfaceDestroyed(h: SurfaceHolder) { Gl.setWindow(null) }
        })
        screenStatus = TextView(this).apply {
            textSize = 10f
            setTextColor(Color.rgb(0x90, 0x90, 0x90))
            setPadding(16, 4, 16, 4)
        }
        keyStrip = KeyStrip(this, frontKeys(keys))
        keypad = Keypad(this, keys)
        val pictureArea = FrameLayout(this).apply {
            addView(sv, FrameLayout.LayoutParams(-1, -1))
            addView(screenStatus, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM))
        }
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            addView(pictureArea, LinearLayout.LayoutParams(-1, 0, 1f))
            addView(keyStrip, LinearLayout.LayoutParams(-1, (resources.displayMetrics.widthPixels * 0.2f).toInt()))
            addView(keypad, LinearLayout.LayoutParams(-1, (resources.displayMetrics.widthPixels * 0.95f).toInt()))
        }
        keyStrip.visibility = if (device.touch) View.VISIBLE else View.GONE
        keypad.visibility = if (device.touch) View.GONE else View.VISIBLE
        return FrameLayout(this).apply {
            setBackgroundColor(Color.BLACK)
            addView(column, FrameLayout.LayoutParams(-1, -1))
            addView(floatingButton(), FrameLayout.LayoutParams(dp(52), dp(52), Gravity.TOP or Gravity.END).apply {
                topMargin = dp(72); rightMargin = dp(12)
            })
            visibility = View.GONE
        }
    }

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    private fun floatingButton(): View {
        val b = TextView(this).apply {
            text = "≡"
            textSize = 22f
            gravity = Gravity.CENTER
            setTextColor(0xCCFFFFFF.toInt())
            background = android.graphics.drawable.GradientDrawable().apply {
                shape = android.graphics.drawable.GradientDrawable.OVAL
                setColor(0x66303030)
            }
            alpha = 0.75f
        }
        var downX = 0f
        var downY = 0f
        var moved = false
        b.setOnTouchListener { v, e ->
            when (e.actionMasked) {
                android.view.MotionEvent.ACTION_DOWN -> { downX = e.rawX - v.x; downY = e.rawY - v.y; moved = false }
                android.view.MotionEvent.ACTION_MOVE -> {
                    val nx = e.rawX - downX
                    val ny = e.rawY - downY
                    if (Math.abs(nx - v.x) + Math.abs(ny - v.y) > 6) moved = true
                    v.x = nx
                    v.y = ny
                }
                android.view.MotionEvent.ACTION_UP -> if (!moved) showMenu(v)
            }
            true
        }
        return b
    }

    private fun showMenu(anchor: View) {
        val m = android.widget.PopupMenu(this, anchor)
        val side = sideKeys(keys).sortedBy { if (it.key == "lock") 0 else 1 }
        side.forEachIndexed { i, k -> m.menu.add(0, i, i, if (k.key == "lock") "${k.label} (lock / unlock)" else k.label) }
        val power = side.indexOfFirst { it.key == "power" }
        if (power >= 0) m.menu.add(0, 900, 900, "Power (hold: switch-off menu)")
        if (keys.isEmpty()) m.menu.add(0, 901, 901, "No keys: push and import the firmware again").isEnabled = false
        m.menu.add(0, 1000, 1000, "Home")
        m.menu.add(0, 1003, 1003, "Diagnostics")
        m.menu.add(0, 1001, 1001, "Restart the phone")
        m.menu.add(0, 1002, 1002, "Stop the phone")
        m.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                900 -> press(side[power].scan, 1500)
                1000 -> { showScreen = false; refresh() }
                1003 -> startActivity(Intent(this, DiagnosticsActivity::class.java))
                1001 -> restart()
                1002 -> Phone.stop()
                else -> if (item.itemId < side.size) press(side[item.itemId].scan, 150)
            }
            true
        }
        m.show()
    }

    private fun press(scan: Int, ms: Long) {
        Gl.key(scan, true)
        ui.postDelayed({ Gl.key(scan, false) }, ms)
    }

    private fun restart() {
        Phone.stop()
        val t0 = System.currentTimeMillis()
        ui.post(object : Runnable {
            override fun run() {
                if (Phone.state == Phone.State.RUNNING && System.currentTimeMillis() - t0 < 8000) { ui.postDelayed(this, 200); return }
                if (Phone.state != Phone.State.RUNNING) boot()
            }
        })
    }

    override fun dispatchKeyEvent(e: android.view.KeyEvent): Boolean {
        if (screen.visibility != View.VISIBLE) return super.dispatchKeyEvent(e)
        if (e.keyCode == android.view.KeyEvent.KEYCODE_BACK) return true
        val name = when (e.keyCode) {
            android.view.KeyEvent.KEYCODE_VOLUME_UP -> "volup"
            android.view.KeyEvent.KEYCODE_VOLUME_DOWN -> "voldown"
            else -> return super.dispatchKeyEvent(e)
        }
        val k = keys.firstOrNull { it.key == name } ?: return super.dispatchKeyEvent(e)
        if (e.repeatCount == 0 && e.action == android.view.KeyEvent.ACTION_DOWN) Gl.key(k.scan, true)
        if (e.action == android.view.KeyEvent.ACTION_UP) Gl.key(k.scan, false)
        return true
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if (screen.visibility == View.VISIBLE) return
        @Suppress("DEPRECATION") super.onBackPressed()
    }

    private fun screenLine(): String {
        val parts = mutableListOf("${device.title}, ${Phone.state.name.lowercase()}")
        if (Phone.restarts > 0) parts += "restart ${Phone.restarts}"
        if (Phone.state == Phone.State.ENDED) parts += Phone.endText
        Phone.glProblem?.let { parts += "no screen" }
        return parts.joinToString(" · ")
    }

    private fun enginePrefs() = getSharedPreferences("engine", Context.MODE_PRIVATE)

    private fun translateKey() = if (device.id == Devices.N808.id) "translate" else "translate-${device.id}"

    private fun switchDevice(id: String) {
        if (Devices.byId(id) == null || id == device.id) return
        Devices.select(this, id)
        if (Phone.state == Phone.State.RUNNING) Phone.stop()
        val t0 = System.currentTimeMillis()
        ui.post(object : Runnable {
            override fun run() {
                if (Phone.state == Phone.State.RUNNING && System.currentTimeMillis() - t0 < 8000) {
                    ui.postDelayed(this, 200)
                    return
                }
                restartApp()
            }
        })
    }

    private fun pickFirmwareZip() {
        if (importing != null && !importing!!.startsWith("import failed")) return
        importing = null
        val pick = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
            putExtra(Intent.EXTRA_MIME_TYPES, arrayOf(
                "application/zip", "application/x-zip-compressed", "application/octet-stream"))
        }
        startActivityForResult(pick, PICK_FIRMWARE_ZIP)
    }

    @Deprecated("startActivityForResult is the Activity result path this screen already uses")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != PICK_FIRMWARE_ZIP || resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        importZip(uri)
    }

    private fun importZip(uri: Uri) {
        if (importing != null && !importing!!.startsWith("import failed")) return
        importing = "reading zip"
        Thread({
            try {
                contentResolver.openInputStream(uri).use { input ->
                    if (input == null) throw BadPack("cannot read the zip")
                    val packRom = fw.extractZip(input) { p -> importing = p }
                    if (packRom != fw.rom) {
                        Devices.select(this@MainActivity, packRom)
                        fw = firmware(this@MainActivity)
                    }
                }
                fw.import { p -> importing = p }
                importing = null
            } catch (e: Exception) {
                importing = "import failed: ${e.message}"
            }
            runOnUiThread {
                if (importing == null && fw.rom != device.id) switchDevice(fw.rom)
                else recheck()
            }
        }, "firmware-import").start()
    }

    private fun importFirmware() {
        if (importing != null && !importing!!.startsWith("import failed")) return
        importing = "starting"
        Thread({
            try {
                fw.import { p -> importing = p }
                importing = null
            } catch (e: Exception) {
                importing = "import failed: ${e.message}"
            }
            runOnUiThread { recheck() }
        }, "firmware-import").start()
    }

    private fun restartApp() {
        if (Phone.state == Phone.State.RUNNING) return
        val i = packageManager.getLaunchIntentForPackage(packageName) ?: return
        startActivity(Intent.makeRestartActivityTask(i.component))
        Runtime.getRuntime().exit(0)
    }

    private fun startPreflight() {
        if (!Checks.canBoot(checks)) return
        preflightPassed = false
        Phone.start(this, fw, Phone.Mode.PREFLIGHT)
    }

    private fun boot() {
        if (!Checks.canBoot(checks) || !preflightPassed) return
        askRuntimePermissions()
        startForegroundServiceFrom(this, engine)
    }

    private fun askRuntimePermissions() {
        val need = mutableListOf<String>()
        if (checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED)
            need.add(Manifest.permission.POST_NOTIFICATIONS)
        if (checkSelfPermission(Manifest.permission.CAMERA) != android.content.pm.PackageManager.PERMISSION_GRANTED)
            need.add(Manifest.permission.CAMERA)
        if (need.isNotEmpty()) requestPermissions(need.toTypedArray(), 1)
    }

    private fun startForegroundServiceFrom(c: Context, e: EngineChoice) =
        c.startForegroundService(Intent(c, PhoneService::class.java).setAction(PhoneService.ACTION_BOOT)
            .putExtra(PhoneService.EXTRA_ENGINE, e.engine.id))

    private fun firmwareLabel(): String {
        importing?.let { return "Firmware: $it" }
        val facts = fw.facts()
        return when (facts.state) {
            "installed" -> "Firmware installed"
            "importable" -> "Firmware pack ready to import"
            "damaged" -> "Firmware is incomplete. Import it again."
            else -> "Firmware not installed"
        }
    }

    private fun startCheckLabel(): String {
        if (Phone.mode == Phone.Mode.PREFLIGHT && Phone.state == Phone.State.RUNNING) return "Start check running…"
        if (preflightPassed) return "Start check passed"
        if (Phone.mode == Phone.Mode.PREFLIGHT && Phone.state == Phone.State.ENDED) return "Start check did not pass. Open Settings, then Runtime Diagnostics and Logs."
        val blocking = checks.firstOrNull { it.level == Level.ERROR }
        if (blocking != null) return blocking.detail
        return "Start check has not run yet"
    }

    private fun refresh() {
        val running = Phone.state == Phone.State.RUNNING
        val ok = Checks.canBoot(checks)
        val s = Phone.summary()
        if (Phone.mode == Phone.Mode.PREFLIGHT && Phone.state == Phone.State.ENDED)
            preflightPassed = s.failure == null && "preflight" in s.passed && Phone.endKind == "ok"
        importBtn.isEnabled = !running && (importing == null || importing!!.startsWith("import failed"))
        preflightBtn.isEnabled = ok && !running
        bootBtn.isEnabled = ok && !running && preflightPassed
        settingsBtn.isEnabled = true
        deviceSpinner.isEnabled = !running
        val booting = running && Phone.mode == Phone.Mode.BOOT
        if (booting && Phone.pid != screenPid) { screenPid = Phone.pid; showScreen = true }
        showScreenBtn.visibility = if (booting && !showScreen) View.VISIBLE else View.GONE
        val onScreen = booting && showScreen
        if ((screen.visibility == View.VISIBLE) != onScreen) {
            screen.visibility = if (onScreen) View.VISIBLE else View.GONE
            if (onScreen) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            if (android.os.Build.VERSION.SDK_INT < 30) {
                @Suppress("DEPRECATION")
                window.decorView.systemUiVisibility = if (onScreen) (View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                    View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE) else 0
            } else {
                val ic = window.insetsController
                if (onScreen) {
                    ic?.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                    ic?.hide(WindowInsets.Type.systemBars())
                } else {
                    ic?.show(WindowInsets.Type.systemBars())
                }
            }
        }
        if (onScreen) screenStatus.text = screenLine()

        val input = if (device.touch) "Touchscreen" else "Keypad"
        deviceInfo.text = "${device.title}\n${device.screenW} × ${device.screenH} · $input"
        firmwareStatus.text = firmwareLabel()
        firmwareStatus.setTextColor(
            when (fw.facts().state) {
                "installed" -> ThemePrefs.ok(this)
                "damaged" -> ThemePrefs.error(this)
                else -> ThemePrefs.warn(this)
            }
        )
        startCheckStatus.text = startCheckLabel()
        status.text = when (Phone.state) {
            Phone.State.IDLE -> ""
            Phone.State.RUNNING -> if (Phone.mode == Phone.Mode.BOOT) "${device.title} is running" else ""
            Phone.State.ENDED -> if (Phone.mode == Phone.Mode.BOOT) "The phone stopped." else ""
        }
        keyStrip.visibility = if (device.touch) View.VISIBLE else View.GONE
        keypad.visibility = if (device.touch) View.GONE else View.VISIBLE
    }

    private fun checkUpdatesOnStartup() {
        if (askedStartupUpdate) return
        askedStartupUpdate = true
        Thread({
            val result = UpdateCheck.fetch()
            if (result is UpdateResult.Available) runOnUiThread { showUpdateDialog(result.release) }
        }, "startup-update").start()
    }

    private fun showUpdateDialog(release: ReleaseInfo) {
        if (isFinishing) return
        AlertDialog.Builder(this)
            .setTitle("Update available")
            .setMessage("SymDroid ${release.version}\n\n${release.notes}")
            .setPositiveButton("Download Update") { _, _ -> Ui.openUrl(this, release.downloadUrl) }
            .setNegativeButton("Later", null)
            .show()
    }
}

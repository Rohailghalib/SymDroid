// Devices.kt: the Symbian phones this app can run. Each one has its own firmware pack, phone program,
// screen, storage and settings. The Nokia 808 keeps the library names and paths of the working build.
package org.qembian.hosted

import android.content.Context

data class SymbianDevice(
    val id: String,
    val title: String,
    val packZip: String,
    val touch: Boolean,
    val screenW: Int,
    val screenH: Int,
    val lib64: String,
    val lib32: String,
)

object Devices {
    val N808 = SymbianDevice(
        id = "nokia-808-rm807",
        title = "Nokia 808 PureView",
        packZip = "nokia-808-rm807.zip",
        touch = true,
        screenW = 360,
        screenH = 640,
        lib64 = "libsymbian.so",
        lib32 = "libsymbian32.so",
    )
    val N95 = SymbianDevice(
        id = "nokia-n95-8gb-rm320",
        title = "Nokia N95 8GB",
        packZip = "nokia-n95-8gb-rm320.zip",
        touch = false,
        screenW = 240,
        screenH = 320,
        lib64 = "libsymbian-n95.so",
        lib32 = "libsymbian32-n95.so",
    )
    val all = listOf(N808, N95)

    fun byId(id: String): SymbianDevice? = all.firstOrNull { it.id == id }

    fun screen(rom: String): Pair<Int, Int> {
        val d = byId(rom) ?: N808
        return d.screenW to d.screenH
    }

    fun lib(rom: String, engine: Engine): String {
        val d = byId(rom) ?: N808
        return if (engine == Engine.NATIVE32) d.lib32 else d.lib64
    }

    private fun prefs(ctx: Context) = ctx.getSharedPreferences("devices", Context.MODE_PRIVATE)

    fun selectedId(ctx: Context): String {
        val id = prefs(ctx).getString("selected", N808.id) ?: N808.id
        return if (byId(id) != null) id else N808.id
    }

    fun selected(ctx: Context): SymbianDevice = byId(selectedId(ctx)) ?: N808

    fun select(ctx: Context, id: String) {
        if (byId(id) == null) return
        prefs(ctx).edit().putString("selected", id).commit()   // the switch restarts the process immediately
    }
}

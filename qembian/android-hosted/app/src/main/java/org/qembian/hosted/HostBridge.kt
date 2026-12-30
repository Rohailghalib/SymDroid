// HostBridge.kt: starts the Android host-bridge daemon and gives the phone HOST_BRIDGE_SOCKET.
// The Pixel bundle's run.sh does the same with tools/hostbridge/hostbridged.py. Without the socket
// the hosted board logs "no HOST_BRIDGE_SOCKET" and every guest open is KErrNotReady.
// The daemon serves echo, clock, net, and the existing `camera` protocol from Camera2 (HostCamera.kt).
package org.qembian.hosted

import android.content.Context
import android.util.Log
import java.io.File
import java.util.TimeZone

object HostBridge {
    init { System.loadLibrary("hostedjni") }

    @Volatile var ready = false; private set
    @Volatile var problem: String? = null; private set
    @Volatile var lastStatus = "off"; private set
    private var socket: File? = null

    @JvmStatic external fun nativeStart(path: String, zone: String, tzOff: Int, dst: Int): Int
    @JvmStatic external fun nativeStop()

    fun socketPath(): String? = if (ready) socket?.path else null

    @Synchronized
    fun start(ctx: Context): Boolean {
        stop()
        problem = null
        HostCamera.attach(ctx)
        return try {
            val dir = Phone.ipcDir(ctx)
            val path = File(dir, "hostbridge.sock")
            val tz = TimeZone.getDefault()
            val now = System.currentTimeMillis()
            val off = tz.getOffset(now) / 1000
            val dst = if (tz.inDaylightTime(java.util.Date(now))) tz.dstSavings / 1000 else 0
            val r = nativeStart(path.path, tz.id ?: "", off, dst)
            if (r != 0) {
                problem = "host bridge did not start (errno ${-r})"
                lastStatus = problem!!
                return false
            }
            socket = path
            ready = true
            lastStatus = "daemon ${path.path}"
            Log.i(Phone.TAG, "HBRIDGE: $lastStatus")
            true
        } catch (e: Exception) {
            problem = "host bridge: ${e.message}"
            lastStatus = problem!!
            Log.w(Phone.TAG, problem!!)
            false
        }
    }

    @Synchronized
    fun stop() {
        ready = false
        try { nativeStop() } catch (_: Throwable) {}
        HostCamera.release()
        socket?.delete()
        socket = null
    }
}

// HostNet.kt: Android host internet for the hosted phone. The kernel already carries packet data
// when HOST_NET_TUN is set (hmodem.cpp, docs/hostbridge/net.md). An app cannot open /dev/net/tun,
// so a boot gets one end of a SOCK_DGRAM socketpair as fd 4 and this process NATs the other end
// onto Android sockets (plan.md M4: plain app sockets).
package org.qembian.hosted

import android.content.Context
import android.net.ConnectivityManager
import android.os.ParcelFileDescriptor
import android.system.Os
import android.system.OsConstants
import android.util.Log
import java.io.File
import java.io.FileDescriptor
import java.io.FileOutputStream

object HostNet {
    const val TAG = Phone.TAG
    const val CHILD_FD = 4
    const val PHONE_IP = "10.0.2.15"
    const val DNS_VIP = "10.0.2.3"

    init { System.loadLibrary("hostedjni") }

    @Volatile var ready = false; private set
    @Volatile var problem: String? = null; private set
    @Volatile var lastStatus = "off"; private set
    private var parentPfd: ParcelFileDescriptor? = null
    private var childPfd: ParcelFileDescriptor? = null
    private var fifo: File? = null
    @Volatile private var provisionStarted = false

    @JvmStatic external fun nativeStart(guestFd: Int, dns: Array<String>): Int
    @JvmStatic external fun nativeStop()
    @JvmStatic external fun nativeStats(): LongArray

    fun env(): Array<String> {
        val f = fifo ?: return emptyArray()
        if (!ready) return emptyArray()
        return arrayOf(
            "HOST_NET_TUN=fd:$CHILD_FD",
            "HOST_NET_PHONE=$PHONE_IP",
            "HOST_NET_DNS=$DNS_VIP",
            "HOST_SMS_FIFO=${f.path}",
        )
    }

    fun childFd(): Int = childPfd?.fd ?: -1

    @Synchronized
    fun start(ctx: Context): Boolean {
        stop()
        problem = null
        provisionStarted = false
        return try {
            val a = FileDescriptor()
            val b = FileDescriptor()
            Os.socketpair(OsConstants.AF_UNIX, OsConstants.SOCK_DGRAM, 0, a, b)
            parentPfd = ParcelFileDescriptor.dup(a)
            childPfd = ParcelFileDescriptor.dup(b)
            Os.close(a)
            Os.close(b)
            val dns = dnsServers(ctx)
            val r = nativeStart(parentPfd!!.fd, dns)
            if (r != 0) {
                problem = "userspace NAT did not start (errno ${-r})"
                lastStatus = problem!!
                stop()
                return false
            }
            val dir = Phone.ipcDir(ctx)
            val path = File(dir, "sms.fifo")
            if (path.exists()) path.delete()
            Os.mkfifo(path.path, 432) // 0660
            fifo = path
            ready = true
            lastStatus = "host NAT on fd $CHILD_FD, DNS ${dns.joinToString().ifEmpty { "8.8.8.8" }}"
            Log.i(TAG, "HNET: packet data on fd $CHILD_FD, DNS ${dns.joinToString()}, fifo ${path.path}")
            true
        } catch (e: Exception) {
            problem = "host internet: ${e.message}"
            lastStatus = problem!!
            Log.w(TAG, problem!!)
            stop()
            false
        }
    }

    fun afterSpawn() {
        childPfd?.close()
        childPfd = null
    }

    fun provisionLater() {
        if (!ready || provisionStarted) return
        provisionStarted = true
        val path = fifo ?: return
        Thread({
            val lines = SmsProvision.tpduHexLines()
            for (attempt in 1..40) {
                if (!ready) return@Thread
                try {
                    FileOutputStream(path, true).use { out ->
                        for (line in lines) {
                            out.write(line.toByteArray(Charsets.US_ASCII))
                            out.write('\n'.code)
                        }
                        out.flush()
                    }
                    Log.i(TAG, "HNET: Internet access-point SMS delivered (${lines.size} TPDU)")
                    return@Thread
                } catch (e: Exception) {
                    Thread.sleep(500)
                }
            }
            Log.w(TAG, "HNET: could not write the Internet settings SMS to ${path.path}")
        }, "hnet-provision").start()
    }

    @Synchronized
    fun stop() {
        ready = false
        try { nativeStop() } catch (_: Throwable) {}
        try { parentPfd?.close() } catch (_: Exception) {}
        try { childPfd?.close() } catch (_: Exception) {}
        parentPfd = null
        childPfd = null
        fifo?.delete()
        fifo = null
    }

    private fun dnsServers(ctx: Context): Array<String> {
        val cm = ctx.getSystemService(ConnectivityManager::class.java) ?: return emptyArray()
        val net = cm.activeNetwork ?: return emptyArray()
        val lp = cm.getLinkProperties(net) ?: return emptyArray()
        return lp.dnsServers.mapNotNull { it.hostAddress }.filter { !it.contains(':') }.toTypedArray()
    }
}

// Speaker.kt: plays the guest speaker stream the hosted syborg-snd writes to HOST_SND
// (src/hosted/variant/hsnd.cpp, src/hosted/include/hsnd_shm.h). The PCM is already scaled by the
// firmware's own volume and routing; this player does not invent a second volume control.
package org.qembian.hosted

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.util.Log
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.FileChannel

object Speaker {
    const val MAGIC = 0x444e5348
    const val VERSION = 1
    const val RATE = 48000
    const val CHANNELS = 2
    const val FRAMES = 8192
    const val PCM_OFF = 0x100
    const val FILE_BYTES = PCM_OFF + FRAMES * CHANNELS * 2
    private const val W_MAGIC = 0
    private const val W_WRITE = 5
    private const val W_READ = 6

    @Volatile private var running = false
    private var thread: Thread? = null
    private var track: AudioTrack? = null
    private var raf: RandomAccessFile? = null
    private var map: ByteBuffer? = null

    fun file(ctx: android.content.Context): File = File(ctx.filesDir, "run/snd.shm")

    /** size the shared file the phone program maps as HOST_SND */
    fun prepare(ctx: android.content.Context): File {
        val f = file(ctx)
        f.parentFile?.mkdirs()
        RandomAccessFile(f, "rw").use { it.setLength(FILE_BYTES.toLong()) }
        return f
    }

    @Synchronized
    fun start(ctx: android.content.Context) {
        stop()
        val f = prepare(ctx)
        val opened = RandomAccessFile(f, "rw")
        val buf = opened.channel.map(FileChannel.MapMode.READ_WRITE, 0, FILE_BYTES.toLong())
        buf.order(ByteOrder.LITTLE_ENDIAN)
        raf = opened
        map = buf
        val min = AudioTrack.getMinBufferSize(RATE, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT)
        val bytes = maxOf(min, RATE / 10 * CHANNELS * 2)	// ~100 ms
        val t = AudioTrack.Builder()
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build()
            )
            .setAudioFormat(
                AudioFormat.Builder()
                    .setSampleRate(RATE)
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                    .build()
            )
            .setBufferSizeInBytes(bytes)
            .setTransferMode(AudioTrack.MODE_STREAM)
            .build()
        t.play()
        track = t
        running = true
        thread = Thread({ pump(buf, t) }, "guest-speaker").also { it.start() }
        Log.i(Phone.TAG, "speaker playing HOST_SND ${f.path}")
    }

    @Synchronized
    fun stop() {
        running = false
        thread?.join(500)
        thread = null
        track?.let {
            try { it.pause(); it.flush(); it.stop() } catch (_: Exception) {}
            it.release()
        }
        track = null
        try { raf?.close() } catch (_: Exception) {}
        raf = null
        map = null
    }

    private fun pump(buf: ByteBuffer, track: AudioTrack) {
        val pcm = ShortArray(1024 * CHANNELS)
        val bytes = ByteArray(pcm.size * 2)
        while (running) {
            val magic = buf.getInt(W_MAGIC * 4)
            if (magic != MAGIC) {
                Thread.sleep(10)
                continue
            }
            val write = buf.getInt(W_WRITE * 4)
            var read = buf.getInt(W_READ * 4)
            var queued = (write.toUInt() - read.toUInt()).toInt()
            if (queued <= 0) {
                Thread.sleep(5)
                continue
            }
            if (queued > FRAMES) queued = FRAMES
            var left = queued
            while (left > 0 && running) {
                val n = minOf(left, pcm.size / CHANNELS)
                var o = 0
                for (i in 0 until n) {
                    val at = (read + i) % FRAMES
                    val off = PCM_OFF + at * CHANNELS * 2
                    pcm[o++] = buf.getShort(off)
                    pcm[o++] = buf.getShort(off + 2)
                }
                var b = 0
                for (s in 0 until n * CHANNELS) {
                    val v = pcm[s].toInt()
                    bytes[b++] = (v and 0xff).toByte()
                    bytes[b++] = (v shr 8 and 0xff).toByte()
                }
                val wrote = track.write(bytes, 0, n * CHANNELS * 2)
                if (wrote <= 0) break
                val frames = wrote / (CHANNELS * 2)
                read = (read.toUInt() + frames.toUInt()).toInt()
                buf.putInt(W_READ * 4, read)
                left -= frames
            }
        }
    }
}

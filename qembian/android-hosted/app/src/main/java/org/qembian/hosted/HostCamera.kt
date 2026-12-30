// HostCamera.kt: the Xiaomi/Android cameras as the host-bridge `camera` service source
// (tools/hostbridge/services/camera.py protocol). Frames are real Camera2 images, never a test pattern.
package org.qembian.hosted

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.ImageFormat
import android.graphics.Rect
import android.graphics.YuvImage
import android.hardware.camera2.CameraCaptureSession
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraDevice
import android.hardware.camera2.CameraManager
import android.hardware.camera2.CaptureRequest
import android.media.Image
import android.media.ImageReader
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import java.io.ByteArrayOutputStream
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

object HostCamera {
    const val TAG = Phone.TAG
    const val FMT_XRGB = 1
    const val FMT_RGB565 = 2
    const val CAP_JPEG = 1
    const val CAP_XRGB = 2

    data class Cam(
        val id: String,
        val facing: Int,          // 0 back, 1 front
        val mount: Int,
    )

    @Volatile var problem: String? = null; private set
    private var ctx: Context? = null
    private var thread: HandlerThread? = null
    private var handler: Handler? = null
    private var cams: List<Cam> = emptyList()
    private var device: CameraDevice? = null
    private var session: CameraCaptureSession? = null
    private var reader: ImageReader? = null
    private var jpegReader: ImageReader? = null
    private var reserved = -1
    private var vfW = 0
    private var vfH = 0
    private var vfFmt = FMT_RGB565
    @Volatile private var latest: ByteArray? = null
    @Volatile private var seq = 0
    @Volatile private var stillJpeg: ByteArray? = null
    private var capW = 0
    private var capH = 0
    private var srcW = 0
    private var srcH = 0
    private val lock = Object()

    @JvmStatic fun attach(c: Context) {
        ctx = c.applicationContext
        refreshList()
    }

    /** INFO reply of tools/hostbridge/services/camera.py for camera `index`. */
    @JvmStatic fun infoBytes(index: Int): ByteArray {
        val list = cameras()
        if (index < 0 || index >= list.size) {
            return le32(list.size) + le32(0) + le32(0) + le32(0) + le32(0)
        }
        val c = list[index]
        val still = stillSizes()
        val vf = vfSizes()
        var out = le32(list.size) + le32(c.facing) + le32(c.mount) + le32(still.size)
        for ((w, h) in still) out += le32(w) + le32(h)
        out += le32(vf.size)
        for ((w, h) in vf) out += le32(w) + le32(h)
        return out
    }

    @JvmStatic fun cameraCount(): Int = cameras().size
    @JvmStatic fun reserveCam(index: Int): Int = reserve(index)
    @JvmStatic fun releaseCam() { release() }
    @JvmStatic fun startViewfinder(w: Int, h: Int, fmt: Int): Int = startVf(w, h, fmt)
    @JvmStatic fun stopViewfinder() { stopVf() }
    @JvmStatic fun frameSeq(): Int = seqNow()
    @JvmStatic fun frameBytes(): ByteArray? = frame()
    @JvmStatic fun waitForFrame(after: Int, timeoutMs: Int): Boolean = waitFrame(after, timeoutMs.toLong())
    @JvmStatic fun captureStill(w: Int, h: Int, fmt: Int, quality: Int): Int {
        val (st, _) = capture(w, h, fmt, quality)
        return st
    }
    @JvmStatic fun stillJpegBytes(): ByteArray? = stillBytes()
    @JvmStatic fun problemText(): String = problem ?: ""

    private fun stillSizes(): List<Pair<Int, Int>> = listOf(2592 to 1944, 2048 to 1536, 1600 to 1200, 1280 to 960, 640 to 480)
    private fun vfSizes(): List<Pair<Int, Int>> = listOf(640 to 480, 320 to 240)
    private fun le32(v: Int) = byteArrayOf(v.toByte(), (v shr 8).toByte(), (v shr 16).toByte(), (v shr 24).toByte())

    fun cameras(): List<Cam> {
        if (cams.isEmpty()) refreshList()
        return cams
    }

    @Synchronized
    fun reserve(index: Int): Int {
        val list = cameras()
        if (index < 0 || index >= list.size) return -1
        if (reserved >= 0 && reserved != index) release()
        val c = ctx ?: return -44
        if (c.checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            problem = "CAMERA permission not granted"
            Log.w(TAG, "HBCAM: $problem")
            return -44
        }
        reserved = index
        problem = null
        return 0
    }

    @Synchronized
    fun release() {
        stopVf()
        reserved = -1
        stillJpeg = null
    }

    @Synchronized
    fun startVf(w: Int, h: Int, fmt: Int): Int {
        if (reserved < 0) return -18
        if (fmt != FMT_XRGB && fmt != FMT_RGB565) return -5
        if (w <= 0 || h <= 0 || w % 2 != 0) return -6
        stopVf()
        vfW = w; vfH = h; vfFmt = fmt
        return try {
            openLocked()
            0
        } catch (e: Exception) {
            problem = e.message
            Log.w(TAG, "HBCAM: viewfinder start failed: $e")
            stopVf()
            -44
        }
    }

    @Synchronized
    fun stopVf() {
        try { session?.close() } catch (_: Exception) {}
        try { device?.close() } catch (_: Exception) {}
        try { reader?.close() } catch (_: Exception) {}
        try { jpegReader?.close() } catch (_: Exception) {}
        session = null; device = null; reader = null; jpegReader = null
        synchronized(lock) { latest = null }
    }

    fun seqNow(): Int = seq

    fun frame(): ByteArray? = latest

    fun waitFrame(after: Int, timeoutMs: Long): Boolean {
        val t0 = System.currentTimeMillis()
        while (seq <= after && System.currentTimeMillis() - t0 < timeoutMs) {
            synchronized(lock) { lock.wait(50) }
        }
        return seq > after && latest != null
    }

    @Synchronized
    fun capture(w: Int, h: Int, fmt: Int, quality: Int): Pair<Int, ByteArray?> {
        if (reserved < 0) return -18 to null
        capW = w
        capH = h
        return try {
            if (device == null) openLocked()
            val jpeg = takeJpeg(quality.coerceIn(1, 100))
            stillJpeg = jpeg
            if (fmt == CAP_JPEG) {
                stillJpeg = jpeg
                0 to jpeg
            } else {
                val rgb = jpegToXrgb(jpeg, w, h)
                stillJpeg = rgb
                0 to rgb
            }
        } catch (e: Exception) {
            Log.w(TAG, "HBCAM: capture failed: $e")
            -44 to null
        }
    }

    fun stillBytes(): ByteArray? = stillJpeg

    private fun refreshList() {
        val c = ctx ?: return
        val mgr = c.getSystemService(Context.CAMERA_SERVICE) as CameraManager
        val out = mutableListOf<Cam>()
        try {
            val ids = mgr.cameraIdList.toList()
            val ranked = ids.map { id ->
                val ch = mgr.getCameraCharacteristics(id)
                val facing = ch.get(CameraCharacteristics.LENS_FACING) ?: CameraCharacteristics.LENS_FACING_BACK
                val mount = ch.get(CameraCharacteristics.SENSOR_ORIENTATION) ?: 90
                Triple(id, facing, mount)
            }.sortedBy { if (it.second == CameraCharacteristics.LENS_FACING_BACK) 0 else 1 }
            for ((id, facing, mount) in ranked) {
                out.add(Cam(id, if (facing == CameraCharacteristics.LENS_FACING_FRONT) 1 else 0, mount))
            }
        } catch (e: Exception) {
            problem = e.message
            Log.w(TAG, "HBCAM: camera list: $e")
        }
        cams = out
        Log.i(TAG, "HBCAM: host cameras ${out.joinToString { it.id + (if (it.facing == 1) " front" else " back") }}")
    }

    private fun ensureThread() {
        if (thread == null) {
            thread = HandlerThread("host-camera").also { it.start() }
            handler = Handler(thread!!.looper)
        }
    }

    private fun openLocked() {
        val c = ctx ?: throw IllegalStateException("no context")
        val cam = cams.getOrNull(reserved) ?: throw IllegalStateException("no camera $reserved")
        ensureThread()
        val mgr = c.getSystemService(Context.CAMERA_SERVICE) as CameraManager
        val w = if (vfW > 0) vfW else 640
        val h = if (vfH > 0) vfH else 480
        val yuv = pickSize(cam.id, ImageFormat.YUV_420_888, w, h)
        srcW = yuv.first
        srcH = yuv.second
        reader = ImageReader.newInstance(srcW, srcH, ImageFormat.YUV_420_888, 3)
        reader!!.setOnImageAvailableListener({ r ->
            val img = r.acquireLatestImage() ?: return@setOnImageAvailableListener
            try {
                val packed = scalePacked(yuvTo(img, vfFmt), img.width, img.height, w, h, vfFmt)
                synchronized(lock) {
                    latest = packed
                    seq += 1
                    lock.notifyAll()
                }
            } finally {
                img.close()
            }
        }, handler)
        val jpegSize = pickSize(cam.id, ImageFormat.JPEG, if (capW > 0) capW else w, if (capH > 0) capH else h)
        jpegReader = ImageReader.newInstance(jpegSize.first, jpegSize.second, ImageFormat.JPEG, 2)
        val opened = CountDownLatch(1)
        var openErr: Exception? = null
        mgr.openCamera(cam.id, object : CameraDevice.StateCallback() {
            override fun onOpened(d: CameraDevice) { device = d; opened.countDown() }
            override fun onDisconnected(d: CameraDevice) { d.close(); opened.countDown() }
            override fun onError(d: CameraDevice, error: Int) {
                openErr = IllegalStateException("camera error $error")
                d.close(); opened.countDown()
            }
        }, handler)
        if (!opened.await(4, TimeUnit.SECONDS) || device == null) {
            throw openErr ?: IllegalStateException("camera open timed out")
        }
        val ready = CountDownLatch(1)
        var sessErr: Exception? = null
        device!!.createCaptureSession(listOf(reader!!.surface, jpegReader!!.surface),
            object : CameraCaptureSession.StateCallback() {
                override fun onConfigured(s: CameraCaptureSession) {
                    session = s
                    val req = device!!.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
                    req.addTarget(reader!!.surface)
                    req.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE)
                    s.setRepeatingRequest(req.build(), null, handler)
                    ready.countDown()
                }
                override fun onConfigureFailed(s: CameraCaptureSession) {
                    sessErr = IllegalStateException("capture session failed")
                    ready.countDown()
                }
            }, handler)
        if (!ready.await(4, TimeUnit.SECONDS) || session == null) {
            throw sessErr ?: IllegalStateException("session timed out")
        }
        Log.i(TAG, "HBCAM: Camera2 ${cam.id} streaming ${srcW}x$srcH -> ${w}x$h")
    }

    private fun pickSize(id: String, format: Int, wantW: Int, wantH: Int): Pair<Int, Int> {
        val c = ctx ?: return wantW to wantH
        val mgr = c.getSystemService(Context.CAMERA_SERVICE) as CameraManager
        val map = mgr.getCameraCharacteristics(id).get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
        val sizes = map?.getOutputSizes(format)?.map { it.width to it.height }.orEmpty()
        if (sizes.isEmpty()) return wantW to wantH
        sizes.firstOrNull { it.first == wantW && it.second == wantH }?.let { return it }
        return sizes.minBy { kotlin.math.abs(it.first * it.second - wantW * wantH) }
    }

    private fun scalePacked(src: ByteArray, sw: Int, sh: Int, dw: Int, dh: Int, fmt: Int): ByteArray {
        if (sw == dw && sh == dh) return src
        val bpp = if (fmt == FMT_XRGB) 4 else 2
        val out = ByteArray(dw * dh * bpp)
        for (y in 0 until dh) {
            val sy = y * sh / dh
            for (x in 0 until dw) {
                val sx = x * sw / dw
                val si = (sy * sw + sx) * bpp
                val di = (y * dw + x) * bpp
                for (k in 0 until bpp) out[di + k] = src[si + k]
            }
        }
        return out
    }

    private fun takeJpeg(quality: Int): ByteArray {
        val sess = session ?: throw IllegalStateException("no session")
        val jr = jpegReader ?: throw IllegalStateException("no jpeg reader")
        val done = CountDownLatch(1)
        var bytes: ByteArray? = null
        jr.setOnImageAvailableListener({ r ->
            val img = r.acquireLatestImage() ?: return@setOnImageAvailableListener
            try {
                val buf = img.planes[0].buffer
                val b = ByteArray(buf.remaining())
                buf.get(b)
                bytes = b
            } finally {
                img.close()
                done.countDown()
            }
        }, handler)
        val req = device!!.createCaptureRequest(CameraDevice.TEMPLATE_STILL_CAPTURE)
        req.addTarget(jr.surface)
        req.set(CaptureRequest.JPEG_QUALITY, quality.toByte())
        sess.capture(req.build(), null, handler)
        if (!done.await(5, TimeUnit.SECONDS) || bytes == null) {
            // fallback: compress the latest preview frame
            val preview = latest ?: throw IllegalStateException("no still")
            return previewToJpeg(preview, vfW, vfH, vfFmt, quality)
        }
        val jpeg = bytes!!
        if (capW > 0 && capH > 0) return scaleJpeg(jpeg, capW, capH, quality)
        return jpeg
    }

    private fun scaleJpeg(jpeg: ByteArray, w: Int, h: Int, quality: Int): ByteArray {
        val bmp = android.graphics.BitmapFactory.decodeByteArray(jpeg, 0, jpeg.size) ?: return jpeg
        if (bmp.width == w && bmp.height == h) {
            bmp.recycle()
            return jpeg
        }
        val scaled = android.graphics.Bitmap.createScaledBitmap(bmp, w, h, true)
        val out = ByteArrayOutputStream()
        scaled.compress(android.graphics.Bitmap.CompressFormat.JPEG, quality.coerceIn(1, 100), out)
        if (scaled !== bmp) scaled.recycle()
        bmp.recycle()
        return out.toByteArray()
    }

    private fun yuvTo(img: Image, fmt: Int): ByteArray {
        val w = img.width
        val h = img.height
        val yP = img.planes[0]
        val uP = img.planes[1]
        val vP = img.planes[2]
        val y = yP.buffer
        val u = uP.buffer
        val v = vP.buffer
        val yRow = yP.rowStride
        val uvRow = uP.rowStride
        val uvPix = uP.pixelStride
        val out = ByteArray(w * h * if (fmt == FMT_XRGB) 4 else 2)
        var o = 0
        for (row in 0 until h) {
            for (col in 0 until w) {
                val Y = y.get(row * yRow + col).toInt() and 0xff
                val uv = (row / 2) * uvRow + (col / 2) * uvPix
                val U = (u.get(uv).toInt() and 0xff) - 128
                val V = (v.get(uv).toInt() and 0xff) - 128
                var r = Y + ((359 * V) shr 8)
                var g = Y - ((88 * U + 183 * V) shr 8)
                var b = Y + ((454 * U) shr 8)
                if (r < 0) r = 0 else if (r > 255) r = 255
                if (g < 0) g = 0 else if (g > 255) g = 255
                if (b < 0) b = 0 else if (b > 255) b = 255
                if (fmt == FMT_XRGB) {
                    out[o++] = b.toByte(); out[o++] = g.toByte(); out[o++] = r.toByte(); out[o++] = 0xff.toByte()
                } else {
                    val p = ((r shr 3) shl 11) or ((g shr 2) shl 5) or (b shr 3)
                    out[o++] = (p and 0xff).toByte(); out[o++] = (p shr 8).toByte()
                }
            }
        }
        return out
    }

    private fun previewToJpeg(frame: ByteArray, w: Int, h: Int, fmt: Int, quality: Int): ByteArray {
        val nv21 = ByteArray(w * h * 3 / 2)
        var yi = 0
        var uvi = w * h
        var i = 0
        for (row in 0 until h) {
            for (col in 0 until w) {
                val r: Int; val g: Int; val b: Int
                if (fmt == FMT_XRGB) {
                    b = frame[i].toInt() and 0xff; g = frame[i + 1].toInt() and 0xff; r = frame[i + 2].toInt() and 0xff
                    i += 4
                } else {
                    val p = (frame[i].toInt() and 0xff) or ((frame[i + 1].toInt() and 0xff) shl 8)
                    r = ((p shr 11) and 31) * 255 / 31
                    g = ((p shr 5) and 63) * 255 / 63
                    b = (p and 31) * 255 / 31
                    i += 2
                }
                val Y = ((66 * r + 129 * g + 25 * b + 128) shr 8) + 16
                nv21[yi++] = Y.coerceIn(0, 255).toByte()
                if (row % 2 == 0 && col % 2 == 0) {
                    val V = ((112 * r - 94 * g - 18 * b + 128) shr 8) + 128
                    val U = ((-38 * r - 74 * g + 112 * b + 128) shr 8) + 128
                    nv21[uvi++] = V.coerceIn(0, 255).toByte()
                    nv21[uvi++] = U.coerceIn(0, 255).toByte()
                }
            }
        }
        val out = ByteArrayOutputStream()
        YuvImage(nv21, ImageFormat.NV21, w, h, null).compressToJpeg(Rect(0, 0, w, h), quality, out)
        return out.toByteArray()
    }

    private fun jpegToXrgb(jpeg: ByteArray, w: Int, h: Int): ByteArray {
        val bmp = android.graphics.BitmapFactory.decodeByteArray(jpeg, 0, jpeg.size)
            ?: return ByteArray(w * h * 4)
        val scaled = if (bmp.width == w && bmp.height == h) bmp
        else android.graphics.Bitmap.createScaledBitmap(bmp, w, h, true)
        val px = IntArray(w * h)
        scaled.getPixels(px, 0, w, 0, 0, w, h)
        val out = ByteArray(w * h * 4)
        var o = 0
        for (p in px) {
            out[o++] = (p and 0xff).toByte()
            out[o++] = (p shr 8 and 0xff).toByte()
            out[o++] = (p shr 16 and 0xff).toByte()
            out[o++] = 0xff.toByte()
        }
        if (scaled !== bmp) scaled.recycle()
        bmp.recycle()
        return out
    }
}

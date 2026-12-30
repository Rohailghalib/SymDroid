// SmsProvision.kt: the operator "settings over the air" message that creates the Internet access
// point (tools/sms_provision.py). The fake modem delivers each TPDU as an incoming SMS.
package org.qembian.hosted

import java.util.Calendar
import java.util.TimeZone
import kotlin.random.Random

object SmsProvision {
    private const val END = 0x01
    private const val SWITCH_PAGE = 0x00
    private const val STR_I = 0x03
    private const val TAG_DOC = 0x05
    private const val TAG_CHAR = 0x06
    private const val TAG_PARM = 0x07
    private const val CONTENT = 0x40
    private const val ATTRS = 0x80
    private const val A_VERSION_10 = 0x46
    private const val V_APN = 0x89
    private const val V_GSM_GPRS = 0xAB

    fun tpduHexLines(apn: String = "internet", name: String = "Internet", sender: String = "12345"): List<String> =
        smsDeliverTpdus(wspPush(provisioningDoc(apn, name)), sender).map { it.joinToString("") { b -> "%02x".format(b) } }

    internal fun provisioningDoc(apn: String, name: String): ByteArray {
        val d = ArrayList<Byte>()
        d += listOf(0x03, 0x0B, 0x6A, 0x00)
        d += (TAG_DOC or CONTENT or ATTRS).toByte(); d += A_VERSION_10.toByte(); d += END.toByte()
        d += SWITCH_PAGE.toByte(); d += 0x01
        d += (TAG_CHAR or CONTENT or ATTRS).toByte(); d += 0x55; d += END.toByte()
        parm(d, 0x36, "w2"); parm(d, 0x07, name); parm(d, 0x22, "NAP1")
        d += END.toByte(); d += SWITCH_PAGE.toByte(); d += 0x00
        d += (TAG_CHAR or CONTENT or ATTRS).toByte(); d += 0x55; d += END.toByte()
        parm(d, 0x11, "NAP1"); parm(d, 0x07, name); parm(d, 0x14, null)
        parm(d, 0x10, V_GSM_GPRS); parm(d, 0x08, apn); parm(d, 0x09, V_APN)
        d += END.toByte(); d += END.toByte()
        return d.toByteArray()
    }

    private fun parm(d: ArrayList<Byte>, name: Int, value: Any?) {
        d += (TAG_PARM or ATTRS).toByte(); d += name.toByte()
        when (value) {
            null -> {}
            is Int -> { d += 0x06; d += value.toByte() }
            is String -> { d += 0x06; istr(d, value) }
        }
        d += END.toByte()
    }

    private fun istr(d: ArrayList<Byte>, s: String) {
        d += STR_I.toByte()
        for (c in s.toByteArray(Charsets.UTF_8)) d += c
        d += 0
    }

    internal fun wspPush(body: ByteArray): ByteArray =
        byteArrayOf(0x01, 0x06, 0x01, 0xB6.toByte()) + body

    internal fun smsDeliverTpdus(payload: ByteArray, sender: String, ref: Int = Random.nextInt(256)): List<ByteArray> {
        require(sender.isNotEmpty() && sender.all { it.isDigit() } && sender.length <= 20)
        val ports = byteArrayOf(0x05, 0x04, 0x0B, 0x84.toByte(), 0x23, 0xF0.toByte())
        val room = 140 - 1 - ports.size - 5
        val parts = payload.toList().chunked(room).map { it.toByteArray() }.ifEmpty { listOf(ByteArray(0)) }
        return parts.mapIndexed { i, part ->
            val udh = if (parts.size > 1) ports + byteArrayOf(0x00, 0x03, ref.toByte(), parts.size.toByte(), (i + 1).toByte()) else ports
            val ud = byteArrayOf(udh.size.toByte()) + udh + part
            val oa = byteArrayOf(sender.length.toByte(), 0x81.toByte()) + bcd(sender)
            byteArrayOf(0x44) + oa + byteArrayOf(0x00, 0x04) + scts() + byteArrayOf(ud.size.toByte()) + ud
        }
    }

    private fun bcd(digits: String): ByteArray {
        val s = if (digits.length % 2 == 1) digits + "F" else digits
        return ByteArray(s.length / 2) { i ->
            val hi = s[i * 2 + 1].digitToInt(16)
            val lo = s[i * 2].digitToInt(16)
            ((hi shl 4) or lo).toByte()
        }
    }

    private fun scts(): ByteArray {
        val c = Calendar.getInstance(TimeZone.getTimeZone("UTC"))
        fun swap(v: Int) = Integer.parseInt("%02d".format(v).reversed(), 16).toByte()
        return byteArrayOf(
            swap(c.get(Calendar.YEAR) % 100), swap(c.get(Calendar.MONTH) + 1), swap(c.get(Calendar.DAY_OF_MONTH)),
            swap(c.get(Calendar.HOUR_OF_DAY)), swap(c.get(Calendar.MINUTE)), swap(c.get(Calendar.SECOND)), 0x00,
        )
    }
}

package org.qembian.hosted

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class SmsProvisionTest {
    @Test fun internetSettingsSmsIsOneDeliverTpdu() {
        val lines = SmsProvision.tpduHexLines()
        assertEquals(1, lines.size)
        val hex = lines[0]
        assertTrue(hex.startsWith("44"))                 // SMS-DELIVER + UDHI
        assertTrue(hex.contains("0b8423f0"))             // WAP push ports 2948/9200
        assertTrue(hex.contains("b6030b6a00"))           // WBXML provisioning document
        assertTrue(hex.contains("696e7465726e6574"))     // APN "internet"
        assertEquals(0, hex.length % 2)
    }

    @Test fun provisioningDocCarriesInternetNapdef() {
        val doc = SmsProvision.provisioningDoc("internet", "Internet")
        val hex = doc.joinToString("") { "%02x".format(it) }
        assertTrue(hex.startsWith("030b6a00"))
        assertTrue(hex.contains("696e7465726e6574"))
    }
}

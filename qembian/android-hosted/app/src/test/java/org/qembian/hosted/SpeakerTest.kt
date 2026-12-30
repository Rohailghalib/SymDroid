package org.qembian.hosted

import org.junit.Assert.assertEquals
import org.junit.Test

class SpeakerTest {
    @Test
    fun sharedFileMatchesHostedHeader() {
        assertEquals(0x444e5348, Speaker.MAGIC)
        assertEquals(1, Speaker.VERSION)
        assertEquals(48000, Speaker.RATE)
        assertEquals(2, Speaker.CHANNELS)
        assertEquals(8192, Speaker.FRAMES)
        assertEquals(0x100, Speaker.PCM_OFF)
        assertEquals(0x100 + 8192 * 2 * 2, Speaker.FILE_BYTES)
    }
}

package ru.specdpo.minivr

import org.junit.Assert.assertEquals
import org.junit.Test

class NativeRotationTest {
    @Test fun reversesAtPositiveSeam() {
        val step = NativeViewOrientation.rotate(178f, 1, 2f, true, 3600)
        assertEquals(178.5f, step.yaw, .001f)
        assertEquals(-1, step.direction)
    }
    @Test fun reversesAtNegativeSeam() {
        val step = NativeViewOrientation.rotate(-178f, -1, 2f, true, 3600)
        assertEquals(-178.5f, step.yaw, .001f)
        assertEquals(1, step.direction)
    }
    @Test fun wrapsWhenSeamProtectionDisabled() {
        val step = NativeViewOrientation.rotate(179f, 1, 3f, false, 3600)
        assertEquals(-178f, step.yaw, .001f)
        assertEquals(1, step.direction)
    }
}

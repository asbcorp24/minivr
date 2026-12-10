package ru.specdpo.minivr

import org.junit.Assert.assertEquals
import org.junit.Test

class NativeDepthModeTest {
    @Test fun ordinaryViewerUsesShellsEvenWhenVrDepthDisabled() {
        assertEquals(NativeDepthMode.SHELLS,NativeDepthMode.select(false,true,true,true,true,false,.75f))
        assertEquals(NativeDepthMode.OFF,NativeDepthMode.select(false,true,true,true,false,true,.75f))
    }
    @Test fun vrUsesRayMarchIndependentlyOfOrdinaryParallax() {
        assertEquals(NativeDepthMode.RAY_MARCH,NativeDepthMode.select(true,true,true,true,false,true,0f))
        assertEquals(NativeDepthMode.OFF,NativeDepthMode.select(true,true,true,true,true,false,.75f))
        assertEquals(NativeDepthMode.OFF,NativeDepthMode.select(true,true,false,true,true,true,.75f))
        assertEquals(NativeDepthMode.OFF,NativeDepthMode.select(true,true,true,false,true,true,.75f))
    }
    @Test fun tvKeepsItsLegacyShellMode() {
        assertEquals(NativeDepthMode.SHELLS,NativeDepthMode.select(false,false,false,true,true,true,.75f))
    }
}

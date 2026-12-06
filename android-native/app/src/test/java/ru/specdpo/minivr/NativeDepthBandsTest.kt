package ru.specdpo.minivr
import org.junit.Assert.*
import org.junit.Test
class NativeDepthBandsTest {
    @Test fun savedThresholdsAndSky() {
        val saved=intArrayOf(1,12,24,35,48,62,78,95,120,155,200)
        val result=NativeDepthBands.thresholds(saved,12,true,IntArray(256))
        assertArrayEquals(saved,result)
        assertEquals(0,NativeDepthBands.owner(0,result))
        assertEquals(1,NativeDepthBands.owner(1,result))
        assertEquals(11,NativeDepthBands.owner(255,result))
        val lut=NativeDepthBands.lookup(result)
        assertEquals(0xff000000.toInt(),lut[0])
        assertEquals(1,lut[1] and 255)
        assertEquals(255,(lut[255] ushr 8) and 255)
    }
    @Test fun adaptiveThresholdsStayOrdered() {
        val h=IntArray(256);h[0]=10000;h[30]=500;h[31]=9000;h[255]=100
        val t=NativeDepthBands.thresholds(intArrayOf(),12,true,h)
        assertEquals(11,t.size);assertEquals(1,t[0])
        assertTrue(t.indices.all { t[it] in 1..254 && (it==0 || t[it]>t[it-1]) })
    }
}

package ru.specdpo.minivr
import org.junit.Assert.*
import org.junit.Test
class NativeDepthShellsTest {
 @Test fun seamAndFarDonors(){
  val d=intArrayOf(0,200,200,200,200,200,200,200)
  val a=NativeDepthShells.ownershipAtlas(d,8,1,intArrayOf(100),2)
  assertEquals(0,(a[7] ushr 16) and 15)
  assertEquals(129,(a[7] ushr 8) and 255)
  assertEquals(15,(a[4] ushr 16) and 15)
  assertEquals(1,((a[1] ushr 16) and 255)/16)
 }
 @Test fun savedThresholdsAndSky(){
  val t=intArrayOf(1,30,100)
  assertArrayEquals(t,NativeDepthShells.thresholds(t,4,true,IntArray(256)))
  assertEquals(0,NativeDepthShells.owner(0,t))
  assertEquals(3,NativeDepthShells.owner(255,t))
 }
}

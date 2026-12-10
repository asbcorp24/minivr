package ru.specdpo.minivr

import org.junit.Test
import org.junit.Assert.*

class CardboardRayShaderTest {
    @Test fun variantContainsRayMarchAndLegacyShells() {
        val shader=NativePanoramaShader.rayMarchFragment
        assertTrue(shader.contains("uniform float eyeOffset;"))
        assertTrue(shader.contains("float radialDepth(vec3 point)"))
        assertTrue(shader.contains("uv=marchDepth(ray,origin,uv);"))
        assertTrue(shader.contains("for(int i=11;i>=0;i--)"))
        assertEquals(1,Regex("vec2 marchDepth\\(").findAll(shader).count())
        assertFalse(NativePanoramaShader.fragment.contains("stereoDepthMode"))
    }
}

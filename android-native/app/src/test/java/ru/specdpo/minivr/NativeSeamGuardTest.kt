package ru.specdpo.minivr

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

class NativeSeamGuardTest {
    private fun limit(
        fromYaw:Float,toYaw:Float,
        enabled:Boolean=true,
        width:Int=1200,height:Int=600,
        fov:Float=75f
    )=NativeSeamGuard.limit(
        currentYaw=fromYaw,currentPitch=0f,
        candidateYaw=toYaw,candidatePitch=0f,
        viewportWidth=width,viewportHeight=height,
        fovDegrees=fov,enabled=enabled,safeMarginPx=15f
    )

    @Test fun disabledSettingNeverChangesRequestedRotation() {
        val result=limit(0f,180f,enabled=false)
        assertEquals(180f,result.yaw,0.001f)
        assertFalse(result.blocked)
        assertEquals("disabled",result.reason)
    }

    @Test fun seamBehindCameraDoesNotRestrictSmallManualMovement() {
        val result=limit(0f,12f)
        assertEquals(12f,result.yaw,0.001f)
        assertFalse(result.blocked)
    }

    @Test fun rotationStopsBeforeSeamEntersVisibleViewport() {
        val result=limit(0f,180f)
        assertTrue(result.blocked)
        assertTrue(abs(result.yaw)>90f)
        assertTrue(abs(result.yaw)<180f)
        assertTrue(result.resultDepthPx<=15.6f)
    }

    @Test fun movingAwayFromAnAlreadyVisibleSeamIsAllowedAcrossFlatDepthPlateau() {
        val result=limit(180f,120f)
        assertFalse(result.blocked)
        assertTrue(result.resultDepthPx<=result.currentDepthPx+0.3f)
        assertEquals(120f,result.yaw,0.01f)
    }

    @Test fun movingFurtherIntoAnAlreadyVisibleSeamIsStopped() {
        val result=limit(130f,180f)
        assertTrue(result.blocked)
        assertTrue(result.resultDepthPx<=result.currentDepthPx+0.3f)
    }

    @Test fun guardUsesTheActualViewportAspectAndFov() {
        val narrow=limit(0f,180f,width=600,height=1200,fov=75f)
        val wide=limit(0f,180f,width=1600,height=600,fov=75f)
        assertTrue(narrow.blocked)
        assertTrue(wide.blocked)
        assertTrue(abs(narrow.yaw)!=abs(wide.yaw))
    }

    @Test fun pitchMovementIsAlsoCheckedAgainstTheProjectedSeam() {
        val result=NativeSeamGuard.limit(
            currentYaw=130f,currentPitch=0f,
            candidateYaw=180f,candidatePitch=60f,
            viewportWidth=1200,viewportHeight=600,fovDegrees=75f,
            enabled=true,safeMarginPx=15f
        )
        assertTrue(result.blocked)
        assertTrue(result.resultDepthPx<=result.currentDepthPx+0.3f)
    }
}

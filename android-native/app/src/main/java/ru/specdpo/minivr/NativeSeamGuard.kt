package ru.specdpo.minivr

import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.sin
import kotlin.math.tan

/**
 * Screen-space guard for the equirectangular U=0/U=1 meridian.
 *
 * It follows the same rule as the web viewer: keep the projected seam within
 * [safeMarginPx] of the viewport edge. If the seam is already inside that
 * margin, allow only movement that carries it back toward the nearest edge.
 */
internal object NativeSeamGuard {
    data class Result(
        val yaw: Float,
        val pitch: Float,
        val blocked: Boolean,
        val reason: String,
        val currentDepthPx: Float = 0f,
        val resultDepthPx: Float = 0f
    )

    private const val EPSILON_PX = 0.25
    private const val MAX_PATH_STEPS = 180
    private const val SAMPLE_COUNT = 180

    fun limit(
        currentYaw: Float,
        currentPitch: Float,
        candidateYaw: Float,
        candidatePitch: Float,
        viewportWidth: Int,
        viewportHeight: Int,
        fovDegrees: Float,
        enabled: Boolean = true,
        safeMarginPx: Float = 15f
    ): Result {
        if (!enabled || viewportWidth <= 0 || viewportHeight <= 0 ||
            !fovDegrees.isFinite() || fovDegrees <= 0f || fovDegrees >= 179f
        ) {
            return Result(candidateYaw, candidatePitch, false, "disabled")
        }

        val width = viewportWidth.toDouble()
        val height = viewportHeight.toDouble()
        val aspect = width / height
        val tangent = tan(Math.toRadians((fovDegrees / 2f).toDouble()))
        if (!tangent.isFinite() || tangent <= 0.0 || !aspect.isFinite() || aspect <= 0.0) {
            return Result(candidateYaw, candidatePitch, false, "invalid-viewport")
        }

        fun depth(yaw: Float, pitch: Float): Double =
            seamPenetration(yaw.toDouble(), pitch.toDouble(), width, height, aspect, tangent)

        val currentDepth = depth(currentYaw, currentPitch)
        val threshold = safeMarginPx.coerceAtLeast(0f).toDouble()
        val deltaYaw = wrap(candidateYaw - currentYaw)
        val deltaPitch = candidatePitch - currentPitch
        val steps = ceil(max(abs(deltaYaw), abs(deltaPitch)) / 2.0)
            .toInt().coerceIn(1, MAX_PATH_STEPS)
        var previousT = 0.0
        var previousDepth = currentDepth

        for (i in 1..steps) {
            val t = i.toDouble() / steps
            val sampleYaw = currentYaw + deltaYaw * t.toFloat()
            val samplePitch = currentPitch + deltaPitch * t.toFloat()
            val sampleDepth = depth(sampleYaw, samplePitch)

            if (previousDepth > threshold + EPSILON_PX) {
                // When already in the viewport, only allow movement away from
                // the seam. Stop at the first point where it ceases moving out.
                // The projected seam can have a flat-depth plateau (for
                // example, a vertical seam whose center is limited by the
                // top/bottom edge). Allow equal-depth steps, but never let it
                // penetrate farther into the viewport.
                if (sampleDepth > previousDepth + EPSILON_PX) {
                    val safeYaw = currentYaw + deltaYaw * previousT.toFloat()
                    val safePitch = currentPitch + deltaPitch * previousT.toFloat()
                    return Result(
                        safeYaw, safePitch, true, "seam-not-moving-outward",
                        currentDepth.toFloat(), depth(safeYaw, safePitch).toFloat()
                    )
                }
            } else if (sampleDepth > threshold + EPSILON_PX) {
                // Find the last safe point before the seam enters the viewport.
                var low = previousT
                var high = t
                repeat(12) {
                    val middle = (low + high) * 0.5
                    val testYaw = currentYaw + deltaYaw * middle.toFloat()
                    val testPitch = currentPitch + deltaPitch * middle.toFloat()
                    if (depth(testYaw, testPitch) <= threshold + EPSILON_PX) low = middle
                    else high = middle
                }
                val safeYaw = currentYaw + deltaYaw * low.toFloat()
                val safePitch = currentPitch + deltaPitch * low.toFloat()
                return Result(
                    safeYaw, safePitch, true, "viewport-edge-margin",
                    currentDepth.toFloat(), depth(safeYaw, safePitch).toFloat()
                )
            }

            previousT = t
            previousDepth = sampleDepth
        }

        return Result(
            currentYaw + deltaYaw, candidatePitch, false,
            if (currentDepth > threshold + EPSILON_PX) "moving-seam-outward" else "clear",
            currentDepth.toFloat(), previousDepth.toFloat()
        )
    }

    /** Maximum distance of any visible seam sample from the nearest viewport edge. */
    private fun seamPenetration(
        yawDegrees: Double,
        pitchDegrees: Double,
        width: Double,
        height: Double,
        aspect: Double,
        tangent: Double
    ): Double {
        val yaw = Math.toRadians(yawDegrees)
        val pitch = Math.toRadians(pitchDegrees)
        val cy = cos(yaw)
        val sy = sin(yaw)
        val cp = cos(pitch)
        val sp = sin(pitch)
        var penetration = 0.0

        // In the shader, U=0/1 is longitude +/-PI: the meridian (-X, Y, 0).
        // Project its complete vertical arc through the same camera basis used
        // by NativePanoramaShader, then measure its penetration into the image.
        for (i in 0 until SAMPLE_COUNT) {
            val latitude = Math.toRadians(-89.5 + i.toDouble())
            val cLat = cos(latitude)
            val sLat = sin(latitude)
            val seamX = -cLat
            val seamY = sLat

            val forward = seamX * cp * cy + seamY * sp
            if (forward <= 1e-8) continue

            val right = seamX * -sy
            val up = seamX * -sp * cy + seamY * cp
            val ndcX = right / (forward * tangent * aspect)
            val ndcY = up / (forward * tangent)
            if (!ndcX.isFinite() || !ndcY.isFinite() ||
                ndcX < -1.0 || ndcX > 1.0 || ndcY < -1.0 || ndcY > 1.0
            ) continue

            val x = (ndcX + 1.0) * 0.5 * width
            val y = (1.0 - ndcY) * 0.5 * height
            penetration = max(penetration, minOf(x, width - x, y, height - y))
        }
        return penetration
    }

    private fun wrap(degrees: Float): Float = ((degrees + 540f) % 360f) - 180f
}

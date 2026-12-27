package ru.specdpo.minivr

import kotlin.math.atan2
import kotlin.math.hypot

/** Converts Android device motion to MiniVR camera angles, independently of display rotation. */
internal object NativeViewOrientation {
    data class GyroAngles(val heading: Float, val elevation: Float)
    data class ViewDelta(val yaw: Float, val pitch: Float)

    /** Positive screen Y is a downward drag: move the panorama down with the finger. */
    fun dragPitchDelta(deltaY: Float): Float = deltaY * .18f

    /**
     * Android's 3x3 rotation vector matrix transforms device coordinates into
     * a gravity-aligned world frame (game rotation has an arbitrary heading).
     * The view through the back of the phone
     * points along device -Z; this axis is invariant under portrait/landscape roll.
     * Unlike getOrientation()[1], elevation stays continuous when held upright.
     */
    fun fromRotationMatrix(matrix: FloatArray): GyroAngles? {
        require(matrix.size >= 9)
        val east = -matrix[2].toDouble()
        val north = -matrix[5].toDouble()
        val up = -matrix[8].toDouble()
        val horizontal = hypot(east, north)
        if (!horizontal.isFinite() || horizontal < 0.00001 || !up.isFinite()) return null
        return GyroAngles(
            Math.toDegrees(atan2(north, east)).toFloat(),
            Math.toDegrees(atan2(up, horizontal)).toFloat()
        )
    }

    /** A rightward device pan increases renderer yaw; tilting up increases pitch. */
    fun relativeView(start: GyroAngles, current: GyroAngles): ViewDelta = ViewDelta(
        -wrap(current.heading - start.heading),
        current.elevation - start.elevation
    )


    /** Smoothly interpolate camera yaw along the shortest route across the 360° seam. */
    fun interpolateYaw(from:Float,to:Float,fraction:Float):Float{
        val t=fraction.coerceIn(0f,1f)
        val eased=t*t*(3f-2f*t)
        return from+wrap(to-from)*eased
    }

    /** Smoothstep interpolation for pitch, zoom and other linear camera values. */
    fun interpolateLinear(from:Float,to:Float,fraction:Float):Float{
        val t=fraction.coerceIn(0f,1f)
        val eased=t*t*(3f-2f*t)
        return from+(to-from)*eased
    }

    /** Legacy smoothing for Android TV only; phone tracking uses raw fused rotation. */
    fun smooth(previous: GyroAngles, current: GyroAngles, seconds: Float): GyroAngles {
        val alpha = (1.0 - kotlin.math.exp(-seconds.coerceIn(0f, .1f).toDouble() / .065)).toFloat()
        return GyroAngles(wrap(previous.heading + wrap(current.heading - previous.heading) * alpha),
            previous.elevation + (current.elevation - previous.elevation) * alpha)
    }

    data class RotationStep(val yaw: Float, val direction: Int)

    /** The equirectangular seam is at +/-180 degrees, including mirrored images. */
    fun rotate(yaw: Float, direction: Int, distance: Float, hideSeam: Boolean, imageWidth: Int): RotationStep {
        val angle = wrap(yaw)
        if (!hideSeam) return RotationStep(wrap(angle + direction * distance), direction)
        val limit = 180f - (15f * 360f / imageWidth.coerceAtLeast(64)).coerceIn(0.1f, 45f)
        val next = angle.coerceIn(-limit, limit) + direction * distance
        return when {
            next >= limit -> RotationStep(limit, -1)
            next <= -limit -> RotationStep(-limit, 1)
            else -> RotationStep(next, direction)
        }
    }

    private fun wrap(degrees: Float): Float = ((degrees % 360f + 540f) % 360f) - 180f
}

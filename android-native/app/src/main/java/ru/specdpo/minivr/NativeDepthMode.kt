package ru.specdpo.minivr

/** Keep ordinary spherical parallax independent of stereo depth preferences. */
enum class NativeDepthMode {
    OFF, SHELLS, RAY_MARCH;
    companion object {
        fun select(stereo: Boolean, rayEnabled: Boolean, raySupported: Boolean,
                   hasMonoDepth: Boolean, parallaxEnabled: Boolean, vrEnabled: Boolean,
                   parallaxStrength: Float): NativeDepthMode {
            if (!hasMonoDepth) return OFF
            if (stereo && rayEnabled) return if (vrEnabled && raySupported) RAY_MARCH else OFF
            return if (parallaxEnabled && parallaxStrength > 0f) SHELLS else OFF
        }
    }
}

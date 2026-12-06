package ru.specdpo.minivr

/** Same raw grayscale threshold convention as the web editor. */
object NativeDepthBands {
    fun thresholds(saved: IntArray, groups: Int, sky: Boolean, histogram: IntArray): IntArray {
        val count=groups.coerceIn(2,12)
        if(saved.size==count-1 && saved.indices.all { saved[it] in 1..254 && (it==0 || saved[it]>saved[it-1]) } && (!sky || saved[0]==1)) return saved.copyOf()
        val result=ArrayList<Int>()
        val start=if(sky) 1 else 0
        if(sky)result.add(1)
        val bands=count-start
        val total=(start..255).sumOf { histogram[it].toLong() }
        var cumulative=0L
        var j=start
        for(k in 1 until bands){
            val target=total.toDouble()*k/bands
            while(j<255 && cumulative+histogram[j]<target){cumulative+=histogram[j];j++}
            val candidate=if(total>0) j+1 else kotlin.math.round(start+(255-start).toDouble()*k/bands).toInt()
            result.add(maxOf((result.lastOrNull()?:0)+1,minOf(254-(bands-1-k),candidate)))
        }
        return result.toIntArray()
    }
    fun owner(value: Int, thresholds: IntArray): Int = thresholds.count { value>=it }
    /** RGB lookup: band lower bound, upper bound, band index (0..11). */
    fun lookup(thresholds: IntArray): IntArray {
        val edges=intArrayOf(0,*thresholds,256)
        return IntArray(256){v->
            val band=owner(v,thresholds)
            (0xff shl 24) or (edges[band] shl 16) or ((edges[band+1]-1) shl 8) or band
        }
    }
}

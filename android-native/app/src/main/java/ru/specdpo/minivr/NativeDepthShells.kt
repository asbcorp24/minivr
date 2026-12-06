package ru.specdpo.minivr

/** Discrete depth shells, with a compact ownership and hidden-background atlas. */
object NativeDepthShells {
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
    fun centers(thresholds: IntArray): FloatArray {
        val edges=intArrayOf(0,*thresholds,256)
        return FloatArray(12){i->if(i<edges.size-1)(edges[i]+edges[i+1]-1)/510f else 0f}
    }
    /** Each pixel keeps its original band and the closest farther donor.
     * Donor coordinates are encoded as signed offsets, limited to 31 pixels.
     * Longitude wraps; latitude clamps. No foreground pixel is used as a donor
     * for its own hidden background. RGBA alpha stays opaque (no premultiplication).
     */
    fun ownershipAtlas(depth: IntArray,w:Int,h:Int,thresholds:IntArray,radius:Int=24):IntArray {
        require(w>0&&h>0&&depth.size==w*h)
        val n=w*h
        val owners=IntArray(n){owner(depth[it],thresholds)}
        val donor=IntArray(n){-1}
        val distance=IntArray(n){Int.MAX_VALUE}
        val queue=IntArray(n)
        var head=0;var tail=0
        fun neighbors(i:Int,visit:(Int)->Unit){
            val x=i%w;val y=i/w
            visit(y*w+(x+w-1)%w);visit(y*w+(x+1)%w)
            if(y>0)visit(i-w);if(y<h-1)visit(i+w)
        }
        for(i in 0 until n){
            var best=-1
            neighbors(i){j->if(owners[j]<owners[i]&&(best<0||owners[j]>owners[best]))best=j}
            if(best>=0){donor[i]=best;distance[i]=1;queue[tail++]=i}
        }
        while(head<tail){
            val i=queue[head++];val src=donor[i]
            if(distance[i]>=radius.coerceIn(1,31))continue
            neighbors(i){j->
                if(donor[j]<0&&owners[j]>=owners[i]&&owners[j]>owners[src]){
                    donor[j]=src;distance[j]=distance[i]+1;queue[tail++]=j
                }
            }
        }
        return IntArray(n){i->
            val src=donor[i]
            var dx=0;var dy=0;var background=15
            if(src>=0){
                dx=src%w-i%w
                if(dx>w/2)dx-=w
                if(dx< -w/2)dx+=w
                dy=src/w-i/w
                background=owners[src]
            }
            (0xff shl 24) or ((owners[i]*16+background) shl 16) or ((dx+128) shl 8) or (dy+128)
        }
    }
}

package ru.specdpo.minivr

/** Starting points, NOT manufacturer Cardboard calibration.
 * Model names: https://www.shinecon.com/news/vr-shinecon-qr-codes-g10-g04-g05-g06-g07-serie-85032053.html
 * Nominal IPD/focal length: https://www.shinecon.com/vr-glasses/hot-sales-shinecon-vr-headsets.html
 * Focal length is only a starting estimate for screen-to-lens distance.
 * Published total FOV is not a verified vertical FOV. Use conservative vertical
 * estimates and zero radial distortion until the user calibrates their own phone.
 * Physical lens centering and screen distance are enabled by default.
 */
object ShineconProfiles {
    private fun group(models:String,distance:Float,fov:Float)=models.split(" ").map{
        CardboardProfile("Shinecon "+it,lensMm=62f,screenMm=distance,fov=fov,physical=true)
    }
    val all:List<CardboardProfile> = (
        group("G01 G02 G02ED G02EF",51f,85f)+
        group("G03B G03D",49f,85f)+
        group("G04 G04A G04C G04E G04EA G04BS G04DA G04DB G04DBS G04DEA",49f,80f)+
        group("G05 G05A",45f,75f)+
        group("G06 G06E",49f,80f)+
        group("G07 G07C G07E",49f,85f)+
        group("G10 G10B G12",45f,75f)+
        group("G13",45f,75f)+
        group("E03D E05 S1",49f,85f)+
        group("Y001",49f,80f)
    ).sortedBy{it.name}
}

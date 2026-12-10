package ru.specdpo.minivr

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Bundle
import android.view.Gravity
import android.widget.Button
import android.widget.FrameLayout
import android.widget.Toast
import com.journeyapps.barcodescanner.BarcodeCallback
import com.journeyapps.barcodescanner.BarcodeResult
import com.journeyapps.barcodescanner.CameraPreview
import com.journeyapps.barcodescanner.DecoratedBarcodeView
import com.journeyapps.barcodescanner.DefaultDecoderFactory
import com.google.zxing.BarcodeFormat

/** Isolate the camera preview from the panorama GL surface and use the app's platform theme. */
class CardboardQrActivity : Activity() {
    companion object {
        const val RESULT_QR="cardboard_qr"
        private const val CAMERA_PERMISSION=741
    }
    private var scanner:DecoratedBarcodeView?=null
    private var resumed=false
    private var completed=false

    override fun onCreate(savedInstanceState:Bundle?) {
        super.onCreate(savedInstanceState)
        setResult(RESULT_CANCELED)
        if(!packageManager.hasSystemFeature(PackageManager.FEATURE_CAMERA_ANY)){
            fail("Камера недоступна. Вставьте ссылку QR вручную.");return
        }
        try {
            val preview=DecoratedBarcodeView(this)
            scanner=preview
            preview.barcodeView.decoderFactory=DefaultDecoderFactory(listOf(BarcodeFormat.QR_CODE))
            preview.setStatusText("Наведите камеру на QR-код VR-очков")
            preview.barcodeView.addStateListener(object:CameraPreview.StateListener {
                override fun previewSized(){}
                override fun previewStarted(){}
                override fun previewStopped(){}
                override fun cameraClosed(){}
                override fun cameraError(error:Exception){runOnUiThread{fail("Не удалось открыть камеру. Проверьте разрешение и другие приложения.",error)}}
            })
            preview.decodeSingle(object:BarcodeCallback{
                override fun barcodeResult(result:BarcodeResult){
                    if(completed||isFinishing)return
                    completed=true
                    setResult(RESULT_OK,Intent().putExtra(RESULT_QR,result.text))
                    finish()
                }
            })
            val root=FrameLayout(this)
            root.addView(preview,FrameLayout.LayoutParams(-1,-1))
            val cancel=Button(this).apply{text="Отмена";setOnClickListener{finish()}}
            root.addView(cancel,FrameLayout.LayoutParams(-2,-2,Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply{bottomMargin=(24*resources.displayMetrics.density).toInt()})
            setContentView(root)
            if(checkSelfPermission(Manifest.permission.CAMERA)!=PackageManager.PERMISSION_GRANTED)
                requestPermissions(arrayOf(Manifest.permission.CAMERA),CAMERA_PERMISSION)
        }catch(error:Exception){fail("Не удалось запустить QR-сканер.",error)}
    }
    private fun startCamera(){
        if(!resumed||isFinishing||completed||checkSelfPermission(Manifest.permission.CAMERA)!=PackageManager.PERMISSION_GRANTED)return
        try{scanner?.resume()}catch(error:Exception){fail("Не удалось запустить камеру.",error)}
    }
    override fun onResume(){super.onResume();resumed=true;startCamera()}
    override fun onPause(){
        resumed=false
        try{scanner?.pause()}catch(error:Exception){android.util.Log.w("MiniVR","QR pause",error)}
        super.onPause()
    }
    override fun onRequestPermissionsResult(requestCode:Int,permissions:Array<out String>,grantResults:IntArray){
        super.onRequestPermissionsResult(requestCode,permissions,grantResults)
        if(requestCode!=CAMERA_PERMISSION)return
        if(grantResults.firstOrNull()==PackageManager.PERMISSION_GRANTED)startCamera()
        else fail("Разрешите доступ к камере в настройках Android или вставьте ссылку QR вручную.")
    }
    private fun fail(message:String,error:Exception?=null){
        if(completed||isFinishing)return
        completed=true
        if(error!=null)android.util.Log.e("MiniVR","QR scanner",error)
        Toast.makeText(this,message,Toast.LENGTH_LONG).show()
        finish()
    }
}

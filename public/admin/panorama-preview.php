<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
if(empty($_SESSION['admin'])){http_response_code(401);exit;}
session_write_close();
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/panorama-thumbnails.php';
$id=(int)($_GET['id']??0);
$q=db()->prepare('SELECT image FROM panoramas WHERE id=?');$q->execute([$id]);$url=$q->fetchColumn();
if(!is_string($url)||!preg_match('~^/uploads/([a-zA-Z0-9_-]+\\.(jpg|jpeg|png|webp))$~iD',$url,$m)){http_response_code(404);exit;}
$source=UPLOAD_DIR.'/'.$m[1];
if(!is_file($source)||is_link($source)){http_response_code(404);exit;}
$size=@getimagesize($source);
if(!$size){http_response_code(415);exit;}
$width=min(2048,$size[0]);$height=max(1,(int)round($width*$size[1]/$size[0]));
// Also cap portrait and stereo preview height.
if($height>2048){$width=max(1,(int)round($width*2048/$height));$height=2048;}
$dir=dirname(DB_PATH).'/editor-previews';
$key=hash('sha256',$url.'|'.filemtime($source).'|'.filesize($source).'|2048-v1');
$cache=$dir.'/'.$key.'.jpg';
header('Cache-Control: private, max-age=3600');
header('X-Content-Type-Options: nosniff');
if(!is_file($cache)){
    try{
        if(!is_dir($dir)&&!mkdir($dir,0770,true)&&!is_dir($dir))throw new RuntimeException('cache directory');
        if(!class_exists('Imagick'))throw new RuntimeException('Imagick unavailable');
        $im=new Imagick($source);$im->setIteratorIndex(0);
        $im->thumbnailImage($width,$height,true);$im->setImageFormat('jpeg');$im->setImageCompressionQuality(84);$im->stripImage();
        $tmp=$cache.'.'.bin2hex(random_bytes(6)).'.tmp';
        try{$im->writeImage($tmp);if(!rename($tmp,$cache))throw new RuntimeException('cache rename');}finally{if(is_file($tmp))@unlink($tmp);$im->clear();}
    }catch(Throwable $e){
        // Never silently transfer the full-size original if a preview cannot be produced.
        $thumb=panoramaThumbnailPath($url,'card');
        if($thumb&&is_file($thumb)&&!is_link($thumb)){header('Content-Type: image/webp');readfile($thumb);exit;}
        if(max($size[0],$size[1])<=2048){header('Content-Type: '.$size['mime']);readfile($source);exit;}
        http_response_code(503);exit('Preview unavailable; enable Imagick or generate thumbnails.');
    }
}
header('Content-Type: image/jpeg');header('Content-Length: '.filesize($cache));readfile($cache);

<?php
declare(strict_types=1);
session_start();
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/tiles.php';
require_once __DIR__.'/../../src/panorama-cleanup.php';
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: no-store');
$newPath=null;$newUrl=null;$tileDir=null;$committed=false;
try {
    if(!($_SESSION['admin']??false)) throw new RuntimeException('Требуется вход администратора.');
    if($_SERVER['REQUEST_METHOD']!=='POST') throw new RuntimeException('Метод не поддерживается.');
    $token=(string)($_SESSION['panorama_save_csrf']??'');
    if($token===''||!hash_equals($token,(string)($_POST['csrf_token']??''))) throw new RuntimeException('Сессия устарела.');
    $id=(int)($_POST['id']??0);
    $db=db();$q=$db->prepare('SELECT * FROM panoramas WHERE id=?');$q->execute([$id]);$p=$q->fetch();
    if(!$p||($p['projection']??'360')==='flat') throw new RuntimeException('Панорама не найдена.');
    if(!extension_loaded('imagick')) throw new RuntimeException('Требуется PHP Imagick.');
    $url=(string)$p['image'];$name=panoramaManagedImageName($url);
    if($name===null) throw new RuntimeException('Неуправляемый файл.');
    $source=UPLOAD_DIR.'/'.$name;
    if(!is_file($source)||is_link($source)) throw new RuntimeException('Исходный файл не найден.');
    $im=new Imagick($source);
    try {
        $im->setIteratorIndex(0);$w=$im->getImageWidth();$h=$im->getImageHeight();
        if($w%2||$h%2||$w<4||$h<4) throw new RuntimeException('Размеры должны быть чётными и не менее 4 пикселей.');
        $nw=intdiv($w,2);$nh=intdiv($h,2);
        $stereo=$p['stereo']??'mono';
        if(($stereo==='sbs'&&$nw%2)||($stereo==='tb'&&$nh%2)) throw new RuntimeException('Нельзя уменьшить без нарушения границы стереопары.');
        if($stereo==='sbs'||$stereo==='tb'){
            $ew=$stereo==='sbs'?intdiv($w,2):$w;$eh=$stereo==='tb'?intdiv($h,2):$h;
            $combined=new Imagick();
            try{
                $combined->newImage($nw,$nh,new ImagickPixel('transparent'));
                for($i=0;$i<2;$i++){
                    $eye=clone $im;
                    try{$eye->cropImage($ew,$eh,$stereo==='sbs'?$i*$ew:0,$stereo==='tb'?$i*$eh:0);$eye->setImagePage(0,0,0,0);$eye->resizeImage(intdiv($ew,2),intdiv($eh,2),Imagick::FILTER_LANCZOS,1);$combined->compositeImage($eye,Imagick::COMPOSITE_OVER,$stereo==='sbs'?$i*intdiv($ew,2):0,$stereo==='tb'?$i*intdiv($eh,2):0);}finally{$eye->clear();}
                }
                $im->clear();$im=clone $combined;
            }finally{$combined->clear();}
        }else{$im->resizeImage($nw,$nh,Imagick::FILTER_LANCZOS,1);}
        $newName=bin2hex(random_bytes(10)).'.webp';$newPath=UPLOAD_DIR.'/'.$newName;$newUrl='/uploads/'.$newName;
        $im->setImageFormat('webp');$im->setImageCompressionQuality(92);
        if(!$im->writeImage($newPath))throw new RuntimeException('Ошибка записи изображения.');
    }finally{$im->clear();}
    if(!panoramaCreateThumbnails($newUrl))throw new RuntimeException('Ошибка создания миниатюр.');
    $tileDir=__DIR__.'/../tiles/'.pathinfo($newName,PATHINFO_FILENAME);
    if(($p['projection']??'360')==='360'&&$stereo==='mono'&&$nw>=2048&&abs($nw/$nh-2)<=.03&&!buildPanoramaTiles($newPath,$tileDir))throw new RuntimeException('Ошибка создания тайлов.');
    // Keep a private backup outside the public upload directory and orphan cleanup.
    $backupDir=dirname(DB_PATH).'/panorama-resize-backups';
    if(!is_dir($backupDir)&&!mkdir($backupDir,0700,true)&&!is_dir($backupDir))throw new RuntimeException('Ошибка создания резервной папки.');
    $backup=$backupDir.'/'.$id.'-'.$name;
    if(!is_file($backup)){
        $tmp=$backup.'.'.bin2hex(random_bytes(6)).'.tmp';
        if(!copy($source,$tmp)||!rename($tmp,$backup)){@unlink($tmp);throw new RuntimeException('Ошибка резервного копирования.');}
        @chmod($backup,0600);
    }
    $preview=panoramaThumbnailUrl($newUrl,'card');
    $up=$db->prepare('UPDATE panoramas SET image=?,preview=? WHERE id=? AND image=?');
    $up->execute([$newUrl,$preview,$id,$url]);
    if($up->rowCount()!==1)throw new RuntimeException('Панорама изменилась. Обновите страницу.');
    $committed=true;
    panoramaRemoveUnreferenced($db,$url);
    echo json_encode(['ok'=>true,'message'=>"Разрешение уменьшено: ${w}×${h} → ${nw}×${nh}. Оригинал сохранён в резервной папке."],JSON_UNESCAPED_UNICODE);
}catch(Throwable $e){
    if(!$committed){if($newPath)@unlink($newPath);if($newUrl)panoramaRemoveThumbnails($newUrl);if($tileDir)panoramaRemoveTileTree($tileDir);}
    http_response_code(422);echo json_encode(['ok'=>false,'error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);
}

<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';
authStart();authRequire(['admin']);
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/upload.php';

try{
    $id=filter_input(INPUT_GET,'id',FILTER_VALIDATE_INT);
    if(!$id||$id<1)throw new RuntimeException('Некорректный ID панорамы.');
    $db=db();$q=$db->prepare("SELECT title,image,projection,stereo FROM panoramas WHERE id=?");$q->execute([$id]);$p=$q->fetch();
    if(!$p||($p['projection']??'')!=='360'||($p['stereo']??'mono')!=='mono')throw new RuntimeException('Доступны только моно-панорамы 360°.');
    if(!extension_loaded('imagick'))throw new RuntimeException('На сервере не установлен PHP Imagick.');
    $name=basename((string)$p['image']);
    if(!preg_match('~^[a-zA-Z0-9_-]+\.(?:jpg|jpeg|png|webp)$~iD',$name))throw new RuntimeException('Недопустимый файл панорамы.');
    $source=UPLOAD_DIR.'/'.$name;
    if(!is_file($source)||is_link($source)||!is_readable($source))throw new RuntimeException('Оригинальный файл не найден.');
    $im=new Imagick($source);
    try{
        if($im->getNumberImages()!==1)throw new RuntimeException('Поддерживаются одиночные изображения панорам.');
        $im->setIteratorIndex(0);$w=$im->getImageWidth();$h=$im->getImageHeight();
        if($w<2||$h<1||abs(($w/$h)-2.0)>0.05)throw new RuntimeException('Изображение не соответствует эквиректангуларному формату 2:1.');
        $im->rollImage((int)floor($w/2),0);
        $format=strtolower($im->getImageFormat());
        $mime=['jpeg'=>'image/jpeg','jpg'=>'image/jpeg','png'=>'image/png','webp'=>'image/webp'][$format]??'application/octet-stream';
        $ext=$format==='jpeg'?'jpg':$format;
        $im->setImagePage(0,0,0,0);
        $bytes=$im->getImageBlob();
    }finally{$im->clear();}
    $safe=preg_replace('~[^a-zA-Z0-9_-]+~','-',(string)$p['title'])?:'panorama';
    header('Content-Type: '.$mime);
    header('Content-Disposition: attachment; filename="'.$safe.'-seam-center.'.$ext.'"');
    header('Content-Length: '.strlen($bytes));
    header('X-Content-Type-Options: nosniff');
    header('Cache-Control: private, no-store');
    echo $bytes;
}catch(Throwable $e){
    http_response_code(422);
    header('Content-Type: text/plain; charset=utf-8');
    echo $e->getMessage();
}

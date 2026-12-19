<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';
authStart();
authRequire(['admin']);
header('Content-Type: application/json; charset=utf-8');
try {
 if($_SERVER['REQUEST_METHOD']!=='POST')throw new RuntimeException('Требуется POST.');
 authCheckCsrf();
 $f=$_FILES['audio']??null;
 if(!$f||($f['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_OK||($f['size']??0)<1||$f['size']>20*1024*1024)throw new RuntimeException('Выберите аудиофайл размером до 20 МБ.');
 $ext=strtolower(pathinfo((string)$f['name'],PATHINFO_EXTENSION));
 $allowed=[
  'mp3'=>['audio/mpeg','audio/mp3','application/octet-stream'],
  'ogg'=>['audio/ogg','application/ogg','application/octet-stream'],
  'wav'=>['audio/wav','audio/x-wav','audio/wave','audio/vnd.wave','application/octet-stream'],
  'm4a'=>['audio/mp4','audio/x-m4a','application/octet-stream']
 ];
 if(!isset($allowed[$ext]))throw new RuntimeException('Допустимы MP3, OGG, WAV и M4A.');
 $mime=(new finfo(FILEINFO_MIME_TYPE))->file($f['tmp_name']);
 if(!in_array($mime,$allowed[$ext],true))throw new RuntimeException('Содержимое файла не соответствует аудиоформату.');
 $dir=__DIR__.'/../uploads/education-audio';
 if(!is_dir($dir)&&!mkdir($dir,0755,true)&&!is_dir($dir))throw new RuntimeException('Не удалось создать каталог аудио.');
 $name=bin2hex(random_bytes(16)).'.'.$ext;
 if(!move_uploaded_file($f['tmp_name'],$dir.'/'.$name))throw new RuntimeException('Не удалось сохранить аудиофайл.');
 echo json_encode(['ok'=>true,'url'=>'/uploads/education-audio/'.$name],JSON_UNESCAPED_UNICODE|JSON_THROW_ON_ERROR);
}catch(Throwable $e){
 http_response_code(400);
 echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);
}

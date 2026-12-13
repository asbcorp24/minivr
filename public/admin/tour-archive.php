<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/tour-archive.php';
if(empty($_SESSION['admin'])){http_response_code(403);exit('Доступ запрещён');}
if($_SERVER['REQUEST_METHOD']!=='POST'){http_response_code(405);exit;}
if(empty($_SESSION['tour_builder_csrf'])||!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??''))){http_response_code(403);exit('Неверный защитный токен');}
session_write_close();
@set_time_limit(0);
$tmp=null;
try{
 if(!class_exists('ZipArchive'))throw new RuntimeException('На сервере требуется расширение PHP zip.');
 $action=$_POST['action']??'';
 if($action==='export'){
  $id=(int)($_POST['tour_id']??0);
  $tmp=tempnam(sys_get_temp_dir(),'minivr-tour-');if($tmp===false)throw new RuntimeException('Нет временного каталога.');
  taExport(db(),$id,__DIR__.'/..',$tmp);
  header('Content-Type: application/zip');
  header('Content-Disposition: attachment; filename="minivr-tour-'.$id.'.zip"');
  header('Content-Length: '.filesize($tmp));
  header('Cache-Control: no-store');
  readfile($tmp);
 }elseif($action==='import'){
  $file=$_FILES['archive']??[];
  if(($file['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_OK||!is_uploaded_file($file['tmp_name']))throw new RuntimeException('ZIP не загружен. Проверьте upload_max_filesize и post_max_size.');
  $id=taImport(db(),$file['tmp_name'],__DIR__.'/..');
  header('Location: /admin/tours.php?edit='.$id.'&archive_imported=1',true,303);
 }else throw new RuntimeException('Неизвестное действие.');
}catch(Throwable $e){
 error_log('MiniVR tour archive: '.$e->getMessage());
 http_response_code(400);header('Content-Type: text/html; charset=utf-8');
 echo '<p>'.htmlspecialchars($e instanceof PDOException?'Ошибка базы данных. Проверьте журнал PHP.':$e->getMessage(),ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8').'</p><a href="/admin/tours.php">Вернуться к экскурсиям</a>';
}finally{if(is_string($tmp))@unlink($tmp);}

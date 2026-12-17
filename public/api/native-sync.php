<?php
declare(strict_types=1);
// Read-only replication endpoint. Requires a private synchronization token.
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/native-sync-tokens.php';
require_once __DIR__.'/../../src/tour-categories.php';
ini_set('display_errors','0');
header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');
function syncFail(int $status):void {http_response_code($status);exit;}
$token=$_SERVER['HTTP_X_MINIVR_SYNC_TOKEN']??'';
if(($_SERVER['REQUEST_METHOD']??'')!=='GET')syncFail(405);
try{if(!nativeSyncValid($token))syncFail(403);}catch(Throwable $e){error_log('MiniVR sync token store unavailable');syncFail(503);}
set_time_limit(0);
function emitSync(array $row):void {echo json_encode($row,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR)."\n";}
$action=$_GET['action']??'';
$root=realpath(__DIR__.'/..');
// Group each panorama tile tree separately; upload files are batched by path.
function syncMediaGroups(string $root,?string $only=null):array {
 $groups=[];
 foreach(['uploads','tiles'] as $folder){
  if($only!==null&&str_starts_with($only,'tiles/')&&$folder!=='tiles')continue;
  $dir=$root.'/'.($only!==null&&str_starts_with($only,'tiles/')?$only:$folder);if(!is_dir($dir)||is_link($dir))continue;
  $it=new RecursiveIteratorIterator(new RecursiveDirectoryIterator($dir,FilesystemIterator::SKIP_DOTS));
  foreach($it as $f){
   if(!$f->isFile()||$f->isLink())continue;
   $rel=substr($f->getPathname(),strlen($root)+1);
   if(preg_match('~(?:^|/)\\.[^/]+|\\.php[0-9]*$|\\.phtml$|\\.phar$~i',$rel))continue;
   $parts=explode('/',$rel);
   $key=$folder==='tiles'&&count($parts)>2&&preg_match('/^[a-zA-Z0-9_.-]+$/D',$parts[1])?'tiles/'.$parts[1]:'uploads/'.substr(hash('sha256',$rel),0,2);
   if($only!==null&&$key!==$only)continue;
   $groups[$key][]=['path'=>$rel,'size'=>$f->getSize(),'mtime'=>$f->getMTime()];
  }
 }
 ksort($groups);
 foreach($groups as &$files)usort($files,static fn($a,$b)=>strcmp($a['path'],$b['path']));unset($files);
 return $groups;
}
function syncArchiveVersion(array $files):string{return hash('sha256',json_encode($files,JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR));}
try{
 if($action==='archives'){
  header('Content-Type: application/x-ndjson');emitSync(['type'=>'header','version'=>1]);
  foreach(syncMediaGroups($root) as $key=>$files)emitSync(['type'=>'archive','key'=>$key,'version'=>syncArchiveVersion($files),'files'=>$files]);
  emitSync(['type'=>'end']);exit;
 }
 if($action==='archive'){
  if(!class_exists('ZipArchive'))syncFail(501);
  $key=$_GET['key']??'';$version=$_GET['version']??'';
  if(!is_string($key)||!is_string($version)||!preg_match('~^(tiles/[a-zA-Z0-9_.-]+|uploads/[a-f0-9]{2})$~D',$key))syncFail(400);
  // Scan only the selected tile tree; upload batches share the uploads directory.
  $groups=syncMediaGroups($root,$key);$files=$groups[$key]??null;
  if(!$files||!hash_equals(syncArchiveVersion($files),$version))syncFail(409);
  $tmp=tempnam(sys_get_temp_dir(),'minivr-zip-');if($tmp===false)syncFail(500);
  // PHP may terminate on client disconnect without running finally.
  // Register cleanup before building the archive.
  register_shutdown_function(static function()use($tmp){if(is_file($tmp))@unlink($tmp);});
  ignore_user_abort(true);
  $stream=null;
  try{
   $zip=new ZipArchive();if($zip->open($tmp,ZipArchive::OVERWRITE)!==true)throw new RuntimeException('ZIP open');
   foreach($files as $f){
    $rel=$f['path'];$p=realpath($root.'/'.$rel);
    if($p!==$root.'/'.$rel||!is_file($p)||is_link($p)||filesize($p)!==$f['size']||filemtime($p)!==$f['mtime'])throw new RuntimeException('Media changed');
    if(!$zip->addFile($p,$rel)||!$zip->setCompressionName($rel,ZipArchive::CM_STORE))throw new RuntimeException('ZIP add');
   }
   if(!$zip->close())throw new RuntimeException('ZIP close');
   foreach($files as $f){$p=$root.'/'.$f['path'];clearstatcache(true,$p);if(!is_file($p)||filesize($p)!==$f['size']||filemtime($p)!==$f['mtime'])throw new RuntimeException('Media changed');}
   $stream=fopen($tmp,'rb');if(!$stream)throw new RuntimeException('ZIP read');
   $stat=fstat($stream);if($stat===false)throw new RuntimeException('ZIP stat');
   // On Linux, unlink the name before transmitting; the open descriptor
   // keeps the bytes alive until closed, even if the worker is killed.
   if(!@unlink($tmp))error_log('MiniVR sync: temporary ZIP unlink deferred');
   header('Content-Type: application/zip');header('Content-Length: '.$stat['size']);header('X-MiniVR-Archive-Version: '.$version);
   while(!feof($stream)){
    $chunk=fread($stream,1024*1024);if($chunk===false)throw new RuntimeException('ZIP stream read');
    echo $chunk;flush();
    if(connection_aborted())break;
   }
  }finally{if(is_resource($stream))fclose($stream);if(is_file($tmp))@unlink($tmp);}
  exit;
 }
 if($action==='database'){
  $db=db();tourCategoryEnsureSchema($db);$mysql=dbIsMysql($db);
  if($mysql){$db->exec('SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ');$db->exec('START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY');}else{$db->beginTransaction();}
  $tables=$mysql?$db->query('SHOW TABLES')->fetchAll(PDO::FETCH_COLUMN):$db->query("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")->fetchAll(PDO::FETCH_COLUMN);
  header('Content-Type: application/x-ndjson');
  emitSync(['type'=>'header','version'=>1]);
  foreach($tables as $table){
   if(!preg_match('/^[a-zA-Z_][a-zA-Z0-9_]*$/D',$table))throw new RuntimeException('Unsupported table name');
   // Do not replicate active credentials, rate limits or temporary classroom state.
   if(in_array($table,['student_tokens','native_sessions','auth_attempts','classroom_presence','classroom_voice','group_lessons','push_subscriptions','embed_links'],true))continue;
   $cols=$mysql?$db->query('SHOW COLUMNS FROM '.$table)->fetchAll(PDO::FETCH_COLUMN):array_column($db->query('PRAGMA table_info('.$table.')')->fetchAll(PDO::FETCH_ASSOC),'name');
   emitSync(['type'=>'table','name'=>$table,'columns'=>$cols]);
   if($mysql)$db->setAttribute(PDO::MYSQL_ATTR_USE_BUFFERED_QUERY,false);
   $q=$db->query('SELECT * FROM '.$table);$n=0;
   while($row=$q->fetch(PDO::FETCH_ASSOC)){
    foreach($row as $k=>$v)if(is_string($v)&&!preg_match('//u',$v))$row[$k]=['base64'=>base64_encode($v)];
    emitSync(['type'=>'row','data'=>$row]);$n++;
   }
   $q->closeCursor();if($mysql)$db->setAttribute(PDO::MYSQL_ATTR_USE_BUFFERED_QUERY,true);
   emitSync(['type'=>'end_table','count'=>$n]);
  }
  if($mysql)$db->exec('ROLLBACK');else $db->rollBack();
  emitSync(['type'=>'end']);exit;
 }
 if($action==='manifest'){
  header('Content-Type: application/x-ndjson');emitSync(['type'=>'header','version'=>1]);
  foreach(['uploads','tiles'] as $folder){
   $dir=$root.'/'.$folder;if(!is_dir($dir)||is_link($dir))continue;
   $it=new RecursiveIteratorIterator(new RecursiveDirectoryIterator($dir,FilesystemIterator::SKIP_DOTS));
   foreach($it as $f){if(!$f->isFile()||$f->isLink())continue;$p=$f->getPathname();$rel=substr($p,strlen($root)+1);
    if(!preg_match('~^(uploads|tiles)/~',$rel)||preg_match('~(?:^|/)\.[^/]+|\.php[0-9]*$|\.phtml$|\.phar$~i',$rel))continue;
    emitSync(['type'=>'file','path'=>$rel,'size'=>$f->getSize(),'mtime'=>$f->getMTime()]);
   }
  }emitSync(['type'=>'end']);exit;
 }
 if($action==='file'){
  $rel=$_GET['path']??'';
  if(!is_string($rel)||!preg_match('~^(uploads|tiles)/[^\\\\]+$~D',$rel)||preg_match('~(?:^|/)\.[^/]+|\.php[0-9]*$|\.phtml$|\.phar$~i',$rel))syncFail(400);
  $p=realpath($root.'/'.$rel);if(!$p||$p!==$root.'/'.$rel||!is_file($p)||is_link($p))syncFail(404);
  $f=fopen($p,'rb');if(!$f)syncFail(404);$stat=fstat($f);
  header('Content-Type: application/octet-stream');header('Content-Length: '.$stat['size']);header('X-MiniVR-Mtime: '.$stat['mtime']);fpassthru($f);fclose($f);exit;
 }
 syncFail(400);
}catch(Throwable $e){error_log('MiniVR native sync: '.$e->getMessage());if(!headers_sent())syncFail(500);exit;}

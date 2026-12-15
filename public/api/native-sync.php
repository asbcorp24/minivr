<?php
declare(strict_types=1);
// Read-only replication endpoint. Disabled until a private token hash is installed.
require_once __DIR__.'/../../src/db.php';
ini_set('display_errors','0');
header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');
function syncFail(int $status):void {http_response_code($status);exit;}
$secret=__DIR__.'/../../data/native-sync.sha256';
$expected=is_readable($secret)?trim((string)file_get_contents($secret)):'';
$token=$_SERVER['HTTP_X_MINIVR_SYNC_TOKEN']??'';
if(($_SERVER['REQUEST_METHOD']??'')!=='GET')syncFail(405);
if(!preg_match('/^[a-f0-9]{64}$/D',$expected)||!preg_match('/^[a-f0-9]{64}$/D',$token)||!hash_equals($expected,hash('sha256',$token)))syncFail(403);
set_time_limit(0);
function emitSync(array $row):void {echo json_encode($row,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR)."\n";}
$action=$_GET['action']??'';
$root=realpath(__DIR__.'/..');
try{
 if($action==='database'){
  $db=db();$mysql=dbIsMysql($db);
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

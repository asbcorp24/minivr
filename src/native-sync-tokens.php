<?php
declare(strict_types=1);
// Keep replication credentials out of the database snapshot and public directory.
function nativeSyncTokenFile():string{return __DIR__.'/../data/native-sync-tokens.json';}
function nativeSyncLegacyFile():string{return __DIR__.'/../data/native-sync.sha256';}
function nativeSyncRead():array{
 $path=nativeSyncTokenFile();
 if(!is_file($path))return [];
 $raw=file_get_contents($path);if($raw===false)throw new RuntimeException('Cannot read token store');
 $rows=json_decode($raw,true,512,JSON_THROW_ON_ERROR);
 if(!is_array($rows))throw new RuntimeException('Invalid token store');
 return $rows;
}
function nativeSyncChange(callable $change):void{
 $path=nativeSyncTokenFile();$dir=dirname($path);
 if(!is_dir($dir)&&!mkdir($dir,0700,true))throw new RuntimeException('Cannot create data directory');
 $lock=fopen($path.'.lock','c');if(!$lock)throw new RuntimeException('Cannot lock token store');
 try{
  if(!flock($lock,LOCK_EX))throw new RuntimeException('Cannot lock token store');
  $rows=$change(nativeSyncRead());
  $tmp=tempnam($dir,'.sync-token-');if($tmp===false)throw new RuntimeException('Cannot create token store');
  try{
   chmod($tmp,0600);
   if(file_put_contents($tmp,json_encode($rows,JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE))===false||!rename($tmp,$path))throw new RuntimeException('Cannot save token store');
  }finally{if(is_file($tmp))unlink($tmp);}
 }finally{fclose($lock);}
}
function nativeSyncValid(string $token):bool{
 if(!preg_match('/^[a-f0-9]{64}$/D',$token))return false;
 $hash=hash('sha256',$token);
 foreach(nativeSyncRead() as $row){
  if(empty($row['revoked'])&&((int)$row['expires']===0||(int)$row['expires']>time())&&hash_equals($row['hash'],$hash))return true;
 }
 $legacy=nativeSyncLegacyFile();$expected=is_readable($legacy)?trim((string)file_get_contents($legacy)):'';
 return preg_match('/^[a-f0-9]{64}$/D',$expected)&&hash_equals($expected,$hash);
}
function nativeSyncCreate(string $label,int $days):string{
 $label=trim($label);
 if($label===''||strlen($label)>200||!in_array($days,[0,7,30,90,365],true))throw new InvalidArgumentException('Укажите название и срок действия.');
 $token=bin2hex(random_bytes(32));
 nativeSyncChange(function(array $rows)use($label,$days,$token){
  if(count($rows)>=500)throw new RuntimeException('Лимит записей токенов');
  $rows[]=['id'=>bin2hex(random_bytes(12)),'label'=>$label,'hash'=>hash('sha256',$token),'created'=>time(),'expires'=>$days?time()+$days*86400:0,'revoked'=>0];return $rows;
 });
 return $token;
}
function nativeSyncRevoke(string $id):void{
 nativeSyncChange(function(array $rows)use($id){foreach($rows as &$row)if($row['id']===$id)$row['revoked']=time();unset($row);return $rows;});
}

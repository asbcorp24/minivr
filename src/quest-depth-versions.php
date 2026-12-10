<?php
declare(strict_types=1);
require_once __DIR__.'/db.php';
function questDepthSchema(PDO $db):void {
 if(dbIsMysql($db))return;
 $db->exec("CREATE TABLE IF NOT EXISTS quest_depth_devices(token_hash TEXT PRIMARY KEY,label TEXT NOT NULL,expires INTEGER NOT NULL);
 CREATE TABLE IF NOT EXISTS quest_depth_versions(id INTEGER PRIMARY KEY AUTOINCREMENT,panorama_id INTEGER NOT NULL,image TEXT NOT NULL,filename TEXT NOT NULL UNIQUE,settings TEXT NOT NULL,created_at TEXT DEFAULT CURRENT_TIMESTAMP);
 CREATE INDEX IF NOT EXISTS quest_depth_versions_panorama ON quest_depth_versions(panorama_id,id)");
}
function questDepthPath(int $id,mixed $path):?string{
 if(!is_string($path)||!preg_match('~^/uploads/depth/p'.$id.'-[a-f0-9]{16}\\.png$~D',$path))return null;
 $file=__DIR__.'/../public'.$path;
 return is_file($file)&&!is_link($file)?$file:null;
}
function questDepthPanorama(PDO $db,int $id):array{
 $q=$db->prepare("SELECT id,title,image,preview,description,projection,stereo,effects FROM panoramas WHERE id=? AND projection='360' AND stereo='mono'");
 $q->execute([$id]);$p=$q->fetch();if(!$p)throw new RuntimeException('Панорама не найдена');
 return $p;
}
function questDepthInfo(string $file):array{
 $info=@getimagesize($file);
 if(!$info||$info[2]!==IMAGETYPE_PNG||$info[0]!==2*$info[1]||$info[0]<128||$info[0]>2048||filesize($file)>10*1024*1024)throw new RuntimeException('Требуется PNG 2:1, 128–2048 пикселей, до 10 МБ');
 return $info;
}
function questDepthArchiveDir():string{
 $dir=dirname(DB_PATH).'/quest-depth-archive';
 if(!is_dir($dir)&&!mkdir($dir,0700,true)&&!is_dir($dir))throw new RuntimeException('Не удалось создать архив');
 return $dir;
}
function questDepthSettings(array $fx):array{
 return array_intersect_key($fx,array_flip(['parallaxGroups','parallaxThresholds','parallaxSkySeparate','parallaxGroupsEditorVersion','parallaxNonlinear','parallaxNonlinearStrength']));
}
// Save and restore both archive the current version first. Images are copied
// outside public uploads so ordinary web depth regeneration cannot erase history.
function questDepthReplace(PDO $db,int $id,string $expected,string $image,string $source,?array $restoredSettings=null):array{
 $created=[];$db->beginTransaction();
 try{
  $p=questDepthPanorama($db,$id);$fx=json_decode($p['effects'],true)?:[];
  $old=$fx['parallaxDepth']??'';
  if($old!==$expected||$p['image']!==$image)throw new RuntimeException('Карта или изображение изменились. Откройте панораму заново.');
  $oldFile=questDepthPath($id,$old);if(!$oldFile)throw new RuntimeException('Исходная карта не найдена; сохранение запрещено без архива');
  $oldInfo=questDepthInfo($oldFile);$newInfo=questDepthInfo($source);
  if($restoredSettings===null&&($newInfo[0]!==$oldInfo[0]||$newInfo[1]!==$oldInfo[1]))throw new RuntimeException('Размер карты изменился');
  $archiveName=bin2hex(random_bytes(16)).'.png';$archive=questDepthArchiveDir().'/'.$archiveName;
  $created[]=$archive;if(!copy($oldFile,$archive))throw new RuntimeException('Не удалось создать резервную копию');
  $db->prepare('INSERT INTO quest_depth_versions(panorama_id,image,filename,settings) VALUES(?,?,?,?)')->execute([$id,$image,$archiveName,json_encode(questDepthSettings($fx))]);
  $dir=UPLOAD_DIR.'/depth';if(!is_dir($dir)&&!mkdir($dir,0755,true)&&!is_dir($dir))throw new RuntimeException('Каталог карт глубины недоступен');
  $name='p'.$id.'-'.bin2hex(random_bytes(8)).'.png';$new=$dir.'/'.$name;$created[]=$new;if(!copy($source,$new))throw new RuntimeException('Не удалось записать карту');
  if($restoredSettings!==null){foreach(array_keys(questDepthSettings($fx)) as $key)unset($fx[$key]);$fx=array_replace($fx,$restoredSettings);}
  if(empty($fx['parallaxDepthOriginal'])){$fx['parallaxDepthOriginal']=$old;$fx['parallaxOriginalBands']=questDepthSettings(json_decode($p['effects'],true)?:[]);}
  $fx['parallaxDepth']='/uploads/depth/'.$name;$fx['parallaxEnabled']=true;
  $q=$db->prepare('UPDATE panoramas SET effects=? WHERE id=? AND effects=? AND image=?');$q->execute([json_encode($fx,JSON_UNESCAPED_UNICODE),$id,$p['effects'],$image]);if($q->rowCount()!==1)throw new RuntimeException('Конфликт сохранения');
  $db->commit();
  // Keep the first original for the web editor; subsequent old maps are in the private archive.
  if($old!==($fx['parallaxDepthOriginal']??null))@unlink($oldFile);
  return ['ok'=>true,'url'=>$fx['parallaxDepth']];
 }catch(Throwable $e){if($db->inTransaction())$db->rollBack();foreach($created as $file)@unlink($file);throw $e;}
}
function questDepthRestore(PDO $db,int $version):array{
 $q=$db->prepare('SELECT * FROM quest_depth_versions WHERE id=?');$q->execute([$version]);$v=$q->fetch();if(!$v||!preg_match('/^[a-f0-9]{32}\\.png$/D',$v['filename']))throw new RuntimeException('Версия не найдена');
 $p=questDepthPanorama($db,(int)$v['panorama_id']);if($p['image']!==$v['image'])throw new RuntimeException('Фотография была заменена');
 $fx=json_decode($p['effects'],true)?:[];
 return questDepthReplace($db,(int)$p['id'],(string)($fx['parallaxDepth']??''),$p['image'],questDepthArchiveDir().'/'.$v['filename'],json_decode($v['settings'],true)?:[]);
}

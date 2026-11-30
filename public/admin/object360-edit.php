<?php
declare(strict_types=1);
session_start();
require_once __DIR__.'/../../src/db.php';
if(!($_SESSION['admin']??false)){http_response_code(403);exit('Forbidden');}
$db=db();$id=(int)($_GET['id']??$_POST['scene_id']??0);
$q=$db->prepare('SELECT * FROM objects360 WHERE id=?');$q->execute([$id]);$scene=$q->fetch();
if(!$scene){http_response_code(404);exit('Панорама не найдена');}
if(empty($_SESSION['object360_edit_csrf']))$_SESSION['object360_edit_csrf']=bin2hex(random_bytes(32));
$csrf=$_SESSION['object360_edit_csrf'];
$directions=['front'=>'0°','right'=>'60°','back'=>'120°','left'=>'180°','top'=>'240°','bottom'=>'300°'];
function fail(string $s):never{throw new RuntimeException($s);}
function storeImage(array $file,string $dir,array $types):string{
 if(($file['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_OK)fail('Не загружен файл.');
 if(($file['size']??0)>30*1024*1024)fail('Файл больше 30 МБ.');
 $info=@getimagesize($file['tmp_name']);if(!$info||!in_array($info[2],$types,true))fail('Недопустимый формат изображения.');
 $ext=image_type_to_extension((int)$info[2],false);$name=bin2hex(random_bytes(12)).'.'.$ext;
 if(!move_uploaded_file($file['tmp_name'],$dir.'/'.$name))fail('Не удалось сохранить изображение.');
 return $name;
}
$message='';$error='';
if($_SERVER['REQUEST_METHOD']==='POST'){
 try{
  if(!hash_equals($csrf,(string)($_POST['csrf']??'')))fail('Сессия устарела. Обновите страницу.');
  $root=__DIR__.'/../uploads/objects360/'.basename(dirname((string)$scene['environment_path']));
  if(!is_dir($root))fail('Каталог файлов панорамы не найден.');
  $action=(string)($_POST['action']??'save');
  if($action==='save'){
   $title=trim((string)($_POST['title']??''));$description=trim((string)($_POST['description']??''));
   if($title===''||mb_strlen($title)>160)fail('Название обязательно, максимум 160 символов.');
   if(isset($_FILES['environment'])&&($_FILES['environment']['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_NO_FILE){
    $tmp=$_FILES['environment'];$info=@getimagesize($tmp['tmp_name']);
    if(!$info||!in_array($info[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true)||$info[0]<$info[1]*1.95||$info[0]>$info[1]*2.05)fail('Окружающая панорама должна иметь пропорции 2:1.');
    $name=storeImage($tmp,$root,[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP]);$ext=pathinfo($name,PATHINFO_EXTENSION);
    $new='environment-'.$name;
    if(!rename($root.'/'.$name,$root.'/'.$new))fail('Не удалось заменить панораму окружения.');
    $path='/uploads/objects360/'.basename($root).'/'.$new;
    $db->prepare('UPDATE objects360 SET title=?,description=?,environment_path=? WHERE id=?')->execute([$title,$description,$path,$id]);
   }else{$db->prepare('UPDATE objects360 SET title=?,description=? WHERE id=?')->execute([$title,$description,$id]);}
   $ids=$_POST['cylinder_id']??[];$titles=$_POST['cylinder_title']??[];$yaws=$_POST['yaw']??[];$pitches=$_POST['pitch']??[];$distances=$_POST['distance']??[];$scales=$_POST['scale']??[];
   $up=$db->prepare('UPDATE object360_cylinders SET title=?,yaw=?,pitch=?,distance=?,scale=? WHERE id=? AND scene_id=?');
   foreach($ids as $i=>$cid){$yaw=(float)($yaws[$i]??0);$pitch=(float)($pitches[$i]??0);$distance=(float)($distances[$i]??5);$scale=(float)($scales[$i]??1);if(abs($yaw)>360||abs($pitch)>85||$distance<1||$distance>40||$scale<.2||$scale>5)fail('Недопустимые параметры цилиндра.');$up->execute([trim((string)($titles[$i]??'')),$yaw,$pitch,$distance,$scale,(int)$cid,$id]);
    foreach($directions as $d=>$label){foreach(['image'=>'image','depth'=>'depth'] as $kind=>$prefix){$key=$prefix.'_'.$cid.'_'.$d;$file=$_FILES[$key]??null;if(!$file||($file['error']??UPLOAD_ERR_NO_FILE)===UPLOAD_ERR_NO_FILE)continue;$viewQ=$db->prepare('SELECT * FROM object360_cylinder_views WHERE cylinder_id=? AND direction=?');$viewQ->execute([(int)$cid,$d]);$old=$viewQ->fetch();if(!$old)continue;$targetDir=dirname(__DIR__.'/../'.ltrim($old[$kind.'_path'],'/'));if(!is_dir($targetDir))fail('Каталог ракурса не найден.');$types=$kind==='depth'?[IMAGETYPE_PNG]:[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP];$newName=storeImage($file,$targetDir,$types);$newPath='/uploads/objects360/'.basename(dirname($targetDir)).'/'.basename($targetDir).'/'.$newName;if($kind==='image'){$info=getimagesize($targetDir.'/'.$newName);$db->prepare('UPDATE object360_cylinder_views SET image_path=?,width=?,height=? WHERE cylinder_id=? AND direction=?')->execute([$newPath,$info[0],$info[1],(int)$cid,$d]);}else{$db->prepare('UPDATE object360_cylinder_views SET depth_path=? WHERE cylinder_id=? AND direction=?')->execute([$newPath,(int)$cid,$d]);}}}
   }
   $message='Изменения сохранены.';
  }elseif($action==='delete_cylinder'){
   $cid=(int)($_POST['cylinder_id']??0);$db->prepare('DELETE FROM object360_cylinders WHERE id=? AND scene_id=?')->execute([$cid,$id]);$message='Цилиндр удалён.';
  }elseif($action==='publish'){
   $db->prepare('UPDATE objects360 SET published=? WHERE id=?')->execute([(int)($_POST['published']??0)?1:0,$id]);$message='Статус публикации изменён.';
  }elseif($action==='add_cylinder'){
   $yaw=(float)($_POST['yaw']??0);$pitch=(float)($_POST['pitch']??0);$distance=(float)($_POST['distance']??5);$scale=(float)($_POST['scale']??1);
   if(abs($yaw)>360||abs($pitch)>85||$distance<1||$distance>40||$scale<.2||$scale>5)fail('Проверьте координаты и масштаб.');
   $dir=$root.'/cylinder-'.bin2hex(random_bytes(6));if(!mkdir($dir,0755,true))fail('Не удалось создать каталог цилиндра.');
   $db->beginTransaction();try{$st=$db->prepare('INSERT INTO object360_cylinders(scene_id,title,yaw,pitch,distance,scale,sort_order) VALUES(?,?,?,?,?,?,(SELECT COUNT(*) FROM object360_cylinders WHERE scene_id=?))');$st->execute([$id,trim((string)($_POST['title']??'Новый цилиндр')),$yaw,$pitch,$distance,$scale,$id]);$cid=(int)$db->lastInsertId();$ins=$db->prepare('INSERT INTO object360_cylinder_views(cylinder_id,direction,image_path,depth_path,width,height) VALUES(?,?,?,?,?,?)');
    foreach($directions as $d=>$label){$img=storeImage($_FILES['image_'.$d]??[],$dir,[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP]);$dep=storeImage($_FILES['depth_'.$d]??[],$dir,[IMAGETYPE_PNG]);$ii=getimagesize($dir.'/'.$img);$base='/uploads/objects360/'.basename($root).'/'.basename($dir).'/';$ins->execute([$cid,$d,$base.$img,$base.$dep,$ii[0],$ii[1]]);}
    $db->commit();$message='Цилиндр добавлен.';
   }catch(Throwable $e){$db->rollBack();throw $e;}
  }else fail('Неизвестное действие.');
  $q->execute([$id]);$scene=$q->fetch();
 }catch(Throwable $e){$error=$e->getMessage();}
}
$cq=$db->prepare('SELECT * FROM object360_cylinders WHERE scene_id=? ORDER BY sort_order,id');$cq->execute([$id]);$cylinders=$cq->fetchAll();
$vq=$db->prepare('SELECT * FROM object360_cylinder_views WHERE cylinder_id=?');
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Редактор — <?=htmlspecialchars($scene['title'])?></title><style>
*{box-sizing:border-box}body{margin:0;background:#07111b;color:#eaf6ff;font:14px system-ui}header{position:sticky;top:0;background:#0c1d2b;padding:12px 20px;display:flex;justify-content:space-between;z-index:4;border-bottom:1px solid #284253}.layout{display:grid;grid-template-columns:minmax(320px,480px) 1fr;gap:16px;padding:16px;align-items:start}.panel,.cyl{background:#102130;border:1px solid #29485c;border-radius:12px;padding:14px;margin-bottom:12px}.preview{position:sticky;top:70px;height:calc(100vh - 90px);min-height:500px}.preview iframe{width:100%;height:100%;border:0;border-radius:10px;background:#000}.field{display:grid;gap:5px;margin:10px 0}.field input,.field textarea,.cyl input{width:100%;padding:9px;border-radius:7px;border:1px solid #3b596c;background:#071722;color:#fff}.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px}.btn{border:0;border-radius:7px;padding:9px 12px;background:#087fa6;color:#fff;font-weight:650;cursor:pointer}.danger{background:#7a3440}.muted{color:#9eb8c9;font-size:12px}.notice{padding:10px;border-radius:8px;background:#173a2d;color:#b8f5d3}.error{background:#49232a;color:#ffd1d5}.views{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}.view{background:#081823;padding:8px;border-radius:7px;min-width:0}.view img{width:100%;aspect-ratio:1;object-fit:cover}.view a{color:#8ce7ff}@media(max-width:900px){.layout{grid-template-columns:1fr}.preview{position:relative;top:auto;height:55vh;min-height:340px;grid-row:1}.views{grid-template-columns:repeat(2,1fr)}}
</style></head><body><header><a href="/admin/object360.php" style="color:#8ce7ff">← Список панорам</a><b>Редактор сфероцилиндрической панорамы #<?=$id?></b><a href="/object360.php?id=<?=$id?>" target="_blank" style="color:#8ce7ff">Открыть просмотр ↗</a></header><div class="layout"><main>
<?php if($message):?><p class="notice"><?=htmlspecialchars($message)?></p><?php endif;?><?php if($error):?><p class="notice error"><?=htmlspecialchars($error)?></p><?php endif;?>
<form class="panel" method="post" enctype="multipart/form-data"><input type="hidden" name="csrf" value="<?=htmlspecialchars($csrf)?>"><input type="hidden" name="scene_id" value="<?=$id?>"><input type="hidden" name="action" value="save"><h2>Сфера окружения</h2><div class="field"><label>Название</label><input name="title" maxlength="160" required value="<?=htmlspecialchars($scene['title'])?>"></div><div class="field"><label>Описание</label><textarea name="description" rows="3"><?=htmlspecialchars($scene['description'])?></textarea></div><div class="field"><label>Заменить эквиректангулярную панораму 2:1</label><input type="file" name="environment" accept="image/jpeg,image/png,image/webp"></div>
<h2>Размещение цилиндров</h2><?php foreach($cylinders as $i=>$c):?><section class="cyl"><h3>Цилиндр <?=$i+1?> · ID <?=$c['id']?></h3><input type="hidden" name="cylinder_id[]" value="<?=$c['id']?>"><div class="field"><label>Название</label><input name="cylinder_title[]" value="<?=htmlspecialchars($c['title'])?>"></div><div class="grid"><?php foreach(['yaw'=>'Азимут °','pitch'=>'Высота °','distance'=>'Расстояние','scale'=>'Масштаб'] as $key=>$label):?><div class="field"><label><?=$label?></label><input type="number" step="0.1" name="<?=$key?>[]" value="<?=htmlspecialchars((string)$c[$key])?>"></div><?php endforeach;?></div><?php $vq->execute([(int)$c['id']]);$views=$vq->fetchAll();?><div class="views"><?php foreach($views as $v):?><div class="view"><b><?=$directions[$v['direction']]??$v['direction']?></b><a href="<?=htmlspecialchars($v['image_path'])?>" target="_blank"><img src="<?=htmlspecialchars($v['image_path'])?>"></a><label class="field muted">Заменить фото<input type="file" name="image_<?=$c['id']?>_<?=$v['direction']?>" accept="image/*"></label><label class="field muted">Заменить карту глубины<input type="file" name="depth_<?=$c['id']?>_<?=$v['direction']?>" accept="image/png"></label></div><?php endforeach;?></div><button class="btn danger" type="submit" form="delete-<?=$c['id']?>">Удалить цилиндр</button></section><?php endforeach;?>
<button class="btn" type="submit">Сохранить изменения</button></form>
<?php foreach($cylinders as $c):?><form id="delete-<?=$c['id']?>" method="post" onsubmit="return confirm('Удалить цилиндр?')"><input type="hidden" name="csrf" value="<?=htmlspecialchars($csrf)?>"><input type="hidden" name="scene_id" value="<?=$id?>"><input type="hidden" name="action" value="delete_cylinder"><input type="hidden" name="cylinder_id" value="<?=$c['id']?>"></form><?php endforeach;?>
<section class="panel"><h2>Добавить цилиндр</h2><form method="post" enctype="multipart/form-data"><input type="hidden" name="csrf" value="<?=htmlspecialchars($csrf)?>"><input type="hidden" name="scene_id" value="<?=$id?>"><input type="hidden" name="action" value="add_cylinder"><div class="field"><label>Название</label><input name="title" value="Новый цилиндр"></div><div class="grid"><div class="field"><label>Азимут °</label><input type="number" name="yaw" value="0" step=".1"></div><div class="field"><label>Высота °</label><input type="number" name="pitch" value="0" step=".1"></div><div class="field"><label>Расстояние</label><input type="number" name="distance" value="5" step=".1"></div><div class="field"><label>Масштаб</label><input type="number" name="scale" value="1" step=".1"></div></div><div class="views"><?php foreach($directions as $d=>$label):?><div class="view"><b><?=$label?></b><label class="field">Фото<input type="file" name="image_<?=$d?>" accept="image/*" required></label><label class="field">Глубина PNG<input type="file" name="depth_<?=$d?>" accept="image/png" required></label></div><?php endforeach;?></div><button class="btn" type="submit">Добавить цилиндр</button></form></section>
<form class="panel" method="post"><input type="hidden" name="csrf" value="<?=htmlspecialchars($csrf)?>"><input type="hidden" name="scene_id" value="<?=$id?>"><input type="hidden" name="action" value="publish"><label><input type="checkbox" name="published" value="1" <?=$scene['published']?'checked':''?>> Опубликована</label><button class="btn" type="submit">Сохранить статус</button></form>
</main><aside class="preview"><iframe src="/object360.php?id=<?=$id?>" title="Предпросмотр панорамы"></iframe></aside></div></body></html>
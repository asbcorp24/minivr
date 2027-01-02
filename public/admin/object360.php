<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
if(!($_SESSION['admin']??false)){http_response_code(403);exit('Forbidden');}
$db=db();
if(empty($_SESSION['object360_csrf']))$_SESSION['object360_csrf']=bin2hex(random_bytes(32));
$directions=[0=>'0°',45=>'45°',90=>'90°',135=>'135°',180=>'180°',225=>'225°',270=>'270°',315=>'315°'];
function object360_json(array $data,int $status=200):never{http_response_code($status);header('Content-Type: application/json; charset=utf-8');echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES);exit;}
if($_SERVER['REQUEST_METHOD']==='POST'){
 if(!hash_equals($_SESSION['object360_csrf'],(string)($_POST['csrf']??'')))object360_json(['ok'=>false,'error'=>'Сессия истекла. Обновите страницу.'],403);
 $action=(string)($_POST['action']??'init');
 if($action==='init'){
  $title=trim((string)($_POST['title']??''));$description=trim((string)($_POST['description']??''));
  if($title===''||mb_strlen($title)>160)object360_json(['ok'=>false,'error'=>'Укажите название панорамы (до 160 символов).'],422);
  $environment=$_FILES['environment']??null;
  if(!$environment||$environment['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Загрузите панораму окружения 2:1.'],422);
  if($environment['size']>60*1024*1024)object360_json(['ok'=>false,'error'=>'Панорама окружения больше 60 МБ.'],422);
  $envInfo=@getimagesize($environment['tmp_name']);
  if(!$envInfo||!in_array($envInfo[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true)||$envInfo[0]<$envInfo[1]*1.95||$envInfo[0]>$envInfo[1]*2.05)object360_json(['ok'=>false,'error'=>'Окружение должно быть изображением 2:1 (JPG/PNG/WebP).'],422);
  $root=__DIR__.'/../uploads/objects360';if(!is_dir($root)&&!mkdir($root,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог загрузок.'],500);
  $folder=bin2hex(random_bytes(12));$dir=$root.'/'.$folder;if(!mkdir($dir,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог панорамы.'],500);
  try{
   $ext=image_type_to_extension((int)$envInfo[2],false);$envName='environment.'.$ext;
   if(!move_uploaded_file($environment['tmp_name'],$dir.'/'.$envName))throw new RuntimeException('Не удалось сохранить панораму окружения.');
   $environmentPath='/uploads/objects360/'.$folder.'/'.$envName;
   $st=$db->prepare('INSERT INTO objects360(title,description,published,environment_path) VALUES(?,?,0,?)');$st->execute([$title,$description,$environmentPath]);$sceneId=(int)$db->lastInsertId();
   $token=bin2hex(random_bytes(24));$_SESSION['object360_drafts'][$token]=['scene_id'=>$sceneId,'folder'=>$folder];
   object360_json(['ok'=>true,'scene_id'=>$sceneId,'token'=>$token]);
  }catch(Throwable $e){@unlink($dir.'/'.$envName);@rmdir($dir);error_log('Object360 init: '.$e->getMessage());object360_json(['ok'=>false,'error'=>'Не удалось создать черновик панорамы.'],500);}
 }
 $token=(string)($_POST['token']??'');$draft=$_SESSION['object360_drafts'][$token]??null;
 if(!$draft||(int)$draft['scene_id']!==(int)($_POST['scene_id']??0))object360_json(['ok'=>false,'error'=>'Черновик не найден или сессия истекла. Создайте панораму заново.'],403);
 $sceneId=(int)$draft['scene_id'];$folder=(string)$draft['folder'];$root=__DIR__.'/../uploads/objects360/'.$folder;
 if($action==='add_cylinder'){
  $name=trim((string)($_POST['title']??'Цилиндр'));$viewCount=(int)($_POST['view_count']??4);if(!in_array($viewCount,[4,8],true))object360_json(['ok'=>false,'error'=>'Выберите 4 или 8 ракурсов.'],422);$activeAngles=$viewCount===8?[0,45,90,135,180,225,270,315]:[0,90,180,270];$yaw=(float)($_POST['yaw']??0);$pitch=(float)($_POST['pitch']??0);$distance=(float)($_POST['distance']??5);$scale=(float)($_POST['scale']??1);
  if(abs($yaw)>360||abs($pitch)>85||$distance<1||$distance>40||$scale<.2||$scale>5)object360_json(['ok'=>false,'error'=>'Проверьте координаты и масштаб цилиндра.'],422);
   $prepared=[];
  foreach($activeAngles as $angle){$d=(string)$angle;$label=$angle.'°';
   $image=$_FILES['image_'.$d]??null;$depth=$_FILES['depth_'.$d]??null;
   if(!$image||$image['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Не загружено фото ракурса '.$label.'.'],422);
   if(!$depth||$depth['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Не загружена карта глубины '.$label.'.'],422);
   if($image['size']>30*1024*1024||$depth['size']>12*1024*1024)object360_json(['ok'=>false,'error'=>'Файл ракурса '.$label.' превышает лимит размера.'],422);
   $ii=@getimagesize($image['tmp_name']);$di=@getimagesize($depth['tmp_name']);
   if(!$ii||!in_array($ii[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true)||!$di||$di[2]!==IMAGETYPE_PNG)object360_json(['ok'=>false,'error'=>'Неверный формат фото или PNG-карты глубины для '.$label.'.'],422);
   if($ii[0]<256||$ii[1]<256||$ii[0]>8192||$ii[1]>8192||$di[0]<128||$di[1]<128)object360_json(['ok'=>false,'error'=>'Недопустимый размер файлов для ракурса '.$label.'.'],422);
   $prepared[$d]=['image'=>$image,'depth'=>$depth,'width'=>(int)$ii[0],'height'=>(int)$ii[1]];
  }
  $cylDir=$root.'/cylinder-'.bin2hex(random_bytes(6));if(!mkdir($cylDir,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог цилиндра.'],500);
  try{
   $db->beginTransaction();$st=$db->prepare('INSERT INTO object360_cylinders(scene_id,title,yaw,pitch,distance,scale,sort_order,view_count) VALUES(?,?,?,?,?,?,(SELECT COUNT(*) FROM object360_cylinders WHERE scene_id=?),?)');$st->execute([$sceneId,$name,$yaw,$pitch,$distance,$scale,$sceneId,$viewCount]);$cylinderId=(int)$db->lastInsertId();
   $ins=$db->prepare('INSERT INTO object360_cylinder_views(cylinder_id,direction,image_path,depth_path,width,height) VALUES(?,?,?,?,?,?)');
   foreach($prepared as $d=>$v){$ext=image_type_to_extension((int)getimagesize($v['image']['tmp_name'])[2],false);$imageName=$d.'.'.$ext;$depthName=$d.'-depth.png';
    if(!move_uploaded_file($v['image']['tmp_name'],$cylDir.'/'.$imageName)||!move_uploaded_file($v['depth']['tmp_name'],$cylDir.'/'.$depthName))throw new RuntimeException('Не удалось сохранить ракурс '.$d);
    $base='/uploads/objects360/'.$folder.'/'.basename($cylDir).'/';$ins->execute([$cylinderId,$d,$base.$imageName,$base.$depthName,$v['width'],$v['height']]);
   }
   $db->commit();object360_json(['ok'=>true,'cylinder_id'=>$cylinderId]);
  }catch(Throwable $e){if($db->inTransaction())$db->rollBack();foreach(glob($cylDir.'/*')?:[] as $p)@unlink($p);@rmdir($cylDir);error_log('Object360 cylinder: '.$e->getMessage());object360_json(['ok'=>false,'error'=>'Не удалось сохранить цилиндр: '.$e->getMessage()],500);}
 }
 if($action==='finish'){
  $countQ=$db->prepare('SELECT COUNT(*) FROM object360_cylinders WHERE scene_id=?');$countQ->execute([$sceneId]);$count=(int)$countQ->fetchColumn();
  if($count<1)object360_json(['ok'=>false,'error'=>'Добавьте хотя бы один цилиндр.'],422);
  $db->prepare('UPDATE objects360 SET published=1 WHERE id=?')->execute([$sceneId]);unset($_SESSION['object360_drafts'][$token]);
  object360_json(['ok'=>true,'id'=>$sceneId,'url'=>'/object360.php?id='.$sceneId,'message'=>'Сфероцилиндрическая панорама создана.']);
 }
 object360_json(['ok'=>false,'error'=>'Неизвестное действие.'],400);
}
$scenes=$db->query('SELECT s.id,s.title,s.created_at,COUNT(DISTINCT c.id) AS cylinders FROM objects360 s LEFT JOIN object360_cylinders c ON c.scene_id=s.id GROUP BY s.id,s.title,s.created_at ORDER BY s.id DESC')->fetchAll();
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Сфероцилиндрические панорамы — MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>
body{background:#050b12}.wrap{max-width:1200px;margin:auto;padding:22px}.panel,.cylinder{background:#111d29;border:1px solid #294253;border-radius:13px;padding:16px;margin:14px 0}.field{display:grid;gap:6px;margin:10px 0}.field input,.field textarea,.cylinder input{width:100%;padding:9px;border:1px solid #385166;border-radius:8px;background:#07121d;color:#fff}.grid{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px}.views{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:9px}.view{padding:10px;background:#091521;border:1px solid #294253;border-radius:9px}.view h4{margin:0 0 7px}.view small,.hint{font-size:12px;color:#9ab1c1;line-height:1.5}.btn{border:0;border-radius:8px;padding:10px 15px;background:#087fa6;color:white;font-weight:700;cursor:pointer}.btn.secondary{background:#284354}.btn.danger{background:#743b43}.progress{height:8px;background:#263947;border-radius:8px;overflow:hidden}.progress i{display:block;height:100%;width:0;background:#28b7dd}.status{white-space:pre-wrap;color:#b9d9e8}.list{display:grid;grid-template-columns:repeat(auto-fill,minmax(220px,1fr));gap:10px}.item{padding:12px;background:#0b1722;border:1px solid #294253;border-radius:9px}.item a{color:#7de2ff}@media(max-width:720px){.grid,.views{grid-template-columns:repeat(2,minmax(0,1fr))}.wrap{padding:12px}}@media(max-width:440px){.grid,.views{grid-template-columns:1fr}}
</style></head><body><?php require __DIR__.'/../../src/admin-menu.php'; ?><main class="wrap"><a href="/admin/">← Админка</a><h1>Сфероцилиндрические панорамы</h1><p class="hint">Одна окружающая сфера 360° и несколько независимых цилиндров, расположенных в пространстве. ЛКМ по цилиндру — вращение выбранного цилиндра вокруг собственной оси; перетаскивание по фону — обзор панорамы.</p>
<section class="panel"><h2>Создать панораму</h2><form id="object360-form" enctype="multipart/form-data"><input type="hidden" name="csrf" value="<?=htmlspecialchars($_SESSION['object360_csrf'],ENT_QUOTES)?>"><div class="field"><label>Название панорамы</label><input name="title" required maxlength="160" placeholder="Например, музей техники"></div><div class="field"><label>Описание</label><textarea name="description" rows="2" maxlength="2000"></textarea></div><div class="field"><label>Окружающая эквиректангулярная панорама 2:1</label><input type="file" name="environment" accept="image/jpeg,image/png,image/webp" required><small class="hint">Единственная сфера окружения для всей сцены.</small></div><div id="cylinders"></div><button class="btn secondary" type="button" id="add-cylinder">+ Добавить цилиндр</button><div class="progress"><i id="object360-progress"></i></div><p class="status" id="object360-status">Выберите 4 или 8 ракурсов; по умолчанию 4. Фото и карты глубины загружаются только для выбранных углов.</p><button class="btn" id="object360-create" type="submit">Создать сфероцилиндрическую панораму</button></form></section>
<section class="panel"><h2>Созданные панорамы</h2><div class="list"><?php foreach($scenes as $s):?><div class="item"><b><?=htmlspecialchars($s['title'])?></b><p class="hint"><?=$s['cylinders']?> цилиндров</p><a href="/object360.php?id=<?=(int)$s['id']?>" target="_blank">Открыть просмотр ↗</a> · <a href="/admin/object360-edit.php?id=<?=(int)$s['id']?>">Редактировать ✎</a></div><?php endforeach;?><?php if(!$scenes):?><p class="hint">Панорам пока нет.</p><?php endif;?></div></section></main><template id="cylinder-template"><section class="cylinder"><div style="display:flex;justify-content:space-between;align-items:center;gap:8px"><h3 class="cylinder-title">Цилиндр</h3><button class="btn danger remove-cylinder" type="button">Удалить</button></div><div class="field"><label>Количество ракурсов</label><select class="cyl-view-count"><option value="4" selected>4 ракурса: 0°, 90°, 180°, 270°</option><option value="8">8 ракурсов: через 45°</option></select></div><div class="field"><label>Название цилиндра</label><input class="cyl-title" type="text" maxlength="120" placeholder="Например, двигатель"></div><div class="grid"><div class="field"><label>Азимут, °</label><input class="cyl-yaw" type="number" value="0" min="-360" max="360"></div><div class="field"><label>Высота, °</label><input class="cyl-pitch" type="number" value="0" min="-85" max="85"></div><div class="field"><label>Расстояние</label><input class="cyl-distance" type="number" value="5" min="1" max="40" step=".1"></div><div class="field"><label>Масштаб</label><input class="cyl-scale" type="number" value="1" min=".2" max="5" step=".1"></div></div><p class="hint">Азимут и высота размещают цилиндр в панорамном пространстве. Расстояние — от точки наблюдения. Масштаб меняет его размер.</p><div class="views"></div></section></template><script type="module" src="/assets/object360-admin.js?v=3"></script></body></html>
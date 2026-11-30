<?php
declare(strict_types=1);
session_start();
require_once __DIR__.'/../../src/db.php';
if(!($_SESSION['admin']??false)){http_response_code(403);exit('Forbidden');}
$db=db();
if(empty($_SESSION['object360_csrf']))$_SESSION['object360_csrf']=bin2hex(random_bytes(32));
$directions=['front'=>'0°','right'=>'60°','back'=>'120°','left'=>'180°','top'=>'240°','bottom'=>'300°'];
function object360_json(array $data,int $status=200):never{http_response_code($status);header('Content-Type: application/json; charset=utf-8');echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES);exit;}
if($_SERVER['REQUEST_METHOD']==='POST'){
 if(!hash_equals($_SESSION['object360_csrf'],(string)($_POST['csrf']??'')))object360_json(['ok'=>false,'error'=>'Сессия истекла. Обновите страницу.'],403);
 $title=trim((string)($_POST['title']??''));$description=trim((string)($_POST['description']??''));
 if($title===''||mb_strlen($title)>160)object360_json(['ok'=>false,'error'=>'Укажите название панорамы (до 160 символов).'],422);
 $environment=$_FILES['environment']??null;
 if(!$environment||$environment['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Загрузите панораму окружения 2:1.'],422);
 if($environment['size']>60*1024*1024)object360_json(['ok'=>false,'error'=>'Панорама окружения больше 60 МБ.'],422);
 $envInfo=@getimagesize($environment['tmp_name']);
 if(!$envInfo||!in_array($envInfo[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true)||$envInfo[0]<$envInfo[1]*1.95||$envInfo[0]>$envInfo[1]*2.05)object360_json(['ok'=>false,'error'=>'Окружение должно быть изображением 2:1 (JPG/PNG/WebP).'],422);
 $count=(int)($_POST['cylinders_count']??0);if($count<1||$count>20)object360_json(['ok'=>false,'error'=>'Добавьте от 1 до 20 цилиндров.'],422);
 $prepared=[];$directionsOrder=array_keys($directions);
 for($i=0;$i<$count;$i++){
  $name=trim((string)($_POST['cylinder_'.$i.'_title']??('Цилиндр '.($i+1))));
  $yaw=(float)($_POST['cylinder_'.$i.'_yaw']??0);$pitch=(float)($_POST['cylinder_'.$i.'_pitch']??0);$distance=(float)($_POST['cylinder_'.$i.'_distance']??5);$scale=(float)($_POST['cylinder_'.$i.'_scale']??1);
  if(abs($yaw)>360||abs($pitch)>85||$distance<1||$distance>40||$scale<0.2||$scale>5)object360_json(['ok'=>false,'error'=>'Проверьте координаты и масштаб цилиндра №'.($i+1).'.'],422);
  $views=[];
  foreach($directionsOrder as $d){
   $image=$_FILES['c'.$i.'_image_'.$d]??null;$depth=$_FILES['c'.$i.'_depth_'.$d]??null;
   if(!$image||$image['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Цилиндр №'.($i+1).': не загружено фото '.$directions[$d].'.'],422);
   if(!$depth||$depth['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Цилиндр №'.($i+1).': не создана карта глубины '.$directions[$d].'.'],422);
   if($image['size']>30*1024*1024||$depth['size']>12*1024*1024)object360_json(['ok'=>false,'error'=>'Файл цилиндра №'.($i+1).' превышает лимит размера.'],422);
   $ii=@getimagesize($image['tmp_name']);$di=@getimagesize($depth['tmp_name']);
   if(!$ii||!in_array($ii[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true)||!$di||$di[2]!==IMAGETYPE_PNG)object360_json(['ok'=>false,'error'=>'Неверный формат фото или PNG-карты глубины цилиндра №'.($i+1).'.'],422);
   if($ii[0]<256||$ii[1]<256||$ii[0]>8192||$ii[1]>8192||$di[0]<128||$di[1]<128)object360_json(['ok'=>false,'error'=>'Слишком маленькое или большое изображение цилиндра №'.($i+1).'.'],422);
   $views[$d]=['image'=>$image,'depth'=>$depth,'width'=>(int)$ii[0],'height'=>(int)$ii[1]];
  }
  $prepared[]=['title'=>$name,'yaw'=>$yaw,'pitch'=>$pitch,'distance'=>$distance,'scale'=>$scale,'views'=>$views];
 }
 $root=__DIR__.'/../uploads/objects360';if(!is_dir($root)&&!mkdir($root,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог загрузок.'],500);
 $folder=bin2hex(random_bytes(12));$dir=$root.'/'.$folder;if(!mkdir($dir,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог панорамы.'],500);
 try{
  $envExt=image_type_to_extension((int)$envInfo[2],false);$envName='environment.'.$envExt;
  if(!move_uploaded_file($environment['tmp_name'],$dir.'/'.$envName))throw new RuntimeException('Не удалось сохранить панораму окружения.');
  $environmentPath='/uploads/objects360/'.$folder.'/'.$envName;
  $db->beginTransaction();
  $st=$db->prepare('INSERT INTO objects360(title,description,published,environment_path) VALUES(?,?,1,?)');$st->execute([$title,$description,$environmentPath]);$sceneId=(int)$db->lastInsertId();
  $cylinderInsert=$db->prepare('INSERT INTO object360_cylinders(scene_id,title,yaw,pitch,distance,scale,sort_order) VALUES(?,?,?,?,?,?,?)');
  $viewInsert=$db->prepare('INSERT INTO object360_cylinder_views(cylinder_id,direction,image_path,depth_path,width,height) VALUES(?,?,?,?,?,?)');
  foreach($prepared as $i=>$cyl){
   $cylinderInsert->execute([$sceneId,$cyl['title'],$cyl['yaw'],$cyl['pitch'],$cyl['distance'],$cyl['scale'],$i]);$cylinderId=(int)$db->lastInsertId();
   $sub='cylinder-'.$cylinderId;if(!mkdir($dir.'/'.$sub,0755,true))throw new RuntimeException('Не удалось создать каталог цилиндра.');
   foreach($cyl['views'] as $d=>$v){
    $ext=image_type_to_extension((int)getimagesize($v['image']['tmp_name'])[2],false);$imageName=$d.'.'.$ext;$depthName=$d.'-depth.png';
    if(!move_uploaded_file($v['image']['tmp_name'],$dir.'/'.$sub.'/'.$imageName)||!move_uploaded_file($v['depth']['tmp_name'],$dir.'/'.$sub.'/'.$depthName))throw new RuntimeException('Не удалось сохранить ракурс '.$directions[$d].' цилиндра №'.($i+1).'.');
    $base='/uploads/objects360/'.$folder.'/'.$sub.'/';$viewInsert->execute([$cylinderId,$d,$base.$imageName,$base.$depthName,$v['width'],$v['height']]);
   }
  }
  $db->commit();object360_json(['ok'=>true,'id'=>$sceneId,'url'=>'/object360.php?id='.$sceneId,'message'=>'Сфероцилиндрическая панорама создана.']);
 }catch(Throwable $e){if($db->inTransaction())$db->rollBack();foreach(new RecursiveIteratorIterator(new RecursiveDirectoryIterator($dir,FilesystemIterator::SKIP_DOTS),RecursiveIteratorIterator::CHILD_FIRST) as $item){$item->isDir()?@rmdir($item->getPathname()):@unlink($item->getPathname());}@rmdir($dir);error_log('Spherical cylinder panorama: '.$e->getMessage());object360_json(['ok'=>false,'error'=>'Не удалось сохранить панораму: '.$e->getMessage()],500);}
}
$scenes=$db->query('SELECT s.id,s.title,s.created_at,COUNT(DISTINCT c.id) AS cylinders FROM objects360 s LEFT JOIN object360_cylinders c ON c.scene_id=s.id GROUP BY s.id ORDER BY s.id DESC')->fetchAll();
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Сфероцилиндрические панорамы — MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>
body{display:block!important;background:#050b12}.wrap{max-width:1200px;margin:auto;padding:22px}.panel,.cylinder{background:#111d29;border:1px solid #294253;border-radius:13px;padding:16px;margin:14px 0}.field{display:grid;gap:6px;margin:10px 0}.field input,.field textarea,.cylinder input{width:100%;padding:9px;border:1px solid #385166;border-radius:8px;background:#07121d;color:#fff}.grid{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px}.views{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:9px}.view{padding:10px;background:#091521;border:1px solid #294253;border-radius:9px}.view h4{margin:0 0 7px}.view small,.hint{font-size:12px;color:#9ab1c1;line-height:1.5}.btn{border:0;border-radius:8px;padding:10px 15px;background:#087fa6;color:white;font-weight:700;cursor:pointer}.btn.secondary{background:#284354}.btn.danger{background:#743b43}.progress{height:8px;background:#263947;border-radius:8px;overflow:hidden}.progress i{display:block;height:100%;width:0;background:#28b7dd}.status{white-space:pre-wrap;color:#b9d9e8}.list{display:grid;grid-template-columns:repeat(auto-fill,minmax(220px,1fr));gap:10px}.item{padding:12px;background:#0b1722;border:1px solid #294253;border-radius:9px}.item a{color:#7de2ff}@media(max-width:720px){.grid,.views{grid-template-columns:repeat(2,minmax(0,1fr))}.wrap{padding:12px}}@media(max-width:440px){.grid,.views{grid-template-columns:1fr}}
</style></head><body><main class="wrap"><a href="/admin/">← Админка</a><h1>Сфероцилиндрические панорамы</h1><p class="hint">Одна окружающая сфера 360° и несколько независимых цилиндров, расположенных в пространстве. ЛКМ по цилиндру — вращение выбранного цилиндра вокруг собственной оси; перетаскивание по фону — обзор панорамы.</p>
<section class="panel"><h2>Создать панораму</h2><form id="object360-form" enctype="multipart/form-data"><input type="hidden" name="csrf" value="<?=htmlspecialchars($_SESSION['object360_csrf'],ENT_QUOTES)?>"><div class="field"><label>Название панорамы</label><input name="title" required maxlength="160" placeholder="Например, музей техники"></div><div class="field"><label>Описание</label><textarea name="description" rows="2" maxlength="2000"></textarea></div><div class="field"><label>Окружающая эквиректангулярная панорама 2:1</label><input type="file" name="environment" accept="image/jpeg,image/png,image/webp" required><small class="hint">Единственная сфера окружения для всей сцены.</small></div><div id="cylinders"></div><button class="btn secondary" type="button" id="add-cylinder">+ Добавить цилиндр</button><div class="progress"><i id="object360-progress"></i></div><p class="status" id="object360-status">Добавьте хотя бы один цилиндр и загрузите для него шесть ракурсов через 60°.</p><button class="btn" id="object360-create" type="submit">Создать сфероцилиндрическую панораму</button></form></section>
<section class="panel"><h2>Созданные панорамы</h2><div class="list"><?php foreach($scenes as $s):?><div class="item"><b><?=htmlspecialchars($s['title'])?></b><p class="hint"><?=$s['cylinders']?> цилиндров</p><a href="/object360.php?id=<?=(int)$s['id']?>" target="_blank">Открыть просмотр ↗</a></div><?php endforeach;?><?php if(!$scenes):?><p class="hint">Панорам пока нет.</p><?php endif;?></div></section></main><template id="cylinder-template"><section class="cylinder"><div style="display:flex;justify-content:space-between;align-items:center;gap:8px"><h3 class="cylinder-title">Цилиндр</h3><button class="btn danger remove-cylinder" type="button">Удалить</button></div><div class="field"><label>Название цилиндра</label><input class="cyl-title" type="text" maxlength="120" placeholder="Например, двигатель"></div><div class="grid"><div class="field"><label>Азимут, °</label><input class="cyl-yaw" type="number" value="0" min="-360" max="360"></div><div class="field"><label>Высота, °</label><input class="cyl-pitch" type="number" value="0" min="-85" max="85"></div><div class="field"><label>Расстояние</label><input class="cyl-distance" type="number" value="5" min="1" max="40" step=".1"></div><div class="field"><label>Масштаб</label><input class="cyl-scale" type="number" value="1" min=".2" max="5" step=".1"></div></div><p class="hint">Азимут и высота размещают цилиндр в панорамном пространстве. Расстояние — от точки наблюдения. Масштаб меняет его размер.</p><div class="views"></div></section></template><script type="module" src="/assets/object360-admin.js?v=2"></script></body></html>
<?php
declare(strict_types=1);
session_start();
require_once __DIR__.'/../../src/db.php';
if(!($_SESSION['admin']??false)){http_response_code(403);exit('Forbidden');}
$db=db();
if(empty($_SESSION['object360_csrf']))$_SESSION['object360_csrf']=bin2hex(random_bytes(32));
$directions=[
 'front'=>'0° — спереди','right'=>'60°','back'=>'120°','left'=>'180° — сзади','top'=>'240°','bottom'=>'300°'
];
function object360_json(array $data,int $status=200):never{
 http_response_code($status);header('Content-Type: application/json; charset=utf-8');
 echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES);exit;
}
if($_SERVER['REQUEST_METHOD']==='POST'){
 if(!hash_equals($_SESSION['object360_csrf'],(string)($_POST['csrf']??'')))object360_json(['ok'=>false,'error'=>'Сессия истекла. Обновите страницу.'],403);
 $title=trim((string)($_POST['title']??''));
 $description=trim((string)($_POST['description']??''));
 if($title===''||mb_strlen($title)>160)object360_json(['ok'=>false,'error'=>'Укажите название до 160 символов.'],422);
 if(mb_strlen($description)>2000)object360_json(['ok'=>false,'error'=>'Описание слишком длинное.'],422);
 $environment=$_FILES['environment']??null;
 if(!$environment||$environment['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Загрузите окружающую панораму 360°.'],422);
 if($environment['size']>40*1024*1024)object360_json(['ok'=>false,'error'=>'Панорама окружения должна быть меньше 40 МБ.'],422);
 $environmentInfo=@getimagesize($environment['tmp_name']);
 if(!$environmentInfo||!in_array($environmentInfo[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true))object360_json(['ok'=>false,'error'=>'Панорама должна быть JPG, PNG или WebP.'],422);
 if($environmentInfo[0] < $environmentInfo[1]*1.95 || $environmentInfo[0] > $environmentInfo[1]*2.05)object360_json(['ok'=>false,'error'=>'Окружающая панорама должна иметь эквиректангулярное соотношение сторон 2:1.'],422);
 $prepared=[];
 foreach($directions as $direction=>$label){
  $image=$_FILES['image_'.$direction]??null;$depth=$_FILES['depth_'.$direction]??null;
  if(!$image||$image['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Не загружена фотография: '.$label.'.'],422);
  if(!$depth||$depth['error']!==UPLOAD_ERR_OK)object360_json(['ok'=>false,'error'=>'Не создана карта глубины: '.$label.'.'],422);
  if($image['size']>30*1024*1024||$depth['size']>12*1024*1024)object360_json(['ok'=>false,'error'=>'Файл слишком большой. Фото до 30 МБ, глубина до 12 МБ.'],422);
  $info=@getimagesize($image['tmp_name']);$depthInfo=@getimagesize($depth['tmp_name']);
  if(!$info||!in_array($info[2],[IMAGETYPE_JPEG,IMAGETYPE_PNG,IMAGETYPE_WEBP],true))object360_json(['ok'=>false,'error'=>'Неподдерживаемое фото: '.$label.'. Используйте JPG, PNG или WebP.'],422);
  if(!$depthInfo||$depthInfo[2]!==IMAGETYPE_PNG)object360_json(['ok'=>false,'error'=>'Карта глубины должна быть PNG: '.$label.'.'],422);
  if($info[0]<256||$info[1]<256||$info[0]>8192||$info[1]>8192)object360_json(['ok'=>false,'error'=>'Размер фото должен быть от 256 до 8192 пикселей: '.$label.'.'],422);
  if($depthInfo[0]<128||$depthInfo[1]<128)object360_json(['ok'=>false,'error'=>'Карта глубины слишком маленькая: '.$label.'.'],422);
  $prepared[$direction]=['image'=>$image,'depth'=>$depth,'width'=>(int)$info[0],'height'=>(int)$info[1]];
 }
 $root=__DIR__.'/../uploads/objects360';
 if(!is_dir($root)&&!mkdir($root,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог загрузок.'],500);
 $folder=bin2hex(random_bytes(12));$dir=$root.'/'.$folder;
 if(!mkdir($dir,0755,true))object360_json(['ok'=>false,'error'=>'Не удалось создать каталог объекта.'],500);
 $saved=[];
 try{
  foreach($prepared as $direction=>$files){
   $imageExt=image_type_to_extension((int)getimagesize($files['image']['tmp_name'])[2],false);
   $imageName=$direction.'.'.$imageExt;$depthName=$direction.'-depth.png';
   if(!move_uploaded_file($files['image']['tmp_name'],$dir.'/'.$imageName))throw new RuntimeException('Не удалось сохранить фото '.$directions[$direction]);
   if(!move_uploaded_file($files['depth']['tmp_name'],$dir.'/'.$depthName))throw new RuntimeException('Не удалось сохранить глубину '.$directions[$direction]);
   $saved[$direction]=['image'=>'/uploads/objects360/'.$folder.'/'.$imageName,'depth'=>'/uploads/objects360/'.$folder.'/'.$depthName,'width'=>$files['width'],'height'=>$files['height']];
  }
  $environmentExt=image_type_to_extension((int)$environmentInfo[2],false);
  $environmentName='environment.'.$environmentExt;
  if(!move_uploaded_file($environment['tmp_name'],$dir.'/'.$environmentName))throw new RuntimeException('Не удалось сохранить окружающую панораму.');
  $environmentPath='/uploads/objects360/'.$folder.'/'.$environmentName;
  $db->beginTransaction();
  $st=$db->prepare('INSERT INTO objects360(title,description,published,environment_path) VALUES(?,?,1,?)');$st->execute([$title,$description,$environmentPath]);$id=(int)$db->lastInsertId();
  $ins=$db->prepare('INSERT INTO object360_views(object_id,direction,image_path,depth_path,width,height) VALUES(?,?,?,?,?,?)');
  foreach($saved as $direction=>$v)$ins->execute([$id,$direction,$v['image'],$v['depth'],$v['width'],$v['height']]);
  $db->commit();
  object360_json(['ok'=>true,'id'=>$id,'url'=>'/object360.php?id='.$id,'message'=>'Объект создан.']);
 }catch(Throwable $e){
  if($db->inTransaction())$db->rollBack();
  foreach(glob($dir.'/*')?:[] as $file)if(is_file($file))@unlink($file);
  @rmdir($dir);
  error_log('Object360 create: '.$e->getMessage());
  object360_json(['ok'=>false,'error'=>$e->getMessage()],500);
 }
}
$objects=$db->query('SELECT o.id,o.title,o.created_at,COUNT(v.id) AS views FROM objects360 o LEFT JOIN object360_views v ON v.object_id=o.id GROUP BY o.id ORDER BY o.id DESC')->fetchAll();
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Объекты 360° — MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>
body{display:block!important;background:#050b12}.wrap{max-width:1180px;margin:auto;padding:24px}.panel{background:#111d29;border:1px solid #294253;border-radius:14px;padding:18px;margin:16px 0}.directions{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:12px}.view{background:#0a141e;border:1px solid #284354;border-radius:10px;padding:12px;min-width:0}.view h3{font-size:15px;margin:0 0 8px}.view input{width:100%;font-size:12px}.view small,.hint{color:#9ab1c1;font-size:12px;line-height:1.5}.field{display:grid;gap:7px;margin:10px 0}.field input,.field textarea{width:100%;padding:11px;border:1px solid #385166;border-radius:8px;background:#07121d;color:#fff}.btn{border:0;border-radius:9px;padding:11px 16px;background:#087fa6;color:#fff;font-weight:700;cursor:pointer}.btn:disabled{opacity:.5;cursor:wait}.progress{height:8px;border-radius:8px;background:#263947;overflow:hidden}.progress i{display:block;width:0;height:100%;background:#28b7dd;transition:width .2s}.status{white-space:pre-wrap;color:#b9d9e8;margin:10px 0}.list{display:grid;grid-template-columns:repeat(auto-fill,minmax(220px,1fr));gap:10px}.item{padding:12px;background:#0b1722;border:1px solid #294253;border-radius:10px}.item a{color:#7de2ff}@media(max-width:700px){.directions{grid-template-columns:repeat(2,minmax(0,1fr))}.wrap{padding:14px}}@media(max-width:440px){.directions{grid-template-columns:1fr}}
</style></head><body><main class="wrap"><a href="/admin/">← Админка</a><h1>Объекты 360°</h1><p class="hint">Самостоятельная панорама с объектом в центре и окружающим пространством 360°.</p>
<section class="panel"><h2>Создать объект</h2><form id="object360-form" enctype="multipart/form-data"><input type="hidden" name="csrf" value="<?=htmlspecialchars($_SESSION['object360_csrf'],ENT_QUOTES)?>"><div class="field"><label>Название объекта</label><input name="title" required maxlength="160" placeholder="Например, двигатель INNOVERT"></div><div class="field"><label>Описание</label><textarea name="description" rows="2" maxlength="2000" placeholder="Краткое описание"></textarea></div><h3>Окружение вокруг объекта</h3><div class="field"><label>Панорама окружения 360° × 180° (эквиректангулярная, 2:1)</label><input type="file" name="environment" accept="image/jpeg,image/png,image/webp" required><small class="hint">Это самостоятельный фон пространства. Он будет охватывать объект со всех сторон и поворачиваться вместе с обзором камеры. Загружайте обычную бесшовную панораму 2:1.</small></div><h3>Шесть ракурсов вокруг цилиндра</h3><div class="directions"><?php foreach($directions as $key=>$label):?><div class="view"><h3><?=$label?></h3><input type="file" name="image_<?=$key?>" accept="image/jpeg,image/png,image/webp" required><small>Ракурс <?=$label?>. Снимайте на одной высоте, обходя объект по кругу; одинаковые масштаб, расстояние и центр.</small><div data-depth-preview-wrap hidden><img data-depth-preview="<?=$key?>" alt="Карта глубины <?=$label?>" style="width:100%;margin-top:8px;border-radius:6px"></div></div><?php endforeach;?></div><p class="hint">Сделайте шесть снимков через каждые 60° на одном горизонтальном уровне. Не снимайте сверху и снизу. Объект должен занимать одинаковую площадь кадра, оставаться по центру; желательно одно освещение и одинаковая экспозиция. Фон лучше однотонный или прозрачный.</p><div class="progress"><i id="object360-progress"></i></div><p class="status" id="object360-status" role="status">Загрузите панораму окружения и шесть фотографий объекта. Карты глубины будут рассчитаны автоматически в браузере.</p><button class="btn" id="object360-create" type="submit">Создать объект и карты глубины</button></form></section>
<section class="panel"><h2>Созданные объекты</h2><div class="list"><?php foreach($objects as $o):?><div class="item"><b><?=htmlspecialchars($o['title'])?></b><p class="hint"><?=$o['views']?> / 6 проекций</p><a href="/object360.php?id=<?=(int)$o['id']?>" target="_blank">Открыть просмотр ↗</a></div><?php endforeach;?><?php if(!$objects):?><p class="hint">Объектов пока нет.</p><?php endif;?></div></section></main><script type="module" src="/assets/object360-admin.js?v=1"></script></body></html>
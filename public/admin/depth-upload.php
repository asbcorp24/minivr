<?php
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/gallery-auto-depth.php';
header('Content-Type: application/json; charset=utf-8');
if(!($_SESSION['admin']??false)){http_response_code(403);echo json_encode(['error'=>'Доступ запрещён']);exit;}
if($_SERVER['REQUEST_METHOD']!=='POST'){http_response_code(405);exit;}
try{
 $desktop=isset($_POST['desktop_csrf']);
 if($desktop){
  $token=(string)$_POST['desktop_csrf'];
  $valid=false;
  foreach(['desktop_description_csrf','desktop_audio_csrf'] as $key){
   if(!empty($_SESSION[$key])&&hash_equals($_SESSION[$key],$token))$valid=true;
  }
  if(!$valid){http_response_code(403);echo json_encode(['error'=>'Неверный защитный токен']);exit;}
 }
 $auto=($_POST['auto_gallery']??'')==='1';
 if($auto&& (empty($_SESSION['panorama_gallery_csrf'])||!hash_equals($_SESSION['panorama_gallery_csrf'],(string)($_POST['csrf']??'')))){http_response_code(403);echo json_encode(['error'=>'Неверный защитный токен']);exit;}
 $id=(int)($_POST['id']??0);
 if($auto&&($_POST['action']??'')==='check'){
  $result=galleryAutoDepthStep(db(),$id,(string)($_POST['expected_image']??''),__DIR__.'/..');
  echo json_encode(['ok'=>true]+$result,JSON_UNESCAPED_UNICODE);exit;
 }
 $q=db()->prepare('SELECT id,image,projection,stereo,effects FROM panoramas WHERE id=?');$q->execute([$id]);$p=$q->fetch();
 if(!$p||$p['projection']!=='360'||$p['stereo']!=='mono')throw new RuntimeException('Требуется сохранённая моно-панорама 360°');
 $effects=json_decode($p['effects']??'{}',true)?:[];
 if($auto){
  if($p['image']!==(string)($_POST['expected_image']??''))throw new RuntimeException('Изображение изменилось во время генерации.');
  if(galleryAutoDepthExists($effects,__DIR__.'/..')){
   $result=galleryAutoDepthStep(db(),$id,$p['image'],__DIR__.'/..');
   if($result['needsDepth'])throw new RuntimeException('Карта изменилась. Повторите обработку.');
   echo json_encode(['ok'=>true,'url'=>$result['effects']['parallaxDepth'],'effects'=>$result['effects'],'reused'=>true],JSON_UNESCAPED_UNICODE);exit;
  }
 }
 $isManual=($_POST['manual']??'')==='1';
 $action=(string)($_POST['action']??'');
 $ownedPath=static fn($path): bool => is_string($path)&&preg_match('~^/uploads/depth/p'.$id.'-[a-f0-9]{16}\\.png$~D',$path)===1;
 if($action==='restore'){
  $original=$effects['parallaxDepthOriginal']??null;
  if(!$ownedPath($original)||!is_file(__DIR__.'/..'.$original))throw new RuntimeException('Исходная карта глубины не найдена');
  $current=$effects['parallaxDepth']??null;
  $effects['parallaxDepth']=$original;unset($effects['parallaxDepthOriginal']);
  if(isset($effects['parallaxOriginalBands'])){foreach($effects['parallaxOriginalBands'] as $key=>$value)$effects[$key]=$value;unset($effects['parallaxOriginalBands']);}
  $q=db()->prepare('UPDATE panoramas SET effects=? WHERE id=?');$q->execute([json_encode($effects,JSON_UNESCAPED_UNICODE),$id]);
  if($ownedPath($current)&&$current!==$original)@unlink(__DIR__.'/..'.$current);
  echo json_encode(['ok'=>true,'url'=>$original,'thresholds'=>$effects['parallaxThresholds']??null,'skySeparate'=>$effects['parallaxSkySeparate']??false]);exit;
 }
 if(!isset($_FILES['depth'])||$_FILES['depth']['error']!==UPLOAD_ERR_OK)throw new RuntimeException('Карта глубины не загружена');
 $f=$_FILES['depth'];
 if($f['size']>4*1024*1024)throw new RuntimeException('Карта глубины превышает 4 МБ');
 $info=@getimagesize($f['tmp_name']);
 if(!$info||$info[2]!==IMAGETYPE_PNG||$info[0]<128||$info[1]<64||$info[0]!==$info[1]*2||$info[0]>2048)throw new RuntimeException('Ожидается PNG карта глубины 2:1, не более 2048 пикселей');
 // Prevent obsolete cached editors from silently downsampling a newer map.
 if($isManual){
  $previous=$effects['parallaxDepth']??null;
  if($ownedPath($previous)){
   $previousInfo=@getimagesize(__DIR__.'/..'.$previous);
   if($previousInfo&&($info[0]<$previousInfo[0]||$info[1]<$previousInfo[1]))throw new RuntimeException('Редактор уменьшает карту глубины. Обновите страницу и повторите сохранение.');
  }
 }
 $groups=max(2,min(12,(int)($_POST['groups']??12)));
 $thresholds=null;$sky=false;
 if(isset($_POST['thresholds'])){
  $thresholds=json_decode((string)$_POST['thresholds'],true);
  if(!is_array($thresholds)||count($thresholds)!==$groups-1)throw new RuntimeException('Неверные границы слоёв');
  $prev=0;foreach($thresholds as $v){if(!is_int($v)||$v<1||$v>254||$v<=$prev)throw new RuntimeException('Границы должны возрастать');$prev=$v;}
  $sky=($_POST['skySeparate']??'')==='1';
  if($sky&&$thresholds[0]!==1)throw new RuntimeException('Неверная граница неба');
 }
 $dir=__DIR__.'/../uploads/depth';if(!is_dir($dir)&&!mkdir($dir,0755,true))throw new RuntimeException('Невозможно создать каталог');
 $name='p'.$id.'-'.bin2hex(random_bytes(8)).'.png';
 if(!move_uploaded_file($f['tmp_name'],$dir.'/'.$name))throw new RuntimeException('Ошибка сохранения');
 $old=$effects['parallaxDepth']??null;
 $original=$effects['parallaxDepthOriginal']??null;
 if($isManual){
  if(!$ownedPath($original)&&$ownedPath($old)){$effects['parallaxDepthOriginal']=$old;$effects['parallaxOriginalBands']=['parallaxThresholds'=>$effects['parallaxThresholds']??null,'parallaxSkySeparate'=>$effects['parallaxSkySeparate']??false,'parallaxGroups'=>$effects['parallaxGroups']??12];}
  // The editor's masks are based on these settings. Persist them together
  // with the corrected PNG so the next panorama view uses the same layers.
  if(isset($_POST['groups'])){$effects['parallaxGroups']=max(2,min(12,(int)$_POST['groups']));$effects['parallaxGroupsEditorVersion']=2;}
  if(isset($_POST['nonlinear']))$effects['parallaxNonlinear']=$_POST['nonlinear']==='1';
  if(isset($_POST['nonlinearStrength']))$effects['parallaxNonlinearStrength']=max(0,min(100,(int)$_POST['nonlinearStrength']));
 }else{
  unset($effects['parallaxDepthOriginal'],$effects['parallaxOriginalBands'],$effects['parallaxThresholds'],$effects['parallaxSkySeparate']);
 }
 if($thresholds!==null){$effects['parallaxThresholds']=$thresholds;$effects['parallaxSkySeparate']=$sky;$effects['parallaxGroups']=$groups;$effects['parallaxGroupsEditorVersion']=2;}
 $effects['parallaxDepth']='/uploads/depth/'.$name;
 $effects['parallaxEnabled']=true;
 $effects['parallaxStrength']=max(0,min(100,(int)($_POST['strength']??($desktop?($effects['parallaxStrength']??25):25))));
 if($auto)$effects=galleryAutoEnableEffects($effects);
 try{
  if($auto){
   $q=db()->prepare('UPDATE panoramas SET effects=? WHERE id=? AND image=? AND effects=?');
   $q->execute([json_encode($effects,JSON_UNESCAPED_UNICODE|JSON_THROW_ON_ERROR),$id,$p['image'],$p['effects']]);
   if($q->rowCount()!==1)throw new RuntimeException('Изображение или настройки изменились. Повторите обработку.');
  }else{
   $q=db()->prepare('UPDATE panoramas SET effects=? WHERE id=?');$q->execute([json_encode($effects,JSON_UNESCAPED_UNICODE),$id]);
  }
 }catch(Throwable $e){@unlink($dir.'/'.$name);throw $e;}
 if($ownedPath($old)&&$old!==($effects['parallaxDepthOriginal']??null))@unlink(__DIR__.'/..'.$old);
 if(!$isManual&&$ownedPath($original)&&$original!==$old)@unlink(__DIR__.'/..'.$original);
 echo json_encode(['ok'=>true,'url'=>$effects['parallaxDepth'],'thresholds'=>$effects['parallaxThresholds']??null,'skySeparate'=>$effects['parallaxSkySeparate']??false,'effects'=>$effects]);
}catch(Throwable $e){http_response_code(400);echo json_encode(['error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);}

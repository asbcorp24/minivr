<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/tour-categories.php';
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: public, max-age=30');
header('X-Content-Type-Options: nosniff');
$db=db();tourCategoryEnsureSchema($db);
$action=(string)($_GET['action']??'catalog');
$id=filter_var($_GET['id']??null,FILTER_VALIDATE_INT,['options'=>['min_range'=>1]]);
function output(array $data):never { echo json_encode($data,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_INVALID_UTF8_SUBSTITUTE);exit; }
function publicUrl(?string $path):?string {
 if(!$path)return null;
 if(str_starts_with($path,'/'))return $path;
 // Stored absolute URLs from the original site must resolve locally when
 // the corresponding managed asset has been copied to this server.
 if(preg_match('~^https?://~i',$path)){
  $parts=parse_url($path);
  $relative=$parts['path']??'';
  if(in_array(strtolower($parts['host']??''),['vr.specdpo.ru'],true)&&preg_match('~^/(uploads|tiles)/~',$relative)){
   $root=realpath(__DIR__.'/..');$file=realpath($root.$relative);
   if($file&&str_starts_with($file,$root.DIRECTORY_SEPARATOR)&&is_file($file))return $relative.(isset($parts['query'])?'?'.$parts['query']:'');
  }
  return $path;
 }
 return '/'.ltrim($path,'/');
}
function versionedMedia(?string $path):?string {
 $url=publicUrl($path);
 if(!$url||!str_starts_with($url,'/')||str_starts_with($url,'//'))return $url;
 $part=parse_url($url,PHP_URL_PATH);
 if(!$part||!preg_match('~^/(uploads|tiles)/~',$part))return $url;
 $root=realpath(__DIR__.'/..');$file=realpath($root.$part);
 if(!$file||!str_starts_with($file,$root.DIRECTORY_SEPARATOR)||!is_file($file))return $url;
 $stamp=filemtime($file).'-'.filesize($file);
 return $url.(str_contains($url,'?')?'&':'?').'v='.$stamp;
}
function versionEffects(array $fx):array{
 foreach(['parallaxDepth','parallaxDepthOriginal','parallaxWaterMask','parallaxFoliageMask','waterMask','foliageMask','manualWaterMask','manualFoliageMask'] as $k)
  if(isset($fx[$k])&&is_string($fx[$k]))$fx[$k]=versionedMedia($fx[$k]);
 return $fx;
}
function tilesManifest(?string $image,string $projection,string $stereo):?string {
 if($projection!=='360'||$stereo!=='mono'||!$image)return null;
 $name=pathinfo(basename(parse_url($image,PHP_URL_PATH)?:''),PATHINFO_FILENAME);
 if(!$name||!preg_match('/^[a-zA-Z0-9_.-]+$/D',$name))return null;
 $relative='/tiles/'.$name.'/manifest.json';
 return is_file(__DIR__.'/..'.$relative)?versionedMedia($relative):null;
}
function sceneObjects(PDO $db,int $panoramaId):array {
 $exists=dbTableExists($db,'panorama_3d_objects');
 if(!$exists)return [];
 $q=$db->prepare('SELECT id,name,file_url,format,settings,sort_order FROM panorama_3d_objects WHERE panorama_id=? ORDER BY sort_order,id');
 $q->execute([$panoramaId]);$items=[];
 foreach($q->fetchAll(PDO::FETCH_ASSOC) as $row){
  $settings=json_decode($row['settings']??'{}',true)?:[];
  if(($settings['visible']??true)===false)continue;
  $items[]=['id'=>(int)$row['id'],'name'=>$row['name'],'url'=>versionedMedia($row['file_url']),'format'=>strtolower($row['format']),'settings'=>$settings,'sort_order'=>(int)$row['sort_order']];
 }
 return $items;
}
if($action==='catalog'){
 $panoramas=$db->query('SELECT id,title,preview,projection,stereo FROM panoramas WHERE published=1 ORDER BY id DESC')->fetchAll(PDO::FETCH_ASSOC);
 $tours=$db->query('SELECT t.id,t.title,t.description,t.cover,t.category_id,c.title AS category_title FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) ORDER BY t.id DESC')->fetchAll(PDO::FETCH_ASSOC);
 $categories=tourCategoryRows($db,true);
 foreach($panoramas as &$p)$p['preview']=versionedMedia($p['preview']);unset($p);
 foreach($tours as &$t)$t['cover']=publicUrl($t['cover']);unset($t);
 output(['version'=>1,'categories'=>$categories,'panoramas'=>$panoramas,'tours'=>$tours]);
}
if($action==='music'){
 $exists=dbTableExists($db,'music_tracks');
 $tracks=$exists?$db->query('SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id')->fetchAll(PDO::FETCH_ASSOC):[];
 foreach($tracks as &$track)$track['file_path']=versionedMedia($track['file_path']);unset($track);
 output(['version'=>1,'tracks'=>$tracks]);
}
if($action==='panorama'&&$id){
 $q=$db->prepare('SELECT id,title,description,image,preview,projection,stereo,effects FROM panoramas WHERE id=? AND published=1');
 $q->execute([$id]);$p=$q->fetch(PDO::FETCH_ASSOC);
 if(!$p){http_response_code(404);output(['error'=>'not_found']);}
 $p['image']=versionedMedia($p['image']);$p['preview']=versionedMedia($p['preview']);
 $p['tiles_manifest']=tilesManifest($p['image'],(string)$p['projection'],(string)$p['stereo']);
 $p['effects']=versionEffects(json_decode($p['effects']??'{}',true)?:[]);
 $p['objects']=sceneObjects($db,(int)$p['id']);
 output(['version'=>1,'panorama'=>$p]);
}
if($action==='tour'&&$id){
 $q=$db->prepare('SELECT t.id,t.title,t.description,t.cover,t.start_scene_id,t.category_id,c.title AS category_title FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL)');$q->execute([$id]);$tour=$q->fetch(PDO::FETCH_ASSOC);
 if(!$tour){http_response_code(404);output(['error'=>'not_found']);}
 $tour['cover']=publicUrl($tour['cover']);
 $q=$db->prepare('SELECT s.id,s.panorama_id,COALESCE(NULLIF(s.title,\'\'),p.title) title,p.description,s.duration_seconds,s.guided_points,s.scene_audio,s.camera_keyframes,s.geo_lat,s.geo_lng,s.start_yaw,s.start_pitch,s.start_fov,p.image,p.preview,p.projection,p.stereo,p.effects FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? AND p.published=1 ORDER BY s.sort_order,s.id');
 $q->execute([$id]);$scenes=$q->fetchAll(PDO::FETCH_ASSOC);
 $visibleIds=[];
 foreach($scenes as &$s){
  $visibleIds[(int)$s['id']]=true;
  $s['image']=versionedMedia($s['image']);$s['preview']=versionedMedia($s['preview']);
  $s['tiles_manifest']=tilesManifest($s['image'],(string)$s['projection'],(string)$s['stereo']);
  $s['scene_audio']=versionedMedia($s['scene_audio']);
  $s['camera_keyframes']=json_decode($s['camera_keyframes']??'[]',true)?:[];
  $s['guided_points']=json_decode($s['guided_points']??'[]',true)?:[];
  $s['effects']=versionEffects(json_decode($s['effects']??'{}',true)?:[]);
  $s['objects']=sceneObjects($db,(int)$s['panorama_id']);
 }unset($s);
 $q=$db->prepare('SELECT h.*,target.panorama_id target_panorama_id FROM hotspots h JOIN tour_scenes s ON s.id=h.scene_id JOIN panoramas p ON p.id=s.panorama_id LEFT JOIN tour_scenes target ON target.id=h.target_scene_id WHERE s.tour_id=? AND p.published=1 ORDER BY h.id');
 $q->execute([$id]);
 $hotspots=[];
 foreach($q->fetchAll(PDO::FETCH_ASSOC) as $h){
  if(!isset($visibleIds[(int)$h['scene_id']]))continue;
  if($h['type']==='scene'&&!isset($visibleIds[(int)($h['target_scene_id']??0)]))continue;
  if($h['type']==='image'){$h['content']=publicUrl($h['content']);$h['depth_map']=publicUrl($h['depth_map']??null);}
  $hotspots[]=$h;
 }
 output(['version'=>1,'tour'=>$tour,'scenes'=>$scenes,'hotspots'=>$hotspots]);
}
http_response_code(400);output(['error'=>'bad_request']);

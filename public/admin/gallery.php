<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/panorama-thumbnails.php';
require_once __DIR__.'/../../src/panorama-cleanup.php';
require_once __DIR__.'/../../src/upload.php';
require_once __DIR__.'/../../src/tiles.php';
require_once __DIR__.'/../../src/gallery-save.php';

$ajaxSave=$_SERVER['REQUEST_METHOD']==='POST'&&($_POST['action']??'')==='save'&&($_POST['async']??'')==='1';
function gallerySaveReply(array $payload,int $status=200):void {
    http_response_code($status);
    header('Content-Type: application/json; charset=utf-8');
    header('Cache-Control: no-store');
    echo json_encode($payload,JSON_UNESCAPED_UNICODE|JSON_INVALID_UTF8_SUBSTITUTE);exit;
}
if (!($_SESSION['admin'] ?? false)) {
    if($ajaxSave)gallerySaveReply(['ok'=>false,'error'=>'Сеанс истёк. Войдите в админку повторно.'],403);
    header('Location:/admin/'); exit;
}
if (empty($_SESSION['panorama_gallery_csrf'])) $_SESSION['panorama_gallery_csrf']=bin2hex(random_bytes(32));
$db=db();
$message='';
$error='';

if ($_SERVER['REQUEST_METHOD']==='POST') {
    if (!hash_equals($_SESSION['panorama_gallery_csrf'], (string)($_POST['csrf'] ?? ''))) {
        if($ajaxSave)gallerySaveReply(['ok'=>false,'error'=>'Неверный защитный токен. Обновите страницу после сохранения своих правок.'],403);
        http_response_code(403); exit('Неверный защитный токен');
    }
    $id=(int)($_POST['id'] ?? 0);
    $action=(string)($_POST['action'] ?? '');
    if ($action==='bulk_parallax') {
        try {
            $patch=[];
            foreach(['parallaxStrength'=>[0,100],'parallaxAutoAmplitude'=>[0,100],'parallaxAutoSpeed'=>[0.1,3]] as $key=>$limits){
                if(!isset($_POST['apply'][$key]))continue;
                $raw=$_POST[$key]??null;
                if(!is_numeric($raw)||!is_finite((float)$raw)||(float)$raw<$limits[0]||(float)$raw>$limits[1])throw new RuntimeException('Некорректное значение параметра.');
                $patch[$key]=$key==='parallaxAutoSpeed'?(float)$raw:(int)$raw;
            }
            if(!$patch)throw new RuntimeException('Отметьте хотя бы один параметр.');
            $scope=$_POST['scope']??'';
            if(!in_array($scope,['all','selected'],true))throw new RuntimeException('Выберите область применения.');
            $ids=array_fill_keys(array_map('intval',explode(',',(string)($_POST['selected_ids']??''))),true);
            unset($ids[0]);
            if($scope==='selected'&&!$ids)throw new RuntimeException('Выберите панорамы.');
            $db->beginTransaction();
            $rows=$db->query("SELECT id,effects FROM panoramas WHERE projection='360' AND stereo='mono'")->fetchAll();
            $update=$db->prepare('UPDATE panoramas SET effects=? WHERE id=?');
            $changed=0;
            foreach($rows as $row){
                if($scope==='selected'&&!isset($ids[(int)$row['id']]))continue;
                $fx=json_decode((string)($row['effects']??'{}'),true,512,JSON_THROW_ON_ERROR);
                if(!is_array($fx))throw new RuntimeException('Некорректные настройки панорамы.');
                $next=array_replace($fx,$patch);
                if($next===$fx)continue;
                $update->execute([json_encode($next,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR),(int)$row['id']]);
                $changed++;
            }
            $db->commit();
            header('Location:/admin/gallery.php?bulk_saved='.$changed);exit;
        }catch(Throwable $e){
            if($db->inTransaction())$db->rollBack();
            $error='Массовое изменение не выполнено: '.$e->getMessage();
        }
    } else {
    $find=$db->prepare('SELECT id,title,description,image,effects,projection,stereo FROM panoramas WHERE id=?');
    $find->execute([$id]);
    $current=$find->fetch();
    if (!$current) { if($ajaxSave)gallerySaveReply(['ok'=>false,'error'=>'Панорама не найдена'],404); http_response_code(404); exit('Панорама не найдена'); }

    if ($action==='save') {
        $title=trim((string)($_POST['title'] ?? ''));
        $description=trim((string)($_POST['description'] ?? ''));
        $rawTags=preg_split('/[,;\\n\\r]+/u',(string)($_POST['tags'] ?? '')) ?: [];
        $tags=[];
        foreach($rawTags as $tag){
            $tag=trim(preg_replace('/\\s+/u',' ',$tag) ?? $tag);
            if($tag==='') continue;
            $key=function_exists('mb_strtolower')?mb_strtolower($tag,'UTF-8'):strtolower($tag);
            $tags[$key]=$tag;
        }
        $tags=array_values($tags);
        $tagLength=static fn(string $value):int=>function_exists('mb_strlen')?mb_strlen($value,'UTF-8'):strlen($value);
        if ($title==='' || $tagLength($title)>300) {
            $error='Название должно содержать от 1 до 300 символов.';
        } elseif ($tagLength($description)>4000) {
            $error='Описание не должно превышать 4000 символов.';
        } elseif (count($tags)>20 || array_filter($tags,static fn($tag)=>$tagLength($tag)>40)) {
            $error='Можно добавить не более 20 тегов длиной до 40 символов каждый.';
        } else {
            $stage='начало транзакции';
            try {
                $db->beginTransaction();
                $stage='сохранение названия, описания и эффектов';
                $effects=json_decode((string)($current['effects']??'{}'),true);
                if(!is_array($effects))$effects=[];
                if(($current['projection']??'')==='360'&&($current['stereo']??'')==='mono'){
                    $effects['parallaxEnabled']=isset($_POST['parallaxEnabled']);
                    $effects['parallaxStrength']=max(0,min(100,(int)($_POST['parallaxStrength']??75)));
                    $effects['parallaxMode']=in_array($_POST['parallaxMode']??'hybrid',['hybrid','mesh'],true)?$_POST['parallaxMode']:'hybrid';
                    $effects['parallaxGroups']=max(2,min(12,(int)($_POST['parallaxGroups']??12)));
                    $effects['parallaxMotionStrength']=max(0,min(200,(int)($_POST['parallaxMotionStrength']??100)));
                    $effects['parallaxRotationStrength']=max(0,min(200,(int)($_POST['parallaxRotationStrength']??100)));
                    $effects['parallaxNonlinear']=isset($_POST['parallaxNonlinear']);
                    $effects['parallaxNonlinearStrength']=max(0,min(100,(int)($_POST['parallaxNonlinearStrength']??50)));
                    $effects['parallaxMicroMotion']=isset($_POST['parallaxMicroMotion']);
                    $effects['rotation']=isset($_POST['rotation']);
                    $effects['rotationSpeed']=max(0,min(10,(float)($_POST['rotationSpeed']??1)));
                    $effects['hideSeamDuringRotation']=isset($_POST['hideSeamDuringRotation']);
                }
                $q=$db->prepare('UPDATE panoramas SET title=?, description=?, effects=? WHERE id=?');
                $q->execute([$title,$description,json_encode($effects,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR),$id]);
                $stage='сохранение тегов';
                $tags=galleryReplaceTags($db,$id,$tags);
                $stage='фиксация изменений';
                $db->commit();
                if($ajaxSave)gallerySaveReply(['ok'=>true,'id'=>$id,'title'=>$title,'description'=>$description,'tags'=>$tags,'effects'=>$effects]);
                header('Location:/admin/gallery.php?id='.$id.'&saved=1'); exit;
            } catch(Throwable $e) {
                if($db->inTransaction())$db->rollBack();
                $reference=bin2hex(random_bytes(6));
                error_log('MiniVR gallery save '.$reference.' panorama '.$id.' stage '.$stage.': '.$e->getMessage());
                $code=$e instanceof PDOException?(string)($e->errorInfo[0]??$e->getCode()):'APP';
                $native=$e instanceof PDOException?(int)($e->errorInfo[1]??0):0;
                $error='Не удалось сохранить панораму: '.$stage.'. Код '.$code.($native?' / '.$native:'').'. ID ошибки: '.$reference;
            }
        }
        if($ajaxSave)gallerySaveReply(['ok'=>false,'error'=>$error?:'Не удалось сохранить изменения.'],422);
        $_GET['id']=$id;
    } elseif ($action==='replace_image') {
        $pending=null;
        $async=($_POST['async']??'')==='1';
        if($async){session_write_close();header('Content-Type: application/json; charset=utf-8');header('Cache-Control: no-store');ignore_user_abort(true);}
        try {
            $file=$_FILES['image']??[];
            if(($file['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_OK)throw new RuntimeException('Выберите изображение. Проверьте ограничение размера загрузки.');
            $name=storeUploadedImage($file,UPLOAD_DIR);
            $pending='/uploads/'.$name;
            $dimensions=@getimagesize(UPLOAD_DIR.'/'.$name);
            if(!$dimensions)throw new RuntimeException('Не удалось прочитать изображение.');
            $warnings=[];
            if(!panoramaCreateThumbnails($pending))$warnings[]='Превью недоступно: используется оригинал';
            if($current['projection']==='360'&&$current['stereo']==='mono'&&!buildPanoramaTiles(UPLOAD_DIR.'/'.$name,__DIR__.'/../tiles/'.pathinfo($name,PATHINFO_FILENAME)))$warnings[]='Тайлы недоступны: используется оригинал';
            $effects=json_decode((string)$current['effects'],true);
            if(!is_array($effects))$effects=[];
            foreach(['parallaxDepth','parallaxDepthOriginal','parallaxFoliageMask','parallaxWaterMask'] as $key)$effects[$key]=null;
            $effects['parallaxEnabled']=false;
            $effects['parallaxMicroMotion']=false;
            $effects['parallaxWaterMotion']=false;
            foreach(['masks','waterPolygon','flowArrows','lamps'] as $key)$effects[$key]=[];
            $db->beginTransaction();
            $q=$db->prepare('UPDATE panoramas SET image=?,preview=?,effects=? WHERE id=? AND image=?');
            $q->execute([$pending,panoramaThumbnailUrl($pending,'card'),json_encode($effects,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR),$id,$current['image']]);
            if($q->rowCount()!==1)throw new RuntimeException('Панорама была изменена другим запросом. Обновите страницу.');
            $db->commit();
            $pending=null;
            try{panoramaRemoveUnreferenced($db,(string)$current['image']);}catch(Throwable $cleanup){error_log('MiniVR gallery image cleanup: '.$cleanup->getMessage());}
            if($async){echo json_encode(['ok'=>true,'id'=>$id,'image'=>'/uploads/'.$name,'src'=>panoramaThumbnailUrl('/uploads/'.$name,'card') ?: '/uploads/'.$name,'effects'=>$effects,'warnings'=>$warnings,'width'=>(int)$dimensions[0],'height'=>(int)$dimensions[1]],JSON_UNESCAPED_UNICODE|JSON_INVALID_UTF8_SUBSTITUTE);exit;}
            header('Location:/admin/gallery.php?id='.$id.'&replaced=1');exit;
        }catch(Throwable $e){
            if($db->inTransaction())$db->rollBack();
            if($pending!==null){try{panoramaRemoveUnreferenced($db,$pending);}catch(Throwable $cleanup){error_log('MiniVR gallery upload cleanup: '.$cleanup->getMessage());}}
            error_log('MiniVR gallery replacement: '.$e->getMessage());
            $error='Не удалось заменить изображение: '.$e->getMessage();
            if($async){http_response_code(400);echo json_encode(['ok'=>false,'error'=>$error],JSON_UNESCAPED_UNICODE|JSON_INVALID_UTF8_SUBSTITUTE);exit;}
            $_GET['id']=$id;
        }
    } elseif ($action==='delete') {
        $image=(string)$current['image'];
        try {
            $db->beginTransaction();
            $sceneQ=$db->prepare('SELECT id FROM tour_scenes WHERE panorama_id=?');
            $sceneQ->execute([$id]);
            $sceneIds=array_map('intval',$sceneQ->fetchAll(PDO::FETCH_COLUMN));
            if ($sceneIds) {
                $marks=implode(',',array_fill(0,count($sceneIds),'?'));
                $db->prepare("UPDATE tours SET start_scene_id=NULL WHERE start_scene_id IN ($marks)")->execute($sceneIds);
                $db->prepare("DELETE FROM hotspots WHERE scene_id IN ($marks)")->execute($sceneIds);
                $db->prepare("DELETE FROM tour_scenes WHERE id IN ($marks)")->execute($sceneIds);
            }
            $db->prepare("DELETE FROM embed_links WHERE kind='panorama' AND target_id=?")->execute([$id]);
            $db->prepare('DELETE FROM panorama_tag_map WHERE panorama_id=?')->execute([$id]);
            $db->prepare('DELETE FROM panoramas WHERE id=?')->execute([$id]);
            $db->exec('DELETE FROM panorama_tags WHERE id NOT IN (SELECT tag_id FROM panorama_tag_map)');
            $db->commit();
            panoramaRemoveUnreferenced($db,$image);
            header('Location:/admin/gallery.php?deleted=1'); exit;
        } catch (Throwable $e) {
            if ($db->inTransaction()) $db->rollBack();
            error_log('MiniVR panorama gallery delete: '.$e->getMessage());
            $error='Не удалось удалить панораму. Проверьте журнал ошибок сервера.';
        }
    } else {
        http_response_code(400); exit('Неизвестное действие');
    }
    }
}

if(isset($_GET['bulk_saved'])) $message='Настройки обновлены. Изменено панорам: '.max(0,(int)$_GET['bulk_saved']).'.';
if (isset($_GET['replaced'])) $message='Изображение заменено. Карта глубины и маски сброшены; при необходимости создайте их заново.';
if (isset($_GET['saved'])) $message='Изменения сохранены.';
if (isset($_GET['deleted'])) $message='Панорама удалена.';
$panos=$db->query('SELECT id,title,description,image,preview,published,projection,stereo,effects FROM panoramas ORDER BY id DESC')->fetchAll();
$tagRows=$db->query('SELECT m.panorama_id,t.name FROM panorama_tag_map m JOIN panorama_tags t ON t.id=m.tag_id ORDER BY t.name COLLATE NOCASE')->fetchAll();
$aiByPanorama=[];
if(dbTableExists($db,'panorama_ai_index')){
 foreach($db->query('SELECT a.panorama_id,a.category,a.tags FROM panorama_ai_index a JOIN panoramas p ON p.id=a.panorama_id AND p.image=a.image')->fetchAll() as $ai){
  $aiByPanorama[(int)$ai['panorama_id']]=['category'=>(string)$ai['category'],'tags'=>json_decode($ai['tags'],true)?:[]];
 }
}
$tagsByPanorama=[];
foreach($tagRows as $tagRow)$tagsByPanorama[(int)$tagRow['panorama_id']][]=(string)$tagRow['name'];
foreach($panos as &$panorama){
    // Read original image headers, not the 640px gallery thumbnail.
    $dimensions=null;
    if(preg_match('~^/uploads/[^/]+$~D',(string)$panorama['image'])){
        $original=UPLOAD_DIR.'/'.basename((string)$panorama['image']);
        if(is_file($original)&&!is_link($original))$dimensions=@getimagesize($original);
    }
    $panorama['width']=(int)($dimensions[0]??0);
    $panorama['height']=(int)($dimensions[1]??0);
    $panorama['ai']=$aiByPanorama[(int)$panorama['id']]??null;
    $panorama['tags']=$tagsByPanorama[(int)$panorama['id']]??[];
    $panorama['effectSettings']=json_decode((string)($panorama['effects']??'{}'),true)?:[];
    $depthUrl=(string)($panorama['effectSettings']['parallaxDepth']??'');
    $panorama['depthUrl']=$depthUrl;
    $panorama['depthExists']=$depthUrl!==''&&is_file(__DIR__.'/..'.$depthUrl);
}
unset($panorama);
$count=count($panos);
$selectedId=(int)($_GET['id'] ?? ($panos[0]['id'] ?? 0));
$selectedIndex=0;
foreach($panos as $i=>$p){if((int)$p['id']===$selectedId){$selectedIndex=$i;break;}}
if($count && !isset($panos[$selectedIndex]) || ($count && (int)$panos[$selectedIndex]['id']!==$selectedId)) $selectedIndex=0;
$selected=$panos[$selectedIndex] ?? null;
function galleryH(string $value): string { return htmlspecialchars($value,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8'); }
?>
<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Галерея панорам — MiniVR</title><link rel="stylesheet" href="/assets/admin.css">
<style>
.gallery-wrap{max-width:1250px;margin:0 auto}
.gallery-head{display:flex;align-items:center;justify-content:space-between;gap:18px;flex-wrap:wrap;margin-bottom:24px}
.gallery-head h1{margin:5px 0}.gallery-count{color:#82a5b2;font:12px monospace}
.carousel{position:relative;border:1px solid #1b4051;background:#050d14;border-radius:12px;overflow:hidden}
.stage{height:min(57vh,600px);min-height:260px;display:grid;place-items:center;background:radial-gradient(ellipse,#102632,#020609);position:relative}
.stage img{display:block;max-width:100%;max-height:100%;width:100%;height:100%;object-fit:contain}
.stage-empty{color:#6e8b97}
.nav-arrow{position:absolute;z-index:3;top:50%;transform:translateY(-50%);width:48px;height:64px;padding:0;border:1px solid #4b8998;background:#061923e8;border-radius:8px;font:30px sans-serif;color:#baf8ff}
.nav-arrow.prev{left:14px}.nav-arrow.next{right:14px}.nav-arrow:disabled{opacity:.25;cursor:not-allowed}
.carousel-meta{display:flex;justify-content:space-between;align-items:center;padding:12px 16px;border-top:1px solid #153342;color:#85a5b1;font:11px monospace;gap:12px;flex-wrap:wrap}
.gallery-editor{display:grid;grid-template-columns:minmax(0,1fr) minmax(280px,420px);gap:22px;margin-top:22px;align-items:start}
.gallery-form{display:grid;gap:15px;padding:22px;background:#07121c;border:1px solid #163344;border-radius:10px}
.gallery-form label{display:grid;gap:8px;color:#9ab4be}
.gallery-form input,.gallery-form textarea{font:15px system-ui}
.gallery-form textarea{min-height:170px;resize:vertical;line-height:1.5}
.gallery-actions{display:flex;gap:10px;align-items:center;flex-wrap:wrap}
.gallery-delete{background:#521f2a;border-color:#a94b5c}
.gallery-parallax{display:grid;gap:13px;border:1px solid #28718a;border-radius:10px;padding:18px;background:#061722}
.gallery-parallax legend{padding:0 8px;color:#8cecff;font-weight:700}
.gallery-parallax label{display:grid;gap:7px;color:#a9c3cd}
.gallery-parallax label.check{display:flex;align-items:center;gap:10px}
.gallery-parallax input:not([type=checkbox]),.gallery-parallax select{width:100%;min-height:40px;padding:8px;border:1px solid #315667;border-radius:6px;background:#0b1e2a;color:#e5f7ff}
.gallery-parallax input[type=range]{padding:0}
.gallery-depth-panel{display:grid;gap:10px;padding:14px;border:1px solid #284a5b;border-radius:8px;background:#0a1b25}
.gallery-depth-panel button{width:100%;min-height:44px}
.gallery-depth-state{margin:0;color:#a6d2df}
.gallery-parallax hr{width:100%;border:0;border-top:1px solid #234454}
.gallery-side{padding:20px;border:1px solid #163344;background:#07121c;border-radius:10px;color:#819eaa;line-height:1.6}
.gallery-side a{color:#65eaff;text-decoration:none}
.gallery-dots{display:flex;gap:6px;justify-content:center;flex-wrap:wrap;padding:12px}
.gallery-dot{width:8px;height:8px;padding:0;border:0;border-radius:50%;background:#31505d}
.gallery-dot.active{background:#50eaff;box-shadow:0 0 10px #50eaff88}
.gallery-notice{padding:12px 15px;margin-bottom:16px;border:1px solid #28745d;background:#0b261f;color:#a6f5d8}
.gallery-error{padding:12px 15px;margin-bottom:16px;border:1px solid #8e3946;background:#32151c;color:#ffc2cb}
/* Desktop: keep the carousel and all editing controls within one viewport. */
@media(min-width:1000px) and (min-height:700px){
 main{padding-top:14px;padding-bottom:12px}
 .gallery-wrap{max-width:1600px}
 .gallery-head{margin-bottom:10px;min-height:42px}
 .gallery-head h1{font-size:22px}
 .stage{height:27vh;min-height:185px;max-height:290px}
 .carousel-meta{padding:6px 12px}
 .gallery-dots{padding:5px;max-height:22px;overflow:hidden}
 .gallery-editor{grid-template-columns:minmax(560px,1.8fr) minmax(250px,.82fr);gap:10px;margin-top:10px}
 .gallery-form{grid-template-columns:minmax(220px,.75fr) minmax(0,1.65fr);gap:7px 12px;padding:10px;align-content:start}
 .gallery-form>div:first-of-type{grid-column:1/-1}
 .gallery-form>label,.gallery-form>.gallery-count{grid-column:1}
 .gallery-form>label{gap:4px;font-size:12px}
 .gallery-form input:not([type=checkbox]),.gallery-form textarea{font-size:13px;padding:6px 8px;min-height:32px}
 .gallery-form textarea{min-height:52px;height:52px;resize:vertical;line-height:1.3}
 #gallery-edit-tags{min-height:32px}
 .gallery-form>.gallery-count{font-size:10px}
 .gallery-parallax{grid-column:2;grid-row:2 / span 6;display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:7px 10px;padding:9px;align-content:start}
 .gallery-parallax legend{font-size:13px}
 .gallery-parallax label{font-size:11px;gap:3px}
 .gallery-parallax input:not([type=checkbox]),.gallery-parallax select{min-height:29px;padding:4px 6px;font-size:12px}
 .gallery-parallax label.check{align-items:flex-start;line-height:1.25}
 .gallery-depth-panel{grid-column:1;grid-row:1 / span 6;gap:5px;padding:8px}
 .gallery-depth-panel img{max-height:72px!important}
 .gallery-depth-panel button{min-height:32px;padding:5px;font-size:10px}
 .gallery-depth-panel small,.gallery-parallax>small{font-size:9px;line-height:1.25}
 .gallery-depth-state{font-size:10px;line-height:1.2}
 .gallery-parallax hr{grid-column:2/-1;margin:0}
 .gallery-parallax>small:last-child{grid-column:2/-1}
 .gallery-form>.gallery-actions{grid-column:1/-1;grid-row:auto;gap:8px}
 .gallery-form>.gallery-actions button,.gallery-form>.gallery-actions .btn{min-height:32px;padding:6px 12px;font-size:11px}
 .gallery-side{padding:12px;font-size:12px;line-height:1.35}
 .gallery-side h3{margin:5px 0}
 .gallery-side p{margin:6px 0}
 .gallery-side button{min-height:34px;padding:6px 10px;font-size:11px}
}
@media(min-width:1000px) and (max-height:820px){
 .stage{height:23vh;min-height:150px}
 .gallery-editor{margin-top:7px}
 .gallery-parallax{gap:5px 8px}
 .gallery-depth-panel img{max-height:55px!important}
}
@media(max-width:850px){.gallery-editor{grid-template-columns:1fr}.stage{height:48vh;min-height:240px}}
@media(max-width:560px){main{padding:22px 4vw}.nav-arrow{width:40px;height:54px}.gallery-form{padding:16px}.gallery-actions>*{flex:1}.gallery-actions button{min-height:46px}}
</style>
</head>
<body>
<aside><div class="logo">MINI<span>VR</span></div>
<a href="/admin/">◉ Панорамы</a><a class="active" href="/admin/gallery.php">▣ Галерея рисунков</a>
<a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/hotspot-import.php">⌖ Привязка точек JSON</a>
<a href="/admin/embeds.php">⇧ Встраивание</a><a href="/admin/music.php">♫ Музыка</a><a href="/admin/models.php">✦ Нейросети</a><a href="/admin/ai-catalog.php">✦ ИИ-каталогизация</a>
<a href="/admin/cleanup.php">♻ Очистка файлов</a><a href="/">↗ Открыть сайт</a><a href="/admin/?logout=1">⏻ Выход</a><a href="/admin/quest-depth-editor.php">◈ Quest — редактор глубины</a></aside>
<main><div class="gallery-wrap">
<div class="gallery-head"><div><small>CONTENT LIBRARY</small><h1>Галерея рисунков</h1><div class="gallery-count">Просмотр и редактирование панорам</div></div><div class="gallery-actions"><button type="button" onclick="document.getElementById('gallery-upload-dialog').showModal()">＋ ЗАГРУЗИТЬ</button><button type="button" onclick="document.getElementById('bulk-parallax').showModal()">Массовый параллакс</button><button type="button" id="gallery-auto-depth-start" <?=$count?'':'disabled'?>>Авто 3D и вращение</button><span class="gallery-count"><?= $count ?> изображений</span></div></div>
<?php if($message):?><div class="gallery-notice" role="status"><?=galleryH($message)?></div><?php endif;?>
<?php if($error):?><div class="gallery-error" role="alert"><?=galleryH($error)?></div><?php endif;?>
<section id="gallery-auto-depth-status" hidden class="editor" style="padding:8px;margin:8px 0">
 <div style="display:flex;align-items:center;gap:8px;flex-wrap:wrap"><progress id="gallery-auto-depth-progress" max="1" value="0"></progress><span id="gallery-auto-depth-text" role="status" aria-live="polite"></span><button type="button" id="gallery-auto-depth-stop">Остановить</button></div>
 <small>Обработка выполняется в браузере. Не закрывайте вкладку. При остановке сохраняются завершённые панорамы.</small>
 <details id="gallery-auto-depth-errors" hidden><summary>Ошибки обработки</summary><pre style="white-space:pre-wrap;max-height:150px;overflow:auto"></pre></details>
</section>
<dialog id="bulk-parallax" style="width:min(680px,92vw);max-height:85vh;overflow:auto;background:#071722;color:#e5f7ff;border:1px solid #43849d;border-radius:12px;padding:20px">
<form method="post" action="/admin/gallery.php" onsubmit="return confirm('Применить отмеченные параметры к выбранной области?')">
<input type="hidden" name="csrf" value="<?=galleryH($_SESSION['panorama_gallery_csrf'])?>">
<input type="hidden" name="action" value="bulk_parallax">
<h2>Массовая настройка параллакса</h2>
<p>Изменяются только отмеченные параметры. Карты глубины, включение эффектов и прочие настройки сохраняются.</p>
<?php foreach(['parallaxStrength'=>['Сила параллакса',75,0,100,1],'parallaxAutoAmplitude'=>['Амплитуда автоматического параллакса',35,0,100,1],'parallaxAutoSpeed'=>['Скорость автоматического параллакса',0.6,0.1,3,0.1]] as $key=>$field):?>
<div style="display:flex;align-items:center;gap:12px;margin:12px 0"><label style="flex:1"><input type="checkbox" name="apply[<?=$key?>]" value="1"> <?=galleryH($field[0])?></label><input aria-label="<?=galleryH($field[0])?>" type="number" name="<?=$key?>" value="<?=$field[1]?>" min="<?=$field[2]?>" max="<?=$field[3]?>" step="<?=$field[4]?>" required style="width:95px"></div>
<?php endforeach;?>
<label><input type="radio" name="scope" value="all" checked> Все панорамы 360° mono</label>
<label><input type="radio" name="scope" value="selected"> Только отмеченные</label>
<div style="margin:10px 0"><input id="bulk-search" type="search" placeholder="Поиск панорам" style="width:100%"><button type="button" id="bulk-select">Отметить видимые</button> <button type="button" id="bulk-clear">Снять все</button></div>
<div id="bulk-list" style="max-height:28vh;overflow:auto;border:1px solid #315667;padding:8px">
<?php foreach($panos as $p):if($p['projection']!=='360'||$p['stereo']!=='mono')continue;?>
<label style="display:block;padding:5px"><input type="checkbox" data-bulk-id value="<?=(int)$p['id']?>"> <?=galleryH((string)$p['title'])?> (#<?=(int)$p['id']?>)</label>
<?php endforeach;?>
</div>
<input type="hidden" name="selected_ids" id="bulk-ids">
<div class="gallery-actions" style="margin-top:14px"><button type="submit">ПРИМЕНИТЬ</button><button type="button" onclick="this.closest('dialog').close()">Отмена</button></div>
</form></dialog>
<script>
(()=>{const d=document.getElementById('bulk-parallax'),list=d.querySelector('#bulk-list'),rows=[...list.querySelectorAll('label')];d.querySelector('#bulk-search').addEventListener('input',e=>{const q=e.target.value.toLowerCase();rows.forEach(r=>r.hidden=!r.textContent.toLowerCase().includes(q));});d.querySelector('#bulk-select').onclick=()=>rows.filter(r=>!r.hidden).forEach(r=>r.querySelector('input').checked=true);d.querySelector('#bulk-clear').onclick=()=>rows.forEach(r=>r.querySelector('input').checked=false);d.querySelector('form').addEventListener('submit',()=>{d.querySelector('#bulk-ids').value=rows.map(r=>r.querySelector('input')).filter(c=>c.checked).map(c=>c.value).join(',');});})();
</script>
<dialog id="gallery-upload-dialog" style="width:min(800px,94vw);max-height:85vh;overflow:auto;background:#071722;color:#e5f7ff;border:1px solid #43849d;border-radius:12px;padding:20px">
<div class="gallery-actions"><button type="button" onclick="this.closest('dialog').close()">Закрыть</button><a class="btn" href="/admin/panorama.php">Одиночная загрузка</a><a class="btn" href="/admin/gallery.php">Обновить галерею</a></div>
<?php require __DIR__.'/../../src/admin-panorama-bulk-panel.php'; ?>
</dialog>
<script src="/assets/panorama-upload.js?v=<?=filemtime(__DIR__.'/../assets/panorama-upload.js')?>" defer></script>
<?php if(!$selected):?>
<div class="gallery-side"><h2>Пока нет изображений</h2><p>Загрузи первую панораму — она появится здесь.</p><a href="/admin/panorama.php">Загрузить изображение →</a></div>
<?php else:?>
<section class="carousel" aria-label="Карусель изображений">
<div class="stage">
<img id="gallery-image" src="<?=galleryH(panoramaThumbnailUrl((string)($selected['image'] ?? ''),'card') ?: (string)$selected['image'])?>" alt="<?=galleryH((string)$selected['title'])?>">
<button class="nav-arrow prev" type="button" aria-label="Предыдущее изображение" id="gallery-prev">‹</button>
<button class="nav-arrow next" type="button" aria-label="Следующее изображение" id="gallery-next">›</button>
</div>
<div class="carousel-meta"><span id="gallery-title"><?=galleryH((string)$selected['title'])?></span><span id="gallery-resolution" title="Разрешение исходного файла" style="color:#baf8ff;font-weight:600">Разрешение: <?=!empty($selected['width'])&&!empty($selected['height'])?((int)$selected['width']).' × '.((int)$selected['height']).' px':'не определено'?></span><span id="gallery-position"><?=($selectedIndex+1)?> / <?=$count?></span><span><?=((int)$selected['published']===1)?'ОПУБЛИКОВАНО':'СКРЫТО'?></span></div>

<div class="gallery-dots" id="gallery-dots" aria-label="Выбор изображения"></div>
</section>
<section id="replacement-queue" class="gallery-side" hidden style="margin-top:10px"><strong id="replacement-summary"></strong><progress id="replacement-progress" style="width:100%"></progress><div id="replacement-jobs" style="max-height:180px;overflow:auto"></div></section>
<div class="gallery-editor">
<form class="gallery-form" method="post" action="/admin/gallery.php">
<input type="hidden" name="csrf" value="<?=galleryH($_SESSION['panorama_gallery_csrf'])?>">
<input type="hidden" name="id" value="<?=(int)$selected['id']?>">
<input type="hidden" name="action" value="save">
<div><small>РЕДАКТИРОВАНИЕ</small><h2 style="margin:5px 0 0">Название и описание</h2></div>
<label>Название<input id="gallery-edit-title" name="title" maxlength="300" required value="<?=galleryH((string)$selected['title'])?>"></label>
<label>Описание<textarea id="gallery-edit-description" name="description" maxlength="4000" placeholder="Описание изображения..."><?=galleryH((string)$selected['description'])?></textarea></label>
<div style="font-size:13px;color:#a6d2df;display:flex;gap:8px;align-items:center;flex-wrap:wrap"><span id="gallery-ai-result"></span><button type="button" id="gallery-ai-apply" hidden>Добавить ИИ-теги</button><a href="/admin/ai-catalog.php">ИИ-каталогизация</a></div>
<label>Теги <input id="gallery-edit-tags" name="tags" maxlength="1000" value="<?=galleryH(implode(', ',$selected['tags']??[]))?>" placeholder="зима, лес, ночь"></label>
<small class="gallery-count">Разделяй теги запятыми или точкой с запятой. До 20 тегов, каждый до 40 символов.</small>
<?php $selectedEffects=$selected['effectSettings']??[]; $selectedDepth=(string)($selected['depthUrl']??''); ?>
<fieldset class="gallery-parallax" id="gallery-parallax-fieldset">
<legend>Параллакс и движение</legend>
<div class="gallery-depth-panel" data-depth-panel data-id="<?=(int)$selected['id']?>" data-image="<?=galleryH((string)$selected['image'])?>">
<strong>Карта глубины</strong>
<p class="gallery-depth-state" data-depth-status><?=!empty($selected['depthExists'])?'Карта глубины уже сохранена.':'Карта глубины ещё не создана.'?></p>
<img data-depth-saved <?=!empty($selected['depthExists'])?'src="'.galleryH($selectedDepth).'"':'hidden'?> alt="Сохранённая карта глубины" style="display:block;width:100%;max-height:180px;object-fit:contain;background:#111;border-radius:6px">
<a data-depth-download href="<?=galleryH($selectedDepth)?>" target="_blank" rel="noopener" <?=empty($selected['depthExists'])?'hidden':''?>>Открыть карту глубины</a>
<img data-depth-preview alt="Предпросмотр новой карты глубины" hidden style="width:100%;max-height:180px;object-fit:contain;background:#111;border-radius:6px">
<button type="button" data-depth-generate>СГЕНЕРИРОВАТЬ КАРТУ ГЛУБИНЫ ИИ</button>
<small>Нейросеть Depth Anything V2 создаст карту 2:1 и сохранит её на сервере. Первый запуск может загрузить модель в браузер.</small>
</div>
<label class="check"><input type="checkbox" name="parallaxEnabled" <?=!empty($selectedEffects['parallaxEnabled'])?'checked':''?>> Включить параллакс</label>
<label>Сила параллакса, % <input type="range" name="parallaxStrength" min="0" max="100" value="<?=galleryH((string)($selectedEffects['parallaxStrength']??75))?>" oninput="this.nextElementSibling.textContent=this.value+'%'"><output><?=galleryH((string)($selectedEffects['parallaxStrength']??75))?>%</output></label>
<label>Режим параллакса
<select name="parallaxMode">
<option value="hybrid" <?=($selectedEffects['parallaxMode']??'hybrid')==='hybrid'?'selected':''?>>Гибридный — слои и плавная глубина</option>
<option value="mesh" <?=($selectedEffects['parallaxMode']??'hybrid')==='mesh'?'selected':''?>>Одна 3D-сетка</option>
</select></label>
<label>Количество групп глубины <input type="number" name="parallaxGroups" min="2" max="12" value="<?=galleryH((string)($selectedEffects['parallaxGroups']??12))?>"></label>
<label>Сила параллакса при движении камеры, % <input type="range" name="parallaxMotionStrength" min="0" max="200" value="<?=(int)($selectedEffects['parallaxMotionStrength']??100)?>" oninput="this.nextElementSibling.textContent=this.value+'%'"><output><?=(int)($selectedEffects['parallaxMotionStrength']??100)?>%</output></label>
<label>Сила параллакса при автоматическом вращении, % <input type="range" name="parallaxRotationStrength" min="0" max="200" value="<?=(int)($selectedEffects['parallaxRotationStrength']??100)?>" oninput="this.nextElementSibling.textContent=this.value+'%'"><output><?=(int)($selectedEffects['parallaxRotationStrength']??100)?>%</output></label>
<label class="check"><input type="checkbox" name="parallaxNonlinear" <?=!empty($selectedEffects['parallaxNonlinear'])?'checked':''?>> Усилить объём ближних объектов (нелинейный параллакс)</label>
<label>Сила нелинейности, % <input type="range" name="parallaxNonlinearStrength" min="0" max="100" value="<?=galleryH((string)($selectedEffects['parallaxNonlinearStrength']??50))?>" oninput="this.nextElementSibling.textContent=this.value+'%'"><output><?=galleryH((string)($selectedEffects['parallaxNonlinearStrength']??50))?>%</output></label>
<label class="check"><input type="checkbox" name="parallaxMicroMotion" <?=!empty($selectedEffects['parallaxMicroMotion'])?'checked':''?>> Микродвижение растительности</label>
<hr>
<label class="check"><input type="checkbox" name="rotation" <?=!empty($selectedEffects['rotation'])?'checked':''?>> Автоматическое вращение</label>
<label>Скорость вращения, градусов/сек <input type="number" name="rotationSpeed" min="0" max="10" step="0.1" value="<?=galleryH((string)($selectedEffects['rotationSpeed']??1))?>"></label>
<label class="check"><input type="checkbox" name="hideSeamDuringRotation" <?=!empty($selectedEffects['hideSeamDuringRotation'])?'checked':''?>> Не показывать шов при автоматическом вращении</label>
<small>При включении просмотрщик разворачивает направление автоповорота у безопасной границы шва. Ручное управление сохраняется.</small>
</fieldset>
<div class="gallery-side" id="gallery-parallax-unavailable" hidden>Настройки параллакса доступны только для панорам 360° mono.</div>
<div class="gallery-actions"><button type="submit" id="gallery-save-button">СОХРАНИТЬ ИЗМЕНЕНИЯ</button><span id="gallery-save-status" role="status" aria-live="polite" style="color:#a6d2df"></span><a class="btn" id="gallery-view-link" href="/viewer.php?id=<?=(int)$selected['id']?>" target="_blank" rel="noopener">ОТКРЫТЬ ПРОСМОТР</a></div>
</form>
<div class="gallery-side"><small>ДЕЙСТВИЯ С ИЗОБРАЖЕНИЕМ</small><h3 id="gallery-delete-title"><?=galleryH((string)$selected['title'])?></h3>
<p style="font-size:18px;font-weight:700;color:#baf8ff;margin:8px 0" id="gallery-resolution-detail">Разрешение оригинала: <?=!empty($selected['width'])&&!empty($selected['height'])?((int)$selected['width']).' × '.((int)$selected['height']).' px':'не определено'?></p><p id="gallery-format">Формат: <?=galleryH((string)$selected['projection'])?> · <?=galleryH((string)$selected['stereo'])?></p>
<form id="gallery-replace-form" method="post" enctype="multipart/form-data" action="/admin/gallery.php">
<input type="hidden" name="csrf" value="<?=galleryH($_SESSION['panorama_gallery_csrf'])?>">
<input type="hidden" name="id" value="<?=(int)$selected['id']?>">
<input type="hidden" name="action" value="replace_image">
<label class="image-drop" data-image-drop>Новое изображение<input name="image" type="file" accept="image/jpeg,image/png,image/webp" required><span data-drop-status role="status">Перетащите JPG, PNG или WEBP сюда</span></label>
<button type="submit" style="width:100%;margin-top:6px">ДОБАВИТЬ ЗАМЕНУ В ОЧЕРЕДЬ</button>
</form>
<p>Удаление убирает панораму из каталога и экскурсий. Если исходный файл больше нигде не используется, он также удаляется с сервера.</p>
<form id="gallery-delete-form" method="post" action="/admin/gallery.php" onsubmit="return confirm('Удалить эту панораму? Она также будет удалена из связанных экскурсий. Это действие нельзя отменить.')">
<input type="hidden" name="csrf" value="<?=galleryH($_SESSION['panorama_gallery_csrf'])?>">
<input type="hidden" name="id" value="<?=(int)$selected['id']?>">
<input type="hidden" name="action" value="delete">
<button class="gallery-delete" type="submit">УДАЛИТЬ ИЗОБРАЖЕНИЕ</button>
</form>
</div></div>
<script>
const galleryItems=<?=json_encode(array_map(static fn($p)=>[
 'id'=>(int)$p['id'],
 'title'=>(string)$p['title'],
 'description'=>(string)$p['description'],
 'tags'=>$p['tags']??[],
 'ai'=>$p['ai']??null,
 'projection'=>(string)$p['projection'],
 'stereo'=>(string)$p['stereo'],
 'image'=>(string)$p['image'],
 'width'=>(int)($p['width']??0),
 'height'=>(int)($p['height']??0),
 'effects'=>$p['effectSettings']??[],
 'depthUrl'=>(string)($p['depthUrl']??''),
 'depthExists'=>(bool)($p['depthExists']??false),
 'src'=>panoramaThumbnailUrl((string)$p['image'],'card') ?: (string)$p['image'],
 'published'=>(int)$p['published']===1
],$panos),JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_HEX_TAG|JSON_HEX_APOS|JSON_HEX_AMP|JSON_HEX_QUOT)?>;
let galleryIndex=<?=$selectedIndex?>;
const image=document.getElementById('gallery-image'),title=document.getElementById('gallery-title'),editTitle=document.getElementById('gallery-edit-title'),editDescription=document.getElementById('gallery-edit-description'),editTags=document.getElementById('gallery-edit-tags'),deleteTitle=document.getElementById('gallery-delete-title'),format=document.getElementById('gallery-format'),viewLink=document.getElementById('gallery-view-link'),deleteForm=document.getElementById('gallery-delete-form'),position=document.getElementById('gallery-position'),prev=document.getElementById('gallery-prev'),next=document.getElementById('gallery-next'),dots=document.getElementById('gallery-dots');
const parallaxFieldset=document.getElementById('gallery-parallax-fieldset'),parallaxUnavailable=document.getElementById('gallery-parallax-unavailable'),depthPanel=document.querySelector('[data-depth-panel]'),depthStatus=depthPanel?.querySelector('[data-depth-status]'),depthSaved=depthPanel?.querySelector('[data-depth-saved]'),depthPreview=depthPanel?.querySelector('[data-depth-preview]'),depthDownload=depthPanel?.querySelector('[data-depth-download]');
const form=document.querySelector('.gallery-form');
const saveButton=document.getElementById('gallery-save-button'),saveStatus=document.getElementById('gallery-save-status');
let saving=false,autoDepthRunning=false,autoDepthStop=false;
function setField(name,value){const el=form?.elements.namedItem(name);if(!el)return;if(el.type==='checkbox')el.checked=!!value;else el.value=value??'';if(el.type==='range'&&el.nextElementSibling?.tagName==='OUTPUT')el.nextElementSibling.textContent=el.value+'%';}
function updateParallaxPanel(item){
 const supported=item.projection==='360'&&item.stereo==='mono';
 parallaxFieldset.hidden=!supported;parallaxUnavailable.hidden=supported;
 if(!supported)return;
 const fx=item.effects||{};
 for(const [name,fallback] of Object.entries({parallaxEnabled:false,parallaxStrength:75,parallaxMode:'hybrid',parallaxGroups:12,parallaxMotionStrength:100,parallaxRotationStrength:100,parallaxNonlinear:false,parallaxNonlinearStrength:50,parallaxMicroMotion:false,rotation:false,rotationSpeed:1,hideSeamDuringRotation:false}))setField(name,fx[name]??fallback);
 depthPanel.dataset.id=item.id;depthPanel.dataset.image=item.image;
 depthPreview.hidden=true;depthPreview.removeAttribute('src');
 if(item.depthExists&&item.depthUrl){
  depthSaved.src=item.depthUrl+'?v='+encodeURIComponent(item.depthUrl);
  depthSaved.hidden=false;depthDownload.href=item.depthUrl;depthDownload.hidden=false;
  depthStatus.textContent='Карта глубины сохранена на сервере.';
 }else{
  depthSaved.hidden=true;depthSaved.removeAttribute('src');depthDownload.hidden=true;
  depthStatus.textContent='Карта глубины ещё не создана.';
 }
}
function updateGalleryResolution(item){
 const value=item.width>0&&item.height>0?item.width+' × '+item.height+' px':'не определено';
 document.getElementById('gallery-resolution').textContent='Разрешение: '+value;
 document.getElementById('gallery-resolution-detail').textContent='Разрешение оригинала: '+value;
}
function showGalleryItem(index,updateUrl=true,automatic=false){
 if(!galleryItems.length||saving||(!automatic&&(autoDepthRunning||window.miniVrDepthGenerator?.busy)))return;
 saveStatus.textContent='';
 galleryIndex=(index+galleryItems.length)%galleryItems.length;
 const item=galleryItems[galleryIndex];
 updateGalleryResolution(item);
 const replacement=document.getElementById('gallery-replace-form');
 if(replacement && replacement.elements.namedItem('id').value!==String(item.id)){
   replacement.reset();
   replacement.elements.namedItem('id').value=item.id;
 }
 image.src=item.src;image.alt=item.title;title.textContent=item.title;editTitle.value=item.title;editDescription.value=item.description;editTags.value=(item.tags||[]).join(', ');deleteTitle.textContent=item.title;format.textContent='Формат: '+item.projection+' · '+item.stereo;viewLink.href='/viewer.php?id='+item.id;document.querySelector('.gallery-form input[name=id]').value=item.id;deleteForm.querySelector('input[name=id]').value=item.id;
 const aiText=document.getElementById('gallery-ai-result'),aiApply=document.getElementById('gallery-ai-apply');
 aiText.textContent=item.ai?'ИИ: '+(item.ai.category||'Категория не определена')+' · '+(item.ai.tags.join(', ')||'Нет подходящих тегов'):'ИИ: не обработано';
 aiApply.hidden=!item.ai?.tags?.length;
 aiApply.onclick=()=>{const merged=[...new Set([...editTags.value.split(',').map(x=>x.trim()).filter(Boolean),...item.ai.tags])];editTags.value=merged.join(', ');aiText.textContent='ИИ-теги добавлены в поле. Нажмите «Сохранить изменения». '};
 updateParallaxPanel(item);
 position.textContent=(galleryIndex+1)+' / '+galleryItems.length;
 prev.disabled=galleryItems.length<2;next.disabled=galleryItems.length<2;
 [...dots.children].forEach((dot,i)=>dot.classList.toggle('active',i===galleryIndex));
 if(updateUrl)history.replaceState(null,'','/admin/gallery.php?id='+item.id);
}
galleryItems.forEach((item,i)=>{const dot=document.createElement('button');dot.type='button';dot.className='gallery-dot'+(i===galleryIndex?' active':'');dot.setAttribute('aria-label','Изображение '+(i+1));dot.title=item.title;dot.addEventListener('click',()=>showGalleryItem(i));dots.append(dot);});
prev.addEventListener('click',()=>showGalleryItem(galleryIndex-1));next.addEventListener('click',()=>showGalleryItem(galleryIndex+1));
document.addEventListener('keydown',e=>{if(e.target.matches('input,textarea,button'))return;if(e.key==='ArrowLeft')showGalleryItem(galleryIndex-1);if(e.key==='ArrowRight')showGalleryItem(galleryIndex+1);});
let touchX=null;image.addEventListener('touchstart',e=>{touchX=e.changedTouches[0].clientX},{passive:true});image.addEventListener('touchend',e=>{if(touchX===null)return;const dx=e.changedTouches[0].clientX-touchX;if(Math.abs(dx)>45)showGalleryItem(galleryIndex+(dx<0?1:-1));touchX=null},{passive:true});
showGalleryItem(galleryIndex,false);
form.addEventListener('submit',async e=>{
 e.preventDefault();
 if(saving||autoDepthRunning||window.miniVrDepthGenerator?.busy)return;
 const item=galleryItems[galleryIndex],body=new FormData(form);
 if(replacementJobs.some(j=>j.id===item.id&&['queued','upload','processing'].includes(j.state))){saveStatus.textContent='Дождитесь завершения замены изображения.';return;}
 body.set('async','1');
 saving=true;saveButton.disabled=true;saveStatus.textContent='Сохранение…';saveStatus.style.color='#a6d2df';
 const controls=[...form.querySelectorAll('input:not([type=hidden]),textarea,select,button'),...deleteForm.querySelectorAll('button'),...replacementForm.querySelectorAll('input:not([type=hidden]),button')].map(el=>[el,el.disabled]);
 controls.forEach(([el])=>el.disabled=true);
 try{
  const response=await fetch('/admin/gallery.php',{method:'POST',body,credentials:'same-origin',headers:{Accept:'application/json'}});
  const data=await response.json().catch(()=>null);
  if(!response.ok||!data?.ok||Number(data.id)!==item.id)throw Error(data?.error||'Сайт не подтвердил сохранение (HTTP '+response.status+').');
  Object.assign(item,{title:data.title,description:data.description,tags:data.tags,effects:data.effects});
  title.textContent=item.title;deleteTitle.textContent=item.title;image.alt=item.title;
  editTitle.value=item.title;editDescription.value=item.description;editTags.value=item.tags.join(', ');
  if(dots.children[galleryIndex])dots.children[galleryIndex].title=item.title;
  saveStatus.style.color='#a6f5d8';saveStatus.textContent='Изменения сохранены ✓';
 }catch(error){saveStatus.style.color='#ffc2cb';saveStatus.textContent='Ошибка: '+error.message;}
 finally{saving=false;controls.forEach(([el,wasDisabled])=>el.disabled=wasDisabled);saveButton.disabled=false;}
});
const replacementForm=document.getElementById('gallery-replace-form');
const replacementJobs=[];let replacing=false;
const replacementPanel=document.getElementById('replacement-queue');
function renderReplacementJobs(){
 replacementPanel.hidden=!replacementJobs.length;
 const done=replacementJobs.filter(j=>j.state==='done').length,failed=replacementJobs.filter(j=>j.state==='failed').length;
 document.getElementById('replacement-summary').textContent='Заменено: '+done+' / '+replacementJobs.length+' · ошибок: '+failed+' · ожидает: '+replacementJobs.filter(j=>j.state==='queued').length;
 const bar=document.getElementById('replacement-progress');bar.max=Math.max(1,replacementJobs.length);bar.value=done;
 const list=document.getElementById('replacement-jobs');list.replaceChildren();
 for(const j of replacementJobs){
  const row=document.createElement('div');row.style.padding='5px 0';
  row.textContent=j.title+' · '+j.filename+' — '+({queued:'В очереди',upload:'Передача '+j.percent+'%',processing:'Обработка на сервере (превью и тайлы)…',done:'Готово'+(j.warning?' · '+j.warning:''),failed:'Ошибка: '+j.error}[j.state]);
  if(j.state==='failed'){const b=document.createElement('button');b.type='button';b.textContent='Повторить';b.onclick=()=>{if(replacementJobs.some(x=>x!==j&&x.id===j.id&&['queued','upload','processing'].includes(x.state)))return;j.state='queued';j.error='';renderReplacementJobs();pumpReplacement();};row.append(' ',b);}
  list.append(row);
 }
}
function sendReplacement(j){return new Promise((resolve,reject)=>{
 const xhr=new XMLHttpRequest();xhr.open('POST','/admin/gallery.php');xhr.responseType='json';
 xhr.upload.onprogress=e=>{if(e.lengthComputable){j.percent=Math.round(e.loaded/e.total*100);renderReplacementJobs();}};
 xhr.upload.onload=()=>{j.state='processing';renderReplacementJobs();};
 xhr.onload=()=>{const data=xhr.response;if(xhr.status>=200&&xhr.status<300&&data?.ok&&Number(data.id)===j.id)resolve(data);else reject(Error(data?.error||'HTTP '+xhr.status));};
 xhr.onerror=()=>reject(Error('Ошибка соединения; перед повтором проверьте результат'));xhr.onabort=()=>reject(Error('Передача прервана'));
 const body=new FormData();body.append('csrf',j.csrf);body.append('id',String(j.id));body.append('action','replace_image');body.append('async','1');body.append('image',j.file,j.filename);xhr.send(body);
});}
async function pumpReplacement(){
 if(replacing)return;replacing=true;
 try{for(;;){const j=replacementJobs.find(x=>x.state==='queued');if(!j)break;j.state='upload';j.percent=0;renderReplacementJobs();
 try{const data=await sendReplacement(j);const item=galleryItems.find(x=>x.id===j.id);if(item){Object.assign(item,{image:data.image,src:data.src,effects:data.effects,width:data.width,height:data.height,depthUrl:'',depthExists:false,ai:null});
 if(galleryItems[galleryIndex]?.id===j.id){updateGalleryResolution(item);image.src=item.src;updateParallaxPanel(item);document.getElementById('gallery-ai-result').textContent='ИИ: не обработано';document.getElementById('gallery-ai-apply').hidden=true;}}
 j.warning=(data.warnings||[]).join('; ');j.state='done';j.file=null;
 }catch(e){j.state='failed';j.error=e.message;}renderReplacementJobs();
 }}finally{replacing=false;}
}
replacementForm.addEventListener('submit',e=>{
 e.preventDefault();if(autoDepthRunning||window.miniVrDepthGenerator?.busy)return;const id=Number(replacementForm.elements.namedItem('id').value),file=replacementForm.elements.namedItem('image').files[0],item=galleryItems.find(x=>x.id===id);
 if(!file||!item)return;
 if(replacementJobs.some(j=>j.id===id&&['queued','upload','processing'].includes(j.state))){alert('Эта панорама уже в очереди');return;}
 if(!confirm('Заменить рисунок «'+item.title+'»? Карта глубины и маски будут сброшены.'))return;
 replacementJobs.push({id,title:item.title,filename:file.name,file,csrf:replacementForm.elements.namedItem('csrf').value,state:'queued',percent:0,error:''});
 replacementForm.reset();replacementForm.elements.namedItem('id').value=id;renderReplacementJobs();pumpReplacement();
});
window.addEventListener('beforeunload',e=>{if(autoDepthRunning||window.miniVrDepthGenerator?.busy||saving||replacing||replacementJobs.some(j=>j.state==='queued')){e.preventDefault();e.returnValue='';}});

document.addEventListener('minivr:depth-saved',event=>{
 const detail=event.detail||{},item=galleryItems[galleryIndex];
 if(!item||Number(detail.id)!==Number(item.id))return;
 item.depthUrl=detail.url;item.depthExists=true;
 item.effects=detail.effects||{...(item.effects||{}),parallaxEnabled:true,parallaxStrength:Number(detail.strength)||75};
 updateParallaxPanel(item);
 depthStatus.textContent='Карта глубины создана и сохранена на сервере. Параллакс включён.';
});
const autoStart=document.getElementById('gallery-auto-depth-start'),autoStop=document.getElementById('gallery-auto-depth-stop');
autoStop.addEventListener('click',()=>{autoDepthStop=true;autoStop.disabled=true;document.getElementById('gallery-auto-depth-text').textContent+=' · остановка после текущей панорамы';});
autoStart.addEventListener('click',async()=>{
 if(autoDepthRunning||saving||replacing||replacementJobs.some(j=>j.state==='queued')||window.miniVrDepthGenerator?.busy)return;
 if(!window.miniVrDepthGenerator){alert('Генератор ещё не загружен. Попробуйте снова.');return;}
 const indices=galleryItems.map((item,i)=>({item,i})).filter(({item})=>item.projection==='360'&&item.stereo==='mono');
 if(!indices.length){alert('Нет моно-панорам 360°');return;}
 if(!confirm('Обработать '+indices.length+' панорам 360°? Недостающие карты будут созданы, параллакс и вращение включены. Несохранённые изменения в открытой форме будут потеряны.'))return;
 const csrf=form.elements.namedItem('csrf').value;
 const panel=document.getElementById('gallery-auto-depth-status'),bar=document.getElementById('gallery-auto-depth-progress'),status=document.getElementById('gallery-auto-depth-text'),errors=document.getElementById('gallery-auto-depth-errors');
 const log=errors.querySelector('pre');log.textContent='';errors.hidden=true;
 panel.hidden=false;bar.max=indices.length;bar.value=0;
 autoDepthRunning=true;autoDepthStop=false;autoStop.disabled=false;
 const controls=[...document.querySelectorAll('main input,main select,main textarea,main button')].filter(el=>el!==autoStop).map(el=>[el,el.disabled]);
 controls.forEach(([el])=>el.disabled=true);
 let created=0,reused=0,failed=0,done=0;
 try{
  for(const {item,i} of indices){
   if(autoDepthStop)break;
   showGalleryItem(i,true,true);
   status.textContent=(done+1)+' / '+indices.length+' · '+item.title;
   try{
    const body=new URLSearchParams({auto_gallery:'1',action:'check',csrf,id:String(item.id),expected_image:item.image});
    const response=await fetch('/admin/depth-upload.php',{method:'POST',body,credentials:'same-origin'});
    const result=await response.json();
    if(!response.ok||!result.ok)throw Error(result.error||'Ошибка проверки карты глубины');
    item.effects=result.effects;item.depthExists=!result.needsDepth;item.depthUrl=result.effects.parallaxDepth||'';
    updateParallaxPanel(item);
    if(result.needsDepth){
     const generated=await window.miniVrDepthGenerator.generate({auto:true,csrf});
     item.effects=generated.effects;item.depthUrl=generated.url;item.depthExists=true;
     if(generated.reused)reused++;else created++;
    }else reused++;
    updateParallaxPanel(item);
   }catch(e){failed++;errors.hidden=false;log.textContent+=item.id+' · '+item.title+': '+e.message+'\\n';}
   done++;bar.value=done;
   status.textContent='Обработано '+done+' / '+indices.length+' · новых карт: '+created+' · готовых: '+reused+' · ошибок: '+failed;
  }
 }finally{
  autoDepthRunning=false;controls.forEach(([el,disabled])=>el.disabled=disabled);autoStop.disabled=true;
  status.textContent=(autoDepthStop?'Остановлено':'Завершено')+' · обработано '+done+' / '+indices.length+' · новых карт: '+created+' · готовых: '+reused+' · ошибок: '+failed;
 }
});
</script>
<script type="module" src="/assets/depth-generator.js?v=auto-gallery-1"></script>
<?php endif;?>
</div></main><script src="/assets/image-drop.js" defer></script></body></html>

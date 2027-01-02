<?php require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();require_once __DIR__.'/../../src/db.php';require_once __DIR__.'/../../src/upload.php';require_once __DIR__.'/../../src/guided-scene-points.php';require_once __DIR__.'/../../src/tour-builder.php';require_once __DIR__.'/../../src/tour-geo.php';require_once __DIR__.'/../../src/tour-categories.php';require_once __DIR__.'/../../src/education.php';if(!($_SESSION['admin']??false)){header('Location:/admin/');exit;}$db=db();eduSchema($db);tourCategoryEnsureSchema($db);$categories=tourCategoryRows($db,false);$edit=(int)($_GET['edit']??$_POST['tour_id']??0);$tab=(string)($_GET['tab']??'builder');if(!in_array($tab,['builder','testing'],true))$tab='builder';
if(!isset($_SESSION['tour_builder_csrf']))$_SESSION['tour_builder_csrf']=bin2hex(random_bytes(32));
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['sync_scene_titles'])){
 header('Content-Type: application/json; charset=utf-8');
 header('Cache-Control: no-store');
 try{
  if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??''))){http_response_code(403);throw new RuntimeException('Сессия устарела. Обновите страницу.');}
  $scope=(string)($_POST['scope']??'');
  if(!in_array($scope,['all','current'],true)||($scope==='current'&&$edit<=0))throw new RuntimeException('Некорректная область синхронизации.');
  $tourId=$scope==='all'?0:$edit;
  $mode=(string)$_POST['sync_scene_titles'];
  if($mode==='preview'){
   $changes=tourSceneTitleDifferences($db,$tourId);
   $reply=['ok'=>true,'count'=>count($changes),'hash'=>tourSceneTitlePlanHash($changes)];
  }elseif($mode==='apply'){
   $changes=syncTourSceneTitles($db,$tourId,(string)($_POST['plan_hash']??''));
   $reply=['ok'=>true,'count'=>count($changes),'changes'=>array_values(array_filter($changes,static fn($row)=>$row['tour_id']===$edit))];
  }else throw new RuntimeException('Неизвестное действие.');
  echo json_encode($reply,JSON_UNESCAPED_UNICODE|JSON_INVALID_UTF8_SUBSTITUTE);
 }catch(Throwable $e){
  if(http_response_code()!==403)http_response_code(400);
  error_log('MiniVR sync scene titles: '.$e->getMessage());
  echo json_encode(['ok'=>false,'error'=>$e instanceof RuntimeException&&!($e instanceof PDOException)?$e->getMessage():'Не удалось синхронизировать названия.'],JSON_UNESCAPED_UNICODE|JSON_INVALID_UTF8_SUBSTITUTE);
 }
 exit;
}
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['save_edu_settings'])&&$edit){
 try{
  if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??'')))throw new RuntimeException('Сессия устарела. Обновите страницу.');
  eduSaveTourLaunchMode($db,$edit,(string)($_POST['launch_mode']??'auto'));
  header('Location:?edit='.$edit.'&tab=testing&settings_saved=1#tour-testing');exit;
 }catch(Throwable $error){$educationError=$error->getMessage();}
}
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['add_edu_question'])&&$edit){
 try{
  if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??'')))throw new RuntimeException('Сессия устарела. Обновите страницу.');
  $q=$db->prepare('SELECT 1 FROM tours WHERE id=?');$q->execute([$edit]);if(!$q->fetchColumn())throw new RuntimeException('Экскурсия не найдена.');
  $body=eduQuizBodyFromForm($_POST);
  $q=$db->prepare("INSERT INTO edu_items(tour_id,scene_id,kind,body) VALUES(?,0,'quiz',?)");
  $q->execute([$edit,json_encode($body,JSON_THROW_ON_ERROR|JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES)]);
  header('Location:?edit='.$edit.'&tab=testing&question_added=1#edu-question-list');exit;
 }catch(Throwable $error){$educationError=$error->getMessage();}
}
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['delete_edu_question'])&&$edit){
 try{
  if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??'')))throw new RuntimeException('Сессия устарела. Обновите страницу.');
  $q=$db->prepare("DELETE FROM edu_items WHERE id=? AND tour_id=? AND scene_id=0 AND kind='quiz'");
  $q->execute([(int)$_POST['delete_edu_question'],$edit]);
  header('Location:?edit='.$edit.'&tab=testing&question_deleted=1#edu-question-list');exit;
 }catch(Throwable $error){$educationError=$error->getMessage();}
}
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['toggle_publish'])){
 if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??''))){http_response_code(403);exit('Неверный защитный токен');}
 $id=(int)$_POST['toggle_publish'];$q=$db->prepare('UPDATE tours SET published=CASE WHEN published=1 THEN 0 ELSE 1 END WHERE id=?');$q->execute([$id]);header('Location:/admin/tours.php');exit;
}
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['reorder_scenes'])&&$edit){
 try{
  if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??'')))throw new RuntimeException('Сессия устарела. Обновите страницу.');
  saveTourSceneOrder($db,$edit,(string)($_POST['scene_order']??''));
  header('Location:?edit='.$edit.'&reordered=1');exit;
 }catch(Throwable $error){$orderError=$error->getMessage();}
}
if(isset($_GET['delete_scene'])){$q=$db->prepare("DELETE FROM tour_scenes WHERE id=? AND tour_id=?");$q->execute([(int)$_GET['delete_scene'],$edit]);header('Location:?edit='.$edit);exit;}
if(isset($_GET['move'],$edit)&&$edit){$id=(int)$_GET['move'];$dir=$_GET['dir']??'';$q=$db->prepare("SELECT id,sort_order FROM tour_scenes WHERE tour_id=? ORDER BY sort_order,id");$q->execute([$edit]);$rows=$q->fetchAll();foreach($rows as $i=>$r)if((int)$r['id']===$id){$j=$dir==='up'?$i-1:$i+1;if(isset($rows[$j])){$db->beginTransaction();$a=$db->prepare("UPDATE tour_scenes SET sort_order=? WHERE id=?");$a->execute([$rows[$j]['sort_order'],$id]);$a->execute([$r['sort_order'],$rows[$j]['id']]);$db->commit();}break;}header('Location:?edit='.$edit);exit;}
if($_SERVER['REQUEST_METHOD']==='POST'){if(isset($_POST['save_tour'])&&$edit){$q=$db->prepare('SELECT cover FROM tours WHERE id=?');$q->execute([$edit]);$cover=(string)($q->fetchColumn()?:'');if(($_FILES['cover_file']['error']??UPLOAD_ERR_NO_FILE)===UPLOAD_ERR_OK)$cover='/uploads/'.storeUploadedImage($_FILES['cover_file'],UPLOAD_DIR);$categoryId=tourCategoryValidId($db,$_POST['category_id']??null);$q=$db->prepare("UPDATE tours SET title=?,slug=?,description=?,published=?,start_scene_id=?,cover=?,category_id=? WHERE id=?");$slug=preg_replace('/[^a-z0-9]+/','-',strtolower(trim($_POST['slug'])));$q->execute([trim($_POST['title']),$slug,trim($_POST['description']),isset($_POST['published'])?1:0,($_POST['start_scene_id']??'')!==''?(int)$_POST['start_scene_id']:null,$cover,$categoryId,$edit]);header('Location:?edit='.$edit);exit;}if(isset($_POST['save_scene'])&&$edit){
 try{
  $points=parseGuidedScenePoints((string)($_POST['guidedPoints']??'[]'));
  $cameraFrames=parseCameraKeyframes((string)($_POST['camera_keyframes']??'[]'));
  $sceneAudio=parseTourSceneAudio((string)($_POST['scene_audio']??''));
  [$geoLat,$geoLng]=parseTourGeoCoordinates((string)($_POST['geo_lat']??''),(string)($_POST['geo_lng']??''));
  $view=[];foreach(['start_yaw'=>[-180,180],'start_pitch'=>[-85,85],'start_fov'=>[30,95]] as $key=>$bounds){$v=$_POST[$key]??'';if($v===''){$view[]=null;continue;}if(!is_numeric($v)||!is_finite((float)$v)||(float)$v<$bounds[0]||(float)$v>$bounds[1])throw new RuntimeException('Некорректный стартовый вид');$view[]=(float)$v;}
  if(count(array_filter($view,static fn($v)=>$v!==null))!==0&&in_array(null,$view,true))throw new RuntimeException('Укажите все параметры стартового вида.');
  $q=$db->prepare("UPDATE tour_scenes SET title=?,duration_seconds=?,guided_points=?,scene_audio=?,camera_keyframes=?,geo_lat=?,geo_lng=?,start_yaw=?,start_pitch=?,start_fov=? WHERE id=? AND tour_id=?");
  $q->execute([trim($_POST['scene_title']),($_POST['duration_seconds']??'')===''?null:max(0,min(3600,(int)$_POST['duration_seconds'])),json_encode($points,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES),$sceneAudio,json_encode($cameraFrames),$geoLat,$geoLng,...$view,(int)$_POST['scene_id'],$edit]);
  header('Location:?edit='.$edit.'&scene='.(int)$_POST['scene_id']);exit;
 }catch(Throwable $error){$sceneError=$error->getMessage();}
}if(isset($_POST['create'])){$slug=preg_replace('/[^a-z0-9]+/','-',strtolower($_POST['slug']?:bin2hex(random_bytes(4))));$categoryId=tourCategoryValidId($db,$_POST['category_id']??null);$q=$db->prepare("INSERT INTO tours(title,slug,description,published,category_id) VALUES(?,?,?,1,?)");$q->execute([trim($_POST['title']),$slug,trim($_POST['description']),$categoryId]);header('Location:?edit='.$db->lastInsertId());exit;}if(isset($_POST['add_scene'])){
try{
if(!hash_equals($_SESSION['tour_builder_csrf'],(string)($_POST['csrf_token']??'')))throw new RuntimeException('Неверный защитный токен');
$ids=$_POST['panorama_ids']??[];if(!is_array($ids)||!$ids)throw new RuntimeException('Выберите панорамы.');
$ids=array_unique(array_map('intval',$ids));
$db->beginTransaction();
$q=$db->prepare('SELECT id FROM tours WHERE id=?');$q->execute([$edit]);if(!$q->fetchColumn())throw new RuntimeException('Экскурсия не найдена.');
$q=$db->prepare('SELECT COALESCE(MAX(sort_order),0) FROM tour_scenes WHERE tour_id=?');$q->execute([$edit]);$max=(int)$q->fetchColumn();
$find=$db->prepare('SELECT title FROM panoramas WHERE id=?');
$insert=$db->prepare("INSERT INTO tour_scenes(tour_id,panorama_id,title,sort_order,guided_points) VALUES(?,?,?,?,'[]')");
$exists=$db->prepare("SELECT 1 FROM tour_scenes WHERE tour_id=? AND panorama_id=?");$added=0;foreach($ids as $id){$exists->execute([$edit,$id]);if($exists->fetchColumn())continue;$find->execute([$id]);$title=$find->fetchColumn();if($title===false)throw new RuntimeException('Панорама не найдена.');$max+=10;$insert->execute([$edit,$id,$title,$max]);$added++;}
$db->commit();header('Location:?edit='.$edit .'&added='.$added.'#tour-add-scene');exit;
}catch(Throwable $error){if($db->inTransaction())$db->rollBack();$addError=$error->getMessage();}
}}

$tours=$db->query("SELECT t.*,c.title AS category_title,(SELECT COUNT(*) FROM tour_scenes ts WHERE ts.tour_id=t.id) AS scene_count FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id ORDER BY t.id DESC")->fetchAll();$panos=[];$scenes=[];$tourRow=null;$eduItems=[];$eduLaunchMode='auto';if($edit){$q=$db->prepare("SELECT * FROM tours WHERE id=?");$q->execute([$edit]);$tourRow=$q->fetch();$eduLaunchMode=eduTourLaunchMode($db,$edit);$q=$db->prepare("SELECT * FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz' ORDER BY id");$q->execute([$edit]);$eduItems=$q->fetchAll(PDO::FETCH_ASSOC);$q=$db->prepare("SELECT s.*,p.image,p.preview,p.title panorama_title,p.projection,p.stereo,(SELECT COUNT(*) FROM hotspots h WHERE h.scene_id=s.id) hotspot_count FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? ORDER BY s.sort_order,s.id");$q->execute([$edit]);$scenes=$q->fetchAll();$q=$db->prepare("SELECT p.* FROM panoramas p WHERE NOT EXISTS (SELECT 1 FROM tour_scenes s WHERE s.tour_id=? AND s.panorama_id=p.id) ORDER BY p.title,p.id");$q->execute([$edit]);$panos=$q->fetchAll();}?>
<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><link rel="stylesheet" href="/assets/admin.css"><title>Экскурсии</title><link rel="stylesheet" href="/assets/tours-admin.css?v=<?=filemtime(__DIR__.'/../assets/tours-admin.css')?>"><?php if($edit):?><link rel="stylesheet" href="/assets/vendor/leaflet/leaflet.css?v=<?=filemtime(__DIR__.'/../assets/vendor/leaflet/leaflet.css')?>"><?php endif;?><style>
.tour-builder-tabs{display:flex;gap:8px;margin:14px 0 20px;border-bottom:1px solid #315363;padding-bottom:8px}
.tour-builder-tabs a{display:inline-flex;align-items:center;gap:8px;padding:10px 16px;border:1px solid #315363;border-radius:8px;color:inherit;text-decoration:none;background:#102b39}
.tour-builder-tabs a.active{background:#1d5366;border-color:#79dce9;color:#fff}
.tour-builder-tabs a span{font-size:11px;border-radius:20px;padding:2px 7px;background:#234b5b}
.tour-testing{display:grid;gap:16px}
.tour-testing-heading{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap}
.tour-testing-heading h2{margin:5px 0}.tour-testing-heading p{margin:5px 0;color:#9db5c0}
.tour-test-mode-options{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:10px;margin:12px 0}
.tour-test-mode-options label{display:flex;align-items:flex-start;gap:10px;padding:14px;border:1px solid #315363;border-radius:9px;background:#102b39;cursor:pointer}
.tour-test-mode-options input{margin-top:4px;accent-color:#6dd9e8}
.tour-test-mode-options span{display:grid;gap:5px}.tour-test-mode-options small{color:#9db5c0}
.edu-option-list{display:grid;gap:8px;margin:12px 0}
.edu-option-row{display:grid;grid-template-columns:minmax(0,1fr) auto 36px;gap:10px;align-items:end;padding:10px;border:1px solid #315363;border-radius:8px;background:#0d2532}
.edu-option-text{display:grid;gap:5px}.edu-option-text span{font-size:12px;color:#9db5c0}
.edu-correct-check{display:flex;align-items:center;gap:6px;white-space:nowrap;padding:9px 4px;color:#9fe7bd}.edu-correct-check input{accent-color:#55d58a;width:18px;height:18px}
.edu-option-remove{height:38px;font-size:22px;color:#ffaaa0;border:1px solid #70444a;background:#38252a;border-radius:6px}
.edu-option-remove:disabled{opacity:.3;cursor:not-allowed}
.edu-option-actions{display:flex;justify-content:space-between;align-items:center;gap:10px;margin:4px 0 12px}.edu-option-actions small{color:#9db5c0}
.edu-question-card{display:flex;justify-content:space-between;align-items:flex-start;gap:16px;padding:14px;margin:10px 0;border:1px solid #315363;border-radius:9px;background:#102b39}
.edu-question-card>div{min-width:0}.edu-question-card small{display:block;color:#9db5c0;margin:5px 0}
.edu-question-card ol{margin:8px 0;padding-left:22px}.edu-question-card li{padding:3px 0}.edu-question-card li.correct{color:#8de7b2;font-weight:700}
@media(max-width:620px){.edu-option-row{grid-template-columns:minmax(0,1fr) 36px}.edu-correct-check{grid-column:1;grid-row:2;padding:0}.edu-option-remove{grid-column:2;grid-row:1}.edu-question-card{flex-direction:column}}
</style></head><body class="tours-admin"><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">◉ Материалы</a><a class="active" href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/unassigned-panoramas.php">▧ Непривязанные панорамы</a><a href="/admin/tour-categories.php">▦ Направления</a><a href="/admin/hotspot-import.php">⌖ Привязка точек JSON</a><a href="/admin/quest-depth-editor.php">◈ Quest — редактор глубины</a></aside><main><header><div><small>TOUR BUILDER</small><h1><?=$tourRow?htmlspecialchars($tourRow['title']):'Экскурсии'?></h1></div><?php if($tourRow&&$scenes):?><a class="btn" target="_blank" href="/tour.php?id=<?=$edit?>">▶ ПРОСМОТРЕТЬ</a><?php endif;?></header>
<?php if(!$edit || $tab !== 'testing'):?>
<section class="editor tour-archive-panel" style="margin:12px 0;padding:12px">
 <h3>Архив экскурсии ZIP</h3>
 <?php if(isset($_GET['archive_imported'])):?><p role="status">Экскурсия импортирована как черновик. Проверьте и опубликуйте её.</p><?php endif;?>
 <div style="display:flex;gap:12px;flex-wrap:wrap;align-items:center">
 <?php if($tourRow):?><form method="post" action="/admin/tour-archive.php">
 <input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>"><input type="hidden" name="action" value="export"><input type="hidden" name="tour_id" value="<?=$edit?>"><button class="btn">Скачать ZIP экскурсии</button></form><?php endif;?>
 <form method="post" action="/admin/tour-archive.php" enctype="multipart/form-data" onsubmit="this.querySelector('button').disabled=true;this.querySelector('output').textContent='Загрузка и импорт архива…';">
 <input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>"><input type="hidden" name="action" value="import"><input type="file" name="archive" accept=".zip,application/zip" required><button class="btn">Импортировать ZIP</button><output role="status"></output>
 </form></div><small>Импорт создаёт отдельную экскурсию (черновик) и новые панорамы. Существующие записи не заменяются. Размер загрузки зависит от настроек сервера.</small>
</section>
<section class="editor" style="margin:12px 0;padding:12px" id="tour-title-sync" data-tour="<?=$edit?>" data-csrf="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>">
 <div style="display:flex;gap:8px;flex-wrap:wrap;align-items:center">
 <?php if($tourRow):?><button type="button" class="btn" data-sync-scope="current">СИНХРОНИЗИРОВАТЬ ТЕКУЩУЮ ЭКСКУРСИЮ</button><?php endif;?>
 <button type="button" class="btn" data-sync-scope="all">СИНХРОНИЗИРОВАТЬ ВСЕ ЭКСКУРСИИ</button>
 <span data-sync-status role="status" aria-live="polite"></span>
 </div>
 <small>Названия сцен будут приведены к названиям панорам из галереи, включая вручную заданные названия. Остальные настройки сохраняются.</small>
</section>
<script src="/assets/tour-title-sync.js?v=<?=filemtime(__DIR__.'/../assets/tour-title-sync.js')?>" defer></script>
<?php endif;?>
<?php if(!$edit):?><div class="tour-catalog-toolbar"><input type="search" id="tour-search" placeholder="Поиск экскурсии…" aria-label="Поиск экскурсии"><select id="tour-category" aria-label="Направление"><option value="">Все направления</option><option value="0">Без направления</option><?php foreach($categories as $category):?><option value="<?=(int)$category['id']?>"><?=htmlspecialchars($category['title'],ENT_QUOTES)?></option><?php endforeach;?></select><select id="tour-status" aria-label="Публикация"><option value="">Все статусы</option><option value="1">Опубликованы</option><option value="0">Скрыты</option></select><select id="tour-sort" aria-label="Сортировка"><option value="new">Сначала новые</option><option value="name">По названию</option><option value="scenes">По числу сцен</option></select><button type="button" class="btn" data-open-create>＋ Создать</button></div><div class="tour-admin-grid"><form class="editor tour-create-form" method="post"><h2>Новая экскурсия</h2><input type="hidden" name="create" value="1"><label>Название<input name="title" required></label><label>Slug<input name="slug"></label><label>Направление<select name="category_id"><option value="">Без направления</option><?php foreach($categories as $category):?><option value="<?=(int)$category['id']?>"><?=htmlspecialchars($category['title'],ENT_QUOTES,'UTF-8')?></option><?php endforeach;?></select></label><label>Описание<textarea name="description"></textarea></label><button class="btn">＋ СОЗДАТЬ ЭКСКУРСИЮ</button></form><div class="tour-list" id="tour-catalog"><?php foreach($tours as $t):?><div class="tour-catalog-row" data-title="<?=htmlspecialchars($t['title'],ENT_QUOTES)?>" data-category="<?=(int)($t['category_id']??0)?>" data-published="<?=(int)$t['published']?>" data-id="<?=(int)$t['id']?>" data-count="<?=(int)$t['scene_count']?>"><a class="tour-card" href="?edit=<?=$t['id']?>"><?php if(!empty($t['cover'])):?><img class="tour-cover" src="<?=htmlspecialchars($t['cover'],ENT_QUOTES)?>" loading="lazy" alt=""><?php else:?><span class="tour-cover tour-cover-placeholder">◇</span><?php endif;?><div class="tour-catalog-info"><b><?=htmlspecialchars($t['title'])?></b><span>/<?=htmlspecialchars($t['slug'])?> →</span><small><?=htmlspecialchars((string)($t['category_title']??'Без направления'),ENT_QUOTES,'UTF-8')?> · <?=$t['published']?'Опубликована':'Скрыта'?> · <?=(int)$t['scene_count']?> сцен</small></div></a><a class="tour-preview-link" href="/tour.php?id=<?=(int)$t['id']?>" target="_blank" rel="noopener" title="Просмотр">▶</a><form method="post"><input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES)?>"><button name="toggle_publish" value="<?=(int)$t['id']?>" onclick="return confirm('Изменить видимость экскурсии в каталоге? iframe останутся доступны.')"><?=$t['published']?'Скрыть':'Опубликовать'?></button></form></div><?php endforeach;?></div><p id="tour-catalog-empty" hidden>Экскурсии не найдены.</p><div id="tour-pagination" class="tour-pagination"></div></div>
<?php else:?><div class="builder-head"><a href="/admin/tours.php">← Все экскурсии</a><span><?=count($scenes)?> сцен</span></div>
<nav class="tour-builder-tabs" aria-label="Разделы конструктора">
<a class="<?= $tab==='builder'?'active':''?>" href="?edit=<?=$edit?>&amp;tab=builder">Конструктор</a>
<a class="<?= $tab==='testing'?'active':''?>" href="?edit=<?=$edit?>&amp;tab=testing">Итоговый тест <span><?=count($eduItems)?></span></a>
</nav>
<?php if($tab==='testing'):?>
<section class="editor tour-testing" id="tour-testing">
 <div class="tour-testing-heading"><div><small>ЭКСКУРСИЯ / ФИНАЛЬНАЯ ПРОВЕРКА</small><h2>Итоговый тест</h2><p>Вопросы открываются после завершения экскурсии. Поиск объектов и информационные метки настраиваются отдельно.</p></div><strong><?=count($eduItems)?> вопросов</strong></div>
 <p><a class="btn" href="/admin/education.php?tour=<?=$edit?>">◎ Настроить задания непосредственно в панорамах</a></p>
 <?php if(!empty($educationError)):?><p role="alert" class="tour-builder-error"><?=htmlspecialchars($educationError,ENT_QUOTES,'UTF-8')?></p><?php endif;?>
 <?php if(isset($_GET['settings_saved'])):?><p role="status">Настройки запуска сохранены.</p><?php endif;?><?php if(isset($_GET['question_added'])):?><p role="status">Вопрос добавлен.</p><?php endif;?>
 <form method="post" class="editor tour-test-mode">
  <input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>"><input type="hidden" name="save_edu_settings" value="1">
  <h3>Запуск итогового теста</h3>
  <div class="tour-test-mode-options">
   <label><input type="radio" name="launch_mode" value="auto" <?=$eduLaunchMode==='auto'?'checked':''?>><span><b>Автоматически</b><small>Тест откроется у учащихся сразу после завершения экскурсии.</small></span></label>
   <label><input type="radio" name="launch_mode" value="manual" <?=$eduLaunchMode==='manual'?'checked':''?>><span><b>Вручную преподавателем</b><small>После экскурсии учащиеся будут ждать. Преподаватель запустит тест кнопкой в панели группы.</small></span></label>
  </div>
  <button class="btn" type="submit">СОХРАНИТЬ СПОСОБ ЗАПУСКА</button>
 </form>
 <form method="post" class="editor tour-question-form" id="tour-question-form">
  <input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>"><input type="hidden" name="add_edu_question" value="1">
  <h3>Добавить вопрос</h3>
  <label>Текст вопроса<input name="prompt" maxlength="500" required placeholder="Например: Какой орган вырабатывает желчь?"></label>
  <label>Баллы за правильный ответ<input type="number" name="points" value="1" min="1" max="100" required></label>
  <div id="edu-option-list" class="edu-option-list">
   <?php foreach(['','','',''] as $i=>$value):?><div class="edu-option-row"><label class="edu-option-text"><span>Вариант <?=($i+1)?></span><input name="options[]" value="<?=htmlspecialchars($value,ENT_QUOTES,'UTF-8')?>" maxlength="500" required placeholder="Текст варианта"></label><label class="edu-correct-check"><input type="checkbox" name="correct[]" value="<?=$i?>"> Правильный</label><button type="button" class="edu-option-remove" aria-label="Удалить вариант" title="Удалить вариант">×</button></div><?php endforeach;?>
  </div>
  <div class="edu-option-actions"><button type="button" id="edu-option-add">＋ Добавить вариант</button><small id="edu-option-count">4 из 8 вариантов</small></div>
  <button class="btn" type="submit">＋ ДОБАВИТЬ ВОПРОС</button>
  <small>Правильный ответ отмечается галочкой. Для каждого вопроса должен быть отмечен ровно один вариант.</small>
 </form>
 <section id="edu-question-list" class="editor">
  <h3>Вопросы итогового теста</h3>
  <?php if(!$eduItems):?><p>Пока нет вопросов. Добавьте первый вопрос выше.</p><?php endif;?>
  <?php foreach($eduItems as $item):$body=json_decode($item['body'],true)?:[];$correct=(int)($body['answer']??-1);?>
   <article class="edu-question-card"><div><b><?=htmlspecialchars((string)($body['prompt']??'Вопрос'),ENT_QUOTES,'UTF-8')?></b><small><?=count($body['options']??[])?> вариантов · <?= (int)($body['points']??1)?> балл(ов)</small><ol><?php foreach(($body['options']??[]) as $i=>$option):?><li class="<?=$i===$correct?'correct':''?>"><?=htmlspecialchars((string)$option,ENT_QUOTES,'UTF-8')?><?=$i===$correct?' ✓':''?></li><?php endforeach;?></ol></div>
    <form method="post" onsubmit="return confirm('Удалить этот вопрос?')"><input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>"><button class="danger" name="delete_edu_question" value="<?=(int)$item['id']?>">Удалить</button></form>
   </article>
  <?php endforeach;?>
 </section>
</section>
<script>
(()=>{const list=document.getElementById('edu-option-list'),add=document.getElementById('edu-option-add'),count=document.getElementById('edu-option-count'),form=document.getElementById('tour-question-form');if(!list||!add)return;
 const rows=()=>[...list.querySelectorAll('.edu-option-row')];
 function refresh(){const all=rows();all.forEach((row,i)=>{row.querySelector('.edu-option-text span').textContent='Вариант '+(i+1);const check=row.querySelector('input[type=checkbox]');check.value=String(i);row.querySelector('.edu-option-remove').disabled=all.length<=2;});count.textContent=all.length+' из 8 вариантов';add.disabled=all.length>=8;}
 function makeRow(){const row=document.createElement('div');row.className='edu-option-row';const label=document.createElement('label');label.className='edu-option-text';const span=document.createElement('span');span.textContent='Вариант';const input=document.createElement('input');input.name='options[]';input.maxLength=500;input.required=true;input.placeholder='Текст варианта';label.append(span,input);const checkLabel=document.createElement('label');checkLabel.className='edu-correct-check';const check=document.createElement('input');check.type='checkbox';check.name='correct[]';checkLabel.append(check,document.createTextNode(' Правильный'));const remove=document.createElement('button');remove.type='button';remove.className='edu-option-remove';remove.textContent='×';remove.setAttribute('aria-label','Удалить вариант');row.append(label,checkLabel,remove);return row;}
 add.addEventListener('click',()=>{if(rows().length<8){list.append(makeRow());refresh();}});
 list.addEventListener('click',e=>{const remove=e.target.closest('.edu-option-remove');if(remove&&rows().length>2){remove.closest('.edu-option-row').remove();refresh();}});
 list.addEventListener('change',e=>{if(e.target.matches('input[type=checkbox]')&&e.target.checked)rows().forEach(row=>{const c=row.querySelector('input[type=checkbox]');if(c!==e.target)c.checked=false;});});
 form?.addEventListener('submit',e=>{const selected=list.querySelectorAll('input[type=checkbox]:checked').length;if(selected!==1){e.preventDefault();alert('Отметьте галочкой ровно один правильный ответ.');}});
 refresh();
})();
</script>
<?php else:?>
<form class="editor tour-settings" method="post" enctype="multipart/form-data"><input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="save_tour" value="1"><h3>Настройки экскурсии</h3><div class="form-columns"><label>Название<input name="title" required value="<?=htmlspecialchars($tourRow['title'])?>"></label><label>Slug<input name="slug" required value="<?=htmlspecialchars($tourRow['slug'])?>"></label><label>Направление<select name="category_id"><option value="">Без направления</option><?php foreach($categories as $category):?><option value="<?=(int)$category['id']?>" <?=((int)($tourRow['category_id']??0)===(int)$category['id'])?'selected':''?>><?=htmlspecialchars($category['title'],ENT_QUOTES,'UTF-8')?></option><?php endforeach;?></select></label></div><label>Обложка экскурсии<input type="file" name="cover_file" accept="image/jpeg,image/png,image/webp"><?php if(!empty($tourRow['cover'])):?><small>Текущая: <?=htmlspecialchars($tourRow['cover'])?></small><?php endif;?></label><label>Описание<textarea name="description" rows="3"><?=htmlspecialchars($tourRow['description'])?></textarea></label><div class="form-columns"><label>Стартовая сцена<select name="start_scene_id"><option value="">Первая по порядку</option><?php foreach($scenes as $ss):?><option value="<?=$ss['id']?>" <?=$tourRow['start_scene_id']==$ss['id']?'selected':''?>><?=htmlspecialchars($ss['title']?:$ss['panorama_title'])?></option><?php endforeach;?></select></label><label class="check"><input type="checkbox" name="published" <?=$tourRow['published']?'checked':''?>> Опубликована</label></div><button class="btn">СОХРАНИТЬ НАСТРОЙКИ</button></form><?php if($tourRow&&$scenes):?>
<section class="editor tour-link-panel" style="margin:18px 0;padding:20px;border:1px solid #3a6a7c;border-radius:16px">
<h3>🔗 Ссылка для мгновенного запуска экскурсии</h3>
<p style="opacity:.75">Открывает сразу первую выбранную сцену без страницы описания. На ПК просмотр занимает всё окно, а полноэкранный режим браузера включается по нажатию.</p>
<div style="display:flex;gap:10px;flex-wrap:wrap;align-items:center">
<input id="tour-direct-link" readonly aria-label="Прямая ссылка на экскурсию" style="flex:1;min-width:230px" value="<?=htmlspecialchars((isset($_SERVER['HTTPS'])&&$_SERVER['HTTPS']!=='off'?'https':'http').'://'.($_SERVER['HTTP_HOST']??'localhost').'/tour.php?id='.$edit.'&start=1',ENT_QUOTES)?>">
<button class="btn" type="button" id="tour-copy-link">⧉ КОПИРОВАТЬ ССЫЛКУ</button>
<a class="btn" target="_blank" rel="noopener" href="/tour.php?id=<?=$edit?>&start=1">▶ ПРОВЕРИТЬ</a>
</div><small id="tour-copy-status" aria-live="polite"></small>
</section>
<script>
document.getElementById('tour-copy-link')?.addEventListener('click',async()=>{
 const field=document.getElementById('tour-direct-link'),status=document.getElementById('tour-copy-status');
 try{await navigator.clipboard.writeText(field.value);status.textContent='Ссылка скопирована';}
 catch(_){field.select();status.textContent='Выделите ссылку и скопируйте вручную (Ctrl+C)';}
});
</script>
<?php endif;?>
<?php if($tourRow&&$scenes):?>
<section class="editor" data-minivr-export data-tour="<?=$edit?>" data-scenes="<?=htmlspecialchars(json_encode(array_map(static fn($s)=>['image'=>$s['image'],'projection'=>$s['projection'],'stereo'=>$s['stereo'],'duration_seconds'=>$s['duration_seconds']??10],$scenes),JSON_UNESCAPED_SLASHES|JSON_UNESCAPED_UNICODE),ENT_QUOTES,'UTF-8')?>" style="margin:18px 0;padding:20px;border:1px solid #3a6a7c;border-radius:16px">
<h3>🎬 Экспорт экскурсии в видео 360°</h3>
<p>Запись в браузере из исходных эквиректангулярных панорам 2:1. Вкладка должна оставаться активной до завершения. Экспортируется изображение и переходы; интерактивные точки, эффекты и звук пока не включаются.</p>
<div class="form-columns">
<label>Разрешение<select id="export-quality"><option value="1920x960">1920×960</option><option value="3840x1920">3840×1920 (4K по ширине)</option></select></label>
<label>Частота кадров<select id="export-fps"><option value="30">30 FPS</option><option value="24">24 FPS</option></select></label>
<label>Переход между сценами<select id="export-fade"><option value="0">Без перехода</option><option value="1" selected>Плавный 1 с</option><option value="2">Плавный 2 с</option></select></label>
</div>
<?php $exportTracks=$db->query("SELECT title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id")->fetchAll(); ?>
<div class="form-columns"><label>Музыка для видео<select id="export-music"><option value="">Без музыки</option><?php foreach($exportTracks as $track):?><option value="<?=htmlspecialchars($track['file_path'],ENT_QUOTES,'UTF-8')?>"><?=htmlspecialchars($track['title'].' — '.$track['artist'])?></option><?php endforeach;?></select></label><label>Громкость музыки, %<input type="number" id="export-volume" value="70" min="0" max="100"></label></div>
<p>Музыка повторяется до конца видео. Для YouTube используйте композиции с правами на публикацию.</p>
<canvas width="960" height="480" style="width:100%;max-width:480px;aspect-ratio:2/1;background:#000;border-radius:10px"></canvas>
<div style="display:flex;gap:10px;flex-wrap:wrap;margin-top:12px"><button class="btn" type="button" id="export-start">▶ СОЗДАТЬ ВИДЕО 360°</button><button class="btn" type="button" id="export-stop" disabled>■ ЗАВЕРШИТЬ</button></div>
<p id="export-status" role="status" aria-live="polite">MP4 сохраняется, если браузер поддерживает его запись; иначе WebM. Для MP4 метаданные 360° добавляются автоматически. WebM пока экспортируется без пространственных метаданных.</p>
</section>
<script src="/assets/mp4-spherical.js?v=<?=filemtime(__DIR__.'/../assets/mp4-spherical.js')?>" defer></script>
<script src="/assets/tour-export.js?v=<?=filemtime(__DIR__.'/../assets/tour-export.js')?>" defer></script>
<?php endif;?>
<?php if(!empty($orderError)):?><p role="alert" class="tour-builder-error"><?=htmlspecialchars($orderError,ENT_QUOTES,'UTF-8')?></p><?php endif;?>
<div class="tour-workspace"><div class="tour-route-column"><div class="tour-route-toolbar"><strong>Маршрут · <?=count($scenes)?> сцен</strong><button type="button" data-open-picker>＋ Панорамы</button></div><?php if($scenes):?>
<section class="editor tour-storyboard" id="tour-storyboard" aria-labelledby="tour-storyboard-heading">
 <div class="tour-storyboard-heading"><div><small>ШАГ 1 / МАРШРУТ</small><h2 id="tour-storyboard-heading">Конструктор экскурсии</h2><p>Перетащите сцены в нужном порядке или используйте стрелки на телефоне. Сохранение порядка не изменяет точки, озвучку и настройки панорам.</p></div><span class="tour-storyboard-count"><?=count($scenes)?> сцен</span></div>
 <form method="post" class="tour-order-form" data-tour-order-form>
  <input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="reorder_scenes" value="1"><input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>">
  <input type="hidden" name="scene_order" value="<?=htmlspecialchars(json_encode(array_map('intval',array_column($scenes,'id'))),ENT_QUOTES,'UTF-8')?>" data-scene-order>
  <ol class="tour-storyboard-list" data-tour-order-list>
   <?php foreach($scenes as $i=>$s):$storedPoints=json_decode((string)($s['guided_points']??'[]'),true);$guidedCount=is_array($storedPoints)?count($storedPoints):0;$isStart=!empty($tourRow['start_scene_id'])?(int)$tourRow['start_scene_id']===(int)$s['id']:$i===0;?>
   <li class="tour-storyboard-item" data-scene-id="<?=(int)$s['id']?>" draggable="true">
    <span class="tour-storyboard-handle" title="Перетащить сцену" aria-hidden="true">⠿</span>
    <span class="tour-storyboard-number" data-scene-number><?=str_pad((string)($i+1),2,'0',STR_PAD_LEFT)?></span>
    <img class="tour-storyboard-thumb" src="<?=htmlspecialchars((string)($s['preview']?:$s['image']),ENT_QUOTES,'UTF-8')?>" loading="lazy" alt="">
    <div class="tour-storyboard-description"><strong><?=htmlspecialchars((string)($s['title']?:$s['panorama_title']),ENT_QUOTES,'UTF-8')?></strong><small><?=htmlspecialchars(strtoupper($s['projection'].' · '.$s['stereo']),ENT_QUOTES,'UTF-8')?> · <?=($s['duration_seconds']??'')===''?'Время из панорамы':(int)$s['duration_seconds'].' с'?> · <?=$guidedCount?> точек рассказа<?=$isStart?' · СТАРТ':''?></small></div>
    <div class="tour-storyboard-actions"><a href="#scene-edit-<?=(int)$s['id']?>" data-edit-scene>Настроить</a><a href="/viewer.php?id=<?=(int)$s['panorama_id']?>&amp;tour=<?=$edit?>&amp;scene=<?=(int)$s['id']?>" target="_blank" rel="noopener" title="Просмотреть эту сцену">▶</a><button type="button" data-order-up aria-label="Поднять сцену">↑</button><button type="button" data-order-down aria-label="Опустить сцену">↓</button></div>
   </li>
   <?php endforeach;?>
  </ol>
  <div class="tour-order-footer"><button class="btn" type="submit" data-order-save disabled>СОХРАНИТЬ ПОРЯДОК</button><span data-order-status role="status" aria-live="polite"><?php if(isset($_GET['reordered'])):?>Порядок сцен сохранён.<?php else:?>Измените порядок сцен, чтобы сохранить.<?php endif;?></span></div>
 </form>
</section>
<?php endif;?>
</div><div class="tour-scene-column"><h2 class="tour-builder-subtitle">Настройки сцены</h2>
<?php if(!empty($sceneError)):?><p role="alert" style="color:#ffb0a0"><?=htmlspecialchars($sceneError,ENT_QUOTES)?></p><?php endif;?><div class="scene-grid"><?php foreach($scenes as $i=>$s):?><article class="scene-card" id="scene-edit-<?=(int)$s['id']?>"><div class="scene-preview" style="background-image:url('<?=htmlspecialchars($s['preview']?:$s['image'])?>')"><span><?=strtoupper($s['projection'])?> · <?=strtoupper($s['stereo'])?></span><b><?=str_pad((string)($i+1),2,'0',STR_PAD_LEFT)?></b></div><div class="scene-body"><form method="post" class="scene-title-form scene-narration-form"><input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="save_scene" value="1"><input type="hidden" name="scene_id" value="<?=$s['id']?>"><input name="scene_title" value="<?=htmlspecialchars($s['title']?:$s['panorama_title'])?>" aria-label="Название сцены"><label class="scene-duration">Секунд <input type="number" name="duration_seconds" min="0" max="3600" style="width:85px" placeholder="Из панорамы" value="<?=htmlspecialchars((string)($s['duration_seconds']??''))?>"></label>
<div class="scene-audio-guide" data-scene-audio-editor>
 <strong>🎧 Основной аудиокомментарий панорамы</strong>
 <small>Звучит при открытии этой сцены. Если в точке рассказа есть своё аудио, основной голос приостанавливается, а после него продолжается.</small>
 <input type="hidden" name="scene_audio" value="<?=htmlspecialchars((string)($s['scene_audio']??''),ENT_QUOTES,'UTF-8')?>" data-scene-audio-value>
 <div class="scene-audio-guide-controls"><input type="file" accept=".mp3,.ogg,.wav,audio/*" data-scene-audio-file aria-label="Загрузить аудиокомментарий сцены"><button type="button" data-scene-audio-clear>Убрать</button></div>
 <audio controls preload="metadata" data-scene-audio-preview <?php if(empty($s['scene_audio'])):?>hidden<?php else:?>src="<?=htmlspecialchars((string)$s['scene_audio'],ENT_QUOTES,'UTF-8')?>"<?php endif;?>></audio>
 <small data-scene-audio-status role="status" aria-live="polite">MP3 / OGG / WAV, до 20 МБ. После загрузки нажмите «Сохранить сцену».</small>
</div>
<details class="scene-guided-details"><summary>🎙 Повороты, текст и аудио этой сцены</summary>
<div data-guided-editor data-image="<?=htmlspecialchars((string)$s['image'],ENT_QUOTES)?>">
<img data-guided-image alt="Указать направление на панораме" style="display:block;width:100%;aspect-ratio:2/1;object-fit:fill;cursor:crosshair;border-radius:8px;background:#183747">
<small>Нажмите на изображение, чтобы указать точку взгляда. Порядок и звуки сохраняются только для этой сцены экскурсии.</small>
<div data-guided-list></div><button type="button" data-guided-add>＋ Добавить точку</button>
<input type="hidden" name="guidedPoints" value="<?=htmlspecialchars((string)($s['guided_points']??'[]'),ENT_QUOTES)?>">
</div></details>
<div class="scene-location-details" data-tour-geo-scope>
 <strong>📍 Место панорамы</strong>
 <input name="geo_lat" type="hidden" value="<?=htmlspecialchars((string)($s['geo_lat']??''),ENT_QUOTES,'UTF-8')?>">
 <input name="geo_lng" type="hidden" value="<?=htmlspecialchars((string)($s['geo_lng']??''),ENT_QUOTES,'UTF-8')?>">
 <div class="scene-geo-actions">
  <button type="button" data-tour-geo-open>🗺 Выбрать на карте</button>
  <button type="button" data-tour-geo-clear>Убрать точку</button>
 </div>
 <output data-tour-geo-status aria-live="polite"><?php if($s['geo_lat']!==null&&$s['geo_lng']!==null):?><?=htmlspecialchars((string)$s['geo_lat'].'°, '.(string)$s['geo_lng'].'°',ENT_QUOTES,'UTF-8')?><?php else:?>Место ещё не указано<?php endif;?></output>
 <a data-tour-geo-view href="https://www.openstreetmap.org/?mlat=<?=rawurlencode((string)($s['geo_lat']??''))?>&amp;mlon=<?=rawurlencode((string)($s['geo_lng']??''))?>" target="_blank" rel="noopener noreferrer" <?php if($s['geo_lat']===null||$s['geo_lng']===null):?>hidden<?php endif;?>>Проверить на карте ↗</a>
 <small>После выбора точки нажмите «Сохранить сцену».</small>
</div>
<details><summary>Дорожка камеры по времени аудиогида</summary><div data-camera-editor data-panorama="<?=(int)$s['panorama_id']?>">
<input type="hidden" name="camera_keyframes" value="<?=htmlspecialchars((string)($s['camera_keyframes']??'[]'),ENT_QUOTES,'UTF-8')?>">
<button type="button" data-camera-open>Открыть панораму и записать ракурсы</button><span data-camera-count></span><p>Запустите основной аудиогид, поверните или приблизьте панораму и добавьте кадр на текущем времени. Затем сохраните сцену.</p></div></details>
<details><summary>Стартовый ракурс панорамы (независимо от точек рассказа)</summary><div data-start-view data-panorama="<?=(int)$s['panorama_id']?>"><label>Yaw <input type="number" name="start_yaw" min="-180" max="180" step="any" value="<?=htmlspecialchars((string)($s['start_yaw']??''))?>"></label><label>Pitch <input type="number" name="start_pitch" min="-85" max="85" step="any" value="<?=htmlspecialchars((string)($s['start_pitch']??''))?>"></label><label>FOV <input type="number" name="start_fov" min="30" max="95" step="any" value="<?=htmlspecialchars((string)($s['start_fov']??''))?>"></label><button type="button" data-start-pick>Настроить стартовый вид</button><button type="button" data-start-clear>Сбросить</button><small>Этот ракурс применяется только при открытии сцены и не является точкой рассказа. После выбора нажмите «Сохранить сцену».</small></div></details><button class="scene-save-button" title="Сохранить сцену, координаты и точки">✓ СОХРАНИТЬ СЦЕНУ</button></form>
<small><?=$s['hotspot_count']?> HOTSPOTS<?=$tourRow['start_scene_id']==$s['id']?' · START':''?></small>
<div class="scene-actions"><a href="?edit=<?=$edit?>&move=<?=$s['id']?>&dir=up">↑</a><a href="?edit=<?=$edit?>&move=<?=$s['id']?>&dir=down">↓</a><a href="/admin/hotspots.php?scene=<?=$s['id']?>">ТОЧКИ</a><a class="danger" onclick="return confirm('Удалить сцену?')" href="?edit=<?=$edit?>&delete_scene=<?=$s['id']?>">×</a></div>
</div></article><?php endforeach;?></div></div></div>
<form class="editor add-scene" method="post" id="tour-add-scene"><input type="hidden" name="add_scene" value="1"><input type="hidden" name="tour_id" value="<?=$edit?>"><input type="hidden" name="csrf_token" value="<?=htmlspecialchars($_SESSION['tour_builder_csrf'],ENT_QUOTES,'UTF-8')?>">
<h3>Шаг 3. Добавить панорамы</h3><p>Отметьте панорамы. Они добавятся в конец маршрута в порядке списка.</p>
<?php if(!empty($addError)):?><p role="alert"><?=htmlspecialchars($addError,ENT_QUOTES,'UTF-8')?></p><?php endif;?>
<?php if(isset($_GET['added'])):?><p role="status">Добавлено сцен: <?=(int)$_GET['added']?></p><?php endif;?>
<div class="form-columns"><label>Поиск<input type="search" data-pano-search placeholder="Название панорамы"></label><label>Сортировка<select data-pano-sort><option value="name-asc">По имени: А–Я</option><option value="name-desc">По имени: Я–А</option><option value="date-desc">По дате: сначала новые</option><option value="date-asc">По дате: сначала старые</option></select></label></div><small>Уже добавленные в эту экскурсию панорамы скрыты. Доступно: <?=count($panos)?></small><?php if(!$panos):?><p>Нет доступных панорам для добавления.</p><?php endif;?>
<div style="display:flex;gap:8px;flex-wrap:wrap"><button type="button" data-pano-all>Выбрать найденные</button><button type="button" data-pano-clear>Снять все</button><output data-pano-count aria-live="polite">Выбрано: 0</output></div>
<div class="tour-pano-picker" data-pano-picker style="max-height:420px;overflow:auto"><?php foreach($panos as $p):?>
<label class="tour-pano-option" data-pano-id="<?=(int)$p['id']?>" data-pano-title="<?=htmlspecialchars((string)$p['title'],ENT_QUOTES,'UTF-8')?>" data-pano-date="<?=htmlspecialchars((string)($p['created_at']??''),ENT_QUOTES,'UTF-8')?>" style="cursor:pointer;position:relative"><input type="checkbox" name="panorama_ids[]" value="<?=(int)$p['id']?>" style="position:absolute;top:8px;left:8px;width:20px;height:20px;z-index:1"><img src="<?=htmlspecialchars((string)($p['preview']?:$p['image']),ENT_QUOTES,'UTF-8')?>" alt="" loading="lazy"><span><?=htmlspecialchars((string)$p['title'],ENT_QUOTES,'UTF-8')?></span></label>
<?php endforeach;?></div><button class="btn" data-pano-add <?=$panos?'':'disabled'?>>＋ ДОБАВИТЬ ВЫБРАННЫЕ</button></form>
<?php endif;?>
<?php endif;?>
</main>
<?php if($edit):?>
<section class="tour-geo-picker-overlay" id="tour-geo-picker-dialog" role="dialog" aria-modal="true" aria-labelledby="tour-geo-picker-heading" hidden>
 <div class="tour-geo-picker-panel">
  <header class="tour-geo-picker-heading"><div><small>GEOLOCATION</small><h2 id="tour-geo-picker-heading">Выберите точку на карте</h2></div><button type="button" id="tour-geo-picker-close" aria-label="Закрыть карту">×</button></header>
  <p>Найдите место панорамы, нажмите на карте — появится маркер. Его можно перетащить для уточнения.</p>
  <div id="tour-geo-picker-map" aria-label="Интерактивная карта для выбора координат"></div>
  <div class="tour-geo-picker-location"><output id="tour-geo-picker-coordinates" aria-live="polite">Точка не выбрана</output><div><button type="button" id="tour-geo-picker-center">📍 Точка в центре карты</button><button type="button" id="tour-geo-picker-near">◎ Моё местоположение</button></div></div>
  <div class="tour-geo-picker-actions"><button type="button" id="tour-geo-picker-cancel">Отмена</button><button type="button" id="tour-geo-picker-apply" disabled>✓ Применить точку</button></div>
  <small>Используется OpenStreetMap. Координаты записываются в сцену после нажатия «Сохранить сцену».</small>
 </div>
</section>
<script src="/assets/vendor/leaflet/leaflet.js?v=<?=filemtime(__DIR__.'/../assets/vendor/leaflet/leaflet.js')?>" defer></script>
<script src="/assets/tour-geo-picker.js?v=<?=filemtime(__DIR__.'/../assets/tour-geo-picker.js')?>" defer></script>
<?php endif;?>
<script src="/assets/scene-audio-editor.js?v=<?=filemtime(__DIR__.'/../assets/scene-audio-editor.js')?>" defer></script><script src="/assets/guided-points-editor.js?v=<?=filemtime(__DIR__.'/../assets/guided-points-editor.js')?>" defer></script><script src="/assets/tour-builder.js?v=<?=filemtime(__DIR__.'/../assets/tour-builder.js')?>" defer></script><script src="/assets/camera-track-editor.js" defer></script><script src="/assets/tour-start-view.js?v=<?=filemtime(__DIR__.'/../assets/tour-start-view.js')?>" defer></script><script src="/assets/tours-admin.js?v=<?=filemtime(__DIR__.'/../assets/tours-admin.js')?>" defer></script></body></html>

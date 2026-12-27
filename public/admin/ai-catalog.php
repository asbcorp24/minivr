<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/db.php';
if(!($_SESSION['admin']??false)){http_response_code(403);exit('Доступ запрещён');}
if(empty($_SESSION['ai_catalog_csrf']))$_SESSION['ai_catalog_csrf']=bin2hex(random_bytes(32));
$csrf=$_SESSION['ai_catalog_csrf'];session_write_close();
$db=db();
if(!dbIsMysql($db))$db->exec("CREATE TABLE IF NOT EXISTS panorama_ai_index(panorama_id INTEGER PRIMARY KEY,image TEXT NOT NULL,model TEXT NOT NULL,vectors TEXT NOT NULL,tags TEXT NOT NULL,category TEXT NOT NULL,updated_at TEXT DEFAULT CURRENT_TIMESTAMP)");
if(!dbIsMysql($db)&&!in_array('scores',array_column($db->query('PRAGMA table_info(panorama_ai_index)')->fetchAll(),'name'),true))$db->exec("ALTER TABLE panorama_ai_index ADD COLUMN scores TEXT NOT NULL DEFAULT '[]'");
$db->exec("DELETE FROM panorama_ai_index WHERE NOT EXISTS(SELECT 1 FROM panoramas p WHERE p.id=panorama_id AND p.image=panorama_ai_index.image)");
if(isset($_GET['api'])){
 header('Content-Type: application/json; charset=utf-8');header('Cache-Control: no-store');
 try{
 if($_SERVER['REQUEST_METHOD']==='POST'){
  if(!hash_equals($csrf,(string)($_SERVER['HTTP_X_CSRF_TOKEN']??'')))throw new RuntimeException('Неверный токен');
  $raw=file_get_contents('php://input',false,null,0,300000);$data=json_decode($raw,true,512,JSON_THROW_ON_ERROR);
  if(($data['action']??'')==='apply'){
   $ids=array_slice(array_unique(array_map('intval',$data['ids']??[])),0,500);
   $db->beginTransaction();$find=$db->prepare('SELECT a.tags FROM panorama_ai_index a JOIN panoramas p ON p.id=a.panorama_id AND p.image=a.image WHERE p.id=?');
   $insert=$db->prepare('INSERT OR IGNORE INTO panorama_tags(name) VALUES(?)');$map=$db->prepare('INSERT OR IGNORE INTO panorama_tag_map(panorama_id,tag_id) SELECT ?,id FROM panorama_tags WHERE name=?');
   $count=0;$added=0;foreach($ids as $id){$find->execute([$id]);$tags=json_decode((string)$find->fetchColumn(),true);if(!is_array($tags)||!$tags)continue;foreach($tags as $tag){$insert->execute([$tag]);$map->execute([$id,$tag]);$added+=$map->rowCount();}$count++;}
   $db->commit();echo json_encode(['ok'=>true,'count'=>$count,'added'=>$added]);exit;
  }
  $id=(int)($data['id']??0);$q=$db->prepare('SELECT image FROM panoramas WHERE id=?');$q->execute([$id]);$image=$q->fetchColumn();
  if(!$image||$image!==($data['image']??null))throw new RuntimeException('Изображение изменилось');
  if(($data['model']??'')!=='mobileclip-s0-v1')throw new RuntimeException('Неизвестная модель');
  $vectors=$data['vectors']??[];if(!is_array($vectors)||count($vectors)<1||count($vectors)>6)throw new RuntimeException('Некорректные векторы');
  foreach($vectors as $v){if(!is_array($v)||count($v)!==512)throw new RuntimeException('Размер вектора');foreach($v as $n)if(!is_numeric($n)||!is_finite((float)$n)||abs((float)$n)>1.01)throw new RuntimeException('Некорректный вектор');}
  $tags=array_slice(array_values(array_unique(array_filter($data['tags']??[],static fn($t)=>is_string($t)&&strlen($t)<=80&&trim($t)!==''))),0,12);
  $category=(string)($data['category']??'');if(strlen($category)>100)throw new RuntimeException('Категория');
  $scores=[];foreach(array_slice($data['scores']??[],0,12) as $entry){if(is_array($entry)&&is_string($entry['tag']??null)&&strlen($entry['tag'])<=80&&is_numeric($entry['score']??null)&&abs((float)$entry['score'])<=1)$scores[]=['tag'=>$entry['tag'],'score'=>(float)$entry['score']];}
  $db->beginTransaction();
  $db->prepare("INSERT OR REPLACE INTO panorama_ai_index(panorama_id,image,model,vectors,tags,category,scores,updated_at) VALUES(?,?,?,?,?,?,?,CURRENT_TIMESTAMP)")->execute([$id,$image,'mobileclip-s0-v1',json_encode($vectors),json_encode($tags,JSON_UNESCAPED_UNICODE),$category,json_encode($scores,JSON_UNESCAPED_UNICODE)]);
  if(!empty($data['applyTags'])){
   $insert=$db->prepare('INSERT OR IGNORE INTO panorama_tags(name) VALUES(?)');
   $map=$db->prepare('INSERT OR IGNORE INTO panorama_tag_map(panorama_id,tag_id) SELECT ?,id FROM panorama_tags WHERE name=?');
   foreach($tags as $tag){$insert->execute([$tag]);$map->execute([$id,$tag]);}
  }
  $db->commit();echo json_encode(['ok'=>true]);exit;
 }
 $rows=$db->query("SELECT p.id,p.title,p.image,p.preview,p.projection,p.stereo,a.model,a.vectors,a.tags,a.category,a.scores,a.updated_at FROM panoramas p LEFT JOIN panorama_ai_index a ON a.panorama_id=p.id AND a.image=p.image ORDER BY p.id DESC")->fetchAll();
 echo json_encode(['ok'=>true,'items'=>$rows],JSON_UNESCAPED_UNICODE|JSON_INVALID_UTF8_SUBSTITUTE);exit;
 }catch(Throwable $e){if($db->inTransaction())$db->rollBack();http_response_code(400);echo json_encode(['ok'=>false,'error'=>$e->getMessage()],JSON_UNESCAPED_UNICODE);exit;}
}
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>ИИ-каталогизация — MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>
.ai-toolbar{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin:12px 0}.ai-table{width:100%;border-collapse:collapse}.ai-table td,.ai-table th{padding:8px;border-bottom:1px solid #31505d;text-align:left}.ai-table img{width:100px;height:50px;object-fit:cover}.ai-scroll{max-height:55vh;overflow:auto}.ai-table button{font-size:12px;padding:6px}.ai-toolbar input{max-width:300px}#ai-progress{width:100%}
</style></head><body><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">Панорамы</a><a href="/admin/gallery.php">Галерея рисунков</a><a href="/admin/models.php">Нейросети</a><a class="active" href="/admin/ai-catalog.php">ИИ-каталогизация</a></aside><main id="ai-catalog" data-csrf="<?=htmlspecialchars($csrf,ENT_QUOTES,'UTF-8')?>"><h1>ИИ-каталогизация</h1><p>MobileCLIP-S0 · полностью локальная обработка в браузере. Библиотеки и веса заранее устанавливаются администратором через раздел «Нейросети». Фотографии и запросы не отправляются во внешние ИИ-сервисы.</p><div class="ai-toolbar"><select id="ai-scope"><option value="new">Необработанные</option><option value="all">Все</option><option value="selected">Выбранные</option></select><label><input type="checkbox" id="ai-apply"> Добавлять предложенные теги в каталог</label><button id="ai-start">Начать анализ</button><button id="ai-stop" disabled>Остановить</button></div><progress id="ai-progress" max="1" value="0"></progress><p id="ai-status" role="status">Загрузка каталога…</p><div class="ai-toolbar"><input id="ai-filter" placeholder="Название, категория, тег"><select id="ai-category"><option value="">Все категории</option></select><select id="ai-state"><option value="">Все статусы</option><option value="ready">С тегами</option><option value="empty">Без тегов после анализа</option><option value="new">Не обработано</option></select><button id="ai-apply-selected">Применить теги выбранных</button><button id="ai-apply-visible">Применить теги видимых</button><button id="ai-select">Отметить видимые</button><button id="ai-clear">Снять выбор</button><button id="ai-search">Поиск по смыслу (английский)</button><button id="ai-duplicates">Похожие / дубликаты</button></div><div id="ai-summary"></div><div id="ai-results" aria-live="polite"></div><div class="ai-scroll"><table class="ai-table"><thead><tr><th>Выбор</th><th>Превью</th><th>Название</th><th>Категория</th><th>Теги</th><th>Статус</th><th>Действия</th></tr></thead><tbody id="ai-rows"></tbody></table></div></main><script type="module" src="/assets/ai-catalog.js?v=3"></script></body></html>

<?php
require_once __DIR__.'/../../src/auth.php';
authStart();authRequire(['admin']);
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/panorama-thumbnails.php';
require_once __DIR__.'/../../src/admin-panorama-list.php';
$db=db();
if(!isset($_SESSION['unassigned_csrf']))$_SESSION['unassigned_csrf']=bin2hex(random_bytes(32));
function esc($v):string{return htmlspecialchars((string)$v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
function opts(array $options,$value):void{foreach($options as $k=>$v)echo '<option value="'.esc($k).'"'.((string)$k===(string)$value?' selected':'').'>'.esc($v).'</option>';}
function unassignedUrl(array $params,array $changes=[]):string{unset($params['tour']);return '/admin/unassigned-panoramas.php?'.http_build_query(array_replace($params,$changes),'','&',PHP_QUERY_RFC3986);}
$input=$_GET;$input['tour']='0';
$error='';$added=null;
if($_SERVER['REQUEST_METHOD']==='POST'){
 try{
  if(!hash_equals($_SESSION['unassigned_csrf'],(string)($_POST['csrf']??'')))throw new RuntimeException('Сессия устарела. Обновите страницу.');
  $tour=(int)($_POST['tour_id']??0);$raw=$_POST['panorama_ids']??[];
  if(!$tour||!is_array($raw)||!$raw||count($raw)>10000)throw new RuntimeException('Выберите экскурсию и панорамы.');
  $ids=array_values(array_unique(array_filter(array_map('intval',$raw),static fn($v)=>$v>0)));
  $mysql=$db->getAttribute(PDO::ATTR_DRIVER_NAME)==='mysql';
  $db->beginTransaction();
  $q=$db->prepare('SELECT id FROM tours WHERE id=?'.($mysql?' FOR UPDATE':''));$q->execute([$tour]);if(!$q->fetchColumn())throw new RuntimeException('Экскурсия не найдена.');
  $q=$db->prepare('SELECT COALESCE(MAX(sort_order),0) FROM tour_scenes WHERE tour_id=?');$q->execute([$tour]);$order=(int)$q->fetchColumn();
  $find=$db->prepare('SELECT p.title FROM panoramas p WHERE p.id=? AND NOT EXISTS(SELECT 1 FROM tour_scenes s WHERE s.panorama_id=p.id)');
  $insert=$db->prepare("INSERT INTO tour_scenes(tour_id,panorama_id,title,sort_order,guided_points) VALUES(?,?,?,?,'[]')");
  $count=0;foreach($ids as $id){$find->execute([$id]);$title=$find->fetchColumn();if($title===false)continue;$order+=10;$insert->execute([$tour,$id,$title,$order]);$count++;}
  $db->commit();
  $params=adminPanoramaPage($db,$input)['params'];
  $_SESSION['unassigned_notice']=['count'=>$count,'skipped'=>count($ids)-$count,'tour'=>$tour];
  header('Location: '.unassignedUrl($params));exit;
 }catch(Throwable $e){if($db->inTransaction())$db->rollBack();error_log('Unassigned panoramas: '.$e->getMessage());$error=$e instanceof RuntimeException&&!($e instanceof PDOException)?$e->getMessage():'Не удалось привязать панорамы.';}
}
$notice=$_SESSION['unassigned_notice']??null;unset($_SESSION['unassigned_notice']);
$list=adminPanoramaPage($db,$input);$p=$list['params'];
$unassigned=(int)$db->query('SELECT COUNT(*) FROM panoramas p WHERE NOT EXISTS(SELECT 1 FROM tour_scenes s WHERE s.panorama_id=p.id)')->fetchColumn();
$tags=[0=>'Все теги'];foreach($list['tags'] as $t)$tags[$t['id']]=$t['name'];
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Непривязанные панорамы</title><link rel="stylesheet" href="/assets/admin.css"><style>
.unassigned main{min-width:0}.ua-filters{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:10px;padding:14px;border:1px solid var(--line);background:var(--panel);border-radius:8px}.ua-filters label{display:grid;gap:5px;font-size:12px;min-width:0}.ua-search{grid-column:span 2}.ua-toolbar{position:sticky;top:0;z-index:5;display:flex;align-items:center;gap:8px;flex-wrap:wrap;padding:12px;background:var(--panel);border:1px solid var(--line);border-radius:8px;margin:12px 0}.ua-toolbar select{max-width:100%;min-width:180px;flex:1}.ua-toolbar button,.ua-pages a{padding:8px 12px;font:13px system-ui}.ua-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(180px,1fr));gap:10px}.ua-card{position:relative;display:grid;gap:6px;padding:8px;border:1px solid var(--line);border-radius:8px;background:var(--panel);min-width:0;cursor:pointer}.ua-card:has(input:checked){border-color:#78eaff;background:#163744}.ua-card img{width:100%;aspect-ratio:2/1;object-fit:cover;border-radius:4px}.ua-card input{position:absolute;top:14px;left:14px;width:22px;height:22px;accent-color:#157b97}.ua-card strong{overflow-wrap:anywhere;font-size:13px}.ua-card small{color:#a2b8c3;font-size:11px}.ua-card a,.ua-pages a,.ua-filters a,.ua-notice a{color:var(--cyan)}.ua-pages{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin:16px 0}.ua-notice{padding:12px;border:1px solid var(--line);border-radius:8px;margin:12px 0}.ua-error{color:#ffb0a0}@media(max-width:520px){.ua-search{grid-column:1/-1}.ua-grid{grid-template-columns:repeat(2,minmax(0,1fr))}.ua-toolbar select{min-width:0;width:100%}}
</style></head><body class="unassigned"><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">◉ Панорамы</a><a class="active" href="/admin/unassigned-panoramas.php">▧ Непривязанные панорамы</a><a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/tour-categories.php">▦ Направления</a><a href="/">↗ Открыть сайт</a></aside><main>
<header><div><small>ПАНОРАМЫ / МАРШРУТЫ</small><h1>Непривязанные панорамы</h1></div><a class="btn" href="/admin/tours.php">Экскурсии</a></header>
<p>Ни в одной экскурсии: <b><?=$unassigned?></b>. Найдено по фильтрам: <b><?=$list['total']?></b>.</p>
<?php if($error):?><p class="ua-notice ua-error" role="alert"><?=esc($error)?></p><?php endif;?>
<?php if($notice):?><p class="ua-notice" role="status">Добавлено: <?=(int)$notice['count']?>. Пропущено (уже привязаны или удалены): <?=(int)$notice['skipped']?>. <a href="/admin/tours.php?edit=<?=(int)$notice['tour']?>">Открыть экскурсию →</a></p><?php endif;?>
<form method="get" class="ua-filters">
<label class="ua-search">Поиск<input name="q" type="search" placeholder="Название, описание, тег…" value="<?=esc($p['q'])?>"></label>
<label>Тег<select name="tag"><?php opts($tags,$p['tag']);?></select></label>
<label>Статус<select name="published"><?php opts([''=>'Все','1'=>'Опубликованы','0'=>'Скрытые'],$p['published']);?></select></label>
<label>Проекция<select name="projection"><?php opts([''=>'Все','360'=>'360°','180'=>'180°','flat'=>'Плоская'],$p['projection']);?></select></label>
<label>Стерео<select name="stereo"><?php opts([''=>'Все','mono'=>'Mono','sbs'=>'SBS','tb'=>'Top / Bottom'],$p['stereo']);?></select></label>
<label>Сортировка<select name="sort"><?php opts(['new'=>'Сначала новые','old'=>'Сначала старые','name'=>'Название А–Я','name_desc'=>'Название Я–А','resolution_desc'=>'Большие разрешения','resolution_asc'=>'Малые разрешения'],$p['sort']);?></select></label>
<label>На странице<select name="limit"><?php opts([10=>10,25=>25,50=>50,100=>100],$p['limit']);?></select></label>
<div><button type="submit">Найти</button> <a href="/admin/unassigned-panoramas.php">Сбросить</a></div>
</form>
<form method="post" id="ua-form" action="<?=esc(unassignedUrl($p))?>">
<input type="hidden" name="csrf" value="<?=esc($_SESSION['unassigned_csrf'])?>">
<div class="ua-toolbar"><button type="button" id="ua-all">Выбрать страницу</button><button type="button" id="ua-clear">Снять все</button><output id="ua-count" aria-live="polite">Выбрано: 0</output>
<select name="tour_id" required aria-label="Экскурсия"><option value="">Выберите экскурсию…</option><?php foreach($list['tours'] as $t):?><option value="<?=(int)$t['id']?>"><?=esc($t['title'])?></option><?php endforeach;?></select><button class="btn" id="ua-submit" type="submit">＋ Привязать</button><a href="/admin/tours.php" target="_blank" rel="noopener">Создать экскурсию ↗</a></div>
<div class="ua-grid"><?php foreach($list['items'] as $item):?><label class="ua-card"><input type="checkbox" name="panorama_ids[]" value="<?=(int)$item['id']?>" aria-label="<?=esc($item['title'])?>"><img loading="lazy" src="<?=esc(panoramaThumbnailUrl($item['image'],'thumb'))?>" alt=""><strong><?=esc($item['title'])?></strong><small><?=esc($item['projection'])?> · <?=esc($item['stereo'])?> · <?=$item['published']?'Опубликована':'Скрыта'?></small><?php if($item['tags']):?><small><?=esc($item['tags'])?></small><?php endif;?><a href="/viewer.php?id=<?=(int)$item['id']?>" target="_blank" rel="noopener">Просмотр ↗</a></label><?php endforeach;?></div>
<?php if(!$list['items']):?><p>Нет панорам, соответствующих фильтрам.</p><?php endif;?>
</form>
<nav class="ua-pages" aria-label="Страницы"><?php if($list['page']>1):?><a href="<?=esc(unassignedUrl($p,['page'=>$list['page']-1]))?>">← Назад</a><?php endif;?><span>Страница <?=$list['page']?> из <?=$list['pages']?></span><?php if($list['page']<$list['pages']):?><a href="<?=esc(unassignedUrl($p,['page'=>$list['page']+1]))?>">Далее →</a><?php endif;?></nav>
</main><script src="/assets/unassigned-panoramas.js?v=<?=filemtime(__DIR__.'/../assets/unassigned-panoramas.js')?>" defer></script></body></html>

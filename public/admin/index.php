<?php require_once __DIR__.'/../../src/auth.php';authStart();if(isset($_GET['logout'])){header('Location:/account.php');exit;}authRequire(['admin']);require_once __DIR__.'/../../src/panorama-thumbnails.php';require_once __DIR__.'/../../src/admin-panorama-list.php';
if(!isset($_SESSION['publish_csrf']))$_SESSION['publish_csrf']=bin2hex(random_bytes(32));
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['toggle_publish'])){
 if(!hash_equals($_SESSION['publish_csrf'],(string)($_POST['csrf']??''))){http_response_code(403);exit('Неверный защитный токен');}
 $id=(int)$_POST['toggle_publish'];$q=db()->prepare('UPDATE panoramas SET published=CASE WHEN published=1 THEN 0 ELSE 1 END WHERE id=?');$q->execute([$id]);
 header('Location: '.adminPanoramaListUrl($_GET));exit;
}
if(isset($_GET['delete'])){$q=db()->prepare("DELETE FROM panoramas WHERE id=?");$q->execute([(int)$_GET['delete']]);header('Location: '.adminPanoramaListUrl($_GET));exit;}$list=adminPanoramaPage(db(),$_GET);$panos=$list['items'];$params=$list['params'];
function listEscape($v):string{return htmlspecialchars((string)$v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
function listSelect(string $name,array $options,$value):void{
 echo '<select name="'.listEscape($name).'">';
 foreach($options as $key=>$label)echo '<option value="'.listEscape($key).'"'.((string)$key===(string)$value?' selected':'').'>'.listEscape($label).'</option>';
 echo '</select>';
}
function panoramaAdminImageInfo(string $url): string {
    // Read the original upload, not its 320px thumbnail.
    if (!preg_match('~^/uploads/([a-zA-Z0-9_-]+\\.(?:jpg|jpeg|png|webp))$~iD', $url, $m)) return 'Размер неизвестен';
    $path=UPLOAD_DIR.'/'.$m[1];
    if (!is_file($path) || is_link($path)) return 'Файл не найден';
    $size=@getimagesize($path);
    if (!$size) return 'Размер неизвестен';
    $bytes=@filesize($path);
    $label=number_format((int)$size[0],0,'',' ').' × '.number_format((int)$size[1],0,'',' ').' px';
    if ($bytes!==false) $label.=' · '.number_format($bytes/1048576,2,',',' ').' МБ';
    return $label;
}
?>
<!doctype html>
<html lang="ru"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width">
<link rel="stylesheet" href="/assets/admin.css">
<link rel="stylesheet" href="/assets/panorama-upload.css?v=<?=filemtime(__DIR__.'/../assets/panorama-upload.css')?>">
<title>MiniVR Control</title>
<style>.pano-filters{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:10px;padding:14px;background:var(--panel);border:1px solid var(--line);align-items:end}.pano-filters label{display:grid;gap:5px;color:#92abb8;font-size:12px;min-width:0}.pano-search{grid-column:span 2}.pano-filter-actions{display:flex;align-items:center;gap:12px}.pano-filter-actions a,.pano-pages a{color:var(--cyan);text-decoration:none}.pano-pages{display:flex;gap:6px;flex-wrap:wrap;align-items:center;margin-top:16px}.pano-pages a,.pano-pages span{padding:9px 13px;border:1px solid var(--line)}.pano-pages .current{background:#124352;border-color:var(--cyan)}@media(max-width:550px){.pano-search{grid-column:1/-1}.pano-filters{grid-template-columns:repeat(2,minmax(0,1fr))}}</style>
</head><body>
<aside><div class="logo">MINI<span>VR</span></div>
<a class="active">◉ Панорамы</a><a href="/admin/panorama-seam-tool.php">⌖ Проверка шва</a><a href="/admin/users.php">Пользователи</a><a href="/admin/object360.php">◈ Сфероцилиндрические панорамы</a><a href="/admin/gallery.php">▣ Галерея рисунков</a><a href="/admin/panorama-shares.php">⇧ Совместное редактирование</a><a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/unassigned-panoramas.php">▧ Непривязанные панорамы</a><a href="/admin/tour-categories.php">▦ Направления экскурсий</a>
<a href="/admin/education.php">◎ Задания в панорамах</a>
<a href="/admin/hotspot-import.php">⌖ Привязка точек JSON</a>
<a href="/admin/embeds.php">⇧ Встраивание</a><a href="/admin/music.php">♫ Музыка</a><a href="/admin/applications.php">↓ Приложения</a><a href="/admin/native-sync.php">⇩ Токены синхронизации</a><a href="/admin/models.php">✦ Нейросети</a><a href="/admin/ai-catalog.php">✦ ИИ-каталогизация</a>
<a href="/admin/storage.php">▥ Статистика</a><a href="/admin/cleanup.php">♻ Очистка файлов</a><a href="/">↗ Открыть сайт</a><a href="?logout=1">⏻ Выход</a>
<a href="/admin/quest-depth-editor.php">◈ Quest — редактор глубины</a></aside><main>
<header><div><small>CONTENT SYSTEM</small><h1>Панорамы</h1></div><a class="btn" href="/admin/panorama.php">＋ ЗАГРУЗИТЬ</a></header>
<div class="stats"><div><b><?=$list['all']?></b><span>ПАНОРАМ</span></div><div><b><?=$list['online']?></b><span>ОПУБЛИКОВАНО</span></div></div>
<?php require __DIR__.'/../../src/admin-panorama-bulk-panel.php'; ?>
<section id="panorama-list" style="scroll-margin-top:12px">
<h2>Список панорам</h2>
<form class="pano-filters" method="get" action="/admin/#panorama-list">
<label class="pano-search">Поиск<input name="q" type="search" placeholder="Название, описание, тег…" value="<?=listEscape($params['q'])?>"></label>
<label>Статус<?php listSelect('published',[''=>'Все','1'=>'Опубликованы','0'=>'Скрытые'],$params['published']);?></label>
<label>Проекция<?php listSelect('projection',[''=>'Все','360'=>'360°','180'=>'180°','flat'=>'Плоская'],$params['projection']);?></label>
<label>Стерео<?php listSelect('stereo',[''=>'Все','mono'=>'Mono','sbs'=>'SBS','tb'=>'Top / Bottom'],$params['stereo']);?></label>
<label>Тег<?php $tagOptions=[0=>'Все теги'];foreach($list['tags'] as $t)$tagOptions[(int)$t['id']]=$t['name'];listSelect('tag',$tagOptions,$params['tag']);?></label>
<label>Экскурсия<?php $tourOptions=[''=>'Все экскурсии',0=>'Без экскурсии'];foreach($list['tours'] as $t)$tourOptions[(int)$t['id']]=$t['title'];listSelect('tour',$tourOptions,$params['tour']);?></label>
<label>Сортировка<?php listSelect('sort',['new'=>'Сначала новые','old'=>'Сначала старые','name'=>'Название А–Я','name_desc'=>'Название Я–А','published'=>'Сначала опубликованные','projection'=>'По проекции','resolution_asc'=>'Разрешение: маленькие сначала','resolution_desc'=>'Разрешение: большие сначала','width_asc'=>'Ширина: маленькие сначала','width_desc'=>'Ширина: большие сначала','bytes_asc'=>'Размер файла: меньшие сначала','bytes_desc'=>'Размер файла: большие сначала'],$params['sort']);?></label>
<label>На странице<?php listSelect('limit',[10=>'10',25=>'25',50=>'50',100=>'100'],$params['limit']);?></label>
<div class="pano-filter-actions"><button type="submit">НАЙТИ</button><a href="/admin/#panorama-list">Сбросить</a></div>
</form>
<p class="hint">Найдено: <?=$list['total']?> из <?=$list['all']?> · <?=$list['total']?$list['offset']+1:0?>–<?=min($list['total'],$list['offset']+$list['limit'])?></p>
<div class="table"><?php if(!$panos):?><p style="padding:16px">Панорамы не найдены.</p><?php endif;foreach($panos as $p): ?>
 <div class="row">
  <a class="mini" href="/admin/download-panorama.php?id=<?=(int)$p['id']?>" download title="Скачать оригинальное изображение панорамы" aria-label="Скачать панораму: <?=htmlspecialchars($p['title'],ENT_QUOTES)?>" style="display:block;background-image:url('<?=htmlspecialchars(panoramaThumbnailUrl($p['image'],'thumb'),ENT_QUOTES)?>')"></a>
  <div class="grow"><b><?=htmlspecialchars($p['title'])?></b><small>/<?=htmlspecialchars($p['slug'])?></small><small title="Разрешение и размер оригинальной фотографии" style="display:block;margin-top:5px;color:#9fc2ce"><?=htmlspecialchars(panoramaAdminImageInfo((string)$p['image']))?></small><small><?=listEscape($p['projection'])?> · <?=listEscape($p['stereo'])?><?=empty($p['tags'])?'':' · '.listEscape($p['tags'])?></small></div>
  <span class="status"><?=$p['published']?'ONLINE':'СКРЫТА'?></span>
  <form method="post" action="<?=listEscape(adminPanoramaListUrl($params))?>" style="display:inline"><input type="hidden" name="csrf" value="<?=htmlspecialchars($_SESSION['publish_csrf'],ENT_QUOTES)?>"><button type="submit" name="toggle_publish" value="<?=(int)$p['id']?>" onclick="return confirm('<?=$p['published']?'Убрать панораму из каталога? Существующие iframe останутся доступны.':'Вернуть панораму в каталог?'?>')"><?=$p['published']?'УБРАТЬ С ПУБЛИКАЦИИ':'ОПУБЛИКОВАТЬ'?></button></form>
  <a href="/admin/download-panorama.php?id=<?=(int)$p['id']?>" download title="Скачать исходный файл панорамы">↓ СКАЧАТЬ</a><a href="/admin/panorama.php?id=<?=$p['id']?>">НАСТРОИТЬ</a><a href="/viewer.php?id=<?=$p['id']?>" target="_blank">VIEW</a><a class="danger" href="<?=listEscape(str_replace('#panorama-list','&delete='.(int)$p['id'].'#panorama-list',adminPanoramaListUrl($params)))?>" onclick="return confirm('Удалить?')">×</a>
 </div>
<?php endforeach;?></div>
<?php if($list['pages']>1):?><nav class="pano-pages" aria-label="Страницы списка панорам"><?php if($list['page']>1):?><a href="<?=listEscape(adminPanoramaListUrl($params,['page'=>$list['page']-1]))?>">←</a><?php endif; $visible=array_values(array_unique(array_merge([1,$list['pages']],range(max(1,$list['page']-2),min($list['pages'],$list['page']+2)))));sort($visible);$prev=0;foreach($visible as $n):if($prev&&$n>$prev+1):?><span>…</span><?php endif;?><a <?=$n===$list['page']?'aria-current="page" class="current"':''?> href="<?=listEscape(adminPanoramaListUrl($params,['page'=>$n]))?>"><?=$n?></a><?php $prev=$n;endforeach;if($list['page']<$list['pages']):?><a href="<?=listEscape(adminPanoramaListUrl($params,['page'=>$list['page']+1]))?>">→</a><?php endif;?></nav><?php endif;?></section>
</main>
<script src="/assets/panorama-upload.js?v=<?=filemtime(__DIR__.'/../assets/panorama-upload.js')?>" defer></script>
</body></html>

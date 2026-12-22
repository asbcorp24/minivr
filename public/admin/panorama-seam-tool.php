<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';
authStart(); authRequire(['admin']);
require_once __DIR__.'/../../src/db.php';
require_once __DIR__.'/../../src/panorama-thumbnails.php';

$db=db();
$rows=$db->query("SELECT id,title,image FROM panoramas WHERE projection='360' AND stereo='mono' ORDER BY title COLLATE NOCASE,id")->fetchAll();
$ids=array_map(static fn($r)=>(int)$r['id'],$rows);
$currentId=(int)($_GET['id']??($ids[0]??0));
$index=array_search($currentId,$ids,true);
if($index===false&&$ids){$index=0;$currentId=$ids[0];}
$current=null;
if($currentId){$q=$db->prepare("SELECT id,title,image,projection,stereo FROM panoramas WHERE id=? AND projection='360' AND stereo='mono'");$q->execute([$currentId]);$current=$q->fetch()?:null;}
if(!$current&&$ids){$currentId=$ids[0];$q=$db->prepare("SELECT id,title,image,projection,stereo FROM panoramas WHERE id=?");$q->execute([$currentId]);$current=$q->fetch()?:null;$index=0;}
$prev=$index!==false&&$index>0?$ids[$index-1]:null;
$next=$index!==false&&$index<count($ids)-1?$ids[$index+1]:null;
function seamToolEscape($v):string{return htmlspecialchars((string)$v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
?>
<!doctype html>
<html lang="ru"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<link rel="stylesheet" href="/assets/admin.css">
<title>Проверка шва панорам — MiniVR</title>
<style>
.seam-head{display:flex;align-items:center;justify-content:space-between;gap:16px;flex-wrap:wrap;margin-bottom:18px}
.seam-head h1{margin:4px 0}
.seam-stage{background:#050b11;border:1px solid var(--line);border-radius:12px;overflow:hidden;min-height:420px}
.seam-stage iframe{display:block;width:100%;height:min(68vh,720px);min-height:420px;border:0;background:#050b11}
.seam-empty{padding:50px;text-align:center;color:#9bb2bd}
.seam-toolbar{display:flex;gap:10px;align-items:center;justify-content:space-between;flex-wrap:wrap;margin:14px 0}
.seam-nav,.seam-downloads{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
.seam-toolbar a,.seam-toolbar button{display:inline-flex;align-items:center;justify-content:center;min-height:42px;padding:9px 15px;border-radius:7px;border:1px solid var(--line);background:#102635;color:#e8f8ff;text-decoration:none;font-weight:650;cursor:pointer}
.seam-toolbar a.primary{background:#0b6073;border-color:#2aa8c0}
.seam-toolbar a[aria-disabled=true]{opacity:.35;pointer-events:none}
.seam-count{color:#9bb5c1;font:12px monospace}
.seam-note{color:#94acb8;font-size:13px;line-height:1.55;margin-top:12px}
@media(max-width:700px){.seam-stage iframe{height:58vh;min-height:320px}.seam-toolbar{align-items:stretch}.seam-nav,.seam-downloads{width:100%}.seam-toolbar a{flex:1}}
</style></head><body>
<aside><div class="logo">MINI<span>VR</span></div>
<a href="/admin/">◉ Панорамы</a><a href="/admin/users.php">Пользователи</a><a href="/admin/object360.php">◈ Сфероцилиндрические панорамы</a><a href="/admin/gallery.php">▣ Галерея рисунков</a><a href="/admin/panorama-seam-tool.php" class="active">⌖ Проверка шва</a><a href="/admin/panorama-shares.php">⇧ Совместное редактирование</a><a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/tour-categories.php">▦ Направления экскурсий</a><a href="/admin/education.php">◎ Задания в панорамах</a><a href="/admin/hotspot-import.php">⌖ Привязка точек JSON</a><a href="/admin/embeds.php">⇧ Встраивание</a><a href="/admin/music.php">♫ Музыка</a><a href="/admin/applications.php">↓ Приложения</a><a href="/admin/native-sync.php">⇩ Токены синхронизации</a><a href="/admin/models.php">✦ Нейросети</a><a href="/admin/ai-catalog.php">✦ ИИ-каталогизация</a><a href="/admin/storage.php">▥ Статистика</a><a href="/admin/cleanup.php">♻ Очистка файлов</a><a href="/">↗ Открыть сайт</a><a href="/admin/?logout=1">⏻ Выход</a><a href="/admin/quest-depth-editor.php">◈ Quest — редактор глубины</a></aside>
<main>
<div class="seam-head"><div><small>IMAGE WORKBENCH</small><h1>Проверка и перенос шва</h1><div class="seam-count"><?= $current&&$index!==false?($index+1).' из '.count($ids):'Нет панорам' ?> · 360° Mono</div></div><a class="btn" href="/admin/">← К списку панорам</a></div>
<?php if($current): ?>
<h2><?=seamToolEscape($current['title'])?></h2>
<div class="seam-stage"><iframe src="/viewer.php?id=<?=$currentId?>" title="Просмотр панорамы 360 градусов" allow="fullscreen; gyroscope; accelerometer" allowfullscreen></iframe></div>
<div class="seam-toolbar">
 <div class="seam-nav"><a href="<?=$prev?'/admin/panorama-seam-tool.php?id='.$prev:'#'?>" <?=!$prev?'aria-disabled="true"':''?>>← Предыдущая</a><a href="<?=$next?'/admin/panorama-seam-tool.php?id='.$next:'#'?>" <?=!$next?'aria-disabled="true"':''?>>Следующая →</a></div>
 <div class="seam-downloads"><a class="primary" href="/admin/download-panorama.php?id=<?=$currentId?>">↓ Скачать оригинал</a><a href="/admin/download-seam-centered.php?id=<?=$currentId?>">⇆ Скачать с переносом шва в центр</a></div>
</div>
<p class="seam-note">Второй вариант сдвигает изображение по горизонтали ровно на 50% ширины: исходная граница 0°/360° оказывается в центре кадра, а середина исходного изображения становится новой границей. Исходная панорама в базе и на сервере не изменяется. Для скачивания варианта со сдвигом требуется PHP Imagick.</p>
<?php else: ?><div class="seam-empty">Нет панорам 360° Mono для просмотра.</div><?php endif; ?>
</main></body></html>

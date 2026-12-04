<?php session_start();require_once __DIR__.'/../../src/db.php';require_once __DIR__.'/../../src/panorama-thumbnails.php';if(isset($_GET['logout'])){session_destroy();header('Location:/admin/');exit;}if(!($_SESSION['admin']??false)){if($_SERVER['REQUEST_METHOD']==='POST'&&hash_equals(ADMIN_USER,$_POST['user']??'')&&hash_equals(ADMIN_PASSWORD,$_POST['pass']??'')){$_SESSION['admin']=true;header('Location:/admin/');exit;}?><!doctype html><html><head><meta name="viewport" content="width=device-width"><link rel="stylesheet" href="/assets/admin.css"></head><body class="login"><form method="post"><div class="logo">MINI<span>VR</span> / CONTROL</div><h1>Авторизация</h1><input name="user" placeholder="Логин" required><input name="pass" type="password" placeholder="Пароль" required><button>ВОЙТИ →</button></form></body></html><?php exit;}if(!isset($_SESSION['publish_csrf']))$_SESSION['publish_csrf']=bin2hex(random_bytes(32));
if($_SERVER['REQUEST_METHOD']==='POST'&&isset($_POST['toggle_publish'])){
 if(!hash_equals($_SESSION['publish_csrf'],(string)($_POST['csrf']??''))){http_response_code(403);exit('Неверный защитный токен');}
 $id=(int)$_POST['toggle_publish'];$q=db()->prepare('UPDATE panoramas SET published=CASE WHEN published=1 THEN 0 ELSE 1 END WHERE id=?');$q->execute([$id]);
 header('Location:/admin/');exit;
}
if(isset($_GET['delete'])){$q=db()->prepare("DELETE FROM panoramas WHERE id=?");$q->execute([(int)$_GET['delete']]);header('Location:/admin/');exit;}$panos=db()->query("SELECT * FROM panoramas ORDER BY id DESC")->fetchAll();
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
</head><body>
<aside><div class="logo">MINI<span>VR</span></div>
<a class="active">◉ Панорамы</a><a href="/admin/object360.php">◈ Сфероцилиндрические панорамы</a><a href="/admin/gallery.php">▣ Галерея рисунков</a><a href="/admin/tours.php">◇ Экскурсии</a>
<a href="/admin/hotspot-import.php">⌖ Привязка точек JSON</a>
<a href="/admin/embeds.php">⇧ Встраивание</a><a href="/admin/music.php">♫ Музыка</a><a href="/admin/applications.php">↓ Приложения</a><a href="/admin/models.php">✦ Нейросети</a>
<a href="/admin/storage.php">▥ Статистика</a><a href="/admin/cleanup.php">♻ Очистка файлов</a><a href="/">↗ Открыть сайт</a><a href="?logout=1">⏻ Выход</a>
</aside><main>
<header><div><small>CONTENT SYSTEM</small><h1>Панорамы</h1></div><a class="btn" href="/admin/panorama.php">＋ ЗАГРУЗИТЬ</a></header>
<div class="stats"><div><b><?=count($panos)?></b><span>ПАНОРАМ</span></div><div><b><?=count(array_filter($panos,fn($p)=>$p['published']))?></b><span>ОПУБЛИКОВАНО</span></div></div>
<?php require __DIR__.'/../../src/admin-panorama-bulk-panel.php'; ?>
<div class="table"><?php foreach($panos as $p): ?>
 <div class="row">
  <a class="mini" href="/admin/download-panorama.php?id=<?=(int)$p['id']?>" download title="Скачать оригинальное изображение панорамы" aria-label="Скачать панораму: <?=htmlspecialchars($p['title'],ENT_QUOTES)?>" style="display:block;background-image:url('<?=htmlspecialchars(panoramaThumbnailUrl($p['image'],'thumb'),ENT_QUOTES)?>')"></a>
  <div class="grow"><b><?=htmlspecialchars($p['title'])?></b><small>/<?=htmlspecialchars($p['slug'])?></small><small title="Разрешение и размер оригинальной фотографии" style="display:block;margin-top:5px;color:#9fc2ce"><?=htmlspecialchars(panoramaAdminImageInfo((string)$p['image']))?></small></div>
  <span class="status"><?=$p['published']?'ONLINE':'СКРЫТА'?></span>
  <form method="post" style="display:inline"><input type="hidden" name="csrf" value="<?=htmlspecialchars($_SESSION['publish_csrf'],ENT_QUOTES)?>"><button type="submit" name="toggle_publish" value="<?=(int)$p['id']?>" onclick="return confirm('<?=$p['published']?'Убрать панораму из каталога? Существующие iframe останутся доступны.':'Вернуть панораму в каталог?'?>')"><?=$p['published']?'УБРАТЬ С ПУБЛИКАЦИИ':'ОПУБЛИКОВАТЬ'?></button></form>
  <a href="/admin/download-panorama.php?id=<?=(int)$p['id']?>" download title="Скачать исходный файл панорамы">↓ СКАЧАТЬ</a><a href="/admin/panorama.php?id=<?=$p['id']?>">НАСТРОИТЬ</a><a href="/viewer.php?id=<?=$p['id']?>" target="_blank">VIEW</a><a class="danger" href="?delete=<?=$p['id']?>" onclick="return confirm('Удалить?')">×</a>
 </div>
<?php endforeach;?></div>
</main>
<script src="/assets/panorama-upload.js?v=<?=filemtime(__DIR__.'/../assets/panorama-upload.js')?>" defer></script>
</body></html>

<?php
require_once __DIR__.'/../src/auth.php';
$account=authCurrent();header('Cache-Control: private, no-store');session_write_close();
require_once __DIR__.'/../src/panorama-thumbnails.php';
require_once __DIR__.'/../src/home-gallery.php';
require_once __DIR__.'/../src/tour-categories.php';
$db=db();tourCategoryEnsureSchema($db);
$tourBlocks=tourCategoryHomeBlocks($db,4);
$toursGallery=homeGalleryPage($db,'tours',$_GET['tours_page']??1);
$materialsGallery=homeGalleryPage($db,'materials',$_GET['materials_page']??1);

// The same server-rendered cards serve full navigation and no-reload pagination.
$fragment=(string)($_GET['gallery_fragment']??'');
if(in_array($fragment,['tours','materials'],true)){
    header('Content-Type: text/html; charset=utf-8');
    header('Cache-Control: private, no-store');
    $galleryType=$fragment;
    $gallery=$galleryType==='tours'?$toursGallery:$materialsGallery;
    require __DIR__.'/../src/home-gallery-view.php';
    exit;
}

if(!dbIsMysql($db))$db->exec("CREATE TABLE IF NOT EXISTS music_tracks (id INTEGER PRIMARY KEY AUTOINCREMENT,title TEXT NOT NULL,artist TEXT NOT NULL DEFAULT '',file_path TEXT NOT NULL,sort_order INTEGER NOT NULL DEFAULT 0,is_active INTEGER NOT NULL DEFAULT 1,created_at TEXT DEFAULT CURRENT_TIMESTAMP)");
$tracks=$db->query("SELECT title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id")->fetchAll();
?>
<!doctype html>
<html lang="ru"><head>
<link rel="manifest" href="/manifest.webmanifest"><link rel="icon" type="image/svg+xml" href="/assets/icons/icon.svg">
<meta name="apple-mobile-web-app-capable" content="yes"><meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="theme-color" content="#03070d">
<title>MiniVR — immersive gallery</title>
<link rel="stylesheet" href="/assets/app.css?v=<?=filemtime(__DIR__.'/assets/app.css')?>">
<style>
.tour-direction-list{display:grid;gap:24px}.tour-direction{padding:20px;border:1px solid #244657;border-radius:22px;background:linear-gradient(145deg,#0b1b29eF,#06111ceF);box-shadow:0 18px 48px #0005}.tour-direction-head{display:grid;grid-template-columns:minmax(180px,32%) 1fr;gap:22px;align-items:stretch;margin-bottom:18px}.tour-direction-cover{min-height:180px;border-radius:14px;background:#102b3a center/cover no-repeat;position:relative;overflow:hidden}.tour-direction-cover:after{content:"";position:absolute;inset:35% 0 0;background:linear-gradient(transparent,#020b13c9)}.tour-direction-cover span{position:absolute;z-index:1;left:14px;bottom:12px;color:#fff;font-size:11px;letter-spacing:.12em}.tour-direction-info{display:flex;flex-direction:column;align-items:flex-start;justify-content:center}.tour-direction-info>small{color:#58c9e6;letter-spacing:.15em;font-size:10px}.tour-direction-info h3{font-size:clamp(24px,3vw,36px);margin:8px 0}.tour-direction-info h3 a{color:inherit;text-decoration:none}.tour-direction-info p{color:#9eb4c1;margin:0 0 14px}.tour-direction-all,.tour-direction-more{color:#59d4f2;text-decoration:none;font-size:12px;letter-spacing:.08em}.tour-direction-tours{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:14px}.tour-direction-tours .tour-card{min-width:0;grid-template-columns:1fr;min-height:290px}.tour-direction-tours .tour-image{min-height:145px}.tour-direction-tours .tour-meta{padding:16px}.tour-direction-tours .tour-meta h3{font-size:19px}.tour-direction-more{display:inline-flex;margin-top:18px;padding-top:14px;border-top:1px solid #244657;width:100%}.tour-category-hero{display:grid;grid-template-columns:minmax(220px,42%) 1fr;gap:28px;align-items:center;margin:36px 0}.tour-category-image{min-height:320px;border-radius:20px;background:#102b3a center/cover no-repeat}.tour-category-copy h1{font-size:clamp(34px,5vw,58px);margin:10px 0}.tour-category-copy p{color:#a9bdc8;line-height:1.65}@media(max-width:680px){.tour-direction{padding:12px}.tour-direction-head,.tour-category-hero{grid-template-columns:1fr}.tour-direction-cover{min-height:150px}.tour-category-image{min-height:190px}}
.music-player{position:fixed;z-index:1000;right:18px;bottom:18px;display:flex;align-items:center;gap:10px;max-width:calc(100vw - 36px);padding:12px 16px;border:1px solid #36738d;border-radius:18px;background:#071824ee;color:#fff;box-shadow:0 12px 36px #0009;backdrop-filter:blur(14px)}
.music-player button{background:#153849;color:#fff;border:1px solid #43849d;border-radius:50%;width:38px;height:38px;cursor:pointer}
.music-player .music-toggle{background:#00a9ce;color:#00141d}
.music-meta{display:flex;flex-direction:column;min-width:110px;max-width:220px;overflow:hidden}
.music-title,.music-artist{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.music-artist{color:#9fc2ce}
@media(max-width:600px){.music-player{right:8px;bottom:8px;padding:8px;gap:5px}.music-player button{width:34px;height:34px}.music-meta{max-width:110px}}
</style>
</head><body>
<canvas id="space"></canvas>
<header><a class="brand" href="/">MINI<span>VR</span></a><nav id="main-nav"><a href="#tours">ЭКСКУРСИИ</a><a href="#panoramas">VR-МАТЕРИАЛЫ</a><a href="/applications.php">ПРИЛОЖЕНИЯ</a><a href="/admin/panorama-seam-tool.php">ПРОВЕРКА ШВА</a><a href="<?=$account?'/account.php':'/login.php'?>"><?=$account?'ЛИЧНЫЙ КАБИНЕТ':'ВОЙТИ'?></a><?php if(!$account):?><a href="/register.php">РЕГИСТРАЦИЯ</a><?php endif;?></nav><button class="nav-toggle" id="nav-toggle" aria-label="Меню">☰</button><div class="device-badge" id="device-badge">WEB VIEW</div></header>
<main><section class="hero"><div class="hero-copy"><div class="eyebrow">IMMERSIVE DIGITAL SPACE / WEBXR</div><h1>Окажитесь<br><em>внутри истории.</em></h1><p>Виртуальные пространства, стереофотографии и панорамы 180°/360°. Откройте на экране, вставьте телефон в Cardboard или войдите через VR-гарнитуру.</p><div class="hero-actions"><a class="primary" href="#tours">ВЫБРАТЬ ЭКСКУРСИЮ →</a><a class="ghost" href="#panoramas">СМОТРЕТЬ МАТЕРИАЛЫ</a><a class="ghost" href="/applications.php">↓ СКАЧАТЬ ПРИЛОЖЕНИЕ</a></div></div><div class="orb"><div><b>360°</b><span>LOOK AROUND</span></div></div></section>
<section id="tours" class="journeys">
 <div class="section-title"><small>01 / JOURNEYS</small><h2>Направления и экскурсии</h2><p>Выберите тематическое направление — внутри собраны все соответствующие виртуальные экскурсии.</p></div>
 <?php require __DIR__.'/../src/home-tour-categories-view.php';?>
</section>
<section id="panoramas" data-gallery="materials" data-gallery-page="<?=$materialsGallery['page']?>">
 <div class="section-title"><small>02 / EXPLORE</small><h2>VR-материалы</h2><p>Отдельные панорамы и стереоизображения.</p></div>
 <?php $galleryType='materials';$gallery=$materialsGallery;require __DIR__.'/../src/home-gallery-view.php';?>
 <p class="gallery-status" data-gallery-status role="status" aria-live="polite" hidden></p>
</section></main><footer><span>MINIVR / IMMERSIVE PLATFORM</span><span>DESKTOP · MOBILE · CARDBOARD · WEBXR</span><a href="/admin/">ADMIN</a></footer><script type="module" src="/assets/home.js"></script><script src="/assets/home-galleries.js?v=<?=filemtime(__DIR__.'/assets/home-galleries.js')?>" defer></script><script src="/assets/pwa.js" defer></script><?php require __DIR__.'/assets/music-player.php'; ?></body></html>

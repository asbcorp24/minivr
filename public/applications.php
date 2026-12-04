<?php
declare(strict_types=1);
require_once __DIR__.'/../src/app-downloads.php';
$rows=appDownloads(db());
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Приложения MiniVR — Android и Meta Quest</title><link rel="icon" type="image/svg+xml" href="/assets/icons/icon.svg"><link rel="stylesheet" href="/assets/app.css"></head><body>
<header><a class="brand" href="/">MINI<span>VR</span></a><a class="ghost" href="/">← НА ГЛАВНУЮ</a></header>
<main><section style="max-width:1200px;margin:auto"><div class="section-title"><small>NATIVE APPLICATIONS / MINIVR</small><h2>Приложения</h2><p>Скачайте MiniVR для своего устройства.</p></div>
<div class="grid" style="grid-template-columns:repeat(auto-fit,minmax(min(100%,300px),1fr))">
<?php foreach(appPlatforms() as $platform=>$label):$row=$rows[$platform]??null;$available=appFile($row)!==null;?>
<article style="border:1px solid var(--line);background:var(--panel);padding:30px;display:flex;flex-direction:column;gap:16px;align-items:flex-start">
<div class="eyebrow"><?=$platform==='android'?'ANDROID / MOBILE':'OPENXR / VR HEADSET'?></div>
<h3 style="font-size:26px;margin:0"><?=appEscape($label)?></h3>
<p style="color:var(--muted);line-height:1.6;margin:0"><?=$platform==='android'?'Нативный просмотр панорам и виртуальных экскурсий на смартфонах и планшетах Android.':'Иммерсивное приложение для гарнитуры Meta Quest 3 с нативным OpenXR.'?></p>
<?php if($available):?><div>Версия: <?=appEscape($row['version']?:'не указана')?> · <?=appSize((int)$row['bytes'])?></div><small style="color:var(--muted)">Обновлено: <?=appEscape($row['updated_at'])?> UTC</small>
<?php if($row['notes']!==''):?><p style="white-space:pre-wrap;overflow-wrap:anywhere;margin:0"><?=appEscape($row['notes'])?></p><?php endif;?>
<a class="primary" style="margin-top:auto" href="/download-app.php?platform=<?=appEscape($platform)?>" download>↓ СКАЧАТЬ APK</a>
<?php else:?><p style="color:var(--muted);margin-top:auto">Приложение пока не опубликовано.</p><?php endif;?>
</article><?php endforeach;?>
</div><div style="margin-top:30px;color:var(--muted);line-height:1.7"><h3 style="color:var(--text)">Установка</h3><p>Android: откройте скачанный APK и разрешите установку из выбранного источника, если система попросит.</p><p>Meta Quest: включите режим разработчика и установите APK через SideQuest или ADB с компьютера.</p></div></section></main>
<footer><span>MINIVR / IMMERSIVE PLATFORM</span><a href="/">НА ГЛАВНУЮ</a></footer></body></html>

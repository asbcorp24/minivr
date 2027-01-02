<?php
// Shared navigation for authenticated administrative HTML pages.
$adminMenuPage=basename((string)($_SERVER['SCRIPT_NAME']??'index.php'));
$adminMenuAliases=['panorama.php'=>'index.php','hotspots.php'=>'tours.php'];
$adminMenuActive=$adminMenuAliases[$adminMenuPage]??$adminMenuPage;
$adminMenuGroups=[
 'Материалы'=>[
 ['index.php','Панорамы','◉'],['unassigned-panoramas.php','Непривязанные панорамы','▧'],['gallery.php','Галерея рисунков','▣'],['object360.php','Сфероцилиндрические панорамы','◈'],['music.php','Музыка','♫']],
 'Экскурсии и обучение'=>[
 ['tours.php','Экскурсии','◇'],['tour-categories.php','Направления экскурсий','▦'],['education.php','Учебные задания','◎']],
 'Инструменты'=>[
 ['panorama-seam-tool.php','Проверка шва','⌖'],['hotspot-import.php','Импорт точек JSON','⌖'],['quest-depth-editor.php','Quest — редактор глубины','◈'],['panorama-shares.php','Совместное редактирование','⇧'],['embeds.php','Встраивание','↗']],
 'Искусственный интеллект'=>[
 ['ai-catalog.php','ИИ-каталогизация','✦'],['models.php','Настройки нейросетей','⚙']],
 'Управление системой'=>[
 ['users.php','Пользователи','♙'],['applications.php','Приложения','↓'],['native-sync.php','Токены синхронизации','⇩'],['storage.php','Статистика хранилища','▥'],['cleanup.php','Очистка файлов','♻']]
];
?>
<style>
/* Kept with the shared markup so stale admin.css cannot break navigation. */
body:has(>aside.admin-sidebar){display:grid!important;grid-template-columns:230px minmax(0,1fr)!important;align-items:start}
body:has(>aside.admin-sidebar)>main{min-width:0;width:100%;box-sizing:border-box}
body>aside.admin-sidebar{box-sizing:border-box;position:sticky!important;top:0;height:100vh;height:100dvh;overflow:auto!important;display:flex!important;flex-direction:column!important;gap:8px!important;padding:12px 10px!important;background:#08111a;border-right:1px solid #163344;scrollbar-width:thin}
.admin-sidebar .admin-sidebar-brand{display:flex!important;align-items:center;justify-content:space-between;padding:0 6px}
.admin-sidebar .logo{display:block!important;margin:0!important;padding:8px 2px!important;font:800 17px/1.2 system-ui!important;letter-spacing:.15em;color:#eaffff}
.admin-sidebar .admin-mobile-nav{display:none!important}
.admin-sidebar nav.admin-menu{display:flex!important;flex-direction:column!important;gap:10px!important;width:100%;min-width:0}
.admin-sidebar section.admin-menu-group{display:flex!important;flex-direction:column!important;gap:1px!important;margin:0!important;padding:0!important;min-width:0}
.admin-sidebar section.admin-menu-group>h2{display:block!important;font:600 10px/1.3 system-ui!important;letter-spacing:.05em;text-transform:uppercase;color:#829ba8;margin:0 0 3px!important;padding:0 8px!important;overflow-wrap:normal}
.admin-sidebar section.admin-menu-group>a,.admin-sidebar .admin-menu-logout button{box-sizing:border-box;display:flex!important;align-items:center;gap:8px!important;width:100%!important;min-width:0;min-height:30px!important;margin:0!important;padding:6px 8px!important;border:0;border-radius:5px;text-decoration:none;font:400 12px/1.35 system-ui!important;letter-spacing:0!important;white-space:normal!important;overflow-wrap:normal!important;text-align:left;color:#b7c9d3;background:transparent}
.admin-sidebar .admin-menu-icon{display:inline-flex!important;align-items:center;justify-content:center;flex:0 0 16px!important;width:16px!important;font:14px/1 system-ui!important;color:#83a0af}
.admin-sidebar section.admin-menu-group>a>span:last-child{min-width:0;overflow-wrap:anywhere}
.admin-sidebar section.admin-menu-group>a.active{background:#163b49!important;color:#f0fcff!important;box-shadow:inset 3px 0 #50d8ed}
.admin-sidebar section.admin-menu-group>a:hover,.admin-sidebar .admin-menu-logout button:hover{background:#102633!important;color:#fff!important}
.admin-sidebar .admin-menu-logout{margin:0!important;padding:0!important;display:block!important}
.admin-sidebar section.admin-menu-footer{border-top:1px solid #163344;padding-top:8px!important}
@media(max-width:720px){body:has(>aside.admin-sidebar){display:block!important}body>aside.admin-sidebar{position:relative!important;height:auto!important;border-right:0;border-bottom:1px solid #163344;overflow:visible!important}.admin-sidebar .admin-mobile-nav{display:block!important}.admin-sidebar summary{cursor:pointer;padding:7px 12px;font:13px system-ui;color:#bce9f3;border:1px solid #315363;border-radius:6px;list-style:none}.admin-sidebar summary::after{content:' ▾'}.admin-sidebar nav.admin-menu{display:none!important}.admin-sidebar:has(.admin-mobile-nav[open]) nav.admin-menu{display:grid!important;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));max-height:65vh;overflow:auto}}
</style>
<aside class="admin-sidebar" aria-label="Меню администрирования">
 <div class="admin-sidebar-brand"><a class="logo" href="/admin/">MINI<span>VR</span></a><details class="admin-mobile-nav"><summary>Меню</summary></details></div>
 <nav class="admin-menu" aria-label="Разделы админки">
 <?php foreach($adminMenuGroups as $adminMenuLabel=>$adminMenuItems):?>
 <section class="admin-menu-group"><h2><?=htmlspecialchars($adminMenuLabel,ENT_QUOTES,'UTF-8')?></h2>
 <?php foreach($adminMenuItems as [$adminMenuFile,$adminMenuTitle,$adminMenuIcon]):$adminMenuCurrent=$adminMenuFile===$adminMenuActive;?>
 <a href="/admin/<?=$adminMenuFile==='index.php'?'':$adminMenuFile?>" <?=$adminMenuCurrent?'class="active" aria-current="page"':''?>><span class="admin-menu-icon" aria-hidden="true"><?=$adminMenuIcon?></span><span><?=htmlspecialchars($adminMenuTitle,ENT_QUOTES,'UTF-8')?></span></a>
 <?php endforeach;?></section><?php endforeach;?>
 <section class="admin-menu-group admin-menu-footer"><h2>Аккаунт</h2><a href="/"><span class="admin-menu-icon" aria-hidden="true">↗</span>Открыть сайт</a><a href="/account.php"><span class="admin-menu-icon" aria-hidden="true">♙</span>Личный кабинет</a><?php if(session_status()===PHP_SESSION_ACTIVE||!empty($_SESSION['auth_csrf'])):?><form method="post" action="/account.php" class="admin-menu-logout"><input type="hidden" name="csrf" value="<?=htmlspecialchars($_SESSION['auth_csrf']??authCsrf(),ENT_QUOTES,'UTF-8')?>"><button type="submit"><span class="admin-menu-icon" aria-hidden="true">⏻</span>Выход</button></form><?php else:?><a href="/account.php">⏻ Выход из аккаунта</a><?php endif;?></section>
 </nav>
</aside>

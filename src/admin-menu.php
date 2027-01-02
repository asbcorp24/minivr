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

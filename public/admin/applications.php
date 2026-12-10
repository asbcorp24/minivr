<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();
require_once __DIR__.'/../../src/app-downloads.php';
if (empty($_SESSION['admin'])) { header('Location: /admin/'); exit; }
$db=db(); $rows=appDownloads($db); $platforms=appPlatforms();
$token=$_SESSION['applications_csrf']??=bin2hex(random_bytes(32));
$error='';
if ($_SERVER['REQUEST_METHOD']==='POST') {
    if (empty($_POST) && empty($_FILES)) $error='Файл превышает допустимый размер POST на сервере.';
    else {
        if (!hash_equals($token,(string)($_POST['csrf']??''))) { http_response_code(403); exit('Неверный защитный токен'); }
        $platform=(string)($_POST['platform']??'');
        if (!isset($platforms[$platform])) { http_response_code(400); exit('Неизвестная платформа'); }
        $newPath=null;
        try {
            $old=appFile($rows[$platform]??null);
            if (($_POST['action']??'')==='delete') {
                $db->prepare('DELETE FROM app_downloads WHERE platform=?')->execute([$platform]);
                if ($old) @unlink($old);
            } else {
                $version=trim((string)($_POST['version']??''));
                $notes=trim((string)($_POST['notes']??''));
                if (strlen($version)>100 || strlen($notes)>8000) throw new RuntimeException('Слишком длинная версия или описание.');
                $file=$_FILES['apk']??[];
                if (($file['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_NO_FILE) {
                    appValidateApk($file);
                    if($platform==='android-tv'&&dbIsMysql($db))dbMysqlAllowAndroidTv($db);
                    $dir=appDownloadDir();
                    if (!is_dir($dir)&&!mkdir($dir,0770,true)&&!is_dir($dir)) throw new RuntimeException('Не удалось создать каталог APK.');
                    $name=bin2hex(random_bytes(16)).'.apk';
                    $newPath=$dir.'/'.$name;
                    if (!move_uploaded_file($file['tmp_name'],$newPath)) throw new RuntimeException('Не удалось сохранить APK.');
                    // Compatible with SQLite versions before 3.24 (no UPSERT syntax).
                    $db->beginTransaction();
                    try {
                        $db->prepare('INSERT OR IGNORE INTO app_downloads(platform,filename,version,notes,bytes) VALUES(?,?,?,?,?)')
                            ->execute([$platform,$name,$version,$notes,filesize($newPath)]);
                        $db->prepare('UPDATE app_downloads SET filename=?,version=?,notes=?,bytes=?,updated_at=CURRENT_TIMESTAMP WHERE platform=?')
                            ->execute([$name,$version,$notes,filesize($newPath),$platform]);
                        $db->commit();
                    } catch (Throwable $dbError) {
                        if ($db->inTransaction()) $db->rollBack();
                        throw $dbError;
                    }
                    $newPath=null;
                    if ($old) @unlink($old);
                } else {
                    if (!$old) throw new RuntimeException('Выберите APK для загрузки.');
                    $db->prepare('UPDATE app_downloads SET version=?,notes=? WHERE platform=?')->execute([$version,$notes,$platform]);
                }
            }
            header('Location: /admin/applications.php?saved=1'); exit;
        } catch (Throwable $e) {
            if ($newPath&&is_file($newPath)) @unlink($newPath);
            $error=$e instanceof RuntimeException?$e->getMessage():'Не удалось сохранить приложение.';
            error_log('MiniVR applications: '.$e->getMessage());
        }
    }
}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Приложения — MiniVR Control</title><link rel="stylesheet" href="/assets/admin.css"></head><body>
<aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">◉ Панорамы</a><a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/music.php">♫ Музыка</a><a class="active" href="/admin/applications.php">↓ Приложения</a><a href="/applications.php">↗ Страница скачивания</a><a href="/admin/?logout=1">⏻ Выход</a></aside>
<main><header><div><small>APPLICATION DISTRIBUTION</small><h1>Приложения</h1></div><a class="btn" href="/applications.php">ОТКРЫТЬ СТРАНИЦУ</a></header>
<?php if($error):?><p class="error"><?=appEscape($error)?></p><?php elseif(isset($_GET['saved'])):?><p class="status" role="status">Изменения сохранены.</p><?php endif;?>
<p class="hint">Загрузите APK отдельно для каждой платформы. Новый файл заменяет старый, ссылка скачивания остаётся прежней. Ограничения PHP: upload_max_filesize <?=appEscape(ini_get('upload_max_filesize'))?>, post_max_size <?=appEscape(ini_get('post_max_size'))?>.</p>
<div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,340px),1fr));gap:20px">
<?php foreach($platforms as $platform=>$label): $row=$rows[$platform]??null; $available=appFile($row)!==null; ?>
<div class="editor" style="max-width:none;gap:14px;padding:22px;align-content:start">
<h2 style="margin:0"><?=appEscape($label)?></h2>
<p class="hint" style="margin:0"><?=$available?'Опубликовано · '.appSize((int)$row['bytes']).' · '.appEscape($row['updated_at']).' UTC':'APK ещё не загружен'?></p>
<form method="post" enctype="multipart/form-data" style="display:grid;gap:12px">
<input type="hidden" name="csrf" value="<?=appEscape($token)?>"><input type="hidden" name="platform" value="<?=appEscape($platform)?>"><input type="hidden" name="action" value="save">
<label>Версия (необязательно)<input name="version" maxlength="50" placeholder="Например, 1.0.1" value="<?=appEscape($row['version']??'')?>"></label>
<label>Что нового<textarea name="notes" maxlength="2000" rows="3"><?=appEscape($row['notes']??'')?></textarea></label>
<label>Файл APK (до 250 МБ)<input type="file" name="apk" accept=".apk,application/vnd.android.package-archive" <?=$available?'':'required'?>></label>
<button type="submit"><?=$available?'СОХРАНИТЬ / ЗАМЕНИТЬ APK':'ЗАГРУЗИТЬ И ОПУБЛИКОВАТЬ'?></button>
</form>
<?php if($available):?><a class="btn" href="/download-app.php?platform=<?=appEscape($platform)?>">↓ СКАЧАТЬ ТЕКУЩИЙ APK</a>
<form method="post" onsubmit="return confirm('Удалить опубликованный APK?')"><input type="hidden" name="csrf" value="<?=appEscape($token)?>"><input type="hidden" name="platform" value="<?=appEscape($platform)?>"><button name="action" value="delete" type="submit">УДАЛИТЬ APK</button></form><?php endif;?>
</div><?php endforeach;?>
</div></main></body></html>

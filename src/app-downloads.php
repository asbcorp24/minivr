<?php
declare(strict_types=1);
require_once __DIR__.'/db.php';

function appPlatforms(): array {
    return ['android'=>'Android — телефон и планшет', 'quest'=>'Meta Quest / Oculus'];
}
function appDownloadDir(): string { return dirname(DB_PATH).'/applications'; }
function appDownloads(PDO $db): array {
    if(!dbIsMysql($db))$db->exec("CREATE TABLE IF NOT EXISTS app_downloads (
        platform TEXT PRIMARY KEY CHECK(platform IN ('android','quest')),
        filename TEXT NOT NULL, version TEXT NOT NULL DEFAULT '',
        notes TEXT NOT NULL DEFAULT '', bytes INTEGER NOT NULL,
        updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
    )");
    $rows=[];
    foreach($db->query('SELECT * FROM app_downloads')->fetchAll() as $row) $rows[$row['platform']]=$row;
    return $rows;
}
function appFile(?array $row): ?string {
    if (!$row || !preg_match('/^[a-f0-9]{32}\\.apk$/D',(string)$row['filename'])) return null;
    $path=appDownloadDir().'/'.$row['filename'];
    return is_file($path)&&!is_link($path)?$path:null;
}
function appEscape($value): string { return htmlspecialchars((string)$value,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8'); }
function appSize(int $bytes): string { return number_format($bytes/1048576,2,',',' ').' МБ'; }
function appValidateApk(array $file): void {
    if (($file['error']??UPLOAD_ERR_NO_FILE)!==UPLOAD_ERR_OK) throw new RuntimeException('Ошибка загрузки APK. Проверьте ограничения upload_max_filesize и post_max_size.');
    if (!is_uploaded_file($file['tmp_name']) || strtolower(pathinfo($file['name'],PATHINFO_EXTENSION))!=='apk' || $file['size']<=0 || $file['size']>250*1024*1024)
        throw new RuntimeException('Выберите APK размером до 250 МБ.');
    if (!class_exists('ZipArchive')) throw new RuntimeException('Для проверки APK требуется расширение PHP zip.');
    $zip=new ZipArchive();
    if ($zip->open($file['tmp_name'],ZipArchive::RDONLY)!==true) throw new RuntimeException('Файл не является корректным APK-архивом.');
    try { if ($zip->locateName('AndroidManifest.xml')===false) throw new RuntimeException('В APK отсутствует AndroidManifest.xml. Распакуйте ZIP из GitHub Actions и выберите app-debug.apk.'); }
    finally { $zip->close(); }
}

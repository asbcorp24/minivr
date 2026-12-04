<?php
declare(strict_types=1);
require_once __DIR__.'/../src/app-downloads.php';
$platform=(string)($_GET['platform']??'');
if (!isset(appPlatforms()[$platform])) { http_response_code(404); exit('Приложение не найдено'); }
$row=appDownloads(db())[$platform]??null;
$path=appFile($row);
if (!$path || !($stream=@fopen($path,'rb'))) { http_response_code(404); exit('APK не опубликован'); }
$stat=fstat($stream);
header('Content-Type: application/vnd.android.package-archive');
header('Content-Disposition: attachment; filename="MiniVR-'.$platform.'.apk"');
header('X-Content-Type-Options: nosniff');
header('Cache-Control: no-store');
if ($stat!==false) header('Content-Length: '.$stat['size']);
if ($_SERVER['REQUEST_METHOD']!=='HEAD') fpassthru($stream);
fclose($stream);

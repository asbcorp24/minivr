<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';
authStart();authRequire(['admin']);
require_once __DIR__.'/../../src/native-sync-tokens.php';
header('Cache-Control: private, no-store, max-age=0');
header('Referrer-Policy: no-referrer');
header('X-Content-Type-Options: nosniff');
if(empty($_SESSION['native_sync_csrf']))$_SESSION['native_sync_csrf']=bin2hex(random_bytes(32));
$csrf=$_SESSION['native_sync_csrf'];$token='';$error='';$message='';
if($_SERVER['REQUEST_METHOD']==='POST'){
 if(!is_string($_POST['csrf']??null)||!hash_equals($csrf,$_POST['csrf'])){http_response_code(403);exit('Неверный защитный токен');}
 try{
  $action=$_POST['action']??'';
  if($action==='create'){
   $token=nativeSyncCreate((string)($_POST['label']??''),(int)($_POST['days']??30));
  }elseif($action==='revoke'){
   nativeSyncRevoke((string)($_POST['id']??''));$message='Токен отозван.';
  }elseif($action==='revoke_legacy'){
   $file=nativeSyncLegacyFile();
   if(is_file($file)&&!unlink($file))throw new RuntimeException('Cannot remove legacy token');
   $message='Старый токен отключён.';
  }else throw new InvalidArgumentException('Неизвестная команда.');
 }catch(InvalidArgumentException $e){$error=$e->getMessage();}
 catch(Throwable $e){error_log('MiniVR token administration: '.$e->getMessage());$error='Не удалось сохранить изменения. Проверьте права PHP на каталог data.';}
}
try{$rows=array_reverse(nativeSyncRead());}catch(Throwable $e){$rows=[];$error='Хранилище токенов недоступно.';}
function h($s):string{return htmlspecialchars((string)$s,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><link rel="stylesheet" href="/assets/admin.css"><title>Токены синхронизации — MiniVR</title><style>
.sync-panel{max-width:1100px}.sync-form{display:flex;flex-wrap:wrap;align-items:end;gap:12px}.sync-form label{display:grid;gap:6px;flex:1;min-width:180px}.sync-table{width:100%;border-collapse:collapse}.sync-table td,.sync-table th{text-align:left;padding:12px;border-bottom:1px solid var(--line)}.sync-secret{width:100%;font-family:monospace;margin:10px 0}.sync-scroll{overflow-x:auto}.sync-note{color:#9bb5c4}.sync-ok{color:#77dfb2}.sync-bad{color:#ffb6a0}
</style></head><body><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">◉ Панорамы</a><a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/users.php">Пользователи</a><a class="active" href="/admin/native-sync.php">⇩ Токены синхронизации</a><a href="/">↗ Открыть сайт</a></aside><main class="sync-panel"><header><div><small>LOCAL SERVER</small><h1>Токены синхронизации</h1></div></header>
<p class="sync-note">Доступ к базе данных и медиаматериалам для загрузчиков Windows и Linux. Выдавайте отдельный токен каждому компьютеру. Не передавайте его посторонним.</p>
<?php if($error):?><p class="sync-bad"><?=h($error)?></p><?php endif;?>
<?php if($message):?><p class="sync-ok"><?=h($message)?></p><?php endif;?>
<section><h2>Создать токен</h2><form method="post" class="sync-form" autocomplete="off"><input type="hidden" name="csrf" value="<?=h($csrf)?>"><input type="hidden" name="action" value="create"><label>Название устройства<input name="label" maxlength="100" placeholder="Radxa ZERO 3E" required></label><label>Срок действия<select name="days"><option value="7">7 дней</option><option value="30" selected>30 дней</option><option value="90">90 дней</option><option value="365">365 дней</option><option value="0">Без ограничения</option></select></label><button type="submit">СГЕНЕРИРОВАТЬ</button></form>
<?php if($token!==''):?><div><p class="sync-ok">Токен создан. Скопируйте сейчас: повторно он не отображается.</p><input class="sync-secret" id="new-token" readonly value="<?=h($token)?>" autocomplete="off"><button type="button" id="copy-token">Копировать токен</button><span id="copy-status" role="status"></span></div><?php endif;?></section>
<section><h2>Выданные токены</h2><div class="sync-scroll"><table class="sync-table"><thead><tr><th>Устройство</th><th>Создан</th><th>Действует до</th><th>Статус</th><th></th></tr></thead><tbody>
<?php foreach($rows as $row):$active=empty($row['revoked'])&&(!$row['expires']||$row['expires']>time());?><tr><td><?=h($row['label'])?></td><td><?=h(date('d.m.Y H:i',$row['created']))?></td><td><?=$row['expires']?h(date('d.m.Y H:i',$row['expires'])):'Бессрочно'?></td><td class="<?=$active?'sync-ok':'sync-bad'?>"><?=$active?'Активен':(!empty($row['revoked'])?'Отозван':'Истёк')?></td><td><?php if($active):?><form method="post"><input type="hidden" name="csrf" value="<?=h($csrf)?>"><input type="hidden" name="action" value="revoke"><input type="hidden" name="id" value="<?=h($row['id'])?>"><button type="submit" onclick="return confirm('Отозвать токен?')">Отозвать</button></form><?php endif;?></td></tr><?php endforeach;?>
<?php if(!$rows):?><tr><td colspan="5">Токены ещё не созданы.</td></tr><?php endif;?></tbody></table></div>
<?php if(is_file(nativeSyncLegacyFile())):?><p>Старый токен, созданный через SSH, всё ещё разрешён.</p><form method="post"><input type="hidden" name="csrf" value="<?=h($csrf)?>"><input type="hidden" name="action" value="revoke_legacy"><button onclick="return confirm('Отключить старый токен?')">Отключить старый токен</button></form><?php endif;?></section>
<section><h2>Подключение загрузчика</h2><p>Windows: запустите sync_windows.bat и вставьте токен.</p><p>Linux: <code>sudo minivr-sync --setup</code>, затем <code>sudo minivr-sync</code>.</p><p class="sync-note">После отзыва новые запросы с этим токеном будут отклонены. Уже начатая передача может завершиться.</p></section>
</main><script>const b=document.getElementById('copy-token');if(b)b.onclick=async()=>{const i=document.getElementById('new-token'),s=document.getElementById('copy-status');i.select();try{await navigator.clipboard.writeText(i.value);s.textContent=' Скопировано';}catch(e){s.textContent=' Нажмите Ctrl+C';}};</script></body></html>

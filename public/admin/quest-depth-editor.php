<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();require_once __DIR__.'/../../src/quest-depth-versions.php';
if(!($_SESSION['admin']??false)){http_response_code(403);exit('Доступ запрещён');}
if(empty($_SESSION['quest_depth_csrf']))$_SESSION['quest_depth_csrf']=bin2hex(random_bytes(32));
$csrf=$_SESSION['quest_depth_csrf'];$db=db();questDepthSchema($db);$msg='';
function h(string $s):string{return htmlspecialchars($s,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
if($_SERVER['REQUEST_METHOD']==='POST'){
 try{
  if(!hash_equals($csrf,(string)($_POST['csrf']??'')))throw new RuntimeException('Неверный токен');
  $action=$_POST['action']??'';
  if($action==='pair'){
   $key=strtolower(preg_replace('/[\\s-]+/','',(string)($_POST['key']??'')));
   if(!preg_match('/^[a-f0-9]{32}$/D',$key))throw new RuntimeException('Введите 32 символа кода из Quest');
   $label=substr(trim((string)($_POST['label']??'Quest')),0,80);
   $db->prepare("INSERT INTO quest_depth_devices(token_hash,label,expires) VALUES(?,?,?) ON CONFLICT(token_hash) DO UPDATE SET label=excluded.label,expires=excluded.expires")->execute([hash('sha256',$key),$label,time()+86400*7]);$msg='Доступ на 7 дней выдан. Обновите каталог в Quest.';
  }elseif($action==='revoke'){$db->prepare('DELETE FROM quest_depth_devices WHERE token_hash=?')->execute([(string)($_POST['hash']??'')]);$msg='Доступ отозван';}
  elseif($action==='restore'){questDepthRestore($db,(int)($_POST['version']??0));$msg='Версия восстановлена. Предыдущая карта помещена в архив.';}
 }catch(Throwable $e){$msg='Ошибка: '.$e->getMessage();}
}
$devices=$db->query('SELECT * FROM quest_depth_devices ORDER BY expires DESC')->fetchAll();
$versions=$db->query('SELECT v.id,v.panorama_id,v.created_at,p.title FROM quest_depth_versions v LEFT JOIN panoramas p ON p.id=v.panorama_id ORDER BY v.id DESC')->fetchAll();
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Quest — редактор глубины</title><link rel="stylesheet" href="/assets/admin.css"></head><body><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">Панорамы</a><a href="/admin/gallery.php">Галерея</a><a href="/admin/quest-depth-editor.php" class="active">Quest — глубина</a></aside><main><h1>Quest — редактор глубины</h1><p><?=h($msg)?></p><h2>Авторизация устройства</h2><p>Откройте MiniVR Depth Editor. Введите код, отображаемый в шлеме. Не передавайте код другим людям.</p><form method="post"><input type="hidden" name="csrf" value="<?=h($csrf)?>"><input type="hidden" name="action" value="pair"><label>Код устройства <input name="key" required maxlength="40" autocomplete="off"></label><label>Название <input name="label" value="Quest 3" maxlength="80"></label><button>Разрешить на 7 дней</button></form>
<?php foreach($devices as $d):?><form method="post"><input type="hidden" name="csrf" value="<?=h($csrf)?>"><input type="hidden" name="action" value="revoke"><input type="hidden" name="hash" value="<?=h($d['token_hash'])?>"><?=h($d['label'])?> · <?=h(date('d.m.Y H:i',(int)$d['expires']))?> <button>Отозвать</button></form><?php endforeach;?>
<h2>История карт глубины</h2><table><thead><tr><th>Панорама</th><th>Дата архива</th><th>Действие</th></tr></thead><tbody><?php foreach($versions as $v):?><tr><td><?=h((string)($v['title']??'Удалена'))?></td><td><?=h($v['created_at'])?></td><td><form method="post" onsubmit="return confirm('Восстановить эту версию? Текущая карта будет заархивирована.')"><input type="hidden" name="csrf" value="<?=h($csrf)?>"><input type="hidden" name="action" value="restore"><input type="hidden" name="version" value="<?=(int)$v['id']?>"><button>Восстановить</button></form></td></tr><?php endforeach;?></tbody></table></main></body></html>

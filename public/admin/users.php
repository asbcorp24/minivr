<?php
require_once __DIR__.'/../../src/auth.php';
$admin=authRequire(['admin']);header('Cache-Control: private, no-store');
$db=db();authSchema($db);$error='';
if($_SERVER['REQUEST_METHOD']==='POST'){
 authCheckCsrf();
 try{
  $action=(string)($_POST['action']??'');
  if($action==='create'){
   authCreateUser($db,trim((string)($_POST['username']??'')),(string)($_POST['display_name']??''),(string)($_POST['password']??''),(string)($_POST['role']??''));
  }elseif($action==='update'){
   $id=(int)($_POST['id']??0);$role=(string)($_POST['role']??'');$active=isset($_POST['active'])?1:0;$name=trim((string)($_POST['display_name']??''));$password=(string)($_POST['password']??'');
   if($id<1||$id===(int)$admin['id'])throw new RuntimeException('Нельзя изменять собственную учётную запись здесь.');
   if(!isset(authRoles()[$role])||$name===''||strlen($name)>400)throw new RuntimeException('Некорректные данные.');
   if($password!==''&&(strlen($password)<10||strlen($password)>72))throw new RuntimeException('Пароль: от 10 до 72 байт.');
   if($password!==''){$q=$db->prepare('UPDATE users SET display_name=?,role=?,active=?,password_hash=?,session_version=session_version+1 WHERE id=?');$q->execute([$name,$role,$active,password_hash($password,PASSWORD_DEFAULT),$id]);}
   else{$q=$db->prepare('UPDATE users SET display_name=?,role=?,active=?,session_version=session_version+1 WHERE id=?');$q->execute([$name,$role,$active,$id]);}
  }else throw new RuntimeException('Неизвестное действие.');
  header('Location:/admin/users.php?saved=1');exit;
 }catch(PDOException $e){$error='Не удалось сохранить запись. Возможно, логин уже занят.';}catch(Throwable $e){$error=$e->getMessage();}
}
$users=$db->query('SELECT id,username,display_name,role,active,created_at FROM users ORDER BY id DESC')->fetchAll();
function roleOptions(string $role):void{foreach(authRoles() as $key=>$label)echo '<option value="'.authEscape($key).'"'.($key===$role?' selected':'').'>'.authEscape($label).'</option>';}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Пользователи MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>.user-form{display:grid;grid-template-columns:repeat(auto-fit,minmax(155px,1fr));gap:12px;align-items:end;padding:15px;border:1px solid #244956;margin:10px 0}.user-form label{display:grid;gap:5px}.user-form input,.user-form select{min-width:0;width:100%}.user-form input[type=checkbox]{width:auto}.notice{padding:12px;border:1px solid #43849d}</style></head><body><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">◉ Панорамы</a><a href="/admin/tours.php">◇ Экскурсии</a><a class="active" href="/admin/users.php">Пользователи</a><a href="/account.php">Личный кабинет</a></aside><main><header><h1>Пользователи</h1></header><?php if($error):?><p class="notice" role="alert"><?=authEscape($error)?></p><?php elseif(isset($_GET['saved'])):?><p class="notice">Изменения сохранены.</p><?php endif;?><h2>Создать учётную запись</h2><form method="post" class="user-form"><input type="hidden" name="csrf" value="<?=authEscape(authCsrf())?>"><input type="hidden" name="action" value="create"><label>Логин<input name="username" required minlength="3" maxlength="64"></label><label>ФИО<input name="display_name" required maxlength="200"></label><label>Пароль<input name="password" type="password" autocomplete="new-password" required minlength="10" maxlength="72"></label><label>Роль<select name="role"><?php roleOptions('student');?></select></label><button>Создать</button></form><h2>Учётные записи (<?=count($users)?>)</h2><p>Системный администратор из конфигурации сохранён для восстановления доступа.</p><?php foreach($users as $u):?><form class="user-form" method="post"><input type="hidden" name="csrf" value="<?=authEscape(authCsrf())?>"><input type="hidden" name="action" value="update"><input type="hidden" name="id" value="<?=(int)$u['id']?>"><div><b><?=authEscape($u['username'])?></b><small> ID <?=(int)$u['id']?></small></div><label>ФИО<input name="display_name" required value="<?=authEscape($u['display_name'])?>"></label><label>Роль<select name="role"><?php roleOptions($u['role']);?></select></label><label>Новый пароль<input name="password" type="password" autocomplete="new-password" placeholder="Не менять"></label><label><span>Активен</span><input name="active" type="checkbox" <?=$u['active']?'checked':''?>></label><button <?=(int)$u['id']===(int)$admin['id']?'disabled':''?>>Сохранить</button></form><?php endforeach;?></main></body></html>
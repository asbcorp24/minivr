<?php
require_once __DIR__.'/../src/teaching-groups.php';
$u=authRequire(['teacher','admin']);header('Cache-Control: private, no-store');
$db=db();groupsSchema($db);$error='';
if($_SERVER['REQUEST_METHOD']==='POST'){
    authCheckCsrf();
    try{groupAction($db,$u,$_POST);header('Location:/groups.php',true,303);exit;}
    catch(PDOException $e){error_log('MiniVR groups: '.$e->getCode());$error='Не удалось сохранить. Проверьте уникальность логина или названия группы.';}
    catch(RuntimeException|InvalidArgumentException $e){$error=$e->getMessage();}
}
$groups=groupQuery($db,'SELECT * FROM teaching_groups WHERE owner_id=? OR ?=1 ORDER BY name',[$u['id'],(int)($u['role']==='admin')])->fetchAll();
$e='authEscape';$csrf=authEscape(authCsrf());
function groupFields(string $action,int $id=0):void{
    echo '<input type="hidden" name="csrf" value="'.authEscape(authCsrf()).'"><input type="hidden" name="action" value="'.authEscape($action).'"><input type="hidden" name="group_id" value="'.$id.'">';
}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Учебные группы MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>
body{margin:0;background:#091923;color:#e7f5fa;font:16px system-ui;overflow:auto}main{max-width:1100px;margin:auto;padding:20px}section{background:#102b39;border:1px solid #315465;border-radius:10px;padding:16px;margin:16px 0}form{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:8px 0}input,select,button{padding:9px;max-width:100%;box-sizing:border-box}a{color:#8df3ff}table{width:100%;border-collapse:collapse}td,th{text-align:left;padding:8px;border-bottom:1px solid #315465}.scroll{overflow:auto}label{display:grid;gap:4px}h2{margin-top:0}
</style></head><body><main><a href="/account.php">← Личный кабинет</a><h1>Учебные группы</h1>
<?php if($error):?><p role="alert"><?=$e($error)?></p><?php endif;?>
<form method="post"><?php groupFields('create');?><label>Название новой группы<input name="name" required maxlength="100"></label><button>Создать группу</button></form>
<?php foreach($groups as $g):$id=(int)$g['id'];$members=groupQuery($db,"SELECT u.id,u.username,u.display_name FROM teaching_members m JOIN users u ON u.id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name",[$id])->fetchAll();?>
<section><h2><?=$e($g['name'])?> · <?=count($members)?> учащихся</h2><a href="/classroom.php?group=<?=$id?>">Управлять экскурсией группы →</a>
<form method="post"><?php groupFields('rename',$id);?><input aria-label="Название группы" name="name" required value="<?=$e($g['name'])?>"><button>Переименовать</button></form>
<form method="post" onsubmit="return confirm('Удалить группу? Аккаунты учащихся сохранятся.')"><?php groupFields('delete',$id);?><button>Удалить группу</button></form>
<details><summary>Зарегистрировать учащегося</summary><form method="post"><?php groupFields('register',$id);?>
<label>ФИО<input name="display_name" required maxlength="200"></label><label>Логин<input name="username" required minlength="3" maxlength="64" autocomplete="off"></label><label>Пароль<input name="password" type="password" required minlength="10" maxlength="72" autocomplete="new-password"></label><button>Создать аккаунт и добавить</button></form></details>
<div class="scroll"><table><thead><tr><th>ФИО</th><th>Логин</th><th>Действия</th></tr></thead><tbody>
<?php foreach($members as $m):?><tr><td><?=$e($m['display_name'])?></td><td><?=$e($m['username'])?></td><td>
<form method="post"><?php groupFields('remove',$id);?><input type="hidden" name="student_id" value="<?=(int)$m['id']?>"><button>Исключить</button></form>
<?php if(count($groups)>1):?><form method="post"><?php groupFields('move',$id);?><input type="hidden" name="student_id" value="<?=(int)$m['id']?>"><select name="target_id" aria-label="Группа назначения"><?php foreach($groups as $target):if((int)$target['id']===$id)continue;?><option value="<?=(int)$target['id']?>"><?=$e($target['name'])?></option><?php endforeach;?></select><button>Перевести</button></form><?php endif;?>
</td></tr><?php endforeach;?></tbody></table></div></section><?php endforeach;?>
</main></body></html>
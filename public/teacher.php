<?php
require_once __DIR__.'/../src/study-groups.php';
$teacher=authRequire(['teacher']);header('Cache-Control: private, no-store');
$db=db();studySchema($db);$tid=(int)$teacher['id'];$gid=(int)($_GET['group']??0);$error='';
if($_SERVER['REQUEST_METHOD']==='POST'){
 authCheckCsrf();
 $read=static fn($key)=>is_string($_POST[$key]??null)?trim($_POST[$key]):'';
 $gid=(int)$read('group');
 try{
  switch($read('action')){
   case 'create_group':$gid=studyCreateGroup($db,$tid,$read('name'));break;
   case 'rename_group':
    studyOwnedGroup($db,$tid,$gid);
    $db->prepare('UPDATE study_groups SET name=? WHERE id=? AND teacher_id=?')->execute([studyGroupName($read('name')),$gid,$tid]);break;
   case 'register_student':
    studyRegisterStudent($db,$tid,$gid,$read('username'),$read('display_name'),is_string($_POST['password']??null)?$_POST['password']:'');break;
   case 'add_student':
    studyOwnedGroup($db,$tid,$gid);
    $q=$db->prepare("SELECT id FROM users WHERE username=? AND role='student' AND active=1");$q->execute([$read('username')]);
    $id=$q->fetchColumn();if(!$id)throw new RuntimeException('Активный учащийся с таким логином не найден.');
    studyAddStudent($db,$tid,$gid,(int)$id);break;
   case 'remove_student':studyRemoveStudent($db,$tid,$gid,(int)$read('student'));break;
   default:throw new RuntimeException('Неизвестное действие.');
  }
  header('Location:/teacher.php?group='.$gid.'&saved=1',true,303);exit;
 }catch(PDOException $e){$error='Не удалось сохранить. Возможно, логин или название группы уже заняты.';}
 catch(InvalidArgumentException|RuntimeException $e){$error=$e->getMessage();}
}
$q=$db->prepare("SELECT g.*,(SELECT COUNT(*) FROM study_group_members m JOIN users u ON u.id=m.student_id WHERE m.group_id=g.id AND u.role='student') AS members FROM study_groups g WHERE teacher_id=? ORDER BY name,id");
$q->execute([$tid]);$groups=$q->fetchAll();$group=null;$students=[];
if($gid){try{$group=studyOwnedGroup($db,$tid,$gid);}catch(RuntimeException $e){http_response_code(404);$error=$e->getMessage();}}
if($group){
 $q=$db->prepare("SELECT u.id,u.username,u.display_name,u.active FROM study_group_members m JOIN users u ON u.id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name,u.id");$q->execute([$gid]);$students=$q->fetchAll();
}
function studyFields(string $action,int $group=0):void{
 echo '<input type="hidden" name="csrf" value="'.authEscape(authCsrf()).'"><input type="hidden" name="action" value="'.authEscape($action).'"><input type="hidden" name="group" value="'.$group.'">';
}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Группы MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>.study-layout{display:grid;grid-template-columns:minmax(200px,260px) minmax(0,1fr);gap:18px}.study-panel{border:1px solid #244956;background:#071824;padding:16px;margin-bottom:16px}.study-form{display:grid;gap:10px}.study-form label{display:grid;gap:5px}.study-form input{min-width:0;width:100%;box-sizing:border-box}.study-link{display:block;padding:12px;border:1px solid #244956;margin:6px 0;color:#aeeeff;text-decoration:none}.study-link.current{border-color:#4cd8e9;background:#123646}.student-row{display:flex;align-items:center;gap:12px;justify-content:space-between;border-bottom:1px solid #244956;padding:10px 0;flex-wrap:wrap}.student-row small{display:block}.study-note{padding:12px;border:1px solid #43849d}@media(max-width:750px){.study-layout{grid-template-columns:1fr}}</style></head><body><aside><div class="logo">MINI<span>VR</span></div><a href="/account.php">Личный кабинет</a><a class="active" href="/teacher.php">Мои группы</a><a href="/">Каталог VR</a></aside><main><header><div><small>КАБИНЕТ ПРЕПОДАВАТЕЛЯ</small><h1>Мои группы</h1><p><?=authEscape($teacher['display_name'])?></p></div></header><?php if($error):?><p class="study-note" role="alert"><?=authEscape($error)?></p><?php elseif(isset($_GET['saved'])):?><p class="study-note">Изменения сохранены.</p><?php endif;?><div class="study-layout"><section><div class="study-panel"><h2>Создать группу</h2><form method="post" class="study-form"><?php studyFields('create_group');?><label>Название<input name="name" required maxlength="150" placeholder="Например, 10А"></label><button>Создать</button></form></div><h2>Мои группы (<?=count($groups)?>)</h2><?php foreach($groups as $g):?><a class="study-link <?=$gid===(int)$g['id']?'current':''?>" href="?group=<?=(int)$g['id']?>"><?=authEscape($g['name'])?> · <?=(int)$g['members']?> уч.</a><?php endforeach;?></section><section><?php if(!$group):?><div class="study-panel">Создайте или выберите группу, чтобы добавить учащихся.</div><?php else:?><div class="study-panel"><h2><?=authEscape($group['name'])?></h2><form method="post" class="study-form"><?php studyFields('rename_group',$gid);?><label>Название группы<input name="name" required maxlength="150" value="<?=authEscape($group['name'])?>"></label><button>Переименовать</button></form></div><div class="study-panel"><h2>Зарегистрировать учащегося</h2><p>Учётная запись сразу активна. Передайте учащемуся логин и пароль лично.</p><form method="post" class="study-form"><?php studyFields('register_student',$gid);?><label>ФИО<input name="display_name" required maxlength="200"></label><label>Логин<input name="username" required minlength="3" maxlength="64" autocomplete="off"></label><label>Пароль<input name="password" type="password" required minlength="10" maxlength="72" autocomplete="new-password"></label><button>Создать и добавить в группу</button></form></div><div class="study-panel"><h2>Добавить зарегистрированного учащегося</h2><form method="post" class="study-form"><?php studyFields('add_student',$gid);?><label>Точный логин учащегося<input name="username" required maxlength="64"></label><button>Добавить</button></form></div><div class="study-panel"><h2>Состав группы (<?=count($students)?>)</h2><?php if(!$students):?><p>Пока нет учащихся.</p><?php endif;?><?php foreach($students as $s):?><div class="student-row"><div><b><?=authEscape($s['display_name'])?></b><small><?=authEscape($s['username'])?> · <?=$s['active']?'Активен':'Заблокирован'?></small></div><form method="post"><?php studyFields('remove_student',$gid);?><input type="hidden" name="student" value="<?=(int)$s['id']?>"><button onclick="return confirm('Исключить из группы? Учётная запись сохранится.')">Исключить</button></form></div><?php endforeach;?></div><?php endif;?></section></div></main></body></html>

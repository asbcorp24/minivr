<?php
require_once __DIR__.'/../src/auth.php';
authStart();header('Cache-Control: private, no-store');
if(authCurrent()){header('Location:/account.php');exit;}
$error='';$username='';$name='';$role='student';
if($_SERVER['REQUEST_METHOD']==='POST'){
    authCheckCsrf();
    $read=static fn($key)=>is_string($_POST[$key]??null)?$_POST[$key]:'';
    $username=trim($read('username'));$name=trim($read('display_name'));$role=$read('role');
    $password=$read('password');
    try{
        if($password!==$read('password_confirm'))throw new InvalidArgumentException('Пароли не совпадают.');
        authRegister($username,$name,$password,$role);
        header('Location:/account.php',true,303);exit;
    }catch(PDOException $e){error_log('MiniVR registration database error: '.$e->getCode());$error='Не удалось создать учётную запись. Попробуйте ещё раз.';}
    catch(InvalidArgumentException|RuntimeException $e){$error=$e->getMessage();}
    if(!in_array($role,['student','teacher'],true))$role='student';
}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Регистрация MiniVR</title><link rel="stylesheet" href="/assets/admin.css"><style>body.login{min-height:100dvh;height:auto;overflow:auto;padding:24px 12px;box-sizing:border-box}.login form{width:min(440px,100%);box-sizing:border-box}.login label{display:grid;gap:5px}.login select{width:100%;padding:12px;background:#071824;color:white;border:1px solid #43849d;border-radius:6px}.login small{color:#9fc2ce}.login a{color:#8df3ff}</style></head><body class="login"><form method="post" action="/register.php"><div class="logo">MINI<span>VR</span></div><h1>Регистрация</h1><p>Создайте личный кабинет. Подтверждение не требуется.</p><?php if($error):?><p role="alert"><?=authEscape($error)?></p><?php endif;?><input type="hidden" name="csrf" value="<?=authEscape(authCsrf())?>"><label>ФИО<input name="display_name" autocomplete="name" required maxlength="200" value="<?=authEscape($name)?>"></label><label>Логин<input name="username" autocomplete="username" required minlength="3" maxlength="64" pattern="[a-zA-Z0-9_.\\-]+" value="<?=authEscape($username)?>"><small>Латинские буквы, цифры, точка, дефис или подчёркивание.</small></label><label>Роль<select name="role" required><option value="student" <?=$role==='student'?'selected':''?>>Учащийся</option><option value="teacher" <?=$role==='teacher'?'selected':''?>>Преподаватель</option></select></label><label>Пароль<input name="password" type="password" autocomplete="new-password" required minlength="10" maxlength="72"></label><label>Повторите пароль<input name="password_confirm" type="password" autocomplete="new-password" required minlength="10" maxlength="72"></label><button type="submit">ЗАРЕГИСТРИРОВАТЬСЯ</button><a href="/login.php">Уже есть аккаунт? Войти</a><a href="/">Вернуться в каталог</a></form></body></html>

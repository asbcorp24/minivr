<?php
require_once __DIR__.'/../src/auth.php';
authStart();header('Cache-Control: private, no-store');
$error='';
if($_SERVER['REQUEST_METHOD']==='POST'){
 authCheckCsrf();
 if(authLogin(is_string($_POST['user']??null)?trim($_POST['user']):'',is_string($_POST['pass']??null)?$_POST['pass']:'')){
  header('Location:/account.php');exit;
 }
 $error='Неверный логин или пароль либо превышено число попыток.';
}
if(authCurrent()){header('Location:/account.php');exit;}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Вход MiniVR</title><link rel="stylesheet" href="/assets/admin.css"></head><body class="login"><form method="post"><div class="logo">MINI<span>VR</span></div><h1>Вход в систему</h1><?php if($error):?><p role="alert"><?=authEscape($error)?></p><?php endif;?><input type="hidden" name="csrf" value="<?=authEscape(authCsrf())?>"><label>Логин<input name="user" autocomplete="username" required maxlength="64"></label><label>Пароль<input name="pass" type="password" autocomplete="current-password" required maxlength="1024"></label><button>ВОЙТИ</button><a href="/register.php">Нет аккаунта? Зарегистрироваться</a><a href="/">Вернуться в каталог</a></form></body></html>
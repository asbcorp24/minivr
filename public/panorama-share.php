<?php
declare(strict_types=1);
require_once __DIR__.'/../src/auth.php';
authStart();
require_once __DIR__.'/../src/panorama-shares.php';
require_once __DIR__.'/../src/panorama-thumbnails.php';
$db=db();$token=(string)($_GET['token']??$_POST['token']??'');
header('Cache-Control: no-store, no-cache, must-revalidate, max-age=0');
header('Pragma: no-cache');
header('X-Robots-Tag: noindex, nofollow, noarchive');
header('Referrer-Policy: no-referrer');
header('X-Content-Type-Options: nosniff');
$error='';$saved=false;
try{panoramaShareSchema($db);}catch(Throwable $e){http_response_code(503);exit('Сервис временных ссылок временно недоступен.');}
if($_SERVER['REQUEST_METHOD']==='POST'){
    try{
        if(!preg_match('/^[a-f0-9]{64}$/D',$token))throw new RuntimeException('Ссылка недействительна или срок её действия истёк.');
        $csrf=(string)($_SESSION['panorama_share_edit_csrf']??'');
        if($csrf===''||!is_string($_POST['csrf']??null)||!hash_equals($csrf,(string)$_POST['csrf']))throw new RuntimeException('Защитный токен устарел. Обновите страницу.');
        panoramaShareSaveItem($db,$token,(int)($_POST['panorama_id']??0),(string)($_POST['title']??''),(string)($_POST['description']??''));
        header('Location:/panorama-share.php?token='.rawurlencode($token).'&saved=1#pano-'.(int)$_POST['panorama_id']);exit;
    }catch(Throwable $e){$error=$e->getMessage();}
}
$share=panoramaShareFind($db,$token);
if(!$share){http_response_code(410);}
$_SESSION['panorama_share_edit_csrf']??=bin2hex(random_bytes(32));
function panoramaSharePageH(string $value):string{return htmlspecialchars($value,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="robots" content="noindex,nofollow,noarchive"><title>Редактирование описаний панорам — MiniVR</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#07131d;color:#e8f5fa;font:15px/1.5 system-ui,sans-serif}.wrap{max-width:1000px;margin:0 auto;padding:28px 18px 60px}header{padding:22px 0 18px;border-bottom:1px solid #1d3948}header small{color:#70cddd;letter-spacing:.12em}h1{font-size:clamp(24px,4vw,34px);margin:7px 0}h2{font-size:19px;margin:0 0 12px}.muted{color:#9bb3bf}.notice{padding:14px 16px;margin:16px 0;border-radius:9px;background:#102b39;border:1px solid #315667}.error{background:#32151c;border-color:#8e3946;color:#ffc2cb}.success{background:#0b261f;border-color:#28745d;color:#a6f5d8}.cards{display:grid;gap:16px;margin-top:22px}.card{display:grid;grid-template-columns:minmax(220px,.8fr) minmax(0,1.2fr);gap:18px;padding:16px;background:#0b1d29;border:1px solid #234252;border-radius:12px;scroll-margin-top:15px}.card img{width:100%;aspect-ratio:16/9;object-fit:cover;background:#06101a;border-radius:8px}.fields{display:grid;gap:12px;align-content:start}.fields label{display:grid;gap:6px;color:#a8c0cb}.fields input,.fields textarea{width:100%;padding:11px 12px;border:1px solid #315667;border-radius:7px;background:#071722;color:#f0fbff;font:inherit}.fields textarea{min-height:135px;resize:vertical}.fields button{justify-self:start;min-height:42px;padding:9px 18px;border:1px solid #42b9ce;border-radius:7px;background:#155064;color:white;font-weight:700;cursor:pointer}.fields button:hover{background:#1b657c}.expiry{font-size:13px;color:#8eabb8;margin-top:6px}.footer{margin-top:26px;padding-top:16px;border-top:1px solid #1d3948;color:#829eaa;font-size:13px}
@media(max-width:700px){.card{grid-template-columns:1fr}.wrap{padding:18px 12px 40px}}
</style></head><body><main class="wrap">
<header><small>MINIVR · СОВМЕСТНОЕ РЕДАКТИРОВАНИЕ</small><h1>Редактирование панорам</h1><p class="muted">Исправьте название и описание. Другие настройки панорам недоступны по этой ссылке.</p></header>
<?php if(!$share):?><section class="notice error"><h2>Ссылка недействительна</h2><p>Возможно, срок действия истёк, владелец отозвал доступ или ссылка введена неверно. Попросите администратора создать новую.</p></section>
<?php else:?>
<div class="notice"><b>Доступ открыт к <?=count($share['items'])?> панорамам.</b><div class="expiry">Ссылка действует до <?=date('d.m.Y H:i',(int)$share['expires_at'])?>. После этого сохранение будет заблокировано.</div></div>
<?php if(isset($_GET['saved'])):?><div class="notice success">Изменения сохранены.</div><?php endif;?>
<?php if($error):?><div class="notice error"><?=panoramaSharePageH($error)?></div><?php endif;?>
<section class="cards">
<?php foreach($share['items'] as $p):?><article class="card" id="pano-<?=(int)$p['id']?>">
<div><img loading="lazy" src="<?=panoramaSharePageH(panoramaThumbnailUrl((string)$p['image'],'card')?:((string)$p['image']))?>" alt="<?=panoramaSharePageH((string)$p['title'])?>"><p class="muted">Панорама №<?=(int)$p['id']?></p></div>
<form class="fields" method="post" action="/panorama-share.php?token=<?=rawurlencode($token)?>#pano-<?=(int)$p['id']?>">
<input type="hidden" name="token" value="<?=panoramaSharePageH($token)?>"><input type="hidden" name="csrf" value="<?=panoramaSharePageH((string)$_SESSION['panorama_share_edit_csrf'])?>"><input type="hidden" name="panorama_id" value="<?=(int)$p['id']?>">
<label>Название панорамы<input name="title" type="text" maxlength="300" required value="<?=panoramaSharePageH((string)$p['title'])?>"></label>
<label>Описание<textarea name="description" maxlength="4000" placeholder="Введите описание панорамы…"><?=panoramaSharePageH((string)$p['description'])?></textarea></label>
<button type="submit">СОХРАНИТЬ ИЗМЕНЕНИЯ</button>
</form></article><?php endforeach;?>
</section>
<?php endif;?>
<footer class="footer">MiniVR · Временный доступ предоставлен владельцем панорам. Ссылка персональная — не пересылайте её посторонним.</footer>
</main></body></html>

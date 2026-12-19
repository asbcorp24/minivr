<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';
authStart();$user=authRequire(['admin']);
require_once __DIR__.'/../../src/panorama-shares.php';
require_once __DIR__.'/../../src/panorama-thumbnails.php';
$db=db();$error='';$message='';
try{panoramaShareSchema($db);}catch(Throwable $e){http_response_code(503);exit('Не удалось подготовить временные ссылки. '.htmlspecialchars($e->getMessage(),ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8'));}
if($_SERVER['REQUEST_METHOD']==='POST'){
    try{
        authCheckCsrf();
        if(isset($_POST['create_share'])){
            $ids=$_POST['panorama_ids']??[];
            if(!is_array($ids))throw new InvalidArgumentException('Выберите панорамы.');
            $hours=filter_var($_POST['expires_hours']??null,FILTER_VALIDATE_INT);
            if($hours===false)throw new InvalidArgumentException('Укажите срок действия ссылки.');
            $created=panoramaShareCreate($db,$ids,(int)$hours,(int)($user['id']??0)>0?(int)$user['id']:null);
            $host=(string)($_SERVER['HTTP_HOST']??'');
            if(!preg_match('/^[a-z0-9.-]+(?::[0-9]{1,5})?$/iD',$host))throw new RuntimeException('Не удалось определить адрес сайта.');
            $https=(!empty($_SERVER['HTTPS'])&&$_SERVER['HTTPS']!=='off')||($_SERVER['HTTP_X_FORWARDED_PROTO']??'')==='https';
            $origin=defined('APP_URL')?rtrim((string)APP_URL,'/'):(($https?'https':'http').'://'.$host);
            $_SESSION['panorama_share_flash']=['url'=>$origin.'/panorama-share.php?token='.$created['token'],'expires_at'=>$created['expires_at'],'count'=>$created['count']];
            header('Location:/admin/panorama-shares.php?created=1');exit;
        }
        if(isset($_POST['revoke_share'])){
            panoramaShareRevoke($db,(int)$_POST['revoke_share']);
            header('Location:/admin/panorama-shares.php?revoked=1');exit;
        }
        throw new InvalidArgumentException('Неизвестная операция.');
    }catch(Throwable $e){$error=$e->getMessage();}
}
if(isset($_GET['revoked']))$message='Ссылка отозвана. Она больше не открывает панорамы.';
if(isset($_GET['created']))$message='Временная ссылка создана. Скопируйте её и отправьте редактору.';
$newShare=$_SESSION['panorama_share_flash']??null;unset($_SESSION['panorama_share_flash']);
$q=trim((string)($_GET['q']??''));$q=function_exists('mb_substr')?mb_substr($q,0,200,'UTF-8'):substr($q,0,200);
$page=max(1,(int)($_GET['page']??1));$limit=60;
$where='';$args=[];
if($q!==''){$where=' WHERE title LIKE ? OR description LIKE ?';$args=['%'.$q.'%','%'.$q.'%'];}
$count=$db->prepare('SELECT COUNT(*) FROM panoramas'.$where);$count->execute($args);$total=(int)$count->fetchColumn();$pages=max(1,(int)ceil($total/$limit));$page=min($page,$pages);$offset=($page-1)*$limit;
$items=$db->prepare('SELECT id,title,description,image FROM panoramas'.$where.' ORDER BY id DESC LIMIT '.$limit.' OFFSET '.$offset);$items->execute($args);$panoramas=$items->fetchAll();
$shares=$db->query('SELECT s.id,s.created_at,s.expires_at,s.revoked_at,COUNT(i.panorama_id) AS item_count FROM panorama_edit_shares s LEFT JOIN panorama_edit_share_items i ON i.share_id=s.id GROUP BY s.id ORDER BY s.id DESC LIMIT 40')->fetchAll();
function shareH(string $v):string{return htmlspecialchars($v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
function shareDate(int $v):string{return date('d.m.Y H:i',$v);}
?>
<!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="robots" content="noindex,nofollow"><title>Совместное редактирование — MiniVR</title><link rel="stylesheet" href="/assets/admin.css">
<style>
.share-wrap{max-width:1450px;margin:0 auto}.share-intro{color:#9db5c0;max-width:850px;line-height:1.55}.share-panel{background:#0a1b27;border:1px solid #244352;border-radius:12px;padding:18px;margin:18px 0}.share-tools{display:flex;gap:12px;align-items:end;flex-wrap:wrap}.share-tools label{display:grid;gap:6px;color:#a9c2cc}.share-tools input{min-height:40px;padding:8px;border:1px solid #315667;border-radius:7px;background:#102b39;color:#fff}.share-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(240px,1fr));gap:10px;margin-top:14px}.share-pano{display:grid;grid-template-columns:88px minmax(0,1fr);gap:10px;align-items:center;background:#0d2431;border:1px solid #244352;border-radius:9px;padding:9px;min-width:0}.share-pano img{width:88px;height:68px;object-fit:cover;border-radius:6px;background:#06121a}.share-pano label{display:flex;align-items:flex-start;gap:8px;min-width:0;cursor:pointer}.share-pano input{margin-top:3px;accent-color:#5bd5e6}.share-pano b{display:block;overflow-wrap:anywhere}.share-pano small{color:#8da9b5}.share-create{display:flex;align-items:center;gap:12px;flex-wrap:wrap;margin-top:16px}.share-create select{min-height:42px;padding:8px;background:#102b39;color:white;border:1px solid #315667;border-radius:7px}.share-link-box{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:8px;margin-top:12px}.share-link-box input{width:100%;min-width:0}.share-table{width:100%;border-collapse:collapse}.share-table td,.share-table th{text-align:left;padding:10px;border-bottom:1px solid #244352}.share-table th{color:#9db5c0}.share-muted{color:#8da9b5}.share-ok{padding:12px;border:1px solid #28745d;background:#0b261f;color:#a6f5d8;border-radius:8px}.share-error{padding:12px;border:1px solid #8e3946;background:#32151c;color:#ffc2cb;border-radius:8px}.share-pager{display:flex;gap:8px;margin-top:14px}.share-pager a{color:#70ddec}.share-actions button{padding:7px 10px}.share-status{white-space:nowrap}.share-copy{min-height:42px}.share-select-actions{display:flex;gap:10px;flex-wrap:wrap;margin-top:10px}.share-select-actions button{background:transparent;border:1px solid #315667;color:#9cecff;border-radius:7px;padding:7px 10px}
@media(max-width:600px){.share-table{font-size:12px}.share-table td,.share-table th{padding:7px}.share-link-box{grid-template-columns:1fr}}
</style></head><body>
<aside><div class="logo">MINI<span>VR</span></div>
<a href="/admin/">◉ Панорамы</a><a href="/admin/users.php">Пользователи</a><a href="/admin/object360.php">◈ Сфероцилиндрические панорамы</a><a href="/admin/gallery.php">▣ Галерея рисунков</a><a href="/admin/panorama-shares.php" class="active">⇧ Совместное редактирование</a><a href="/admin/tours.php">◇ Экскурсии</a><a href="/admin/tour-categories.php">▦ Направления экскурсий</a><a href="/admin/education.php">Образовательный модуль</a><a href="/">↗ Открыть сайт</a><a href="/account.php?logout=1">⏻ Выход</a></aside>
<main class="share-wrap"><header><div><small>CONTENT SYSTEM / SHARED EDITING</small><h1>Совместное редактирование панорам</h1></div></header>
<p class="share-intro">Выберите панорамы и создайте временную ссылку. Получатель сможет без регистрации изменить только название и описание выбранных панорам. Изображения, теги, эффекты, публикация и экскурсии останутся недоступны.</p>
<?php if($message):?><div class="share-ok"><?=shareH($message)?></div><?php endif;?>
<?php if($error):?><div class="share-error"><?=shareH($error)?></div><?php endif;?>
<?php if($newShare):?><section class="share-panel"><h2>Ссылка готова</h2><p>Панорам: <?= (int)$newShare['count']?> · действует до <?=shareDate((int)$newShare['expires_at'])?></p><div class="share-link-box"><input id="share-new-url" type="text" readonly value="<?=shareH((string)$newShare['url'])?>"><button type="button" class="share-copy" id="share-copy">КОПИРОВАТЬ ССЫЛКУ</button></div><p class="share-muted">Ссылка показывается полностью только после создания. Скопируйте её сейчас и отправьте исполнителю.</p></section><?php endif;?>
<section class="share-panel"><h2>1. Выбрать панорамы</h2><form method="get" class="share-tools"><label>Поиск по названию или описанию<input type="search" name="q" value="<?=shareH($q)?>" placeholder="Например, Пекин"></label><button type="submit">НАЙТИ</button><span class="share-muted">Найдено: <?=$total?> · на странице: <?=count($panoramas)?></span></form>
<form method="post" id="share-create-form"><input type="hidden" name="csrf" value="<?=shareH(authCsrf())?>">
<div class="share-grid"><?php foreach($panoramas as $p):?><div class="share-pano"><img loading="lazy" src="<?=shareH(panoramaThumbnailUrl((string)$p['image'],'thumb')?:((string)$p['image']))?>" alt=""><label><input type="checkbox" name="panorama_ids[]" value="<?=(int)$p['id']?>"><span><b><?=shareH((string)$p['title'])?></b><small>ID <?=(int)$p['id']?></small></span></label></div><?php endforeach;?></div>
<div class="share-select-actions"><button type="button" id="share-select-page">Выбрать все на странице</button><button type="button" id="share-clear-page">Снять выбор на странице</button><span class="share-muted" id="share-selected-count">Выбрано: 0</span></div>
<div class="share-create"><label>Срок действия ссылки<select name="expires_hours"><option value="1">1 час</option><option value="6">6 часов</option><option value="12">12 часов</option><option value="24" selected>1 день</option><option value="72">3 дня</option><option value="168">7 дней</option><option value="336">14 дней</option><option value="720">30 дней</option><option value="2160">90 дней</option><option value="8760">365 дней</option></select></label><button type="submit" name="create_share" value="1">СОЗДАТЬ ВРЕМЕННУЮ ССЫЛКУ</button></div>
</form>
<?php if($pages>1):?><nav class="share-pager"><?php if($page>1):?><a href="?q=<?=rawurlencode($q)?>&page=<?=$page-1?>">← Назад</a><?php endif;?><span class="share-muted">Страница <?=$page?> из <?=$pages?></span><?php if($page<$pages):?><a href="?q=<?=rawurlencode($q)?>&page=<?=$page+1?>">Далее →</a><?php endif;?></nav><?php endif;?>
</section>
<section class="share-panel"><h2>2. Созданные ссылки</h2><p class="share-muted">Для безопасности исходный адрес ссылки не хранится в открытом виде. Если адрес потерян, создайте новую ссылку. Любую активную ссылку можно отозвать раньше срока.</p>
<div style="overflow-x:auto"><table class="share-table"><thead><tr><th>ID</th><th>Создана</th><th>Истекает</th><th>Панорам</th><th>Состояние</th><th></th></tr></thead><tbody>
<?php foreach($shares as $share):$expired=(int)$share['expires_at']<=time();$revoked=$share['revoked_at']!==null;?>
<tr><td>#<?=(int)$share['id']?></td><td><?=shareDate((int)$share['created_at'])?></td><td><?=shareDate((int)$share['expires_at'])?></td><td><?=(int)$share['item_count']?></td><td class="share-status"><?=$revoked?'Отозвана':($expired?'Истекла':'Активна')?></td><td><?php if(!$revoked&&!$expired):?><form method="post" onsubmit="return confirm('Немедленно отозвать эту ссылку?')"><input type="hidden" name="csrf" value="<?=shareH(authCsrf())?>"><button class="danger" name="revoke_share" value="<?=(int)$share['id']?>">Отозвать</button></form><?php endif;?></td></tr>
<?php endforeach;?><?php if(!$shares):?><tr><td colspan="6" class="share-muted">Ссылок пока нет.</td></tr><?php endif;?></tbody></table></div></section>
</main><script>
(()=>{const form=document.getElementById('share-create-form'),checks=[...document.querySelectorAll('input[name="panorama_ids[]"]')],count=document.getElementById('share-selected-count');function update(){const n=checks.filter(x=>x.checked).length;count.textContent='Выбрано: '+n+' / 100';}checks.forEach(x=>x.addEventListener('change',update));document.getElementById('share-select-page')?.addEventListener('click',()=>{checks.forEach(x=>{if(checks.filter(y=>y.checked).length<100)x.checked=true;});update();});document.getElementById('share-clear-page')?.addEventListener('click',()=>{checks.forEach(x=>x.checked=false);update();});form?.addEventListener('submit',e=>{const n=checks.filter(x=>x.checked).length;if(n<1||n>100){e.preventDefault();alert('Выберите от 1 до 100 панорам.');}});update();const copy=document.getElementById('share-copy');copy?.addEventListener('click',async()=>{const input=document.getElementById('share-new-url');try{await navigator.clipboard.writeText(input.value);copy.textContent='СКОПИРОВАНО ✓';}catch(e){input.select();document.execCommand('copy');copy.textContent='СКОПИРОВАНО ✓';}});})();
</script></body></html>

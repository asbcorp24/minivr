<?php
declare(strict_types=1);
require_once __DIR__.'/../../src/auth.php';authStart();authCurrent();authRequire(['admin']);
require_once __DIR__.'/../../src/db.php';require_once __DIR__.'/../../src/upload.php';require_once __DIR__.'/../../src/tour-categories.php';
$db=db();tourCategoryEnsureSchema($db);
if(!isset($_SESSION['tour_categories_csrf']))$_SESSION['tour_categories_csrf']=bin2hex(random_bytes(32));
$csrf=$_SESSION['tour_categories_csrf'];$edit=(int)($_GET['edit']??0);$error='';$saved=false;
function tcEscape(mixed $v):string{return htmlspecialchars((string)$v,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
if($_SERVER['REQUEST_METHOD']==='POST'){
 try{
  if(!hash_equals($csrf,(string)($_POST['csrf']??'')))throw new RuntimeException('Сессия устарела. Обновите страницу.');
  $action=(string)($_POST['action']??'');
  if($action==='delete'){
   $id=(int)($_POST['id']??0);$db->beginTransaction();
   $q=$db->prepare('UPDATE tours SET category_id=NULL WHERE category_id=?');$q->execute([$id]);
   $q=$db->prepare('DELETE FROM tour_categories WHERE id=?');$q->execute([$id]);$db->commit();
   header('Location:/admin/tour-categories.php?deleted=1');exit;
  }
  $title=trim((string)($_POST['title']??''));if($title===''||mb_strlen($title)>200)throw new RuntimeException('Укажите название направления (до 200 символов).');
  $slug=trim((string)($_POST['slug']??''));$slug=$slug!==''?tourCategorySlug($slug):tourCategorySlug($title);
  $description=trim((string)($_POST['description']??''));$published=isset($_POST['published'])?1:0;
  $cover=(string)($_POST['current_cover']??'');
  if(($_FILES['cover_file']['error']??UPLOAD_ERR_NO_FILE)===UPLOAD_ERR_OK)$cover='/uploads/'.storeUploadedImage($_FILES['cover_file'],UPLOAD_DIR);
  if($action==='create'){
   $q=$db->prepare('INSERT INTO tour_categories(title,slug,description,cover,published,sort_order) VALUES(?,?,?,?,?,?)');
   $q->execute([$title,$slug,$description,$cover?:null,$published,(int)($_POST['sort_order']??0)]);
   header('Location:/admin/tour-categories.php?edit='.(int)$db->lastInsertId().'&saved=1');exit;
  }
  if($action==='save'){
   $id=(int)($_POST['id']??0);$q=$db->prepare('UPDATE tour_categories SET title=?,slug=?,description=?,cover=?,published=?,sort_order=? WHERE id=?');
   $q->execute([$title,$slug,$description,$cover?:null,$published,(int)($_POST['sort_order']??0),$id]);
   header('Location:/admin/tour-categories.php?edit='.$id.'&saved=1');exit;
  }
  throw new RuntimeException('Неизвестное действие.');
 }catch(Throwable $e){if($db->inTransaction())$db->rollBack();$error=$e instanceof PDOException?'Не удалось сохранить направление. Возможно, такой URL уже используется.':$e->getMessage();}
}
$categories=tourCategoryRows($db,false);$row=null;
if($edit){$q=$db->prepare('SELECT * FROM tour_categories WHERE id=?');$q->execute([$edit]);$row=$q->fetch(PDO::FETCH_ASSOC)?:null;if(!$row)$error='Направление не найдено.';}
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><link rel="stylesheet" href="/assets/admin.css"><title>Направления экскурсий — MiniVR</title><style>
.tc-layout{display:grid;grid-template-columns:minmax(280px,.8fr) minmax(340px,1.2fr);gap:18px}.tc-list{display:grid;gap:9px}.tc-item{display:flex;gap:12px;align-items:center;padding:12px;border:1px solid var(--line);border-radius:12px;background:var(--panel)}.tc-item img{width:84px;height:60px;object-fit:cover;border-radius:8px}.tc-item .grow{flex:1;min-width:0}.tc-item small{display:block;color:var(--muted)}.tc-form{display:grid;gap:12px}.tc-form label{display:grid;gap:5px}.tc-form input,.tc-form textarea{width:100%;box-sizing:border-box}.tc-form textarea{min-height:110px}.tc-actions{display:flex;gap:8px;flex-wrap:wrap}.tc-help{color:var(--muted)}@media(max-width:800px){.tc-layout{grid-template-columns:1fr}}
</style></head><body><aside><div class="logo">MINI<span>VR</span></div><a href="/admin/">◉ Материалы</a><a href="/admin/tours.php">◇ Экскурсии</a><a class="active" href="/admin/tour-categories.php">▦ Направления</a><a href="/admin/users.php">Пользователи</a><a href="/">↗ Открыть сайт</a></aside><main><header><div><small>TOUR CATALOG</small><h1>Направления экскурсий</h1></div><a class="btn" href="/admin/tours.php">К экскурсиям →</a></header>
<p class="tc-help">Создавайте крупные тематические разделы — например «Педиатрия», «История», «География». Затем назначайте направление каждой экскурсии. Удаление направления не удаляет экскурсии: они переходят в «Без направления».</p>
<?php if($error):?><p role="alert" style="color:#ffad9c"><?=tcEscape($error)?></p><?php endif;?><?php if(isset($_GET['saved'])):?><p role="status">Направление сохранено.</p><?php endif;?><?php if(isset($_GET['deleted'])):?><p role="status">Направление удалено; экскурсии сохранены без направления.</p><?php endif;?>
<div class="tc-layout"><section><h2>Все направления · <?=count($categories)?></h2><div class="tc-list"><?php foreach($categories as $item):?><div class="tc-item"><?php if(!empty($item['cover'])):?><img src="<?=tcEscape($item['cover'])?>" alt=""><?php else:?><div style="width:84px;height:60px;border-radius:8px;background:#102d3c;display:grid;place-items:center">▦</div><?php endif;?><div class="grow"><b><?=tcEscape($item['title'])?></b><small><?= (int)$item['tour_count']?> экскурсий · <?=$item['published']?'Опубликовано':'Скрыто'?></small></div><a href="?edit=<?=(int)$item['id']?>">Изменить</a></div><?php endforeach;?><?php if(!$categories):?><p>Направлений пока нет.</p><?php endif;?></div></section>
<section class="editor"><h2><?=$row?'Изменить направление':'Создать направление'?></h2><form class="tc-form" method="post" enctype="multipart/form-data"><input type="hidden" name="csrf" value="<?=tcEscape($csrf)?>"><input type="hidden" name="action" value="<?=$row?'save':'create'?>"><?php if($row):?><input type="hidden" name="id" value="<?=(int)$row['id']?>"><input type="hidden" name="current_cover" value="<?=tcEscape($row['cover']??'')?>"><?php endif;?>
<label>Название<input name="title" required maxlength="200" placeholder="Например, Педиатрия" value="<?=tcEscape($row['title']??'')?>"></label>
<label>URL / Slug <input name="slug" placeholder="pediatriya" value="<?=tcEscape($row['slug']??'')?>"><small>Если оставить пустым, будет создан автоматически.</small></label>
<label>Описание<textarea name="description" placeholder="Какие темы и экскурсии входят в направление…"><?=tcEscape($row['description']??'')?></textarea></label>
<label>Обложка направления<input type="file" name="cover_file" accept="image/jpeg,image/png,image/webp"><?php if(!empty($row['cover'])):?><small>Текущая обложка: <?=tcEscape($row['cover'])?></small><?php endif;?></label>
<label>Порядок отображения<input type="number" name="sort_order" value="<?=tcEscape($row['sort_order']??0)?>"></label>
<label class="check"><input type="checkbox" name="published" <?=!$row||!empty($row['published'])?'checked':''?>> Показывать на сайте</label>
<div class="tc-actions"><button class="btn" type="submit"><?=$row?'СОХРАНИТЬ':'＋ СОЗДАТЬ НАПРАВЛЕНИЕ'?></button><?php if($row):?><a class="btn" href="/admin/tour-categories.php">Новое направление</a><?php endif;?></div></form>
<?php if($row):?><form method="post" onsubmit="return confirm('Удалить направление? Экскурсии останутся, но станут без направления.')" style="margin-top:14px"><input type="hidden" name="csrf" value="<?=tcEscape($csrf)?>"><input type="hidden" name="action" value="delete"><input type="hidden" name="id" value="<?=(int)$row['id']?>"><button class="danger" type="submit">Удалить направление</button></form><?php endif;?></section></div>
</main></body></html>

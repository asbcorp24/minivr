<?php
// Required context: $tourBlocks. A block shows its cover, description and a small tour preview.
function homeTourEscape(mixed $value):string{return htmlspecialchars((string)$value,ENT_QUOTES|ENT_SUBSTITUTE,'UTF-8');}
?>
<div class="tour-direction-list">
<?php foreach($tourBlocks as $block):
 $blockUrl=$block['id']===null?'/tour-category.php?uncategorized=1':'/tour-category.php?id='.(int)$block['id'];
 $blockCover=(string)($block['cover']??'');
 if($blockCover==='')$blockCover=(string)($block['tours'][0]['cover']??'');
 if($blockCover==='')$blockCover=(string)($block['tours'][0]['fallback_cover']??'');
?>
<section class="tour-direction">
 <div class="tour-direction-head">
  <a class="tour-direction-cover" href="<?=homeTourEscape($blockUrl)?>" style="background-image:url('<?=homeTourEscape($blockCover?panoramaThumbnailUrl($blockCover,'card'):'')?>')"><span><?= (int)$block['tour_count']?> ЭКСКУРСИЙ</span></a>
  <div class="tour-direction-info"><small>НАПРАВЛЕНИЕ / IMMERSIVE COLLECTION</small><h3><a href="<?=homeTourEscape($blockUrl)?>"><?=homeTourEscape($block['title'])?></a></h3><p><?=homeTourEscape($block['description']?:'Тематическая подборка виртуальных экскурсий.')?></p><a class="tour-direction-all" href="<?=homeTourEscape($blockUrl)?>">ОТКРЫТЬ НАПРАВЛЕНИЕ →</a></div>
 </div>
 <div class="tour-direction-tours">
 <?php foreach($block['tours'] as $tour):
  $cover=$tour['cover']?:$tour['fallback_cover'];
 ?>
 <a class="tour-card" href="/tour.php?id=<?=(int)$tour['id']?>">
  <div class="tour-image" style="background-image:url('<?=homeTourEscape($cover?panoramaThumbnailUrl($cover,'card'):'')?>')"><span class="tour-scenes"><?=(int)$tour['scene_count']?> SCENES</span></div>
  <div class="tour-meta"><small>VR TOUR</small><h3><?=homeTourEscape($tour['title'])?></h3><p><?=homeTourEscape($tour['description']?:'Интерактивная виртуальная экскурсия')?></p><span>ВОЙТИ В ПРОСТРАНСТВО →</span></div>
 </a>
 <?php endforeach;?>
 </div>
 <a class="tour-direction-more" href="<?=homeTourEscape($blockUrl)?>">Все экскурсии направления · <?=(int)$block['tour_count']?> →</a>
</section>
<?php endforeach;?>
<?php if(!$tourBlocks):?><div class="empty">Направления и экскурсии появятся здесь после публикации.</div><?php endif;?>
</div>

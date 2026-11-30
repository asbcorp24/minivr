<?php
declare(strict_types=1);
require_once __DIR__.'/../src/db.php';
$db=db();$id=(int)($_GET['id']??0);
$q=$db->prepare('SELECT * FROM objects360 WHERE id=? AND published=1');$q->execute([$id]);$scene=$q->fetch();
if(!$scene){http_response_code(404);exit('Панорама не найдена');}
$cq=$db->prepare('SELECT * FROM object360_cylinders WHERE scene_id=? ORDER BY sort_order,id');$cq->execute([$id]);$cylinders=$cq->fetchAll();
$viewQ=$db->prepare('SELECT direction,image_path,depth_path,width,height FROM object360_cylinder_views WHERE cylinder_id=?');
foreach($cylinders as &$cylinder){$viewQ->execute([(int)$cylinder['id']]);$rows=$viewQ->fetchAll();$views=[];foreach($rows as $v)$views[$v['direction']]=$v;$cylinder['views']=$views;}unset($cylinder);
// Compatibility: old one-object records are exposed as one cylinder at the centre.
if(!$cylinders){
 $legacy=$db->prepare('SELECT direction,image_path,depth_path,width,height FROM object360_views WHERE object_id=?');$legacy->execute([$id]);$views=[];foreach($legacy->fetchAll() as $v)$views[$v['direction']]=$v;
 if($views)$cylinders=[['id'=>0,'title'=>$scene['title'],'yaw'=>0,'pitch'=>0,'distance'=>4,'scale'=>1,'views'=>$views]];
}
$payload=['id'=>$id,'title'=>$scene['title'],'environment'=>$scene['environment_path'],'cylinders'=>$cylinders];
?><!doctype html><html lang="ru"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="theme-color" content="#050b12"><title><?=htmlspecialchars($scene['title'],ENT_QUOTES)?> — MiniVR</title><style>
*{box-sizing:border-box}html,body{margin:0;width:100%;height:100%;overflow:hidden;background:#050b12;color:#e9f7ff;font:14px system-ui}#stage{position:absolute;inset:0}canvas{display:block;width:100%;height:100%;touch-action:none}header{position:absolute;z-index:5;top:0;left:0;right:0;display:flex;align-items:center;justify-content:space-between;gap:12px;padding:14px 18px;background:linear-gradient(#03070ddd,transparent)}header a{color:#8ce7ff;text-decoration:none}header strong{font-size:15px}.hint{position:absolute;z-index:4;left:50%;bottom:18px;transform:translateX(-50%);padding:9px 13px;border-radius:9px;background:#071824d9;color:#b9d8e7;text-align:center;white-space:nowrap;font-size:12px}#status{position:absolute;z-index:6;left:50%;top:50%;transform:translate(-50%,-50%);padding:12px 16px;background:#081a27;border:1px solid #315267;border-radius:10px}#status[hidden]{display:none}@media(max-width:600px){.hint{white-space:normal;width:calc(100% - 24px)}header{padding:10px 12px}}
</style></head><body><div id="stage" data-scene='<?=htmlspecialchars(json_encode($payload,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_HEX_TAG|JSON_HEX_APOS|JSON_HEX_AMP|JSON_HEX_QUOT),ENT_QUOTES,'UTF-8')?>'></div><header><a href="/objects360.php">← Все панорамы</a><strong><?=htmlspecialchars($scene['title'],ENT_QUOTES)?></strong><a href="/admin/object360.php">Администрирование</a></header><div class="hint">ЛКМ по цилиндру — вращать его · ЛКМ по фону — осматривать сферу · Колесо — приближение</div><div id="status">Загрузка сферической панорамы и цилиндров…</div><script type="module" src="/assets/object360-viewer.js?v=3"></script></body></html>
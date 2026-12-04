<?php
declare(strict_types=1);
require_once __DIR__.'/db.php';
require_once __DIR__.'/panorama-thumbnails.php';

function storageBytes(int $n): string {
    if($n>=1073741824)return number_format($n/1073741824,2,',',' ').' ГБ';
    if($n>=1048576)return number_format($n/1048576,2,',',' ').' МБ';
    return number_format($n/1024,1,',',' ').' КБ';
}
function storageRows(PDO $db,string $table): array {
    $q=$db->prepare("SELECT 1 FROM sqlite_master WHERE type='table' AND name=?");
    $q->execute([$table]); if(!$q->fetchColumn())return [];
    return $db->query('SELECT * FROM "'.$table.'"')->fetchAll();
}
function storageUrl($value): ?string {
    if(!is_string($value)||!preg_match('~^/uploads/[a-zA-Z0-9_./-]+$~D',$value)||in_array('..',explode('/',$value),true))return null;
    return $value;
}
function storageRefs($value,callable $add,string $owner,string $kind): void {
    if(is_array($value)){foreach($value as $key=>$v)storageRefs($v,$add,$owner,stripos((string)$key,'depth')!==false?'Карты глубины':$kind);return;}
    if($url=storageUrl($value))$add($url,$owner,$kind);
}
function storageInventory(PDO $db): array {
    $refs=[];$tiles=[];$panos=[];$warnings=[];
    $add=function($url,string $owner,string $kind)use(&$refs){
        if(!($url=storageUrl($url)))return;
        $refs[$url]['owners'][$owner]=true;
        $refs[$url]['kinds'][$kind]=true;
    };
    $panoNames=[];$tourNames=[];$sceneNames=[];$objectNames=[];$cylinderNames=[];
    foreach(storageRows($db,'panoramas') as $p){
        $id=(int)$p['id'];$owner='Панорама #'.$id.' — '.$p['title'];$panoNames[$id]=$owner;
        $image=storageUrl($p['image']);$panos[$id]=['id'=>$id,'title'=>$p['title'],'owner'=>$owner,'image'=>$image,'projection'=>$p['projection'],'stereo'=>$p['stereo'],'published'=>(int)$p['published'],'width'=>0,'height'=>0,'original'=>0,'tiles'=>0,'other'=>0,'total'=>0,'files'=>0];
        $add($image,$owner,'Оригиналы панорам');$add($p['preview']??null,$owner,'Миниатюры');
        if($image){
            foreach(['thumb','card'] as $k){$path=panoramaThumbnailPath($image,$k);if($path&&is_file($path))$add('/uploads/'.basename($path),$owner,'Миниатюры');}
            if(preg_match('~^/uploads/([a-f0-9]{20})\\.(jpg|jpeg|png|webp)$~iD',$image,$m))$tiles[$m[1]][$owner]=true;
        }
        storageRefs(json_decode($p['effects']??'{}',true),$add,$owner,'Эффекты');
    }
    foreach(storageRows($db,'tours') as $t){$owner='Экскурсия #'.$t['id'].' — '.$t['title'];$tourNames[$t['id']]=$owner;$add($t['cover']??null,$owner,'Обложки');}
    foreach(storageRows($db,'tour_scenes') as $s){$owner=($tourNames[$s['tour_id']]??'Экскурсия #'.$s['tour_id']).' / сцена #'.$s['id'];$sceneNames[$s['id']]=$owner;$add($s['scene_audio']??null,$owner,'Аудиогиды');storageRefs(json_decode($s['guided_points']??'[]',true),$add,$owner,'Аудиогиды');}
    foreach(storageRows($db,'hotspots') as $h){$owner=($sceneNames[$h['scene_id']]??'Сцена #'.$h['scene_id']).' / точка #'.$h['id'];$add($h['content']??null,$owner,'Файлы точек');$add($h['depth_map']??null,$owner,'Карты глубины');}
    foreach(storageRows($db,'music_tracks') as $m)$add($m['file_path'],'Музыка #'.$m['id'].' — '.$m['title'],'Музыка');
    foreach(storageRows($db,'panorama_3d_objects') as $o)$add($o['file_url'],($panoNames[$o['panorama_id']]??'Панорама #'.$o['panorama_id']).' / 3D: '.$o['name'],'3D-модели');
    foreach(storageRows($db,'objects360') as $o){$owner='Объект 360 #'.$o['id'].' — '.$o['title'];$objectNames[$o['id']]=$owner;$add($o['environment_path']??null,$owner,'Объекты 360');}
    foreach(storageRows($db,'object360_cylinders') as $o)$cylinderNames[$o['id']]=$objectNames[$o['scene_id']]??'Объект 360 #'.$o['scene_id'];
    foreach(['object360_views'=>'object_id','object360_cylinder_views'=>'cylinder_id'] as $table=>$key)foreach(storageRows($db,$table) as $o){
        $owner=($key==='object_id'?$objectNames[$o[$key]]??null:$cylinderNames[$o[$key]]??null)??'Объект 360';
        $add($o['image_path'],$owner,'Объекты 360');$add($o['depth_path'],$owner,'Карты глубины');
    }
    $apps=[];foreach(storageRows($db,'app_downloads') as $a)$apps[$a['filename']]='Приложение '.$a['platform'];
    $files=[];$summary=[];$seen=[];$ownerTotals=[];$total=0;$count=0;
    $roots=['uploads'=>UPLOAD_DIR,'tiles'=>__DIR__.'/../public/tiles','data'=>dirname(DB_PATH)];
    foreach($roots as $root=>$dir){
        if(!is_dir($dir)||is_link($dir))continue;
        try{
            $iter=new RecursiveIteratorIterator(new RecursiveDirectoryIterator($dir,FilesystemIterator::SKIP_DOTS),RecursiveIteratorIterator::LEAVES_ONLY,RecursiveIteratorIterator::CATCH_GET_CHILD);
            foreach($iter as $entry){
                if(!$entry->isFile()||$entry->isLink()||$entry->getFilename()==='.gitkeep')continue;
                $path=$entry->getPathname();$relative=str_replace(DIRECTORY_SEPARATOR,'/',substr($path,strlen($dir)+1));$key='/'.$root.'/'.$relative;
                $real=$entry->getRealPath();if(!$real||isset($seen[$real]))continue;$seen[$real]=true;
                $bytes=$entry->getSize();$ext=strtolower(pathinfo($relative,PATHINFO_EXTENSION));$owners=[];$kind='Прочие файлы';
                if($root==='tiles'){$owners=array_keys($tiles[explode('/',$relative)[0]]??[]);$kind='Тайлы';}
                elseif($root==='data'){
                    $kind=str_starts_with($relative,'applications/')?'APK':(str_starts_with($relative,basename(DB_PATH))?'База данных':'Другие данные');
                    if($kind==='APK'&&isset($apps[basename($relative)]))$owners=[$apps[basename($relative)]];
                }else{
                    $owners=array_keys($refs[$key]['owners']??[]);
                    $kinds=array_keys($refs[$key]['kinds']??[]);
                    $kind=in_array('Оригиналы панорам',$kinds,true)?'Оригиналы панорам':($kinds[0]??'Прочие загрузки');
                    if(!$kinds){
                        if(preg_match('/-(thumb|card)\\.webp$/D',$relative))$kind='Миниатюры';
                        elseif(in_array($ext,['mp3','wav','ogg','m4a','aac'],true))$kind='Аудиофайлы';
                        elseif(in_array($ext,['glb','stl','gltf'],true))$kind='3D-модели';
                        elseif(str_starts_with($relative,'objects360/'))$kind='Объекты 360';
                        elseif(stripos($relative,'depth')!==false)$kind='Карты глубины';
                        elseif(in_array($ext,['jpg','jpeg','png','webp','gif'],true))$kind='Другие изображения';
                    }
                }
                $w=0;$h=0;
                if($root!=='tiles'&&in_array($ext,['jpg','jpeg','png','webp','gif','avif','bmp'],true)){$size=@getimagesize($path);if($size){$w=(int)$size[0];$h=(int)$size[1];}}
                $total+=$bytes;$count++;
                $summary[$kind]['bytes']=($summary[$kind]['bytes']??0)+$bytes;$summary[$kind]['count']=($summary[$kind]['count']??0)+1;
                // Aggregate tile sets; do not send thousands of individual tile rows to the browser.
                $group=$root==='tiles'?'/tiles/'.explode('/',$relative)[0].'/':$key;
                if(!isset($files[$group]))$files[$group]=['path'=>$group,'kind'=>$kind,'owners'=>$owners,'bytes'=>0,'count'=>0,'width'=>$w,'height'=>$h,'format'=>$root==='tiles'?'tiles':$ext,'modified'=>0,'status'=>$owners?'Связан':($root==='data'&&$kind!=='APK'?'Системный':'Нет найденной связи')];
                $files[$group]['bytes']+=$bytes;$files[$group]['count']++;$files[$group]['modified']=max($files[$group]['modified'],$entry->getMTime());
                foreach($owners as $owner){
                    $ownerTotals[$owner]['bytes']=($ownerTotals[$owner]['bytes']??0)+$bytes;$ownerTotals[$owner]['count']=($ownerTotals[$owner]['count']??0)+1;
                    if(preg_match('/^Панорама #(\d+) — /u',$owner,$m)&&isset($panos[(int)$m[1]])){
                        $p=&$panos[(int)$m[1]];
                        // Each physical file is counted once per panorama, even if referenced through multiple roles.
                        if(!isset($p['_seen'][$group])||$root==='tiles'){
                            $p['_seen'][$group]=true;$p['total']+=$bytes;$p['files']++;
                            if($p['image']===$key){$p['original']+=$bytes;$p['width']=$w;$p['height']=$h;}
                            elseif($root==='tiles')$p['tiles']+=$bytes;else $p['other']+=$bytes;
                        }unset($p);
                    }
                }
            }
        }catch(Throwable $e){$warnings[]='Не удалось полностью прочитать каталог '.$root;error_log('MiniVR storage: '.$e->getMessage());}
    }
    foreach($panos as &$p)unset($p['_seen']);unset($p);
    uasort($summary,fn($a,$b)=>$b['bytes']<=>$a['bytes']);
    return ['total'=>$total,'count'=>$count,'summary'=>$summary,'panoramas'=>array_values($panos),'files'=>array_values($files),'owners'=>$ownerTotals,'warnings'=>$warnings,'free'=>@disk_free_space(dirname(DB_PATH)),'capacity'=>@disk_total_space(dirname(DB_PATH))];
}

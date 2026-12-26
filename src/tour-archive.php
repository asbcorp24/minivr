<?php
declare(strict_types=1);
require_once __DIR__.'/gallery-save.php';
require_once __DIR__.'/tour-categories.php';

const TOUR_ARCHIVE_LIMIT=8589934592; // 8 GiB uncompressed
const TOUR_ARCHIVE_FILE_LIMIT=536870912;
function taRows(PDO $db,string $sql,array $args=[]):array{
    $q=$db->prepare($sql);$q->execute($args);return $q->fetchAll(PDO::FETCH_ASSOC);
}
function taJson($v):string{return json_encode($v,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR);}
function taColumns():array{return [
    'tours'=>['title','description','cover','published'],
    'panoramas'=>['title','description','image','preview','published','projection','stereo','effects'],
    'tour_scenes'=>['title','sort_order','guided_points','camera_keyframes','scene_audio','duration_seconds','start_yaw','start_pitch','start_fov','geo_lat','geo_lng'],
    'hotspots'=>['label','yaw','pitch','type','content','image_stereo','depth_map'],
    'panorama_3d_objects'=>['name','file_url','format','settings','sort_order'],
    'music_tracks'=>['title','artist','file_path','sort_order','is_active']
];}
function taPick(array $r,string $table):array{return array_intersect_key($r,array_flip(taColumns()[$table]));}
function taInsert(PDO $db,string $table,array $row,array $extra=[]):int{
    $row=array_merge(taPick($row,$table),$extra);
    $q=$db->prepare('INSERT INTO '.$table.'('.implode(',',array_keys($row)).') VALUES('.implode(',',array_fill(0,count($row),'?')).')');
    $q->execute(array_values($row));return (int)$db->lastInsertId();
}
function taEnsureTables(PDO $db):void{
    tourCategoryEnsureSchema($db);
    if($db->getAttribute(PDO::ATTR_DRIVER_NAME)!=='sqlite')return;
    $db->exec("CREATE TABLE IF NOT EXISTS panorama_3d_objects(id INTEGER PRIMARY KEY AUTOINCREMENT,panorama_id INTEGER NOT NULL,name TEXT NOT NULL,file_url TEXT NOT NULL,format TEXT NOT NULL,settings TEXT NOT NULL DEFAULT '{}',sort_order INTEGER NOT NULL DEFAULT 0,created_at TEXT DEFAULT CURRENT_TIMESTAMP)");
    $db->exec("CREATE TABLE IF NOT EXISTS music_tracks(id INTEGER PRIMARY KEY AUTOINCREMENT,title TEXT NOT NULL,artist TEXT NOT NULL DEFAULT '',file_path TEXT NOT NULL,sort_order INTEGER NOT NULL DEFAULT 0,is_active INTEGER NOT NULL DEFAULT 1,created_at TEXT DEFAULT CURRENT_TIMESTAMP)");
}
function taMediaExt(string $path):string{
    $ext=strtolower(pathinfo($path,PATHINFO_EXTENSION));
    if(!in_array($ext,['jpg','jpeg','png','webp','mp3','ogg','wav','m4a','aac','glb','stl'],true))throw new RuntimeException('Неподдерживаемый тип ресурса: '.$ext);
    return $ext;
}
function taLocalPath(string $path,string $root):string{
    if(!preg_match('~^/uploads/(?:[a-zA-Z0-9_-]+/)*[a-zA-Z0-9_.-]+$~D',$path))throw new RuntimeException('Недопустимый путь ресурса.');
    $base=realpath($root.'/uploads');$real=realpath($root.$path);
    if(!$base||!$real||!str_starts_with($real,$base.DIRECTORY_SEPARATOR)||!is_file($real)||is_link($root.$path))throw new RuntimeException('Ресурс отсутствует: '.$path);
    return $real;
}
/** Visit only exact local upload URLs, including nested effect JSON and guided audio. */
function taWalk($value,callable $rewrite){
    if(is_array($value)){foreach($value as $k=>$v)$value[$k]=taWalk($v,$rewrite);return $value;}
    if(!is_string($value))return $value;
    if(str_starts_with($value,'/uploads/'))return $rewrite($value);
    return $value;
}
function taTransform(array $row,callable $rewrite):array{
    foreach($row as $key=>$value){
        if(in_array($key,['effects','guided_points','camera_keyframes','settings'],true)&&is_string($value)&&$value!==''){
            $row[$key]=taJson(taWalk(json_decode($value,true,512,JSON_THROW_ON_ERROR),$rewrite));
        }elseif(in_array($key,['image','preview','cover','scene_audio','file_url','file_path','depth_map','description_audio'],true)||($key==='content'&&($row['type']??'')==='image')){
            $row[$key]=taWalk($value,$rewrite);
        }
    }
    return $row;
}
function taExport(PDO $db,int $id,string $root,string $dest):void{
    taEnsureTables($db);
    $tour=taRows($db,'SELECT * FROM tours WHERE id=?',[$id])[0]??null;
    if(!$tour)throw new RuntimeException('Экскурсия не найдена.');
    $scenes=taRows($db,'SELECT * FROM tour_scenes WHERE tour_id=? ORDER BY sort_order,id',[$id]);
    $panos=[];$objects=[];$hotspots=[];$music=[];
    foreach($scenes as $scene){
        $pid=(int)$scene['panorama_id'];
        if(!isset($panos[$pid])){
            $p=taRows($db,'SELECT * FROM panoramas WHERE id=?',[$pid])[0]??null;
            if(!$p)throw new RuntimeException('Панорама сцены не найдена.');
            $row=taPick($p,'panoramas')+['id'=>$pid];
            $row['tags']=array_column(taRows($db,'SELECT t.name FROM panorama_tags t JOIN panorama_tag_map m ON m.tag_id=t.id WHERE m.panorama_id=?',[$pid]),'name');
            foreach(['audio_description','description_audio'] as $k)if(isset($p[$k]))$row[$k]=$p[$k];
            $panos[$pid]=$row;
            foreach(taRows($db,'SELECT * FROM panorama_3d_objects WHERE panorama_id=? ORDER BY sort_order,id',[$pid]) as $o)$objects[]=taPick($o,'panorama_3d_objects')+['panorama_id'=>$pid];
            $fx=json_decode($p['effects']??'{}',true,512,JSON_THROW_ON_ERROR);$mid=(int)($fx['musicTrackId']??0);
            if($mid&&!isset($music[$mid])){
                $m=taRows($db,'SELECT * FROM music_tracks WHERE id=?',[$mid])[0]??null;
                if(!$m)throw new RuntimeException('Музыкальный трек не найден.');
                $music[$mid]=taPick($m,'music_tracks')+['id'=>$mid];
            }
        }
        foreach(taRows($db,'SELECT * FROM hotspots WHERE scene_id=? ORDER BY id',[(int)$scene['id']]) as $h)$hotspots[]=taPick($h,'hotspots')+['scene_id'=>(int)$h['scene_id'],'target_scene_id'=>(int)($h['target_scene_id']??0)];
    }
    $sceneIds=array_map('intval',array_column($scenes,'id'));
    foreach($hotspots as $h)if($h['target_scene_id']&&!in_array($h['target_scene_id'],$sceneIds,true))throw new RuntimeException('Переход ведёт за пределы экскурсии.');
    $category=null;if(!empty($tour['category_id'])){$category=taRows($db,'SELECT title,slug,description,cover FROM tour_categories WHERE id=?',[(int)$tour['category_id']])[0]??null;}
    $manifest=['format'=>'minivr-tour','version'=>1,'tour'=>taPick($tour,'tours')+['start_scene_id'=>(int)($tour['start_scene_id']??0)],'category'=>$category,
        'panoramas'=>array_values($panos),'scenes'=>array_map(static fn($s)=>taPick($s,'tour_scenes')+['id'=>(int)$s['id'],'panorama_id'=>(int)$s['panorama_id']],$scenes),
        'hotspots'=>$hotspots,'objects'=>$objects,'music'=>array_values($music)];
    $zip=new ZipArchive();if($zip->open($dest,ZipArchive::CREATE|ZipArchive::OVERWRITE)!==true)throw new RuntimeException('Не удалось создать ZIP.');
    $files=[];$hashes=[];$total=0;
    try{
        $rewrite=function(string $url)use($zip,$root,&$files,&$hashes,&$total):string{
            if(isset($files[$url]))return $url;
            $path=taLocalPath($url,$root);$ext=taMediaExt($url);$size=filesize($path);
            if(!$size||$size>TOUR_ARCHIVE_FILE_LIMIT)throw new RuntimeException('Недопустимый размер ресурса: '.$url);
            $hash=hash_file('sha256',$path);$entry='media/'.$hash.'.'.$ext;
            if(!isset($hashes[$entry])){
                $total+=$size;if($total>TOUR_ARCHIVE_LIMIT||count($hashes)>=20000)throw new RuntimeException('Архив слишком большой.');
                if(!$zip->addFile($path,$entry)||!$zip->setCompressionName($entry,ZipArchive::CM_STORE))throw new RuntimeException('Ошибка записи ZIP.');
                $hashes[$entry]=true;
            }
            $files[$url]=['entry'=>$entry,'sha256'=>$hash,'size'=>$size];return $url;
        };
        $manifest['tour']=taTransform($manifest['tour'],$rewrite);
        if(is_array($manifest['category']))$manifest['category']=taTransform($manifest['category'],$rewrite);
        foreach(['panoramas','scenes','hotspots','objects','music'] as $key)foreach($manifest[$key] as &$row)$row=taTransform($row,$rewrite);
        unset($row);
        $manifest['files']=$files;
        $json=taJson($manifest);if(strlen($json)>16777216||!$zip->addFromString('manifest.json',$json))throw new RuntimeException('Манифест слишком большой.');
        if(!$zip->close())throw new RuntimeException('Не удалось завершить архив.');
    }catch(Throwable $e){try{$zip->close();}catch(Throwable $ignored){}@unlink($dest);throw $e;}
}
function taValidateMedia(string $file,string $ext):void{
    if(in_array($ext,['jpg','jpeg','png','webp'],true)){
        $meta=@getimagesize($file);$expected=['jpg'=>IMAGETYPE_JPEG,'jpeg'=>IMAGETYPE_JPEG,'png'=>IMAGETYPE_PNG,'webp'=>IMAGETYPE_WEBP];
        if(!$meta||$meta[2]!==$expected[$ext])throw new RuntimeException('Неверный формат изображения.');
    }elseif($ext==='glb'){
        if(file_get_contents($file,false,null,0,4)!=='glTF')throw new RuntimeException('Неверный GLB.');
    }elseif($ext==='stl'){
        // STL is served as an inert model, never executable.
        if(filesize($file)<15)throw new RuntimeException('Неверный STL.');
    }else{
        $mime=(new finfo(FILEINFO_MIME_TYPE))->file($file);
        if(!str_starts_with((string)$mime,'audio/')&&!in_array($mime,['application/ogg','video/mp4'],true))throw new RuntimeException('Неверный аудиофайл.');
    }
}
function taImport(PDO $db,string $archive,string $root):int{
    taEnsureTables($db);
    $zip=new ZipArchive();if($zip->open($archive,ZipArchive::RDONLY)!==true)throw new RuntimeException('Не удалось открыть ZIP.');
    $created=[];$mapping=[];
    try{
        if($zip->numFiles>20001)throw new RuntimeException('Слишком много файлов.');
        $entries=[];$total=0;
        for($i=0;$i<$zip->numFiles;$i++){
            $st=$zip->statIndex($i);$name=$st['name'];$size=$st['size'];
            if(isset($entries[$name])||($name!=='manifest.json'&&!preg_match('~^media/[a-f0-9]{64}\\.(jpg|jpeg|png|webp|mp3|ogg|wav|m4a|aac|glb|stl)$~D',$name)))throw new RuntimeException('Недопустимый элемент ZIP.');
            if($size<1||$size>($name==='manifest.json'?16777216:TOUR_ARCHIVE_FILE_LIMIT))throw new RuntimeException('Недопустимый размер файла.');
            $total+=$size;if($total>TOUR_ARCHIVE_LIMIT)throw new RuntimeException('Архив превышает лимит.');
            $entries[$name]=$size;
        }
        if(!isset($entries['manifest.json']))throw new RuntimeException('Манифест отсутствует.');
        $m=json_decode($zip->getFromName('manifest.json'),true,512,JSON_THROW_ON_ERROR);
        if(!is_array($m)||($m['format']??null)!=='minivr-tour'||($m['version']??null)!==1||!is_array($m['tour']??null)||!is_array($m['files']??null))throw new RuntimeException('Неподдерживаемый архив MiniVR.');
        foreach(['panoramas','scenes','hotspots','objects','music'] as $key)if(!is_array($m[$key]??null)||!array_is_list($m[$key])||count($m[$key])>20000)throw new RuntimeException('Неверная структура архива.');
        // Extract only declared media, never archive-supplied paths. No executable extensions.
        foreach($m['files'] as $url=>$f){
            if(!is_string($url)||!preg_match('~^/uploads/(?:[a-zA-Z0-9_-]+/)*[a-zA-Z0-9_.-]+$~D',$url)||!is_array($f))throw new RuntimeException('Неверный ресурс.');
            $ext=taMediaExt($url);$hash=$f['sha256']??'';
            if(!is_string($hash)||!preg_match('/^[a-f0-9]{64}$/D',$hash))throw new RuntimeException('Неверная контрольная сумма.');
            $entry='media/'.$hash.'.'.$ext;
            if(($f['entry']??null)!==$entry||!isset($entries[$entry])||$entries[$entry]!==($f['size']??null))throw new RuntimeException('Ресурс отсутствует или повреждён.');
            // Distinct original URLs stay distinct on import, avoiding shared deletion semantics.
            $sub=str_starts_with($url,'/uploads/depth/')?'depth':(str_starts_with($url,'/uploads/guided-audio/')?'guided-audio':(str_starts_with($url,'/uploads/objects/')?'objects':(str_starts_with($url,'/uploads/music/')?'music':'')));
            $dir=$root.'/uploads'.($sub?'/'.$sub:'');
            if(!is_dir($dir)&&!mkdir($dir,0755,true)&&!is_dir($dir))throw new RuntimeException('Не удалось создать каталог.');
            if(is_link($dir)||is_link($root.'/uploads'))throw new RuntimeException('Недопустимый каталог.');
            $name=bin2hex(random_bytes($sub?16:10)).'.'.$ext;$dest=$dir.'/'.$name;
            $out=fopen($dest,'xb');if(!$out)throw new RuntimeException('Ошибка записи ресурса.');
            $created[]=$dest;$in=$zip->getStream($entry);
            if(!$in){fclose($out);throw new RuntimeException('Ошибка чтения ZIP.');}
            try{$bytes=stream_copy_to_stream($in,$out,$entries[$entry]+1);}finally{fclose($in);fclose($out);}
            if($bytes!==$entries[$entry]||hash_file('sha256',$dest)!==$hash)throw new RuntimeException('Контрольная сумма не совпадает.');
            taValidateMedia($dest,$ext);
            $mapping[$url]='/uploads/'.($sub?$sub.'/':'').$name;
        }
        $rewrite=static function(string $url)use($mapping):string{if(!isset($mapping[$url]))throw new RuntimeException('Ресурс отсутствует в архиве: '.$url);return $mapping[$url];};
        $db->beginTransaction();
        $music=[];$panos=[];$scenes=[];
        foreach($m['music'] as $r){
            $old=(int)($r['id']??0);if(!$old||isset($music[$old]))throw new RuntimeException('Повтор ID музыки.');
            $music[$old]=taInsert($db,'music_tracks',taTransform($r,$rewrite));
        }
        foreach($m['panoramas'] as $r){
            $old=(int)($r['id']??0);if(!$old||isset($panos[$old]))throw new RuntimeException('Повтор ID панорамы.');
            $r=taTransform($r,$rewrite);
            if(!is_string($r['image']??null)||!in_array($r['image'],$mapping,true))throw new RuntimeException('Оригинал панорамы отсутствует.');
            $fx=json_decode($r['effects']??'{}',true,512,JSON_THROW_ON_ERROR);
            if(!is_array($fx))throw new RuntimeException('Неверные эффекты.');
            // Older archives may omit this option; absence must mean disabled.
            $fx['parallaxMicroMotion']=($fx['parallaxMicroMotion']??false)===true;
            if(!empty($fx['musicTrackId']))$fx['musicTrackId']=$music[(int)$fx['musicTrackId']]??0;
            $r['effects']=taJson($fx);$r['preview']=$r['preview']?:$r['image'];
            $pid=taInsert($db,'panoramas',$r,['slug'=>'import-'.bin2hex(random_bytes(12))]);
            $panos[$old]=$pid;
            if(!empty($r['tags']))galleryReplaceTags($db,$pid,$r['tags']);
            // Optional legacy narration columns are copied only when present.
            $columns=$db->getAttribute(PDO::ATTR_DRIVER_NAME)==='mysql'?array_column(taRows($db,'SHOW COLUMNS FROM panoramas'),'Field'):array_column(taRows($db,'PRAGMA table_info(panoramas)'),'name');
            foreach(['audio_description','description_audio'] as $k)if(array_key_exists($k,$r)&&in_array($k,$columns,true))$db->prepare('UPDATE panoramas SET '.$k.'=? WHERE id=?')->execute([$r[$k],$pid]);
        }
        $categoryId=null;
        if(is_array($m['category']??null)){
            $category=taTransform($m['category'],$rewrite);$categorySlug=(string)($category['slug']??'');
            if($categorySlug!==''){
                $find=$db->prepare('SELECT id FROM tour_categories WHERE slug=?');$find->execute([$categorySlug]);$categoryId=(int)($find->fetchColumn()?:0);
            }
            if(!$categoryId){
                $categoryTitle=trim((string)($category['title']??''));
                if($categoryTitle==='')throw new RuntimeException('Название направления в архиве отсутствует.');
                $slug=$categorySlug!==''?$categorySlug:tourCategorySlug($categoryTitle);
                $exists=$db->prepare('SELECT 1 FROM tour_categories WHERE slug=?');$exists->execute([$slug]);
                if($exists->fetchColumn())$slug.='-'.bin2hex(random_bytes(3));
                $create=$db->prepare('INSERT INTO tour_categories(title,slug,description,cover,published,sort_order) VALUES(?,?,?,?,1,0)');
                $create->execute([$categoryTitle,$slug,(string)($category['description']??''),$category['cover']??null]);$categoryId=(int)$db->lastInsertId();
            }
        }
        $tid=taInsert($db,'tours',taTransform($m['tour'],$rewrite),['slug'=>'import-'.bin2hex(random_bytes(12)),'published'=>0,'category_id'=>$categoryId]);
        foreach($m['scenes'] as $r){
            $old=(int)($r['id']??0);$pid=$panos[(int)($r['panorama_id']??0)]??0;
            if(!$old||isset($scenes[$old])||!$pid)throw new RuntimeException('Неверная связь сцены.');
            $scenes[$old]=taInsert($db,'tour_scenes',taTransform($r,$rewrite),['tour_id'=>$tid,'panorama_id'=>$pid]);
        }
        foreach($m['hotspots'] as $r){
            $sid=$scenes[(int)($r['scene_id']??0)]??0;$target=(int)($r['target_scene_id']??0);
            if(!$sid||($target&&!isset($scenes[$target])))throw new RuntimeException('Неверный переход.');
            taInsert($db,'hotspots',taTransform($r,$rewrite),['scene_id'=>$sid,'target_scene_id'=>$target?$scenes[$target]:null]);
        }
        foreach($m['objects'] as $r){
            $pid=$panos[(int)($r['panorama_id']??0)]??0;if(!$pid)throw new RuntimeException('Неверная связь 3D-модели.');
            taInsert($db,'panorama_3d_objects',taTransform($r,$rewrite),['panorama_id'=>$pid]);
        }
        $start=(int)($m['tour']['start_scene_id']??0);
        if($start&&!isset($scenes[$start]))throw new RuntimeException('Стартовая сцена отсутствует.');
        $db->prepare('UPDATE tours SET start_scene_id=? WHERE id=?')->execute([$start?$scenes[$start]:null,$tid]);
        $db->commit();return $tid;
    }catch(Throwable $e){
        if($db->inTransaction())$db->rollBack();
        foreach($created as $file)@unlink($file);
        throw $e;
    }finally{$zip->close();}
}

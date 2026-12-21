<?php
declare(strict_types=1);

/** Normalize untrusted list parameters and query only the requested page. */
function adminPanoramaPage(PDO $db,array $input):array {
    $str=static fn($key,$default='')=>is_scalar($input[$key]??null)?trim((string)$input[$key]):$default;
    $q=substr($str('q'),0,300);
    $published=$str('published');
    if(!in_array($published,['0','1'],true))$published='';
    $projection=$str('projection');
    if(!in_array($projection,['360','180','flat'],true))$projection='';
    $stereo=$str('stereo');
    if(!in_array($stereo,['mono','sbs','tb'],true))$stereo='';
    $tag=max(0,(int)$str('tag'));
    $tourRaw=$str('tour');$tour=$tourRaw===''?'':(string)max(0,(int)$tourRaw);
    $limit=(int)$str('limit','25');if(!in_array($limit,[10,25,50,100],true))$limit=25;
    $sorts=['new'=>'p.id DESC','old'=>'p.id ASC','name'=>'p.title COLLATE NOCASE ASC,p.id ASC','name_desc'=>'p.title COLLATE NOCASE DESC,p.id DESC','published'=>'p.published DESC,p.id DESC','projection'=>'p.projection ASC,p.id DESC','resolution_asc'=>'minivr_pixels(p.image) IS NULL,minivr_pixels(p.image) ASC,p.id ASC','resolution_desc'=>'minivr_pixels(p.image) IS NULL,minivr_pixels(p.image) DESC,p.id DESC','width_asc'=>'minivr_width(p.image) IS NULL,minivr_width(p.image) ASC,p.id ASC','width_desc'=>'minivr_width(p.image) IS NULL,minivr_width(p.image) DESC,p.id DESC','bytes_asc'=>'minivr_bytes(p.image) IS NULL,minivr_bytes(p.image) ASC,p.id ASC','bytes_desc'=>'minivr_bytes(p.image) IS NULL,minivr_bytes(p.image) DESC,p.id DESC'];
    $sort=$str('sort','new');if(!isset($sorts[$sort]))$sort='new';
    // SQLite NOCASE is ASCII-only. Register a UTF-8 fold when the host supports it,
    // with a Cyrillic fallback that does not require mbstring.
    $fold=static function($s):string{
        $s=(string)$s;
        if(function_exists('mb_strtolower'))return mb_strtolower($s,'UTF-8');
        return strtolower(strtr($s,array_combine(preg_split('//u','АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ',-1,PREG_SPLIT_NO_EMPTY),preg_split('//u','абвгдеёжзийклмнопрстуфхцчшщъыьэюя',-1,PREG_SPLIT_NO_EMPTY))));
    };
    $mysql=$db->getAttribute(PDO::ATTR_DRIVER_NAME)==='mysql';
    if(!$mysql)$db->sqliteCreateFunction('minivr_fold',$fold,1);
    $cache=[];
    $info=static function($url)use(&$cache):array{
        $url=(string)$url;
        if(array_key_exists($url,$cache))return $cache[$url];
        $out=['width'=>null,'pixels'=>null,'bytes'=>null];
        if(defined('UPLOAD_DIR')&&preg_match('~^/uploads/([a-zA-Z0-9_-]+\\.(?:jpg|jpeg|png|webp))$~iD',$url,$m)){
            $file=UPLOAD_DIR.'/'.$m[1];
            if(is_file($file)&&!is_link($file)){
                $size=@getimagesize($file);$bytes=@filesize($file);
                if($size&&$size[0]>0&&$size[1]>0){$out['width']=(int)$size[0];$out['pixels']=(int)$size[0]*(int)$size[1];}
                if($bytes!==false)$out['bytes']=$bytes;
            }
        }
        return $cache[$url]=$out;
    };
    if(!$mysql)foreach(['pixels','width','bytes'] as $field)$db->sqliteCreateFunction('minivr_'.$field,static fn($url)=>$info($url)[$field],1);
    $sorts['name']='minivr_fold(p.title) ASC,p.id ASC';$sorts['name_desc']='minivr_fold(p.title) DESC,p.id DESC';
    if($mysql){$sorts['name']='LOWER(p.title) COLLATE utf8mb4_unicode_ci ASC,p.id ASC';$sorts['name_desc']='LOWER(p.title) COLLATE utf8mb4_unicode_ci DESC,p.id DESC';}
    $fileSort=$mysql&&preg_match('/^(resolution|width|bytes)_(asc|desc)$/D',$sort,$sortParts);
    $where=[];$args=[];
    if($q!==''){
        $where[]="(instr(minivr_fold(p.title),?)>0 OR instr(minivr_fold(p.slug),?)>0 OR instr(minivr_fold(COALESCE(p.description,'')),?)>0 OR EXISTS(SELECT 1 FROM panorama_tag_map m JOIN panorama_tags t ON t.id=m.tag_id WHERE m.panorama_id=p.id AND instr(minivr_fold(t.name),?)>0))";
        if($mysql)$where[array_key_last($where)]=str_replace('minivr_fold(', 'LOWER(', $where[array_key_last($where)]);
        $needle=$fold($q);$args=array_merge($args,array_fill(0,4,$needle));
    }
    foreach(['published'=>$published,'projection'=>$projection,'stereo'=>$stereo] as $col=>$value)if($value!==''){$where[]='p.'.$col.'=?';$args[]=$col==='published'?(int)$value:$value;}
    if($tag){$where[]='EXISTS(SELECT 1 FROM panorama_tag_map m WHERE m.panorama_id=p.id AND m.tag_id=?)';$args[]=$tag;}
    if($tour!==''){
        if($tour==='0')$where[]='NOT EXISTS(SELECT 1 FROM tour_scenes ts WHERE ts.panorama_id=p.id)';
        else{$where[]='EXISTS(SELECT 1 FROM tour_scenes ts WHERE ts.panorama_id=p.id AND ts.tour_id=?)';$args[]=(int)$tour;}
    }
    $clause=$where?' WHERE '.implode(' AND ',$where):'';
    $stmt=$db->prepare('SELECT COUNT(*) FROM panoramas p'.$clause);$stmt->execute($args);$total=(int)$stmt->fetchColumn();
    $pages=max(1,(int)ceil($total/$limit));$page=min($pages,max(1,(int)$str('page','1')));$offset=($page-1)*$limit;
    $tagAggregate=$mysql?"GROUP_CONCAT(t.name SEPARATOR ', ')":"group_concat(t.name,', ')";
    $select="SELECT p.id,p.title,p.slug,p.image,p.published,p.projection,p.stereo,p.created_at,(SELECT $tagAggregate FROM panorama_tags t JOIN panorama_tag_map m ON m.tag_id=t.id WHERE m.panorama_id=p.id) AS tags FROM panoramas p".$clause;
    $stmt=$db->prepare($select.' ORDER BY '.($fileSort?'p.id ASC':$sorts[$sort]).($fileSort?'':' LIMIT '.(int)$limit.' OFFSET '.(int)$offset));
    $stmt->execute($args);
    $items=$stmt->fetchAll();
    if($fileSort){
        $field=$sortParts[1]==='resolution'?'pixels':$sortParts[1];$desc=$sortParts[2]==='desc';
        usort($items,static function($a,$b)use($info,$field,$desc){
            $x=$info($a['image'])[$field];$y=$info($b['image'])[$field];
            if($x===null||$y===null){if($x!==$y)return $x===null?1:-1;}
            elseif($x!==$y)return ($x<=>$y)*($desc?-1:1);
            return (int)$a['id']<=>(int)$b['id'];
        });
        $items=array_slice($items,$offset,$limit);
    }
    $tourOptions=$db->query('SELECT id,title FROM tours ORDER BY '.($mysql?'LOWER(title) COLLATE utf8mb4_unicode_ci':'minivr_fold(title)').',id')->fetchAll();
    $params=compact('q','published','projection','stereo','tag','tour','sort','limit','page');
    return ['items'=>$items,'total'=>$total,'pages'=>$pages,'page'=>$page,'limit'=>$limit,'offset'=>$offset,'params'=>$params,
        'tags'=>$db->query('SELECT id,name FROM panorama_tags ORDER BY '.($mysql?'LOWER(name) COLLATE utf8mb4_unicode_ci':'minivr_fold(name)').',id')->fetchAll(),
        'tours'=>$tourOptions,
        'all'=>(int)$db->query('SELECT COUNT(*) FROM panoramas')->fetchColumn(),
        'online'=>(int)$db->query('SELECT COUNT(*) FROM panoramas WHERE published=1')->fetchColumn()];
}
function adminPanoramaListUrl(array $params,array $changes=[]):string{
    $params=array_intersect_key(array_replace($params,$changes),array_flip(['q','published','projection','stereo','tag','tour','sort','limit','page']));
    return '/admin/?'.http_build_query($params,'','&',PHP_QUERY_RFC3986).'#panorama-list';
}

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
    $limit=(int)$str('limit','25');if(!in_array($limit,[10,25,50,100],true))$limit=25;
    $sorts=['new'=>'p.id DESC','old'=>'p.id ASC','name'=>'p.title COLLATE NOCASE ASC,p.id ASC','name_desc'=>'p.title COLLATE NOCASE DESC,p.id DESC','published'=>'p.published DESC,p.id DESC','projection'=>'p.projection ASC,p.id DESC'];
    $sort=$str('sort','new');if(!isset($sorts[$sort]))$sort='new';
    // SQLite NOCASE is ASCII-only. Register a UTF-8 fold when the host supports it,
    // with a Cyrillic fallback that does not require mbstring.
    $fold=static function($s):string{
        $s=(string)$s;
        if(function_exists('mb_strtolower'))return mb_strtolower($s,'UTF-8');
        return strtolower(strtr($s,array_combine(preg_split('//u','АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ',-1,PREG_SPLIT_NO_EMPTY),preg_split('//u','абвгдеёжзийклмнопрстуфхцчшщъыьэюя',-1,PREG_SPLIT_NO_EMPTY))));
    };
    $db->sqliteCreateFunction('minivr_fold',$fold,1);
    $sorts['name']='minivr_fold(p.title) ASC,p.id ASC';$sorts['name_desc']='minivr_fold(p.title) DESC,p.id DESC';
    $where=[];$args=[];
    if($q!==''){
        $where[]="(instr(minivr_fold(p.title),?)>0 OR instr(minivr_fold(p.slug),?)>0 OR instr(minivr_fold(COALESCE(p.description,'')),?)>0 OR EXISTS(SELECT 1 FROM panorama_tag_map m JOIN panorama_tags t ON t.id=m.tag_id WHERE m.panorama_id=p.id AND instr(minivr_fold(t.name),?)>0))";
        $needle=$fold($q);$args=array_merge($args,array_fill(0,4,$needle));
    }
    foreach(['published'=>$published,'projection'=>$projection,'stereo'=>$stereo] as $col=>$value)if($value!==''){$where[]='p.'.$col.'=?';$args[]=$col==='published'?(int)$value:$value;}
    if($tag){$where[]='EXISTS(SELECT 1 FROM panorama_tag_map m WHERE m.panorama_id=p.id AND m.tag_id=?)';$args[]=$tag;}
    $clause=$where?' WHERE '.implode(' AND ',$where):'';
    $stmt=$db->prepare('SELECT COUNT(*) FROM panoramas p'.$clause);$stmt->execute($args);$total=(int)$stmt->fetchColumn();
    $pages=max(1,(int)ceil($total/$limit));$page=min($pages,max(1,(int)$str('page','1')));$offset=($page-1)*$limit;
    $stmt=$db->prepare("SELECT p.id,p.title,p.slug,p.image,p.published,p.projection,p.stereo,p.created_at,(SELECT group_concat(t.name,', ') FROM panorama_tags t JOIN panorama_tag_map m ON m.tag_id=t.id WHERE m.panorama_id=p.id) AS tags FROM panoramas p".$clause.' ORDER BY '.$sorts[$sort].' LIMIT '.(int)$limit.' OFFSET '.(int)$offset);
    $stmt->execute($args);
    $params=compact('q','published','projection','stereo','tag','sort','limit','page');
    return ['items'=>$stmt->fetchAll(),'total'=>$total,'pages'=>$pages,'page'=>$page,'limit'=>$limit,'offset'=>$offset,'params'=>$params,
        'tags'=>$db->query('SELECT id,name FROM panorama_tags ORDER BY minivr_fold(name),id')->fetchAll(),
        'all'=>(int)$db->query('SELECT COUNT(*) FROM panoramas')->fetchColumn(),
        'online'=>(int)$db->query('SELECT COUNT(*) FROM panoramas WHERE published=1')->fetchColumn()];
}
function adminPanoramaListUrl(array $params,array $changes=[]):string{
    $params=array_intersect_key(array_replace($params,$changes),array_flip(['q','published','projection','stereo','tag','sort','limit','page']));
    return '/admin/?'.http_build_query($params,'','&',PHP_QUERY_RFC3986).'#panorama-list';
}

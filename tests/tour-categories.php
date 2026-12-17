<?php
declare(strict_types=1);
require_once __DIR__.'/../src/db.php';
require_once __DIR__.'/../src/tour-categories.php';
function tcTest(bool $ok,string $message):void{if(!$ok)throw new RuntimeException($message);}
$db=new PDO('sqlite::memory:',null,null,[PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC]);
dbInitializeSqlite($db);tourCategoryEnsureSchema($db);
$cols=array_column($db->query('PRAGMA table_info(tours)')->fetchAll(),'name');
tcTest(in_array('category_id',$cols,true),'Existing tours table gains nullable category_id');
tcTest((bool)preg_match('/^[a-z0-9-]+$/',tourCategorySlug('Педиатрия')),'Russian category slug is URL-safe');
$db->prepare('INSERT INTO tour_categories(title,slug,description,published,sort_order) VALUES(?,?,?,?,?)')->execute(['Педиатрия','pediatriya','Детская медицина',1,10]);
$categoryId=(int)$db->lastInsertId();
$db->exec("INSERT INTO tours(id,title,slug,description,published,category_id) VALUES(1,'Анатомия ребёнка','child-anatomy','',1,$categoryId),(2,'История','history','',1,NULL),(3,'Черновик','draft','',0,$categoryId)");
tcTest(tourCategoryValidId($db,(string)$categoryId)===$categoryId,'Validate existing category');
$rows=tourCategoryRows($db,true);
tcTest(count($rows)===1&&(int)$rows[0]['tour_count']===1,'Published category count excludes drafts');
$blocks=tourCategoryHomeBlocks($db,4);
tcTest(count($blocks)===2,'Home shows category and uncategorized block');
tcTest($blocks[0]['title']==='Педиатрия'&&count($blocks[0]['tours'])===1,'Tours grouped under their category');
tcTest($blocks[1]['id']===null&&$blocks[1]['title']==='Без направления','Unassigned tours remain visible');
echo "Tour categories OK\n";

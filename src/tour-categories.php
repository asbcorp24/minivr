<?php
declare(strict_types=1);

/** Create the category table and add the nullable tour relation on old installs. */
function tourCategoryEnsureSchema(PDO $db):void {
    static $ready=[];
    $key=spl_object_id($db);
    if(isset($ready[$key]))return;
    if(dbIsMysql($db)){
        $db->exec("CREATE TABLE IF NOT EXISTS tour_categories (
            id BIGINT PRIMARY KEY AUTO_INCREMENT,
            title VARCHAR(200) NOT NULL,
            slug VARCHAR(255) CHARACTER SET ascii COLLATE ascii_bin NOT NULL UNIQUE,
            description LONGTEXT,
            cover TEXT,
            published INT NOT NULL DEFAULT 1,
            sort_order INT NOT NULL DEFAULT 0,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            INDEX idx_tour_categories_order (published,sort_order,id)
        ) ENGINE=InnoDB ROW_FORMAT=DYNAMIC DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin");
        $cols=array_column($db->query('SHOW COLUMNS FROM tours')->fetchAll(PDO::FETCH_ASSOC),'Field');
        if(!in_array('category_id',$cols,true)){
            $db->exec('ALTER TABLE tours ADD COLUMN category_id BIGINT NULL, ADD INDEX idx_tours_category (category_id,published)');
        }
    }else{
        $db->exec("CREATE TABLE IF NOT EXISTS tour_categories (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title TEXT NOT NULL,
            slug TEXT NOT NULL UNIQUE,
            description TEXT NOT NULL DEFAULT '',
            cover TEXT,
            published INTEGER NOT NULL DEFAULT 1,
            sort_order INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
        )");
        $cols=array_column($db->query('PRAGMA table_info(tours)')->fetchAll(PDO::FETCH_ASSOC),'name');
        if(!in_array('category_id',$cols,true))$db->exec('ALTER TABLE tours ADD COLUMN category_id INTEGER DEFAULT NULL');
        $db->exec('CREATE INDEX IF NOT EXISTS idx_tours_category ON tours(category_id,published)');
        $db->exec('CREATE INDEX IF NOT EXISTS idx_tour_categories_order ON tour_categories(published,sort_order,id)');
    }
    $ready[$key]=true;
}
function tourCategorySlug(string $value):string {
    $value=trim($value);
    if(function_exists('iconv')){$ascii=@iconv('UTF-8','ASCII//TRANSLIT//IGNORE',$value);if(is_string($ascii))$value=$ascii;}
    $slug=strtolower(trim((string)preg_replace('/[^a-zA-Z0-9]+/','-',$value),'-'));
    return $slug!==''?$slug:'direction-'.bin2hex(random_bytes(4));
}
function tourCategoryValidId(PDO $db,mixed $value):?int {
    if($value===null||$value===''||$value===0||$value==='0')return null;
    $id=filter_var($value,FILTER_VALIDATE_INT,['options'=>['min_range'=>1]]);
    if($id===false)throw new InvalidArgumentException('Выберите корректное направление.');
    $q=$db->prepare('SELECT id FROM tour_categories WHERE id=?');$q->execute([$id]);
    if(!$q->fetchColumn())throw new InvalidArgumentException('Выбранное направление не найдено.');
    return (int)$id;
}
function tourCategoryRows(PDO $db,bool $publishedOnly=false):array {
    $where=$publishedOnly?'WHERE c.published=1':'';
    $sql='SELECT c.*,(SELECT COUNT(*) FROM tours t WHERE t.category_id=c.id'.($publishedOnly?' AND t.published=1':'').') AS tour_count FROM tour_categories c '.$where.' ORDER BY c.sort_order,c.title,c.id';
    return $db->query($sql)->fetchAll(PDO::FETCH_ASSOC);
}
/** Homepage blocks contain a few cards; the category landing page contains the full list. */
function tourCategoryHomeBlocks(PDO $db,int $previewLimit=4):array {
    $blocks=[];
    foreach(tourCategoryRows($db,true) as $category){
        if((int)$category['tour_count']<1)continue;
        $q=$db->prepare("SELECT t.id,t.title,t.description,t.cover,t.category_id,
            (SELECT COUNT(*) FROM tour_scenes s WHERE s.tour_id=t.id) scene_count,
            (SELECT COALESCE(p.preview,p.image) FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id ORDER BY s.sort_order,s.id LIMIT 1) fallback_cover
            FROM tours t WHERE t.published=1 AND t.category_id=? ORDER BY t.id DESC LIMIT ?");
        $q->bindValue(1,(int)$category['id'],PDO::PARAM_INT);$q->bindValue(2,max(1,min(12,$previewLimit)),PDO::PARAM_INT);$q->execute();
        $category['tours']=$q->fetchAll(PDO::FETCH_ASSOC);
        $blocks[]=$category;
    }
    $count=(int)$db->query('SELECT COUNT(*) FROM tours WHERE published=1 AND category_id IS NULL')->fetchColumn();
    if($count){
        $q=$db->prepare("SELECT t.id,t.title,t.description,t.cover,t.category_id,
            (SELECT COUNT(*) FROM tour_scenes s WHERE s.tour_id=t.id) scene_count,
            (SELECT COALESCE(p.preview,p.image) FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id ORDER BY s.sort_order,s.id LIMIT 1) fallback_cover
            FROM tours t WHERE t.published=1 AND t.category_id IS NULL ORDER BY t.id DESC LIMIT ?");
        $q->bindValue(1,max(1,min(12,$previewLimit)),PDO::PARAM_INT);$q->execute();
        $blocks[]=['id'=>null,'title'=>'Без направления','slug'=>'uncategorized','description'=>'Экскурсии, которым ещё не назначено направление.','cover'=>null,'tour_count'=>$count,'tours'=>$q->fetchAll(PDO::FETCH_ASSOC)];
    }
    return $blocks;
}

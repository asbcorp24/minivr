<?php
declare(strict_types=1);
require_once __DIR__.'/db.php';

/** Install the lightweight SQLite schema. MySQL tables are added by the explicit CLI migration. */
function panoramaShareSchema(PDO $db):void {
    if(dbIsMysql($db)){
        if(!dbTableExists($db,'panorama_edit_shares')||!dbTableExists($db,'panorama_edit_share_items'))
            throw new RuntimeException('Не установлена схема временных ссылок. Выполните: php scripts/upgrade-panorama-shares.php');
        return;
    }
    $db->exec("CREATE TABLE IF NOT EXISTS panorama_edit_shares (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        token_hash TEXT NOT NULL UNIQUE,
        created_by INTEGER NULL,
        created_at INTEGER NOT NULL,
        expires_at INTEGER NOT NULL,
        revoked_at INTEGER NULL
    )");
    $db->exec("CREATE INDEX IF NOT EXISTS idx_panorama_edit_shares_expiry ON panorama_edit_shares(expires_at,revoked_at)");
    $db->exec("CREATE TABLE IF NOT EXISTS panorama_edit_share_items (
        share_id INTEGER NOT NULL,
        panorama_id INTEGER NOT NULL,
        PRIMARY KEY(share_id,panorama_id),
        FOREIGN KEY(share_id) REFERENCES panorama_edit_shares(id) ON DELETE CASCADE,
        FOREIGN KEY(panorama_id) REFERENCES panoramas(id) ON DELETE CASCADE
    )");
    $db->exec("CREATE INDEX IF NOT EXISTS idx_panorama_edit_share_items_panorama ON panorama_edit_share_items(panorama_id)");
}

/** Returns the one-time plaintext capability token; only its SHA-256 hash is persisted. */
function panoramaShareCreate(PDO $db,array $panoramaIds,int $hours,?int $createdBy=null):array {
    $ids=array_values(array_unique(array_filter(array_map('intval',$panoramaIds),static fn($id)=>$id>0)));
    if(!$ids||count($ids)>100)throw new InvalidArgumentException('Выберите от 1 до 100 панорам.');
    if($hours<1||$hours>8760)throw new InvalidArgumentException('Срок действия должен быть от 1 часа до 365 дней.');
    $marks=implode(',',array_fill(0,count($ids),'?'));
    $q=$db->prepare("SELECT id FROM panoramas WHERE id IN ($marks)");
    $q->execute($ids);$found=array_map('intval',$q->fetchAll(PDO::FETCH_COLUMN));
    if(count($found)!==count($ids))throw new InvalidArgumentException('Одна или несколько панорам не найдены.');
    $token=bin2hex(random_bytes(32));$now=time();$expires=$now+$hours*3600;
    $db->beginTransaction();
    try{
        $q=$db->prepare('INSERT INTO panorama_edit_shares(token_hash,created_by,created_at,expires_at) VALUES(?,?,?,?)');
        $q->execute([hash('sha256',$token),$createdBy,$now,$expires]);
        $shareId=(int)$db->lastInsertId();
        $item=$db->prepare('INSERT INTO panorama_edit_share_items(share_id,panorama_id) VALUES(?,?)');
        foreach($ids as $id)$item->execute([$shareId,$id]);
        $db->commit();
    }catch(Throwable $e){if($db->inTransaction())$db->rollBack();throw $e;}
    return ['id'=>$shareId,'token'=>$token,'expires_at'=>$expires,'count'=>count($ids)];
}

/** Lookup does not reveal whether a token was unknown, revoked, or expired. */
function panoramaShareFind(PDO $db,string $token,bool $allowExpired=false):?array {
    if(!preg_match('/^[a-f0-9]{64}$/D',$token))return null;
    $q=$db->prepare('SELECT id,created_at,expires_at,revoked_at FROM panorama_edit_shares WHERE token_hash=?');
    $q->execute([hash('sha256',$token)]);$share=$q->fetch();
    if(!$share)return null;
    if($share['revoked_at']!==null||(!$allowExpired&&(int)$share['expires_at']<=time()))return null;
    $q=$db->prepare('SELECT p.id,p.title,p.description,p.image FROM panorama_edit_share_items i JOIN panoramas p ON p.id=i.panorama_id WHERE i.share_id=? ORDER BY p.id');
    $q->execute([(int)$share['id']]);$share['items']=$q->fetchAll();
    if(!$share['items'])return null;
    return $share;
}

function panoramaShareSaveItem(PDO $db,string $token,int $panoramaId,string $title,string $description):void {
    $title=trim($title);$description=trim($description);
    $length=static fn(string $v):int=>function_exists('mb_strlen')?mb_strlen($v,'UTF-8'):strlen($v);
    if($title===''||$length($title)>300)throw new InvalidArgumentException('Название должно содержать от 1 до 300 символов.');
    if($length($description)>4000)throw new InvalidArgumentException('Описание не должно превышать 4000 символов.');
    $share=panoramaShareFind($db,$token);
    if(!$share)throw new RuntimeException('Ссылка недействительна или срок её действия истёк.');
    $allowed=array_fill_keys(array_map(static fn($p)=>(int)$p['id'],$share['items']),true);
    if(!isset($allowed[$panoramaId]))throw new RuntimeException('Эта панорама не входит в разрешённый список.');
    $q=$db->prepare('UPDATE panoramas SET title=?,description=? WHERE id=?');
    $q->execute([$title,$description,$panoramaId]);
    if($q->rowCount()===0){
        $check=$db->prepare('SELECT 1 FROM panoramas WHERE id=? AND title=? AND description=?');
        $check->execute([$panoramaId,$title,$description]);
        if(!$check->fetchColumn())throw new RuntimeException('Панорама больше недоступна.');
    }
}

function panoramaShareRevoke(PDO $db,int $shareId):void {
    $q=$db->prepare('UPDATE panorama_edit_shares SET revoked_at=? WHERE id=? AND revoked_at IS NULL');
    $q->execute([time(),$shareId]);
}

<?php
declare(strict_types=1);

/** Replace tags inside the caller's transaction using the column's native collation. */
function galleryReplaceTags(PDO $db,int $id,array $tags):array {
    $mysql=$db->getAttribute(PDO::ATTR_DRIVER_NAME)==='mysql';
    $db->prepare('DELETE FROM panorama_tag_map WHERE panorama_id=?')->execute([$id]);
    $insert=$db->prepare($mysql?'INSERT INTO panorama_tags(name) VALUES(?) ON DUPLICATE KEY UPDATE id=id':'INSERT OR IGNORE INTO panorama_tags(name) VALUES(?)');
    // MySQL name already uses utf8mb4_unicode_ci. Do not apply COLLATE to a native bound parameter.
    $find=$db->prepare($mysql?'SELECT id,name FROM panorama_tags WHERE name=?':'SELECT id,name FROM panorama_tags WHERE name COLLATE NOCASE=?');
    $map=$db->prepare($mysql?'INSERT INTO panorama_tag_map(panorama_id,tag_id) VALUES(?,?) ON DUPLICATE KEY UPDATE tag_id=tag_id':'INSERT OR IGNORE INTO panorama_tag_map(panorama_id,tag_id) VALUES(?,?)');
    $saved=[];
    foreach($tags as $tag){
        $insert->execute([$tag]);
        $find->execute([$tag]);
        $row=$find->fetch(PDO::FETCH_ASSOC);
        $find->closeCursor();
        if(!$row)throw new RuntimeException('Tag lookup failed');
        $tagId=(int)$row['id'];
        if(isset($saved[$tagId]))continue;
        $map->execute([$id,$tagId]);
        $saved[$tagId]=(string)$row['name'];
    }
    $db->exec('DELETE FROM panorama_tags WHERE id NOT IN (SELECT tag_id FROM panorama_tag_map)');
    return array_values($saved);
}


/** Publish an already prepared image. Retrying never repeats file processing.
 * A unique new path also acts as the idempotency marker if COMMIT lost its reply.
 */
function galleryPublishImage(PDO &$db,int $id,array $original,string $image,?string $preview):array {
    $db=dbEnsureAlive($db);
    for($attempt=0;;$attempt++){
        try{
            $db->beginTransaction();
            $q=$db->prepare('SELECT image,projection,stereo,effects FROM panoramas WHERE id=?'.(dbIsMysql($db)?' FOR UPDATE':''));
            $q->execute([$id]);$row=$q->fetch(PDO::FETCH_ASSOC);$q->closeCursor();
            if(!$row)throw new RuntimeException('Панорама удалена другим запросом.');
            $effects=json_decode((string)$row['effects'],true);
            if(!is_array($effects))$effects=[];
            if($row['image']===$image){$db->commit();return $effects;}
            if($row['image']!==$original['image']||$row['projection']!==$original['projection']||$row['stereo']!==$original['stereo'])throw new RuntimeException('Панорама была изменена другим запросом. Обновите страницу.');
            foreach(['parallaxDepth','parallaxDepthOriginal','parallaxFoliageMask','parallaxWaterMask'] as $key)$effects[$key]=null;
            foreach(['parallaxEnabled','parallaxMicroMotion','parallaxWaterMotion'] as $key)$effects[$key]=false;
            foreach(['masks','waterPolygon','flowArrows','lamps'] as $key)$effects[$key]=[];
            $q=$db->prepare('UPDATE panoramas SET image=?,preview=?,effects=? WHERE id=? AND image=?');
            $q->execute([$image,$preview,json_encode($effects,JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES|JSON_THROW_ON_ERROR),$id,$original['image']]);
            if($q->rowCount()!==1)throw new RuntimeException('Панорама была изменена другим запросом. Обновите страницу.');
            $db->commit();return $effects;
        }catch(Throwable $e){
            $lost=dbConnectionLost($e);
            try{if($db->inTransaction())$db->rollBack();}catch(Throwable $rollback){error_log('MiniVR gallery rollback: '.$rollback->getMessage());}
            if(!$lost||$attempt>=1)throw $e;
            error_log('MiniVR gallery: reconnect after MySQL connection loss for panorama '.$id);
            $db=dbConnection(true);
        }
    }
}

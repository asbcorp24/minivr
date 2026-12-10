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

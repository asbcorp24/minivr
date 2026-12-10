<?php
declare(strict_types=1);

/** Save a complete scene order without replacing scene IDs or their hotspots/narration. */
function saveTourSceneOrder(PDO $db, int $tourId, string $rawOrder): void
{
    if ($tourId <= 0 || strlen($rawOrder) > 12000) {
        throw new RuntimeException('Некорректный маршрут экскурсии');
    }

    $order = json_decode($rawOrder, true);
    if (!is_array($order) || count($order) > 500 ||
        (count($order) && array_keys($order) !== range(0, count($order) - 1))) {
        throw new RuntimeException('Некорректный список сцен');
    }
    foreach ($order as $id) {
        if (!is_int($id) || $id <= 0) {
            throw new RuntimeException('Некорректный идентификатор сцены');
        }
    }
    if (count($order) !== count(array_unique($order))) {
        throw new RuntimeException('Сцены маршрута не должны повторяться');
    }

    $db->beginTransaction();
    try {
        $query = $db->prepare('SELECT id FROM tour_scenes WHERE tour_id=?');
        $query->execute([$tourId]);
        $actual = array_map('intval', $query->fetchAll(PDO::FETCH_COLUMN));
        $expected = $order;
        sort($actual, SORT_NUMERIC);
        sort($expected, SORT_NUMERIC);
        if ($actual !== $expected) {
            throw new RuntimeException('Состав экскурсии изменился. Обновите страницу и повторите попытку.');
        }
        $update = $db->prepare('UPDATE tour_scenes SET sort_order=? WHERE id=? AND tour_id=?');
        foreach ($order as $index => $sceneId) {
            $update->execute([($index + 1) * 10, $sceneId, $tourId]);
        }
        $db->commit();
    } catch (Throwable $error) {
        $db->rollBack();
        throw $error;
    }
}


/** Compare in PHP to preserve case-only differences across SQLite and MySQL collations. */
function tourSceneTitleDifferences(PDO $db, int $tourId): array {
    if ($tourId < 0) throw new InvalidArgumentException('Некорректная экскурсия.');
    $q=$db->prepare('SELECT s.id,s.tour_id,s.title AS old_title,p.title AS new_title FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id'.($tourId ? ' WHERE s.tour_id=?' : '').' ORDER BY s.id');
    $q->execute($tourId ? [$tourId] : []);
    $changes=[];
    foreach($q->fetchAll(PDO::FETCH_ASSOC) as $row){
        if((string)$row['old_title']===(string)$row['new_title'])continue;
        $changes[]=['id'=>(int)$row['id'],'tour_id'=>(int)$row['tour_id'],'old_title'=>(string)$row['old_title'],'new_title'=>(string)$row['new_title']];
    }
    return $changes;
}
function tourSceneTitlePlanHash(array $changes): string {
    return hash('sha256',json_encode($changes,JSON_UNESCAPED_UNICODE|JSON_THROW_ON_ERROR));
}
function syncTourSceneTitles(PDO $db,int $tourId,string $expectedHash): array {
    $db->beginTransaction();
    try{
        $changes=tourSceneTitleDifferences($db,$tourId);
        if(!hash_equals(tourSceneTitlePlanHash($changes),$expectedHash))throw new RuntimeException('Названия изменились после проверки. Запустите синхронизацию повторно.');
        $q=$db->prepare('UPDATE tour_scenes SET title=? WHERE id=? AND tour_id=? AND title=?');
        foreach($changes as $row){
            $q->execute([$row['new_title'],$row['id'],$row['tour_id'],$row['old_title']]);
            if($q->rowCount()!==1)throw new RuntimeException('Сцена изменилась. Повторите синхронизацию.');
        }
        $db->commit();
        return $changes;
    }catch(Throwable $e){
        if($db->inTransaction())$db->rollBack();
        throw $e;
    }
}

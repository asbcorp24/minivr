<?php
declare(strict_types=1);

require_once __DIR__ . '/../src/tour-builder.php';

$db = new PDO('sqlite::memory:');
$db->setAttribute(PDO::ATTR_ERRMODE, PDO::ERRMODE_EXCEPTION);
$db->exec('CREATE TABLE tour_scenes (id INTEGER PRIMARY KEY, tour_id INTEGER, sort_order INTEGER, guided_points TEXT)');
$db->exec("INSERT INTO tour_scenes VALUES (11,1,10,'[1]'),(12,1,20,'[2]'),(13,1,30,'[3]'),(99,2,10,'[9]')");

function assertSceneOrder(PDO $db, int $tourId, array $expected): void
{
    $query = $db->prepare('SELECT id FROM tour_scenes WHERE tour_id=? ORDER BY sort_order,id');
    $query->execute([$tourId]);
    $actual = array_map('intval', $query->fetchAll(PDO::FETCH_COLUMN));
    if ($actual !== $expected) {
        throw new RuntimeException('Expected '.json_encode($expected).', got '.json_encode($actual));
    }
}

saveTourSceneOrder($db, 1, '[13,11,12]');
assertSceneOrder($db, 1, [13,11,12]);
assertSceneOrder($db, 2, [99]);

foreach (['[13,13,12]', '[13,11,99]', '[13,11]', '["13",11,12]', '{"0":13}', 'null', 'invalid'] as $invalid) {
    $rejected = false;
    try {
        saveTourSceneOrder($db, 1, $invalid);
    } catch (RuntimeException $error) {
        $rejected = true;
    }
    if (!$rejected) {
        throw new RuntimeException('Unsafe scene order accepted: '.$invalid);
    }
    assertSceneOrder($db, 1, [13,11,12]);
    assertSceneOrder($db, 2, [99]);
}

$narration = $db->query('SELECT guided_points FROM tour_scenes WHERE id=11')->fetchColumn();
if ($narration !== '[1]') {
    throw new RuntimeException('Reordering modified existing guided narration');
}

echo "Tour builder order checks passed\n";

$db->exec('CREATE TABLE panoramas (id INTEGER PRIMARY KEY, title TEXT)');
$db->exec("INSERT INTO panoramas VALUES (1,'New title'),(2,'Case')");
$db->exec("ALTER TABLE tour_scenes ADD COLUMN panorama_id INTEGER");
$db->exec("ALTER TABLE tour_scenes ADD COLUMN title TEXT NOT NULL DEFAULT ''");
$db->exec("UPDATE tour_scenes SET panorama_id=1,title='Old title'");
$db->exec("UPDATE tour_scenes SET panorama_id=2,title='case' WHERE id=12");
$plan=tourSceneTitleDifferences($db,1);
if(count($plan)!==3)throw new RuntimeException('Wrong preview count');
$rejected=false;
try{syncTourSceneTitles($db,1,str_repeat('0',64));}catch(RuntimeException $e){$rejected=true;}
if(!$rejected||count(tourSceneTitleDifferences($db,1))!==3)throw new RuntimeException('Stale plan accepted');
$changed=syncTourSceneTitles($db,1,tourSceneTitlePlanHash($plan));
if(count($changed)!==3||tourSceneTitleDifferences($db,1))throw new RuntimeException('Current tour sync failed');
if(count(tourSceneTitleDifferences($db,2))!==1)throw new RuntimeException('Other tour modified');
$plan=tourSceneTitleDifferences($db,0);
syncTourSceneTitles($db,0,tourSceneTitlePlanHash($plan));
if(tourSceneTitleDifferences($db,0))throw new RuntimeException('All tour sync failed');
assertSceneOrder($db,1,[13,11,12]);
assertSceneOrder($db,2,[99]);
if($db->query('SELECT guided_points FROM tour_scenes WHERE id=11')->fetchColumn()!=='[1]')throw new RuntimeException('Sync modified narration');
echo "Tour title synchronization checks passed\n";

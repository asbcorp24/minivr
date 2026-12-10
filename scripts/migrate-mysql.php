<?php
declare(strict_types=1);
if(PHP_SAPI!=='cli'){http_response_code(403);exit;}
require_once __DIR__.'/../src/mysql-migration.php';
try{
    $args=getopt('',['config:','source:','confirm-maintenance']);
    if(!isset($args['confirm-maintenance'])){
        fwrite(STDERR,"Usage: php scripts/migrate-mysql.php --config=/private/mysql.php --confirm-maintenance [--source=/path/minivr.sqlite]\nStop all application writers before migration. Target must be empty. No automatic cutover.\n");exit(2);
    }
    $file=$args['config']??dirname(DB_PATH).'/mysql.php';
    if(!is_file($file))throw new RuntimeException('MySQL config not found');
    $config=require $file;
    if(!is_array($config))throw new RuntimeException('Invalid config');
    $target=dbMysqlConnect($config,false);
    $counts=migrateSqliteToMysql($args['source']??DB_PATH,$target,static fn($line)=>print($line."\n"));
    echo "Migration complete: ".array_sum($counts)." rows. Original SQLite unchanged.\nSet driver=mysql in data/mysql.php before reopening the site.\n";
}catch(Throwable $e){fwrite(STDERR,"Migration failed: ".$e->getMessage()."\nNo automatic cutover performed.\n");exit(1);}

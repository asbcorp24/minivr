<?php
declare(strict_types=1);

/** Narrow compatibility for existing static SQLite DML; all MySQL DDL is installed offline. */
final class MiniVrMysql extends PDO {
    private static function sql(string $sql):string {
        $sql=preg_replace('/^\s*INSERT OR IGNORE\s+INTO\b/i','INSERT IGNORE INTO',$sql);
        $sql=preg_replace('/^\s*INSERT OR REPLACE\s+INTO\b/i','REPLACE INTO',$sql);
        $sql=str_replace(' COLLATE NOCASE',' COLLATE utf8mb4_unicode_ci',$sql);
        $sql=str_replace(' ON CONFLICT(token_hash) DO UPDATE SET label=excluded.label,expires=excluded.expires',
            ' ON DUPLICATE KEY UPDATE label=VALUES(label),expires=VALUES(expires)',$sql);
        // MySQL 5.7 cannot define defaults for TEXT/LONGTEXT. Supply the
        // original SQLite defaults explicitly on single-row column-list inserts.
        $defaults=[
            'panoramas'=>['description'=>"''",'effects'=>"'{}'"],
            'tours'=>['description'=>"''"],
            'tour_scenes'=>['camera_keyframes'=>"'[]'",'scene_audio'=>"''"],
            'hotspots'=>['content'=>"''"],
            'embed_links'=>['label'=>"''"],
            'objects360'=>['description'=>"''",'environment_path'=>"''"],
            'object360_cylinders'=>['title'=>"''"],
            'app_downloads'=>['version'=>"''",'notes'=>"''"],
            'panorama_ai_index'=>['scores'=>"'[]'"],
            'music_tracks'=>['artist'=>"''"],
            'panorama_3d_objects'=>['settings'=>"'{}'"],
        ];
        if(preg_match('/^(\s*(?:INSERT(?: IGNORE)?|REPLACE)\s+INTO\s+)([a-z_0-9]+)\s*\(([^)]+)\)\s*VALUES\s*\((.*)\)\s*$/isD',$sql,$m)){
            $columns=array_map(static fn($c)=>strtolower(trim($c," \t\r\n".chr(96))),explode(',',$m[3]));
            $extra=array_diff_key($defaults[strtolower($m[2])]??[],array_flip($columns));
            if($extra)$sql=$m[1].$m[2].'('.$m[3].','.implode(',',array_keys($extra)).') VALUES('.$m[4].','.implode(',',$extra).')';
        }
        return $sql;
    }
    public function prepare(string $query,array $options=[]):PDOStatement|false {
        return parent::prepare(self::sql($query),$options);
    }
    public function query(string $query,?int $fetchMode=null,mixed ...$fetchModeArgs):PDOStatement|false {
        return $fetchMode===null?parent::query(self::sql($query)):parent::query(self::sql($query),$fetchMode,...$fetchModeArgs);
    }
    public function exec(string $statement):int|false {return parent::exec(self::sql($statement));}
}
function dbIsMysql(PDO $db):bool {return $db->getAttribute(PDO::ATTR_DRIVER_NAME)==='mysql';}
function dbTableExists(PDO $db,string $table):bool {
    $sql=dbIsMysql($db)?"SELECT 1 FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name=?":"SELECT 1 FROM sqlite_master WHERE type='table' AND name=?";
    $q=$db->prepare($sql);$q->execute([$table]);return (bool)$q->fetchColumn();
}
function dbMysqlConfig():?array {
    $file=dirname(DB_PATH).'/mysql.php';
    if(!is_file($file))return null;
    $config=require $file;
    if(!is_array($config)||!in_array($config['driver']??null,['mysql','sqlite'],true))throw new RuntimeException('Invalid database configuration');
    return $config;
}
function dbMysqlConnect(array $config,bool $ready=true):PDO {
    $host=(string)($config['host']??'127.0.0.1');
    $name=(string)($config['database']??'');
    $port=(int)($config['port']??3306);
    if(!preg_match('/^[a-zA-Z0-9_.:-]+$/D',$host)||!preg_match('/^[a-zA-Z0-9_-]+$/D',$name)||$port<1||$port>65535)throw new RuntimeException('Invalid MySQL settings');
    $db=new MiniVrMysql("mysql:host=$host;port=$port;dbname=$name;charset=utf8mb4",(string)($config['user']??''),(string)($config['password']??''),[
        PDO::ATTR_ERRMODE=>PDO::ERRMODE_EXCEPTION,PDO::ATTR_DEFAULT_FETCH_MODE=>PDO::FETCH_ASSOC,
        PDO::ATTR_EMULATE_PREPARES=>false,PDO::ATTR_STRINGIFY_FETCHES=>false,PDO::ATTR_TIMEOUT=>5,
        PDO::MYSQL_ATTR_MULTI_STATEMENTS=>false
    ]);
    $db->exec("SET SESSION sql_mode='STRICT_TRANS_TABLES,NO_ENGINE_SUBSTITUTION,ONLY_FULL_GROUP_BY,NO_AUTO_VALUE_ON_ZERO'");
    $db->exec("SET SESSION innodb_lock_wait_timeout=10");
    $db->exec("SET SESSION group_concat_max_len=1048576");
    if($ready&&(!dbTableExists($db,'minivr_schema')||(int)$db->query('SELECT MAX(version) FROM minivr_schema')->fetchColumn()!==1))
        throw new RuntimeException('MySQL migration is not complete');
    return $db;
}
function dbMysqlInstall(PDO $db):void {
    if(!dbIsMysql($db))throw new RuntimeException('MySQL required');
    $sql=file_get_contents(__DIR__.'/mysql-schema.sql');
    if($sql===false)throw new RuntimeException('Schema missing');
    $sql=preg_replace('/^--[^\n]*$/m','',$sql);
    foreach(explode(';',$sql) as $statement){
        if(trim($statement)==='')continue;
        try{$db->exec($statement);}
        catch(PDOException $e){
            preg_match('/CREATE TABLE IF NOT EXISTS ([a-z_0-9]+)/i',$statement,$m);
            throw new RuntimeException('MySQL schema: '.($m[1]??'unknown table').': '.$e->getMessage(),0,$e);
        }
    }
}
/** Serialize teacher and voice writes for one group, not all groups. */
function dbBeginGroupWrite(PDO $db,int $group):void {
    if(!dbIsMysql($db)){$db->exec('BEGIN IMMEDIATE');return;}
    $db->beginTransaction();
    try{
        $q=$db->prepare('SELECT id FROM teaching_groups WHERE id=? FOR UPDATE');$q->execute([$group]);
        if(!$q->fetchColumn())throw new RuntimeException('Группа недоступна.');
    }catch(Throwable $e){$db->rollBack();throw $e;}
}
function dbCommitGroupWrite(PDO $db):void {if(dbIsMysql($db))$db->commit();else $db->exec('COMMIT');}
function dbRollbackGroupWrite(PDO $db):void {if(dbIsMysql($db)){if($db->inTransaction())$db->rollBack();}else $db->exec('ROLLBACK');}

/** Upgrade the old enforced platform CHECK on MySQL 8 / MariaDB only.
 * MySQL 5.7 parses but does not enforce CHECK and needs no DDL.
 */
function dbMysqlAllowAndroidTv(PDO $db):void {
    $version=(string)$db->getAttribute(PDO::ATTR_SERVER_VERSION);
    $maria=stripos($version,'MariaDB')!==false;
    if(!$maria&&version_compare($version,'8.0.16','<'))return;
    $rows=$db->query("SELECT tc.CONSTRAINT_NAME, cc.CHECK_CLAUSE FROM information_schema.TABLE_CONSTRAINTS tc JOIN information_schema.CHECK_CONSTRAINTS cc ON cc.CONSTRAINT_SCHEMA=tc.CONSTRAINT_SCHEMA AND cc.CONSTRAINT_NAME=tc.CONSTRAINT_NAME WHERE tc.TABLE_SCHEMA=DATABASE() AND tc.TABLE_NAME='app_downloads' AND tc.CONSTRAINT_TYPE='CHECK'")->fetchAll();
    foreach($rows as $row){
        $clause=strtolower($row['CHECK_CLAUSE']);
        if(!str_contains($clause,'platform')||!str_contains($clause,"'android'")||!str_contains($clause,"'quest'")||str_contains($clause,"'android-tv'"))continue;
        $name=chr(96).str_replace(chr(96),chr(96).chr(96),$row['CONSTRAINT_NAME']).chr(96);
        $db->exec('ALTER TABLE app_downloads '.($maria?'DROP CONSTRAINT ':'DROP CHECK ').$name.", ADD CHECK (platform IN ('android','android-tv','quest'))");
    }
}

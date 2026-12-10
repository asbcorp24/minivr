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
    foreach(explode(';',$sql) as $statement)if(trim($statement)!=='')$db->exec($statement);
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

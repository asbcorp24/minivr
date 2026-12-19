<?php
declare(strict_types=1);
if(PHP_SAPI!=='cli'){http_response_code(403);exit;}
require_once __DIR__.'/../src/db.php';
try{
    $config=dbMysqlConfig();
    if(!$config||($config['driver']??'')!=='mysql')throw new RuntimeException('Активная база данных не настроена на MySQL.');
    $db=dbMysqlConnect($config,true);
    $db->exec("CREATE TABLE IF NOT EXISTS panorama_edit_shares (
        id BIGINT PRIMARY KEY AUTO_INCREMENT,
        token_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL UNIQUE,
        created_by BIGINT NULL,created_at BIGINT NOT NULL,expires_at BIGINT NOT NULL,revoked_at BIGINT NULL,
        INDEX idx_panorama_edit_shares_expiry(expires_at,revoked_at)
    ) ENGINE=InnoDB ROW_FORMAT=DYNAMIC DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin");
    $db->exec("CREATE TABLE IF NOT EXISTS panorama_edit_share_items (
        share_id BIGINT NOT NULL,panorama_id BIGINT NOT NULL,PRIMARY KEY(share_id,panorama_id),INDEX(panorama_id),
        FOREIGN KEY(share_id) REFERENCES panorama_edit_shares(id) ON DELETE CASCADE,
        FOREIGN KEY(panorama_id) REFERENCES panoramas(id) ON DELETE CASCADE
    ) ENGINE=InnoDB ROW_FORMAT=DYNAMIC DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin");
    echo "Panorama edit-share schema is ready.\n";
}catch(Throwable $e){fwrite(STDERR,"Upgrade failed: ".$e->getMessage()."\n");exit(1);}

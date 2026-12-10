<?php
// Copy to data/mysql.php (never public/). Keep sqlite until migration succeeds.
return [
    'driver'=>'sqlite', // change to mysql after successful migration
    'host'=>'127.0.0.1',
    'port'=>3306,
    'database'=>'minivr',
    'user'=>'minivr',
    'password'=>'REPLACE_ME',
];

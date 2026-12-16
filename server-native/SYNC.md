# MiniVR LAN synchronization

Deploy the new PHP endpoint on the main website first. Open `/admin/native-sync.php` as an administrator, create a named token, select its lifetime and copy it once. Only token hashes are stored outside the public directory. Tokens can be revoked individually. The PHP worker needs write access to `data`. The legacy SSH setup below remains optional. On that website (not Radxa), from the repository root run:

    umask 077
    mkdir -p data
    php -r '$t=bin2hex(random_bytes(32)); file_put_contents("data/native-sync.sha256",hash("sha256",$t)."\n"); echo $t,"\n";'

Ensure the PHP worker can read the hash file, but that it is never exposed by the web server. Keep the printed token private. The endpoint is disabled without this file. HTTPS is mandatory on the client.

On Radxa after updating the server:

    sudo minivr-sync --setup
    sudo minivr-sync --apply

The tool exports data and compatible media, skips unchanged files, backs up the previous local database, and restarts the service. --apply replaces local users and groups as well as catalog data; use without --apply for a snapshot without database activation. Active session credentials, embed tokens and transient classroom/push records are intentionally excluded. Other tables are copied as data into SQLite; unsupported tables are not automatically usable in the native UI. Media is synchronized in place; old files are not deleted. Source database is a transactional snapshot; media changes during download can require another run. The endpoint and Radxa workflow need deployment testing.

## Archive transport

PHP must have ZipArchive (php-zip). Each tile directory is exported as one ZIP_STORED archive, and other media are grouped into hash buckets. JPEG/WebP files are not recompressed. The client skips bundles if all destination file sizes and modification times match, validates the ZIP inventory and CRC of changed files, stages extraction and atomically replaces individual files. Default concurrency is two archives; use --jobs 1 for limited hosting resources. The server requires temporary disk space for the largest concurrent ZIPs, and Radxa needs space for the downloaded ZIP and changed extracted files. Interrupted bundles are retried from the beginning; previously completed bundles are skipped on rerun. The legacy individual-file endpoint remains available. Update both PHP endpoint and Python utility together. File size/mtime detection does not detect same-size changes with preserved timestamps. 

## Windows

Install Python 3.10 or newer. Run `server-native/scripts/sync_windows.bat` or `py -3 server-native/scripts/sync_site_windows.py --output D:\\MiniVR-backup --delay 20`. Enter the same private sync token. No SSH, MySQL connection, administrator permissions or external Python libraries are required. One archive at a time, 20-second pause after each successful download and before retries; unchanged bundles are skipped immediately. The SQLite snapshot is published only after all archives finish. Previous completed media are reused on restart. Output: `minivr.sqlite`, `public/uploads`, `public/tiles`. Transfer these to Radxa with its service stopped; do not overwrite an active database. The exported DB includes user password hashes; store the folder privately. No PHP source files are exported.

## Linux launcher

After updating the installed server configuration/schema, run `sh server-native/scripts/sync_linux.sh` from the repository root. It requests sudo and initializes the sync token if missing. By default it downloads a snapshot without replacing the live database. Run `sh server-native/scripts/sync_linux.sh --apply` to replace the live database after backup (local users/groups are replaced). Linux defaults now download one archive at a time with 20 seconds cooldown after the database and each downloaded archive. Unchanged archives do not trigger cooldown. `--delay 30` overrides the default; `--jobs` above 1 makes cooldown apply per batch instead. To update the installed command without rebuilding C++, run `sudo install -m 0755 server-native/scripts/sync_site.py /usr/local/bin/minivr-sync`.

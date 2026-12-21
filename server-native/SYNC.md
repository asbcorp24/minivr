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

## Teacher sync from the local Windows classroom

After deploying the updated `server-native` files and rebuilding `minivr-server.exe`, the teacher sees **⇅ С сайта** in the local classroom toolbar. The dialog accepts the website origin and a token created at `https://vr.specdpo.ru/admin/native-sync.php`. The token is stored on the local server in `data/site-sync.json` (outside the public media directory); the browser never receives the saved token again.

The local server starts `scripts/sync_site_apply_windows.py` in the background using Python 3.10+ (`py -3`). If the server is launched from the usual `backup` folder, the worker is found in the sibling `server-native/scripts` folder. The dialog polls the local API and displays the worker log.

This mode downloads only changed website media archives into the configured `public/uploads` and `public/tiles` folders. This includes panorama originals/previews, tile sets, audio guides, music and 3D model files stored under `uploads`. It then merges website catalog data into the active SQLite database: panoramas, tour categories, tours/scenes, scene audio and settings, hotspots, music tracks, 3D objects, education tasks and quiz launch settings.

It deliberately does **not** replace local users, teachers, student accounts, teaching groups, active lesson state or test attempts. Local-only catalog rows and media are not deleted. A persistent `_site_sync_map` maps website IDs to local IDs when a website row collides with a local-only row. A timestamped SQLite backup is created in `data/backups` before each database merge. The database is integrity-checked after the merge. The teacher's excursion selector refreshes after a successful sync.

The worker needs write access to `data`, `public/uploads` and `public/tiles`. Keep `data/site-sync.json` private because it contains the website sync token. If synchronization is interrupted, start it again: completed media archives are skipped and unfinished archives are downloaded again.

## Archive transport

PHP must have ZipArchive (php-zip). Each tile directory is exported as one ZIP_STORED archive, and other media are grouped into hash buckets. JPEG/WebP files are not recompressed. The client skips bundles if all destination file sizes and modification times match, validates the ZIP inventory and CRC of changed files, stages extraction and atomically replaces individual files. Default concurrency is two archives; use --jobs 1 for limited hosting resources. The server requires temporary disk space for the largest concurrent ZIPs, and Radxa needs space for the downloaded ZIP and changed extracted files. Interrupted bundles are retried from the beginning; previously completed bundles are skipped on rerun. The legacy individual-file endpoint remains available. Update both PHP endpoint and Python utility together. File size/mtime detection does not detect same-size changes with preserved timestamps. 

## Windows

Install Python 3.10 or newer. Run `server-native/scripts/sync_windows.bat` or `py -3 server-native/scripts/sync_site_windows.py --output D:\\MiniVR-backup --delay 20`. Enter the same private sync token. No SSH, MySQL connection, administrator permissions or external Python libraries are required. One archive at a time, 20-second pause after each successful download and before retries; unchanged bundles are skipped immediately. The SQLite snapshot is published only after all archives finish. Previous completed media are reused on restart. Output: `minivr.sqlite`, `public/uploads`, `public/tiles`. Transfer these to Radxa with its service stopped; do not overwrite an active database. The exported DB includes user password hashes; store the folder privately. No PHP source files are exported.

## Linux launcher

After updating the installed server configuration/schema, run `sh server-native/scripts/sync_linux.sh` from the repository root. It requests sudo and initializes the sync token if missing. By default it downloads a snapshot without replacing the live database. Run `sh server-native/scripts/sync_linux.sh --apply` to replace the live database after backup (local users/groups are replaced). Linux defaults now download one archive at a time with 20 seconds cooldown after the database and each downloaded archive. Unchanged archives do not trigger cooldown. `--delay 30` overrides the default; `--jobs` above 1 makes cooldown apply per batch instead. To update the installed command without rebuilding C++, run `sudo install -m 0755 server-native/scripts/sync_site.py /usr/local/bin/minivr-sync`.

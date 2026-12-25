# MiniVR LAN synchronization

## First installation and teacher account

Both native installers create the initial local teacher account as part of setup:

- Ubuntu: `sudo sh server-native/scripts/install.sh` asks for the teacher login, full name, password and the initial group name.
- Windows: run `setup_windows.ps1`; it asks for the same details and hides password input.

The password is confirmed and stored as a salted PBKDF2-HMAC-SHA256 hash. The installer creates the teacher's first teaching group using `group_id` from the server configuration (default: 1). It never writes the plain-text password to the configuration.

On an upgrade, the installer detects an existing teacher and leaves all local accounts and groups untouched. To add more teachers later, use the normal local account-management workflow; the bootstrap prompt is only for the first local teacher.

After installation, open `/classroom` on the local server and sign in with the credentials just created. The local catalogue starts empty by design: create a website sync token at `/admin/native-sync.php` on the main website, then use **⇅ С сайта** in the local classroom to download the published catalogue and media. Website synchronization is one-way and preserves local teachers, students, groups and lesson data.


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

The website is the **only source of published content**. Synchronization is strictly one-way: `vr.specdpo.ru → local MiniVR`. The local server makes HTTPS GET requests to the read-only website endpoint; it has no upload operation and never sends local content back to the website.

After rebuilding `minivr-server.exe` and installing the complete `server-native` package, the teacher sees **⇅ С сайта** in the local classroom toolbar. The dialog accepts the website origin and a token created at `https://vr.specdpo.ru/admin/native-sync.php`. The token is stored locally in `data/site-sync.json`; the browser never receives the saved token again.

The Windows package is contained in one installation directory. It contains `minivr-server.exe`, `config.json`, `schema.sql`, `web/`, `scripts/`, `tools/`, `data/`, `public/` and the launch/control-panel scripts. The default installation directory remains `%ProgramData%\MiniVR Server`; a custom location can be selected with `-InstallDir D:\MiniVR`. All standard paths in a newly created configuration are relative to `config.json`, so the folder can be moved as a unit. The installer copies both Python synchronization workers into `scripts/`.

The local server starts `scripts/sync_site_apply_windows.py` in the background using Python 3.10+ (`py -3`, or Python available on PATH). Python uses only its standard library. The dialog polls the local API and displays the worker log. The server itself does not require Python for normal operation.

This mode downloads changed website media archives into `public/uploads` and `public/tiles`. This includes panorama originals/previews, tile sets, audio guides, music and 3D model files stored under `uploads`. It then merges website catalog data into the active SQLite database: panoramas, tour categories, tours/scenes, scene audio and settings, hotspots, music tracks, 3D objects, education tasks and quiz launch settings.

It deliberately does **not** replace local users, teachers, student accounts, teaching groups, active lesson state or test attempts. Local-only catalog rows and media are retained. A persistent `_site_sync_map` maps website IDs to local IDs when a website row collides with a local-only row. A timestamped SQLite backup is created in `data/backups` before each database merge. The database is integrity-checked after the merge. The teacher's excursion selector refreshes after a successful sync.

The worker needs write access to `data`, `public/uploads` and `public/tiles`. Keep `data/site-sync.json` private because it contains the website sync token. If synchronization is interrupted, start it again: completed media archives are skipped and unfinished archives are downloaded again.
## Archive transport

PHP must have ZipArchive (php-zip). Each tile directory is exported as one ZIP_STORED archive, and other media are grouped into hash buckets. JPEG/WebP files are not recompressed. The client skips bundles if all destination file sizes and modification times match, validates the ZIP inventory and CRC of changed files, stages extraction and atomically replaces individual files. Default concurrency is two archives; use --jobs 1 for limited hosting resources. The server requires temporary disk space for the largest concurrent ZIPs, and Radxa needs space for the downloaded ZIP and changed extracted files. Interrupted bundles are retried from the beginning; previously completed bundles are skipped on rerun. The legacy individual-file endpoint remains available. Update both PHP endpoint and Python utility together. File size/mtime detection does not detect same-size changes with preserved timestamps. 

## Windows

Install Python 3.10 or newer. Run `server-native/scripts/sync_windows.bat` or `py -3 server-native/scripts/sync_site_windows.py --output D:\\MiniVR-backup --delay 20`. Enter the same private sync token. No SSH, MySQL connection, administrator permissions or external Python libraries are required. One archive at a time, 20-second pause after each successful download and before retries; unchanged bundles are skipped immediately. The SQLite snapshot is published only after all archives finish. Previous completed media are reused on restart. Output: `minivr.sqlite`, `public/uploads`, `public/tiles`. Transfer these to Radxa with its service stopped; do not overwrite an active database. The exported DB includes user password hashes; store the folder privately. No PHP source files are exported.

## Ubuntu native server

Supported installation targets: Ubuntu 22.04 LTS and Ubuntu 24.04 LTS on x86-64, plus Ubuntu 24.04 LTS on ARM64. The ARM64 build is included in CI for boards such as Radxa.

From a full MiniVR repository checkout, install the server with:

```bash
sudo sh server-native/scripts/install.sh
```

The installer installs the compiler and libraries, synchronizes the website viewer assets, builds the native C++ server, and deploys the complete runtime:

- Application and read-only web runtime: `/opt/minivr-server`
- Configuration: `/opt/minivr-server/config.json`
- SQLite database, sync token, logs and backups: `/var/lib/minivr`
- Panorama originals, tiles, audio, music and 3D files: `/srv/minivr/public`
- systemd unit: `minivr.service`

During installation, the installer asks for the first teacher's login, full name, password and the initial group name. It creates the local SQLite database, teacher account and group automatically. If you are migrating an existing local installation, place its database and media in the target directories before running the installer; an existing teacher account is detected and preserved. Review `group_id`, `port` and other settings in the config file. Then run:

```bash
sudo systemctl start minivr
sudo systemctl status minivr
sudo journalctl -u minivr -f
```

Open `http://<Ubuntu-LAN-IP>:8080/` from a device on the same LAN. The service runs as the unprivileged `minivr` user. systemd permits writes only to the database/voice directory and the public media directory.

For content updates, a teacher signs into the local classroom and uses **⇅ С сайта**. The website is the only source of published content. The local server downloads catalog changes and media over HTTPS. This merge preserves local users, teachers, students, groups, lesson state, test attempts and local-only catalog entries; nothing is uploaded to the website. The sync token is stored in `/var/lib/minivr/site-sync.json`, and database backups are stored in `/var/lib/minivr/backups`.

The Ubuntu installer places both required Python sync modules in `/opt/minivr-server/scripts`. Python uses only the standard library at runtime; the C++ server itself does not depend on Python except when the teacher starts website synchronization.

The older `scripts/sync_linux.sh` / `scripts/sync_site.py` flow is a legacy full-snapshot importer. Do not use its `--apply` mode for normal classroom updates: it replaces local users and groups. Use the teacher's **⇅ С сайта** action for the one-way merge that preserves local classroom data.

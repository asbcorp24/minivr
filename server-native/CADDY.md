# HTTPS for the local MiniVR server with Caddy

Caddy provides HTTPS on the LAN using its own local certificate authority. MiniVR remains the application server; Caddy terminates TLS and proxies requests to it.

## 1. Choose the address

The example uses `minivr.local`. The name must resolve to the MiniVR host on every client device. If mDNS/Avahi is enabled and the host name is `minivr`, this is normally `minivr.local`. Otherwise use a fixed LAN IP or configure local DNS, and replace the site address in the Caddyfile.

Do not use a changing DHCP address for the certificate name unless you are prepared to renew and reinstall certificates when it changes.

## 2. Install and configure Caddy

Install Caddy using the official instructions for your OS: https://caddyserver.com/docs/install

Copy `server-native/caddy/Caddyfile.example` to Caddy's configuration location (commonly `/etc/caddy/Caddyfile` on Linux), replace `minivr.local` if needed, and reload Caddy:

```sh
sudo systemctl reload caddy
sudo systemctl status caddy --no-pager
```

The Caddyfile uses `tls internal`. It proxies ordinary HTTP requests to MiniVR port 8080 and the classroom WebSocket endpoint `/ws` to port 8081. The browser therefore uses HTTPS and WSS on the same host and port.

## 3. Keep the native MiniVR ports private

When Caddy is the only LAN entry point, set the native server's `bind` to `127.0.0.1` in its `config.json`. The WebSocket server uses the same bind address unless `ws_bind` is explicitly set. Caddy connects to both services over loopback.

Restart MiniVR after changing its configuration. Do not expose ports 8080/8081 to the LAN or Internet when they are bound to loopback.

## 4. Make the public root certificate downloadable from the teacher page

After Caddy has loaded the site with `tls internal` at least once, its public root certificate is normally at:

```
/var/lib/caddy/.local/share/caddy/pki/authorities/local/root.crt
```

On Ubuntu/Radxa installations where MiniVR runs as the `minivr` service account, copy only the public certificate to the MiniVR data directory:

```sh
sudo install -D -o minivr -g minivr -m 0644 \
  /var/lib/caddy/.local/share/caddy/pki/authorities/local/root.crt \
  /var/lib/minivr/caddy-root.crt
```

Add this property to `/opt/minivr-server/config.json`:

```json
"caddy_root_cert": "/var/lib/minivr/caddy-root.crt"
```

Restart MiniVR:

```sh
sudo systemctl restart minivr
```

If Caddy uses a different storage directory, use the actual path to its `root.crt`. The teacher HTTPS page can also auto-detect the usual Caddy root certificate locations when the MiniVR process has permission to read them.

On Windows, Caddy running under the same interactive user as MiniVR is auto-detected from `%APPDATA%\Caddy\pki\authorities\local\root.crt`. If Caddy runs as another account, copy its public `root.crt` into the MiniVR installation directory and set `"caddy_root_cert": "caddy-root.crt"` in `config.json`.

## 5. Update an existing Radxa / Debian 12 installation

The HTTPS link is also shown on the local MiniVR home page, not only in the teacher classroom toolbar. When upgrading an existing installation, pulling Git changes alone does not replace files already copied into `/opt/minivr-server`.

From the repository directory on Radxa:

```sh
cd ~/minivr
git pull origin main
sudo sh server-native/scripts/deploy-local.sh
```

The deploy script builds the native server for the current ARM64 device, copies the updated executable and all local HTML/assets into `/opt/minivr-server`, and restarts the `minivr` systemd service. It deliberately does not overwrite `config.json`, the SQLite database, voice recordings, or panorama files.

If the installed application directory differs from `/opt/minivr-server`, pass its actual path:

```sh
sudo APP_DIR=/your/minivr/install/path sh server-native/scripts/deploy-local.sh
```

If MiniVR is launched manually from the repository rather than through the systemd service, run `sh server-native/scripts/build.sh` and restart the process using the same command you normally use.

## 6. Download and install the certificate on client devices

Sign in to the local MiniVR server as a teacher, open **HTTPS / Сертификат**, check that the certificate is detected, and download `minivr-local-root.crt`.

- **Windows:** open the file, choose Install Certificate, select Local Machine, then place it in **Trusted Root Certification Authorities**.
- **Android:** open Settings → Security → Encryption & credentials → Install a certificate → CA certificate (menu wording varies by vendor), then select the downloaded file.
- **Ubuntu/Linux:** copy it to `/usr/local/share/ca-certificates/minivr-local-root.crt` and run `sudo update-ca-certificates`.

Install the certificate only on devices you control. Android apps may not automatically trust user-installed CAs; a native app can require additional trust configuration.

## Security notes

- The download endpoint is available only to an authenticated local teacher.
- Only a validated public X.509 certificate is returned. Private keys such as `root.key` are never exposed.
- The Caddy admin API must not be published to the LAN or Internet.
- Do not expose the native MiniVR HTTP or WebSocket ports when using Caddy as the secure entry point.
- If the local CA is regenerated, download and install the new root certificate on client devices.

# MiniVR Data Integrity Audit

Read-only utility for checking SQLite media references against the configured `public` directory.

## Requirements
- Python 3.9+
- No third-party packages

## Windows (PowerShell)
From `server-native`:

```powershell
py .\tools\audit_integrity.py --db .\backup\data\minivr.sqlite --media .\backup\public --out .\backup\audit-report
```

## Linux
```bash
python3 tools/audit_integrity.py --db data/minivr.sqlite --media public --out audit-report
```

Creates `audit-report.html` (filterable report) and `audit-report.csv`.
- **MISSING**: a database text reference points to a media filename that does not exist.
- **UNREFERENCED**: a file whose basename was not found in scanned SQLite text fields. This is a candidate only; do not delete automatically.

The SQLite database is opened with `mode=ro`. The tool never modifies the database or media files. It scans text columns across all tables and recognizes common image, audio, video, and 3D asset extensions. Remote URLs and data/blob URLs are ignored.

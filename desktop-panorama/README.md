# MiniVR Desktop Panorama
Windows/Linux desktop client using Python 3.12 and PySide6 Qt WebEngine. Uses the existing authenticated administration pages and save/upload endpoints, not a separate effects implementation. All current admin controls are available; no passwords stored by the Python client. HTTPS required, certificates are validated by Qt.
 
## Windows
Run start.bat. Install Python 3.12 first. build.bat produces a portable folder in dist/MiniVR-Panorama (keep the entire folder, including WebEngine resources).
 
## Linux
python3 -m venv .venv && . .venv/bin/activate
pip install -r requirements.txt
python main.py
 
## Preview mode
Deploy the corresponding PHP changes to the website first. The desktop user-agent switches the panorama editor's photo backgrounds to a server-generated preview (up to 2048 px, same aspect ratio). With no Imagick, existing card thumbnails are used, otherwise a small original only if already within the limit. Existing depth maps still use their normal editor paths and size. Original download, actual viewer, new file upload and server-side mirror/resize remain full-quality explicit operations. Preview is never saved as original. AI generation runs using the preview in desktop mode; Chromium/WebGL/AI support depends on the local Qt build and GPU. Other admin pages (gallery, tours, 3D management) are shared unchanged and may request larger images. Preview cache stored in data/editor-previews, counted in storage statistics; remove that folder when needed (regenerated automatically). This is an embedded web editor, not a separate native image editing engine. Requires live site connection. No device or production server test yet.

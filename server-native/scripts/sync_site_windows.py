#!/usr/bin/env python3
"""Pull a private website snapshot and media over HTTPS; no remote MySQL access."""
import zipfile, argparse, base64, getpass, json, os, pathlib, shutil, sqlite3, tempfile, time
from urllib.request import Request, build_opener, HTTPRedirectHandler
from urllib.parse import urlencode, urlsplit
TABLES=('panoramas','tour_categories','tours','tour_scenes','hotspots','music_tracks','panorama_3d_objects','users','teaching_groups','teaching_members','edu_items','edu_tour_settings')
def qi(s): return '"'+s.replace('"','""')+'"'
class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self,*args,**kwargs): return None
def request(site,token,**params):
    return build_opener(NoRedirect()).open(Request(site+'/api/native-sync.php?'+urlencode(params),headers={'X-MiniVR-Sync-Token':token,'Accept-Encoding':'identity'}),timeout=600)
def records(stream):
    for line in stream: yield json.loads(line)
def snapshot(site,token,out,schema):
    from contextlib import closing
    with closing(sqlite3.connect(out)) as db:
        snapshot_db(site,token,db,schema)
def snapshot_db(site,token,db,schema):
    db.executescript(schema.read_text(encoding='utf-8')); db.execute('BEGIN')
    seen=set(); current=None; count=0; ended=False
    with request(site,token,action='database') as stream:
        for i,r in enumerate(records(stream)):
            t=r['type']
            if i==0:
                if t!='header' or r['version']!=1: raise ValueError('Protocol mismatch')
                continue
            if ended: raise ValueError('Unexpected data after end')
            if t=='table' and current is None:
                current=r['name']; columns=r['columns']; count=0
                if current in seen: raise ValueError('Duplicate table')
                seen.add(current)
                if current in TABLES:
                    dest={x[1] for x in db.execute('PRAGMA table_info('+qi(current)+')')}
                    for col in columns:
                        if col not in dest: db.execute('ALTER TABLE '+qi(current)+' ADD COLUMN '+qi(col))
                else:
                    db.execute('CREATE TABLE '+qi(current)+' ('+','.join(qi(c) for c in columns)+')')
                insert='INSERT INTO '+qi(current)+' ('+','.join(map(qi,columns))+') VALUES ('+','.join('?' for _ in columns)+')'
            elif t=='row' and current is not None:
                row=r['data']; vals=[base64.b64decode(row[c]['base64']) if isinstance(row[c],dict) else row[c] for c in columns]
                db.execute(insert,vals); count+=1
            elif t=='end_table' and current is not None:
                if count!=r['count']: raise ValueError('Row count mismatch')
                print(current,count,flush=True); current=None
            elif t=='end' and current is None: ended=True
            else: raise ValueError('Unexpected database record')
    if not ended or not {'panoramas','tour_categories','tours','tour_scenes','panorama_3d_objects','music_tracks','users','teaching_groups','teaching_members'}.issubset(seen): raise ValueError('Incomplete database snapshot')
    for table,col,ref in [('tour_scenes','tour_id','tours'),('tour_scenes','panorama_id','panoramas'),('teaching_members','student_id','users'),('teaching_members','group_id','teaching_groups')]:
        n=db.execute(f'SELECT COUNT(*) FROM {table} t LEFT JOIN {ref} r ON r.id=t.{col} WHERE r.id IS NULL').fetchone()[0]
        if n: print(f'WARNING: {table}: {n} orphaned rows retained in snapshot',flush=True)
    db.commit()
    if db.execute('PRAGMA integrity_check').fetchone()[0]!='ok': raise ValueError('SQLite integrity check failed')
def media(site,token,root,delay):
    root.mkdir(parents=True,exist_ok=True)
    def destination(r):
        raw=r['path']; rel=pathlib.PurePosixPath(raw)
        if rel.is_absolute() or not rel.parts or rel.parts[0] not in ('uploads','tiles') or any(p.startswith('.') or p.endswith(('.', ' ')) or any(ch in p for ch in '\\:<>"|?*') or pathlib.PureWindowsPath(p).is_reserved() for p in rel.parts) or str(rel)!=raw:
            raise ValueError('Unsafe media path')
        dest=root.joinpath(*rel.parts)
        if not dest.resolve().is_relative_to(root.resolve()): raise ValueError('Media path escapes root')
        return dest
    def download(r):
        files=r['files']; expected={f['path']:f for f in files}
        if len(expected)!=len(files): raise ValueError('Duplicate archive path')
        changed=[]
        for f in files:
            d=destination(f)
            if not d.is_file() or d.stat().st_size!=int(f['size']) or int(d.stat().st_mtime)!=int(f['mtime']): changed.append(f)
        if not changed: return 0
        for attempt in range(3):
            try:
                with tempfile.TemporaryDirectory(prefix='minivr-archive-',dir=root) as temp:
                    temp=pathlib.Path(temp); archive=temp/'bundle.zip'
                    with request(site,token,action='archive',key=r['key'],version=r['version']) as stream:
                        if stream.headers.get('X-MiniVR-Archive-Version')!=r['version']: raise IOError('Archive version mismatch')
                        length=int(stream.headers['Content-Length'])
                        with archive.open('wb') as f: shutil.copyfileobj(stream,f,1024*1024)
                    if archive.stat().st_size!=length: raise IOError('Incomplete archive')
                    with zipfile.ZipFile(archive) as z:
                        entries=z.infolist()
                        if len(entries)!=len(expected) or {x.filename for x in entries}!=set(expected): raise ValueError('Archive file list mismatch')
                        for entry in entries:
                            if entry.file_size!=int(expected[entry.filename]['size']) or entry.is_dir(): raise ValueError('Archive size mismatch')
                        # Extract all changed files to staging; CRC is checked on reading.
                        for i,f in enumerate(changed):
                            with z.open(f['path']) as src,(temp/str(i)).open('wb') as dst: shutil.copyfileobj(src,dst,1024*1024)
                            if (temp/str(i)).stat().st_size!=int(f['size']): raise IOError('Incomplete extraction')
                        for i,f in enumerate(changed):
                            d=destination(f); d.parent.mkdir(parents=True,exist_ok=True)
                            staged=temp/str(i);staged.chmod(0o644);os.utime(staged,(int(f['mtime']),int(f['mtime'])));os.replace(staged,d)
                    print(r['key'],f'{length/1048576:.1f} MiB',flush=True)
                    return length
            except Exception:
                if attempt==2: raise
                print(f'Ошибка архива; повтор через {delay} сек.',flush=True)
                time.sleep(delay)
    # Close the manifest HTTP request before downloading any archives.
    with request(site,token,action='archives') as stream:
        it=records(stream)
        if next(it)!={'type':'header','version':1}: raise ValueError('Protocol mismatch')
        archives=[]; ended=False
        for r in it:
            if r['type']=='end': ended=True;break
            if r['type']!='archive': raise ValueError('Unexpected archive record')
            archives.append(r)
        if not ended: raise ValueError('Incomplete archive manifest')
    total=0
    for i,r in enumerate(archives,1):
        print(f'[{i}/{len(archives)}] {r["key"]}',flush=True)
        size=download(r);total+=size
        if size:
            print(f'Пауза {delay} сек. для отдыха сервера...',flush=True)
            time.sleep(delay)
        else: print('Уже скачано, пропуск.',flush=True)
    print(f'Готово: {len(archives)} архивов; скачано {total/1048576:.1f} МиБ',flush=True)

def main():
    import re, msvcrt
    p=argparse.ArgumentParser(description='MiniVR: загрузка SQLite и архивов для Windows')
    p.add_argument('--site',default='https://vr.specdpo.ru')
    p.add_argument('--output',type=pathlib.Path,default=pathlib.Path.home()/'MiniVR-backup')
    p.add_argument('--delay',type=int,default=20)
    p.add_argument('--schema',type=pathlib.Path,default=pathlib.Path(__file__).resolve().parents[1]/'schema.sql')
    a=p.parse_args()
    if a.delay<0:p.error('Delay must be nonnegative')
    site=a.site.rstrip('/');u=urlsplit(site)
    if u.scheme!='https' or not u.hostname or u.username or u.password or u.query or u.fragment or u.path:p.error('HTTPS site origin required')
    root=a.output.resolve();root.mkdir(parents=True,exist_ok=True)
    token=getpass.getpass('Токен синхронизации сайта: ').strip()
    if not re.fullmatch('[a-f0-9]{64}',token):p.error('Expected 64 lowercase hex characters')
    with (root/'sync.lock').open('a+b') as lock:
        lock.seek(0,os.SEEK_END)
        if lock.tell()==0:lock.write(b'0');lock.flush()
        lock.seek(0)
        try:msvcrt.locking(lock.fileno(),msvcrt.LK_NBLCK,1)
        except OSError:raise SystemExit('Другая синхронизация уже запущена')
        fd,name=tempfile.mkstemp(dir=root,suffix='.sqlite');os.close(fd);tmp=pathlib.Path(name)
        try:
            print('Скачивание базы данных...',flush=True)
            snapshot(site,token,tmp,a.schema)
            print(f'Пауза {a.delay} сек. перед архивами.',flush=True);time.sleep(a.delay)
            media(site,token,root/'public',a.delay)
            final=root/'minivr.sqlite'
            os.replace(tmp,final)
            print('База:',final,flush=True)
            print('Медиаматериалы:',root/'public',flush=True)
        finally:tmp.unlink(missing_ok=True)

if __name__=='__main__':
    try:main()
    except KeyboardInterrupt:raise SystemExit('Остановлено. Готовые файлы сохраняются.')
    except Exception as e:raise SystemExit('Ошибка: '+str(e))

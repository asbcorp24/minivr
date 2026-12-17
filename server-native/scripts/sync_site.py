#!/usr/bin/env python3
"""Pull a private website snapshot and media over HTTPS; no remote MySQL access."""
import zipfile, argparse, base64, datetime, fcntl, getpass, json, os, pathlib, shutil, sqlite3, subprocess, tempfile, time
from urllib.request import Request, build_opener, HTTPRedirectHandler
from urllib.parse import urlencode, urlsplit
from concurrent.futures import ThreadPoolExecutor
ROOT=pathlib.Path('/var/lib/minivr-sync')
TABLES=('panoramas','tour_categories','tours','tour_scenes','hotspots','music_tracks','panorama_3d_objects','users','teaching_groups','teaching_members')
def qi(s): return '"'+s.replace('"','""')+'"'
class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self,*args,**kwargs): return None
def request(site,token,**params):
    return build_opener(NoRedirect()).open(Request(site+'/api/native-sync.php?'+urlencode(params),headers={'X-MiniVR-Sync-Token':token,'Accept-Encoding':'identity'}),timeout=600)
def records(stream):
    for line in stream: yield json.loads(line)
def snapshot(site,token,out,schema):
    db=sqlite3.connect(out); db.executescript(schema.read_text(encoding='utf-8')); db.execute('BEGIN')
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
    if not ended or not set(TABLES[:3]+TABLES[6:]).issubset(seen): raise ValueError('Incomplete database snapshot')
    for table,col,ref in [('tour_scenes','tour_id','tours'),('tour_scenes','panorama_id','panoramas'),('teaching_members','student_id','users'),('teaching_members','group_id','teaching_groups')]:
        n=db.execute(f'SELECT COUNT(*) FROM {table} t LEFT JOIN {ref} r ON r.id=t.{col} WHERE r.id IS NULL').fetchone()[0]
        if n: print(f'WARNING: {table}: {n} orphaned rows retained in snapshot',flush=True)
    db.commit()
    if db.execute('PRAGMA integrity_check').fetchone()[0]!='ok': raise ValueError('SQLite integrity check failed')
    db.close()
def media(site,token,root,jobs,delay=20):
    root.mkdir(parents=True,exist_ok=True)
    def destination(r):
        raw=r['path']; rel=pathlib.PurePosixPath(raw)
        if rel.is_absolute() or not rel.parts or rel.parts[0] not in ('uploads','tiles') or any(p.startswith('.') or '\\' in p for p in rel.parts) or str(rel)!=raw:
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
                time.sleep(max(delay,attempt+1))
    with request(site,token,action='archives') as stream:
        it=records(stream)
        if next(it)!={'type':'header','version':1}: raise ValueError('Protocol mismatch')
        archives=[];ended=False
        for r in it:
            if r['type']=='end': ended=True;break
            if r['type']!='archive': raise ValueError('Unexpected archive record')
            archives.append(r)
        if not ended: raise ValueError('Incomplete archive manifest')
    total=0
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for i in range(0,len(archives),jobs):
            batch=archives[i:i+jobs]
            downloaded=sum(pool.map(download,batch));total+=downloaded
            print(f'Archives checked: {min(i+jobs,len(archives))}/{len(archives)}; downloaded: {total/1048576:.1f} MiB',flush=True)
            if downloaded:
                print(f'Server cooldown: {delay} seconds',flush=True)
                time.sleep(delay)
    print(f'Media complete: {len(archives)} archives; {total/1048576:.1f} MiB downloaded',flush=True)
def apply(snapshot_path,config,root):
    import pwd,grp
    dest=pathlib.Path(config['database']); stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    backup=ROOT/('backup-'+stamp+'.sqlite')
    subprocess.run(['systemctl','stop','minivr'],check=True)
    try:
        if dest.exists():
            with sqlite3.connect(dest) as source,sqlite3.connect(backup) as target: source.backup(target)
            backup.chmod(0o600); print('Previous local database:',backup,flush=True)
        fd,name=tempfile.mkstemp(dir=dest.parent,prefix='.sync-');os.close(fd);temp=pathlib.Path(name)
        try:
            shutil.copyfile(snapshot_path,temp);os.chown(temp,pwd.getpwnam('minivr').pw_uid,grp.getgrnam('minivr').gr_gid);temp.chmod(0o640)
            for ext in ('-wal','-shm'): pathlib.Path(str(dest)+ext).unlink(missing_ok=True)
            os.replace(temp,dest)
        finally: temp.unlink(missing_ok=True)
    finally: subprocess.run(['systemctl','start','minivr'],check=True)
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--site',default='https://vr.specdpo.ru');p.add_argument('--setup',action='store_true');p.add_argument('--apply',action='store_true',help='Replace local database, including local users, after backup');p.add_argument('--jobs',type=int,default=1);p.add_argument('--delay',type=int,default=20);p.add_argument('--config',type=pathlib.Path,default=pathlib.Path('/etc/minivr/server.json'));p.add_argument('--output',type=pathlib.Path,help='Standalone download directory (no service required)');a=p.parse_args()
    if a.delay<0:p.error('Delay must be nonnegative')
    if a.apply and a.output:p.error('--apply and --output cannot be combined')
    if os.geteuid()!=0: p.error('Run with sudo')
    site=a.site.rstrip('/');u=urlsplit(site)
    if u.scheme!='https' or not u.hostname or u.username or u.password or u.query or u.fragment or u.path: p.error('HTTPS site origin required')
    os.umask(0o077);ROOT.mkdir(mode=0o700,exist_ok=True)
    with (ROOT/'lock').open('w') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        secret=ROOT/'token'
        if a.setup:
            import re
            token=getpass.getpass('Website sync token: ').strip()
            if not re.fullmatch('[a-f0-9]{64}',token): p.error('Expected 64 lowercase hex characters')
            secret.write_text(token);secret.chmod(0o600);return
        token=secret.read_text().strip()
        if a.apply and not a.config.is_file():
            p.error('Для --apply сначала установите C++ сервер: отсутствует '+str(a.config)+'. Для скачивания без установки уберите --apply.')
        if a.config.is_file() and a.output is None:
            cfg=json.loads(a.config.read_text())
            schema=pathlib.Path(cfg['schema']);root=pathlib.Path(cfg['media_root'])
            final=ROOT/'website.sqlite'
        else:
            cfg=None
            output=(a.output or ROOT/'download').resolve()
            output.mkdir(parents=True,exist_ok=True)
            root=output/'public';final=output/'minivr.sqlite'
            schema=pathlib.Path('/opt/minivr-server/schema.sql')
            print('Standalone download:',output,flush=True)
        if not schema.is_file():
            schema=pathlib.Path(__file__).resolve().parents[1]/'schema.sql'
        if not schema.is_file():
            p.error('Не найден schema.sql. Запустите скрипт из полного репозитория MiniVR или установите сервер.')
        final.parent.mkdir(parents=True,exist_ok=True)
        print('Database destination:',final,flush=True)
        print('Media destination:',root,flush=True)
        fd,name=tempfile.mkstemp(dir=final.parent,suffix='.sqlite');os.close(fd);tmp=pathlib.Path(name)
        try:
            snapshot(site,token,tmp,schema)
            time.sleep(a.delay)
            media(site,token,root,max(1,min(a.jobs,4)),a.delay)
            os.replace(tmp,final)
            print('Website snapshot:',final,flush=True)
            if a.apply: apply(final,cfg,root)
            else: print('Download complete. Database not activated.',flush=True)
        finally: tmp.unlink(missing_ok=True)
if __name__=='__main__': main()

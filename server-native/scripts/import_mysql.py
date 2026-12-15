#!/usr/bin/env python3
"""Import a consistent MySQL snapshot into a NEW SQLite file. No PHP required."""
import argparse, getpass, sqlite3, pathlib, os, tempfile, datetime, decimal
import pymysql

TABLES = ("panoramas", "tours", "tour_scenes", "hotspots", "music_tracks",
          "panorama_3d_objects", "users", "teaching_groups", "teaching_members")
def convert(v):
    if isinstance(v, (datetime.datetime, datetime.date)): return v.isoformat(sep=" ") if isinstance(v, datetime.datetime) else v.isoformat()
    if isinstance(v, decimal.Decimal): return float(v)
    return v

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--host",default="127.0.0.1")
    p.add_argument("--port",type=int,default=3306)
    p.add_argument("--user",required=True)
    p.add_argument("--database",required=True)
    p.add_argument("--output",required=True,type=pathlib.Path)
    a=p.parse_args()
    if a.output.exists(): p.error("Output already exists; choose a new filename")
    a.output.parent.mkdir(parents=True,exist_ok=True)
    fd,name=tempfile.mkstemp(prefix=".import-",dir=a.output.parent)
    os.close(fd)
    try:
        source=pymysql.connect(host=a.host,port=a.port,user=a.user,password=getpass.getpass("MySQL password: "),database=a.database,charset="utf8mb4",autocommit=False)
        try:
            with source.cursor() as c:
                c.execute("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ")
                c.execute("START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY")
                c.execute("SHOW TABLES")
                available={r[0] for r in c.fetchall()}
            with sqlite3.connect(name) as target:
                target.executescript((pathlib.Path(__file__).resolve().parents[1]/"schema.sql").read_text())
                target.execute("BEGIN")
                for table in TABLES:
                    if table not in available:
                        if table in ("panoramas","tours","tour_scenes","users","teaching_groups","teaching_members"): raise RuntimeError("Missing "+table)
                        continue
                    with source.cursor(pymysql.cursors.SSCursor) as c:
                        c.execute("SELECT * FROM `"+table+"`")
                        dest={r[1] for r in target.execute('PRAGMA table_info("'+table+'")')}
                        fields=[(i,x[0]) for i,x in enumerate(c.description) if x[0] in dest]
                        sql='INSERT INTO "'+table+'" ('+','.join('"'+k+'"' for _,k in fields)+') VALUES ('+','.join('?' for _ in fields)+')'
                        count=0
                        while True:
                            rows=c.fetchmany(500)
                            if not rows: break
                            target.executemany(sql,([convert(row[i]) for i,_ in fields] for row in rows))
                            count+=len(rows)
                        print(table,count)
                for table,col,ref in (("tour_scenes","tour_id","tours"),("tour_scenes","panorama_id","panoramas"),("teaching_members","student_id","users"),("teaching_members","group_id","teaching_groups")):
                    n=target.execute(f"SELECT COUNT(*) FROM {table} t LEFT JOIN {ref} r ON r.id=t.{col} WHERE r.id IS NULL").fetchone()[0]
                    if n: raise RuntimeError(f"{table}: {n} orphaned rows")
                if target.execute("PRAGMA integrity_check").fetchone()[0]!="ok": raise RuntimeError("SQLite integrity check failed")
            source.rollback()
        finally: source.close()
        os.link(name,a.output)
        print("Created",a.output,"; copy media separately, configure group_id and install with service stopped")
    finally:
        pathlib.Path(name).unlink(missing_ok=True)
if __name__=="__main__": main()

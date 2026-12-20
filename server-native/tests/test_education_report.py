#!/usr/bin/env python3
"""Regression test for the native classroom final-test report aggregation."""
import sqlite3

SQL = """
SELECT u.id student_id,u.display_name,
COUNT(DISTINCT e.id) total,
COUNT(DISTINCT a.item_id) answered,
COALESCE(SUM(CASE WHEN a.correct=1 THEN 1 ELSE 0 END),0) correct,
COALESCE(SUM(a.points),0) points
FROM teaching_members m JOIN users u ON u.id=m.student_id
LEFT JOIN edu_items e ON e.tour_id=? AND e.scene_id=0 AND e.kind='quiz'
LEFT JOIN (
 SELECT item_id,student_id,group_id,tour_id,lesson,
 MAX(correct) correct,MAX(points) points
 FROM edu_attempts
 WHERE group_id=? AND tour_id=? AND lesson=?
 GROUP BY item_id,student_id,group_id,tour_id,lesson
) a ON a.item_id=e.id AND a.student_id=u.id AND a.group_id=m.group_id
WHERE m.group_id=? AND u.role='student'
GROUP BY u.id,u.display_name ORDER BY u.display_name
"""

def main():
    db = sqlite3.connect(":memory:")
    db.executescript("""
      CREATE TABLE users(id INTEGER PRIMARY KEY,display_name TEXT,role TEXT);
      CREATE TABLE teaching_members(group_id INTEGER,student_id INTEGER);
      CREATE TABLE edu_items(id INTEGER PRIMARY KEY,tour_id INTEGER,scene_id INTEGER,kind TEXT);
      CREATE TABLE edu_attempts(item_id INTEGER,student_id INTEGER,group_id INTEGER,tour_id INTEGER,lesson TEXT,correct INTEGER,points INTEGER);
      INSERT INTO users VALUES(1,'Алексей','student'),(2,'Борис','student'),(3,'Вера','student'),(4,'Преподаватель','teacher');
      INSERT INTO teaching_members VALUES(7,1),(7,2),(7,3);
      INSERT INTO edu_items VALUES(101,55,0,'quiz'),(102,55,0,'quiz'),(103,55,12,'quiz');
      INSERT INTO edu_attempts VALUES
        (101,1,7,55,'lesson-a',0,0),
        (101,1,7,55,'lesson-a',1,2),
        (102,1,7,55,'lesson-a',1,3),
        (101,2,7,55,'lesson-a',0,0),
        (103,1,7,55,'lesson-a',1,5);
    """)
    rows = db.execute(SQL, (55, 7, 55, "lesson-a", 7)).fetchall()
    assert rows == [
        (1, "Алексей", 2, 2, 2, 5),
        (2, "Борис", 2, 1, 0, 0),
        (3, "Вера", 2, 0, 0, 0),
    ], rows
    print("Native education report aggregation: OK")

if __name__ == "__main__":
    main()

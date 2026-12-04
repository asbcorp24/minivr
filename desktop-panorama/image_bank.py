"""Local image catalogue. Original files are never copied or uploaded by the bank."""
import os
import sqlite3
from pathlib import Path
from PySide6.QtCore import Qt, QSize, QStandardPaths, QTimer
from PySide6.QtGui import QImageReader, QIcon, QPixmap
from PySide6.QtWidgets import (QDialog, QVBoxLayout, QHBoxLayout, QPushButton, QLabel,
    QFileDialog, QListWidget, QListWidgetItem, QListView, QLineEdit, QComboBox,
    QMessageBox, QAbstractItemView, QApplication)

EXTENSIONS = {".jpg", ".jpeg", ".png", ".webp"}

class ImageBank:
    def __init__(self):
        self.root = Path(QStandardPaths.writableLocation(QStandardPaths.StandardLocation.AppLocalDataLocation)) / "image-bank"
        self.root.mkdir(parents=True, exist_ok=True)
        self.db = sqlite3.connect(self.root / "catalog.sqlite")
        self.db.row_factory = sqlite3.Row
        self.db.execute("""CREATE TABLE IF NOT EXISTS images (
            id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, name TEXT NOT NULL,
            bytes INTEGER NOT NULL, width INTEGER NOT NULL, height INTEGER NOT NULL,
            mtime INTEGER NOT NULL, selected_count INTEGER NOT NULL DEFAULT 0)""")
        self.db.commit()

    def add(self, paths):
        added = 0
        for path in paths:
            p = Path(path)
            if p.suffix.lower() not in EXTENSIONS:
                continue
            try:
                p = p.resolve(strict=True)
                if not p.is_file():
                    continue
                stat = p.stat()
                reader = QImageReader(str(p))
                size = reader.size()
                if not size.isValid():
                    continue
                cur = self.db.execute("INSERT OR IGNORE INTO images(path,name,bytes,width,height,mtime) VALUES(?,?,?,?,?,?)",
                    (str(p),p.name,stat.st_size,size.width(),size.height(),stat.st_mtime_ns))
                added += cur.rowcount
                self.db.execute("UPDATE images SET bytes=?,width=?,height=?,mtime=? WHERE path=?",
                    (stat.st_size,size.width(),size.height(),stat.st_mtime_ns,str(p)))
            except (OSError, ValueError):
                continue
        self.db.commit()
        return added

    def rows(self, search, order, unused):
        sorts = {"name":"name COLLATE NOCASE ASC,id", "size":"bytes DESC,id", "resolution":"width*height DESC,id", "new":"id DESC"}
        sql = "SELECT * FROM images WHERE 1=1"
        if unused:
            sql += " AND selected_count=0"
        sql += " ORDER BY "+sorts.get(order,"new")
        return [r for r in self.db.execute(sql) if search.casefold() in (r["name"]+" "+r["path"]).casefold()]

    def thumbnail(self, row):
        path = self.root / ("%s-%s.jpg" % (row["id"],row["mtime"]))
        if path.exists():
            return QIcon(str(path))
        reader = QImageReader(row["path"])
        size = reader.size()
        if size.isValid():
            reader.setScaledSize(size.scaled(QSize(240,140),Qt.AspectRatioMode.KeepAspectRatio))
            image = reader.read()
            if not image.isNull():
                image.save(str(path),"JPEG",80)
                return QIcon(QPixmap.fromImage(image))
        return QIcon()

    def selected(self, path):
        self.db.execute("UPDATE images SET selected_count=selected_count+1 WHERE path=?",(path,))
        self.db.commit()

class BankDialog(QDialog):
    def __init__(self, bank, parent=None, multiple=False, picking=False):
        super().__init__(parent)
        self.bank, self.multiple, self.picking = bank, multiple, picking
        self.paths = []
        self.setWindowTitle("Банк изображений MiniVR")
        self.resize(1050,720)
        self.setAcceptDrops(True)
        root = QVBoxLayout(self)
        bar = QHBoxLayout()
        for label, fn in [("Добавить файлы",self.add_files),("Добавить папку",self.add_folder),("Убрать из банка",self.remove)]:
            b=QPushButton(label);b.clicked.connect(fn);bar.addWidget(b)
        root.addLayout(bar)
        filters=QHBoxLayout()
        self.search=QLineEdit();self.search.setPlaceholderText("Поиск по названию и пути")
        self.sort=QComboBox()
        for title,key in [("Сначала новые","new"),("Название","name"),("Размер","size"),("Разрешение","resolution")]:
            self.sort.addItem(title,key)
        self.usage=QComboBox();self.usage.addItems(["Все изображения","Ещё не выбирались"])
        for widget in (self.search,self.sort,self.usage):filters.addWidget(widget)
        root.addLayout(filters)
        self.list=QListWidget();self.list.setViewMode(QListView.ViewMode.IconMode)
        self.list.setIconSize(QSize(220,120));self.list.setGridSize(QSize(245,180))
        self.list.setResizeMode(QListView.ResizeMode.Adjust)
        self.list.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection if multiple or not picking else QAbstractItemView.SelectionMode.SingleSelection)
        self.list.setWordWrap(True);self.list.setAcceptDrops(False);root.addWidget(self.list)
        self.status=QLabel();root.addWidget(self.status)
        buttons=QHBoxLayout()
        if picking:
            choose=QPushButton("Выбрать изображение" if not multiple else "Выбрать изображения")
            choose.clicked.connect(self.choose);buttons.addWidget(choose)
            self.list.itemDoubleClicked.connect(lambda _:self.choose())
        close=QPushButton("Закрыть");close.clicked.connect(self.reject);buttons.addWidget(close)
        root.addLayout(buttons)
        self.timer=QTimer(self);self.timer.setSingleShot(True);self.timer.timeout.connect(self.refresh)
        self.search.textChanged.connect(lambda:self.timer.start(180))
        self.sort.currentIndexChanged.connect(self.refresh);self.usage.currentIndexChanged.connect(self.refresh)
        self.generation=0;self.refresh()

    def refresh(self, *_):
        self.generation+=1;generation=self.generation
        self.list.clear()
        rows=self.bank.rows(self.search.text(),self.sort.currentData(),self.usage.currentIndex()==1)
        self.status.setText(f"Изображений: {len(rows)} · добавление не загружает файлы на сайт")
        def batch(start=0):
            if generation!=self.generation or not self.isVisible() and start:
                return
            for row in rows[start:start+20]:
                exists=Path(row["path"]).is_file()
                label=f'{row["name"]}\n{row["width"]} × {row["height"]} · {row["bytes"]/1048576:.1f} МБ'
                if row["selected_count"]:label+=" · выбиралось"
                if not exists:label+=" · файл отсутствует"
                item=QListWidgetItem(self.bank.thumbnail(row) if exists else QIcon(),label)
                item.setData(Qt.ItemDataRole.UserRole,row["path"]);item.setToolTip(row["path"])
                self.list.addItem(item)
            if start+20<len(rows):QTimer.singleShot(0,lambda:batch(start+20))
        batch()

    def add_paths(self, paths):
        expanded=[]
        for path in paths:
            p=Path(path)
            if p.is_dir():
                for root,dirs,files in os.walk(p,followlinks=False):
                    expanded.extend(str(Path(root)/name) for name in files if Path(name).suffix.lower() in EXTENSIONS)
            else:expanded.append(str(p))
        self.bank.add(expanded);self.refresh()

    def add_files(self):
        paths,_=QFileDialog.getOpenFileNames(self,"Добавить изображения","","Изображения (*.jpg *.jpeg *.png *.webp)")
        if paths:self.add_paths(paths)

    def add_folder(self):
        path=QFileDialog.getExistingDirectory(self,"Добавить папку")
        if path:self.add_paths([path])

    def dragEnterEvent(self,event):
        if event.mimeData().hasUrls():event.acceptProposedAction()

    def dropEvent(self,event):
        self.add_paths([u.toLocalFile() for u in event.mimeData().urls() if u.isLocalFile()])
        event.acceptProposedAction()

    def remove(self):
        paths=[i.data(Qt.ItemDataRole.UserRole) for i in self.list.selectedItems()]
        if not paths:return
        if QMessageBox.question(self,"Банк","Убрать выбранные записи? Исходные файлы останутся на диске.")!=QMessageBox.StandardButton.Yes:return
        self.bank.db.executemany("DELETE FROM images WHERE path=?",[(p,) for p in paths])
        self.bank.db.commit();self.refresh()

    def choose(self):
        paths=[i.data(Qt.ItemDataRole.UserRole) for i in self.list.selectedItems()]
        if not paths:return
        if any(not Path(p).is_file() for p in paths):
            QMessageBox.warning(self,"Банк","Один из файлов отсутствует на диске.");return
        self.paths=paths if self.multiple else paths[:1]
        for p in self.paths:self.bank.selected(p)
        self.accept()

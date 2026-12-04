"""MiniVR desktop administration client. The shared site editor runs in Qt WebEngine."""
import sys
from pathlib import Path
from PySide6.QtCore import QUrl, QSettings, QStandardPaths
from PySide6.QtGui import QAction
from PySide6.QtWidgets import (QApplication, QMainWindow, QToolBar, QInputDialog,
                               QFileDialog, QMessageBox, QLabel)
from PySide6.QtWebEngineCore import QWebEngineProfile, QWebEnginePage, QWebEngineSettings
from PySide6.QtWebEngineWidgets import QWebEngineView

from image_bank import ImageBank, BankDialog

DEFAULT_URL = "https://vr.specdpo.ru"

class SitePage(QWebEnginePage):
    def __init__(self, profile, parent):
        super().__init__(profile, parent)
        self.window = parent
    def acceptNavigationRequest(self, url, kind, is_main_frame):
        if not is_main_frame:
            return True
        if url.scheme() == "https" and self.window.same_origin(url):
            return True
        if url.scheme() == "about":
            return True
        self.window.statusBar().showMessage("Переход за пределы сервера заблокирован", 5000)
        return False
    def chooseFiles(self, mode, oldFiles, acceptedMimeTypes):
        # Qt hands chosen paths directly to the real HTML file input. No base64,
        # script bridge or automatic upload is required.
        allowed = any(str(t).lower().startswith("image/") or str(t).lower() in (".jpg",".jpeg",".png",".webp") for t in acceptedMimeTypes)
        if not self.window.same_origin(self.url()) or self.url().path() not in ("/admin/panorama.php","/admin/gallery.php") or not allowed:
            return super().chooseFiles(mode, oldFiles, acceptedMimeTypes)
        choice = QMessageBox(self.window)
        choice.setWindowTitle("Выбор изображения")
        choice.setText("Откуда выбрать изображение?")
        bank = choice.addButton("Из банка", QMessageBox.ButtonRole.AcceptRole)
        disk = choice.addButton("С компьютера", QMessageBox.ButtonRole.ActionRole)
        choice.addButton(QMessageBox.StandardButton.Cancel)
        choice.exec()
        if choice.clickedButton() == bank:
            dialog = BankDialog(self.window.bank, self.window,
                multiple=mode==QWebEnginePage.FileSelectionMode.FileSelectOpenMultiple, picking=True)
            if dialog.exec():
                return dialog.paths
            return []
        if choice.clickedButton() == disk:
            return super().chooseFiles(mode, oldFiles, acceptedMimeTypes)
        return []
    def createWindow(self, kind):
        # Open admin links in the same desktop client, keeping the same authenticated session.
        return self

class Window(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("MiniVR — управление панорамами")
        self.resize(1500, 950)
        self.bank = ImageBank()
        self.config = QSettings("MiniVR", "DesktopPanorama")
        self.base = QUrl(self.config.value("server", DEFAULT_URL))
        self.profile = QWebEngineProfile("MiniVRDesktop", self)
        self.profile.setHttpUserAgent(self.profile.httpUserAgent()+" MiniVRDesktop/1.0")
        self.profile.setPersistentCookiesPolicy(QWebEngineProfile.PersistentCookiesPolicy.NoPersistentCookies)
        self.profile.downloadRequested.connect(self.download)
        self.view = QWebEngineView()
        self.page = SitePage(self.profile, self)
        self.view.setPage(self.page)
        self.view.settings().setAttribute(QWebEngineSettings.WebAttribute.FullScreenSupportEnabled, True)
        self.page.fullScreenRequested.connect(self.fullscreen)
        self.setCentralWidget(self.view)
        bar = QToolBar("MiniVR")
        bar.setMovable(False)
        self.addToolBar(bar)
        for title, fn in [
            ("Банк изображений", self.open_bank),
            ("Панорамы", lambda: self.go("/admin/")),
            ("Загрузить", lambda: self.go("/admin/panorama.php")),
            ("Галерея", lambda: self.go("/admin/gallery.php")),
            ("Экскурсии", lambda: self.go("/admin/tours.php")),
            ("Статистика", lambda: self.go("/admin/storage.php")),
            ("Назад", self.view.back), ("Вперёд", self.view.forward),
            ("Обновить", self.view.reload), ("Сервер", self.server),
            ("Выход", lambda: self.go("/admin/?logout=1")),
        ]:
            action=QAction(title,self);action.triggered.connect(fn);bar.addAction(action)
        self.progress=QLabel("Предпросмотр до 2048 px")
        self.statusBar().addPermanentWidget(self.progress)
        self.view.loadProgress.connect(lambda n:self.statusBar().showMessage(f"Загрузка страницы: {n}%"))
        self.view.loadFinished.connect(lambda ok:self.statusBar().showMessage("Готово" if ok else "Не удалось загрузить страницу",5000))
        self.go("/admin/")
    def open_bank(self):
        BankDialog(self.bank,self).exec()
    def same_origin(self, url):
        return (url.scheme(),url.host(),url.port(443))==(self.base.scheme(),self.base.host(),self.base.port(443))
    def go(self, path):
        self.view.load(self.base.resolved(QUrl(path)))
    def server(self):
        value,ok=QInputDialog.getText(self,"Сервер MiniVR","HTTPS адрес:",text=self.base.toString())
        if not ok:return
        url=QUrl(value.strip())
        if url.scheme()!="https" or not url.host() or url.userInfo() or url.query() or url.fragment():
            QMessageBox.warning(self,"Адрес","Укажите HTTPS адрес без логина и параметров.");return
        url.setPath("")
        self.base=url;self.config.setValue("server",url.toString());self.go("/admin/")
    def download(self, request):
        path,_=QFileDialog.getSaveFileName(self,"Сохранить файл",str(Path(QStandardPaths.writableLocation(QStandardPaths.StandardLocation.DownloadLocation))/request.suggestedFileName()))
        if not path:request.cancel();return
        p=Path(path);request.setDownloadDirectory(str(p.parent));request.setDownloadFileName(p.name);request.accept()
        request.receivedBytesChanged.connect(lambda:self.progress.setText(f"Скачано: {request.receivedBytes()/1048576:.1f} МБ"))
        request.isFinishedChanged.connect(lambda:self.progress.setText("Загрузка завершена" if request.state()==request.DownloadState.DownloadCompleted else "Загрузка прервана"))
    def fullscreen(self, request):
        request.accept()
        if request.toggleOn():self.showFullScreen()
        else:self.showNormal()

if __name__=="__main__":
    app=QApplication(sys.argv)
    app.setApplicationName("MiniVR Desktop")
    app.setOrganizationName("MiniVR")
    app.setStyle("Fusion")
    window=Window();window.show()
    sys.exit(app.exec())

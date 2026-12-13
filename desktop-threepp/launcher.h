#pragma once
#include <QtWidgets>
#include <QtNetwork>
struct LaunchScene{QString photo,depth;QJsonObject effects;};
inline LaunchScene selectScene(){
 LaunchScene result;QDialog dlg;dlg.setWindowTitle("MiniVR ThreePP — выбор панорамы");dlg.resize(680,540);
 QVBoxLayout layout(&dlg);QPushButton local("Открыть локальную панораму"),catalog("Загрузить каталог vr.specdpo.ru");QLineEdit search;search.setPlaceholderText("Поиск панорамы");QListWidget list;QLabel status("Выберите источник");QPushButton open("Открыть выбранную");open.setEnabled(false);
 layout.addWidget(&local);layout.addWidget(&catalog);layout.addWidget(&search);layout.addWidget(&list);layout.addWidget(&status);layout.addWidget(&open);
 QNetworkAccessManager net;QUrl base("https://vr.specdpo.ru");QString root=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);if(root.isEmpty())root=QDir::tempPath()+"/minivr-threepp";root+="/downloads";QDir().mkpath(root);
 auto *cache=new QNetworkDiskCache(&net);cache->setCacheDirectory(root+"/http");cache->setMaximumCacheSize(2LL*1024*1024*1024);net.setCache(cache);
 bool busy=false;
 auto get=[&](QUrl url,qint64 limit)->QByteArray{
 if(url.scheme()!="https"||url.host()!=base.host()||url.port(443)!=443)return {};
 QNetworkRequest req(url);req.setTransferTimeout(60000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::PreferCache);
 QNetworkReply *r=net.get(req);QEventLoop loop;QByteArray bytes;bool oversized=false;
 auto consume=[&]{bytes+=r->readAll();if(bytes.size()>limit){oversized=true;r->abort();}};
 QObject::connect(r,&QNetworkReply::readyRead,&loop,consume);QObject::connect(r,&QNetworkReply::finished,&loop,&QEventLoop::quit);if(!r->isFinished())loop.exec();consume();
 bool ok=!oversized&&r->error()==QNetworkReply::NoError;status.setText(QString("[%1] %2").arg(r->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool()?"КЕШ":"САЙТ").arg(url.fileName()));r->deleteLater();return ok?bytes:QByteArray{};
 };
 auto save=[&](QString url)->QString{if(url.isEmpty())return {};auto u=base.resolved(QUrl(url));auto bytes=get(u,256LL*1024*1024);if(bytes.isEmpty())return {};auto name=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());QString file=root+"/"+name+".img";if(!QFileInfo::exists(file)){QSaveFile out(file);if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())return {};}return file;};
 auto toggle=[&](bool active){busy=active;local.setEnabled(!active);catalog.setEnabled(!active);open.setEnabled(!active&&list.currentItem());};
 QObject::connect(&local,&QPushButton::clicked,&dlg,[&]{if(busy)return;auto p=QFileDialog::getOpenFileName(&dlg,"Панорама",{},"Изображения (*.jpg *.jpeg *.png *.webp)");if(p.isEmpty())return;auto d=QFileDialog::getOpenFileName(&dlg,"Карта глубины (Отмена — без глубины)",{},"Изображения (*.png *.jpg *.webp)");result={p,d,{{"parallaxEnabled",true},{"parallaxStrength",75},{"parallaxGroups",12}}};dlg.accept();});
 QObject::connect(&catalog,&QPushButton::clicked,&dlg,[&]{if(busy)return;toggle(true);status.setText("Загрузка каталога…");auto data=get(base.resolved(QUrl("/api/mobile.php?action=catalog")),32*1024*1024);list.clear();for(auto v:QJsonDocument::fromJson(data).object()["panoramas"].toArray()){auto p=v.toObject();auto *item=new QListWidgetItem(p["title"].toString(),&list);item->setData(Qt::UserRole,p["id"].toVariant());}status.setText(QString("Панорам: %1").arg(list.count()));toggle(false);});
 QObject::connect(&search,&QLineEdit::textChanged,&dlg,[&](QString s){for(int i=0;i<list.count();++i)list.item(i)->setHidden(!list.item(i)->text().contains(s,Qt::CaseInsensitive));});
 QObject::connect(&list,&QListWidget::currentItemChanged,&dlg,[&]{open.setEnabled(!busy&&list.currentItem());});
 QObject::connect(&open,&QPushButton::clicked,&dlg,[&]{if(busy||!list.currentItem())return;toggle(true);auto id=list.currentItem()->data(Qt::UserRole).toInt();auto p=QJsonDocument::fromJson(get(base.resolved(QUrl(QString("/api/mobile.php?action=panorama&id=%1").arg(id))),8*1024*1024)).object()["panorama"].toObject();auto fx=p["effects"].toObject();auto photo=save(p["image"].toString());auto depth=save(fx["parallaxDepth"].toString());toggle(false);if(photo.isEmpty()){status.setText("Не удалось загрузить панораму");return;}result={photo,depth,fx};dlg.accept();});
 QObject::connect(&list,&QListWidget::itemDoubleClicked,&dlg,[&]{if(!busy)open.click();});
 dlg.exec();return result;
}

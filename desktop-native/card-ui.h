#pragma once
#include <QtWidgets>
#include <QPropertyAnimation>
class PanoramaCardDelegate final: public QStyledItemDelegate {
public:
 using QStyledItemDelegate::QStyledItemDelegate;
 void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &i)const override{
  p->save();p->setRenderHint(QPainter::Antialiasing);QRect r=o.rect.adjusted(5,5,-5,-5);
  bool selected=o.state&QStyle::State_Selected,hover=o.state&QStyle::State_MouseOver;
  p->setPen(QPen(selected?QColor("#4de2ca"):hover?QColor("#648c9d"):QColor("#263c4d"),selected?2:1));p->setBrush(QColor(selected?"#20413f":"#142735"));p->drawRoundedRect(r,12,12);
  QRect photo=r.adjusted(7,7,-7,-42);QPainterPath clip;clip.addRoundedRect(photo,8,8);p->save();p->setClipPath(clip);p->fillRect(photo,QColor("#243c4b"));
  auto icon=qvariant_cast<QIcon>(i.data(Qt::DecorationRole));if(!icon.isNull()){auto pix=icon.pixmap(photo.size()*p->device()->devicePixelRatioF());pix.setDevicePixelRatio(p->device()->devicePixelRatioF());p->drawPixmap(photo,pix,pix.rect());}else{p->setPen(QColor("#90a7b6"));p->drawText(photo,Qt::AlignCenter,QStringLiteral("360°"));}
  p->restore();QFont font=o.font;font.setWeight(QFont::DemiBold);p->setFont(font);p->setPen(QColor("#edf7fa"));QRect text=r.adjusted(9,r.height()-38,-9,-5);p->drawText(text,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextWordWrap,QFontMetrics(font).elidedText(i.data().toString(),Qt::ElideRight,text.width()*2));p->restore();
 }
};
class DrawerStage final:public QWidget {
 QWidget *view=nullptr,*catalog=nullptr,*scenes=nullptr;
 QPropertyAnimation *leftAnim=nullptr,*bottomAnim=nullptr;
 bool leftOpen=false,bottomOpen=false;
 QRect leftRect(bool open)const{int w=qMin(436,qMax(220,width()-32));return {open?12:-w-12,12,w,qMax(100,height()-24)};}
 QRect bottomRect(bool open)const{int w=qMax(100,width()-24),h=qMin(210,qMax(140,height()/2));return {12,open?height()-h-12:height()+12,w,h};}
 void slide(QWidget *panel,QPropertyAnimation *anim,QRect end,bool open){if(!panel)return;anim->stop();if(open){panel->show();panel->raise();}anim->setStartValue(panel->geometry());anim->setEndValue(end);anim->start();}
protected:
 void resizeEvent(QResizeEvent *e)override{QWidget::resizeEvent(e);if(view)view->setGeometry(rect());if(catalog){leftAnim->stop();catalog->setGeometry(leftRect(leftOpen));catalog->setVisible(leftOpen);}if(scenes){bottomAnim->stop();scenes->setGeometry(bottomRect(bottomOpen));scenes->setVisible(bottomOpen);}}
public:
 explicit DrawerStage(QWidget *p=nullptr):QWidget(p){setMinimumSize(400,300);}
 void install(QWidget *v,QWidget *l,QWidget *b){view=v;catalog=l;scenes=b;for(auto *w:{v,l,b})w->setParent(this);view->setGeometry(rect());view->show();view->lower();
  leftAnim=new QPropertyAnimation(l,"geometry",this);bottomAnim=new QPropertyAnimation(b,"geometry",this);for(auto *a:{leftAnim,bottomAnim}){a->setDuration(210);a->setEasingCurve(QEasingCurve::OutCubic);}
  connect(leftAnim,&QPropertyAnimation::finished,this,[this]{catalog->setVisible(leftOpen);});connect(bottomAnim,&QPropertyAnimation::finished,this,[this]{scenes->setVisible(bottomOpen);});l->setGeometry(leftRect(false));b->setGeometry(bottomRect(false));l->hide();b->hide();}
 void showCatalog(bool on){leftOpen=on;if(on&&bottomOpen)showScenes(false);slide(catalog,leftAnim,leftRect(on),on);}
 void showScenes(bool on){bottomOpen=on;if(on&&leftOpen)showCatalog(false);slide(scenes,bottomAnim,bottomRect(on),on);}
 bool catalogOpen()const{return leftOpen;}bool scenesOpen()const{return bottomOpen;}
 void closeDrawers(){leftOpen=bottomOpen=false;leftAnim->stop();bottomAnim->stop();catalog->hide();scenes->hide();catalog->setGeometry(leftRect(false));scenes->setGeometry(bottomRect(false));}
};
inline void configureCards(QListWidget *list,bool horizontal=false){
 list->setItemDelegate(new PanoramaCardDelegate(list));list->setSelectionMode(QAbstractItemView::SingleSelection);list->setViewMode(QListView::IconMode);list->setIconSize(QSize(180,102));list->setGridSize(QSize(195,150));list->setResizeMode(QListView::Adjust);list->setMovement(QListView::Static);list->setWordWrap(true);list->setUniformItemSizes(true);list->setMouseTracking(true);list->setSpacing(0);
 if(horizontal){list->setFlow(QListView::LeftToRight);list->setWrapping(false);list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);}
}

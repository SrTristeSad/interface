#include "model.hpp"
#include <QtWidgets>
#include <QSvgRenderer>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>
#include <functional>
#include <memory>
#include <QPainterPath>
#include <QShortcut>
#include <QElapsedTimer>
#include <QResizeEvent>
#include <QFontDatabase>

namespace {
const QColor ink("#172336"), accent("#ff806c"), paper("#f7f8fa");
QIcon icon(const QString& name, QColor color=QColor("#e6edf7")) {
    QFile f(":/assets/icons/svg/"+name+".svg");
    if(!f.open(QIODevice::ReadOnly)) return {};
    QByteArray svg=f.readAll(); svg.replace("#ffffff",color.name().toUtf8());
    QSvgRenderer renderer(svg); QPixmap pix(64,64); pix.fill(Qt::transparent);
    QPainter p(&pix); renderer.render(&p,QRectF(5,5,54,54));
    return QIcon(pix);
}
QLabel* label(QString s, QString role={}) {
    auto* l=new QLabel(s); if(!role.isEmpty()) l->setObjectName(role); return l;
}
QPushButton* button(QString title,QString glyph={},bool primary=false) {
    auto* b=new QPushButton(title); b->setCursor(Qt::PointingHandCursor);
    if(!glyph.isEmpty()) b->setIcon(icon(glyph,primary?ink:QColor("#e6edf7")));
    if(primary) b->setProperty("primary",true);
    return b;
}
QToolButton* tool(QString name,QString glyph) {
    auto* b=new QToolButton; b->setIcon(icon(glyph)); b->setIconSize(QSize(23,23));
    b->setToolTip(name); b->setAccessibleName(name); b->setCursor(Qt::PointingHandCursor);
    b->setMinimumSize(36,32); return b;
}
QWidget* block(QString name={}) {auto* w=new QWidget; w->setObjectName(name); return w;}
QHBoxLayout* row(QWidget* w=nullptr,int m=0,int spacing=8) {
    auto* l=w?new QHBoxLayout(w):new QHBoxLayout; l->setContentsMargins(m,m,m,m);l->setSpacing(spacing);return l;
}
QVBoxLayout* col(QWidget* w=nullptr,int m=0,int spacing=8) {
    auto* l=w?new QVBoxLayout(w):new QVBoxLayout;l->setContentsMargins(m,m,m,m);l->setSpacing(spacing);return l;
}
QFrame* divider() {auto* f=new QFrame;f->setFrameShape(QFrame::HLine);f->setObjectName("divider");return f;}
QString dimensions(int w,int h){return QString("%1 × %2 px").arg(w).arg(h);}
const QStringList blendModes={"Normal","Multiplicar","Tela","Sobrepor","Escurecer","Clarear","Adicionar","Diferença"};
struct ToolDef {const char* name;const char* glyph;};
const ToolDef tools[]={
 {"Transformar","move"},{"Varinha mágica","wand-sparkles"},{"Laço","lasso"},{"Filtro","sliders-horizontal"},
 {"Pincel","paintbrush"},{"Borracha","eraser"},{"Borrar","hand"},{"Desfoque","droplets"},
 {"Caneta especial","pen-tool"},{"Lata de tinta","paint-bucket"},{"Vetor","spline"},{"Texto","type"},
 {"Divisor de quadros","panels-top-left"},{"Conta-gotas","pipette"},{"Tela","image"}};
const char* railLabels[]={"Mover","Varinha","Laço","Filtro","Pincel","Borracha","Borrar",
    "Desfoque","Caneta especial","Balde","Vetor","Texto","Quadros","Conta-gotas","Tela"};
static_assert(sizeof(railLabels)/sizeof(railLabels[0])==sizeof(tools)/sizeof(tools[0]),"Tool labels must match the rail");

class RailButton final : public QToolButton {
    QString caption;
public:
    RailButton(int index):caption(QString::fromUtf8(railLabels[index])){
        setIcon(::icon(tools[index].glyph));setCheckable(true);
        setAccessibleName(QString::fromUtf8(tools[index].name));setToolTip(accessibleName());
        setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
        setFixedSize(52,38);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::TextAntialiasing);
        p.setPen(Qt::NoPen);
        if(isChecked()||isDown()) {p.setBrush(QColor("#53677d"));p.drawRoundedRect(rect().adjusted(0,0,-1,-1),4,4);}
        else if(underMouse()){p.setBrush(QColor(255,255,255,25));p.drawRoundedRect(rect().adjusted(0,0,-1,-1),4,4);}
        const int glyphSize=std::clamp(height()-15,17,25);
        const auto glyph=icon().pixmap(glyphSize,glyphSize);
        p.drawPixmap(QRect((width()-glyphSize)/2,1,glyphSize,glyphSize),glyph);
        QFont f=font();f.setPixelSize(height()>=35?9:8);p.setFont(f);p.setPen(Qt::white);
        // Fit long captions without wrapping.
        const QFontMetricsF fm(f);
        const qreal advance=fm.horizontalAdvance(caption);
        const qreal factor=std::min<qreal>(1.0,(width()-3.0)/std::max<qreal>(1.0,advance));
        p.save();p.translate(width()/2.0,height()-3.0);p.scale(factor,1.0);
        p.drawText(QPointF(-advance/2.0,0),caption);p.restore();
        if(hasFocus()){QPen outline(QColor("#a8c1dc"),1,Qt::DotLine);p.setPen(outline);p.setBrush(Qt::NoBrush);p.drawRoundedRect(rect().adjusted(1,1,-2,-2),4,4);}
    }
};
}

QIcon panelIcon(const QString& name){
    static const QMap<QString,QString> shapes={
       {"special-layer","<rect x='7' y='7' width='14' height='14' rx='2'/><path d='M17 7V5a2 2 0 0 0-2-2H5a2 2 0 0 0-2 2v10a2 2 0 0 0 2 2h2M14 10v8m-4-4h8'/>"},
       {"copy","<rect x='8' y='8' width='12' height='12' rx='2'/><path d='M16 8V6a2 2 0 0 0-2-2H6a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h2'/>"},
       {"camera","<path d='M4 7h4l2-3h4l2 3h4v13H4z'/><circle cx='12' cy='13' r='3.3'/>"},
       {"flip-horizontal","<path d='M12 3v18' stroke-dasharray='2 2'/><path d='M4 5v14l5-7z M20 5v14l-5-7z'/>"},
       {"flip-vertical","<path d='M3 12h18' stroke-dasharray='2 2'/><path d='M5 4h14l-7 5z M5 20h14l-7-5z'/>"},
       {"clear-layer","<rect x='3' y='3' width='18' height='18' rx='1'/><path fill='#edf2f7' stroke='none' d='M3 3h6v6H3zM15 3h6v6h-6zM9 9h6v6H9zM3 15h6v6H3zM15 15h6v6h-6z'/>"},
       {"invert-color","<circle cx='12' cy='12' r='9'/><path d='M12 3a9 9 0 0 1 0 18z' fill='#edf2f7' stroke='none'/>"},
       {"adjustment","<path d='M4 20 8 6q1-3 4-2M3 11h8M13 20l7-9m-7 0 7 9'/>"},
       {"trash-2","<path d='M3 6h18M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7M14 10v7'/>"},
       {"lock","<rect x='6' y='10' width='12' height='10' rx='2'/><path d='M9 10V7a3 3 0 0 1 6 0v3M12 14v3'/>"},
       {"corner-down-right","<path d='M5 4v8h13M14 8l4 4-4 4'/>"},
       {"grip","<path d='M5 8h14M5 12h14M5 16h14'/>"},
       {"eye-off","<path d='M3 3l18 18M10 5.2c.7-.1 1.3-.2 2-.2 5 0 9 7 9 7s-1.3 2.4-3.6 4.3M6.5 6.5C4.3 8 3 12 3 12s4 7 9 7c1.4 0 2.6-.4 3.7-1'/><path d='M10 10a3 3 0 0 0 4 4'/>"},
       {"arrow-up","<path d='M12 20V4m-6 6 6-6 6 6'/>"},
       {"arrow-down","<path d='M12 4v16m-6-6 6 6 6-6'/>"}
    };
    if(!shapes.contains(name))return icon(name);
    QByteArray svg=("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='#edf2f7' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>"+shapes[name]+"</svg>").toUtf8();
    QSvgRenderer renderer(svg);QPixmap pm(64,64);pm.fill(Qt::transparent);QPainter p(&pm);
    renderer.render(&p,QRectF(4,4,56,56));p.end();return QIcon(pm);
}
QPixmap checkerThumbnail(int size,int mode=1){
    QPixmap pm(size,size);pm.fill(mode==0?Qt::white:QColor(mode==2?"#535353":"#eeeeee"));
    if(mode){QPainter p(&pm);QColor other(mode==2?"#777777":"#afb6bf");
        for(int y=0;y<4;++y)for(int x=0;x<4;++x)if((x+y)%2)
            p.fillRect(QRect(x*size/4,y*size/4,(x+1)*size/4-x*size/4,(y+1)*size/4-y*size/4),other);}
    return pm;
}

class LayerWindow final:public QWidget {
    QPoint start;QRect initial;Qt::Edges edges;bool dragging=false;
    Qt::Edges edgeAt(QPoint point) const {
        Qt::Edges e;const int margin=7;
        if(point.x()<margin)e|=Qt::LeftEdge;else if(point.x()>=width()-margin)e|=Qt::RightEdge;
        if(point.y()<margin)e|=Qt::TopEdge;else if(point.y()>=height()-margin)e|=Qt::BottomEdge;
        return e;
    }
    void edgeCursor(Qt::Edges e){
        if((e.testFlag(Qt::LeftEdge)&&e.testFlag(Qt::TopEdge))||(e.testFlag(Qt::RightEdge)&&e.testFlag(Qt::BottomEdge)))setCursor(Qt::SizeFDiagCursor);
        else if((e.testFlag(Qt::RightEdge)&&e.testFlag(Qt::TopEdge))||(e.testFlag(Qt::LeftEdge)&&e.testFlag(Qt::BottomEdge)))setCursor(Qt::SizeBDiagCursor);
        else if(e.testFlag(Qt::LeftEdge)||e.testFlag(Qt::RightEdge))setCursor(Qt::SizeHorCursor);
        else if(e.testFlag(Qt::TopEdge)||e.testFlag(Qt::BottomEdge))setCursor(Qt::SizeVerCursor);
        else unsetCursor();
    }
public:
    explicit LayerWindow(QWidget* parent):QWidget(parent){
        setObjectName("layerWindow");setAttribute(Qt::WA_StyledBackground);setMouseTracking(true);setMinimumSize(510,350);hide();
    }
    void fit(){
        auto* par=parentWidget();if(!par)return;
        const int w=std::max(minimumWidth(),std::min(width(),par->width()-16));
        const int h=std::max(minimumHeight(),std::min(height(),par->height()-16));
        resize(w,h);move(std::clamp(x(),0,std::max(0,par->width()-w)),std::clamp(y(),0,std::max(0,par->height()-h)));
    }
protected:
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()!=Qt::LeftButton)return;
        edges=edgeAt(e->position().toPoint());dragging=edges!=Qt::Edges{}||e->position().y()<37;
        if(dragging){start=e->globalPosition().toPoint();initial=geometry();raise();e->accept();}
    }
    void mouseMoveEvent(QMouseEvent* e) override{
        if(!dragging){edgeCursor(edgeAt(e->position().toPoint()));return;}
        auto delta=e->globalPosition().toPoint()-start;auto g=initial;
        if(edges==Qt::Edges{})g.translate(delta);
        else{
            if(edges.testFlag(Qt::LeftEdge))g.setLeft(std::min(initial.left()+delta.x(),initial.right()-minimumWidth()+1));
            if(edges.testFlag(Qt::RightEdge))g.setRight(std::max(initial.right()+delta.x(),initial.left()+minimumWidth()-1));
            if(edges.testFlag(Qt::TopEdge))g.setTop(std::min(initial.top()+delta.y(),initial.bottom()-minimumHeight()+1));
            if(edges.testFlag(Qt::BottomEdge))g.setBottom(std::max(initial.bottom()+delta.y(),initial.top()+minimumHeight()-1));
        }
        setGeometry(g);fit();
    }
    void mouseReleaseEvent(QMouseEvent*) override{dragging=false;unsetCursor();}
    void leaveEvent(QEvent*) override{if(!dragging)unsetCursor();}
};
class LayerRow final:public QWidget {
public:
    std::function<void()> selected;
    explicit LayerRow(QWidget* p=nullptr):QWidget(p){setObjectName("layerRow");}
protected:
    void mousePressEvent(QMouseEvent* e) override {if(e->button()==Qt::LeftButton&&selected){selected();e->accept();}}
};
class LayerGrip final:public QToolButton {
    QPoint start;
public:
    std::function<void(QPoint)> dropped;
    LayerGrip(){setIcon(panelIcon("grip"));setIconSize({16,16});setToolTip("Arraste para reordenar");setAccessibleName("Reordenar camada");setCursor(Qt::OpenHandCursor);setFixedSize(27,42);}
protected:
    void mousePressEvent(QMouseEvent* e) override {start=e->globalPosition().toPoint();setCursor(Qt::ClosedHandCursor);QToolButton::mousePressEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e) override {
        const auto point=e->globalPosition().toPoint();QToolButton::mouseReleaseEvent(e);setCursor(Qt::OpenHandCursor);
        if((point-start).manhattanLength()>5&&dropped)dropped(point);
    }
};
class LayerPreview final:public QWidget {
    const paint::Document* doc;
public:
    explicit LayerPreview(const paint::Document* d):doc(d){setObjectName("layerPreview");setMinimumSize(132,150);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),QColor("#192230"));
        if(!doc||doc->width<1||doc->height<1)return;
        double scale=std::min((width()-20.0)/doc->width,(height()-24.0)/doc->height);
        QRectF r((width()-doc->width*scale)/2,(height()-doc->height*scale)/2,doc->width*scale,doc->height*scale);
        p.fillRect(r.translated(2,3),QColor(0,0,0,75));p.fillRect(r,Qt::white);
        if(doc->background){QBrush b(checkerThumbnail(32,doc->background));p.fillRect(r,b);}
        p.setPen(QColor("#a7b0be"));p.setBrush(Qt::NoBrush);p.drawRect(r);
    }
};

class Canvas : public QWidget {
public:
    paint::Document* doc=nullptr;
    double zoom=1, angle=0; QPointF pan;
    bool grid=false,manga=false,invert=false,smooth=true; int interval=64,major=256,offsetX=0,offsetY=0;
    QColor gridColor="#8095ab",majorColor="#b8c7d6";
    std::function<void()> changed, resized;
    Canvas(){setMinimumSize(240,200);setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);}
    void reset(){zoom=1;angle=0;pan={};update();if(changed)changed();}
    void resizeEvent(QResizeEvent* e) override {QWidget::resizeEvent(e);if(resized)resized();}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#dce2ea"));
        p.setPen(QColor("#d3dae4"));
        for(int x=0;x<width();x+=48)for(int y=0;y<height();y+=48)p.drawPoint(x,y);
        if(!doc)return;
        double scale=std::min((width()-40.0)/doc->width,(height()-40.0)/doc->height)*zoom;
        scale=std::max(0.001,scale);
        p.translate(QPointF(width()/2.0,height()/2.0)+pan);p.rotate(angle);p.scale(scale,scale);
        QRectF r(-doc->width/2.0,-doc->height/2.0,doc->width,doc->height);
        p.fillRect(r.translated(3/scale,5/scale),QColor(35,47,66,54));
        p.fillRect(r,Qt::white);p.save();p.setClipRect(r);
        if(doc->background){
            const int step=std::max(1,int(std::ceil(16/scale)));
            QColor a=doc->background==1?QColor("#ffffff"):QColor("#424955");
            QColor b=doc->background==1?QColor("#d9dfe7"):QColor("#5d6571");
            // Use a texture brush: work remains bounded even at extreme zoom.
            QPixmap tile(24,24);tile.fill(a);QPainter t(&tile);
            t.fillRect(0,0,12,12,b);t.fillRect(12,12,12,12,b);t.end();
            QBrush brush(tile);QTransform tx;tx.scale(step/12.0,step/12.0);brush.setTransform(tx);
            p.fillRect(r,brush);
        }
        if(grid){
            auto drawGrid=[&](int n,QColor color){
                if(n*scale<6)return;QPen pen(color);pen.setCosmetic(true);p.setPen(pen);
                int ox=(offsetX%n+n)%n,oy=(offsetY%n+n)%n;
                for(int x=ox;x<doc->width;x+=n)p.drawLine(QPointF(r.left()+x,r.top()),QPointF(r.left()+x,r.bottom()));
                for(int y=oy;y<doc->height;y+=n)p.drawLine(QPointF(r.left(),r.top()+y),QPointF(r.right(),r.top()+y));
            };drawGrid(major,majorColor);drawGrid(interval,gridColor);
        }
        if(manga){QPen pen(accent);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(r.width()*.03,r.height()*.03,-r.width()*.03,-r.height()*.03));
            p.drawRect(r.adjusted(r.width()*.1,r.height()*.1,-r.width()*.1,-r.height()*.1));}
        p.restore();QPen border(QColor("#9da7b6"));border.setCosmetic(true);p.setPen(border);p.setBrush(Qt::NoBrush);p.drawRect(r);
    }
    void wheelEvent(QWheelEvent* e) override {
        double s=e->angleDelta().y()/120.0*(invert?-1:1);
        if(e->modifiers()&Qt::ShiftModifier)angle=std::fmod(angle+s*15,360.);
        else zoom=std::clamp(zoom*std::pow(1.12,s),.1,12.);
        update();if(changed)changed();e->accept();
    }
    bool space=false,drag=false; QPointF start;
    void keyPressEvent(QKeyEvent* e) override {if(e->key()==Qt::Key_Space){space=true;setCursor(Qt::OpenHandCursor);e->accept();}else QWidget::keyPressEvent(e);}
    void keyReleaseEvent(QKeyEvent* e) override {if(e->key()==Qt::Key_Space){space=false;if(!drag)unsetCursor();}else QWidget::keyReleaseEvent(e);}
    void mousePressEvent(QMouseEvent* e) override {setFocus();if(e->button()==Qt::MiddleButton||(space&&e->button()==Qt::LeftButton)){drag=true;start=e->position();setCursor(Qt::ClosedHandCursor);}}
    void mouseMoveEvent(QMouseEvent* e) override {if(drag){pan+=e->position()-start;start=e->position();update();}}
    void mouseReleaseEvent(QMouseEvent*) override {drag=false;if(space)setCursor(Qt::OpenHandCursor);else unsetCursor();}
    void focusOutEvent(QFocusEvent* e) override {space=false;drag=false;unsetCursor();QWidget::focusOutEvent(e);}
};

class MainWindow : public QMainWindow {
    paint::Gallery gallery; paint::Document document;
    QStackedWidget* pages=nullptr; QWidget *home=nullptr,*galleryPage=nullptr,*editor=nullptr;
    QListWidget* artworks=nullptr; QLabel *galleryTitle=nullptr,*galleryCount=nullptr,*empty=nullptr,*selectionCount=nullptr;
    QPushButton *selectBtn=nullptr,*moveBtn=nullptr,*renameBtn=nullptr;
    QStackedWidget* galleryBody=nullptr;
    bool selecting=false; int currentArtwork=0;
    QDockWidget *dock=nullptr,*referenceDock=nullptr; QString activePanel;
    Canvas* canvas=nullptr; QLabel *layerCount=nullptr;
    QWidget *rail=nullptr,*editorMiddle=nullptr; QHBoxLayout* middleLayout=nullptr; QVBoxLayout* railLayout=nullptr;
    QButtonGroup* toolGroup=nullptr;
    QToolButton *colorDock=nullptr,*quickToggle=nullptr,*brushDock=nullptr,*hideDock=nullptr,*layersDock=nullptr;
    QWidget *quickTools=nullptr,*sizeControls=nullptr,*bottomDock=nullptr;
    bool barsHidden=false;
    int lastQuickTool=4;
    QDoubleSpinBox* sizeBox=nullptr; QSpinBox* opacityBox=nullptr;
    int activeTool=4,brushIndex=0,brushSize=30,opacity=100,toolPosition=0,columns=3;
    bool showTips=true,undoMessage=true;
    QColor currentColor=Qt::black,previousColor=Qt::black;
    QVector<QColor> swatches={Qt::black,Qt::white,QColor("#eb3030"),QColor("#fc9321"),QColor("#f9e531"),QColor("#22ab41"),QColor("#10b6de"),QColor("#2158d1"),QColor("#6d37b8"),QColor("#f550b1"),QColor("#8c8c8c"),QColor("#b56b37")};
    QStringList brushes={"Caneta suave","Caneta dura","Caneta com sangramento","Marcador suave","Marcador duro","Marcador desvanecido","Aerógrafo normal","Aerógrafo triangular","Aerógrafo trapézio 20%","Aerógrafo trapézio 40%","Lápis nº 2","Aquarela opaca"};
    LayerWindow* layerWindow=nullptr;
    LayerWindow* optionWindow=nullptr;
    std::function<void()> refreshLayerPanel;
    bool layerPlaced=false;
    void notice(const QString& msg){statusBar()->showMessage(msg,4500);}
    void connectButton(QAbstractButton* b,std::function<void()> fn){connect(b,&QAbstractButton::clicked,this,[fn]{fn();});}
    void closePanel(){dock->hide();if(layerWindow)layerWindow->hide();if(optionWindow)optionWindow->hide();activePanel.clear();}
    bool eventFilter(QObject* watched,QEvent* e) override {
        if(optionWindow&&optionWindow->isVisible()&&watched==canvas&&
           (e->type()==QEvent::MouseButtonPress||e->type()==QEvent::TabletPress)&&
           !QApplication::activePopupWidget()&&!QApplication::activeModalWidget()){
            closePanel();e->accept();return true;
        }
        if(layerWindow&&layerWindow->isVisible()&&
           (e->type()==QEvent::MouseButtonPress||e->type()==QEvent::TabletPress)&&
           !QApplication::activePopupWidget()&&!QApplication::activeModalWidget()){
            auto* target=qobject_cast<QWidget*>(watched);
            if(target&&target!=layerWindow&&!layerWindow->isAncestorOf(target)&&
               target!=layersDock&&(!layersDock||!layersDock->isAncestorOf(target))){
                closePanel();
                // First click on the drawing area dismisses the panel instead of drawing.
                if(target==canvas){e->accept();return true;}
            }
        }
        return QMainWindow::eventFilter(watched,e);
    }
    void showPage(QWidget* p){closePanel();referenceDock->hide();pages->setCurrentWidget(p);}
    void openGallery(){showPage(galleryPage);refreshGallery();}
    void menuAt(QAbstractButton* b,QMenu& m){m.exec(b->mapToGlobal(QPoint(0,b->height())));}
    void newMenu(QAbstractButton* b){
        QMenu m; m.addAction("Nova tela",this,[this]{newCanvas();});m.addAction("Nova pasta",this,[this]{newFolder();});menuAt(b,m);
    }
    void newFolder(){
        bool ok;QString s=QInputDialog::getText(this,"Nova pasta","Nome",QLineEdit::Normal,"Nova pasta",&ok);
        if(!ok)return;try{gallery.add(s.trimmed().toStdWString(),true);refreshGallery();}catch(...){notice("Nome inválido.");}
    }
    QIcon thumbnail(const paint::Item& item) {
        QPixmap pm(176,132);pm.fill(Qt::transparent);QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#e5eaf1"));p.drawRoundedRect(QRectF(3,3,170,126),9,9);
        if(item.folder){
            p.setBrush(QColor("#efaa90"));p.drawRoundedRect(QRectF(40,33,55,26),5,5);
            p.setBrush(QColor("#ffc6a8"));p.drawRoundedRect(QRectF(40,46,96,57),7,7);
            p.setBrush(QColor("#fff4eb"));p.drawRoundedRect(QRectF(50,53,76,43),4,4);
        }else{
            double s=std::min(138.0/item.width,105.0/item.height);
            QRectF r((176-item.width*s)/2,(132-item.height*s)/2,item.width*s,item.height*s);
            p.setBrush(QColor("#bcc8d7"));p.drawRect(r.translated(2,3));p.setBrush(Qt::white);p.setPen(QColor("#c0cad6"));p.drawRect(r);
        }return QIcon(pm);
    }
    void refreshGallery(){
        QSignalBlocker blockSignals(artworks);
        artworks->clear();int total=0,count=0;
        for(auto& a:gallery.items){
            if(!a.folder)++total;if(a.parent!=gallery.current)continue;++count;
            auto* item=new QListWidgetItem(thumbnail(a),QString::fromStdWString(a.name)+(a.folder?"\nPasta":"\n"+dimensions(a.width,a.height)),artworks);
            item->setData(Qt::UserRole,a.id);item->setToolTip(QString::fromStdWString(a.name));
            item->setSelected(gallery.selected.count(a.id));item->setSizeHint({198,184});
        }
        galleryTitle->setText(gallery.current?QString::fromStdWString(gallery.get(gallery.current).name):"A minha galeria");
        galleryCount->setText(QString("%1 obras • %2 itens nesta pasta").arg(total).arg(count));
        galleryBody->setCurrentIndex(count?0:1);updateSelection();
    }
    void updateSelection(){
        selectionCount->setText(selecting?QString("%1 selecionados").arg(gallery.selected.size()):"");
        moveBtn->setVisible(selecting);moveBtn->setEnabled(!gallery.selected.empty());
        renameBtn->setEnabled(gallery.selected.size()==1||gallery.current);
        selectBtn->setText(selecting?"Concluir":"Selecionar");
    }
    void buildHome(){
        home=block("home");auto* l=col(home,36,12);l->addStretch(2);
        auto* brand=label("Paint <span style='color:#ff806c'>Interface</span>","brand");brand->setAlignment(Qt::AlignCenter);l->addWidget(brand);
        auto* subtitle=label("Seu estúdio de desenho","homeSubtitle");subtitle->setAlignment(Qt::AlignCenter);l->addWidget(subtitle);
        auto* actions=row(nullptr,0,16);actions->addStretch();
        auto* g=button("A minha galeria","images",true);g->setFixedSize(242,84);g->setIconSize({30,30});actions->addWidget(g);
        auto* n=button("Nova tela","plus");n->setFixedSize(242,84);n->setIconSize({30,30});actions->addWidget(n);actions->addStretch();l->addSpacing(28);l->addLayout(actions);
        connectButton(g,[this]{openGallery();});connectButton(n,[this]{openGallery();newCanvas();});
        l->addStretch(3);auto* foot=label("Protótipo de interface • sem motor de pintura","homeSubtitle");foot->setAlignment(Qt::AlignCenter);l->addWidget(foot);
    }
    void buildGallery(){
        galleryPage=block("gallery");auto* l=col(galleryPage,0,0);
        auto* header=block("chrome");auto* h=row(header,12);auto* back=tool("Voltar","chevron-left");h->addWidget(back);
        auto* titles=col(nullptr,0,2);galleryTitle=label("A minha galeria","heading");galleryCount=label("","muted");titles->addWidget(galleryTitle);titles->addWidget(galleryCount);h->addLayout(titles);h->addStretch();
        auto* add=button("Novo","plus",true);selectBtn=button("Selecionar");renameBtn=button("Renomear");h->addWidget(add);h->addWidget(selectBtn);h->addWidget(renameBtn);l->addWidget(header);
        auto* sub=block("gallerySub");auto* sr=row(sub,10);sr->addWidget(label("Armazenamento da sessão","lightMuted"));sr->addStretch();selectionCount=label("","lightMuted");sr->addWidget(selectionCount);moveBtn=button("Mover para pasta","move");sr->addWidget(moveBtn);l->addWidget(sub);
        galleryBody=new QStackedWidget;artworks=new QListWidget;artworks->setObjectName("artworks");artworks->setViewMode(QListView::IconMode);artworks->setResizeMode(QListView::Adjust);artworks->setMovement(QListView::Static);artworks->setWrapping(true);artworks->setIconSize({176,132});artworks->setGridSize({208,194});artworks->setSpacing(8);artworks->setSelectionMode(QAbstractItemView::NoSelection);galleryBody->addWidget(artworks);
        auto* emptyPage=block("emptyPage");auto* e=col(emptyPage);e->addStretch();auto* em=label("Nenhuma obra nesta pasta","emptyTitle");em->setAlignment(Qt::AlignCenter);e->addWidget(em);empty=label("Crie uma tela para começar.","lightMuted");empty->setAlignment(Qt::AlignCenter);e->addWidget(empty);auto* ec=button("Nova tela","plus",true);ec->setFixedWidth(200);e->addWidget(ec,0,Qt::AlignHCenter);e->addStretch();galleryBody->addWidget(emptyPage);l->addWidget(galleryBody,1);
        connectButton(back,[this]{closePanel();if(!gallery.back()){showPage(home);selecting=false;}refreshGallery();});
        connectButton(add,[this,add]{newMenu(add);});connectButton(ec,[this]{newCanvas();});
        connectButton(selectBtn,[this]{selecting=!selecting;gallery.selected.clear();artworks->setSelectionMode(selecting?QAbstractItemView::MultiSelection:QAbstractItemView::NoSelection);refreshGallery();});
        connect(artworks,&QListWidget::itemSelectionChanged,this,[this]{if(!selecting)return;gallery.selected.clear();for(auto* i:artworks->selectedItems())gallery.selected.insert(i->data(Qt::UserRole).toInt());updateSelection();});
        connect(artworks,&QListWidget::itemClicked,this,[this](QListWidgetItem* i){if(selecting)return;int id=i->data(Qt::UserRole).toInt();if(gallery.get(id).folder){gallery.enter(id);refreshGallery();}else openDocument(id);});
        connectButton(renameBtn,[this]{
            int id=gallery.selected.size()==1?*gallery.selected.begin():gallery.current;if(!id)return;
            bool ok;auto name=QInputDialog::getText(this,"Renomear","Nome",QLineEdit::Normal,QString::fromStdWString(gallery.get(id).name),&ok).trimmed();
            if(ok&&!name.isEmpty()&&name.size()<=100){gallery.get(id).name=name.toStdWString();refreshGallery();}
        });
        connectButton(moveBtn,[this,move=moveBtn]{
            QMenu m;auto addDest=[&](int id,QString name){auto* a=m.addAction(name,this,[this,id]{if(gallery.move(id))refreshGallery();else notice("Destino inválido.");});a->setEnabled(gallery.canMove(id));};
            addDest(0,"A minha galeria");for(auto& a:gallery.items)if(a.folder)addDest(a.id,QString::fromStdWString(a.name));menuAt(move,m);
        });
    }
    void showPanel(QString name,QWidget* content,int width=350,Qt::DockWidgetArea area=Qt::RightDockWidgetArea){
        if(layerWindow)layerWindow->hide();activePanel=name;
        if(pages->currentWidget()==editor){
            dock->hide();
            if(optionWindow){optionWindow->hide();optionWindow->deleteLater();}
            optionWindow=new LayerWindow(canvas);optionWindow->setObjectName("optionWindow");optionWindow->setMinimumSize(270,220);
            auto* root=col(optionWindow,8,6);
            auto* header=block("layerHeader");header->setFixedHeight(25);header->setAttribute(Qt::WA_TransparentForMouseEvents);
            auto* hr=row(header,4,0);hr->addWidget(label(name,"layerTitle"));hr->addStretch();
            auto* handle=block("layerHandle");handle->setFixedSize(42,3);hr->addWidget(handle);hr->addStretch();root->addWidget(header);
            auto* scroll=new QScrollArea;scroll->setObjectName("optionScroll");scroll->setWidgetResizable(true);
            scroll->setFrameShape(QFrame::NoFrame);scroll->setWidget(content);root->addWidget(scroll,1);
            const int w=std::min(canvas->width()-28,std::max(width,content->minimumSizeHint().width()+20));
            const int available=std::max(220,canvas->height()-178);
            const int height=std::clamp(content->sizeHint().height()+52,240,std::max(240,available));
            optionWindow->resize(w,height);
            optionWindow->move(area==Qt::LeftDockWidgetArea?76:std::max(8,canvas->width()-w-12),60);
            optionWindow->show();placeEditorOverlays();return;
        }
        if(optionWindow)optionWindow->hide();dock->setWindowTitle(name);
        if(auto* old=dock->widget()){old->setParent(nullptr);old->deleteLater();}
        dock->setWidget(content);addDockWidget(area,dock);dock->setFloating(false);dock->show();resizeDocks({dock},{width},Qt::Horizontal);
    }
    void newCanvas(){
        if(panelToggle("Nova tela"))return;
        auto* w=block("panel");auto* l=col(w,16,10);l->addWidget(label("Dimensões da tela","heading"));
        auto* form=new QFormLayout;auto* wi=new QSpinBox;auto* he=new QSpinBox;
        for(auto* s:{wi,he}){s->setRange(1,16384);s->setValue(1000);s->setSuffix(" px");}
        form->addRow("Largura",wi);form->addRow("Altura",he);auto* dpi=new QComboBox;dpi->addItems({"150 DPI","300 DPI","600 DPI"});dpi->setEnabled(false);form->addRow("Resolução",dpi);l->addLayout(form);
        l->addWidget(label("Modelos","section"));auto* list=new QListWidget;
        for(auto& p:paint::presets)list->addItem(QString::fromWCharArray(p.name)+"  ·  "+dimensions(p.w,p.h));
        l->addWidget(list,1);
        connect(list,&QListWidget::currentRowChanged,w,[=](int i){if(i<0)return;auto& p=paint::presets.at(i);QSignalBlocker block(dpi);dpi->setEnabled(p.dpi!=0);dpi->setCurrentIndex(p.dpi==300?1:0);wi->setValue(p.w);he->setValue(p.h);});
        connect(dpi,&QComboBox::currentIndexChanged,w,[=](int i){int index=list->currentRow();if(index<0)return;auto& p=paint::presets.at(index);if(p.dpi){int d=150*(1<<i);wi->setValue(paint::pixels(p.w,d,p.dpi));he->setValue(paint::pixels(p.h,d,p.dpi));}});
        auto* buttons=row();auto* cancel=button("Cancelar");auto* create=button("Criar tela","check",true);buttons->addWidget(cancel);buttons->addWidget(create,1);l->addLayout(buttons);
        connectButton(cancel,[this]{closePanel();});connectButton(create,[=]{int id=gallery.add(L"Sem título",false,wi->value(),he->value());openDocument(id);});
        showPanel("Nova tela",w,440);
    }
    void openDocument(int id){
        auto& item=gallery.get(id);currentArtwork=id;optionValues.remove("canvas.width");optionValues.remove("canvas.height");document=paint::Document{};document.width=item.width;document.height=item.height;document.add();
        showPage(editor);setBarsHidden(false);selectTool(4);canvas->doc=&document;canvas->reset();canvas->grid=false;canvas->manga=false;
        updateLayers();canvas->setFocus();
    }
    void updateQuickToggle(){
        if(!quickToggle)return;
        QPixmap pm(72,72);pm.fill(Qt::transparent);
        QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        p.translate(3,9);p.scale(1.8,1.8);
        QPen pen(Qt::white,1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
        p.setBrush(Qt::NoBrush);
        // One combined pencil/eraser glyph. The active half is fully opaque.
        pen.setColor(lastQuickTool==4?QColor("#ffffff"):QColor("#9baabc"));p.setPen(pen);
        QPainterPath pencil;pencil.moveTo(3,17);pencil.lineTo(17,3);pencil.lineTo(22,8);
        pencil.lineTo(8,22);pencil.lineTo(2,23);pencil.closeSubpath();p.drawPath(pencil);
        p.drawLine(QPointF(14,6),QPointF(19,11));
        pen.setColor(lastQuickTool==5?QColor("#ffffff"):QColor("#9baabc"));p.setPen(pen);
        QPainterPath eraser;eraser.moveTo(17,21);eraser.lineTo(27,11);eraser.lineTo(35,19);
        eraser.lineTo(26,28);eraser.lineTo(23,28);eraser.closeSubpath();p.drawPath(eraser);
        p.drawLine(QPointF(23,15),QPointF(31,23));p.end();
        quickToggle->setIcon(QIcon(pm));
        quickToggle->setToolTip(lastQuickTool==4?"Lápis ativo · alternar para borracha":"Borracha ativa · alternar para lápis");
    }
    void updateBrushPreview(){
        if(!brushDock)return;
        QPixmap pm(72,72);pm.fill(Qt::transparent);
        QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#f5f5f5"));p.drawEllipse(QPointF(36,36),31,31);
        // Normalized, synthetic tip samples: the size is shown only by the slider.
        const QPointF center(36,36);const QColor dark("#151515");
        if(brushIndex>=6&&brushIndex<=9){
            QRadialGradient grad(center,24);grad.setColorAt(0,dark);grad.setColorAt(.35,QColor(21,21,21,180));grad.setColorAt(1,QColor(21,21,21,0));
            p.setBrush(grad);p.drawEllipse(center,24,24);
        }else if(brushIndex==10||brushIndex==11){
            p.setBrush(QColor(21,21,21,brushIndex==10?185:95));p.drawEllipse(center,17,17);
            for(int y=-16;y<=16;y+=3)for(int x=-16;x<=16;x+=3)
                if(x*x+y*y<=256){const int a=45+((x*x*13+y*y*7+x*y+900)%135);p.setBrush(QColor(21,21,21,a));p.drawEllipse(center+QPointF(x,y),1.4,1.4);}
        }else if(brushIndex==0||brushIndex==2||brushIndex==3||brushIndex==5){
            QRadialGradient grad(center,19);grad.setColorAt(0,dark);grad.setColorAt(.65,dark);grad.setColorAt(1,QColor(21,21,21,0));p.setBrush(grad);p.drawEllipse(center,19,19);
        }else{p.setBrush(dark);p.drawEllipse(center,17,brushIndex==4?13:17);}
        p.end();brushDock->setIcon(QIcon(pm));brushDock->setToolTip(brushes[brushIndex]+" · selecionar pincel");
    }
    void setBarsHidden(bool hidden){
        barsHidden=hidden;quickTools->setVisible(!hidden);sizeControls->setVisible(!hidden);
        rail->setVisible(!hidden&&toolPosition!=2);
        if(hidden){closePanel();referenceDock->hide();}
        // Keep the bottom dock available so the same arrow restores the workspace.
        QIcon arrow=icon("chevron-down");
        if(hidden){auto pix=arrow.pixmap(64,64);QTransform flip;flip.rotate(180);arrow=QIcon(pix.transformed(flip,Qt::SmoothTransformation));}
        hideDock->setIcon(arrow);hideDock->setToolTip(hidden?"Restaurar barras":"Ocultar barras");
        placeEditorOverlays();canvas->setFocus();
    }
    void selectTool(int i){
        activeTool=i;
        if(i==4||i==5){lastQuickTool=i;updateQuickToggle();}
        if(auto* b=toolGroup->button(i))b->setChecked(true);
    }
    void placeRail(){
        if(!rail||!canvas)return;
        const int reserved=bottomDock?bottomDock->height():58;
        const int controlHeight=(!barsHidden&&sizeControls)?sizeControls->height():0;
        const int topReserve=toolPosition==1&&quickTools&&!barsHidden?quickTools->height()+18:0;
        const int usable=std::max(0,canvas->height()-reserved-controlHeight-topReserve);
        const int buttonHeight=std::clamp((usable-24)/15,27,40);
        rail->setFixedSize(58,15*buttonHeight+8);
        for(auto* b:toolGroup->buttons())b->setFixedSize(52,buttonHeight);
        const int x=toolPosition==1?std::max(6,canvas->width()-rail->width()-6):6;
        const int y=topReserve+std::max(4,(usable-rail->height())/2);
        rail->move(x,y);rail->raise();
    }
    void placeEditorOverlays(){
        if(!bottomDock||!sizeControls||!canvas||!quickTools)return;
        const QSize quickSize=quickTools->sizeHint();
        quickTools->setGeometry(std::max(0,canvas->width()-quickSize.width()-10),10,quickSize.width(),quickSize.height());
        const int dockY=std::max(0,canvas->height()-bottomDock->height());
        bottomDock->setGeometry(0,dockY,canvas->width(),58);
        const int width=std::min(canvas->width(),sizeControls->sizeHint().width());
        sizeControls->setGeometry((canvas->width()-width)/2,std::max(0,dockY-sizeControls->height()),width,48);
        placeRail();quickTools->raise();sizeControls->raise();bottomDock->raise();
        if(optionWindow&&optionWindow->isVisible()){
            optionWindow->fit();
            const int maxHeight=std::max(optionWindow->minimumHeight(),dockY-sizeControls->height()-68);
            if(optionWindow->height()>maxHeight)optionWindow->resize(optionWindow->width(),maxHeight);
            optionWindow->move(optionWindow->x(),std::min(optionWindow->y(),std::max(0,dockY-sizeControls->height()-optionWindow->height()-6)));
            optionWindow->raise();
        }
        if(layerWindow){
            layerWindow->fit();
            const int limit=std::max(0,dockY-sizeControls->height()-layerWindow->height()-6);
            if(layerWindow->y()>limit)layerWindow->move(layerWindow->x(),limit);
            if(layerWindow->isVisible())layerWindow->raise();
        }
    }
    void updateRail(){
        rail->setVisible(!barsHidden&&toolPosition!=2);placeRail();
        for(int i=0;i<15;++i)if(auto* b=toolGroup->button(i))b->setToolTip(showTips?QString::fromUtf8(tools[i].name):"");
    }
    void buildEditor(){
        editor=block("editor");auto* l=col(editor,0,0);
        editorMiddle=block();middleLayout=row(editorMiddle,0,0);
        canvas=new Canvas;middleLayout->addWidget(canvas,1);l->addWidget(editorMiddle,1);
        // Keep only the seven quick tools, floating in the upper-right corner.
        quickTools=block("quickTools");quickTools->setParent(canvas);quickTools->setAttribute(Qt::WA_StyledBackground,true);auto* h=row(quickTools,4,5);
        auto addQuick=[&](QString name,QString glyph,std::function<void()> fn){auto* b=tool(name,glyph);h->addWidget(b);connectButton(b,fn);};
        addQuick("Visualização","maximize",[this]{viewPanel();});addQuick("Seleção","square-dashed",[this]{selectionPanel();});
        addQuick("Estabilizador","activity",[this]{stabilizerPanel();});
        addQuick("Formas","shapes",[this]{shapePanel();});addQuick("Régua","ruler",[this]{rulerPanel();});
        addQuick("Materiais","images",[this]{materialsPanel();});addQuick("Preferências","settings-2",[this]{settingsPanel();});
        // Float above the viewport, not in a full-height column that displaces the canvas.
        rail=block("rail");rail->setParent(canvas);rail->setAttribute(Qt::WA_StyledBackground,true);
        rail->setFixedSize(58,578);railLayout=col(rail,3,0);
        toolGroup=new QButtonGroup(this);toolGroup->setExclusive(true);
        for(int i=0;i<15;++i){auto* b=new RailButton(i);railLayout->addWidget(b,0,Qt::AlignHCenter);toolGroup->addButton(b,i);}
        connect(toolGroup,&QButtonGroup::idClicked,this,[this](int i){activateTool(i);});
        canvas->resized=[this]{placeEditorOverlays();};
        sizeControls=block("sizeControls");sizeControls->setParent(canvas);sizeControls->setAttribute(Qt::WA_StyledBackground,true);auto* cl=row(sizeControls,6,24);
        sizeControls->setFixedHeight(48);cl->addStretch();
        auto makeStep=[&](QString title,QString glyph,std::function<void()> fn){
            auto* t=tool(title,glyph);t->setIcon(icon(glyph,ink));t->setIconSize({19,19});t->setFixedSize(26,28);t->setMinimumSize(26,28);
            connectButton(t,fn);return t;
        };
        sizeBox=new QDoubleSpinBox;sizeBox->setObjectName("compactValue");sizeBox->setAccessibleName("Espessura do pincel");
        sizeBox->setDecimals(1);sizeBox->setRange(.1,1000);sizeBox->setValue(3);sizeBox->setSuffix(" px");sizeBox->setSingleStep(.5);sizeBox->setButtonSymbols(QAbstractSpinBox::NoButtons);sizeBox->setAlignment(Qt::AlignCenter);sizeBox->setFixedWidth(74);
        auto* ss=new QSlider(Qt::Horizontal);ss->setObjectName("compactSlider");ss->setAccessibleName("Espessura do pincel");ss->setRange(1,10000);ss->setValue(30);ss->setFixedWidth(150);
        auto* left=row(nullptr,0,5);left->addWidget(makeStep("Diminuir espessura","minus",[this]{sizeBox->stepDown();}));left->addWidget(sizeBox);left->addWidget(ss);left->addWidget(makeStep("Aumentar espessura","plus",[this]{sizeBox->stepUp();}));cl->addLayout(left);
        opacityBox=new QSpinBox;opacityBox->setObjectName("compactValue");opacityBox->setAccessibleName("Opacidade da cor");opacityBox->setRange(0,100);opacityBox->setValue(100);opacityBox->setSuffix("%");opacityBox->setSingleStep(5);opacityBox->setButtonSymbols(QAbstractSpinBox::NoButtons);opacityBox->setAlignment(Qt::AlignCenter);opacityBox->setFixedWidth(59);
        auto* os=new QSlider(Qt::Horizontal);os->setObjectName("compactSlider");os->setAccessibleName("Opacidade da cor");os->setRange(0,100);os->setValue(100);os->setFixedWidth(150);
        auto* right=row(nullptr,0,5);right->addWidget(makeStep("Diminuir opacidade","minus",[this]{opacityBox->stepDown();}));right->addWidget(opacityBox);right->addWidget(os);right->addWidget(makeStep("Aumentar opacidade","plus",[this]{opacityBox->stepUp();}));cl->addLayout(right);cl->addStretch();
        connect(sizeBox,&QDoubleSpinBox::valueChanged,this,[=](double v){brushSize=qRound(v*10);QSignalBlocker sb(ss);ss->setValue(std::min(brushSize,10000));});
        connect(ss,&QSlider::valueChanged,this,[=](int v){sizeBox->setValue(v/10.0);});
        connect(opacityBox,&QSpinBox::valueChanged,this,[=](int v){opacity=v;os->setValue(v);});
        connect(os,&QSlider::valueChanged,opacityBox,&QSpinBox::setValue);
        bottomDock=block("bottomDock");bottomDock->setParent(canvas);bottomDock->setAttribute(Qt::WA_StyledBackground,true);bottomDock->setFixedHeight(58);auto* b=row(bottomDock,0,0);
        auto addDock=[&](QString name,QString glyph,std::function<void()> fn){
            auto* t=tool(name,glyph);t->setObjectName("bottomAction");t->setIconSize({28,28});t->setFixedSize(56,46);
            auto* cell=block("dockCell");auto* layout=row(cell,0,0);layout->addWidget(t,0,Qt::AlignCenter);b->addWidget(cell,1);connectButton(t,fn);return t;
        };
        quickToggle=addDock("Lápis / Borracha","pencil",[this]{selectTool(lastQuickTool==4?5:4);});quickToggle->setObjectName("quickTool");quickToggle->setIconSize({35,35});updateQuickToggle();
        brushDock=addDock("Tipo de pincel","paintbrush",[this]{brushPanel();});brushDock->setObjectName("brushTip");brushDock->setIconSize({31,31});updateBrushPreview();
        colorDock=addDock("Cor","palette",[this]{colorPanel();});updateSwatch();
        hideDock=addDock("Ocultar barras","chevron-down",[this]{setBarsHidden(!barsHidden);});hideDock->setObjectName("hideBars");
        addDock("Desfazer","undo-2",[this]{if(undoMessage)notice("Nenhuma alteração de pintura.");});
        addDock("Refazer","redo-2",[this]{if(undoMessage)notice("Nenhuma alteração de pintura.");});
        layersDock=addDock("Camadas","layers",[this]{layersPanel();});
        addDock("Voltar","chevron-left",[this]{openGallery();});
        quickTools->show();sizeControls->show();bottomDock->show();placeEditorOverlays();
        // Preserve access to the existing popup mode without adding a ninth dock button.
        canvas->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(canvas,&QWidget::customContextMenuRequested,this,[this](const QPoint&){if(toolPosition==2&&!barsHidden)toolsPanel();});
        auto shortcut=[&](QString key,std::function<void()> fn){auto* s=new QShortcut(QKeySequence(key),editor);s->setContext(Qt::WidgetWithChildrenShortcut);connect(s,&QShortcut::activated,this,fn);};
        shortcut("T",[this]{toolsPanel();});shortcut("B",[this]{if(canvas->hasFocus())selectTool(4);});shortcut("E",[this]{if(canvas->hasFocus())selectTool(5);});shortcut("L",[this]{layersPanel();});shortcut("C",[this]{colorPanel();});shortcut("Esc",[this]{if(dock->isVisible()||(layerWindow&&layerWindow->isVisible())||(optionWindow&&optionWindow->isVisible()))closePanel();else openGallery();});
        shortcut("[",[this]{sizeBox->stepDown();});shortcut("]",[this]{sizeBox->stepUp();});
    }
    bool panelToggle(const QString& name){if(activePanel==name&&(dock->isVisible()||(layerWindow&&layerWindow->isVisible())||(optionWindow&&optionWindow->isVisible()))){closePanel();return true;}return false;}
    void updateSwatch(){if(colorDock){QPixmap p(28,28);p.fill(Qt::transparent);QPainter q(&p);q.setRenderHint(QPainter::Antialiasing);q.setBrush(currentColor);q.setPen(QPen(Qt::white,1.5));q.drawRoundedRect(QRectF(2,2,24,24),5,5);colorDock->setIcon(QIcon(p));colorDock->setIconSize({28,28});}}
    void toolsPanel(){
        if(panelToggle("Ferramentas"))return;auto* w=block("panel");auto* l=col(w,12);auto* g=new QGridLayout;g->setSpacing(6);
        for(int i=0;i<15;++i){auto* b=new QToolButton;b->setIcon(icon(tools[i].glyph));b->setIconSize({25,25});b->setText(QString::fromUtf8(tools[i].name));b->setToolTip(b->text());b->setToolButtonStyle(columns==1?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonTextUnderIcon);b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);b->setMinimumHeight(34);b->setCheckable(true);b->setChecked(i==activeTool);g->addWidget(b,i/columns,i%columns);connectButton(b,[this,i]{closePanel();activateTool(i);});}
        l->addLayout(g);l->addStretch();showPanel("Ferramentas",w,columns==1?270:415,Qt::LeftDockWidgetArea);
    }
    void brushPanel(){
        if(panelToggle("Pincéis"))return;
        auto* w=block("panel");auto* l=row(w,10,10);auto* library=block("brushLibrary");auto* lib=col(library,10,7);
        auto* tabs=new QComboBox;tabs->addItems({"Básicos","Personalizados","Online"});lib->addWidget(tabs);
        auto* search=new QLineEdit;search->setPlaceholderText("Buscar pincel");search->setClearButtonEnabled(true);lib->addWidget(search);
        auto* list=new QListWidget;list->setObjectName("brushList");lib->addWidget(list,1);l->addWidget(library,1);
        auto* options=block("panel");auto* opt=col(options,6,12);auto* name=label(brushes[brushIndex],"heading");name->setWordWrap(true);opt->addWidget(name);
        auto* preview=new QLabel;preview->setAlignment(Qt::AlignCenter);preview->setMinimumHeight(112);preview->setStyleSheet("background:#f8fafb;border-radius:6px;");opt->addWidget(preview);
        auto* size=new QDoubleSpinBox;size->setRange(.1,1000);size->setDecimals(1);size->setValue(sizeBox->value());size->setSuffix(" px");auto* op=new QSpinBox;op->setRange(0,100);op->setValue(opacity);op->setSuffix("%");
        opt->addWidget(label("Espessura","section"));opt->addWidget(size);opt->addWidget(label("Opacidade","section"));opt->addWidget(op);
        auto* reset=button("Restaurar");opt->addWidget(reset);auto* note=label("Prévia sintética do estilo de traço.","muted");note->setWordWrap(true);opt->addWidget(note);opt->addStretch();l->addWidget(options,1);
        auto previewStroke=[=]{QPixmap pm(210,96);pm.fill(QColor("#f8fafb"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
            QColor c=ink;c.setAlphaF(op->value()/100.0);QPen pen(c,std::clamp(size->value(),1.0,22.0),Qt::SolidLine,Qt::RoundCap);p.setPen(pen);
            QPainterPath path;path.moveTo(18,60);path.cubicTo(58,2,132,95,191,28);p.drawPath(path);preview->setPixmap(pm);};
        auto populate=[=]{QSignalBlocker guard(list);list->clear();if(tabs->currentIndex()!=0){list->addItem("Coleção indisponível nesta fase");list->item(0)->setFlags(Qt::NoItemFlags);return;}
            for(int i=0;i<brushes.size();++i)if(brushes[i].contains(search->text(),Qt::CaseInsensitive)){auto* it=new QListWidgetItem(brushes[i],list);it->setData(Qt::UserRole,i);if(i==brushIndex)list->setCurrentItem(it);}};
        connect(search,&QLineEdit::textChanged,w,[=]{populate();});connect(tabs,&QComboBox::currentIndexChanged,w,[=]{populate();});
        connect(list,&QListWidget::currentItemChanged,w,[=](QListWidgetItem* item){if(!item||!item->data(Qt::UserRole).isValid())return;brushIndex=item->data(Qt::UserRole).toInt();updateBrushPreview();name->setText(brushes[brushIndex]);size->setValue(brushIndex<3?3:brushIndex<6?6:brushIndex<10?8:brushIndex==10?4:15);previewStroke();});
        connect(size,&QDoubleSpinBox::valueChanged,w,[=](double v){sizeBox->setValue(v);previewStroke();});
        connect(op,&QSpinBox::valueChanged,w,[=](int v){opacityBox->setValue(v);previewStroke();});
        connect(sizeBox,&QDoubleSpinBox::valueChanged,size,&QDoubleSpinBox::setValue);connect(opacityBox,&QSpinBox::valueChanged,op,&QSpinBox::setValue);
        connectButton(reset,[=]{size->setValue(3);op->setValue(100);});populate();previewStroke();showPanel("Pincéis",w,500,Qt::LeftDockWidgetArea);
    }
    void colorPanel(){
        if(panelToggle("Cor"))return;
        auto* w=block("panel");auto* l=col(w,14,10);
        auto* picker=new QColorDialog(currentColor,w);picker->setWindowFlags(Qt::Widget);picker->setOptions(QColorDialog::DontUseNativeDialog|QColorDialog::NoButtons|QColorDialog::ShowAlphaChannel);l->addWidget(picker);
        auto* hex=new QLineEdit(currentColor.name(QColor::HexArgb));auto* apply=button("Aplicar HEX","check");auto* hr=row();hr->addWidget(label("HEX"));hr->addWidget(hex,1);hr->addWidget(apply);l->addLayout(hr);
        auto* history=row();auto* prev=button("Cor anterior");auto* swap=button("Trocar");history->addWidget(prev,1);history->addWidget(swap);l->addLayout(history);
        l->addWidget(label("Paleta","section"));auto* grid=new QGridLayout;
        auto change=[=](QColor c){if(!c.isValid())return;currentColor=c;QSignalBlocker guard(picker);picker->setCurrentColor(c);hex->setText(c.name(QColor::HexArgb));updateSwatch();};
        auto prevStyle=[=]{prev->setStyleSheet(QString("background:%1;color:%2;").arg(previousColor.name(),previousColor.lightness()>140?"#172336":"white"));};
        for(int i=0;i<swatches.size();++i){auto* sw=new QPushButton;sw->setFixedSize(36,32);sw->setToolTip(swatches[i].name());sw->setStyleSheet("background:"+swatches[i].name()+";border:1px solid #94a3b8;border-radius:4px;");grid->addWidget(sw,i/6,i%6);
            connectButton(sw,[=]{previousColor=currentColor;change(swatches[i]);prevStyle();});}
        l->addLayout(grid);l->addStretch();
        connect(picker,&QColorDialog::currentColorChanged,w,[=](QColor c){currentColor=c;hex->setText(c.name(QColor::HexArgb));updateSwatch();});
        connectButton(apply,[=]{QColor c(hex->text());if(!c.isValid()){notice("HEX inválido.");return;}previousColor=currentColor;change(c);prevStyle();});
        connectButton(swap,[=]{QColor c=previousColor;previousColor=currentColor;change(c);prevStyle();});connectButton(prev,[=]{change(previousColor);});prevStyle();
        showPanel("Cor",w,440,Qt::LeftDockWidgetArea);
    }
    void updateLayers(){canvas->update();if(layerWindow&&layerWindow->isVisible()&&refreshLayerPanel)refreshLayerPanel();}
    void layersPanel(bool force=false){
        if(!force&&panelToggle("Camadas"))return;
        dock->hide();if(optionWindow)optionWindow->hide();activePanel="Camadas";
        if(!layerWindow){
            layerWindow=new LayerWindow(canvas);
            auto* w=layerWindow;
            auto* root=col(w,8,6);
            // Drag-only header: no visible close or resize buttons.
            auto* header=block("layerHeader");header->setFixedHeight(25);header->setAttribute(Qt::WA_TransparentForMouseEvents);
            auto* hr=row(header,4,0);auto* title=label("Camadas","layerTitle");hr->addWidget(title);
            hr->addStretch();auto* handle=block("layerHandle");handle->setFixedSize(42,3);hr->addWidget(handle);hr->addStretch();
            auto* balance=block("layerClear");balance->setFixedWidth(title->sizeHint().width());hr->addWidget(balance);root->addWidget(header);
            auto* body=row(nullptr,0,6);root->addLayout(body,1);
            auto* left=block("layerSection");auto* ll=col(left,5,5);
            auto* preview=new LayerPreview(&document);ll->addWidget(preview,1);
            auto* previewActions=row(nullptr,0,1);ll->addLayout(previewActions);
            auto action=[](QString title,QString glyph,int size=28){
                auto* b=new QToolButton;b->setObjectName("layerAction");b->setIcon(panelIcon(glyph));b->setIconSize({size-7,size-7});
                b->setFixedSize(size,size);b->setAccessibleName(title);b->setToolTip(title);b->setCursor(Qt::PointingHandCursor);return b;};
            auto* add=action("Adicionar camada","plus",29);auto* duplicate=action("Adicionar camada especial","special-layer",29);
            auto* camera=action("Importar imagem","images",29);auto* flipCanvasH=action("Espelhar canvas horizontalmente","flip-horizontal",29);
            auto* flipCanvasV=action("Espelhar canvas verticalmente","flip-vertical",29);
            for(auto* t:{add,duplicate,camera,flipCanvasH,flipCanvasV})previewActions->addWidget(t,1,Qt::AlignCenter);
            body->addWidget(left,1);

            auto* middle=block("layerClear");auto* ml=col(middle,0,4);
            auto* selection=button("Camada de seleção","square-dashed");selection->setObjectName("selectionLayer");ml->addWidget(selection);connectButton(selection,[this]{selectionPanel();});
            auto* list=new QListWidget;list->setObjectName("layerList");list->setSpacing(1);list->setSelectionMode(QAbstractItemView::SingleSelection);
            list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);list->setUniformItemSizes(true);list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            ml->addWidget(list,1);
            auto* bg=row(nullptr,2,4);bg->addWidget(label("Fundo"));bg->addStretch();
            auto* bgGroup=new QButtonGroup(w);bgGroup->setExclusive(true);
            const QStringList bgNames={"Branco","Transparente claro","Transparente escuro"};
            for(int i=0;i<3;++i){auto* sw=action(bgNames[i],"",24);sw->setObjectName("layerBackground");sw->setCheckable(true);sw->setIcon(QIcon(checkerThumbnail(48,i)));sw->setIconSize({21,21});bgGroup->addButton(sw,i);bg->addWidget(sw);}
            ml->addLayout(bg);ml->addWidget(divider());
            auto* modes=row(nullptr,0,5);auto* clip=action("Recorte","corner-down-right",34);clip->setCheckable(true);auto* alpha=action("Bloqueio alfa","lock",34);alpha->setCheckable(true);
            modes->addWidget(clip);modes->addWidget(alpha);
            auto* blend=new QComboBox;blend->setObjectName("layerBlend");blend->addItems(blendModes);blend->setAccessibleName("Modo de mesclagem");modes->addWidget(blend,1);ml->addLayout(modes);
            auto* opacityRow=row(nullptr,0,5);auto* minus=action("Diminuir opacidade da camada","minus",27);auto* plus=action("Aumentar opacidade da camada","plus",27);
            auto* op=new QSpinBox;op->setObjectName("layerOpacity");op->setRange(0,100);op->setSuffix("%");op->setButtonSymbols(QAbstractSpinBox::NoButtons);op->setFixedWidth(43);op->setAlignment(Qt::AlignCenter);op->setAccessibleName("Opacidade da camada");
            auto* slider=new QSlider(Qt::Horizontal);slider->setObjectName("layerSlider");slider->setRange(0,100);slider->setAccessibleName("Opacidade da camada");slider->setMinimumWidth(90);
            opacityRow->addWidget(minus);opacityRow->addWidget(op);opacityRow->addWidget(slider,1);opacityRow->addWidget(plus);ml->addLayout(opacityRow);
            body->addWidget(middle,2);

            auto* right=block("layerSection");right->setFixedWidth(42);auto* rl=col(right,3,1);rl->addStretch();
            auto* clear=action("Limpar conteúdo da camada","clear-layer",34);
            auto* invert=action("Inverter cores da camada","invert-color",34);
            auto* transform=action("Transformar camada","move",34);auto* flipH=action("Espelhar camada horizontalmente","flip-horizontal",34);
            auto* flipV=action("Espelhar camada verticalmente","flip-vertical",34);
            for(auto* t:{clear,invert,transform,flipH,flipV})rl->addWidget(t,0,Qt::AlignHCenter);
            rl->addWidget(divider());
            auto* merge=action("Mesclar com a inferior","arrow-down-to-line",34);auto* del=action("Excluir camada","trash-2",34);
            auto* effects=action("Editar camada de ajuste","adjustment",34);auto* more=action("Mais opções","ellipsis",34);
            for(auto* t:{merge,del,effects,more})rl->addWidget(t,0,Qt::AlignHCenter);
            rl->addStretch();body->addWidget(right);

            auto sync=[=]{
                auto& a=document.get(document.active);
                QSignalBlocker b1(op),b2(slider),b3(blend),b4(clip),b5(alpha);
                op->setValue(a.opacity);slider->setValue(a.opacity);blend->setCurrentIndex(a.blend);clip->setChecked(a.clip);alpha->setChecked(a.alpha);
                if(auto* b=bgGroup->button(document.background))b->setChecked(true);
                del->setEnabled(document.layers.size()>1&&!a.locked);
                merge->setEnabled(!a.locked&&document.layers.front().id!=a.id);
                for(int i=0;i<list->count();++i){auto* item=list->item(i);const auto& layer=document.get(item->data(Qt::UserRole).toInt());
                    if(auto* cell=list->itemWidget(item)){
                        if(auto* value=cell->findChild<QLabel*>("layerRowOpacity"))value->setText(QString("%1%").arg(layer.opacity));
                        if(auto* mode=cell->findChild<QLabel*>("layerRowBlend"))mode->setText(blendModes.value(layer.blend,"Normal"));
                        if(auto* name=cell->findChild<QLabel*>("layerRowName"))name->setText(QString::fromStdWString(layer.name)+(layer.locked?"  • Bloqueada":"")+(document.solo==layer.id?"  • Solo":""));
                    }
                }
                preview->update();
            };
            auto refresh=[this,w]{QTimer::singleShot(0,w,[this]{if(refreshLayerPanel)refreshLayerPanel();});};
            refreshLayerPanel=[=]{
                QSignalBlocker guard(list);const int scroll=list->verticalScrollBar()->value();list->clear();
                for(auto it=document.layers.rbegin();it!=document.layers.rend();++it){
                    const int id=it->id;auto* item=new QListWidgetItem(list);item->setData(Qt::UserRole,id);item->setSizeHint({214,47});
                    auto* cell=new LayerRow;auto* cr=row(cell,3,4);
                    auto* thumb=label("");thumb->setPixmap(checkerThumbnail(36));thumb->setFixedSize(36,36);cr->addWidget(thumb);
                    auto* eye=action(it->visible?"Visibilidade (segure para Solo)":"Oculta (segure para Solo)",it->visible?"eye":"eye-off",23);eye->setObjectName("layerEye");cr->addWidget(eye);
                    auto* info=block("layerClear");auto* il=col(info,0,1);auto* line=row(nullptr,0,3);
                    auto* name=label(QString::fromStdWString(it->name),"layerRowName");name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);name->setToolTip(QString::fromStdWString(it->name));line->addWidget(name,1);
                    auto* value=label(QString("%1%").arg(it->opacity),"layerRowOpacity");line->addWidget(value);il->addLayout(line);
                    auto* mode=label(blendModes.value(it->blend,"Normal"),"layerRowBlend");il->addWidget(mode);cr->addWidget(info,1);
                    auto* grip=new LayerGrip;grip->setObjectName("layerAction");cr->addWidget(grip);
                    list->setItemWidget(item,cell);if(id==document.active)list->setCurrentItem(item);
                    cell->selected=[=]{list->setCurrentItem(item);document.active=id;sync();};
                    auto started=std::make_shared<QElapsedTimer>();connect(eye,&QAbstractButton::pressed,w,[started]{started->start();});
                    connect(eye,&QAbstractButton::clicked,w,[=]{if(started->isValid()&&started->elapsed()>=500)document.toggleSolo(id);else document.toggle(id);refresh();});
                    grip->dropped=[=](QPoint world){auto* target=list->itemAt(list->viewport()->mapFromGlobal(world));if(target&&document.moveLayer(id,target->data(Qt::UserRole).toInt()))refresh();};
                }
                list->verticalScrollBar()->setValue(scroll);sync();
            };
            connect(list,&QListWidget::currentItemChanged,w,[=](QListWidgetItem* item){if(item){document.active=item->data(Qt::UserRole).toInt();sync();}});
            connectButton(add,[=]{document.add();refresh();});
            connectButton(duplicate,[=]{
                QMenu m;
                for(const auto& n:QStringList{"Pasta de camadas","Camada vetorial","Camada 3D","Camada de ajuste","Camada a partir do canvas"}){
                    m.addAction(n,this,[this,n]{if(n=="Camada de ajuste")filterPanel();else notice(n+" · suporte do motor pendente.");});
                }
                m.addAction("Duplicar camada",this,[=]{document.duplicate();refresh();});menuAt(duplicate,m);
            });
            connectButton(camera,[this]{materialsPanel();});
            connectButton(flipCanvasH,[this]{notice("Espelhamento horizontal de todas as camadas exige o motor de desenho.");});
            connectButton(flipCanvasV,[this]{notice("Espelhamento vertical de todas as camadas exige o motor de desenho.");});
            connectButton(clear,[this]{notice("Limpar o conteúdo sem excluir a camada exige o motor de desenho.");});
            connectButton(invert,[this]{notice("Inverter as cores da camada exige o motor de desenho.");});
            connectButton(transform,[this]{activateTool(0);});
            connectButton(flipH,[this]{notice("Espelhamento horizontal exige o motor de desenho.");});
            connectButton(flipV,[this]{notice("Espelhamento vertical exige o motor de desenho.");});
            connectButton(merge,[this]{notice("Mesclagem exige o motor de desenho.");});
            connectButton(effects,[this]{filterPanel();});
            connectButton(del,[=]{if(!document.get(document.active).locked){document.erase();refresh();}});
            connect(bgGroup,&QButtonGroup::idClicked,w,[=](int i){document.background=i;canvas->update();preview->update();});
            connect(slider,&QSlider::valueChanged,op,&QSpinBox::setValue);
            connect(op,&QSpinBox::valueChanged,w,[=](int v){document.get(document.active).opacity=v;sync();});
            connectButton(minus,[=]{op->setValue(op->value()-1);});connectButton(plus,[=]{op->setValue(op->value()+1);});
            connect(blend,&QComboBox::currentIndexChanged,w,[=](int v){document.get(document.active).blend=v;sync();});
            connect(clip,&QToolButton::toggled,w,[=](bool v){document.get(document.active).clip=v;});
            connect(alpha,&QToolButton::toggled,w,[=](bool v){document.get(document.active).alpha=v;});
            connectButton(more,[=]{
                QMenu m;auto& a=document.get(document.active);
                m.addAction("Renomear",this,[=]{bool ok;auto name=QInputDialog::getText(this,"Renomear camada","Nome",QLineEdit::Normal,QString::fromStdWString(document.get(document.active).name),&ok).trimmed();
                    if(ok&&!name.isEmpty()&&name.size()<=80){document.get(document.active).name=name.toStdWString();sync();}});
                for(const auto& n:QStringList{"Branco para transparência (cinza)","Branco para transparência (cor)","Selecionar pixels opacos","Rasterizar","Exportar camada em PNG"}){
                    m.addAction(n,this,[this,n]{notice(n+" · necessita do motor de desenho.");});
                }
                m.addAction(a.locked?"Desbloquear camada":"Bloquear camada",this,[=]{auto& l=document.get(document.active);l.locked=!l.locked;sync();});
                m.addAction("Alternar Solo",this,[=]{document.toggleSolo(document.active);refresh();});
                auto shift=[=](int delta){auto it=std::find_if(document.layers.begin(),document.layers.end(),[&](auto& l){return l.id==document.active;});auto pos=std::distance(document.layers.begin(),it);
                    auto target=pos+delta;if(target>=0&&target<static_cast<decltype(target)>(document.layers.size())){document.moveLayer(document.active,document.layers[static_cast<size_t>(target)].id);refresh();}};
                auto* up=m.addAction("Subir camada",this,[=]{shift(1);});up->setEnabled(document.layers.back().id!=a.id);
                auto* down=m.addAction("Descer camada",this,[=]{shift(-1);});down->setEnabled(document.layers.front().id!=a.id);
                menuAt(more,m);
            });
        }
        refreshLayerPanel();
        if(!layerPlaced){layerWindow->resize(690,500);layerWindow->move(std::max(8,canvas->width()-layerWindow->width()-12),std::max(8,canvas->height()-layerWindow->height()-118));layerPlaced=true;}
        layerWindow->fit();layerWindow->show();placeEditorOverlays();
    }
    void viewPanel(){
        if(panelToggle("Visualização"))return;auto* w=block("panel");auto* l=col(w,14,10);
        auto* grid=new QCheckBox("Grade");grid->setChecked(canvas->grid);auto* manga=new QCheckBox("Guias de quadrinhos");manga->setChecked(canvas->manga);
        auto* ref=new QCheckBox("Janela de referência");ref->setChecked(referenceDock->isVisible());l->addWidget(grid);l->addWidget(manga);l->addWidget(ref);
        connect(grid,&QCheckBox::toggled,w,[=](bool v){canvas->grid=v;canvas->update();});connect(manga,&QCheckBox::toggled,w,[=](bool v){canvas->manga=v;canvas->update();});
        connect(ref,&QCheckBox::toggled,w,[=](bool v){referenceDock->setVisible(v);});
        auto* settings=button("Ajustar grade");l->addWidget(settings);connectButton(settings,[this]{gridPanel();});
        auto* interpolation=new QComboBox;interpolation->addItems({"Suave","Pixelizado"});interpolation->setCurrentIndex(canvas->smooth?0:1);l->addWidget(label("Interpolação (estado visual)"));l->addWidget(interpolation);connect(interpolation,&QComboBox::currentIndexChanged,w,[=](int i){canvas->smooth=i==0;});
        auto* reset=button("Ajustar tela");l->addWidget(reset);connectButton(reset,[this]{canvas->reset();});l->addStretch();showPanel("Visualização",w,300);
    }
    void gridPanel(){
        auto* w=block("panel");auto* l=col(w,14,10);auto* f=new QFormLayout;
        auto add=[&](QString n,int min,int max,int v,int* target){auto* box=new QSpinBox;box->setRange(min,max);box->setValue(v);f->addRow(n,box);connect(box,&QSpinBox::valueChanged,w,[=](int value){*target=value;canvas->update();});return box;};
        auto* a=add("Intervalo",1,8192,canvas->interval,&canvas->interval);auto* b=add("Grade maior",1,8192,canvas->major,&canvas->major);auto* x=add("Origem X",-16384,16384,canvas->offsetX,&canvas->offsetX);auto* y=add("Origem Y",-16384,16384,canvas->offsetY,&canvas->offsetY);l->addLayout(f);
        auto choose=[&](QString n,QColor* color){auto* btn=button(n);l->addWidget(btn);connectButton(btn,[=]{auto c=QColorDialog::getColor(*color,this,n);if(c.isValid()){*color=c;canvas->update();}});};choose("Cor da grade",&canvas->gridColor);choose("Cor da grade maior",&canvas->majorColor);
        auto* reset=button("Restaurar");l->addWidget(reset);connectButton(reset,[=]{a->setValue(64);b->setValue(256);x->setValue(0);y->setValue(0);canvas->gridColor="#8095ab";canvas->majorColor="#b8c7d6";canvas->update();});l->addStretch();showPanel("Ajustes da grade",w,320);
    }
    void savePrefs(){QSettings s("SrTristeSad","PaintInterface");s.setValue("toolPosition",toolPosition);s.setValue("popupColumns",columns);s.setValue("tips",showTips);s.setValue("invertWheel",canvas->invert);s.setValue("undoMessage",undoMessage);}
    void settingsPanel(){
        if(panelToggle("Preferências"))return;auto* w=block("panel");auto* l=col(w,14,10);auto* form=new QFormLayout;
        auto* position=new QComboBox;position->addItems({"Esquerda","Direita","Popup"});position->setCurrentIndex(toolPosition);auto* cols=new QSpinBox;cols->setRange(1,3);cols->setValue(columns);form->addRow("Ferramentas",position);form->addRow("Colunas do popup",cols);l->addLayout(form);
        auto* tips=new QCheckBox("Mostrar dicas de ferramentas");tips->setChecked(showTips);auto* invert=new QCheckBox("Inverter roda do mouse");invert->setChecked(canvas->invert);auto* undo=new QCheckBox("Mensagens de desfazer/refazer");undo->setChecked(undoMessage);l->addWidget(tips);l->addWidget(invert);l->addWidget(undo);l->addStretch();
        connect(position,&QComboBox::currentIndexChanged,w,[=](int v){toolPosition=v;updateRail();savePrefs();});connect(cols,&QSpinBox::valueChanged,w,[=](int v){columns=v;savePrefs();});connect(tips,&QCheckBox::toggled,w,[=](bool v){showTips=v;updateRail();savePrefs();});connect(invert,&QCheckBox::toggled,w,[=](bool v){canvas->invert=v;savePrefs();});connect(undo,&QCheckBox::toggled,w,[=](bool v){undoMessage=v;savePrefs();});showPanel("Preferências",w,335);
    }
    // The shell stores editable settings independently of the future raster engine.
    QMap<QString,QVariant> optionValues;
    void choice(QFormLayout* f,QString key,QString caption,QStringList values,int initial=0){
        auto* box=new QComboBox;box->addItems(values);box->setCurrentIndex(std::clamp(optionValues.value(key,initial).toInt(),0,static_cast<int>(values.size())-1));
        box->setAccessibleName(caption);f->addRow(caption,box);
        connect(box,&QComboBox::currentIndexChanged,box,[this,key](int v){optionValues[key]=v;});
    }
    QSpinBox* number(QFormLayout* f,QString key,QString caption,int lo,int hi,int initial,QString unit={}){
        auto* box=new QSpinBox;box->setRange(lo,hi);box->setSuffix(unit);box->setValue(optionValues.value(key,initial).toInt());box->setAccessibleName(caption);f->addRow(caption,box);
        connect(box,&QSpinBox::valueChanged,box,[this,key](int v){optionValues[key]=v;});return box;
    }
    void flag(QFormLayout* f,QString key,QString caption,bool initial=false){
        auto* box=new QCheckBox;box->setChecked(optionValues.value(key,initial).toBool());box->setAccessibleName(caption);f->addRow(caption,box);
        connect(box,&QCheckBox::toggled,box,[this,key](bool v){optionValues[key]=v;});
    }
    void colorField(QFormLayout* f,QString key,QString caption,QColor initial=Qt::black){
        auto* b=button("");auto update=[=]{QColor c=optionValues.value(key,initial).value<QColor>();b->setText(c.name());b->setStyleSheet(QString("background:%1;color:%2;").arg(c.name(),c.lightness()>145?"#172336":"white"));};
        update();f->addRow(caption,b);connectButton(b,[=]{QColor c=QColorDialog::getColor(optionValues.value(key,initial).value<QColor>(),this,caption);if(c.isValid()){optionValues[key]=c;update();}});
    }
    void configPanel(QString name,int width,std::function<void(QFormLayout*,QVBoxLayout*)> populate){
        if(panelToggle(name))return;auto* w=block("panel");auto* l=col(w,12,8);auto* f=new QFormLayout;f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        l->addLayout(f);populate(f,l);
        auto* note=label("Ajustes da interface · processamento de imagem ainda não integrado.","muted");note->setWordWrap(true);l->addWidget(note);
        auto* ok=button("Concluir","check",true);l->addWidget(ok);connectButton(ok,[this]{closePanel();});showPanel(name,w,width);
    }
    void selectionPanel(){configPanel("Seleção",350,[this](auto* f,auto* l){
        choice(f,"selection.mode","Operação",{"Substituir","Adicionar","Subtrair","Interseção"});
        number(f,"selection.expand","Expandir / contrair",-100,100,0," px");number(f,"selection.feather","Suavização",0,100,0," px");
        for(const auto& n:QStringList{"Selecionar tudo","Limpar seleção","Inverter seleção","Intervalo de cores","Cortar","Copiar","Colar"}){
            auto* b=button(n);l->addWidget(b);connectButton(b,[this,n]{notice(n+" · necessita do motor de desenho.");});}
    });}
    void stabilizerPanel(){configPanel("Estabilizador",350,[this](auto* f,auto*){
        number(f,"stroke.stabilize","Estabilização",0,30,0);choice(f,"stroke.mode","Método",{"Durante o traço","Após o traço"});
        flag(f,"stroke.forceFade","Forçar afinamento");number(f,"stroke.start","Início",0,100,0,"%");number(f,"stroke.end","Fim",0,100,0,"%");
        choice(f,"stroke.shape","Traçado",{"Livre","Reta","Retângulo","Círculo","Elipse","Polígono","Curva Bézier","Polilinha"});
    });}
    void shapePanel(){configPanel("Formas",360,[this](auto* f,auto*){
        choice(f,"shape.type","Forma",{"Reta","Retângulo","Retângulo arredondado","Círculo","Elipse","Polígono","Seta","Balão","Curva Bézier","Polilinha"});
        choice(f,"shape.mode","Estilo",{"Contorno","Preenchimento","Ambos"});number(f,"shape.sides","Lados",3,32,5);number(f,"shape.round","Arredondamento",0,100,8,"%");
        flag(f,"shape.keep","Manter proporção");colorField(f,"shape.fill","Preenchimento",Qt::white);
    });}
    void rulerPanel(){configPanel("Régua",365,[this](auto* f,auto*){
        choice(f,"ruler.type","Tipo",{"Desativada","Reta","Circular","Elíptica","Radial","Espelho","Caleidoscópio","Matriz","Matriz em perspectiva"});
        number(f,"ruler.angle","Ângulo",-360,360,0,"°");number(f,"ruler.count","Divisões",2,32,6);
        number(f,"ruler.distance","Intervalo",1,2048,64," px");number(f,"ruler.x","Centro X",-16384,16384,document.width/2," px");number(f,"ruler.y","Centro Y",-16384,16384,document.height/2," px");
        flag(f,"ruler.snap","Aderir à régua",true);flag(f,"ruler.show","Mostrar guia",true);
    });}
    void materialsPanel(){configPanel("Materiais",390,[this](auto* f,auto* l){
        choice(f,"materials.category","Coleção",{"Favoritos","Texturas","Fundos","Retículas","Padrões","Balões","Formas","Imagens locais"});
        auto* search=new QLineEdit;search->setPlaceholderText("Buscar material");f->addRow("Pesquisa",search);
        auto* b=button("Escolher imagem local","images");l->addWidget(b);connectButton(b,[this]{auto path=QFileDialog::getOpenFileName(this,"Escolher imagem",{},"Imagens (*.png *.jpg *.jpeg *.webp *.bmp)");if(!path.isEmpty()){optionValues["materials.local"]=path;notice("Imagem selecionada; importação requer o motor.");}});
        auto* note=label("Biblioteca de materiais ainda não instalada.","muted");note->setWordWrap(true);l->addWidget(note);
    });}
    void transformPanel(){configPanel("Transformar",380,[this](auto* f,auto*){
        choice(f,"transform.mode","Modo",{"Mover e escalar","Perspectiva","Malha"});
        choice(f,"transform.target","Alvo",{"Camada selecionada","Todas as camadas"});flag(f,"transform.scale","Escala",true);flag(f,"transform.rotate","Rotação",true);
        number(f,"transform.x","X",-16384,16384,0," px");number(f,"transform.y","Y",-16384,16384,0," px");number(f,"transform.zoom","Escala",1,1000,100,"%");number(f,"transform.angle","Ângulo",-360,360,0,"°");
        choice(f,"transform.interp","Interpolação",{"Vizinho próximo","Bilinear","Bicúbica"},2);flag(f,"transform.repeat","Repetir");flag(f,"transform.frame","Mostrar moldura",true);
        number(f,"transform.meshx","Colunas da malha",2,20,4);number(f,"transform.meshy","Linhas da malha",2,20,4);
    });}
    void fillPanel(bool wand){const QString k=wand?"wand.":"bucket.";configPanel(wand?"Varinha mágica":"Balde",365,[this,k,wand](auto* f,auto*){
        choice(f,k+"target","Referência",{"Camada atual","Todas as camadas","Camada de referência"});
        choice(f,k+"mode","Modo",wand?QStringList{"Substituir","Adicionar","Subtrair"}:QStringList{"Preencher","Apagar","Preencher região","Apagar região"});
        number(f,k+"tolerance","Tolerância",0,100,15,"%");number(f,k+"expand","Expansão",-20,100,0," px");number(f,k+"gap","Fechar lacunas",0,100,0," px");
        flag(f,k+"aa","Suavização",true);flag(f,k+"unpainted","Reconhecer áreas não pintadas");flag(f,k+"continuous","Contínuo",true);
    });}
    void lassoPanel(){configPanel("Laço",330,[this](auto* f,auto*){
        choice(f,"lasso.shape","Forma",{"Livre","Poligonal","Retangular","Elíptica"});choice(f,"lasso.mode","Modo",{"Substituir","Adicionar","Subtrair","Interseção"});flag(f,"lasso.aa","Suavização",true);number(f,"lasso.feather","Suavizar borda",0,100,0," px");
    });}
    void strokePanel(QString name,QString k){configPanel(name,330,[this,k](auto* f,auto*){
        number(f,k+"size","Espessura",1,1000,qRound(sizeBox->value())," px");number(f,k+"strength","Intensidade",0,100,50,"%");choice(f,k+"target","Referência",{"Camada atual","Todas as camadas"});
    });}
    void specialPanel(){configPanel("Caneta especial",360,[this](auto* f,auto*){
        choice(f,"special.type","Tipo",{"Liquificar","Preenchimento com laço","Borracha com laço","Clonagem"});choice(f,"special.liquify","Liquificar",{"Empurrar","Expandir","Contrair","Girar à esquerda","Girar à direita","Reconstruir"});
        number(f,"special.size","Espessura",1,1000,40," px");number(f,"special.strength","Intensidade",0,100,50,"%");flag(f,"special.aa","Suavização",true);
    });}
    void vectorPanel(){configPanel("Vetor",360,[this](auto* f,auto*){
        choice(f,"vector.mode","Operação",{"Criar traço","Selecionar traço","Editar pontos","Adicionar ponto","Excluir ponto","Dividir traço","Unir traços"});
        number(f,"vector.width","Espessura",1,1000,3," px");flag(f,"vector.close","Fechar caminho");flag(f,"vector.fill","Preencher");colorField(f,"vector.color","Cor");
    });}
    void textPanel(){configPanel("Texto",400,[this](auto* f,auto*){
        auto* text=new QTextEdit;text->setPlaceholderText("Digite seu texto");text->setPlainText(optionValues.value("text.content").toString());text->setMinimumHeight(75);f->addRow("Texto",text);
        connect(text,&QTextEdit::textChanged,text,[this,text]{optionValues["text.content"]=text->toPlainText();});
        auto* font=new QFontComboBox;font->setCurrentFont(QFont(optionValues.value("text.font","Segoe UI").toString()));f->addRow("Fonte",font);connect(font,&QFontComboBox::currentFontChanged,font,[this](const QFont& v){optionValues["text.font"]=v.family();});
        number(f,"text.size","Tamanho",1,1000,24," px");flag(f,"text.bold","Negrito");flag(f,"text.italic","Itálico");choice(f,"text.align","Alinhamento",{"Esquerda","Centro","Direita"});flag(f,"text.vertical","Vertical");
        number(f,"text.spacing","Espaçamento",-50,100,0," px");number(f,"text.line","Entrelinhas",0,300,100,"%");colorField(f,"text.color","Cor");colorField(f,"text.outline","Cor do contorno",Qt::white);number(f,"text.border","Contorno",0,50,0," px");
    });}
    void framesPanel(){configPanel("Divisor de quadros",400,[this](auto* f,auto*){
        choice(f,"frames.mode","Operação",{"Adicionar quadro","Dividir quadro","Selecionar / editar","Excluir quadro"});number(f,"frames.marginx","Margem horizontal",0,1000,30," px");number(f,"frames.marginy","Margem vertical",0,1000,30," px");
        number(f,"frames.gapx","Intervalo horizontal",0,1000,20," px");number(f,"frames.gapy","Intervalo vertical",0,1000,40," px");number(f,"frames.stroke","Espessura da borda",0,100,4," px");colorField(f,"frames.border","Cor da borda");colorField(f,"frames.fill","Preenchimento",Qt::white);number(f,"frames.alpha","Opacidade do preenchimento",0,100,0,"%");
    });}
    void eyedropperPanel(){configPanel("Conta-gotas",310,[this](auto* f,auto*){
        choice(f,"eyedropper.source","Amostragem",{"Todas as camadas","Camada atual"});flag(f,"eyedropper.alpha","Capturar opacidade",true);flag(f,"eyedropper.return","Voltar ao pincel",true);
    });}
    void canvasPanel(){configPanel("Tela",390,[this](auto* f,auto*){
        choice(f,"canvas.operation","Operação",{"Alterar tamanho da tela","Redimensionar imagem","Recortar","Girar","Espelhar","Modo de cor"});
        auto* width=number(f,"canvas.width","Largura",1,16384,document.width," px");auto* height=number(f,"canvas.height","Altura",1,16384,document.height," px");
        flag(f,"canvas.ratio","Manter proporção",true);const double ratio=static_cast<double>(document.width)/std::max(1,document.height);
        connect(width,&QSpinBox::valueChanged,height,[=](int v){if(optionValues.value("canvas.ratio",true).toBool()){QSignalBlocker b(height);height->setValue(qRound(v/ratio));optionValues["canvas.height"]=height->value();}});
        connect(height,&QSpinBox::valueChanged,width,[=](int v){if(optionValues.value("canvas.ratio",true).toBool()){QSignalBlocker b(width);width->setValue(qRound(v*ratio));optionValues["canvas.width"]=width->value();}});
        choice(f,"canvas.origin","Âncora",{"Superior esquerda","Superior centro","Superior direita","Centro esquerda","Centro","Centro direita","Inferior esquerda","Inferior centro","Inferior direita"},4);number(f,"canvas.dpi","Resolução",1,1200,300," DPI");choice(f,"canvas.angle","Rotação",{"90° direita","90° esquerda","180°"});choice(f,"canvas.flip","Espelhar",{"Horizontal","Vertical"});choice(f,"canvas.color","Modo de cor",{"RGB","CMYK","Escala de cinza"});
    });}
    void filterPanel(){
        if(panelToggle("Efeitos e filtros"))return;
        auto* w=block("panel");auto* l=col(w,10,8);auto* category=new QComboBox;
        const QVector<QPair<QString,QStringList>> catalog={
            {"Cor",{"Brilho e contraste","Curvas de tom","Matiz, saturação e luminosidade","Equilíbrio de cores","Extrair linhas","Detectar contorno manuscrito","Detectar bordas","Alterar cor do desenho","Monocromático","Escala de cinza","Preto e branco","Posterizar","Inverter cores","Mapa de degradê","Níveis","Substituir cor"}},
            {"Desfoque",{"Gaussiano","Zoom","Movimento","Rotação","Lente","Mosaico","Nitidez","Vidro fosco"}},
            {"Estilo",{"Contorno duplo","Vitral","Borda molhada","Brilho interno","Chanfro interno","Chanfro externo","Relevo","Alto-relevo","Alto-relevo HQ","Gota","Contorno externo","Brilho externo","Cetim","Sombra projetada","Extrusão","Raios de luz"}},
            {"Desenho",{"Degradê linear","Degradê circular","Degradê radial","Linhas radiais","Linhas de velocidade","Nuvens","Código QR"}},
            {"Inteligentes",{"Aquarela","Remover fundo"}},
            {"Artístico",{"Fundo de animação","Fundo de quadrinho","Desvio cromático","Glitch","Ruído","Jogo retrô","Cromado","Bloom","Filtro de estrelas","Translúcido"}},
            {"Pixelização",{"Cristais","Hexagonal","Quadrada","Triangular","Pontilhismo","Pontos hexagonais","Pontos quadrados"}},
            {"Transformação",{"Expansão","Olho de peixe","Esférico","Ondas","Ondulação","Redemoinho","Coordenadas polares"}},
            {"Molduras",{"Tabela","Moldura desfocada"}},{"Animação",{"Chuva"}}
        };
        for(const auto& c:catalog)category->addItem(c.first);category->setCurrentIndex(std::clamp(optionValues.value("filter.category",0).toInt(),0,static_cast<int>(catalog.size())-1));l->addWidget(category);
        auto* body=row(nullptr,0,8);auto* list=new QListWidget;list->setMinimumWidth(180);list->setMinimumHeight(240);body->addWidget(list,1);auto* params=block("panel");auto* pl=col(params,4,7);auto* form=new QFormLayout;pl->addWidget(label("Parâmetros","section"));pl->addLayout(form);pl->addStretch();body->addWidget(params,1);l->addLayout(body,1);
        auto refresh=[=](int i){QSignalBlocker guard(list);list->clear();list->addItems(catalog[i].second);list->setCurrentRow(-1);};
        auto update=[=](int index){while(form->rowCount())form->removeRow(0);if(index<0)return;const int c=category->currentIndex();const QString n=list->item(index)->text();const QString k="filter."+catalog[c].first+"."+n+".";
            if(n=="Brilho e contraste"){number(form,k+"brightness","Brilho",-100,100,0);number(form,k+"contrast","Contraste",-100,100,0);}
            else if(n=="Matiz, saturação e luminosidade"){number(form,k+"hue","Matiz",-180,180,0,"°");number(form,k+"sat","Saturação",-100,100,0);number(form,k+"light","Luminosidade",-100,100,0);}
            else if(n=="Tabela"){number(form,k+"cols","Colunas",1,50,2);number(form,k+"rows","Linhas",1,50,2);number(form,k+"line","Borda",0,100,3," px");number(form,k+"gap","Espaço",0,500,10," px");number(form,k+"margin","Margem",0,500,10," px");}
            else if(n=="Gaussiano"||n=="Mosaico"){number(form,k+"radius",n=="Mosaico"?"Tamanho":"Raio",1,100,8," px");}
            else if(n=="Sombra projetada"){number(form,k+"radius","Raio",0,100,8," px");number(form,k+"distance","Distância",0,100,8," px");number(form,k+"angle","Ângulo",-180,180,45,"°");colorField(form,k+"color","Cor");number(form,k+"alpha","Opacidade",0,100,75,"%");}
            else {auto* state=label("Parâmetros específicos pendentes de integração.","muted");state->setWordWrap(true);form->addRow(state);}
        };
        connect(category,&QComboBox::currentIndexChanged,w,[=](int v){optionValues["filter.category"]=v;refresh(v);list->setCurrentRow(0);});
        connect(list,&QListWidget::currentRowChanged,w,update);refresh(category->currentIndex());list->setCurrentRow(0);
        auto* note=label("Catálogo de efeitos. Nesta fase, não há aplicação nem prévia de pixels.","muted");note->setWordWrap(true);l->addWidget(note);
        auto* ok=button("Concluir","check",true);l->addWidget(ok);connectButton(ok,[this]{closePanel();});showPanel("Efeitos e filtros",w,620);
    }
    void activateTool(int i){
        selectTool(i);
        switch(i){
        case 0:transformPanel();break;case 1:fillPanel(true);break;case 2:lassoPanel();break;case 3:filterPanel();break;
        case 4:case 5:closePanel();break;case 6:strokePanel("Borrar","smudge.");break;case 7:strokePanel("Desfoque","blur.");break;
        case 8:specialPanel();break;case 9:fillPanel(false);break;case 10:vectorPanel();break;case 11:textPanel();break;case 12:framesPanel();break;case 13:eyedropperPanel();break;case 14:canvasPanel();break;
        }
    }

public:
    MainWindow(){
        setWindowTitle("Paint Interface");resize(1280,820);setMinimumSize(875,710);setDockOptions(QMainWindow::AllowNestedDocks|QMainWindow::AnimatedDocks);statusBar()->setSizeGripEnabled(true);
        pages=new QStackedWidget;setCentralWidget(pages);
        dock=new QDockWidget("Painel",this);dock->setAllowedAreas(Qt::LeftDockWidgetArea|Qt::RightDockWidgetArea);dock->setFeatures(QDockWidget::DockWidgetClosable|QDockWidget::DockWidgetMovable|QDockWidget::DockWidgetFloatable);addDockWidget(Qt::RightDockWidgetArea,dock);dock->hide();
        referenceDock=new QDockWidget("Referência",this);auto* refCanvas=new Canvas;refCanvas->doc=&document;refCanvas->setMinimumSize(170,150);referenceDock->setWidget(refCanvas);referenceDock->setAllowedAreas(Qt::RightDockWidgetArea|Qt::LeftDockWidgetArea);addDockWidget(Qt::RightDockWidgetArea,referenceDock);referenceDock->hide();
        buildHome();buildGallery();buildEditor();pages->addWidget(home);pages->addWidget(galleryPage);pages->addWidget(editor);pages->setCurrentWidget(home);
        QSettings prefs("SrTristeSad","PaintInterface");toolPosition=std::clamp(prefs.value("toolPosition",0).toInt(),0,2);columns=std::clamp(prefs.value("popupColumns",3).toInt(),1,3);showTips=prefs.value("tips",true).toBool();canvas->invert=prefs.value("invertWheel",false).toBool();undoMessage=prefs.value("undoMessage",true).toBool();updateRail();refreshGallery();qApp->installEventFilter(this);
    }
    bool capture(const QString& path){
        resize(1280,820);toolPosition=0;updateRail();
        openGallery();const int id=gallery.add(L"Sem título",false,1800,2400);openDocument(id);
        for(int i=0;i<5;++i)document.add();
        document.get(document.active).opacity=83;document.get(document.active).blend=1;
        document.get(document.layers[1].id).visible=false;sizeBox->setValue(5.0);canvas->zoom=1.35;canvas->update();
        QApplication::processEvents();QDir().mkpath(path);
        if(!grab().save(QDir(path).filePath("Editor.png")))return false;
        layersPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Camadas.png")))return false;
        for(auto spec:QVector<QPair<int,QString>>{{3,"Editor-Efeitos.png"},{12,"Editor-Quadros.png"},{14,"Editor-Tela.png"},{11,"Editor-Texto.png"}}){
            closePanel();activateTool(spec.first);QApplication::processEvents();
            if(!grab().save(QDir(path).filePath(spec.second)))return false;
        }
        closePanel();rulerPanel();QApplication::processEvents();
        return grab().save(QDir(path).filePath("Editor-Regua.png"));
    }
    // Smoke checks for CI: exercise the real screen construction and panel layout.
    bool smoke(){
        openGallery();newCanvas();QApplication::processEvents();
        if(activePanel!="Nova tela"||!dock->isVisible())return false;
        int id=gallery.add(L"Teste",false,1000,800);openDocument(id);QApplication::processEvents();
        if(pages->currentWidget()!=editor||document.layers.size()!=1)return false;
        // Check the actual floating rail's geometry and its existing position setting.
        int previousPosition=toolPosition;toolPosition=0;updateRail();QApplication::processEvents();
        if(rail->parentWidget()!=canvas||rail->width()!=58||rail->height()<500||!rail->isVisible()||
            rail->x()!=6||toolGroup->buttons().size()!=15||bottomDock->parentWidget()!=canvas||
            sizeControls->parentWidget()!=canvas||bottomDock->geometry().bottom()!=canvas->height()-1||
            sizeControls->geometry().bottom()+1!=bottomDock->y()||
            quickTools->parentWidget()!=canvas||quickTools->geometry().right()!=canvas->width()-11||
            quickTools->y()!=10||quickTools->findChildren<QToolButton*>(QString(),Qt::FindDirectChildrenOnly).size()!=7||
            editor->layout()->count()!=1)return false;
        toolPosition=1;updateRail();if(rail->geometry().right()!=canvas->width()-7)return false;
        toolPosition=2;updateRail();if(rail->isVisible())return false;
        toolPosition=previousPosition;updateRail();
        quickToggle->click();if(activeTool!=5)return false;
        quickToggle->click();if(activeTool!=4)return false;
        hideDock->click();QApplication::processEvents();
        if(!barsHidden||quickTools->isVisible()||sizeControls->isVisible()||rail->isVisible()||!hideDock->isVisible())return false;
        hideDock->click();QApplication::processEvents();
        if(barsHidden||!quickTools->isVisible()||!sizeControls->isVisible())return false;
        for(auto f:{&MainWindow::brushPanel,&MainWindow::colorPanel,&MainWindow::viewPanel,&MainWindow::settingsPanel,&MainWindow::toolsPanel}){(this->*f)();QApplication::processEvents();if(!optionWindow||!optionWindow->isVisible()||dock->isVisible()||optionWindow->parentWidget()!=canvas)return false;}
        for(int i:{0,1,2,3,6,7,8,9,10,11,12,13,14}){
            closePanel();activateTool(i);QApplication::processEvents();
            if(!optionWindow||!optionWindow->isVisible()||activeTool!=i)return false;
        }
        closePanel();rulerPanel();if(activePanel!="Régua"||!optionWindow->isVisible())return false;
        closePanel();layersPanel();QApplication::processEvents();
        if(!layerWindow||!layerWindow->isVisible()||dock->isVisible()||layerWindow->parentWidget()!=canvas)return false;
        document.add();layersPanel(true);QApplication::processEvents();if(document.layers.size()!=2)return false;
        layersPanel();if(layerWindow->isVisible())return false;layersPanel();if(!layerWindow->isVisible())return false;
        QPointF outside(100,25);QMouseEvent press(QEvent::MouseButtonPress,outside,canvas->mapToGlobal(outside.toPoint()),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&press);if(layerWindow->isVisible())return false;
        closePanel();openGallery();QApplication::processEvents();return pages->currentWidget()==galleryPage;
    }
};

int main(int argc,char** argv){
    QApplication app(argc,argv);app.setStyle("Fusion");
    // Offscreen Windows runners do not always register system font families.
    QString fontFamily="Segoe UI";
#ifdef Q_OS_WIN
    const QDir fontDir(qEnvironmentVariable("WINDIR","C:/Windows")+"/Fonts");
    for(const QString& filename:QStringList{"segoeui.ttf","arial.ttf"}){
        const int id=QFontDatabase::addApplicationFont(fontDir.filePath(filename));
        const auto families=QFontDatabase::applicationFontFamilies(id);
        if(!families.isEmpty()){fontFamily=families.front();break;}
    }
    QFontDatabase::addApplicationFont(fontDir.filePath("segoeuib.ttf"));
#endif
    app.setFont(QFont(fontFamily,10));
    app.setStyleSheet(R"QSS(
      QWidget { background:#1b283a; color:#e9eff8; }
      QMainWindow, QStackedWidget { background:#172336; }
      #home { background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #314764,stop:1 #131c2d); }
      #brand { font-size:54px; font-weight:700; background:transparent; }
      #homeSubtitle { color:#b2c0d3; font-size:15px; background:transparent; }
      #chrome { background:#172335; }
      #quickTools { background:rgba(16,24,39,209); border:0; border-radius:8px; }
      #quickTools QToolButton { background:transparent; border:0; }
      #quickTools QToolButton:hover { background:rgba(255,255,255,26); border-radius:6px; }
      #rail { background:rgba(16,24,39,209); border:0; border-radius:8px; }
      #rail QToolButton { background:transparent; border:0; padding:0; }
      #editor { background:#dce2ea; }
      #sizeControls { background:transparent; border:0; }
      #bottomDock { background:rgba(16,24,39,209); }
      #dockCell, #bottomDock QToolButton, #sizeControls QToolButton { background:transparent; border:0; }
      #bottomDock QToolButton:hover { background:rgba(255,255,255,26); border-radius:6px; }
      #bottomDock QToolButton:pressed { background:rgba(255,255,255,44); border-radius:6px; }
      #sizeControls QToolButton:hover { background:rgba(36,50,69,20); border-radius:4px; }
      #sizeControls #compactValue, #sizeControls #compactValue QLineEdit { color:#243245; background:transparent; border:0; padding:0; font-size:14px; }
      #sizeControls #compactValue:focus, #sizeControls #compactValue QLineEdit:focus { background:transparent; border:0; }
      #sizeControls QSlider { background:transparent; }
      #sizeControls QSlider::groove:horizontal { height:6px; border-radius:3px; background:#8995a4; }
      #sizeControls QSlider::sub-page:horizontal { border-radius:2px; background:#344154; }
      #sizeControls QSlider::handle:horizontal { width:13px; margin:-4px 0; border:1px solid #f5f7fa; border-radius:6px; background:#344154; }
      #heading { font-size:17px; font-weight:600; background:transparent; }
      #section { font-weight:600; color:#ffb3a3; background:transparent; }
      #muted { color:#a9b8cb; background:transparent; }
      #gallery, #emptyPage, #artworks { background:#f3f5f8; color:#172336; }
      #gallerySub { background:#e6ebf2; }
      #lightMuted { color:#485b72; background:transparent; }
      #emptyTitle { color:#172336; font-size:23px; font-weight:600; background:transparent; }
      #artworks { border:0; padding:16px; }
      #artworks::item { background:white; color:#172336; border:1px solid #d1d9e4; border-radius:8px; padding:8px; }
      #artworks::item:hover { border-color:#ff806c; }
      #artworks::item:selected { background:#ffe3dc; color:#172336; border:2px solid #e57261; }
      QPushButton,QToolButton { background:#283950; color:#e9eff8; border:1px solid #42536b; border-radius:6px; padding:6px 10px; }
      QToolButton { border:1px solid transparent; padding:3px; background:transparent; }
      QPushButton:hover,QToolButton:hover { background:#3a4e68; border-color:#61758e; }
      QPushButton:pressed,QToolButton:pressed { background:#405974; }
      QPushButton[primary="true"],QToolButton:checked { background:#ff806c; color:#172336; border:1px solid #ffa797; font-weight:600; }
      QPushButton[primary="true"]:hover { background:#ffa08e; }
      QPushButton:disabled,QToolButton:disabled { color:#75859a; background:#202d40; border-color:#344359; }
      QLineEdit,QSpinBox,QDoubleSpinBox,QComboBox { background:#101b2b; color:#edf1f8; border:1px solid #465970; border-radius:5px; padding:5px; selection-background-color:#ff806c; selection-color:#172336; }
      QLineEdit:focus,QSpinBox:focus,QDoubleSpinBox:focus,QComboBox:focus { border-color:#ff806c; }
      QComboBox QAbstractItemView,QMenu { background:#24354a; color:#edf1f8; border:1px solid #485d77; selection-background-color:#bf594c; }
      QMenu::item { padding:8px 20px; }
      QListWidget { background:#111d2e; border:1px solid #43536a; border-radius:5px; padding:3px; outline:none; }
      QListWidget::item { padding:7px; border-radius:4px; }
      QListWidget::item:selected { background:#45536c; border:1px solid #ff806c; color:#ffffff; }
      #brushLibrary,#brushList { background:#f2f5f8; color:#172336; border-radius:7px; }
      #brushList::item:selected { background:#ffd9cf; color:#172336; }
      #layerCell { background:transparent; }
      #layerWindow, #optionWindow { background:rgba(16,24,39,209); border-radius:10px; border:1px solid rgba(255,255,255,30); }
      #optionScroll { background:transparent; border:0; }
      #optionWindow #panel, #optionWindow QLabel { background:transparent; }
      #layerHeader, #layerClear, #layerRow, #layerWindow QLabel { background:transparent; }
      #layerTitle { font-size:14px; font-weight:600; }
      #layerHandle { background:#8794a5; border-radius:1px; }
      #layerSection, #layerPreview { background:#192230; border-radius:5px; }
      #layerWindow #divider { color:rgba(255,255,255,30); background:rgba(255,255,255,30); max-height:1px; }
      #layerList { background:transparent; border:0; padding:0; }
      #layerList::item { background:rgba(255,255,255,14); border:0; padding:0; border-radius:4px; }
      #layerList::item:selected { background:#506780; border:0; }
      #layerList::item:hover:!selected { background:rgba(255,255,255,25); }
      #layerRowName { font-size:12px; color:#ffffff; }
      #layerRowBlend, #layerRowOpacity { font-size:11px; color:#c2ccda; }
      #layerWindow QToolButton { border:0; padding:0; background:transparent; }
      #layerWindow QToolButton:hover { background:rgba(255,255,255,23); border-radius:4px; }
      #layerWindow QToolButton:checked { background:#506780; border-radius:4px; }
      #layerWindow QToolButton:disabled { background:transparent; }
      #layerWindow #selectionLayer { background:#243447; border:0; padding:4px 8px; text-align:left; }
      #layerWindow #selectionLayer:hover { background:#506780; }
      #layerWindow #layerBackground:checked { border:2px solid #8eb6dd; border-radius:3px; }
      #layerWindow #layerBlend { background:#192230; border:0; border-radius:4px; padding:7px; color:#edf2f7; }
      #layerWindow #layerOpacity { background:transparent; border:0; padding:0; color:#ffffff; }
      #layerWindow #layerSlider { background:transparent; }
      #layerWindow #layerSlider::groove:horizontal { height:6px; border-radius:3px; background:#111925; }
      #layerWindow #layerSlider::sub-page:horizontal { background:#9baec4; border-radius:3px; }
      #layerWindow #layerSlider::handle:horizontal { width:14px; margin:-4px 0; border:0; border-radius:7px; background:white; }
      QDockWidget { color:#eaf0f8; font-weight:600; }
      QDockWidget::title { background:#30435b; padding:8px; text-align:left; }
      QSlider::groove:horizontal { height:5px; background:#42536b; border-radius:2px; }
      QSlider::sub-page:horizontal { background:#ff806c; border-radius:2px; }
      QSlider::handle:horizontal { width:13px; margin:-4px 0; border-radius:6px; background:#f5f7fa; border:1px solid #b3c0d0; }
      QCheckBox { spacing:7px; padding:4px; }
      QScrollBar:vertical { background:#1b283a; width:10px; }
      QScrollBar::handle:vertical { background:#718198; border-radius:4px; min-height:24px; }
      QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0px; }
      QStatusBar { background:#172335; color:#b4c2d5; border-top:1px solid #344359; }
    )QSS");
    MainWindow window;window.show();
    if(app.arguments().contains("--smoke")){QApplication::processEvents();return window.smoke()?0:1;}
    const auto args=app.arguments();int captureIndex=args.indexOf("--capture");
    if(captureIndex>=0&&captureIndex+1<args.size()){QApplication::processEvents();return window.capture(args[captureIndex+1])?0:1;}
    return app.exec();
}





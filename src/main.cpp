#include "model.hpp"
#include "raster_region.hpp"
#include "raster_stroke.hpp"
#include "layer_blend_qt.hpp"
#include "animation_export.hpp"
#include "video_audio.hpp"
#include "video_strip.hpp"
#include "numeric_entry.hpp"
#include <QProcess>
#include <QTemporaryDir>
#include <QProgressDialog>
#include <QtWidgets>
#include <QSvgRenderer>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>
#include <functional>
#include <memory>
#include <tuple>
#include <QPainterPath>
#include <QShortcut>
#include <QElapsedTimer>
#include <QResizeEvent>
#include <QFontDatabase>
#include <QImageReader>
#include <QImageWriter>
#include <QDataStream>
#include <QStandardItemModel>
#include <QPointer>
#include <QTextBoundaryFinder>
#include <QDropEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QClipboard>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QtMath>

namespace {
const QColor ink("#172336"), accent("#ff806c"), paper("#f7f8fa");
int thicknessPosition(double pixels){return qRound(10000*std::cbrt(std::clamp((pixels-.1)/999.9,0.0,1.0)));}
double thicknessAt(int position){const double t=std::clamp(position/10000.0,0.0,1.0);return qRound((.1+999.9*t*t*t)*10)/10.0;}
// Render both logical and high-DPI variants with the same optical inset.
QIcon svgIcon(const QByteArray& svg) {
    QSvgRenderer renderer(svg);if(!renderer.isValid())return {};
    QIcon result;
    for(int scale:{1,2}){
        QPixmap pix(64*scale,64*scale);pix.setDevicePixelRatio(scale);pix.fill(Qt::transparent);
        QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);
        renderer.render(&p,QRectF(5,5,54,54));p.end();result.addPixmap(pix);
    }
    return result;
}
QIcon icon(const QString& name, QColor color=QColor("#e6edf7")) {
    QFile f(":/assets/icons/svg/"+name+".svg");
    if(!f.open(QIODevice::ReadOnly)) return {};
    QByteArray svg=f.readAll(); svg.replace("#ffffff",color.name().toUtf8());
    return svgIcon(svg);
}
QLabel* label(QString s, QString role={}) {
    auto* l=new QLabel(s); if(!role.isEmpty()) l->setObjectName(role); return l;
}
QPushButton* button(QString title,QString glyph={},bool primary=false) {
    auto* b=new QPushButton(title); b->setCursor(Qt::PointingHandCursor);
    if(!glyph.isEmpty()){b->setIcon(icon(glyph,primary?ink:QColor("#e6edf7")));b->setIconSize({18,18});}
    if(primary) b->setProperty("primary",true);
    return b;
}
QToolButton* tool(QString name,QString glyph) {
    auto* b=new QToolButton; b->setIcon(icon(glyph)); b->setIconSize(QSize(23,23));
    b->setToolTip(name); b->setAccessibleName(name); b->setCursor(Qt::PointingHandCursor);
    b->setMinimumSize(36,32);
    if((glyph=="plus"||glyph=="minus")&&(name.startsWith("Aumentar")||name.startsWith("Diminuir")||name.startsWith("Reduzir"))){
        b->setAutoRepeat(true);b->setAutoRepeatDelay(350);b->setAutoRepeatInterval(65);
    }
    return b;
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
const QStringList blendModes={"Normal","Multiplicar","Tela","Sobrepor","Escurecer","Clarear","Adicionar","Diferença","Superexposição de cor","Superexposição linear","Cor mais escura","Subexposição de cor","Subexposição linear","Cor mais clara","Luz suave","Luz intensa","Luz vívida","Luz linear","Luz pontual","Mistura sólida","Inverter","Exclusão","Subtrair","Dividir","Matiz","Saturação","Cor","Luminosidade"};
struct ToolDef {const char* name;const char* glyph;};
const ToolDef tools[]={
 {"Transformar","move"},{"Varinha mágica","wand-sparkles"},{"Laço","lasso"},{"Filtro","sliders-horizontal"},
 {"Pincel","paintbrush"},{"Borracha","eraser"},{"Borrar","hand"},{"Desfoque","droplets"},
 {"Caneta especial","pen-tool"},{"Lata de tinta","paint-bucket"},{"Vetor","spline"},{"Texto","type"},
 {"Divisor de quadros","panels-top-left"},{"Conta-gotas","pipette"},{"Tela","image"}};
const char* railLabels[]={"Mover","Varinha","Laço","Filtro","Pincel","Borracha","Borrar",
    "Desfoque","Caneta especial","Balde","Vetor","Texto","Quadros","Conta-gotas","Tela"};
static_assert(sizeof(railLabels)/sizeof(railLabels[0])==sizeof(tools)/sizeof(tools[0]),"Tool labels must match the rail");

// Custom color controls share the editor's own palette and floating panel style.
QPixmap colorTile(QColor color,QSize size){
    QPixmap pm(size);pm.fill(Qt::transparent);QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
    QRectF bounds=QRectF(pm.rect()).adjusted(1,1,-1,-1);QPainterPath clip;clip.addRoundedRect(bounds,4,4);p.save();p.setClipPath(clip);
    if(color.isValid()){
        for(int y=0;y<size.height();y+=6)for(int x=0;x<size.width();x+=6)p.fillRect(x,y,6,6,(x/6+y/6)%2?QColor("#aeb9c6"):QColor("#f5f7fa"));
        p.fillRect(bounds,color);
    }else{p.fillRect(bounds,QColor("#223146"));p.setPen(QPen(QColor("#8597ab"),1.3));p.drawLine(bounds.center()-QPointF(4,0),bounds.center()+QPointF(4,0));p.drawLine(bounds.center()-QPointF(0,4),bounds.center()+QPointF(0,4));}
    p.restore();p.setPen(QPen(QColor("#96a7bb"),1));p.setBrush(Qt::NoBrush);p.drawRoundedRect(bounds,4,4);return pm;
}
class ColorChip final:public QToolButton {
    QPoint pressPosition;bool dragging=false;
public:
    QColor color;std::function<void()> dragStarted;std::function<void(QColor)> dropped;
    ColorChip(){setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);setAcceptDrops(true);}
    void setColor(QColor c){color=c;setIcon(QIcon(colorTile(c,iconSize())));setToolTip(c.isValid()?c.name(QColor::HexArgb).toUpper():"Salvar cor atual");}
protected:
    void mousePressEvent(QMouseEvent* e) override{dragging=false;pressPosition=e->position().toPoint();QToolButton::mousePressEvent(e);}
    void mouseMoveEvent(QMouseEvent* e) override{
        if(!dragging&&color.isValid()&&(e->buttons()&Qt::LeftButton)&&(e->position().toPoint()-pressPosition).manhattanLength()>=QApplication::startDragDistance()){
            dragging=true;setDown(false);auto* drag=new QDrag(this);auto* mime=new QMimeData;mime->setColorData(color);drag->setMimeData(mime);drag->setPixmap(colorTile(color,{34,34}));if(dragStarted)dragStarted();drag->exec(Qt::CopyAction);drag->deleteLater();return;
        }QToolButton::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override{if(dragging){dragging=false;setDown(false);e->accept();return;}QToolButton::mouseReleaseEvent(e);}
    void dragEnterEvent(QDragEnterEvent* e) override{if(dropped&&e->mimeData()->hasColor())e->acceptProposedAction();}
    void dropEvent(QDropEvent* e) override{if(dropped&&e->mimeData()->hasColor()){const QColor c=e->mimeData()->colorData().value<QColor>();if(c.isValid()){dropped(c);e->acceptProposedAction();}}}
};
class ColorSurface final:public QWidget {
    int hue=0,saturation=0,brightness=0,region=0;
    QRectF square() const {const qreal d=std::max(1.0,std::min(height()-30.0,width()*.48-15));return QRectF(width()-d-8,(height()-d)/2,d,d);}
    QRectF circle() const {const qreal d=std::max(1.0,std::min(height()-14.0,width()*.49-10));return QRectF(7,(height()-d)/2,d,d);}
    void movePicker(QPointF point){
        if(region==1){auto delta=point-circle().center();hue=(qRound(qRadiansToDegrees(std::atan2(-delta.y(),delta.x())))+360)%360;}
        else if(region==2){const auto r=square();saturation=qRound(100*std::clamp((point.x()-r.left())/r.width(),0.0,1.0));brightness=qRound(100*(1-std::clamp((point.y()-r.top())/r.height(),0.0,1.0)));}
        else return;
        update();if(changed)changed(hue,saturation,brightness);
    }
public:
    std::function<void(int,int,int)> changed;std::function<void()> finished;
    ColorSurface(){setMinimumSize(290,155);setFixedHeight(183);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);setCursor(Qt::CrossCursor);setAccessibleName("Roda de matiz e campo de saturação e brilho");}
    void setHsb(int h,int s,int b){hue=std::clamp(h,0,359);saturation=std::clamp(s,0,100);brightness=std::clamp(b,0,100);update();}
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);auto c=circle();auto r=square();
        QConicalGradient ring(c.center(),0);for(int i=0;i<=6;++i)ring.setColorAt(i/6.0,QColor::fromHsv((i*60)%360,255,255));
        QPainterPath path;path.setFillRule(Qt::OddEvenFill);path.addEllipse(c);const qreal thickness=c.width()*.18;path.addEllipse(c.adjusted(thickness,thickness,-thickness,-thickness));p.fillPath(path,ring);
        p.setPen(Qt::NoPen);p.setBrush(QColor::fromHsv(hue,255,255));p.drawEllipse(c.adjusted(thickness+6,thickness+6,-thickness-6,-thickness-6));
        QLinearGradient sat(r.topLeft(),r.topRight());sat.setColorAt(0,Qt::white);sat.setColorAt(1,QColor::fromHsv(hue,255,255));p.fillRect(r,sat);QLinearGradient val(r.topLeft(),r.bottomLeft());val.setColorAt(0,QColor(0,0,0,0));val.setColorAt(1,Qt::black);p.fillRect(r,val);
        p.setPen(QPen(QColor("#9fb0c5"),1));p.setBrush(Qt::NoBrush);p.drawRect(r);
        auto marker=[&](QPointF point){p.setBrush(Qt::NoBrush);p.setPen(QPen(Qt::black,3.5));p.drawEllipse(point,5,5);p.setPen(QPen(Qt::white,1.8));p.drawEllipse(point,5,5);};
        const qreal a=qDegreesToRadians(qreal(hue)),radius=(c.width()-thickness)/2;marker(c.center()+QPointF(std::cos(a)*radius,-std::sin(a)*radius));
        marker(QPointF(r.left()+r.width()*saturation/100.0,r.top()+r.height()*(1-brightness/100.0)));
    }
    void mousePressEvent(QMouseEvent* e) override{
        if(e->button()!=Qt::LeftButton)return;
        if(circle().contains(e->position()))region=1;else if(square().adjusted(-5,-5,5,5).contains(e->position()))region=2;
        if(region){movePicker(e->position());e->accept();}
    }
    void mouseMoveEvent(QMouseEvent* e) override{if(region&&(e->buttons()&Qt::LeftButton)){movePicker(e->position());e->accept();}}
    void mouseReleaseEvent(QMouseEvent* e) override{if(region&&e->button()==Qt::LeftButton){movePicker(e->position());region=0;if(finished)finished();e->accept();}}
};

class RailButton final : public QToolButton {
    QString caption;
public:
    bool showCaption=true;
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
        const auto glyph=icon().pixmap(QSize(glyphSize,glyphSize),devicePixelRatioF(),isEnabled()?QIcon::Normal:QIcon::Disabled);
        p.drawPixmap(QRect((width()-glyphSize)/2,showCaption?1:(height()-glyphSize)/2,glyphSize,glyphSize),glyph);
        if(showCaption){
        QFont f=font();f.setPixelSize(height()>=35?9:8);p.setFont(f);p.setPen(Qt::white);
        // Fit long captions without wrapping.
        const QFontMetricsF fm(f);
        const qreal advance=fm.horizontalAdvance(caption);
        const qreal factor=std::min<qreal>(1.0,(width()-3.0)/std::max<qreal>(1.0,advance));
        p.save();p.translate(width()/2.0,height()-3.0);p.scale(factor,1.0);
        p.drawText(QPointF(-advance/2.0,0),caption);p.restore();}
        if(hasFocus()){QPen outline(QColor("#a8c1dc"),1,Qt::DotLine);p.setPen(outline);p.setBrush(Qt::NoBrush);p.drawRoundedRect(rect().adjusted(1,1,-2,-2),4,4);}
    }
};
}

QIcon panelIcon(const QString& name){
    static const QMap<QString,QString> shapes={
       {"folder","<path d='M3 6h6l2 2h10v12H3z'/>"},
       {"special-layer","<rect x='7' y='7' width='14' height='14' rx='2'/><path d='M17 7V5a2 2 0 0 0-2-2H5a2 2 0 0 0-2 2v10a2 2 0 0 0 2 2h2M14 10v8m-4-4h8'/>"},
       {"selection-remove","<rect x='3' y='3' width='18' height='18' rx='1' stroke-dasharray='2 2'/><path d='M5 19 19 5'/>"},
       {"selection-invert","<rect x='3' y='3' width='18' height='18' rx='1' stroke-dasharray='2 2'/><rect x='8' y='8' width='8' height='8' rx='1'/>"},
       {"selection-alpha","<rect x='3' y='3' width='18' height='18' rx='1' stroke-dasharray='2 2'/><path d='M15 16V9m0 4a4 4 0 1 0-8 0 4 4 0 1 0 8 0'/>"},
       {"selection-expand","<rect x='8' y='8' width='8' height='8' rx='1'/><path d='M8 3H3v5m13-5h5v5M3 16v5h5m13-5v5h-5'/>"},
       {"scissors","<circle cx='6' cy='6' r='3'/><circle cx='6' cy='18' r='3'/><path d='m8 8 12 12M8 16 20 4'/>"},
       {"clipboard","<rect x='5' y='5' width='14' height='16' rx='2'/><path d='M9 5V3h6v2M9 5h6M8 13h8M8 17h5'/>"},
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
    return svgIcon(svg);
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
    std::function<QImage()> imageProvider;
    explicit LayerPreview(const paint::Document* d):doc(d){setObjectName("layerPreview");setMinimumSize(132,150);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
protected:
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),QColor("#192230"));
        if(!doc||doc->width<1||doc->height<1)return;
        double scale=std::min((width()-20.0)/doc->width,(height()-24.0)/doc->height);
        QRectF r((width()-doc->width*scale)/2,(height()-doc->height*scale)/2,doc->width*scale,doc->height*scale);
        p.fillRect(r.translated(2,3),QColor(0,0,0,75));p.fillRect(r,Qt::white);
        if(doc->background){QBrush b(checkerThumbnail(32,doc->background));p.fillRect(r,b);}
        if(imageProvider){auto image=imageProvider();if(!image.isNull())p.drawImage(r,image);}p.setPen(QColor("#a7b0be"));p.setBrush(Qt::NoBrush);p.drawRect(r);
    }
};

// Editable, session-only UI text objects. The eventual document engine owns
// real text layers, undo history, serialization and export.
struct TextDraft {
    int id=0;QString content,family="Segoe UI",fontStyle="Regular";
    int size=24,alignment=0,letterSpacing=0,rowSpacing=0,outlineWidth=0,marginX=0,marginY=0,backgroundOpacity=0;
    bool vertical=false;QColor color=Qt::black,outline=Qt::white,background=Qt::white;
    QPointF center;double scale=1,rotation=0;QTransform canvasAffine;
};
struct TextDraftGeometry {QPainterPath path;QRectF bounds;};
TextDraftGeometry textDraftGeometry(const TextDraft& t){
    QFont font=QFontDatabase::font(t.family,t.fontStyle,t.size);
    font.setPixelSize(std::clamp(t.size,1,1000));font.setLetterSpacing(QFont::PercentageSpacing,100+t.letterSpacing);
    QFontMetricsF fm(font);const QStringList lines=t.content.split(QChar('\n'),Qt::KeepEmptyParts);
    QPainterPath path;const qreal lineHeight=std::max(1.0,fm.lineSpacing()*(1+t.rowSpacing/100.0));
    qreal width=std::max(12.0,fm.horizontalAdvance(" ")),height=std::max(12.0,fm.height());
    if(!t.vertical){
        for(const auto& line:lines)width=std::max(width,fm.horizontalAdvance(line));
        for(int i=0;i<lines.size();++i){
            const qreal advance=fm.horizontalAdvance(lines[i]);const qreal x=t.alignment==1?(width-advance)/2:t.alignment==2?width-advance:0;
            path.addText(QPointF(x,fm.ascent()+i*lineHeight),font,lines[i]);
        }
        height=std::max(height,(lines.size()-1)*lineHeight+fm.height());
    }else{
        // Upright grapheme preview, with right-to-left columns. Full vertical
        // typography (including script-specific punctuation) belongs to the engine.
        const qreal step=std::max(1.0,fm.height()*(1+t.letterSpacing/100.0));const qreal column=std::max(1.0,fm.height()*(1+t.rowSpacing/100.0));
        width=std::max(width,(lines.size()-1)*column+fm.height());
        QVector<QVector<QString>> columns;
        for(const auto& line:lines){
            QVector<QString> chars;QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme,line);int begin=0;
            for(int end=finder.toNextBoundary();end>=0;end=finder.toNextBoundary()){if(end>begin)chars.append(line.mid(begin,end-begin));begin=end;}
            height=std::max(height,std::max(0,int(chars.size())-1)*step+fm.height());columns.append(chars);
        }
        for(int i=0;i<columns.size();++i){
            const auto& chars=columns[i];const qreal h=std::max(0,int(chars.size())-1)*step+fm.height();
            const qreal y=t.alignment==1?(height-h)/2:t.alignment==2?height-h:0;
            for(int j=0;j<chars.size();++j){const qreal x=(columns.size()-1-i)*column+(fm.height()-fm.horizontalAdvance(chars[j]))/2;path.addText(QPointF(x,y+fm.ascent()+j*step),font,chars[j]);}
        }
    }
    QRectF bounds(0,0,width,height);if(!path.isEmpty())bounds=bounds.united(path.boundingRect());
    const qreal horizontal=t.marginX*t.size/100.0+t.outlineWidth/2.0,vertical=t.marginY*t.size/100.0+t.outlineWidth/2.0;
    bounds.adjust(-horizontal,-vertical,horizontal,vertical);
    const QPointF center=bounds.center();QTransform shift;shift.translate(-center.x(),-center.y());
    return {shift.map(path),bounds.translated(-center)};
}
class TextOrderList final:public QListWidget {
public:
    std::function<void()> reordered;
protected:
    void dropEvent(QDropEvent* e) override{
        QListWidget::dropEvent(e);if(e->isAccepted()&&reordered)reordered();
    }
};
// Quadros editáveis de demonstração, independentes do motor de desenho.
struct FrameDraft {
    QPolygonF vertices;
    QColor border=Qt::black,fill=Qt::white;
    int thickness=4,fillOpacity=0;
};
QPolygonF clipFrame(const QPolygonF& polygon,QPointF origin,QPointF normal,qreal gap){
    QPolygonF result;
    for(int i=0;i<polygon.size();++i){
        const QPointF a=polygon[i],b=polygon[(i+1)%polygon.size()];
        const qreal da=QPointF::dotProduct(a-origin,normal)-gap,db=QPointF::dotProduct(b-origin,normal)-gap;
        if(da>=0)result.append(a);
        if((da>=0)!=(db>=0))result.append(a+(b-a)*(da/(da-db)));
    }
    return result;
}
qreal frameArea(const QPolygonF& polygon){
    qreal sum=0;for(int i=0;i<polygon.size();++i){const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];sum+=a.x()*b.y()-a.y()*b.x();}return std::abs(sum)/2;
}
struct MangaViewSettings {
    double paperW=0,paperH=0,finalW=0,finalH=0,bleed=0,innerW=0,innerH=0,innerX=0,innerY=0;
    QColor innerColor="#7594c2",finalColor="#79aa8d",bleedColor="#d89085";
};
struct ViewDraft {
    bool grid=false,manga=false,smooth=true;
    int interval=64,major=256,offsetX=0,offsetY=0;
    QColor gridColor="#8095ab",majorColor="#b8c7d6";
    MangaViewSettings mangaSettings;
};
// Bounded mask for the session preview. Full-resolution layer masks belong to the drawing engine.
QImage emptySelectionMask(QSize size,int alpha=0){
    QImage img(size,QImage::Format_ARGB32_Premultiplied);img.fill(qRgba(alpha,alpha,alpha,alpha));return img;
}
QImage composeSelection(const QImage& base,const QImage& next,int mode){
    if(next.isNull())return base;if(mode==0||base.isNull())return mode==2&&base.isNull()?emptySelectionMask(next.size()):next;
    const QImage old=base.size()==next.size()?base:base.scaled(next.size());QImage result=emptySelectionMask(next.size());
    for(int y=0;y<next.height();++y){const auto* a=reinterpret_cast<const QRgb*>(old.constScanLine(y));const auto* b=reinterpret_cast<const QRgb*>(next.constScanLine(y));auto* out=reinterpret_cast<QRgb*>(result.scanLine(y));
        for(int x=0;x<next.width();++x){const int av=qAlpha(a[x]),bv=qAlpha(b[x]);const int value=mode==1?std::max(av,bv):av*(255-bv)/255;out[x]=qRgba(value,value,value,value);}}
    return result;
}
QImage selectionDistance(const QImage& input,double radius,double soften){
    if(input.isNull()||(radius==0&&soften==0))return input;
    const int w=input.width(),h=input.height(),n=w*h;const float far=1e8f;
    auto distances=[&](bool inside){
        QVector<float> d(n,far);
        for(int y=0;y<h;++y){const auto* line=reinterpret_cast<const QRgb*>(input.constScanLine(y));for(int x=0;x<w;++x){
            const bool selected=qAlpha(line[x])>=128;if(selected==inside)d[y*w+x]=0;
            else if(!inside&&(x==0||y==0||x==w-1||y==h-1))d[y*w+x]=1;
        }}
        auto visit=[&](int x,int y,int dx,int dy,float cost){const int xx=x+dx,yy=y+dy;if(xx>=0&&xx<w&&yy>=0&&yy<h)d[y*w+x]=std::min(d[y*w+x],d[yy*w+xx]+cost);};
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){visit(x,y,-1,0,1);visit(x,y,0,-1,1);visit(x,y,-1,-1,1.4142f);visit(x,y,1,-1,1.4142f);}
        for(int y=h-1;y>=0;--y)for(int x=w-1;x>=0;--x){visit(x,y,1,0,1);visit(x,y,0,1,1);visit(x,y,1,1,1.4142f);visit(x,y,-1,1,1.4142f);}
        return d;
    };
    const auto a=distances(true),b=distances(false);QImage result=emptySelectionMask(input.size());
    for(int y=0;y<h;++y){auto* out=reinterpret_cast<QRgb*>(result.scanLine(y));for(int x=0;x<w;++x){
        const int i=y*w+x;const double signedDistance=a[i]==0?b[i]-.5:.5-a[i];const double edge=signedDistance+radius;
        const int value=soften>0?qRound(255*std::clamp(.5+edge/soften,0.0,1.0)):(edge>=0?255:0);out[x]=qRgba(value,value,value,value);
    }}
    return result;
}
enum NormalRuler {RulerOff,RulerStraight,RulerCircle,RulerEllipse,RulerRadial};
enum SymmetryRuler {SymmetryOff,SymmetryMirror,SymmetryKaleidoscope,SymmetryRotation,SymmetryArray,SymmetryPerspective};
struct RulerGuide {
    QPointF center{0,0};
    double angle=0,rx=120,ry=80;
    QVector<QPointF> warp={QPointF(),QPointF(),QPointF(),QPointF()};
};
struct RulerState {
    int normal=RulerOff,symmetry=SymmetryOff;
    QMap<int,QVector<RulerGuide>> guides;
    QMap<int,int> selected;
    QMap<int,RulerGuide> symmetryGuides;
    QMap<int,int> divisions;
    QMap<int,double> phases;
    int arrayX=3,arrayY=3,perspectiveX=3,perspectiveY=3,perspectiveZ=3,perspectivePoints=2,perspectiveFace=0;
    bool arrayLocked=false,perspectiveLocked=false;
    QColor normalColor=QColor("#d94747"),symmetryColor=QColor("#368ecb");
    RulerGuide* activeNormal(){
        auto it=guides.find(normal);if(normal==RulerOff||it==guides.end()||it->isEmpty())return nullptr;
        return &(*it)[std::clamp(selected.value(normal,0),0,int(it->size())-1)];
    }
    void selectNormal(int type){
        normal=type;if(type!=RulerOff&&guides.value(type).isEmpty())addNormal(type);
    }
    void addNormal(int type){
        if(type==RulerOff)return;auto& list=guides[type];if(list.size()>=32)return;
        RulerGuide g;if(!list.isEmpty())g.center=list.last().center+QPointF(40,40);
        list.append(g);selected[type]=int(list.size())-1;normal=type;
    }
    void deleteNormal(){
        if(!activeNormal())return;auto& list=guides[normal];const int index=std::clamp(selected.value(normal,0),0,int(list.size())-1);
        list.removeAt(index);if(list.isEmpty()){selected.remove(normal);normal=RulerOff;}else selected[normal]=std::min(index,int(list.size())-1);
    }
    RulerGuide& symGuide(){return symmetryGuides[symmetry];}
    bool symLocked()const{return symmetry==SymmetryArray?arrayLocked:symmetry==SymmetryPerspective?perspectiveLocked:false;}
};
struct MaterialCategory {QString id,name;bool repeat=false;};
struct MaterialItem {QString id,name,category,tags;QImage image;bool repeat=false,local=false;};
struct MaterialPlacement {
    QString itemId,name;QImage image;QPointF center;
    double scale=1,angle=0;int mode=0,meshX=4,meshY=4,layerId=0,opacity=100;
    bool repeat=false,smooth=true,allowScale=true,allowRotate=true,visible=true;
    QVector<QPointF> points;
    QSizeF physicalSize; // optional preview-only extent in document coordinates
    QTransform affine()const{QTransform t;t.translate(center.x(),center.y());t.rotate(angle);t.scale(scale,scale);return t;}
    QRectF sourceRect()const{const QSizeF size=physicalSize.isValid()&&!physicalSize.isEmpty()?physicalSize:QSizeF(image.size());return QRectF(-size.width()/2,-size.height()/2,size.width(),size.height());}
    void resetPoints(){
        points.clear();const int nx=mode==1?1:meshX,ny=mode==1?1:meshY;const auto r=sourceRect();const auto t=affine();
        for(int y=0;y<=ny;++y)for(int x=0;x<=nx;++x)points.append(t.map(QPointF(r.left()+r.width()*x/nx,r.top()+r.height()*y/ny)));
    }
    QVector<QPointF> handles()const{
        if(mode!=0)return points;const auto r=sourceRect();const auto t=affine();
        return {t.map(r.center()),t.map(r.bottomRight()),t.map(QPointF(r.center().x(),r.top()-24/std::max(.01,scale)))};
    }
};
void renderMaterialPlacement(QPainter& p,const MaterialPlacement& item,const QRectF& artwork){
    if(item.image.isNull())return;p.save();p.setClipRect(artwork,Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform,item.smooth);p.setOpacity(p.opacity()*std::clamp(item.opacity,0,100)/100.0);
    const auto r=item.sourceRect();
    if(item.mode==0){
        p.setWorldTransform(item.affine(),true);
        if(item.repeat){
            const auto extent=item.affine().inverted().mapRect(artwork);
            QBrush texture(item.image);QTransform origin;origin.translate(r.left(),r.top());texture.setTransform(origin);p.fillRect(extent,texture);
        }else p.drawImage(r,item.image);
    }else{
        const int nx=item.mode==1?1:item.meshX,ny=item.mode==1?1:item.meshY;
        if(item.points.size()==(nx+1)*(ny+1))for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){
            const QRectF src(r.left()+r.width()*x/nx,r.top()+r.height()*y/ny,r.width()/nx,r.height()/ny);
            QPolygonF from,to;from<<src.topLeft()<<src.topRight()<<src.bottomRight()<<src.bottomLeft();
            const int i=y*(nx+1)+x;to<<item.points[i]<<item.points[i+1]<<item.points[i+nx+2]<<item.points[i+nx+1];
            QTransform warp;if(!QTransform::quadToQuad(from,to,warp))continue;
            p.save();p.setWorldTransform(warp,true);const QRectF relative=src.translated(-r.topLeft());const QRectF imageSource(relative.x()*item.image.width()/r.width(),relative.y()*item.image.height()/r.height(),relative.width()*item.image.width()/r.width(),relative.height()*item.image.height()/r.height());p.drawImage(src,item.image,imageSource);p.restore();
        }
    }p.restore();
}
class Canvas : public QWidget {
public:
    paint::Document* doc=nullptr;
    QVector<QPair<QImage,qreal>> animationGhosts;QVector<QImage> animationUnderlays,animationOverlays;QImage animationPlaybackImage;
    QVector<MaterialPlacement> materialLayers;
    MaterialPlacement materialDraft;bool materialPlacementActive=false,rasterTransformActive=false;int materialTransformIndex=-1,transformRasterLayer=0;QImage transformRemainder;
    int materialDrag=-1;QPointF materialDragStart;MaterialPlacement materialInitial;
    std::function<void()> materialChanged,materialDragFinished;
    void clearMaterialPlacement(){materialPlacementActive=false;rasterTransformActive=false;materialTransformIndex=-1;transformRasterLayer=0;transformRemainder=QImage();materialDrag=-1;materialDraft=MaterialPlacement{};materialInitial=MaterialPlacement{};materialChanged={};materialDragFinished={};update();}
    void beginMaterialDrag(QPointF point){
        if(!materialPlacementActive)return;materialInitial=materialDraft;materialDragStart=point;materialDrag=-1;
        const auto handles=materialDraft.handles();for(int i=0;i<handles.size();++i)if(QLineF(point,handles[i]).length()<12/viewScale()){materialDrag=i;break;}
        if(materialDrag<0)materialDrag=10000;setCursor(Qt::ClosedHandCursor);
    }
    void moveMaterialDrag(QPointF point){
        if(!materialPlacementActive||materialDrag<0)return;auto& d=materialDraft;
        const QPointF delta=point-materialDragStart;
        if(d.mode==0){
            if(materialDrag==0||materialDrag==10000)d.center=materialInitial.center+delta;
            else if(materialDrag==1&&d.allowScale){
                const double initial=std::max(1.0,QLineF(materialInitial.center,materialDragStart).length());
                d.scale=std::clamp(materialInitial.scale*QLineF(d.center,point).length()/initial,.01,100.0);
            }else if(materialDrag==2&&d.allowRotate){
                const auto a=materialDragStart-d.center,b=point-d.center;
                d.angle=materialInitial.angle+qRadiansToDegrees(std::atan2(b.y(),b.x())-std::atan2(a.y(),a.x()));
            }
        }else if(materialDrag==10000){d.center=materialInitial.center+delta;d.points=materialInitial.points;for(auto& p:d.points)p+=delta;}
        else if(materialDrag<d.points.size())d.points[materialDrag]=materialInitial.points[materialDrag]+delta;
        if(materialChanged)materialChanged();update();
    }
    void paintMaterialHandles(QPainter& p){
        if(!materialPlacementActive)return;const auto& d=materialDraft;const auto handles=d.handles();
        QPen pen(QColor("#537ca6"),1.4,Qt::DashLine);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);
        if(d.mode==0){
            QPolygonF poly;const auto r=d.sourceRect();const auto t=d.affine();poly<<t.map(r.topLeft())<<t.map(r.topRight())<<t.map(r.bottomRight())<<t.map(r.bottomLeft());p.drawPolygon(poly);
            if(handles.size()==3)p.drawLine(t.map(QPointF(r.center().x(),r.top())),handles[2]);
        }else{
            const int nx=d.mode==1?1:d.meshX,ny=d.mode==1?1:d.meshY;
            if(handles.size()==(nx+1)*(ny+1))for(int y=0;y<=ny;++y)for(int x=0;x<=nx;++x){
                const int i=y*(nx+1)+x;if(x<nx)p.drawLine(handles[i],handles[i+1]);if(y<ny)p.drawLine(handles[i],handles[i+nx+1]);
            }
        }
        p.setPen(QPen(Qt::white,1/viewScale()));p.setBrush(QColor("#537ca6"));const double radius=4.5/viewScale();for(const auto& pt:handles)p.drawEllipse(pt,radius,radius);
    }
    RulerState rulers;
    // UI-only guide handles: center, rotation, width/radius and height.
    int rulerHandle=-1;bool draggingSymmetry=false,rulersSuppressed=false;
    QPointF rulerDragStart;RulerGuide rulerInitial;
    QPointF rulerVector(double degrees,double length)const{const auto a=qDegreesToRadians(degrees);return QPointF(std::cos(a)*length,std::sin(a)*length);}
    QPolygonF rulerCorners(const RulerGuide& g,int type)const{
        const double x=g.rx,y=g.ry;QPolygonF points;
        points<<QPointF(-x,-y)<<QPointF(x,-y)<<QPointF(x,y)<<QPointF(-x,y);
        if(type==SymmetryPerspective){
            if(rulers.perspectivePoints>=2){points[1].ry()+=y*.30;points[2].ry()-=y*.30;}
            if(rulers.perspectivePoints==3){points[0].rx()+=x*.18;points[1].rx()-=x*.18;}
            if(rulers.perspectiveFace==1){points[0].rx()+=x*.30;points[3].rx()+=x*.30;points[1].rx()-=x*.10;points[2].rx()-=x*.10;}
            if(rulers.perspectiveFace==2){points[0].ry()+=y*.28;points[1].ry()+=y*.28;}
        }
        for(int i=0;i<4;++i)points[i]+=QPointF(g.warp[i].x()*x,g.warp[i].y()*y);
        return points;
    }
    QVector<QPointF> rulerHandles(const RulerGuide& g,int type,bool sym)const{
        const auto v=[&](double a,double len){return g.center+rulerVector(a,len);};const double gap=38/viewScale();
        if(!sym){
            if(type==RulerStraight)return {g.center,v(g.angle,gap)};
            if(type==RulerCircle)return {g.center,v(g.angle,g.rx)};
            if(type==RulerEllipse)return {g.center,v(g.angle,g.rx),v(g.angle+90,g.ry),v(g.angle,g.rx+gap)};
            return {g.center};
        }
        if(type==SymmetryArray||type==SymmetryPerspective){
            QVector<QPointF> result={g.center,v(g.angle,g.rx),v(g.angle+90,g.ry),v(g.angle,g.rx+gap)};
            QTransform rotation;rotation.rotate(g.angle);for(const auto& corner:rulerCorners(g,type))result.append(g.center+rotation.map(corner));return result;
        }
        return {g.center};
    }
    bool hitRulerHandle(QPointF point,bool begin){
        if(!doc||materialPlacementActive||rulersSuppressed||trimActive||gridAdjust||colorRangeActive||pasteActive||lassoSelecting||wandSelecting||textEditing||frameEditing||eyedropperActive)return false;
        auto match=[&](RulerGuide& g,int type,bool sym){
            const auto handles=rulerHandles(g,type,sym);
            for(int i=0;i<handles.size();++i)if(QLineF(point,handles[i]).length()<=10/viewScale()){
                if(begin){rulerHandle=i;draggingSymmetry=sym;rulerDragStart=point;rulerInitial=g;setCursor(Qt::ClosedHandCursor);}
                return true;
            }return false;
        };
        if(auto* g=rulers.activeNormal())if(match(*g,rulers.normal,false))return true;
        if(rulers.symmetry!=SymmetryOff&&!rulers.symLocked())return match(rulers.symGuide(),rulers.symmetry,true);
        return false;
    }
    void moveRulerHandle(QPointF point){
        if(rulerHandle<0)return;auto* g=draggingSymmetry?&rulers.symGuide():rulers.activeNormal();if(!g)return;
        if(rulerHandle==0)g->center=rulerInitial.center+point-rulerDragStart;
        else if(draggingSymmetry&&rulerHandle>=4){
            const int index=rulerHandle-4;if(index>=g->warp.size())return;
            QTransform rotation;rotation.rotate(-g->angle);const auto delta=rotation.map(point-rulerDragStart);
            const auto old=g->warp[index];
            const auto candidate=rulerInitial.warp[index]+QPointF(delta.x()/g->rx,delta.y()/g->ry);
            g->warp[index]=QPointF(std::clamp(candidate.x(),-4.0,4.0),std::clamp(candidate.y(),-4.0,4.0));
            const auto corners=rulerCorners(*g,rulers.symmetry);bool valid=true;int sign=0;
            for(int i=0;i<4;++i){const auto a=corners[(i+1)%4]-corners[i],b=corners[(i+2)%4]-corners[(i+1)%4];const double cross=a.x()*b.y()-a.y()*b.x();if(std::abs(cross)<1){valid=false;break;}const int next=cross>0?1:-1;if(sign&&sign!=next){valid=false;break;}sign=next;}
            if(!valid)g->warp[index]=old;
        }
        else if((!draggingSymmetry&&rulers.normal==RulerStraight)||rulerHandle==3){
            const auto d=point-g->center;g->angle=qRadiansToDegrees(std::atan2(d.y(),d.x()));
        }else{
            const QPointF d=point-g->center;const QPointF unit=rulerVector(g->angle+(rulerHandle==2?90:0),1);
            const double extent=!draggingSymmetry&&rulers.normal==RulerCircle?std::hypot(d.x(),d.y()):std::abs(QPointF::dotProduct(d,unit));
            const double size=std::clamp(extent,1.0,32768.0);
            if(rulerHandle==2)g->ry=size;else g->rx=size;
        }update();
    }
    void drawRulerHandles(QPainter& p,const RulerGuide& g,int type,bool sym,QColor color){
        const auto points=rulerHandles(g,type,sym);const double d=4.5/viewScale();QPen pen(color,1.5);pen.setCosmetic(true);
        p.setPen(pen);p.setBrush(Qt::white);for(const auto& point:points)p.drawEllipse(point,d,d);
        p.drawLine(g.center-QPointF(d,0),g.center+QPointF(d,0));p.drawLine(g.center-QPointF(0,d),g.center+QPointF(0,d));
    }
    void paintRulerGuides(QPainter& p,const QRectF& r){
        if(!doc||rulersSuppressed||materialPlacementActive)return;p.save();p.setClipRect(r);p.setBrush(Qt::NoBrush);
        const double span=std::hypot(r.width(),r.height())*2;
        auto pen=[&](QColor color,double opacity=1.0){color.setAlphaF(color.alphaF()*opacity);QPen q(color,1.1);q.setCosmetic(true);p.setPen(q);};
        if(rulers.normal!=RulerOff){
            auto* selected=rulers.activeNormal();auto& list=rulers.guides[rulers.normal];
            for(auto& g:list){
                pen(rulers.normalColor,&g==selected?.85:.3);p.save();p.translate(g.center);p.rotate(g.angle);
                if(rulers.normal==RulerStraight){
                    const double spacing=std::max(14/viewScale(),std::min(r.width(),r.height())/16);
                    const int count=std::min(120,int(span/spacing)+1);
                    for(int i=-count;i<=count;++i)p.drawLine(QPointF(-span,i*spacing),QPointF(span,i*spacing));
                }else if(rulers.normal==RulerCircle)p.drawEllipse(QPointF(),g.rx,g.rx);
                else if(rulers.normal==RulerEllipse)p.drawEllipse(QPointF(),g.rx,g.ry);
                else for(int i=0;i<24;++i)p.drawLine(QPointF(),rulerVector(i*15,span));
                p.restore();
            }
            if(selected)drawRulerHandles(p,*selected,rulers.normal,false,rulers.normalColor);
        }
        if(rulers.symmetry!=SymmetryOff){
            auto& g=rulers.symGuide();const int type=rulers.symmetry;
            const double phase=rulers.phases.value(type,0);
            pen(rulers.symmetryColor,.82);p.save();p.translate(g.center);p.rotate(g.angle);
            if(type==SymmetryMirror){const auto v=rulerVector(90+phase*3.6,span);p.drawLine(-v,v);}
            else if(type==SymmetryKaleidoscope||type==SymmetryRotation){
                const int n=std::clamp(rulers.divisions.value(type,6),2,100);
                for(int i=0;i<n;++i)p.drawLine(QPointF(),rulerVector((i+phase/100.0)*360/n,span));
            }else{
                const bool perspective=type==SymmetryPerspective;
                const int nx=perspective?rulers.perspectiveX:rulers.arrayX,ny=perspective?rulers.perspectiveZ:rulers.arrayY;
                const double x=g.rx,y=g.ry;
                const auto mix=[](QPointF a,QPointF b,double t){return a+(b-a)*t;};
                const auto corners=rulerCorners(g,type);const QPointF a=corners[0],b=corners[1],c=corners[2],d=corners[3];
                const double offset=perspective?std::clamp(phase/100.0,-1.0,1.0):0.0;
                for(int i=0;i<=nx;++i)p.drawLine(mix(a,b,double(i)/nx),mix(d,c,double(i)/nx));
                for(int i=0;i<=ny;++i)p.drawLine(mix(a,d,double(i)/ny),mix(b,c,double(i)/ny));
                if(perspective){
                    const QPointF dep(x*.42,-y*.45);const int nz=std::max(1,rulers.perspectiveY);
                    for(int i=0;i<=nz;++i){const auto delta=dep*(double(i)/nz);p.drawLine(b+delta,c+delta);}
                    p.drawLine(b,b+dep);p.drawLine(c,c+dep);p.drawLine(a,a+dep);p.drawLine(a+dep,b+dep);
                }
                if(rulers.symLocked()||perspective){
                    QPolygonF cell;const double t=std::clamp(offset+.5*(1.0-1.0/nx),0.0,1.0-1.0/nx);
                    cell<<mix(a,b,t)<<mix(a,b,std::min(1.0,t+1.0/nx))<<mix(mix(a,d,1.0/ny),mix(b,c,1.0/ny),std::min(1.0,t+1.0/nx))<<mix(mix(a,d,1.0/ny),mix(b,c,1.0/ny),t);
                    p.setBrush(QColor(255,158,68,36));QPen cellPen(QColor("#e68d42"),2);cellPen.setCosmetic(true);p.setPen(cellPen);p.drawPolygon(cell);
                }
            }
            p.restore();if(!rulers.symLocked())drawRulerHandles(p,g,type,true,rulers.symmetryColor);
        }p.restore();
    }
    QImage sourceImage; // Legacy primary raster, preserved when reading old projects.
    QMap<int,QImage> rasterLayers;
    QImage rasterImage(int id)const{return id==previewLayerId?sourceImage:rasterLayers.value(id);}
    QImage& rasterImageRef(int id){return id==previewLayerId?sourceImage:rasterLayers[id];}
    void setRasterImage(int id,const QImage& image){
        if(id==previewLayerId){sourceImage=image;refreshColorPreview();}
        else if(image.isNull())rasterLayers.remove(id);else rasterLayers[id]=image;
    }
    void removeRasterImage(int id){
        setRasterImage(id,QImage());
        if(id==previewLayerId&&doc){previewLayerId=doc->active;sourceImage=rasterLayers.take(previewLayerId);refreshColorPreview();}
    }
    QSize rasterResolution()const{
        if(!doc)return {};
        const double factor=std::min(1.0,std::sqrt(16000000.0/(double(doc->width)*doc->height)));
        return QSize(std::max(1,qFloor(doc->width*factor)),std::max(1,qFloor(doc->height*factor)));
    }
    qint64 rasterMemoryBytes()const{
        qint64 bytes=sourceImage.sizeInBytes();for(const auto& layer:rasterLayers)bytes+=layer.sizeInBytes();return bytes;
    }
    QImage rasterForEdit(int id)const{
        auto image=rasterImage(id);
        if(!image.isNull())return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const auto size=rasterResolution();
        if(rasterMemoryBytes()+qint64(size.width())*size.height()*4>512ll*1024*1024)return {};
        return emptySelectionMask(size);
    }
    bool rasterPointer=false,rasterPending=false;
    QPointF rasterPress;int rasterGuideKind=0;QPolygonF rasterGuide;
    std::function<bool(QPointF)> rasterBegin;
    std::function<void(QPointF)> rasterMove,rasterEnd;
    std::function<void()> rasterCancel;
    void cancelRasterPointer(){
        rasterPending=false;eyedropperHold.stop();
        if(rasterPointer&&rasterCancel)rasterCancel();
        rasterPointer=false;rasterGuideKind=0;rasterGuide.clear();update();
    }
    void startPendingRaster(){
        if(!rasterPending)return;
        rasterPending=false;eyedropperHold.stop();
        rasterPointer=rasterBegin&&rasterBegin(rasterPress);
    }
    bool bucketStrokeActive=false,bucketAreaActive=false;
    QPolygonF bucketPath;QPointF bucketLast;QElapsedTimer bucketClock;
    std::function<int()> bucketMode;
    std::function<bool()> bucketContinuous;
    std::function<void(QPointF,const QPolygonF&)> bucketPaint;
    std::function<void()> bucketFinished;
    void cancelBucketGesture(){bucketStrokeActive=bucketAreaActive=false;bucketPath.clear();update();}
    QImage selectionMask,selectionOverlay,selectionDraft;
    bool selectionLayerActive=false,selectionPainting=false;
    QPointF selectionLast;int selectionBrushOpacity=100;
    void setSelectionLayer(bool enabled){if(selectionLayerActive==enabled)return;selectionLayerActive=enabled;selectionPainting=false;rebuildSelectionOverlay();}
    void paintSelectionStroke(QPointF to){
        if(!doc)return;
        if(selectionMask.isNull())selectionMask=emptySelectionMask(maskSize());
        const double radius=std::max(.5,cursorSize*selectionMask.width()/doc->width);
        QPainter painter(&selectionMask);painter.setRenderHint(QPainter::Antialiasing);
        painter.setCompositionMode(cursorTool==5?QPainter::CompositionMode_DestinationOut:QPainter::CompositionMode_SourceOver);
        QColor color=Qt::white;color.setAlphaF(selectionBrushOpacity/100.0);
        painter.setPen(QPen(color,radius,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if(selectionLast==to)painter.drawPoint(to);else painter.drawLine(selectionLast,to);
        painter.end();selectionLast=to;rebuildSelectionOverlay();
    }
    bool selectionDraftActive=false,showSelectionDraft=true,lassoSelecting=false,lassoDragging=false,wandSelecting=false;
    int selectionMode=1,colorPointDrag=-1;QPolygonF lassoPoints;QMap<int,QPointF> colorPoints;
    bool colorRangeActive=false,pasteActive=false,pasteDragging=false;int colorPointSlot=0;
    QImage pasteImage;QSizeF pastePhysicalSize;QPointF pasteCenter,pasteStart,pasteInitial;
    std::function<void()> colorPointsChanged;std::function<void(QPointF)> wandClicked;std::function<int()> lassoMode;
    QSize maskSize()const{
        if(!doc)return {};
        const double factor=std::min(1.0,2048.0/std::max(doc->width,doc->height));
        return QSize(std::max(1,qRound(doc->width*factor)),std::max(1,qRound(doc->height*factor)));
    }
    QPointF maskPoint(QPointF point)const{const auto size=maskSize();const auto r=artworkRect();return QPointF((point.x()-r.left())*size.width()/r.width(),(point.y()-r.top())*size.height()/r.height());}
    QImage renderSelectionSource(bool rasterOnly=false,bool background=false,int layerId=-1)const{
        auto size=maskSize();QImage img=emptySelectionMask(size);if(img.isNull())return img;
        QPainter painter(&img);painter.setRenderHint(QPainter::Antialiasing);painter.scale(double(size.width())/doc->width,double(size.height())/doc->height);
        painter.translate(doc->width/2.0,doc->height/2.0);const auto r=artworkRect();
        if(background&&doc->background==0)painter.fillRect(r,Qt::white);
        if(layerId>=0){
            const auto pixels=rasterImage(layerId);if(!pixels.isNull())painter.drawImage(r,pixels);
            for(const auto& item:materialLayers)if(item.layerId==layerId)renderMaterialPlacement(painter,item,r);
        }else if(rasterOnly){const auto pixels=rasterImage(doc->active);if(!pixels.isNull())painter.drawImage(r,pixels);}else paintPreviewArtwork(painter,r);
        painter.end();return img;
    }
    void rebuildSelectionOverlay(){
        const auto& mask=selectionDraftActive?selectionDraft:selectionMask;selectionOverlay=QImage();
        if(!mask.isNull()&&(!selectionDraftActive||showSelectionDraft)){
            selectionOverlay=QImage(mask.size(),QImage::Format_ARGB32_Premultiplied);
            for(int y=0;y<mask.height();++y){const auto* row=reinterpret_cast<const QRgb*>(mask.constScanLine(y));auto* out=reinterpret_cast<QRgb*>(selectionOverlay.scanLine(y));
                for(int x=0;x<mask.width();++x){const int a=qAlpha(row[x]);bool edge=false;
                    if(a>=128){edge=x==0||y==0||x==mask.width()-1||y==mask.height()-1;
                        if(!edge)edge=qAlpha(row[x-1])<128||qAlpha(row[x+1])<128||qAlpha(reinterpret_cast<const QRgb*>(mask.constScanLine(y-1))[x])<128||qAlpha(reinterpret_cast<const QRgb*>(mask.constScanLine(y+1))[x])<128;}
                    const int opacity=edge?190:a*((selectionDraftActive||selectionLayerActive)?88:24)/255;out[x]=qPremultiply(qRgba(68,123,200,opacity));
                }
            }
        }update();
    }
    void setSelection(QImage mask){selectionMask=std::move(mask);rebuildSelectionOverlay();}
    void removeSelection(){setSelection(QImage());}
    void invertSelection(){
        QImage mask=selectionMask.isNull()?emptySelectionMask(maskSize(),255):selectionMask.copy();
        if(!selectionMask.isNull())for(int y=0;y<mask.height();++y){auto* line=reinterpret_cast<QRgb*>(mask.scanLine(y));for(int x=0;x<mask.width();++x){const int a=255-qAlpha(line[x]);line[x]=qRgba(a,a,a,a);}}
        setSelection(mask);
    }
    void finishLasso(){
        if(lassoPoints.size()>=3){QImage mask=emptySelectionMask(maskSize());QPainter painter(&mask);painter.setRenderHint(QPainter::Antialiasing);QPolygonF polygon;for(auto point:lassoPoints)polygon<<maskPoint(point);painter.setPen(Qt::NoPen);painter.setBrush(Qt::white);painter.drawPolygon(polygon);painter.end();setSelection(composeSelection(selectionMask,mask,lassoMode?lassoMode():selectionMode));}
        lassoPoints.clear();lassoDragging=false;update();
    }
    QImage opacitySelection()const{
        auto mask=renderSelectionSource(true,false);for(int y=0;y<mask.height();++y){auto* line=reinterpret_cast<QRgb*>(mask.scanLine(y));for(int x=0;x<mask.width();++x){const int a=qAlpha(line[x]);line[x]=qRgba(a,a,a,a);}}return mask;
    }
    void closeSelectionDraft(){
        selectionDraftActive=false;showSelectionDraft=true;selectionDraft=QImage();colorRangeActive=false;colorPointDrag=-1;colorPoints.clear();colorPointsChanged={};
        pasteActive=pasteDragging=false;pasteImage=QImage();rebuildSelectionOverlay();
    }
    QImage monochromeImage;int colorMode=0;
    QColor displayColor(QColor c)const{if(!colorMode)return c;const int gray=qGray(c.rgb()),v=colorMode==2?(gray>=128?255:0):gray;return QColor(v,v,v,c.alpha());}
    void refreshColorPreview(){
        monochromeImage=QImage();if(!colorMode||sourceImage.isNull())return;
        monochromeImage=sourceImage.convertToFormat(QImage::Format_ARGB32);
        for(int y=0;y<monochromeImage.height();++y){auto* pixels=reinterpret_cast<QRgb*>(monochromeImage.scanLine(y));for(int x=0;x<monochromeImage.width();++x){const QRgb pixel=pixels[x];const int gray=qGray(pixel),v=colorMode==2?(gray>=128?255:0):gray;pixels[x]=qRgba(v,v,v,qAlpha(pixel));}}
    }
    bool trimActive=false;int trimDrag=-1;QRectF trimRect,trimInitial;double trimAngle=0;
    QPointF trimStart;std::function<void()> trimChanged;
    QTransform trimTransform()const{QTransform t;t.translate(trimRect.center().x(),trimRect.center().y());t.rotate(trimAngle);t.translate(-trimRect.center().x(),-trimRect.center().y());return t;}
    QPolygonF trimPolygon()const{QPolygonF p;p<<trimRect.topLeft()<<trimRect.topRight()<<trimRect.bottomRight()<<trimRect.bottomLeft();return trimTransform().map(p);}
    void beginTrimDrag(QPointF point){
        trimStart=point;trimInitial=trimRect;const auto polygon=trimPolygon();trimDrag=-1;
        for(int i=0;i<polygon.size();++i)if(QLineF(point,polygon[i]).length()<=12/viewScale()){trimDrag=i;break;}
        if(trimDrag<0&&polygon.containsPoint(point,Qt::OddEvenFill))trimDrag=4;
        if(trimDrag>=0)setCursor(trimDrag==4?Qt::ClosedHandCursor:Qt::SizeFDiagCursor);
    }
    void moveTrimDrag(QPointF point){
        if(trimDrag<0)return;
        if(trimDrag==4)trimRect=trimInitial.translated(point-trimStart);
        else{
            QTransform rotation;rotation.rotate(trimAngle);const QPointF delta=rotation.inverted().map(point-trimStart);
            QRectF local=trimInitial;
            if(trimDrag==0||trimDrag==3)local.setLeft(std::min(local.right()-1,local.left()+delta.x()));else local.setRight(std::max(local.left()+1,local.right()+delta.x()));
            if(trimDrag==0||trimDrag==1)local.setTop(std::min(local.bottom()-1,local.top()+delta.y()));else local.setBottom(std::max(local.top()+1,local.bottom()+delta.y()));
            local.setWidth(std::min(16384.0,local.width()));local.setHeight(std::min(16384.0,local.height()));
            local.moveCenter(trimInitial.center()+rotation.map(local.center()-trimInitial.center()));trimRect=local;
        }
        if(trimChanged)trimChanged();update();
    }
    QVector<FrameDraft> frameDrafts;QSet<int> frameSelected;bool frameCreationPreviewActive=false;FrameDraft frameCreationPreview;
    bool frameEditing=false,frameDragging=false;int frameMode=0,frameGapX=20,frameGapY=40,frameHandle=-1,frameVertex=-1;
    QPointF frameStart,frameEnd;std::function<void()> frameSelectionChanged,frameAddRequested;
    void splitPreviewFrames(QPointF a,QPointF b){
        const QPointF d=b-a;const qreal length=QLineF(a,b).length();if(length<1)return;
        const QPointF normal(-d.y()/length,d.x()/length);
        const qreal gap=(std::abs(d.y())>=std::abs(d.x())?frameGapX:frameGapY)/2.0;
        QVector<FrameDraft> result;
        for(const auto& frame:frameDrafts){
            QVector<QPointF> hits;const auto& poly=frame.vertices;
            for(int i=0;i<poly.size();++i){
                QPointF hit;
                if(QLineF(a,b).intersects(QLineF(poly[i],poly[(i+1)%poly.size()]),&hit)==QLineF::BoundedIntersection){
                    bool unique=true;for(auto h:hits)if(QLineF(h,hit).length()<.01)unique=false;if(unique)hits.append(hit);
                }
            }
            if(hits.size()>=2){
                auto left=clipFrame(poly,a,normal,gap),right=clipFrame(poly,a,-normal,gap);
                if(left.size()>=3&&right.size()>=3&&frameArea(left)>1&&frameArea(right)>1){
                    auto f=frame;f.vertices=left;result.append(f);f.vertices=right;result.append(f);continue;
                }
            }
            result.append(frame);
        }
        frameDrafts=result;frameSelected.clear();update();
    }
    void selectPreviewFrames(QPointF a,QPointF b){
        frameSelected.clear();
        if(QLineF(a,b).length()<5/viewScale()){
            for(int i=int(frameDrafts.size())-1;i>=0;--i)if(frameDrafts[i].vertices.containsPoint(b,Qt::OddEvenFill)){frameSelected.insert(i);break;}
        }else{
            QPainterPath area;area.addRect(QRectF(a,b).normalized());
            for(int i=0;i<frameDrafts.size();++i){QPainterPath shape;shape.addPolygon(frameDrafts[i].vertices);shape.closeSubpath();if(shape.intersects(area))frameSelected.insert(i);}
        }
        update();if(frameSelectionChanged)frameSelectionChanged();
    }
    QVector<TextDraft> textDrafts;int selectedText=-1,textDragMode=0;
    bool textEditing=false;QPointF textDragStart,textInitialCenter;double textInitialScale=1,textInitialRotation=0;
    std::function<void(int)> textSelected;std::function<void(QPointF)> textEmptyClicked;
    TextDraft* activeText(){return selectedText>=0&&selectedText<textDrafts.size()?&textDrafts[selectedText]:nullptr;}
    double viewScale() const {return doc?std::max(.001,std::min((width()-40.0)/doc->width,(height()-40.0)/doc->height)*zoom):1;}
    QTransform textTransform(const TextDraft& t)const{QTransform local,pos;local.rotate(t.rotation);local.scale(t.scale,t.scale);pos.translate(t.center.x(),t.center.y());return local*t.canvasAffine*pos;}
    bool copyGuide=false,copyDragging=false;
    QPointF copyOrigin{.5,.5};double copyDiameter=50;
    double zoom=1, angle=0; QPointF pan;
    QColor workspaceColor="#dce2ea";
    bool allowViewRotation=true,showNativePointer=true,cursorCross=false;
    int brushCursor=0,otherCursor=0,cursorTool=4;double cursorSize=3;QPointF cursorOffset,cursorPoint;bool cursorInside=false;QIcon cursorIcon;
    bool grid=false,manga=false,invert=false,smooth=true; int interval=64,major=256,offsetX=0,offsetY=0;
    QColor gridColor="#8095ab",majorColor="#b8c7d6";
    MangaViewSettings mangaSettings;
    bool gridAdjust=false,gridOriginDragging=false;
    std::function<void()> gridOriginChanged;
    Canvas* mirrorSource=nullptr;Canvas* mirrorView=nullptr;
    ViewDraft viewDraft()const{return {grid,manga,smooth,interval,major,offsetX,offsetY,gridColor,majorColor,mangaSettings};}
    void restoreView(const ViewDraft& v){
        grid=v.grid;manga=v.manga;smooth=v.smooth;interval=v.interval;major=v.major;offsetX=v.offsetX;offsetY=v.offsetY;gridColor=v.gridColor;majorColor=v.majorColor;mangaSettings=v.mangaSettings;
        gridAdjust=gridOriginDragging=false;gridOriginChanged={};update();
    }
    MangaViewSettings defaultManga()const{
        MangaViewSettings m;if(!doc)return m;
        m.paperW=doc->width;m.paperH=doc->height;const double shortSide=std::min(doc->width,doc->height);
        m.finalW=doc->width*.90;m.finalH=doc->height*.90;m.bleed=shortSide*.025;m.innerW=doc->width*.78;m.innerH=doc->height*.78;return m;
    }
    MangaViewSettings effectiveManga()const{return mangaSettings.paperW>0?mangaSettings:defaultManga();}
    QPointF gridOrigin()const{return artworkRect().topLeft()+QPointF(offsetX,offsetY);}
    void moveGridOrigin(QPointF point){
        const QPointF origin=point-artworkRect().topLeft();
        offsetX=std::clamp(qRound(origin.x()),-16384,16384);offsetY=std::clamp(qRound(origin.y()),-16384,16384);
        if(gridOriginChanged)gridOriginChanged();update();
    }
    std::function<void()> changed, resized;
    Canvas(){
        setMinimumSize(240,200);setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);
        eyedropperHold.setSingleShot(true);eyedropperHold.setInterval(550);
        connect(&eyedropperHold,&QTimer::timeout,this,[this]{if(brushQuickEyedropper&&quickEyedropperEnabled){rasterPending=false;beginEyedropper(eyedropperPress,Qt::LeftButton);}});
    }
    void reset(){zoom=1;angle=0;pan={};update();if(changed)changed();}
    void resizeEvent(QResizeEvent* e) override {QWidget::resizeEvent(e);if(resized)resized();}
    QImage displayRaster(int id)const{
        auto image=rasterImage(id);
        if(!colorMode||image.isNull())return image;
        if(id==previewLayerId&&!monochromeImage.isNull())return monochromeImage;
        image=image.convertToFormat(QImage::Format_ARGB32);
        for(int y=0;y<image.height();++y){auto* pixels=reinterpret_cast<QRgb*>(image.scanLine(y));for(int x=0;x<image.width();++x){
            const int gray=qGray(pixels[x]),v=colorMode==2?(gray>=128?255:0):gray;pixels[x]=qRgba(v,v,v,qAlpha(pixels[x]));}}
        return image;
    }
    void drawLayerContent(QPainter& p,const QRectF& r,const paint::Layer& layer,bool includeMaterials)const{
        if(rasterTransformActive&&layer.id==transformRasterLayer){
            p.drawImage(r,transformRemainder);renderMaterialPlacement(p,materialDraft,r);
        }else{const auto image=displayRaster(layer.id);if(!image.isNull())p.drawImage(r,image);}
        if(includeMaterials)for(int i=0;i<materialLayers.size();++i)if(materialLayers[i].layerId==layer.id){
            auto shown=i==materialTransformIndex?materialDraft:materialLayers[i];shown.opacity=100;renderMaterialPlacement(p,shown,r);
        }
    }
    // Complex blending is rendered on transparent temporary pixels, never against the UI checkerboard.
    mutable QImage stackCache;
    mutable QVector<quint64> stackKeys;
    QImage compositeStack(QSize size,bool includeMaterials=true)const{
        if(!doc||!size.isValid()||qint64(size.width())*size.height()>64000000)return {};
        const bool cacheable=materialLayers.isEmpty()&&!rasterTransformActive;
        QVector<quint64> key;
        if(cacheable){key<<quint64(size.width())<<quint64(size.height())<<quint64(doc->width)<<quint64(doc->height)<<quint64(colorMode);
            for(const auto& layer:doc->layers){key<<quint64(layer.id)<<quint64(layer.visible)<<quint64(layer.opacity)<<quint64(layer.clip)<<quint64(layer.blend)<<quint64(rasterImage(layer.id).cacheKey());}
            if(key==stackKeys&&!stackCache.isNull())return stackCache;
        }
        QImage combined(size,QImage::Format_ARGB32_Premultiplied);if(combined.isNull())return {};
        combined.fill(Qt::transparent);QImage baseAlpha;
        for(const auto& layer:doc->layers){
            if(!layer.visible||layer.opacity==0){if(!layer.clip)baseAlpha=QImage();continue;}
            const bool content=!rasterImage(layer.id).isNull()||(includeMaterials&&std::any_of(materialLayers.begin(),materialLayers.end(),[&](const auto& m){return m.layerId==layer.id;}));
            if(!content){if(!layer.clip)baseAlpha=QImage();continue;}
            QImage pixels(size,QImage::Format_ARGB32_Premultiplied);if(pixels.isNull())return {};
            pixels.fill(Qt::transparent);
            {QPainter p(&pixels);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);p.scale(double(size.width())/doc->width,double(size.height())/doc->height);p.translate(doc->width/2.0,doc->height/2.0);p.setOpacity(layer.opacity/100.0);drawLayerContent(p,artworkRect(),layer,includeMaterials);}
            if(layer.clip){
                if(baseAlpha.isNull())continue;
                QPainter clip(&pixels);clip.setCompositionMode(QPainter::CompositionMode_DestinationIn);clip.drawImage(QPoint(),baseAlpha);
            }else baseAlpha=pixels;
            paint::blend::apply(combined,pixels,layer.blend);
        }
        if(cacheable){stackKeys=key;stackCache=combined;}
        return combined;
    }
    void paintPreviewArtwork(QPainter& p,const QRectF& r,bool includeMaterials=true) const{
        if(mirrorSource){mirrorSource->paintPreviewArtwork(p,r,includeMaterials);return;}
        if(!doc){if(!sourceImage.isNull())p.drawImage(r,sourceImage);return;}
        bool complex=false;for(const auto& layer:doc->layers)if(layer.clip||layer.blend!=paint::blend::Normal){complex=true;break;}
        if(complex){
            const auto t=p.worldTransform();
            const double w=std::max(1.0,r.width()*std::hypot(t.m11(),t.m12())),h=std::max(1.0,r.height()*std::hypot(t.m21(),t.m22()));
            const double scale=std::min({1.0,double(doc->width)/w,double(doc->height)/h,std::sqrt(64000000.0/(w*h))});
            const auto composite=compositeStack(QSize(std::max(1,qRound(w*scale)),std::max(1,qRound(h*scale))),includeMaterials);
            if(!composite.isNull())p.drawImage(r,composite);
        }else{stackCache=QImage();stackKeys.clear();for(const auto& layer:doc->layers)if(layer.visible&&layer.opacity>0){p.save();p.setOpacity(p.opacity()*layer.opacity/100.0);drawLayerContent(p,r,layer,includeMaterials);p.restore();}}
        for(const auto& frame:frameDrafts){
            QColor fill=displayColor(frame.fill);fill.setAlpha(frame.fillOpacity*255/100);
            p.setBrush(fill);p.setPen(frame.thickness?QPen(displayColor(frame.border),frame.thickness,Qt::SolidLine,Qt::SquareCap,Qt::MiterJoin):QPen(Qt::NoPen));
            p.drawPolygon(frame.vertices);
        }
        for(int i=0;i<textDrafts.size();++i){
            const auto& text=textDrafts[i];if(text.content.isEmpty())continue;
            const auto g=textDraftGeometry(text);p.save();p.setWorldTransform(textTransform(text),true);
            QColor bg=displayColor(text.background);bg.setAlpha(text.backgroundOpacity*255/100);
            if(bg.alpha())p.fillRect(g.bounds,bg);
            if(text.outlineWidth>0){p.setPen(QPen(displayColor(text.outline),text.outlineWidth,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);p.drawPath(g.path);}
            p.fillPath(g.path,displayColor(text.color));p.restore();
        }
    }
    // Sample content without controls, grid or the transparency checkerboard.
    QRectF artworkRect() const{return doc?QRectF(-doc->width/2.0,-doc->height/2.0,doc->width,doc->height):QRectF();}
    QImage samplePatch(QPointF point,bool currentLayer,int size=9) const{
        QImage patch(size,size,QImage::Format_ARGB32_Premultiplied);patch.fill(Qt::transparent);
        if(!doc)return patch;
        const QRectF r=artworkRect();
        QPainter p(&patch);p.setRenderHint(QPainter::Antialiasing);
        p.translate(size/2.0-point.x(),size/2.0-point.y());p.setClipRect(r);
        if(!currentLayer&&doc->background==0)p.fillRect(r,Qt::white);
        if(!currentLayer)paintPreviewArtwork(p,r);
        else for(const auto& layer:doc->layers)if(layer.id==doc->active){p.setOpacity(layer.opacity/100.0);drawLayerContent(p,r,layer,true);break;}
        p.end();return patch;
    }
    int previewLayerId=1;
    bool eyedropperActive=false,quickEyedropperEnabled=true,brushQuickEyedropper=false,eyedropperCurrentLayer=false;
    bool eyedropperDragging=false,eyedropperLayerOnly=false;Qt::MouseButton eyedropperButton=Qt::NoButton;
    QPointF eyedropperPoint,eyedropperPress;QImage eyedropperPatch;QTimer eyedropperHold;
    std::function<void(QColor,int,QPointF,bool)> colorSampled;
    int contentLayerAt(QPointF point)const{
        if(!doc||!artworkRect().contains(point))return 0;
        const auto r=artworkRect();
        auto hit=[&](const paint::Layer& layer){
            if(!layer.visible||layer.opacity==0)return false;
            QImage pixel(1,1,QImage::Format_ARGB32_Premultiplied);pixel.fill(Qt::transparent);
            {QPainter painter(&pixel);painter.translate(.5-point.x(),.5-point.y());drawLayerContent(painter,r,layer,true);}
            return pixel.pixelColor(0,0).alpha()>0;
        };
        for(int i=int(doc->layers.size())-1;i>=0;--i){
            const auto& layer=doc->layers[i];if(!hit(layer))continue;
            if(layer.clip){int base=i-1;while(base>=0&&doc->layers[base].clip)--base;if(base<0||!hit(doc->layers[base]))continue;}
            return layer.id;
        }return 0;
    }
    bool updateEyedropper(QPointF screen){
        if(!doc||!artworkRect().contains(canvasPoint(screen)))return false;
        eyedropperPoint=screen;eyedropperPatch=samplePatch(canvasPoint(screen),eyedropperCurrentLayer);update();return true;
    }
    bool beginEyedropper(QPointF screen,Qt::MouseButton btn,bool layerOnly=false){
        if(!updateEyedropper(screen))return false;
        eyedropperDragging=true;eyedropperButton=btn;eyedropperLayerOnly=layerOnly;setCursor(Qt::CrossCursor);update();return true;
    }
    bool cancelEyedropper(){
        const bool active=eyedropperDragging||eyedropperHold.isActive();
        eyedropperHold.stop();eyedropperDragging=false;eyedropperButton=Qt::NoButton;eyedropperPatch=QImage();unsetCursor();update();return active;
    }
    void finishEyedropper(QPointF screen){
        if(!eyedropperDragging)return;
        const bool valid=updateEyedropper(screen);
        const auto point=eyedropperPoint;const bool layerOnly=eyedropperLayerOnly;
        const QColor color=valid?eyedropperPatch.pixelColor(4,4):QColor();
        const int layer=valid?contentLayerAt(canvasPoint(point)):0;
        cancelEyedropper();if(valid&&colorSampled)colorSampled(color,layer,point,layerOnly);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),workspaceColor);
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
        p.setRenderHint(QPainter::SmoothPixmapTransform,smooth||scale<=1.0);
        if(!animationPlaybackImage.isNull()){p.drawImage(r,animationPlaybackImage);p.restore();return;}
        for(const auto& ghost:animationGhosts){p.save();p.setOpacity(ghost.second);p.drawImage(r,ghost.first);p.restore();}
        for(const auto& image:animationUnderlays)p.drawImage(r,image);
        paintPreviewArtwork(p,r);
        if(frameCreationPreviewActive){
            const auto& f=frameCreationPreview;p.save();p.setBrush(Qt::NoBrush);p.setPen(f.thickness?QPen(f.border,f.thickness):QPen(Qt::NoPen));p.drawPolygon(f.vertices);p.restore();
        }
        for(const auto& image:animationOverlays)p.drawImage(r,image);
        if(materialPlacementActive&&!rasterTransformActive&&materialTransformIndex<0)renderMaterialPlacement(p,materialDraft,r);
        if(pasteActive&&!pasteImage.isNull())p.drawImage(QRectF(pasteCenter-QPointF(pastePhysicalSize.width()/2.0,pastePhysicalSize.height()/2.0),pastePhysicalSize),pasteImage);
        if(!rasterTransformActive&&!selectionOverlay.isNull()){p.setRenderHint(QPainter::SmoothPixmapTransform,false);p.drawImage(r,selectionOverlay);}
        if(grid){
            auto drawGrid=[&](int n,QColor color){
                if(n*scale<6)return;QPen pen(color);pen.setCosmetic(true);p.setPen(pen);
                int ox=(offsetX%n+n)%n,oy=(offsetY%n+n)%n;
                for(int x=ox;x<doc->width;x+=n)p.drawLine(QPointF(r.left()+x,r.top()),QPointF(r.left()+x,r.bottom()));
                for(int y=oy;y<doc->height;y+=n)p.drawLine(QPointF(r.left(),r.top()+y),QPointF(r.right(),r.top()+y));
            };drawGrid(major,majorColor);drawGrid(interval,gridColor);
        }
        if(manga){
            const auto m=effectiveManga();
            auto guide=[&](double w,double h,QPointF center,QColor color){QPen pen(color,1.2);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawRect(QRectF(center-QPointF(w/2,h/2),QSizeF(w,h)));};
            if(std::abs(m.paperW-r.width())>.5||std::abs(m.paperH-r.height())>.5)guide(m.paperW,m.paperH,{},QColor("#a5aab4"));
            guide(m.finalW+2*m.bleed,m.finalH+2*m.bleed,{},m.bleedColor);guide(m.finalW,m.finalH,{},m.finalColor);
            guide(m.innerW,m.innerH,QPointF(m.innerX,m.innerY),m.innerColor);
        }
        if(frameEditing&&frameMode==2){
            QPen guide(QColor("#537ca6"),1.5,Qt::DashLine);guide.setCosmetic(true);
            const qreal d=5/scale;
            for(int i:frameSelected)if(i>=0&&i<frameDrafts.size()){
                p.setPen(guide);p.setBrush(Qt::NoBrush);p.drawPolygon(frameDrafts[i].vertices);
                p.setPen(QPen(Qt::white,1/scale));p.setBrush(QColor("#537ca6"));
                for(auto point:frameDrafts[i].vertices)p.drawEllipse(point,d,d);
            }
        }
        if(frameEditing&&frameDragging&&frameHandle<0){
            QPen guide(QColor("#537ca6"),1.5,Qt::DashLine);guide.setCosmetic(true);p.setPen(guide);
            if(frameMode==1)p.drawLine(frameStart,frameEnd);
            else if(frameMode==2){p.setBrush(QColor(83,124,166,30));p.drawRect(QRectF(frameStart,frameEnd).normalized());}
        }
        if(textEditing&&activeText()){
            const auto& text=*activeText();const auto g=textDraftGeometry(text);p.save();p.setWorldTransform(textTransform(text),true);
            const qreal d=5/(scale*text.scale);
            QPen edge(QColor("#537ca6"),1.4,Qt::DashLine);edge.setCosmetic(true);p.setPen(edge);p.setBrush(Qt::NoBrush);p.drawRect(g.bounds);
            const QPointF rotate(g.bounds.right(),g.bounds.top()-d*3),resize=g.bounds.bottomRight();
            p.drawLine(g.bounds.topRight(),rotate);p.setPen(QPen(Qt::white,1));p.setBrush(QColor("#537ca6"));
            p.drawEllipse(rotate,d,d);p.drawRoundedRect(QRectF(resize-QPointF(d,d),QSizeF(d*2,d*2)),d*.3,d*.3);p.restore();
        }
        if(copyGuide){
            const QPointF center(r.left()+copyOrigin.x()*r.width(),r.top()+copyOrigin.y()*r.height());
            const qreal radius=std::max(10.0/scale,copyDiameter/2);
            p.setBrush(Qt::NoBrush);QPen halo(Qt::white,3);halo.setCosmetic(true);p.setPen(halo);p.drawEllipse(center,radius,radius);
            QPen pen(QColor("#324960"),1.5);pen.setCosmetic(true);p.setPen(pen);p.drawEllipse(center,radius,radius);
            const qreal cross=6/scale; p.drawLine(center-QPointF(cross,0),center+QPointF(cross,0));p.drawLine(center-QPointF(0,cross),center+QPointF(0,cross));
        }
        p.restore();paintRulerGuides(p,r);paintMaterialHandles(p);QPen border(QColor("#9da7b6"));border.setCosmetic(true);p.setPen(border);p.setBrush(Qt::NoBrush);p.drawRect(r);
        if(rasterPointer&&rasterGuideKind&&!rasterGuide.isEmpty()){
            QPen pen(QColor("#537ca6"),1.6,Qt::DashLine);pen.setCosmetic(true);p.setPen(pen);
            if(rasterGuideKind==1){p.setBrush(QColor(83,124,166,35));p.drawPolygon(rasterGuide);}
            else if(rasterGuide.size()>=2){p.setBrush(Qt::NoBrush);p.drawLine(rasterGuide.first(),rasterGuide.last());
                if(rasterGuideKind==3){const double radius=QLineF(rasterGuide.first(),rasterGuide.last()).length();p.drawEllipse(rasterGuide.first(),radius,radius);}
            }
        }
        if(bucketAreaActive&&!bucketPath.isEmpty()){
            QPen pen(QColor("#537ca6"),1.6,Qt::DashLine);pen.setCosmetic(true);p.setPen(pen);p.setBrush(QColor(83,124,166,35));p.drawPolygon(bucketPath);
        }
        if(lassoDragging&&!lassoPoints.isEmpty()){
            QPen pen(QColor("#537ca6"),1.6,Qt::DashLine);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawPolyline(lassoPoints);
        }
        if(colorRangeActive){
            const double d=8/scale;QPen pen(Qt::white,2);pen.setCosmetic(true);
            for(auto it=colorPoints.cbegin();it!=colorPoints.cend();++it){p.setPen(pen);p.setBrush(it.key()==colorPointSlot?QColor("#537ca6"):QColor("#26384b"));p.drawEllipse(it.value(),d,d);p.setPen(Qt::white);p.drawText(QRectF(it.value()-QPointF(d,d),QSizeF(d*2,d*2)),Qt::AlignCenter,QString::number(it.key()+1));}
        }
        if(pasteActive&&!pasteImage.isNull()){
            QPen pen(QColor("#537ca6"),1.6,Qt::DashLine);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawRect(QRectF(pasteCenter-QPointF(pastePhysicalSize.width()/2.0,pastePhysicalSize.height()/2.0),pastePhysicalSize));
        }
        if(gridAdjust&&grid){
            const QPointF origin=gridOrigin();const double d=7/scale;QPen pen(Qt::white,2);pen.setCosmetic(true);p.setPen(pen);p.setBrush(QColor("#537ca6"));p.drawEllipse(origin,d,d);
            pen.setColor(QColor("#172336"));pen.setWidthF(1);p.setPen(pen);p.drawLine(origin-QPointF(d,0),origin+QPointF(d,0));p.drawLine(origin-QPointF(0,d),origin+QPointF(0,d));
        }
        if(trimActive){
            const auto selection=trimPolygon();QPainterPath shade,hole;shade.addRect(r);hole.addPolygon(selection);hole.closeSubpath();
            p.fillPath(shade.subtracted(hole),QColor(23,35,54,100));
            QPen pen(QColor("#668cb9"),2,Qt::DashLine);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawPolygon(selection);
            const qreal d=5/scale;p.setBrush(Qt::white);pen.setStyle(Qt::SolidLine);p.setPen(pen);
            for(auto point:selection)p.drawRoundedRect(QRectF(point-QPointF(d,d),QSizeF(d*2,d*2)),d*.25,d*.25);
        }
        if(eyedropperDragging&&!eyedropperPatch.isNull()){
            p.resetTransform();const QPointF cursor=eyedropperPoint;
            const qreal x=std::clamp(cursor.x()+20,8.0,std::max(8.0,width()-108.0));
            const qreal y=std::clamp(cursor.y()-118,8.0,std::max(8.0,height()-108.0));
            const QRectF box(x,y,100,100),patchRect=box.adjusted(5,5,-5,-5);
            p.setPen(QPen(QColor("#ffffff"),1));p.setBrush(QColor(23,35,54,230));p.drawRoundedRect(box,10,10);
            p.save();QPainterPath crop;crop.addRoundedRect(patchRect,5,5);p.setClipPath(crop);
            for(int yy=0;yy<9;++yy)for(int xx=0;xx<9;++xx)p.fillRect(QRectF(patchRect.left()+xx*10,patchRect.top()+yy*10,10,10),(xx+yy)%2?QColor("#c3cad3"):Qt::white);
            p.setRenderHint(QPainter::SmoothPixmapTransform,false);p.drawImage(patchRect,eyedropperPatch);p.restore();
            p.setBrush(Qt::NoBrush);p.setPen(QPen(Qt::black,2));p.drawRect(QRectF(patchRect.center()-QPointF(5,5),QSizeF(10,10)));
            p.setPen(QPen(Qt::white,1));p.drawRect(QRectF(patchRect.center()-QPointF(6,6),QSizeF(12,12)));
            p.setPen(QPen(Qt::black,3));p.drawEllipse(cursor,4,4);p.setPen(QPen(Qt::white,1));p.drawEllipse(cursor,4,4);
        }
        if(cursorInside&&!drag&&!eyedropperDragging&&artworkRect().contains(canvasPoint(cursorPoint))){
            p.resetTransform();const QPointF pos=cursorPoint+cursorOffset;const bool brush=cursorTool>=4&&cursorTool<=8;
            p.setBrush(Qt::NoBrush);
            auto outline=[&](const QPainterPath& path){p.setPen(QPen(Qt::white,3));p.drawPath(path);p.setPen(QPen(QColor("#243245"),1));p.drawPath(path);};
            if(brush&&brushCursor){QPainterPath mark;const double radius=std::clamp(cursorSize*scale/2,2.0,2000.0);mark.addEllipse(pos,radius,radius);outline(mark);
                if(brushCursor==2){const int d=qRound(std::clamp(radius*2,8.0,100.0));p.drawPixmap(QRect(qRound(pos.x()-d/2.0),qRound(pos.y()-d/2.0),d,d),cursorIcon.pixmap(d,d));}}
            if(!brush&&otherCursor)p.drawPixmap(QRect(qRound(pos.x()+6),qRound(pos.y()+6),22,22),cursorIcon.pixmap(22,22));
            if(cursorCross){QPainterPath cross;cross.moveTo(pos-QPointF(6,0));cross.lineTo(pos+QPointF(6,0));cross.moveTo(pos-QPointF(0,6));cross.lineTo(pos+QPointF(0,6));outline(cross);}
        }
        if(mirrorView&&mirrorView->isVisible())mirrorView->update();
    }
    void leaveEvent(QEvent* e) override {cursorInside=false;update();QWidget::leaveEvent(e);}
    QPointF canvasPoint(QPointF screen) const {
        if(!doc)return {};
        const double scale=std::max(.001,std::min((width()-40.0)/doc->width,(height()-40.0)/doc->height)*zoom);
        QTransform map;map.translate(width()/2.0+pan.x(),height()/2.0+pan.y());map.rotate(angle);map.scale(scale,scale);
        return map.inverted().map(screen);
    }
    void moveCopyOrigin(QPointF screen){
        if(!doc)return;
        const QPointF local=canvasPoint(screen);
        copyOrigin={std::clamp(.5+local.x()/doc->width,0.0,1.0),std::clamp(.5+local.y()/doc->height,0.0,1.0)};update();
    }
    void wheelEvent(QWheelEvent* e) override {
        const QPointF anchor=canvasPoint(e->position());
        double s=e->angleDelta().y()/120.0*(invert?-1:1);
        if(e->modifiers()&Qt::ShiftModifier){if(allowViewRotation)angle=std::fmod(angle+s*15,360.);}
        else zoom=std::clamp(zoom*std::pow(1.12,s),.1,12.);
        if(doc){QTransform map;map.translate(width()/2.0+pan.x(),height()/2.0+pan.y());map.rotate(angle);map.scale(viewScale(),viewScale());pan+=e->position()-map.map(anchor);}
        update();if(changed)changed();e->accept();
    }
    enum class ViewGesture { None, Pan, Zoom, Rotate, BrushSize };
    bool space=false,zoomKey=false,rotateKey=false,drag=false;
    ViewGesture gesture=ViewGesture::None;QPointF start,gestureAnchor,gestureScreen;
    std::function<void(double)> brushSizeChanged;double initialGestureSize=3;
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Space||e->key()==Qt::Key_Z||e->key()==Qt::Key_R){
            if(e->modifiers()&Qt::ControlModifier){QWidget::keyPressEvent(e);return;}
            if(e->key()==Qt::Key_Space){space=true;setCursor(Qt::OpenHandCursor);}
            if(e->key()==Qt::Key_Z)zoomKey=true;
            if(e->key()==Qt::Key_R)rotateKey=true;
            e->accept();
        }else QWidget::keyPressEvent(e);
    }
    void keyReleaseEvent(QKeyEvent* e) override {
        if(e->isAutoRepeat())return;
        if(e->key()==Qt::Key_Space)space=false;else if(e->key()==Qt::Key_Z)zoomKey=false;else if(e->key()==Qt::Key_R)rotateKey=false;
        else {QWidget::keyReleaseEvent(e);return;}
        if(!drag&&!space)unsetCursor();e->accept();
    }
    void moveViewGesture(QPointF pos){
        const auto delta=pos-start;if(delta.isNull())return;
        if(gesture==ViewGesture::Pan)pan+=delta;
        else if(gesture==ViewGesture::Zoom)zoom=std::clamp(zoom*std::pow(1.012,(delta.x()-delta.y())*(invert?-1:1)),.1,12.);
        else if(gesture==ViewGesture::Rotate&&allowViewRotation){
            const QPointF center(width()/2.0+pan.x(),height()/2.0+pan.y());
            const auto a=start-center,b=pos-center;
            if(QLineF(center,start).length()>2&&QLineF(center,pos).length()>2)angle=std::fmod(angle+(std::atan2(b.y(),b.x())-std::atan2(a.y(),a.x()))*180/3.141592653589793,360.);
        }else if(gesture==ViewGesture::BrushSize&&brushSizeChanged){
            brushSizeChanged(std::clamp(initialGestureSize*std::pow(1.018,pos.x()-gestureScreen.x()),.1,1000.));
        }
        if(doc&&gesture==ViewGesture::Zoom){QTransform map;map.translate(width()/2.0+pan.x(),height()/2.0+pan.y());map.rotate(angle);map.scale(viewScale(),viewScale());pan+=gestureScreen-map.map(gestureAnchor);}
        start=pos;update();if(changed)changed();
    }
    void mousePressEvent(QMouseEvent* e) override {
        setFocus();
        const auto mods=e->modifiers();const bool left=e->button()==Qt::LeftButton;
        gesture=ViewGesture::None;
        if(e->button()==Qt::MiddleButton)gesture=ViewGesture::Pan;
        else if(left&&(zoomKey||(space&&(mods&Qt::AltModifier))))gesture=ViewGesture::Zoom;
        else if(left&&(rotateKey||(space&&(mods&Qt::ShiftModifier))))gesture=ViewGesture::Rotate;
        else if(left&&space)gesture=ViewGesture::Pan;
        else if(left&&cursorTool>=4&&cursorTool<=8&&(mods&Qt::AltModifier)&&(mods&Qt::ControlModifier))gesture=ViewGesture::BrushSize;
        if(gesture!=ViewGesture::None){drag=true;start=gestureScreen=e->position();gestureAnchor=canvasPoint(start);initialGestureSize=cursorSize;setCursor(Qt::ClosedHandCursor);e->accept();}
        else if(selectionLayerActive&&left&&(cursorTool==4||cursorTool==5)&&doc&&artworkRect().contains(canvasPoint(e->position()))){
            selectionPainting=true;selectionLast=maskPoint(canvasPoint(e->position()));paintSelectionStroke(selectionLast);e->accept();
        }
        else if(materialPlacementActive&&e->button()==Qt::LeftButton){beginMaterialDrag(canvasPoint(e->position()));e->accept();}
        else if(e->button()==Qt::LeftButton&&hitRulerHandle(canvasPoint(e->position()),true)){e->accept();}
        else if(colorRangeActive&&e->button()==Qt::LeftButton){
            const auto point=canvasPoint(e->position());if(artworkRect().contains(point)){
                colorPointDrag=colorPointSlot;for(auto it=colorPoints.cbegin();it!=colorPoints.cend();++it)if(QLineF(point,it.value()).length()<12/viewScale()){colorPointDrag=it.key();break;}
                colorPointSlot=colorPointDrag;colorPoints[colorPointDrag]=point;if(colorPointsChanged)colorPointsChanged();update();
            }e->accept();
        }else if(pasteActive&&e->button()==Qt::LeftButton){pasteDragging=true;pasteStart=canvasPoint(e->position());pasteInitial=pasteCenter;e->accept();}
        else if(lassoSelecting&&e->button()==Qt::LeftButton&&doc){lassoDragging=true;lassoPoints.clear();lassoPoints<<canvasPoint(e->position());update();e->accept();}
        else if(wandSelecting&&e->button()==Qt::LeftButton&&doc){if(wandClicked&&artworkRect().contains(canvasPoint(e->position())))wandClicked(canvasPoint(e->position()));e->accept();}
        else if(cursorTool==9&&left&&doc&&!gridAdjust&&!trimActive&&!selectionLayerActive&&bucketMode&&bucketPaint&&artworkRect().contains(canvasPoint(e->position()))){
            const int mode=bucketMode();bucketLast=canvasPoint(e->position());bucketClock.start();
            bucketStrokeActive=true;bucketAreaActive=mode==1||mode==2;bucketPath.clear();
            if(bucketAreaActive){bucketPath<<bucketLast;update();}
            else bucketPaint(bucketLast,{});
            e->accept();
        }
        else if(gridAdjust&&grid&&e->button()==Qt::LeftButton&&QLineF(canvasPoint(e->position()),gridOrigin()).length()<=15/viewScale()){
            gridOriginDragging=true;setCursor(Qt::ClosedHandCursor);e->accept();
        }else if(gridAdjust&&e->button()==Qt::LeftButton){e->accept();}
        else if(trimActive&&e->button()==Qt::LeftButton){beginTrimDrag(canvasPoint(e->position()));e->accept();}
        else if(eyedropperDragging&&e->button()!=eyedropperButton){cancelEyedropper();e->accept();}
        else if((eyedropperActive&&e->button()==Qt::LeftButton)||(brushQuickEyedropper&&quickEyedropperEnabled&&e->button()==Qt::RightButton)){
            beginEyedropper(e->position(),e->button());e->accept();
        }else if(brushQuickEyedropper&&e->button()==Qt::LeftButton&&(e->modifiers()&Qt::AltModifier)&&(e->modifiers()&Qt::ShiftModifier)){
            beginEyedropper(e->position(),e->button(),true);e->accept();
        }else if(brushQuickEyedropper&&quickEyedropperEnabled&&e->button()==Qt::LeftButton&&doc&&artworkRect().contains(canvasPoint(e->position()))){
            eyedropperPress=e->position();eyedropperHold.start();
            if(rasterBegin&&!selectionLayerActive){rasterPending=true;rasterPress=canvasPoint(e->position());e->accept();}
        }
        else if(left&&doc&&!selectionLayerActive&&!copyGuide&&rasterBegin&&(cursorTool==4||cursorTool==5||cursorTool==8)&&artworkRect().contains(canvasPoint(e->position()))){
            rasterPointer=rasterBegin(canvasPoint(e->position()));e->accept();
        }
        else if(textEditing&&doc&&e->button()==Qt::LeftButton){
            const QPointF point=canvasPoint(e->position());bool hit=false;
            if(auto* text=activeText()){
                const auto g=textDraftGeometry(*text);const QPointF local=textTransform(*text).inverted().map(point);const qreal d=5/(viewScale()*text->scale);
                const QPointF rotationHandle(g.bounds.right(),g.bounds.top()-d*3);
                if(QLineF(local,rotationHandle).length()<=d*2){textDragMode=3;hit=true;}
                else if(QLineF(local,g.bounds.bottomRight()).length()<=d*2){textDragMode=2;hit=true;}
            }
            if(!hit){
                for(int i=int(textDrafts.size())-1;i>=0;--i){
                    const auto& t=textDrafts[i];const QPointF local=textTransform(t).inverted().map(point);
                    const auto g=textDraftGeometry(t);const qreal pad=8/(viewScale()*t.scale);
                    if(g.bounds.adjusted(-pad,-pad,pad,pad).contains(local)){
                        const bool changed=selectedText!=i;selectedText=i;textDragMode=1;hit=true;
                        if(changed&&textSelected)textSelected(i);textDragMode=1;break;
                    }
                }
            }
            if(hit&&activeText()){
                textDragStart=point;textInitialCenter=activeText()->center;textInitialScale=activeText()->scale;textInitialRotation=activeText()->rotation;
                setFocus();setCursor(textDragMode==2?Qt::SizeFDiagCursor:Qt::ClosedHandCursor);update();
            }else if(QRectF(-doc->width/2.0,-doc->height/2.0,doc->width,doc->height).contains(point)&&textEmptyClicked)textEmptyClicked(point);
            e->accept();
        }else if(frameEditing&&doc&&e->button()==Qt::LeftButton&&frameMode==0){
            if(frameAddRequested&&QRectF(-doc->width/2.0,-doc->height/2.0,doc->width,doc->height).contains(canvasPoint(e->position())))frameAddRequested();
            e->accept();
        }else if(frameEditing&&doc&&e->button()==Qt::LeftButton&&frameMode!=0){
            frameStart=frameEnd=canvasPoint(e->position());frameDragging=true;frameHandle=frameVertex=-1;
            if(frameMode==2)for(int i:frameSelected){
                if(i<0||i>=frameDrafts.size())continue;
                for(int j=0;j<frameDrafts[i].vertices.size();++j)if(QLineF(frameStart,frameDrafts[i].vertices[j]).length()<10/viewScale()){
                    frameHandle=i;frameVertex=j;break;
                }
                if(frameHandle>=0)break;
            }
            update();e->accept();
        }else if(copyGuide&&doc&&e->button()==Qt::LeftButton){
            const QPointF center((copyOrigin.x()-.5)*doc->width,(copyOrigin.y()-.5)*doc->height);
            const double scale=std::max(.001,std::min((width()-40.0)/doc->width,(height()-40.0)/doc->height)*zoom);
            if(QLineF(canvasPoint(e->position()),center).length()<=std::max(copyDiameter/2,14/scale)){
                copyDragging=true;setCursor(Qt::ClosedHandCursor);e->accept();
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        cursorPoint=e->position();cursorInside=true;if(!drag&&!eyedropperDragging&&!space&&e->buttons()==Qt::NoButton){if(!showNativePointer)setCursor(Qt::BlankCursor);else unsetCursor();}if(brushCursor||otherCursor||cursorCross)update();
        if(eyedropperHold.isActive()&&QLineF(eyedropperPress,e->position()).length()>6)eyedropperHold.stop();
        if(eyedropperDragging){updateEyedropper(e->position());e->accept();return;}
        if(rasterPending&&QLineF(eyedropperPress,e->position()).length()>6)startPendingRaster();
        if(rasterPointer&&rasterMove){rasterMove(canvasPoint(e->position()));e->accept();return;}
        if(drag){moveViewGesture(e->position());e->accept();}
        else if(selectionPainting){paintSelectionStroke(maskPoint(canvasPoint(e->position())));e->accept();}
        else if(bucketStrokeActive){
            const auto point=canvasPoint(e->position());
            if(bucketAreaActive){
                if(bucketPath.isEmpty()||QLineF(bucketPath.last(),point).length()>=1/viewScale()){bucketPath<<point;update();}
            }else if(bucketContinuous&&bucketContinuous()&&bucketPaint&&artworkRect().contains(point)&&
                     bucketClock.elapsed()>=60&&QLineF(bucketLast,point).length()>=4/viewScale()){
                bucketLast=point;bucketClock.restart();bucketPaint(point,{});
            }
            e->accept();
        }
        else if(materialDrag>=0){moveMaterialDrag(canvasPoint(e->position()));e->accept();}
        else if(rulerHandle>=0){moveRulerHandle(canvasPoint(e->position()));e->accept();}
        else if(colorRangeActive&&colorPointDrag>=0){const auto point=canvasPoint(e->position());if(artworkRect().contains(point)){colorPoints[colorPointDrag]=point;if(colorPointsChanged)colorPointsChanged();update();}}
        else if(pasteActive&&pasteDragging){pasteCenter=pasteInitial+canvasPoint(e->position())-pasteStart;update();}
        else if(lassoDragging){const auto point=canvasPoint(e->position());if(QLineF(lassoPoints.last(),point).length()>1/viewScale())lassoPoints<<point;update();}
        else if(gridOriginDragging){moveGridOrigin(canvasPoint(e->position()));}
        else if(trimActive&&trimDrag>=0){moveTrimDrag(canvasPoint(e->position()));}
        else if(textEditing&&textDragMode&&activeText()){
            const QPointF point=canvasPoint(e->position());
            if(textDragMode==1)activeText()->center=textInitialCenter+point-textDragStart;
            else if(textDragMode==2){const double initial=std::max(1.0,QLineF(textInitialCenter,textDragStart).length());activeText()->scale=std::clamp(textInitialScale*QLineF(textInitialCenter,point).length()/initial,.05,50.0);}
            else if(textDragMode==3){const QPointF a=textDragStart-textInitialCenter,b=point-textInitialCenter;activeText()->rotation=textInitialRotation+(std::atan2(b.y(),b.x())-std::atan2(a.y(),a.x()))*180/3.141592653589793;}
            update();
        }else if(frameEditing&&frameDragging&&doc){
            frameEnd=canvasPoint(e->position());
            if(frameHandle>=0&&frameHandle<frameDrafts.size()&&frameVertex>=0&&frameVertex<frameDrafts[frameHandle].vertices.size()){
                const QPointF clamped(std::clamp(frameEnd.x(),-doc->width/2.0,doc->width/2.0),std::clamp(frameEnd.y(),-doc->height/2.0,doc->height/2.0));
                auto polygon=frameDrafts[frameHandle].vertices;polygon[frameVertex]=clamped;
                // Keep the preview polygon convex, so future cuts remain well-defined.
                bool convex=true;int sign=0;
                for(int j=0;j<polygon.size();++j){const auto u=polygon[(j+1)%polygon.size()]-polygon[j],v=polygon[(j+2)%polygon.size()]-polygon[(j+1)%polygon.size()];const qreal cross=u.x()*v.y()-u.y()*v.x();if(std::abs(cross)<.001)continue;const int next=cross>0?1:-1;if(sign&&sign!=next)convex=false;sign=next;}
                if(convex&&frameArea(polygon)>1)frameDrafts[frameHandle].vertices=polygon;
            }
            update();
        }else if(copyDragging&&copyGuide)moveCopyOrigin(e->position());
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {if(textEditing&&activeText()&&e->button()==Qt::LeftButton){if(textSelected)textSelected(selectedText);e->accept();}else QWidget::mouseDoubleClickEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e) override {
        eyedropperHold.stop();
        if(drag){moveViewGesture(e->position());drag=false;gesture=ViewGesture::None;if(space)setCursor(Qt::OpenHandCursor);else unsetCursor();e->accept();return;}
        if(e->button()==Qt::LeftButton&&(rasterPointer||rasterPending)){
            startPendingRaster();
            if(rasterPointer&&rasterEnd)rasterEnd(canvasPoint(e->position()));
            rasterPointer=false;rasterGuideKind=0;rasterGuide.clear();update();e->accept();return;
        }
        if(bucketStrokeActive&&e->button()==Qt::LeftButton){
            if(bucketAreaActive&&bucketPaint){
                const auto point=canvasPoint(e->position());bucketPath<<point;
                if(bucketPath.size()>=3)bucketPaint(bucketPath.first(),bucketPath);
            }
            cancelBucketGesture();if(bucketFinished)bucketFinished();e->accept();return;
        }
        if(selectionPainting&&e->button()==Qt::LeftButton){
            selectionPainting=false;
            if(cursorTool==5&&!selectionMask.isNull()){
                bool any=false;for(int y=0;y<selectionMask.height()&&!any;++y){const auto* pixels=reinterpret_cast<const QRgb*>(selectionMask.constScanLine(y));for(int x=0;x<selectionMask.width();++x)if(qAlpha(pixels[x])){any=true;break;}}
                if(!any)removeSelection();
            }
            e->accept();return;
        }
        if(materialDrag>=0&&e->button()==Qt::LeftButton){moveMaterialDrag(canvasPoint(e->position()));materialDrag=-1;if(materialDragFinished)materialDragFinished();unsetCursor();e->accept();return;}
        if(rulerHandle>=0&&e->button()==Qt::LeftButton){moveRulerHandle(canvasPoint(e->position()));rulerHandle=-1;unsetCursor();e->accept();return;}
        if(colorRangeActive&&colorPointDrag>=0){colorPointDrag=-1;e->accept();return;}
        if(pasteActive&&pasteDragging){pasteDragging=false;e->accept();return;}
        if(lassoDragging&&e->button()==Qt::LeftButton){lassoPoints<<canvasPoint(e->position());finishLasso();e->accept();return;}
        if(gridOriginDragging&&e->button()==Qt::LeftButton){moveGridOrigin(canvasPoint(e->position()));gridOriginDragging=false;unsetCursor();e->accept();return;}
        if(trimActive&&trimDrag>=0&&e->button()==Qt::LeftButton){moveTrimDrag(canvasPoint(e->position()));trimDrag=-1;unsetCursor();e->accept();return;}
        if(eyedropperDragging&&e->button()==eyedropperButton){finishEyedropper(e->position());e->accept();return;}
        if(frameEditing&&frameDragging&&e->button()==Qt::LeftButton){
            frameEnd=canvasPoint(e->position());frameDragging=false;
            if(frameHandle<0){if(frameMode==1)splitPreviewFrames(frameStart,frameEnd);else if(frameMode==2)selectPreviewFrames(frameStart,frameEnd);}
            frameHandle=frameVertex=-1;update();
        }
        drag=false;copyDragging=false;textDragMode=0;if(space)setCursor(Qt::OpenHandCursor);else unsetCursor();
    }
    void focusOutEvent(QFocusEvent* e) override {cancelRasterPointer();materialDrag=-1;rulerHandle=-1;cancelEyedropper();colorPointDrag=-1;pasteDragging=false;lassoDragging=false;lassoPoints.clear();gridOriginDragging=false;trimDrag=-1;space=zoomKey=rotateKey=false;drag=false;gesture=ViewGesture::None;selectionPainting=false;copyDragging=false;textDragMode=0;frameDragging=false;frameHandle=frameVertex=-1;unsetCursor();QWidget::focusOutEvent(e);}
};

class CurveEditor final:public QWidget {
    QVariantList points=linear();int selected=-1;
    QRectF plot()const{return QRectF(rect()).adjusted(18,12,-12,-18);}
    QPointF screen(const QVariant& v)const{auto p=v.toList();auto r=plot();return {r.left()+p[0].toDouble()*r.width(),r.bottom()-p[1].toDouble()*r.height()};}
    QPointF normalized(QPointF p)const{auto r=plot();return {std::clamp((p.x()-r.left())/r.width(),0.0,1.0),std::clamp((r.bottom()-p.y())/r.height(),0.0,1.0)};}
public:
    static QVariantList linear(){return {QVariant(QVariantList{0.0,0.0}),QVariant(QVariantList{1.0,1.0})};}
    std::function<void(QVariantList)> changed;
    CurveEditor(){setMinimumHeight(120);setMaximumHeight(170);setToolTip("Arraste os pontos. Clique duas vezes para adicionar.");}
    void setPoints(QVariantList p){if(p.size()>=2&&p.size()<=21){bool valid=true;double prev=-1;for(const auto& v:p){auto a=v.toList();if(a.size()!=2||a[0].toDouble()<=prev||a[0].toDouble()>1||a[1].toDouble()<0||a[1].toDouble()>1){valid=false;break;}prev=a[0].toDouble();}if(valid)points=p;}update();}
protected:
    void paintEvent(QPaintEvent*)override{QPainter p(this);p.setRenderHint(QPainter::Antialiasing);auto r=plot();p.fillRect(r,QColor("#192637"));p.setPen(QColor("#46576d"));for(int i=0;i<=4;++i){qreal x=r.left()+r.width()*i/4,y=r.top()+r.height()*i/4;p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));}QPolygonF path;for(auto v:points)path<<screen(v);p.setPen(QPen(QColor("#b2c5d7"),2));p.drawPolyline(path);p.setBrush(Qt::white);for(auto x:path)p.drawEllipse(x,4,4);}
    void mousePressEvent(QMouseEvent* e)override{selected=-1;for(int i=0;i<points.size();++i)if(QLineF(screen(points[i]),e->position()).length()<12){selected=i;break;}if(e->button()==Qt::RightButton&&selected>0&&selected<points.size()-1){points.removeAt(selected);selected=-1;update();if(changed)changed(points);}}
    void mouseMoveEvent(QMouseEvent* e)override{if(selected<0||!(e->buttons()&Qt::LeftButton))return;auto p=normalized(e->position());double x=selected==0?0:selected==points.size()-1?1:std::clamp(p.x(),points[selected-1].toList()[0].toDouble()+.001,points[selected+1].toList()[0].toDouble()-.001);points[selected]=QVariant(QVariantList{x,p.y()});update();}
    void mouseReleaseEvent(QMouseEvent*)override{if(selected>=0&&changed)changed(points);selected=-1;}
    void mouseDoubleClickEvent(QMouseEvent* e)override{if(points.size()>=21)return;auto p=normalized(e->position());for(int i=1;i<points.size();++i){double a=points[i-1].toList()[0].toDouble(),b=points[i].toList()[0].toDouble();if(p.x()>a+.002&&p.x()<b-.002){points.insert(i,QVariant(QVariantList{p.x(),p.y()}));update();if(changed)changed(points);break;}}}
};

class TipPatternEditor final:public QWidget {
    QImage image=QImage(128,128,QImage::Format_ARGB32_Premultiplied);QPointF last;bool drawing=false;
    QPointF pos(QPointF p)const{return {p.x()*128/std::max(1,width()),p.y()*128/std::max(1,height())};}
    void stroke(QPointF p){QPainter painter(&image);painter.setRenderHint(QPainter::Antialiasing);painter.setCompositionMode(erase?QPainter::CompositionMode_DestinationOut:QPainter::CompositionMode_SourceOver);painter.setPen(QPen(Qt::black,thickness,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));painter.drawLine(last,p);last=p;update();}
public:
    int thickness=12;bool erase=false;
    TipPatternEditor(){image.fill(Qt::transparent);setFixedSize(256,256);setCursor(Qt::CrossCursor);}
    QImage pattern()const{return image;}
    void setPattern(const QImage& source){image=source.isNull()?QImage(128,128,QImage::Format_ARGB32_Premultiplied):source.scaled(128,128,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);if(source.isNull())image.fill(Qt::transparent);update();}
protected:
    void paintEvent(QPaintEvent*)override{QPainter p(this);for(int y=0;y<height();y+=16)for(int x=0;x<width();x+=16)p.fillRect(x,y,16,16,(x/16+y/16)%2?QColor("#d4dbe2"):QColor("#f7f8fa"));p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawImage(rect(),image);}
    void mousePressEvent(QMouseEvent* e)override{if(e->button()!=Qt::LeftButton)return;drawing=true;last=pos(e->position());stroke(last+QPointF(.01,.01));}
    void mouseMoveEvent(QMouseEvent* e)override{if(drawing)stroke(pos(e->position()));}
    void mouseReleaseEvent(QMouseEvent*)override{drawing=false;}
};

struct AnimationCel {
    paint::Document doc;QImage source,preview,selection;QMap<int,QImage> rasters;
    int previewLayer=1,colorMode=0;
    QVector<TextDraft> text;
    QVector<FrameDraft> panels;
    QVector<MaterialPlacement> materials;
    RulerState rulers;
    ViewDraft view;
};
// Compare only editable content. Pan, zoom, selected object and ruler guides are UI state.
bool sameCel(const AnimationCel& a,const AnimationCel& b){
    auto x=a.doc,y=b.doc;x.restore();y.restore();
    if(std::tie(x.width,x.height,x.background)!=std::tie(y.width,y.height,y.background)||x.layers.size()!=y.layers.size()||
       a.previewLayer!=b.previewLayer||a.colorMode!=b.colorMode||a.source.cacheKey()!=b.source.cacheKey()||
       a.selection.cacheKey()!=b.selection.cacheKey()||a.text.size()!=b.text.size()||a.panels.size()!=b.panels.size()||a.materials.size()!=b.materials.size())return false;
    if(a.rasters.size()!=b.rasters.size())return false;
    for(auto it=a.rasters.cbegin();it!=a.rasters.cend();++it)if(b.rasters.value(it.key()).cacheKey()!=it.value().cacheKey())return false;
    for(size_t i=0;i<x.layers.size();++i){const auto& l=x.layers[i];const auto& m=y.layers[i];
        if(std::tie(l.id,l.name,l.visible,l.clip,l.alpha,l.locked,l.opacity,l.blend,l.kind)!=std::tie(m.id,m.name,m.visible,m.clip,m.alpha,m.locked,m.opacity,m.blend,m.kind))return false;}
    for(int i=0;i<a.text.size();++i){const auto& l=a.text[i];const auto& m=b.text[i];
        if(std::tie(l.id,l.content,l.family,l.fontStyle,l.size,l.alignment,l.letterSpacing,l.rowSpacing,l.outlineWidth,l.marginX,l.marginY,l.backgroundOpacity,l.vertical,l.color,l.outline,l.background,l.center,l.scale,l.rotation,l.canvasAffine)!=
           std::tie(m.id,m.content,m.family,m.fontStyle,m.size,m.alignment,m.letterSpacing,m.rowSpacing,m.outlineWidth,m.marginX,m.marginY,m.backgroundOpacity,m.vertical,m.color,m.outline,m.background,m.center,m.scale,m.rotation,m.canvasAffine))return false;}
    for(int i=0;i<a.panels.size();++i){const auto& l=a.panels[i];const auto& m=b.panels[i];if(std::tie(l.vertices,l.border,l.fill,l.thickness,l.fillOpacity)!=std::tie(m.vertices,m.border,m.fill,m.thickness,m.fillOpacity))return false;}
    for(int i=0;i<a.materials.size();++i){const auto& l=a.materials[i];const auto& m=b.materials[i];
        if(l.image.cacheKey()!=m.image.cacheKey()||std::tie(l.itemId,l.name,l.center,l.scale,l.angle,l.mode,l.meshX,l.meshY,l.layerId,l.opacity,l.repeat,l.smooth,l.allowScale,l.allowRotate,l.visible,l.points)!=
           std::tie(m.itemId,m.name,m.center,m.scale,m.angle,m.mode,m.meshX,m.meshY,m.layerId,m.opacity,m.repeat,m.smooth,m.allowScale,m.allowRotate,m.visible,m.points))return false;}
    return true;
}
struct AnimationProject {
    using Track=paint::Timeline<AnimationCel>;
    Track timeline;
    std::vector<Track> extraTracks;
    paint::VideoAudio audio;
    bool video=false;int activeDrawing=0;
    int onionMode=3,onionCount=1,firstOpacity=35,lastOpacity=50;
    QColor pastColor="#ef7979",futureColor="#75b7e7";
    QVector<QColor> pastColors,futureColors;
    int drawingCount()const{return 1+int(extraTracks.size());}
    Track& drawing(int index){return index==0?timeline:extraTracks.at(index-1);}
    const Track& drawing(int index)const{return index==0?timeline:extraTracks.at(index-1);}
    Track& active(){return drawing(activeDrawing);}
    const Track& active()const{return drawing(activeDrawing);}
    int duration()const{int n=paint::durationTicks(timeline);if(video){for(const auto& t:extraTracks)n=std::max(n,paint::durationTicks(t));n=std::max(n,audio.end());}return n;}
    QColor ghostColor(bool past,int distance)const{const auto& colors=past?pastColors:futureColors;return distance<=colors.size()&&colors[distance-1].isValid()?colors[distance-1]:past?pastColor:futureColor;}
};
struct EditSnapshot {
    AnimationCel cel;AnimationProject animation;bool animated=false;
};
bool sameEdit(const EditSnapshot& a,const EditSnapshot& b){
    if(a.animated!=b.animated)return false;
    if(!a.animated)return sameCel(a.cel,b.cel);
    const auto& x=a.animation;const auto& y=b.animation;
    if(x.video!=y.video||x.drawingCount()!=y.drawingCount()||!(x.audio==y.audio))return false;
    for(int i=0;i<x.drawingCount();++i){const auto& t=x.drawing(i);const auto& u=y.drawing(i);
        if(t.fps!=u.fps||t.playback!=u.playback||t.frames.size()!=u.frames.size())return false;
        for(size_t j=0;j<t.frames.size();++j)if(t.frames[j].duration!=u.frames[j].duration||!sameCel(t.frames[j].cel,u.frames[j].cel))return false;
    }return true;
}
class GalleryList final:public QListWidget {
    QTimer hold;QPoint origin;bool held=false;
public:
    std::function<void(QPoint)> longPress;
    GalleryList(){hold.setSingleShot(true);connect(&hold,&QTimer::timeout,this,[this]{if(!itemAt(origin)||!longPress)return;held=true;longPress(origin);});}
protected:
    void mousePressEvent(QMouseEvent* e)override{held=false;origin=e->position().toPoint();QListWidget::mousePressEvent(e);if(e->button()==Qt::LeftButton&&itemAt(origin))hold.start(550);}
    void mouseMoveEvent(QMouseEvent* e)override{if((e->position().toPoint()-origin).manhattanLength()>QApplication::startDragDistance())hold.stop();QListWidget::mouseMoveEvent(e);}
    void mouseReleaseEvent(QMouseEvent* e)override{hold.stop();if(held){held=false;e->accept();return;}QListWidget::mouseReleaseEvent(e);}
};
class AnimationStrip final:public QListWidget {
public:
    std::function<void(int,int)> reorder;
    bool pressedSelected=false;
protected:
    void mousePressEvent(QMouseEvent* e)override{pressedSelected=e->button()==Qt::LeftButton&&currentRow()>=0&&indexAt(e->position().toPoint()).row()==currentRow();QListWidget::mousePressEvent(e);}
    void startDrag(Qt::DropActions)override{
        pressedSelected=false;if(currentRow()<0)return;
        QDrag drag(this);auto* mime=new QMimeData;mime->setData("application/x-paint-animation-frame",QByteArray::number(currentRow()));drag.setMimeData(mime);
        if(auto* item=currentItem())drag.setPixmap(item->icon().pixmap(70,48));drag.exec(Qt::MoveAction);
    }
    void dragEnterEvent(QDragEnterEvent* event)override{if(event->source()==this&&event->mimeData()->hasFormat("application/x-paint-animation-frame"))event->acceptProposedAction();else event->ignore();}
    void dragMoveEvent(QDragMoveEvent* event)override{if(event->source()==this)event->acceptProposedAction();else event->ignore();}
    void dropEvent(QDropEvent* event)override{
        if(event->source()!=this||!reorder){event->ignore();return;}
        const int from=currentRow();int to=indexAt(event->position().toPoint()).row();
        if(to<0)to=count()-1;
        if(from>=0&&to>=0&&from!=to)reorder(from,to);
        event->setDropAction(Qt::MoveAction);event->accept();
    }
};
class MainWindow : public QMainWindow {
    paint::Gallery gallery; paint::Document document;
    QMap<int,AnimationProject> animations;
    QTimer historyTimer;int historyArt=0;bool historyRestoring=false;
    std::vector<EditSnapshot> undoHistory,redoHistory;EditSnapshot historyCurrent;
    QToolButton *undoDock=nullptr,*redoDock=nullptr;
    EditSnapshot snapshot(){
        EditSnapshot result;result.animated=animations.contains(currentArtwork);
        if(result.animated){result.animation=animations[currentArtwork];auto& t=result.animation.active();t.frames[t.selected].cel=liveCel(false);for(int i=0;i<result.animation.drawingCount();++i)for(auto& f:result.animation.drawing(i).frames)f.cel.preview=QImage();}
        else result.cel=liveCel(false);
        if(result.animated){for(int i=0;i<result.animation.drawingCount();++i)for(auto& f:result.animation.drawing(i).frames)f.cel.doc.restore();}else result.cel.doc.restore();
        return result;
    }
    qint64 editBytes(const EditSnapshot& state,QSet<qint64>& keys)const{
        qint64 bytes=0;auto include=[&](const QImage& img){if(!img.isNull()&&!keys.contains(img.cacheKey())){keys.insert(img.cacheKey());bytes+=img.sizeInBytes();}};
        auto cel=[&](const AnimationCel& c){include(c.source);include(c.selection);for(const auto& pixels:c.rasters)include(pixels);for(const auto& m:c.materials)include(m.image);};
        if(state.animated){for(int i=0;i<state.animation.drawingCount();++i)for(const auto& f:state.animation.drawing(i).frames)cel(f.cel);}else cel(state.cel);return bytes;
    }
    void updateHistoryButtons(){if(undoDock)undoDock->setEnabled(!undoHistory.empty());if(redoDock)redoDock->setEnabled(!redoHistory.empty());}
    void resetHistory(){
        historyTimer.stop();historyArt=currentArtwork;undoHistory.clear();redoHistory.clear();historyCurrent=snapshot();updateHistoryButtons();
    }
    void commitHistory(){
        if(rasterAction>=0||historyRestoring||!historyArt||historyArt!=currentArtwork||!pages||pages->currentWidget()!=editor||animationPlaying)return;
        auto now=snapshot();
        if(!sameEdit(historyCurrent,now)){
            undoHistory.push_back(std::move(historyCurrent));redoHistory.clear();historyCurrent=std::move(now);
            if(historyCurrent.animated){rememberCurrentArtwork();refreshAnimationStrip();}
            QSet<qint64> keys;qint64 bytes=editBytes(historyCurrent,keys);
            size_t retained=0;for(auto it=undoHistory.rbegin();it!=undoHistory.rend();++it){bytes+=editBytes(*it,keys);if(bytes>256ll*1024*1024||retained>=32)break;++retained;}
            if(undoHistory.size()>retained)undoHistory.erase(undoHistory.begin(),undoHistory.end()-retained);
        }else historyCurrent=std::move(now);
        updateHistoryButtons();
    }
    void stepHistory(bool redo){
        if(animationPlaying)return;canvas->cancelRasterPointer();historyTimer.stop();commitHistory();
        auto& from=redo?redoHistory:undoHistory;auto& to=redo?undoHistory:redoHistory;
        if(from.empty())return;
        const bool layersOpen=activePanel=="Camadas",selectionWasActive=canvas->selectionLayerActive;closePanel();historyRestoring=true;
        to.push_back(std::move(historyCurrent));auto state=std::move(from.back());from.pop_back();
        if(state.animated){
            // Onion settings, like the view, are not content history.
            const auto old=animations[currentArtwork];state.animation.onionMode=old.onionMode;state.animation.onionCount=old.onionCount;state.animation.firstOpacity=old.firstOpacity;state.animation.lastOpacity=old.lastOpacity;state.animation.pastColor=old.pastColor;state.animation.futureColor=old.futureColor;state.animation.pastColors=old.pastColors;state.animation.futureColors=old.futureColors;
            animations[currentArtwork]=std::move(state.animation);videoTick=state.animated&&animations[currentArtwork].video?paint::frameStart(animations[currentArtwork].active(),animations[currentArtwork].active().selected):0;videoLane=animations[currentArtwork].activeDrawing;videoClip=animations[currentArtwork].active().selected;applyAnimationCel();
        }else{
            auto& cel=state.cel;document=cel.doc;canvas->doc=&document;canvas->sourceImage=cel.source;canvas->rasterLayers=cel.rasters;canvas->previewLayerId=cel.previewLayer;canvas->colorMode=cel.colorMode;canvas->refreshColorPreview();
            canvas->textDrafts=cel.text;canvas->selectedText=-1;canvas->frameDrafts=cel.panels;canvas->frameSelected.clear();canvas->materialLayers=cel.materials;canvas->setSelection(cel.selection);setSelectionLayer(false);optionValues["frames.mode"]=canvas->frameDrafts.isEmpty()?0:1;canvas->frameMode=optionValues["frames.mode"].toInt();
            gallery.get(currentArtwork).width=document.width;gallery.get(currentArtwork).height=document.height;optionValues.remove("canvas.width");optionValues.remove("canvas.height");updateLayers();refreshReference();
        }
        if(selectionWasActive)setSelectionLayer(true);rememberCurrentArtwork();historyCurrent=snapshot();historyRestoring=false;
        if(layersOpen)layersPanel(true);updateHistoryButtons();if(undoMessage)notice(redo?"Refazer":"Desfazer");galleryAutosave.start();
    }
    QWidget* animationBar=nullptr;AnimationStrip* animationStrip=nullptr;
    QPushButton *animationPlay=nullptr,*animationAdd=nullptr,*animationSettings=nullptr,*animationMore=nullptr;
    QLabel* animationSummary=nullptr;
    QTimer animationTimer;QElapsedTimer animationClock;qint64 animationTicks=0;bool animationPlaying=false;int animationCursor=0,animationDirection=1;
    QMap<int,QImage> playbackCache;
    VideoStrip* videoStrip=nullptr;
    int videoTick=0,videoLane=0,videoClip=0,videoHeight=208,videoStartTick=0;
    paint::AudioPreview audioPreview;
    bool videoAudioClock=false;QPointer<QWidget> playbackStopTarget;

    QMap<int,QImage> importedImages,artworkPreviews;
    QMap<int,paint::Document> documentsByArt;QMap<int,int> previewLayersByArt;QMap<int,QMap<int,QImage>> rastersByArt;
    QMap<int,int> canvasColorModes,canvasDpi;
    QVector<MaterialCategory> materialCategories;
    QVector<MaterialItem> materialCatalog;
    QSet<QString> materialFavorites;
    QStringList materialHistory;
    int nextMaterialId=1,materialTab=0;QString materialCategoryId,materialQuery;
    QMap<int,QVector<MaterialPlacement>> materialsByArt;QMap<int,RulerState> rulerDraftsByArt;QMap<int,ViewDraft> viewDrafts;QMap<int,QImage> selectionsByArt;QImage selectionClipboard;QPointF selectionClipboardCenter;QSizeF selectionClipboardPhysicalSize;
    Canvas* referenceCanvas=nullptr;paint::Document referenceDocument;
    QVector<QImage> referenceImages;int referenceIndex=0;bool referenceImageMode=false,referenceWanted=false;
    QPushButton *referenceModeButton=nullptr,*referenceImportButton=nullptr,*referencePrev=nullptr,*referenceNext=nullptr,*referenceMenu=nullptr;
    QLabel* referenceCount=nullptr;
    QMap<int,QVector<FrameDraft>> frameDraftsByArt;
    QMap<int,QVector<TextDraft>> textDraftsByArt;int nextTextId=1;
    QPointer<QDialog> creationDialog;
    QStackedWidget* pages=nullptr; QWidget *home=nullptr,*galleryPage=nullptr,*editor=nullptr;
    QListWidget* artworks=nullptr; QLabel *galleryTitle=nullptr,*empty=nullptr;
    QStackedWidget* galleryBody=nullptr;
    bool selecting=false,galleryReady=false,galleryStorageBlocked=false; int currentArtwork=0;
    QTimer galleryAutosave,editorAutosave;
    QDockWidget *dock=nullptr,*referenceDock=nullptr; QString activePanel;
    Canvas* canvas=nullptr; QLabel *layerCount=nullptr;
    QWidget *rail=nullptr,*editorMiddle=nullptr; QHBoxLayout* middleLayout=nullptr; QVBoxLayout* railLayout=nullptr;
    QButtonGroup* toolGroup=nullptr;
    QToolButton *colorDock=nullptr,*quickToggle=nullptr,*brushDock=nullptr,*hideDock=nullptr,*layersDock=nullptr,*shapeQuick=nullptr;
    QWidget *quickTools=nullptr,*sizeControls=nullptr,*bottomDock=nullptr,*toolContext=nullptr;
    bool barsHidden=false;
    bool filterMode=false,filterReferenceVisible=false,filterStatusVisible=false;
    QWidget *filterCatalog=nullptr,*filterControls=nullptr;
    QMap<QString,QVariant> filterPreviousOptions;
    int lastQuickTool=4;
    QDoubleSpinBox* sizeBox=nullptr; QSpinBox* opacityBox=nullptr;
    QPointer<NumericEntryPopup> numericPopup;
    int lastNonFilterTool=4;
    int activeTool=4,brushIndex=0,brushSize=30,opacity=100,toolPosition=0,columns=3;
    bool showTips=true,undoMessage=true,quickEyedropper=true,contentsLayerSelection=true;
    // Separate persistent interface preferences from session drawing state.
    QVariantMap preferences;QMap<QString,QShortcut*> editableShortcuts;
    const QVariantMap preferenceDefaults={
        {"labels",true},{"reference",false},{"smoothNew",true},{"eyedropperMs",550},{"wheelRotation",true},
        {"importSuggest",false},{"layerHeight",47},{"leftGrip",false},{"wholeThumb",false},{"workspace","#dce2ea"},{"windowColor",0},
        {"brushCursor",0},{"otherCursor",0},{"crosshair",false},{"nativeCursor",true},{"offsetX",0},{"offsetY",0},
        {"pressure",true},{"pressureCurve",QVariantList{QVariant(QVariantList{0.0,0.0}),QVariant(QVariantList{1.0,1.0})}},
        {"saveWand",true},{"saveBucket",true},{"saveFade",true},{"saveShape",true},{"saveSelection",true},{"saveFilter",true},{"selectNewLayer",true}
    };
    QVariant pref(const QString& key) const {return preferences.value(key,preferenceDefaults.value(key));}
    bool prefOn(const QString& key) const{return pref(key).toBool();}
    QPushButton* eyedropperLayerTarget=nullptr;int eyedropperTargetId=0;
    QColor currentColor=Qt::black,previousColor=Qt::black;
    QVector<QColor> swatches=defaultSwatches(),colorHistory;int colorComponentMode=0;bool colorTestMode=false;
    QVector<int> customBrushes,customErasers,customSmudges,customBlurs;
    bool customBrushActive=false,customEraserActive=false,customSmudgeActive=false,customBlurActive=false;
    int eraserIndex=0,smudgeIndex=0,blurIndex=0;
    QStringList brushes={"Caneta suave","Caneta dura","Caneta com sangramento","Marcador suave","Marcador duro","Marcador desvanecido","Aerógrafo normal","Aerógrafo triangular","Aerógrafo trapézio 20%","Aerógrafo trapézio 40%","Lápis nº 2","Aquarela opaca"};
    LayerWindow* layerWindow=nullptr;
    LayerWindow* optionWindow=nullptr;
    std::function<void()> refreshLayerPanel;
    bool layerPlaced=false;
    void notice(const QString& msg){statusBar()->showMessage(msg,4500);}
    void connectButton(QAbstractButton* b,std::function<void()> fn){connect(b,&QAbstractButton::clicked,this,[this,fn]{fn();if(historyArt&&pages&&pages->currentWidget()==editor&&!historyRestoring)historyTimer.start(0);});}
    void closePanel(bool keepFilterOptions=false){
        if(numericPopup&&numericPopup->isVisible())numericPopup->close();
        if(canvas){canvas->frameCreationPreviewActive=false;canvas->update();}
        if(canvas&&canvas->materialPlacementActive)canvas->clearMaterialPlacement();
        if(canvas&&(canvas->selectionDraftActive||canvas->colorRangeActive||canvas->pasteActive))canvas->closeSelectionDraft();
        if(canvas&&canvas->gridAdjust){canvas->gridAdjust=false;canvas->gridOriginDragging=false;canvas->gridOriginChanged={};canvas->update();}
        if(canvas&&canvas->trimActive){canvas->trimActive=false;canvas->trimDrag=-1;canvas->trimChanged={};canvas->update();}
        if(activePanel=="Conta-gotas"){canvas->cancelEyedropper();if(eyedropperLayerTarget)eyedropperLayerTarget->hide();}
        dock->hide();if(layerWindow)layerWindow->hide();if(optionWindow)optionWindow->hide();activePanel.clear();
        if(filterMode){
            filterMode=false;updateAnimationVisibility();canvas->rulersSuppressed=false;canvas->update();canvas->lassoSelecting=activeTool==2;canvas->wandSelecting=activeTool==1;canvas->brushQuickEyedropper=activeTool==4;canvas->eyedropperActive=activeTool==13;
            if(!keepFilterOptions){
                for(auto it=optionValues.begin();it!=optionValues.end();){
                    if(it.key().startsWith("filter."))it=optionValues.erase(it);else ++it;
                }
                for(auto it=filterPreviousOptions.cbegin();it!=filterPreviousOptions.cend();++it)optionValues[it.key()]=it.value();
            }
            filterPreviousOptions.clear();
            if(filterCatalog){filterCatalog->hide();filterCatalog->deleteLater();filterCatalog=nullptr;}
            if(filterControls){filterControls->hide();filterControls->deleteLater();filterControls=nullptr;}
            quickTools->setVisible(!barsHidden);sizeControls->setVisible(!barsHidden);
            rail->setVisible(!barsHidden&&toolPosition!=2);bottomDock->show();
            setReferenceVisible(filterReferenceVisible);statusBar()->setVisible(filterStatusVisible);
            placeEditorOverlays();selectTool(lastNonFilterTool);canvas->setFocus();
        }
        if(canvas&&bottomDock)rebuildToolContext();
        if(pages&&pages->currentWidget()==editor&&canvas&&!QApplication::activeModalWidget())canvas->setFocus(Qt::OtherFocusReason);
    }
    // Scope the keypad's next-field action to the current panel/dialog, not hidden widgets.
    QWidget* numericScope(QAbstractSpinBox* spin)const{
        for(auto* w=spin->parentWidget();w;w=w->parentWidget()){
            if(w==sizeControls||w==toolContext||w==layerWindow||w==optionWindow||w==filterControls||
               w==animationBar||qobject_cast<QDialog*>(w))return w;
            if(w->isWindow())return w;
        }
        return spin->window();
    }
    static QAbstractSpinBox* numericField(QWidget* target){
        if(auto* spin=qobject_cast<QAbstractSpinBox*>(target))return spin;
        if(qobject_cast<QLineEdit*>(target))return qobject_cast<QAbstractSpinBox*>(target->parentWidget());
        return nullptr;
    }
    static bool textInput(QWidget* target){
        return target&&(qobject_cast<QLineEdit*>(target)||qobject_cast<QTextEdit*>(target)||
                        qobject_cast<QPlainTextEdit*>(target)||qobject_cast<QAbstractSpinBox*>(target));
    }
    bool openNumericField(QWidget* target,QMouseEvent* e){
        auto* spin=numericField(target);
        if(!spin||spin->isReadOnly()||!spin->isEnabled()||!spin->isVisible()||
           (!qobject_cast<QSpinBox*>(spin)&&!qobject_cast<QDoubleSpinBox*>(spin)))return false;
        // Native up/down arrows retain their step action.
        if(target==spin&&spin->buttonSymbols()!=QAbstractSpinBox::NoButtons){
            QStyleOptionSpinBox opt;opt.initFrom(spin);opt.frame=spin->hasFrame();
            opt.buttonSymbols=spin->buttonSymbols();opt.subControls=QStyle::SC_All;
            const auto part=spin->style()->hitTestComplexControl(QStyle::CC_SpinBox,&opt,e->position().toPoint(),spin);
            if(part==QStyle::SC_SpinBoxUp||part==QStyle::SC_SpinBoxDown)return false;
        }
        if(layerWindow&&layerWindow->isVisible()&&!layerWindow->isAncestorOf(spin))closePanel();
        if(numericPopup&&numericPopup->isVisible())numericPopup->close();
        numericPopup=new NumericEntryPopup(spin,numericScope(spin));e->accept();return true;
    }
    bool eventFilter(QObject* watched,QEvent* e) override {
        auto* target=qobject_cast<QWidget*>(watched);
        const bool press=e->type()==QEvent::MouseButtonPress||e->type()==QEvent::MouseButtonDblClick||e->type()==QEvent::TabletPress;
        // Snapshot after an input transaction, never repeatedly during a drag.
        if(target&&historyArt==currentArtwork&&pages&&pages->currentWidget()==editor&&!historyRestoring){
            if(press&&historyTimer.isActive()){historyTimer.stop();commitHistory();}
            if(e->type()==QEvent::MouseButtonRelease||e->type()==QEvent::TabletRelease||e->type()==QEvent::KeyRelease||e->type()==QEvent::Wheel||e->type()==QEvent::Shortcut)historyTimer.start(0);
        }
        // A popup is modal to pointer input only. Dismiss without replaying the press on the drawing.
        if(numericPopup&&numericPopup->isVisible()&&target&&target!=numericPopup.data()&&!numericPopup->isAncestorOf(target)&&press){
            numericPopup->setAttribute(Qt::WA_NoMouseReplay);numericPopup->close();e->accept();return true;
        }
        if(e->type()==QEvent::ShortcutOverride&&textInput(target)){
            // Do not let a global drawing shortcut steal typed text, numeric entry, or copy/paste.
            if(static_cast<QKeyEvent*>(e)->key()!=Qt::Key_Escape||(numericPopup&&numericPopup->isVisible())){e->accept();return true;}
        }
        if(e->type()==QEvent::MouseButtonPress&&target&&static_cast<QMouseEvent*>(e)->button()==Qt::LeftButton&&
           !QApplication::activePopupWidget()&&openNumericField(target,static_cast<QMouseEvent*>(e)))return true;
        if(playbackStopTarget&&target==playbackStopTarget&&(e->type()==QEvent::MouseButtonRelease||e->type()==QEvent::TabletRelease)){playbackStopTarget.clear();e->accept();return true;}
        if(animationPlaying&&target&&(target==canvas||target==animationStrip||animationStrip->isAncestorOf(target)||target==videoStrip)){
            if(press){playbackStopTarget=target;stopAnimation();e->accept();return true;}
            if(e->type()==QEvent::MouseMove||e->type()==QEvent::TabletMove||e->type()==QEvent::Wheel){e->accept();return true;}
        }
        if(!animationPlaying&&watched==canvas&&press&&pages&&pages->currentWidget()==editor){
            auto* a=currentAnimation();if(a&&a->video&&paint::frameAt(a->active(),videoTick)<0){notice("Selecione um clipe de desenho para editar.");e->accept();return true;}
        }
        if(watched==galleryPage&&e->type()==QEvent::DragEnter){auto* drag=static_cast<QDragEnterEvent*>(e);if(drag->mimeData()->hasUrls()){drag->acceptProposedAction();return true;}}
        if(watched==galleryPage&&e->type()==QEvent::Drop){auto* drop=static_cast<QDropEvent*>(e);if(drop->mimeData()->hasUrls()){int imported=0;for(const auto& url:drop->mimeData()->urls())if(url.isLocalFile()){const auto path=url.toLocalFile();if(path.endsWith(".paintproj",Qt::CaseInsensitive)?importProject(path):importImageFile(path))++imported;}notice(QString("%1 arquivo(s) importado(s).").arg(imported));drop->acceptProposedAction();return true;}}

        if(watched==canvas&&(e->type()==QEvent::MouseButtonPress||e->type()==QEvent::TabletPress)&&eyedropperLayerTarget)eyedropperLayerTarget->hide();
        if(activePanel!="Posicionar material"&&activePanel!="Transformar"&&activePanel!="Balde"&&activePanel!="Caneta especial"&&activePanel!="Vetor"&&activePanel!="Texto"&&activePanel!="Divisor de quadros"&&activePanel!="Conta-gotas"&&activePanel!="Laço"&&activePanel!="Varinha mágica"&&!(canvas&&(canvas->trimActive||canvas->gridAdjust||canvas->colorRangeActive||canvas->pasteActive))&&optionWindow&&optionWindow->isVisible()&&watched==canvas&&
           (e->type()==QEvent::MouseButtonPress||e->type()==QEvent::TabletPress)&&
           !QApplication::activePopupWidget()&&!QApplication::activeModalWidget()){
            const bool rulerHandle=activePanel=="Régua"&&e->type()==QEvent::MouseButtonPress&&canvas->hitRulerHandle(canvas->canvasPoint(static_cast<QMouseEvent*>(e)->position()),false);
            if(rulerHandle)return QMainWindow::eventFilter(watched,e);
            const bool quickSample=e->type()==QEvent::MouseButtonPress&&activeTool==4&&quickEyedropper&&static_cast<QMouseEvent*>(e)->button()==Qt::RightButton;
            closePanel();canvas->setFocus();if(!quickSample){e->accept();return true;}
        }
        if(layerWindow&&layerWindow->isVisible()&&
           (e->type()==QEvent::MouseButtonPress||e->type()==QEvent::TabletPress)&&
           !QApplication::activePopupWidget()&&!QApplication::activeModalWidget()){
            auto* target=qobject_cast<QWidget*>(watched);
            if(target&&target!=layerWindow&&!layerWindow->isAncestorOf(target)&&
               target!=layersDock&&(!layersDock||!layersDock->isAncestorOf(target))){
                closePanel();
                // First click on the drawing area dismisses the panel instead of drawing.
                if(target==canvas){canvas->setFocus();e->accept();return true;}
            }
        }
        return QMainWindow::eventFilter(watched,e);
    }
    void showPage(QWidget* p){closePanel();if(canvas)canvas->cancelEyedropper();if(eyedropperLayerTarget)eyedropperLayerTarget->hide();setReferenceVisible(false);pages->setCurrentWidget(p);}
    void openGallery(){if(pages->currentWidget()==editor){canvas->cancelRasterPointer();stopAnimation();commitHistory();historyArt=0;historyTimer.stop();undoHistory.clear();redoHistory.clear();historyCurrent={};closePanel();rememberCurrentArtwork();}showPage(galleryPage);refreshGallery();}
    void menuAt(QAbstractButton* b,QMenu& m){m.exec(b->mapToGlobal(QPoint(0,b->height())));}
    bool importImageFile(const QString& path){
        QImageReader reader(path);reader.setAutoTransform(true);
        const QSize size=reader.size();
        if(!size.isValid()||size.width()>16384||size.height()>16384||
           qint64(size.width())*size.height()>64000000)return false;
        QImage image=reader.read();
        if(image.isNull()||image.width()>16384||image.height()>16384)return false;
        QString name=QFileInfo(path).completeBaseName().trimmed().left(100);
        if(name.isEmpty())name="Sem título";
        const int id=gallery.add(name.toStdWString(),false,image.width(),image.height());
        importedImages.insert(id,image);refreshGallery();if(prefOn("importSuggest"))notice("Imagem importada. Abra-a e use Efeitos e filtros para ajustar.");return true;
    }
    void importImage(){
        const QString path=QFileDialog::getOpenFileName(this,"Importar arquivo",{},
            "Imagens e projetos (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff *.gif *.paintproj);;Todos os arquivos (*)");
        if(!path.isEmpty()&&!(path.endsWith(".paintproj",Qt::CaseInsensitive)?importProject(path):importImageFile(path)))
            QMessageBox::warning(this,"Importar arquivo","Não foi possível abrir esta imagem ou ela excede o limite de tamanho.");
    }
    void newFolder(){
        bool ok;QString s=QInputDialog::getText(this,"Nova pasta","Nome",QLineEdit::Normal,"Nova pasta",&ok);
        if(!ok)return;try{gallery.add(s.trimmed().toStdWString(),true);refreshGallery();}catch(...){notice("Nome inválido.");}
    }
    QIcon thumbnail(const paint::Item& item) {
        QPixmap pm(148,148);pm.fill(Qt::transparent);
        QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        if(item.folder){
            p.fillRect(QRectF(6,7,140,140),QColor(23,35,54,16));
            p.setPen(QPen(QColor("#aebdce"),1));p.setBrush(QColor("#d8e1ec"));
            p.drawRect(QRectF(4,4,140,140));
        }else{
            const double scale=std::min(140.0/item.width,140.0/item.height);
            const QRectF r((148-item.width*scale)/2,(148-item.height*scale)/2,item.width*scale,item.height*scale);
            p.fillRect(r.translated(2,3),QColor(23,35,54,20));
            p.fillRect(r,Qt::white);
            const auto image=artworkPreviews.value(item.id,importedImages.value(item.id));if(!image.isNull()){p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawImage(r,image);}
            p.setPen(QPen(QColor("#c4ced9"),1));p.setBrush(Qt::NoBrush);p.drawRect(r);
            if(animations.contains(item.id)){p.setPen(Qt::NoPen);p.setBrush(QColor("#30435b"));p.drawRoundedRect(QRectF(115,114,28,28),5,5);p.setBrush(Qt::white);QPolygonF triangle;triangle<<QPointF(125,120)<<QPointF(125,136)<<QPointF(137,128);p.drawPolygon(triangle);}
        }
        return QIcon(pm);
    }
    void refreshGallery(){
        QSignalBlocker blockSignals(artworks);
        artworks->clear();int count=0;
        for(const auto& a:gallery.items){
            if(a.parent!=gallery.current||gallery.trashed(a.id))continue;++count;
            auto* item=new QListWidgetItem(thumbnail(a),QString::fromStdWString(a.name),artworks);
            item->setData(Qt::UserRole,a.id);item->setToolTip(QString::fromStdWString(a.name));
            item->setSizeHint({166,174});
            item->setSelected(gallery.selected.count(a.id));
        }
        galleryTitle->setText(gallery.current?QString::fromStdWString(gallery.get(gallery.current).name):"A minha galeria");
        galleryBody->setCurrentIndex(count?0:1);if(galleryReady&&persistentSession())galleryAutosave.start();
    }
    void setGallerySelection(bool enabled){
        selecting=enabled;gallery.selected.clear();
        artworks->setSelectionMode(enabled?QAbstractItemView::MultiSelection:QAbstractItemView::NoSelection);
        refreshGallery();
    }
    void renameGalleryItem(int id){
        if(!id)return;
        bool ok;auto name=QInputDialog::getText(this,"Renomear","Nome",QLineEdit::Normal,QString::fromStdWString(gallery.get(id).name),&ok).trimmed();
        if(ok&&!name.isEmpty()&&name.size()<=100){gallery.get(id).name=name.toStdWString();refreshGallery();}
    }
    void galleryContextMenu(const QPoint& pos){
        auto* item=artworks->itemAt(pos);
        const int id=item?item->data(Qt::UserRole).toInt():0;
        QMenu m;
        if(selecting){
            m.addAction("Concluir seleção",this,[this]{setGallerySelection(false);});
        }else{
            if(id)m.addAction("Renomear",this,[this,id]{renameGalleryItem(id);});
            else if(gallery.current)m.addAction("Renomear pasta",this,[this]{renameGalleryItem(gallery.current);});
            m.addAction("Selecionar itens",this,[this,id]{setGallerySelection(true);if(id){gallery.selected.insert(id);refreshGallery();}});
        }
        m.addAction("Lixeira",this,[this]{trashDialog();});
        if(id&&!selecting&&!gallery.get(id).folder){
            m.addAction("Visualizar obra",this,[this,id]{artworkDetails(id);});
            m.addAction("Duplicar obra",this,[this,id]{duplicateArtwork(id);refreshGallery();});
            m.addAction("Exportar projeto",this,[this,id]{exportProject(id);});
        }
        if(id&&!selecting){
            m.addAction("Mover para antes",this,[this,id]{gallery.reorder(id,-1);refreshGallery();});
            m.addAction("Mover para depois",this,[this,id]{gallery.reorder(id,1);refreshGallery();});
        }
        if((selecting&&!gallery.selected.empty())||(!selecting&&id)){
            const auto removing=selecting?gallery.selected:std::set<int>{id};
            m.addAction("Mover para lixeira",this,[this,removing]{if(QMessageBox::question(this,"Lixeira","Mover os itens selecionados para a lixeira?")!=QMessageBox::Yes)return;for(int x:removing)gallery.remove(x);setGallerySelection(false);});
            auto* dest=m.addMenu("Mover para pasta");
            const auto ids=selecting?gallery.selected:std::set<int>{id};
            auto addDest=[&](int target,QString name){
                bool valid=true;
                for(int p=target;p;p=gallery.get(p).parent)if(ids.count(p))valid=false;
                auto* action=dest->addAction(name,this,[this,ids,target]{
                    gallery.selected=ids;
                    if(gallery.move(target))setGallerySelection(false);
                    else notice("Destino inválido.");
                });
                action->setEnabled(valid);
            };
            addDest(0,"A minha galeria");
            for(const auto& a:gallery.items)if(a.folder&&!gallery.trashed(a.id))addDest(a.id,QString::fromStdWString(a.name));
        }
        m.exec(artworks->viewport()->mapToGlobal(pos));
    }
    // Native shell project: editable preview objects and layer metadata, not a PSD renderer.
    static QString imageData(const QImage& image){
        if(image.isNull())return {};QByteArray bytes;QBuffer b(&bytes);b.open(QIODevice::WriteOnly);if(!image.save(&b,"PNG"))return {};return QString::fromLatin1(bytes.toBase64());
    }
    static QImage readImageData(const QJsonValue& value){
        auto data=QByteArray::fromBase64(value.toString().toLatin1());if(data.isEmpty())return {};
        QBuffer b(&data);b.open(QIODevice::ReadOnly);QImageReader reader(&b,"png");auto size=reader.size();
        if(!size.isValid()||size.width()>16384||size.height()>16384||qint64(size.width())*size.height()>64000000)return {};return reader.read();
    }
    static QJsonArray pointData(QPointF p){return {p.x(),p.y()};}
    static QPointF readPoint(const QJsonValue& v){auto a=v.toArray();if(a.size()!=2)return {};return {a[0].toDouble(),a[1].toDouble()};}
    AnimationCel blankCel(int w,int h,int background=0){
        AnimationCel cel;cel.doc.width=w;cel.doc.height=h;cel.doc.background=background;cel.previewLayer=cel.doc.add();cel.view.smooth=prefOn("smoothNew");return cel;
    }
    AnimationCel storedCel(int id){
        const auto& item=gallery.get(id);AnimationCel cel;
        cel.doc=documentsByArt.value(id);if(cel.doc.layers.empty())cel=blankCel(item.width,item.height);
        cel.previewLayer=previewLayersByArt.value(id,cel.doc.active);cel.colorMode=canvasColorModes.value(id);
        cel.source=importedImages.value(id);cel.rasters=rastersByArt.value(id);cel.preview=artworkPreviews.value(id);cel.selection=selectionsByArt.value(id);
        cel.text=textDraftsByArt.value(id);cel.panels=frameDraftsByArt.value(id);cel.materials=materialsByArt.value(id);
        cel.rulers=rulerDraftsByArt.value(id);cel.view=viewDrafts.value(id,cel.view);return cel;
    }
    void storeCel(int id,const AnimationCel& cel){
        documentsByArt[id]=cel.doc;previewLayersByArt[id]=cel.previewLayer;canvasColorModes[id]=cel.colorMode;
        importedImages[id]=cel.source;rastersByArt[id]=cel.rasters;artworkPreviews[id]=cel.preview;selectionsByArt[id]=cel.selection;
        textDraftsByArt[id]=cel.text;frameDraftsByArt[id]=cel.panels;materialsByArt[id]=cel.materials;
        rulerDraftsByArt[id]=cel.rulers;viewDrafts[id]=cel.view;
        auto& item=gallery.get(id);item.width=cel.doc.width;item.height=cel.doc.height;
    }
    AnimationCel liveCel(bool renderPreview=true){
        AnimationCel cel;cel.doc=document;cel.previewLayer=canvas->previewLayerId;cel.colorMode=canvas->colorMode;cel.source=canvas->sourceImage;cel.rasters=canvas->rasterLayers;
        cel.selection=canvas->selectionMask;cel.text=canvas->textDrafts;cel.panels=canvas->frameDrafts;cel.materials=canvas->materialLayers;
        cel.rulers=canvas->rulers;cel.view=canvas->viewDraft();
        if(!renderPreview)return cel;
        const double factor=std::min(1.0,256.0/std::max(document.width,document.height));
        cel.preview=renderArtwork(QSize(std::max(1,qRound(document.width*factor)),std::max(1,qRound(document.height*factor))),true);return cel;
    }
    QJsonArray drawingData(const AnimationProject::Track& track,const QString& name){
        QJsonArray frames;for(const auto& frame:track.frames)frames.append(QJsonObject{{"duration",frame.duration},{"cel",celData(frame.cel,name)}});return frames;
    }
    QJsonArray colorData(const QVector<QColor>& colors){QJsonArray result;for(const auto& c:colors)result.append(c.name());return result;}
    QJsonObject projectData(int id){
        const auto name=QString::fromStdWString(gallery.get(id).name);
        if(!animations.contains(id))return celData(storedCel(id),name);
        const auto& project=animations[id];const auto& t=project.timeline;
        if(t.frames.empty())return celData(storedCel(id),name);
        QJsonObject result{{"format","PaintInterface-animation-1"},{"name",name},{"width",t.frames.front().cel.doc.width},{"height",t.frames.front().cel.doc.height},
            {"fps",t.fps},{"playback",int(t.playback)},{"selected",t.selected},{"onionMode",project.onionMode},{"onionCount",project.onionCount},
            {"firstOpacity",project.firstOpacity},{"lastOpacity",project.lastOpacity},{"pastColor",project.pastColor.name()},{"futureColor",project.futureColor.name()},
            {"pastColors",colorData(project.pastColors)},{"futureColors",colorData(project.futureColors)},{"timeline",drawingData(t,name)}};
        if(project.video){
            QJsonArray tracks,audio;
            for(const auto& track:project.extraTracks)tracks.append(QJsonObject{{"selected",track.selected},{"frames",drawingData(track,name)}});
            for(const auto& track:project.audio.tracks){
                QJsonArray clips;for(const auto& c:track.clips)clips.append(QJsonObject{{"file",QString::fromStdString(c.file)},{"start",c.start},{"length",c.length},{"offset",c.offset},{"sourceLength",c.sourceLength},{"volume",c.volume},{"loop",c.loop}});
                audio.append(QJsonObject{{"name",QString::fromStdString(track.name)},{"volume",track.volume},{"mute",track.mute},{"clips",clips}});
            }
            result["format"]="PaintInterface-animation-2";result["video"]=true;result["activeDrawing"]=project.activeDrawing;result["drawingTracks"]=tracks;result["audioTracks"]=audio;result["masterVolume"]=project.audio.volume;
        }
        return result;
    }
    bool loadProjectData(int id,const QJsonObject& o){
        const auto format=o.value("format").toString();const bool video=format=="PaintInterface-animation-2";
        if(format!="PaintInterface-animation-1"&&!video){
            AnimationCel cel;if(!readCelData(o,cel))return false;storeCel(id,cel);return true;
        }
        AnimationProject project;project.video=video;auto& t=project.timeline;
        const int w=o.value("width").toInt(),h=o.value("height").toInt();
        if(w<1||h<1||w>4096||h>4096||qint64(w)*h>16000000)return false;
        t.setFps(video?60:o.value("fps").toInt(12));t.playback=paint::PlaybackMode(std::clamp(o.value("playback").toInt(),0,2));if(video&&t.playback==paint::PlaybackMode::PingPong)t.playback=paint::PlaybackMode::Loop;
        project.onionMode=std::clamp(o.value("onionMode").toInt(3),0,3);project.onionCount=std::clamp(o.value("onionCount").toInt(1),1,5);
        project.firstOpacity=std::clamp(o.value("firstOpacity").toInt(35),0,100);project.lastOpacity=std::clamp(o.value("lastOpacity").toInt(50),0,100);
        const QColor past(o.value("pastColor").toString()),future(o.value("futureColor").toString());if(past.isValid())project.pastColor=past;if(future.isValid())project.futureColor=future;
        auto readColors=[&](QString key,QVector<QColor>& colors,QColor fallback){for(auto v:o.value(key).toArray()){if(colors.size()>=5)break;QColor c(v.toString());colors.append(c.isValid()?c:fallback);}};
        readColors("pastColors",project.pastColors,project.pastColor);readColors("futureColors",project.futureColors,project.futureColor);
        qint64 decodedBytes=0;constexpr qint64 maxDecoded=512ll*1024*1024;
        auto readTrack=[&](AnimationProject::Track& track,const QJsonArray& frames,int selected){
            if(frames.isEmpty()||frames.size()>AnimationProject::Track::maxFrames)return false;int total=0;
            for(auto value:frames){const auto f=value.toObject();AnimationCel cel;if(!readCelData(f.value("cel").toObject(),cel)||cel.doc.width!=w||cel.doc.height!=h)return false;
                decodedBytes+=animationCelBytes(cel);if(decodedBytes>maxDecoded)return false;
                const int duration=f.value("duration").toInt(1);if(duration<1||duration>(video?paint::videoLimit:AnimationProject::Track::maxDuration))return false;
                total+=duration;if(video&&total>paint::videoLimit)return false;
                if(!track.insert(std::move(cel)))return false;track.frames.back().duration=duration;
            }
            track.selected=std::clamp(selected,0,int(track.frames.size())-1);return true;
        };
        if(!readTrack(t,o.value("timeline").toArray(),o.value("selected").toInt()))return false;
        if(video){
            const auto tracks=o.value("drawingTracks").toArray();if(tracks.size()>=paint::maxVideoTracks)return false;
            for(auto value:tracks){auto v=value.toObject();AnimationProject::Track track;track.fps=60;if(!readTrack(track,v.value("frames").toArray(),v.value("selected").toInt()))return false;project.extraTracks.push_back(std::move(track));}
            project.activeDrawing=std::clamp(o.value("activeDrawing").toInt(),0,project.drawingCount()-1);
            project.audio.volume=std::clamp(o.value("masterVolume").toInt(100),0,100);
            const auto tracksAudio=o.value("audioTracks").toArray();if(tracksAudio.size()>paint::maxVideoTracks)return false;
            for(auto value:tracksAudio){auto v=value.toObject();if(!project.audio.addTrack(v.value("name").toString().left(100).toStdString()))return false;auto& track=project.audio.tracks.back();track.volume=std::clamp(v.value("volume").toInt(100),0,100);track.mute=v.value("mute").toBool();
                int lane=int(project.audio.tracks.size())-1;
                for(auto clip:v.value("clips").toArray()){auto c=clip.toObject();paint::AudioClip item{c.value("file").toString().left(4096).toStdString(),c.value("start").toInt(-1),c.value("length").toInt(0),c.value("offset").toInt(-1),c.value("sourceLength").toInt(0),c.value("volume").toInt(100),c.value("loop").toBool()};
                    if(project.audio.clipCount()>=paint::maxAudioClips||!project.audio.fits(lane,item))return false;track.clips.push_back(std::move(item));}
            }
        }
        animations[id]=std::move(project);auto& active=animations[id].active();storeCel(id,active.frames[active.selected].cel);return true;
    }
    QJsonObject celData(AnimationCel cel,const QString& name){
        auto d=cel.doc;d.restore();
        QJsonArray layers,text,frames,materials,rasters;
        for(auto it=cel.rasters.cbegin();it!=cel.rasters.cend();++it)if(!it.value().isNull())rasters.append(QJsonObject{{"id",it.key()},{"image",imageData(it.value())}});
        for(auto x:d.layers)layers.append(QJsonObject{{"id",x.id},{"name",QString::fromStdWString(x.name)},{"visible",x.visible},{"clip",x.clip},{"alpha",x.alpha},{"locked",x.locked},{"opacity",x.opacity},{"blend",x.blend},{"kind",x.kind}});
        for(auto t:cel.text)text.append(QJsonObject{{"id",t.id},{"content",t.content},{"font",t.family},{"style",t.fontStyle},{"size",t.size},{"alignment",t.alignment},{"letterSpacing",t.letterSpacing},{"rowSpacing",t.rowSpacing},{"outlineWidth",t.outlineWidth},{"marginX",t.marginX},{"marginY",t.marginY},{"backgroundOpacity",t.backgroundOpacity},{"vertical",t.vertical},{"color",t.color.name(QColor::HexArgb)},{"outline",t.outline.name(QColor::HexArgb)},{"background",t.background.name(QColor::HexArgb)},{"center",pointData(t.center)},{"scale",t.scale},{"rotation",t.rotation},{"affine",QJsonArray{t.canvasAffine.m11(),t.canvasAffine.m12(),t.canvasAffine.m21(),t.canvasAffine.m22(),t.canvasAffine.dx(),t.canvasAffine.dy()}}});
        for(auto f:cel.panels){QJsonArray points;for(auto v:f.vertices)points.append(pointData(v));frames.append(QJsonObject{{"points",points},{"border",f.border.name(QColor::HexArgb)},{"fill",f.fill.name(QColor::HexArgb)},{"thickness",f.thickness},{"fillOpacity",f.fillOpacity}});}
        for(auto m:cel.materials){QJsonArray points;for(auto p:m.points)points.append(pointData(p));materials.append(QJsonObject{{"id",m.itemId},{"name",m.name},{"image",imageData(m.image)},{"center",pointData(m.center)},{"scale",m.scale},{"angle",m.angle},{"mode",m.mode},{"meshX",m.meshX},{"meshY",m.meshY},{"layer",m.layerId},{"opacity",m.opacity},{"repeat",m.repeat},{"smooth",m.smooth},{"allowScale",m.allowScale},{"allowRotate",m.allowRotate},{"visible",m.visible},{"points",points}});}
        return {{"format",cel.rasters.isEmpty()?"PaintInterface-project-1":"PaintInterface-project-2"},{"name",name},{"width",d.width},{"height",d.height},{"background",d.background},{"active",d.active},{"previewLayer",cel.previewLayer},{"colorMode",cel.colorMode},{"source",imageData(cel.source)},{"rasters",rasters},{"preview",imageData(cel.preview)},{"selection",imageData(cel.selection)},{"layers",layers},{"text",text},{"frames",frames},{"materials",materials}};
    }
    bool readCelData(const QJsonObject& o,AnimationCel& cel){
        if(o.value("format").toString()!="PaintInterface-project-1"&&o.value("format").toString()!="PaintInterface-project-2")return false;
        int w=o.value("width").toInt(),h=o.value("height").toInt();if(w<1||h<1||w>16384||h>16384)return false;
        auto layers=o.value("layers").toArray();if(layers.isEmpty()||layers.size()>2048)return false;
        paint::Document d;d.width=w;d.height=h;d.background=std::clamp(o.value("background").toInt(),0,2);std::set<int> ids;
        for(auto v:layers){auto x=v.toObject();int lid=x.value("id").toInt();if(lid<=0||lid>10000000||!ids.insert(lid).second)return false;paint::Layer l{lid,x.value("name").toString().left(100).toStdWString()};l.visible=x.value("visible").toBool(true);l.clip=x.value("clip").toBool();l.alpha=x.value("alpha").toBool();l.locked=x.value("locked").toBool();l.opacity=std::clamp(x.value("opacity").toInt(100),0,100);l.blend=std::clamp(x.value("blend").toInt(),0,int(blendModes.size())-1);l.kind=std::clamp(x.value("kind").toInt(),0,int(paint::TextLayer));d.layers.push_back(l);d.next=std::max(d.next,lid+1);}
        d.active=o.value("active").toInt();if(!ids.count(d.active))d.active=d.layers.back().id;
        cel.doc=d;
        int preview=o.value("previewLayer").toInt(d.active);cel.previewLayer=ids.count(preview)?preview:d.active;cel.colorMode=std::clamp(o.value("colorMode").toInt(),0,2);
        auto image=readImageData(o.value("source"));if(!o.value("source").toString().isEmpty()&&image.isNull())return false;cel.source=image;auto thumb=readImageData(o.value("preview"));cel.preview=thumb;auto mask=readImageData(o.value("selection"));cel.selection=mask;
        cel.rasters.clear();qint64 rasterBytes=cel.source.sizeInBytes();
        if(o.contains("rasters")&&!o.value("rasters").isArray())return false;
        for(const auto& v:o.value("rasters").toArray()){
            const auto entry=v.toObject();const int id=entry.value("id").toInt();
            if(!ids.count(id)||id==cel.previewLayer||cel.rasters.contains(id)||d.get(id).kind!=paint::RasterLayer)return false;
            auto pixels=readImageData(entry.value("image"));if(pixels.isNull())return false;
            rasterBytes+=pixels.sizeInBytes();if(rasterBytes>512ll*1024*1024)return false;cel.rasters.insert(id,pixels);
        }
        int count=0;
        for(auto v:o.value("text").toArray()){if(++count>2048)break;auto x=v.toObject();TextDraft t;t.id=nextTextId++;t.content=x.value("content").toString().left(100000);t.family=x.value("font").toString("Segoe UI");t.fontStyle=x.value("style").toString("Regular");t.size=std::clamp(x.value("size").toInt(24),1,2000);t.alignment=std::clamp(x.value("alignment").toInt(),0,2);t.letterSpacing=x.value("letterSpacing").toInt();t.rowSpacing=x.value("rowSpacing").toInt();t.outlineWidth=std::clamp(x.value("outlineWidth").toInt(),0,200);t.marginX=x.value("marginX").toInt();t.marginY=x.value("marginY").toInt();t.backgroundOpacity=std::clamp(x.value("backgroundOpacity").toInt(),0,100);t.vertical=x.value("vertical").toBool();t.color=QColor(x.value("color").toString("#000000"));t.outline=QColor(x.value("outline").toString("#ffffff"));t.background=QColor(x.value("background").toString("#ffffff"));t.center=readPoint(x.value("center"));t.scale=std::clamp(x.value("scale").toDouble(1),.01,100.0);t.rotation=x.value("rotation").toDouble();auto m=x.value("affine").toArray();if(m.size()==6)t.canvasAffine=QTransform(m[0].toDouble(),m[1].toDouble(),m[2].toDouble(),m[3].toDouble(),m[4].toDouble(),m[5].toDouble());cel.text.append(t);}
        count=0;for(auto v:o.value("frames").toArray()){if(++count>2048)break;auto x=v.toObject();FrameDraft f;for(auto point:x.value("points").toArray()){if(f.vertices.size()>=256)break;f.vertices<<readPoint(point);}if(f.vertices.size()<3)continue;f.border=QColor(x.value("border").toString("#000000"));f.fill=QColor(x.value("fill").toString("#ffffff"));f.thickness=std::clamp(x.value("thickness").toInt(4),0,200);f.fillOpacity=std::clamp(x.value("fillOpacity").toInt(),0,100);cel.panels.append(f);}
        count=0;for(auto v:o.value("materials").toArray()){if(++count>256)break;auto x=v.toObject();MaterialPlacement m;m.itemId=x.value("id").toString();m.name=x.value("name").toString();m.image=readImageData(x.value("image"));if(m.image.isNull())continue;m.center=readPoint(x.value("center"));m.scale=std::clamp(x.value("scale").toDouble(1),.01,100.0);m.angle=x.value("angle").toDouble();m.mode=std::clamp(x.value("mode").toInt(),0,2);m.meshX=std::clamp(x.value("meshX").toInt(4),2,20);m.meshY=std::clamp(x.value("meshY").toInt(4),2,20);m.layerId=x.value("layer").toInt(d.active);if(!ids.count(m.layerId))continue;m.opacity=std::clamp(x.value("opacity").toInt(100),0,100);m.repeat=x.value("repeat").toBool();m.smooth=x.value("smooth").toBool(true);m.allowScale=x.value("allowScale").toBool(true);m.allowRotate=x.value("allowRotate").toBool(true);m.visible=x.value("visible").toBool(true);if(m.mode!=0){for(auto v:x.value("points").toArray()){if(m.points.size()>=441)break;m.points<<readPoint(v);}int expected=m.mode==1?4:(m.meshX+1)*(m.meshY+1);if(m.points.size()!=expected)m.resetPoints();}cel.materials.append(m);}
        return true;
    }
    bool writeJson(const QString& path,const QJsonObject& object){
        QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))return false;auto bytes=QJsonDocument(object).toJson(QJsonDocument::Compact);if(bytes.size()>256ll*1024*1024){file.cancelWriting();return false;}return file.write(bytes)==bytes.size()&&file.commit();
    }
    QJsonObject readJson(const QString& path){
        QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>256ll*1024*1024)return {};QJsonParseError error;auto doc=QJsonDocument::fromJson(file.readAll(),&error);return error.error==QJsonParseError::NoError?doc.object():QJsonObject{};
    }
    void exportProject(int id){
        if(pages->currentWidget()==editor)rememberCurrentArtwork();const auto path=QFileDialog::getSaveFileName(this,"Exportar projeto",QString::fromStdWString(gallery.get(id).name)+".paintproj","Projeto Paint (*.paintproj)");if(path.isEmpty())return;if(!writeJson(path,projectData(id)))QMessageBox::warning(this,"Exportar projeto","Não foi possível salvar o arquivo.");else notice("Projeto editável salvo.");
    }
    bool importProject(const QString& path){
        auto o=readJson(path);int w=o.value("width").toInt(),h=o.value("height").toInt();if(w<1||h<1||w>16384||h>16384)return false;
        auto name=o.value("name").toString("Importado").trimmed().left(100);if(name.isEmpty())name="Importado";
        const int id=gallery.add(name.toStdWString(),false,w,h);if(!loadProjectData(id,o)){gallery.items.pop_back();return false;}refreshGallery();return true;
    }
    QString galleryPath()const{return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/gallery.json";}
    bool persistentSession()const{return !qApp->arguments().contains("--smoke")&&!qApp->arguments().contains("--animation-smoke")&&!qApp->arguments().contains("--interaction-smoke")&&!qApp->arguments().contains("--behavior-smoke")&&!qApp->arguments().contains("--capture");}
    void saveGallery(){
        if(!persistentSession()||!galleryReady||galleryStorageBlocked)return;if(pages->currentWidget()==editor)rememberCurrentArtwork();QJsonArray entries;
        for(const auto& a:gallery.items){QJsonObject item{{"id",a.id},{"parent",a.parent},{"folder",a.folder},{"name",QString::fromStdWString(a.name)},{"trash",bool(gallery.trash.count(a.id))}};if(!a.folder)item["project"]=projectData(a.id);entries.append(item);}
        const auto path=galleryPath();QDir().mkpath(QFileInfo(path).absolutePath());if(!writeJson(path,{{"format","PaintInterface-gallery-1"},{"items",entries}}))notice("Não foi possível salvar a galeria local.");
    }
    void loadGallery(){
        if(!persistentSession()||!QFileInfo::exists(galleryPath()))return;galleryStorageBlocked=true;auto o=readJson(galleryPath());if(o.value("format").toString()!="PaintInterface-gallery-1"){notice("Galeria local inválida. Arquivo preservado.");return;}auto entries=o.value("items").toArray();if(entries.size()>10000)return;
        std::set<int> seen;for(auto v:entries){auto x=v.toObject();int id=x.value("id").toInt(),parent=x.value("parent").toInt();if(id<=0||id>=10000000||parent<0||!seen.insert(id).second)return;}
        // Check the whole parent graph before making it visible, including cycles.
        QMap<int,int> parents;QSet<int> folders;for(auto v:entries){auto x=v.toObject();int id=x.value("id").toInt();parents[id]=x.value("parent").toInt();if(x.value("folder").toBool())folders.insert(id);}
        for(auto it=parents.cbegin();it!=parents.cend();++it){QSet<int> chain;for(int p=it.value();p;p=parents.value(p)){if(!folders.contains(p)||chain.contains(p)||p==it.key())return;chain.insert(p);}}
        for(auto v:entries){auto x=v.toObject();int id=x.value("id").toInt();auto name=x.value("name").toString("Sem título").trimmed().left(100);if(name.isEmpty())name="Sem título";bool folder=x.value("folder").toBool();gallery.items.push_back({id,x.value("parent").toInt(),folder,name.toStdWString(),1000,1000});gallery.next=std::max(gallery.next,id+1);if(x.value("trash").toBool())gallery.trash.insert(id);if(!folder&&!loadProjectData(id,x.value("project").toObject())){gallery.trash.insert(id);notice("Um projeto local está inválido; arquivo original preservado.");return;}}galleryStorageBlocked=false;
    }
    void duplicateArtwork(int id){
        const int copy=gallery.duplicate(id);if(!copy)return;
        auto clone=[&](auto& map){if(map.contains(id))map.insert(copy,map.value(id));};
        clone(importedImages);clone(artworkPreviews);clone(documentsByArt);clone(previewLayersByArt);clone(rastersByArt);clone(canvasColorModes);clone(canvasDpi);clone(materialsByArt);clone(rulerDraftsByArt);clone(viewDrafts);clone(selectionsByArt);clone(frameDraftsByArt);clone(textDraftsByArt);clone(animations);
    }
    void trashDialog(){
        QDialog dialog(this);dialog.setWindowTitle("Lixeira");dialog.resize(440,340);auto* l=col(&dialog,12,8);auto* list=new QListWidget;l->addWidget(list,1);
        auto refresh=[&]{list->clear();for(int id:gallery.trash){const auto& a=gallery.get(id);auto* item=new QListWidgetItem(thumbnail(a),QString::fromStdWString(a.name),list);item->setData(Qt::UserRole,id);}};
        auto* buttons=row();l->addLayout(buttons);auto* restore=button("Restaurar");auto* close=button("Fechar");buttons->addWidget(restore);buttons->addWidget(close);
        connect(restore,&QPushButton::clicked,&dialog,[&]{if(auto* item=list->currentItem()){gallery.recover(item->data(Qt::UserRole).toInt());refresh();refreshGallery();}});
        connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);refresh();dialog.exec();
    }
    void artworkDetails(int id){
        QDialog dialog(this);dialog.setObjectName("artworkDetailsDialog");dialog.setWindowTitle("Informações da obra");dialog.resize(480,470);auto* l=col(&dialog,12,8);
        QVector<int> ids;for(const auto& a:gallery.items)if(!a.folder&&a.parent==gallery.current&&!gallery.trashed(a.id))ids.append(a.id);
        auto* image=new QLabel;image->setAlignment(Qt::AlignCenter);image->setMinimumHeight(240);l->addWidget(image,1);
        auto* name=label("");name->setAlignment(Qt::AlignCenter);l->addWidget(name);auto* info=label("");info->setAlignment(Qt::AlignCenter);l->addWidget(info);
        auto* navigation=row();l->addLayout(navigation);auto* prev=button("Anterior");auto* next=button("Próxima");navigation->addWidget(prev);navigation->addStretch();navigation->addWidget(next);
        auto* actions=row();l->addLayout(actions);auto* edit=button("Editar","paintbrush",true);edit->setObjectName("artworkEdit");auto* exp=button("Exportar","download");auto* close=button("Fechar");actions->addWidget(edit);actions->addWidget(exp);actions->addWidget(close);
        auto refresh=[&]{const auto& a=gallery.get(id);name->setText(QString::fromStdWString(a.name));info->setText(dimensions(a.width,a.height)+(animations.contains(id)?QString(" · %1 · %2 quadros · %3 FPS").arg(animations[id].video?"Vídeo":"Animação").arg(int(animations[id].timeline.frames.size())).arg(animations[id].timeline.fps):" · "+QString::number(documentsByArt.contains(id)?int(documentsByArt.value(id).layers.size()):1)+" camada(s)"));image->setPixmap(thumbnail(a).pixmap(288,288));auto i=ids.indexOf(id);prev->setEnabled(i>0);next->setEnabled(i>=0&&i+1<ids.size());};
        connect(prev,&QPushButton::clicked,&dialog,[&]{id=ids.value(ids.indexOf(id)-1,id);refresh();});connect(next,&QPushButton::clicked,&dialog,[&]{id=ids.value(ids.indexOf(id)+1,id);refresh();});
        connect(edit,&QPushButton::clicked,&dialog,[&]{dialog.accept();openDocument(id);});connect(exp,&QPushButton::clicked,&dialog,[&]{dialog.accept();openDocument(id);if(animations.contains(id))exportAnimation();else exportImagePanel();});connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
        auto* previousKey=new QShortcut(QKeySequence(Qt::Key_Left),&dialog);connect(previousKey,&QShortcut::activated,prev,&QPushButton::click);
        auto* nextKey=new QShortcut(QKeySequence(Qt::Key_Right),&dialog);connect(nextKey,&QShortcut::activated,next,&QPushButton::click);
        edit->setDefault(true);refresh();dialog.exec();
    }
    void buildHome(){
        home=block("home");auto* l=col(home,36,12);l->addStretch(2);
        auto* brand=label("Paint <span style='color:#ff806c'>Interface</span>","brand");brand->setAlignment(Qt::AlignCenter);l->addWidget(brand);
        auto* subtitle=label("Seu estúdio de desenho","homeSubtitle");subtitle->setAlignment(Qt::AlignCenter);l->addWidget(subtitle);
        auto* actions=row(nullptr,0,16);actions->addStretch();
        auto* g=button("A minha galeria","images",true);g->setFixedSize(242,84);g->setIconSize({30,30});actions->addWidget(g);
        actions->addStretch();l->addSpacing(28);l->addLayout(actions);
        connectButton(g,[this]{openGallery();});
        l->addStretch(3);auto* foot=label("Protótipo de interface • sem motor de pintura","homeSubtitle");foot->setAlignment(Qt::AlignCenter);l->addWidget(foot);
    }
    void buildGallery(){
        galleryPage=block("gallery");galleryPage->setAcceptDrops(true);auto* l=col(galleryPage,0,0);
        auto* header=block("chrome");auto* h=row(header,7);
        auto* back=tool("Voltar","chevron-left");h->addWidget(back);
        galleryTitle=label("A minha galeria","heading");h->addWidget(galleryTitle);h->addStretch();
        auto* add=button("Novo","plus",true);add->setObjectName("galleryNew");
        auto* folder=button("Pasta");folder->setObjectName("galleryFolder");folder->setIcon(panelIcon("folder"));
        auto* importing=button("Importar","images");importing->setObjectName("galleryImport");
        h->addWidget(add);h->addWidget(folder);h->addWidget(importing);l->addWidget(header);
        galleryBody=new QStackedWidget;artworks=new GalleryList;artworks->setObjectName("artworks");static_cast<GalleryList*>(artworks)->longPress=[this](QPoint pos){galleryContextMenu(pos);};
        artworks->setViewMode(QListView::IconMode);artworks->setResizeMode(QListView::Adjust);
        artworks->setMovement(QListView::Static);artworks->setWrapping(true);artworks->setWordWrap(false);
        artworks->setTextElideMode(Qt::ElideRight);artworks->setIconSize({148,148});
        artworks->setGridSize({176,184});artworks->setSpacing(6);
        artworks->setSelectionMode(QAbstractItemView::NoSelection);
        artworks->setContextMenuPolicy(Qt::CustomContextMenu);
        galleryBody->addWidget(artworks);
        auto* emptyPage=block("emptyPage");auto* e=col(emptyPage);e->addStretch();auto* em=label("Nenhuma obra nesta pasta","emptyTitle");em->setAlignment(Qt::AlignCenter);e->addWidget(em);empty=label("Crie uma tela para começar.","lightMuted");empty->setAlignment(Qt::AlignCenter);e->addWidget(empty);auto* ec=button("Nova tela","plus",true);ec->setFixedWidth(200);e->addWidget(ec,0,Qt::AlignHCenter);e->addStretch();galleryBody->addWidget(emptyPage);emptyPage->setContextMenuPolicy(Qt::CustomContextMenu);connect(emptyPage,&QWidget::customContextMenuRequested,this,[this,emptyPage](QPoint point){QMenu m;m.addAction("Lixeira",this,[this]{trashDialog();});m.exec(emptyPage->mapToGlobal(point));});l->addWidget(galleryBody,1);
        connectButton(back,[this]{closePanel();setGallerySelection(false);if(!gallery.back())showPage(home);refreshGallery();});
        connectButton(add,[this]{newCanvas();});connectButton(folder,[this]{newFolder();});connectButton(importing,[this]{importImage();});connectButton(ec,[this]{newCanvas();});
        connect(artworks,&QListWidget::customContextMenuRequested,this,[this](const QPoint& p){galleryContextMenu(p);});
        connect(artworks,&QListWidget::itemSelectionChanged,this,[this]{if(!selecting)return;gallery.selected.clear();for(auto* i:artworks->selectedItems())gallery.selected.insert(i->data(Qt::UserRole).toInt());});
        auto openItem=[this](QListWidgetItem* i){if(selecting||!i)return;int id=i->data(Qt::UserRole).toInt();if(gallery.get(id).folder){gallery.enter(id);refreshGallery();}else artworkDetails(id);};
        connect(artworks,&QListWidget::itemClicked,this,openItem);
        auto* enter=new QShortcut(QKeySequence(Qt::Key_Return),artworks);enter->setContext(Qt::WidgetShortcut);connect(enter,&QShortcut::activated,this,[=]{openItem(artworks->currentItem());});
        auto* escape=new QShortcut(QKeySequence(Qt::Key_Escape),galleryPage);escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape,&QShortcut::activated,this,[=]{if(selecting)setGallerySelection(false);else back->click();});
        auto* all=new QShortcut(QKeySequence(QKeySequence::SelectAll),galleryPage);all->setContext(Qt::WidgetWithChildrenShortcut);
        connect(all,&QShortcut::activated,this,[this]{if(!selecting)setGallerySelection(true);artworks->selectAll();});
    }
    void showPanel(QString name,QWidget* content,int width=350,Qt::DockWidgetArea area=Qt::RightDockWidgetArea,std::function<void()> restore={}){
        if(canvas&&canvas->materialPlacementActive&&name!="Posicionar material"&&name!="Transformar")canvas->clearMaterialPlacement();
        if(canvas&&(canvas->selectionDraftActive||canvas->colorRangeActive||canvas->pasteActive)&&name!="Intervalo de cores"&&name!="Expandir / contrair"&&name!="Colar")canvas->closeSelectionDraft();
        if(canvas&&canvas->gridAdjust&&name!="Ajustes da grade"){canvas->gridAdjust=false;canvas->gridOriginDragging=false;canvas->gridOriginChanged={};canvas->update();}
        if(canvas&&canvas->trimActive&&name!="Tela"){canvas->trimActive=false;canvas->trimDrag=-1;canvas->trimChanged={};canvas->update();}
        if(layerWindow)layerWindow->hide();activePanel=name;
        if(pages->currentWidget()==editor){
            dock->hide();
            if(optionWindow){optionWindow->hide();optionWindow->deleteLater();}
            optionWindow=new LayerWindow(canvas);optionWindow->setObjectName("optionWindow");optionWindow->setMinimumSize(245,140);
            auto* root=col(optionWindow,8,6);
            auto* header=block("layerHeader");header->setFixedHeight(25);header->setAttribute(Qt::WA_TransparentForMouseEvents,!restore);
            auto* hr=row(header,4,0);hr->addWidget(label(name,"layerTitle"));hr->addStretch();
            auto* handle=block("layerHandle");handle->setFixedSize(42,3);hr->addWidget(handle);hr->addStretch();
            if(restore){auto* reset=tool("Restaurar configurações","undo-2");reset->setFixedSize(26,24);reset->setMinimumSize(26,24);reset->setObjectName("visualStep");hr->addWidget(reset);connectButton(reset,restore);}
            root->addWidget(header);
            auto* scroll=new QScrollArea;scroll->setObjectName("optionScroll");scroll->setWidgetResizable(true);
            scroll->setFrameShape(QFrame::NoFrame);scroll->setWidget(content);root->addWidget(scroll,1);
            const int w=std::min(canvas->width()-28,std::max(width,content->minimumSizeHint().width()+20));
            const int available=std::max(140,canvas->height()-(dedicatedToolPanel()?40:138));
            const int height=std::clamp(content->sizeHint().height()+48,140,available);
            optionWindow->resize(w,height);
            const int right=std::max(8,canvas->width()-w-12);
            int x=area==Qt::LeftDockWidgetArea?76:right,y=60;
            if(area==Qt::LeftDockWidgetArea&&toolPosition==1)x=std::max(8,canvas->width()-w-76);
            if(name=="Visualização"||name=="Seleção"||name=="Estabilizador"||name=="Formas"||name=="Régua"||name=="Materiais"||name=="Preferências"){
                for(auto* button:quickTools->findChildren<QToolButton*>(QString(),Qt::FindDirectChildrenOnly)){
                    if(button->toolTip()==name||button->accessibleName()==name){x=std::clamp(button->mapTo(canvas,QPoint(button->width()/2,0)).x()-w/2,8,std::max(8,canvas->width()-w-8));break;}
                }
            }
            if(name=="Transformar"||name=="Texto"||name=="Divisor de quadros"||name=="Varinha mágica"||name=="Balde"||name=="Laço"||name=="Conta-gotas"||name=="Ajustes da grade"||name=="Tela")y=std::max(8,canvas->height()-height-(dedicatedToolPanel()?12:72));
            optionWindow->move(x,y);
            applyWindowColor();optionWindow->show();refreshEditorChrome();placeEditorOverlays();return;
        }
        if(optionWindow)optionWindow->hide();dock->setWindowTitle(name);
        if(auto* old=dock->widget()){old->setParent(nullptr);old->deleteLater();}
        dock->setWidget(content);addDockWidget(area,dock);dock->setFloating(false);dock->show();resizeDocks({dock},{width},Qt::Horizontal);
    }
    void newCanvas(){
        if(creationDialog){creationDialog->raise();creationDialog->activateWindow();return;}
        closePanel();
        auto* dialog=new QDialog(this,Qt::Dialog|Qt::FramelessWindowHint);
        creationDialog=dialog;dialog->setObjectName("newCanvasDialog");
        dialog->setWindowTitle("Nova tela");dialog->setWindowModality(Qt::WindowModal);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto* shade=new QWidget(galleryPage);shade->setObjectName("galleryModalShade");
        shade->setAttribute(Qt::WA_StyledBackground);shade->setGeometry(galleryPage->rect());shade->show();shade->raise();
        // Release the modal state immediately, even before Qt processes deferred deletion.
        connect(dialog,&QDialog::finished,this,[this,dialog,shade](int){if(creationDialog==dialog)creationDialog.clear();shade->hide();shade->deleteLater();});
        auto* root=col(dialog,16,12);
        auto* header=row();header->addWidget(label("Nova tela","heading"));header->addStretch();
        auto* close=new QToolButton;close->setText("×");close->setToolTip("Fechar");close->setAccessibleName("Fechar");close->setFixedSize(28,28);header->addWidget(close);
        connect(close,&QToolButton::clicked,dialog,&QDialog::reject);root->addLayout(header);root->addWidget(divider());
        auto* body=row(nullptr,0,16);auto* left=col(nullptr,0,6);auto* right=col(nullptr,0,6);
        auto* wi=new QSpinBox;wi->setObjectName("newCanvasWidth");auto* he=new QSpinBox;he->setObjectName("newCanvasHeight");
        wi->setAccessibleName("Largura");he->setAccessibleName("Altura");
        for(auto* spin:{wi,he}){spin->setRange(1,16384);spin->setValue(1000);spin->setSuffix(" px");}
        left->addWidget(label("Largura"));left->addWidget(wi);
        left->addWidget(label("Altura"));left->addWidget(he);
        auto* preview=label("");preview->setObjectName("newCanvasPreview");preview->setAlignment(Qt::AlignCenter);
        preview->setFixedHeight(118);left->addWidget(preview);left->addStretch();
        auto updatePreview=[=]{QPixmap pm(190,112);pm.fill(Qt::transparent);QPainter p(&pm);
            const double scale=std::min(176.0/wi->value(),100.0/he->value());
            QRectF r((190-wi->value()*scale)/2,(112-he->value()*scale)/2,wi->value()*scale,he->value()*scale);
            p.setPen(QColor("#9cabbc"));p.setBrush(Qt::white);p.drawRect(r);p.end();preview->setPixmap(pm);};
        connect(wi,&QSpinBox::valueChanged,dialog,updatePreview);connect(he,&QSpinBox::valueChanged,dialog,updatePreview);updatePreview();
        auto* projectType=new QComboBox;projectType->setObjectName("newCanvasType");projectType->addItems({"Ilustração","Animação"});right->addWidget(projectType);
        auto* fpsLine=block("panel");auto* fpsLayout=row(fpsLine,0,6);fpsLayout->addWidget(label("Quadros por segundo"));auto* fps=new QSpinBox;fps->setObjectName("newAnimationFps");fps->setAccessibleName("Quadros por segundo");fps->setRange(1,60);fps->setValue(12);fpsLayout->addWidget(fps);fpsLine->hide();right->addWidget(fpsLine);
        right->addWidget(label("Modelos de tela"));auto* list=new QListWidget;list->setObjectName("newCanvasPresets");list->setMinimumHeight(222);
        // This callback is reused after newCanvas() returns. Copy the widget pointer;
        // capturing the local list variable by reference causes a dangling reference.
        auto addPreset=[list](QString name,int width,int height){auto* item=new QListWidgetItem(name+"  ·  "+dimensions(width,height),list);item->setData(Qt::UserRole,QSize(width,height));};
        auto refreshPresets=[=](int type){list->clear();fpsLine->setVisible(type==1);for(auto* spin:{wi,he})spin->setMaximum(type==1?4096:16384);
            if(type==0){for(const auto& p:paint::presets)addPreset(QString::fromWCharArray(p.name),p.w,p.h);addPreset("Full HD",1920,1080);addPreset("Vertical 9:16",1080,1920);}
            else{addPreset("Quadrado LD",512,512);addPreset("Retrato LD 3:4",480,640);addPreset("Paisagem LD 4:3",640,480);addPreset("HD 16:9",1280,720);addPreset("Full HD",1920,1080);addPreset("Vertical 9:16",1080,1920);list->setCurrentRow(0);}
        };refreshPresets(0);connect(projectType,&QComboBox::currentIndexChanged,dialog,refreshPresets);
        connect(list,&QListWidget::currentItemChanged,dialog,[=](QListWidgetItem* item){if(!item)return;const auto size=item->data(Qt::UserRole).toSize();wi->setValue(size.width());he->setValue(size.height());});
        right->addWidget(list,1);body->addLayout(left,2);body->addLayout(right,3);root->addLayout(body,1);
        auto* buttons=row();buttons->addStretch();auto* cancel=button("Cancelar");auto* create=button("Criar","check",true);
        create->setObjectName("newCanvasCreate");buttons->addWidget(cancel);buttons->addWidget(create);root->addLayout(buttons);
        connect(cancel,&QPushButton::clicked,dialog,&QDialog::reject);
        connect(create,&QPushButton::clicked,dialog,[=]{const bool animation=projectType->currentIndex()==1;if(animation&&qint64(wi->value())*he->value()>16000000){QMessageBox::warning(dialog,"Animação","A resolução de animação está limitada a 16 milhões de pixels.");return;}
            const int id=gallery.add(animation?L"Animação sem título":L"Sem título",false,wi->value(),he->value());if(animation)createAnimation(id,fps->value());dialog->accept();openDocument(id);galleryAutosave.start();});
        dialog->resize(600,358);dialog->move(mapToGlobal(rect().center())-dialog->rect().center());dialog->open();
    }
    void openDocument(int id){
        if(pages->currentWidget()==editor){canvas->cancelRasterPointer();stopAnimation();commitHistory();historyArt=0;historyTimer.stop();closePanel();rememberCurrentArtwork();}
        auto& item=gallery.get(id);currentArtwork=id;canvas->animationGhosts.clear();canvas->animationUnderlays.clear();canvas->animationOverlays.clear();canvas->animationPlaybackImage={};videoTick=0;videoLane=animations.contains(id)?animations[id].activeDrawing:0;videoClip=animations.contains(id)?animations[id].active().selected:0;
        if(animations.contains(id)){auto& t=animations[id].active();storeCel(id,t.frames[t.selected].cel);if(animations[id].video){videoTick=paint::frameStart(t,t.selected);videoStrip->resetView(animations[id].duration());}}optionValues.remove("canvas.width");optionValues.remove("canvas.height");
        if(documentsByArt.contains(id))document=documentsByArt.value(id);
        else{document=paint::Document{};document.width=item.width;document.height=item.height;document.add();}
        showPage(editor);setBarsHidden(false);selectTool(4);canvas->doc=&document;canvas->rulers=rulerDraftsByArt.value(id);canvas->rulerHandle=-1;canvas->sourceImage=importedImages.value(id);canvas->rasterLayers=rastersByArt.value(id);canvas->colorMode=canvasColorModes.value(id,0);canvas->refreshColorPreview();canvas->previewLayerId=previewLayersByArt.value(id,document.active);canvas->materialLayers=materialsByArt.value(id);
        canvas->copyOrigin={.5,.5};canvas->textDrafts=textDraftsByArt.value(id);canvas->selectedText=-1;canvas->frameDrafts=frameDraftsByArt.value(id);canvas->frameSelected.clear();optionValues["frames.mode"]=canvas->frameDrafts.isEmpty()?0:1;canvas->frameMode=optionValues["frames.mode"].toInt();canvas->reset();ViewDraft defaultView;defaultView.smooth=prefOn("smoothNew");canvas->restoreView(viewDrafts.value(id,defaultView));canvas->setSelection(prefOn("saveSelection")?selectionsByArt.value(id):QImage());refreshReference();setReferenceVisible(referenceWanted);
        setSelectionLayer(false);updateLayers();refreshAnimationStrip();updateAnimationVisibility();refreshOnionSkin();canvas->setFocus();resetHistory();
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
    QStringList specialNames() const {return {"Liquificar","Preenchimento com laço","Borracha com laço","Cópia relativa","Cópia fixa","Cópia móvel","Gradiente linear","Gradiente radial"};}
    int specialMode() const {return std::clamp(optionValues.value("special.type",0).toInt(),0,7);}
    QString specialKey(int index) const {return QString("special.%1.").arg(index);}
    double specialDefaultSize(int index) const {return index==0?100:index==4?200:50;}
    int specialDefaultOpacity(int index) const {return index==1?50:100;}
    int strokeModeForTool(int tool) const {return tool>=4&&tool<=8?tool:lastQuickTool;}
    QString strokeFamily(int mode) const {return mode==7?"blur":mode==6?"smudge":mode==5?"eraser":"brush";}
    static int baseTip(int index){return index>=100?index%100:index;}
    int strokeTipIndex(int mode) const {return mode==7?blurIndex:mode==6?smudgeIndex:mode==5?eraserIndex:brushIndex;}
    QString strokeTipHint(int mode) const {
        return mode==7?" · selecionar ponta de desfoque":mode==6?" · selecionar ponta de borrar":mode==5?" · selecionar borracha":" · selecionar pincel";
    }
    QString strokeProfileKey(int mode) const {
        if(mode==8)return specialKey(specialMode());
        const bool custom=mode==7?customBlurActive:mode==6?customSmudgeActive:mode==5?customEraserActive:customBrushActive;
        return QString("%1.%2.%3.").arg(strokeFamily(mode)).arg(custom?"custom":"basic").arg(strokeTipIndex(mode));
    }
    double strokeDefaultSize(int mode,int index) const {
        if(mode==8)return specialDefaultSize(specialMode());index=baseTip(index);
        return mode!=4?(index<3?8:index<6?12:index<10?32:index==10?4:15):(index<3?3:index<6?6:index<10?8:index==10?4:15);
    }
    void updateBrushPreview(){
        if(!brushDock)return;
        if(activeTool==0||activeTool==1||activeTool==2||activeTool==9){
            brushDock->setIcon(icon(tools[activeTool].glyph));brushDock->setToolTip("Opções: "+QString::fromUtf8(tools[activeTool].name));return;
        }
        if(activeTool==14){brushDock->setIcon(icon("image"));brushDock->setToolTip("Opções da tela");return;}
        if(activeTool==13){brushDock->setIcon(icon("pipette"));brushDock->setToolTip("Opções do conta-gotas");return;}
        if(activeTool==12){brushDock->setIcon(icon("panels-top-left"));brushDock->setToolTip("Opções dos quadros");return;}
        if(activeTool==11){brushDock->setIcon(icon("type"));brushDock->setToolTip("Opções da ferramenta Texto");return;}
        if(activeTool==10){
            const bool erase=optionValues.value("vector.tool",0).toInt()==1;
            brushDock->setIcon(icon(erase?"eraser":"pen-tool"));brushDock->setToolTip("Opções da ferramenta Vetor");return;
        }
        const int mode=strokeModeForTool(activeTool);const int tipIndex=baseTip(strokeTipIndex(mode));
        if(mode==8){
            const QStringList glyphs={"wand-sparkles","lasso","eraser","images","image","move","sliders-horizontal","droplets"};
            brushDock->setIcon(icon(glyphs[specialMode()]));brushDock->setToolTip(specialNames()[specialMode()]+" · opções da caneta especial");return;
        }
        QPixmap pm(72,72);pm.fill(Qt::transparent);
        QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#f5f5f5"));p.drawEllipse(QPointF(36,36),31,31);
        // Normalized, synthetic tip samples: the size is shown only by the slider.
        const QPointF center(36,36);const QColor dark("#151515");
        if(tipIndex>=6&&tipIndex<=9){
            QRadialGradient grad(center,24);grad.setColorAt(0,dark);grad.setColorAt(.35,QColor(21,21,21,180));grad.setColorAt(1,QColor(21,21,21,0));
            p.setBrush(grad);p.drawEllipse(center,24,24);
        }else if(tipIndex==10||tipIndex==11){
            p.setBrush(QColor(21,21,21,tipIndex==10?185:95));p.drawEllipse(center,17,17);
            for(int y=-16;y<=16;y+=3)for(int x=-16;x<=16;x+=3)
                if(x*x+y*y<=256){const int a=45+((x*x*13+y*y*7+x*y+900)%135);p.setBrush(QColor(21,21,21,a));p.drawEllipse(center+QPointF(x,y),1.4,1.4);}
        }else if(tipIndex==0||tipIndex==2||tipIndex==3||tipIndex==5){
            QRadialGradient grad(center,19);grad.setColorAt(0,dark);grad.setColorAt(.65,dark);grad.setColorAt(1,QColor(21,21,21,0));p.setBrush(grad);p.drawEllipse(center,19,19);
        }else{p.setBrush(dark);p.drawEllipse(center,17,tipIndex==4?13:17);}
        auto pattern=readImageData(QJsonValue(optionValues.value(strokeProfileKey(mode)+"patternImage").toString()));if(!pattern.isNull()){p.setBrush(QColor("#f5f5f5"));p.setPen(Qt::NoPen);p.drawEllipse(center,31,31);p.drawImage(QRectF(13,13,46,46),pattern);}
        p.end();brushDock->setIcon(QIcon(pm));canvas->cursorIcon=QIcon(pm);brushDock->setToolTip(optionValues.value(strokeProfileKey(mode)+"name",brushes[tipIndex]).toString()+strokeTipHint(mode));
    }
    bool dedicatedToolPanel() const {
        return activePanel=="Transformar" || activePanel=="Ajustes da grade" ||
            (activePanel=="Texto" && canvas && canvas->activeText()) ||
            (activePanel=="Divisor de quadros" && canvas && canvas->frameMode==0);
    }
    bool strokeControlsVisible() const {
        return activeTool>=4&&activeTool<=7 && activePanel!="Pincéis" &&
            activePanel!="Borrachas" && activePanel!="Borrar" && activePanel!="Desfoque";
    }
    void refreshEditorChrome(){
        if(!canvas||!rail||!bottomDock||!sizeControls||!quickTools)return;
        const bool visible=!barsHidden&&!filterMode&&!dedicatedToolPanel();
        quickTools->setVisible(visible);rail->setVisible(visible&&toolPosition!=2);
        sizeControls->setVisible(visible&&strokeControlsVisible());
        bottomDock->setVisible(!filterMode&&!dedicatedToolPanel());
        if(toolContext)toolContext->setVisible(visible&&activePanel.isEmpty());
        updateAnimationVisibility();
    }
    void rebuildToolContext(){
        if(!canvas||!bottomDock)return;
        if(toolContext){toolContext->hide();toolContext->deleteLater();toolContext=nullptr;}
        if(activeTool!=1&&activeTool!=2&&activeTool!=8&&activeTool!=9&&activeTool!=10&&activeTool!=12&&activeTool!=13){refreshEditorChrome();placeEditorOverlays();return;}
        toolContext=block("toolContext");toolContext->setParent(canvas);toolContext->setAttribute(Qt::WA_StyledBackground);
        auto* c=col(toolContext,8,5);auto* r=row(nullptr,0,4);c->addLayout(r);
        auto action=[&](QString name,QString glyph,std::function<void()> fn){
            auto* b=tool(name,glyph);b->setObjectName("contextAction");b->setFixedSize(34,32);r->addWidget(b);connectButton(b,fn);return b;
        };
        auto segments=[&](const QStringList& names,const QStringList& glyphs,int current,std::function<void(int)> change){
            auto* g=new QButtonGroup(toolContext);g->setExclusive(true);
            for(int i=0;i<names.size();++i){
                auto* b=tool(names[i],glyphs[i]);b->setObjectName("contextAction");b->setFixedSize(34,32);
                b->setCheckable(true);b->setChecked(i==current);if(activeTool==12&&canvas->frameDrafts.isEmpty()&&i!=0)b->setEnabled(false);g->addButton(b,i);r->addWidget(b);
            }
            connect(g,&QButtonGroup::idClicked,toolContext,[this,change](int i){change(i);canvas->setFocus();});
        };
        if(activeTool==1||activeTool==2){
            const QString key=activeTool==1?"wand.mode":"lasso.mode";
            segments({"Definir seleção","Adicionar à seleção","Subtrair da seleção"},{"square-dashed","plus","minus"},optionValues.value(key,1).toInt(),[this,key](int i){optionValues[key]=i;});
            action("Inverter seleção","square-dashed",[this]{canvas->invertSelection();})->setIcon(panelIcon("selection-invert"));
            action("Remover seleção","delete",[this]{canvas->removeSelection();})->setIcon(panelIcon("selection-remove"));
            action("Transformar seleção","move",[this]{activateTool(0);});
            if(activeTool==1)action("Ajustes da varinha","settings-2",[this]{wandPanel();});
        }else if(activeTool==9){
            segments({"Preencher","Preencher área delimitada","Apagar área delimitada","Apagar região"},{"paint-bucket","lasso","eraser","delete"},std::clamp(optionValues.value("bucket.mode",0).toInt(),0,3),[this](int i){canvas->cancelBucketGesture();optionValues["bucket.mode"]=i;});
            action("Ajustes do balde","settings-2",[this]{fillPanel(false);});
        }else if(activeTool==8){
            r->addWidget(label(specialNames()[specialMode()],"contextTitle"),1);
            action("Canetas especiais","settings-2",[this]{specialPanel();});
            const int mode=specialMode();
            auto* size=new QDoubleSpinBox;size->setObjectName("contextSize");size->setAccessibleName("Espessura");size->setRange(sizeBox->minimum(),sizeBox->maximum());size->setDecimals(1);size->setSuffix(" px");size->setValue(sizeBox->value());size->setButtonSymbols(QAbstractSpinBox::NoButtons);
            auto* alpha=new QSpinBox;alpha->setObjectName("contextOpacity");alpha->setAccessibleName("Opacidade");alpha->setRange(0,100);alpha->setSuffix("%");alpha->setValue(opacityBox->value());alpha->setButtonSymbols(QAbstractSpinBox::NoButtons);
            if(mode!=1&&mode!=2&&mode<6){auto* line=row(nullptr,0,5);line->addWidget(label("Espessura"),1);line->addWidget(size);c->addLayout(line);
                auto* steps=row(nullptr,0,4);auto* minus=tool("Diminuir espessura","minus");auto* plus=tool("Aumentar espessura","plus");for(auto* b:{minus,plus})b->setFixedSize(26,24);
                auto* track=new QSlider(Qt::Horizontal);track->setRange(0,10000);track->setValue(thicknessPosition(size->value()));steps->addWidget(minus);steps->addWidget(track,1);steps->addWidget(plus);c->addLayout(steps);
                connect(minus,&QToolButton::clicked,size,&QDoubleSpinBox::stepDown);connect(plus,&QToolButton::clicked,size,&QDoubleSpinBox::stepUp);
                connect(track,&QSlider::valueChanged,size,[=](int v){size->setValue(thicknessAt(v));});connect(size,&QDoubleSpinBox::valueChanged,track,[=](double v){QSignalBlocker guard(track);track->setValue(thicknessPosition(v));});}else size->setParent(toolContext),size->hide();
            auto* line=row(nullptr,0,5);line->addWidget(label("Opacidade"),1);line->addWidget(alpha);c->addLayout(line);
            auto* steps=row(nullptr,0,4);auto* minus=tool("Diminuir opacidade","minus");auto* plus=tool("Aumentar opacidade","plus");for(auto* b:{minus,plus})b->setFixedSize(26,24);
            auto* track=new QSlider(Qt::Horizontal);track->setRange(0,100);track->setValue(alpha->value());steps->addWidget(minus);steps->addWidget(track,1);steps->addWidget(plus);c->addLayout(steps);
            connect(minus,&QToolButton::clicked,alpha,&QSpinBox::stepDown);connect(plus,&QToolButton::clicked,alpha,&QSpinBox::stepUp);
            connect(track,&QSlider::valueChanged,alpha,&QSpinBox::setValue);connect(alpha,&QSpinBox::valueChanged,track,&QSlider::setValue);
            connect(size,&QDoubleSpinBox::valueChanged,sizeBox,&QDoubleSpinBox::setValue);connect(sizeBox,&QDoubleSpinBox::valueChanged,size,&QDoubleSpinBox::setValue);
            connect(alpha,&QSpinBox::valueChanged,opacityBox,&QSpinBox::setValue);connect(opacityBox,&QSpinBox::valueChanged,alpha,&QSpinBox::setValue);
        }else if(activeTool==10){
            segments({"Selecionar vetor","Borracha vetorial"},{"pen-tool","eraser"},optionValues.value("vector.tool",0).toInt(),[this](int i){optionValues["vector.tool"]=i;updateBrushPreview();});
            action("Operações vetoriais","settings-2",[this]{vectorPanel();});
        }else if(activeTool==12){
            segments({"Adicionar quadro","Dividir quadro","Selecionar quadro"},{"plus","panels-top-left","square-dashed"},canvas->frameMode,[this](int i){
                if(canvas->frameDrafts.isEmpty()&&i!=0){return;}
                optionValues["frames.mode"]=i;canvas->frameMode=i;canvas->update();if(i==0)framesPanel();
            });
            action("Ajustes dos quadros","settings-2",[this]{framesPanel();});
        }else if(activeTool==13){
            segments({"Tela","Camada atual"},{"image","layers"},optionValues.value("eyedropper.source",0).toInt(),[this](int i){optionValues["eyedropper.source"]=i;canvas->eyedropperCurrentLayer=i==1;});
            action("Opções do conta-gotas","settings-2",[this]{eyedropperPanel();});
        }
        toolContext->setMinimumWidth(activeTool==8?285:0);toolContext->adjustSize();applyWindowColor();refreshEditorChrome();placeEditorOverlays();
    }
    void setBarsHidden(bool hidden){
        barsHidden=hidden;quickTools->setVisible(!hidden);sizeControls->setVisible(!hidden);
        rail->setVisible(!hidden&&toolPosition!=2);
        if(hidden){closePanel();setReferenceVisible(false);}else if(!filterMode&&pages->currentWidget()==editor)setReferenceVisible(referenceWanted);
        // Keep the bottom dock available so the same arrow restores the workspace.
        QIcon arrow=icon("chevron-down");
        if(hidden){auto pix=arrow.pixmap(64,64);QTransform flip;flip.rotate(180);arrow=QIcon(pix.transformed(flip,Qt::SmoothTransformation));}
        hideDock->setIcon(arrow);hideDock->setToolTip(hidden?"Restaurar barras":"Ocultar barras");
        refreshEditorChrome();placeEditorOverlays();canvas->setFocus();
    }
    void selectTool(int i){
        if(i!=activeTool&&!activePanel.isEmpty())closePanel();
        if(canvas->materialPlacementActive)closePanel();
        if(canvas->selectionDraftActive||canvas->colorRangeActive||canvas->pasteActive)closePanel();
        canvas->cancelRasterPointer();canvas->cancelBucketGesture();canvas->lassoSelecting=i==2;canvas->wandSelecting=i==1;canvas->lassoDragging=false;canvas->lassoPoints.clear();
        const bool wasVector=activeTool==10,wasText=activeTool==11,wasFrames=activeTool==12,wasEyedropper=activeTool==13,wasCanvas=activeTool==14;
        if((wasVector&&i!=10&&activePanel=="Vetor")||(wasText&&i!=11&&activePanel=="Texto")||(wasFrames&&i!=12&&activePanel=="Divisor de quadros")||(wasEyedropper&&i!=13&&activePanel=="Conta-gotas")||(wasCanvas&&i!=14&&activePanel=="Tela"))closePanel();
        const int previousMode=strokeModeForTool(activeTool);
        const int nextMode=strokeModeForTool(i);
        if(previousMode!=nextMode&&sizeBox&&opacityBox){
            const QString previous=strokeProfileKey(previousMode);
            optionValues[previous+"size"]=sizeBox->value();optionValues[previous+"opacity"]=opacityBox->value();
            if(activePanel=="Pincéis"||activePanel=="Borrachas"||activePanel=="Borrar"||activePanel=="Desfoque"||activePanel=="Caneta especial"||activePanel=="Estabilizador")closePanel();
            const QString next=strokeProfileKey(nextMode);
            const int index=strokeTipIndex(nextMode);
            sizeBox->setValue(optionValues.value(next+"size",strokeDefaultSize(nextMode,index)).toDouble());
            opacityBox->setValue(optionValues.value(next+"opacity",nextMode==8?specialDefaultOpacity(specialMode()):100).toInt());
        }
        activeTool=i;if(i!=3)lastNonFilterTool=i;canvas->cursorTool=i;canvas->cursorIcon=icon(tools[i].glyph,QColor("#243245"));
        if(i==4||i==5){lastQuickTool=i;updateQuickToggle();}
        updateBrushPreview();
        if(i<4||i>8)canvas->cursorIcon=icon(tools[i].glyph,QColor("#243245"));
        canvas->cancelEyedropper();if(eyedropperLayerTarget)eyedropperLayerTarget->hide();
        canvas->eyedropperActive=i==13;canvas->brushQuickEyedropper=i==4&&!canvas->selectionLayerActive;canvas->quickEyedropperEnabled=quickEyedropper;
        canvas->eyedropperCurrentLayer=i==13&&optionValues.value("eyedropper.source",0).toInt()==1;
        canvas->frameMode=std::clamp(optionValues.value("frames.mode",0).toInt(),0,2);
        canvas->frameGapX=optionValues.value("frames.gapx",20).toInt();canvas->frameGapY=optionValues.value("frames.gapy",40).toInt();
        canvas->textEditing=i==11;canvas->textDragMode=0;canvas->frameEditing=i==12;canvas->frameDragging=false;canvas->frameHandle=canvas->frameVertex=-1;canvas->update();
        updateSpecialGuide();
        if(auto* b=toolGroup->button(i))b->setChecked(true);
        rebuildToolContext();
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
        if(filterMode){
            if(filterCatalog){
                const int width=std::max(1,canvas->width()-24);
                const int height=std::min(188,canvas->height()/3);
                filterCatalog->setGeometry(12,std::max(0,canvas->height()-height-12),width,height);filterCatalog->raise();
                if(filterControls){
                    const int width=std::min(486,std::max(1,canvas->width()-24));
                    const int height=std::clamp(filterControls->sizeHint().height(),96,std::max(96,filterCatalog->y()-20));
                    filterControls->setGeometry(std::max(0,canvas->width()-width-12),std::max(0,filterCatalog->y()-height-12),width,height);filterControls->raise();
                }
            }
            return;
        }
        const QSize quickSize=quickTools->sizeHint();
        quickTools->setGeometry(std::max(0,canvas->width()-quickSize.width()-10),10,quickSize.width(),quickSize.height());
        const int dockY=std::max(0,canvas->height()-(bottomDock->isHidden()?0:bottomDock->height()));
        const int controlHeight=sizeControls->isHidden()?0:sizeControls->height();
        bottomDock->setGeometry(0,dockY,canvas->width(),58);
        const int width=std::min(canvas->width(),sizeControls->sizeHint().width());
        sizeControls->setGeometry((canvas->width()-width)/2,std::max(0,dockY-sizeControls->height()),width,48);
        placeRail();quickTools->raise();sizeControls->raise();bottomDock->raise();
        if(toolContext){toolContext->adjustSize();const int x=std::max(8,canvas->width()-toolContext->width()-(toolPosition==1?76:12));toolContext->move(x,std::max(8,dockY-toolContext->height()-8));toolContext->raise();}
        if(optionWindow&&optionWindow->isVisible()){
            optionWindow->fit();
            const int maxHeight=std::max(optionWindow->minimumHeight(),dockY-controlHeight-(dedicatedToolPanel()?12:68));
            if(optionWindow->height()>maxHeight)optionWindow->resize(optionWindow->width(),maxHeight);
            optionWindow->move(optionWindow->x(),std::min(optionWindow->y(),std::max(0,dockY-controlHeight-optionWindow->height()-6)));
            optionWindow->raise();
        }
        if(layerWindow){
            layerWindow->fit();
            const int limit=std::max(0,dockY-controlHeight-layerWindow->height()-6);
            if(layerWindow->y()>limit)layerWindow->move(layerWindow->x(),limit);
            if(layerWindow->isVisible())layerWindow->raise();
        }
    }
    void updateRail(){
        refreshEditorChrome();placeRail();
        for(int i=0;i<15;++i)if(auto* b=toolGroup->button(i)){b->setToolTip(showTips?QString::fromUtf8(tools[i].name):"");static_cast<RailButton*>(b)->showCaption=prefOn("labels");b->update();}
    }
    AnimationProject* currentAnimation(){
        auto it=animations.find(currentArtwork);return it==animations.end()?nullptr:&it.value();
    }
    void createAnimation(int id,int fps){
        const auto& item=gallery.get(id);AnimationProject project;project.timeline.setFps(fps);
        project.timeline.insert(blankCel(item.width,item.height));animations[id]=std::move(project);
        storeCel(id,animations[id].timeline.frames[0].cel);
    }
    QSize animationRenderSize(const AnimationCel& cel,int limit)const{
        const double f=std::min(1.0,double(limit)/std::max(cel.doc.width,cel.doc.height));
        return {std::max(1,qRound(cel.doc.width*f)),std::max(1,qRound(cel.doc.height*f))};
    }
    QImage renderCel(const AnimationCel& cel,QSize size,bool transparent){
        if(!size.isValid()||qint64(size.width())*size.height()>16000000)return {};
        // Isolated preview renderer. No frame changes or widgets from the visible editor.
        Canvas renderer;auto doc=cel.doc;renderer.doc=&doc;renderer.sourceImage=cel.source;renderer.rasterLayers=cel.rasters;renderer.previewLayerId=cel.previewLayer;
        renderer.colorMode=cel.colorMode;renderer.refreshColorPreview();renderer.textDrafts=cel.text;renderer.frameDrafts=cel.panels;renderer.materialLayers=cel.materials;
        QImage image(size,QImage::Format_ARGB32_Premultiplied);if(image.isNull())return {};
        image.fill(transparent?Qt::transparent:Qt::white);QPainter p(&image);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform|QPainter::TextAntialiasing);
        p.scale(double(size.width())/doc.width,double(size.height())/doc.height);p.translate(doc.width/2.0,doc.height/2.0);p.setClipRect(renderer.artworkRect());renderer.paintPreviewArtwork(p,renderer.artworkRect());p.end();return image;
    }
    QImage celThumbnail(AnimationCel& cel){
        if(cel.preview.isNull())cel.preview=renderCel(cel,animationRenderSize(cel,256),true);return cel.preview;
    }
    void updateAnimationVisibility(){
        if(!animationBar)return;animationBar->setVisible(animations.contains(currentArtwork)&&!barsHidden&&!filterMode&&!dedicatedToolPanel());
    }
    static double cycleSeconds(const AnimationProject::Track& t){int total=0;for(int i:t.exportOrder())total+=t.frames[i].duration;return double(total)/t.fps;}
    void refreshVideoOverlays(AnimationProject& a){
        const auto size=animationRenderSize(a.active().frames[a.active().selected].cel,1024);
        const int tick=std::clamp(videoTick,0,paint::videoLimit-1);
        for(int l=0;l<a.drawingCount();++l){if(l==a.activeDrawing)continue;const auto& t=a.drawing(l);int i=paint::frameAt(t,tick);if(i<0)continue;
            (l<a.activeDrawing?canvas->animationUnderlays:canvas->animationOverlays).append(renderCel(t.frames[i].cel,size,true));}
    }
    QImage renderVideo(const AnimationProject& a,int tick,QSize size,bool transparent){
        QImage output(size,QImage::Format_ARGB32_Premultiplied);if(output.isNull())return {};
        output.fill(transparent?Qt::transparent:Qt::white);QPainter p(&output);
        for(int l=0;l<a.drawingCount();++l){const auto& t=a.drawing(l);int index=paint::frameAt(t,tick);if(index>=0)p.drawImage(QPoint(0,0),renderCel(t.frames[index].cel,size,true));}
        p.end();return output;
    }
    std::vector<int> videoBoundaries(const AnimationProject& a)const{
        std::vector<int> ticks{0,a.duration()};
        for(int l=0;l<a.drawingCount();++l){int n=0;for(const auto& f:a.drawing(l).frames){n+=f.duration;ticks.push_back(n);}}
        std::sort(ticks.begin(),ticks.end());ticks.erase(std::unique(ticks.begin(),ticks.end()),ticks.end());return ticks;
    }
    void refreshVideoStrip(){
        auto* a=currentAnimation();if(!a||!a->video||!videoStrip)return;
        animationStrip->hide();videoStrip->show();animationBar->setFixedHeight(videoHeight);
        videoStrip->lanes.clear();
        for(int l=0;l<a->drawingCount();++l){VideoStrip::Lane lane;lane.name=QString("Desenho %1").arg(l+1);auto& t=a->drawing(l);int tick=0;
            for(int i=0;i<int(t.frames.size());++i){auto& f=t.frames[i];lane.clips.append(VideoStrip::Clip{tick,f.duration,QString("Q%1").arg(i+1),celThumbnail(f.cel),false});tick+=f.duration;}
            videoStrip->lanes.append(lane);
        }
        for(const auto& t:a->audio.tracks){VideoStrip::Lane lane;lane.name=QString::fromStdString(t.name)+(t.mute?" · Mudo":"");lane.audio=true;
            for(const auto& c:t.clips){const auto path=QString::fromStdString(c.file);lane.clips.append(VideoStrip::Clip{c.start,c.length,QFileInfo(path).completeBaseName(),{},!QFileInfo::exists(path)});}videoStrip->lanes.append(lane);
        }
        videoLane=std::clamp(videoLane,0,std::max(0,int(videoStrip->lanes.size())-1));
        if(videoLane<a->drawingCount())videoClip=a->drawing(videoLane).selected;
        else if(videoClip>=videoStrip->lanes[videoLane].clips.size())videoClip=-1;
        videoStrip->selectedLane=videoLane;videoStrip->selectedClip=videoClip;videoStrip->total=std::max(a->duration(),videoTick+1);
        videoTick=std::clamp(videoTick,0,paint::videoLimit-1);videoStrip->setHead(videoTick);
        videoStrip->firstLane=std::clamp(videoStrip->firstLane,0,std::max(0,int(videoStrip->lanes.size())-1));videoStrip->revealLane(videoLane);
        animationSummary->setText(QString("%1 s / %2 s · 60 FPS").arg(videoTick/60.0,0,'f',2).arg(a->duration()/60.0,0,'f',2));
        animationAdd->setText(videoLane>=a->drawingCount()?"Áudio":"Quadro");animationAdd->setEnabled(!animationPlaying&&(videoLane>=a->drawingCount()||a->active().frames.size()<AnimationProject::Track::maxFrames));
    }
    void videoSelect(int lane,int clip){
        auto* a=currentAnimation();if(!a||!a->video||animationPlaying||lane<0||lane>=a->drawingCount()+int(a->audio.tracks.size()))return;
        commitHistory();rememberCurrentArtwork();videoLane=lane;videoClip=clip;
        if(lane<a->drawingCount()){
            a->activeDrawing=lane;if(clip>=0&&a->active().select(clip))videoTick=paint::frameStart(a->active(),clip);
            else{int frame=paint::frameAt(a->active(),videoTick);if(frame>=0)a->active().select(frame);else videoTick=paint::frameStart(a->active(),a->active().selected);}
            applyAnimationCel();
        }else refreshVideoStrip();
    }
    void videoScrub(int tick){
        auto* a=currentAnimation();if(!a||!a->video||animationPlaying)return;commitHistory();rememberCurrentArtwork();
        videoTick=std::clamp(tick,0,paint::videoLimit-1);int frame=paint::frameAt(a->active(),videoTick);
        if(frame>=0){a->active().select(frame);applyAnimationCel();}
        else{ // Do not edit an invisible cel beyond the selected drawing track.
            for(int i=0;i<a->drawingCount();++i)if((frame=paint::frameAt(a->drawing(i),videoTick))>=0){a->activeDrawing=i;a->active().select(frame);videoLane=i;applyAnimationCel();return;}
            refreshVideoStrip();refreshOnionSkin();
        }
    }
    bool convertVideo(bool ask=true){
        auto* a=currentAnimation();if(!a||animationPlaying)return false;if(a->video)return true;
        if(ask&&QMessageBox::question(this,"Modo de vídeo","Converter para 60 FPS e ativar faixas de desenho e áudio? A duração será preservada; a reprodução de ida e volta será substituída pela repetição. É possível desfazer a conversão.")!=QMessageBox::Yes)return false;
        commitHistory();rememberCurrentArtwork();
        if(!paint::toVideo(a->timeline)){notice("O Modo de Vídeo aceita até 10 minutos.");return false;}
        a->video=true;videoLane=a->activeDrawing=0;videoClip=a->timeline.selected;videoTick=paint::frameStart(a->timeline,a->timeline.selected);videoStrip->resetView(a->duration());
        refreshAnimationStrip();refreshOnionSkin();commitHistory();galleryAutosave.start();return true;
    }
    void addDrawingTrack(){
        auto* a=currentAnimation();if(!a||!a->video||a->drawingCount()>=paint::maxVideoTracks)return;
        commitHistory();rememberCurrentArtwork();AnimationProject::Track track;track.fps=60;track.insert(blankCel(document.width,document.height,document.background));
        track.frames[0].duration=std::max(1,a->duration());a->extraTracks.push_back(std::move(track));a->activeDrawing=a->drawingCount()-1;videoLane=a->activeDrawing;videoClip=0;videoTick=0;applyAnimationCel();commitHistory();galleryAutosave.start();
    }
    void deleteDrawingTrack(int lane){
        auto* a=currentAnimation();if(!a||a->drawingCount()<=1||lane<0||lane>=a->drawingCount())return;
        if(QMessageBox::question(this,"Excluir faixa","Excluir esta faixa de desenho e seus quadros?")!=QMessageBox::Yes)return;
        commitHistory();rememberCurrentArtwork();
        if(lane==0){auto mode=a->timeline.playback;a->timeline=std::move(a->extraTracks.front());a->timeline.playback=mode;a->extraTracks.erase(a->extraTracks.begin());}
        else a->extraTracks.erase(a->extraTracks.begin()+lane-1);
        a->activeDrawing=std::min(lane,a->drawingCount()-1);videoLane=a->activeDrawing;videoClip=a->active().selected;videoTick=paint::frameStart(a->active(),videoClip);applyAnimationCel();commitHistory();galleryAutosave.start();
    }
    QString chooseAudio(){
        if(paint::ffmpegPath().isEmpty()){QMessageBox::information(this,"Áudio","Para importar áudio ou extrair áudio de vídeos, coloque ffmpeg.exe ao lado do programa ou instale FFmpeg no PATH.");return {};}
        return QFileDialog::getOpenFileName(this,"Importar áudio de arquivo",{},"Áudio e vídeo (*.wav *.mp3 *.ogg *.flac *.m4a *.aac *.opus *.mp4 *.mov *.mkv *.webm *.avi);;Todos os arquivos (*)");
    }
    void importVideoAudio(bool newTrack=false){
        auto* a=currentAnimation();if(!a||animationPlaying)return;
        auto path=chooseAudio();if(path.isEmpty())return;QByteArray pcm;
        if(!paint::decodeAudio(path,pcm)){notice("Não foi possível decodificar o áudio.");return;}
        int length=paint::decodedTicks(pcm);if(!a->video&&!convertVideo())return;a=currentAnimation();
        commitHistory();rememberCurrentArtwork();int start=std::clamp(videoTick,0,paint::videoLimit-1);
        paint::AudioClip clip{QFileInfo(path).absoluteFilePath().toStdString(),start,std::min(length,paint::videoLimit-start),0,length,100,false};
        int lane=newTrack?-1:videoLane-a->drawingCount();int result=a->audio.add(lane,std::move(clip));if(result<0){notice("Não há espaço para outro clipe de áudio.");return;}
        videoLane=a->drawingCount()+result;videoClip=int(a->audio.tracks[result].clips.size())-1;refreshVideoStrip();commitHistory();galleryAutosave.start();
    }
    void addEmptyAudioTrack(){
        auto* a=currentAnimation();if(!a||!a->video)return;commitHistory();if(!a->audio.addTrack("Áudio "+std::to_string(a->audio.tracks.size()+1))){notice("Limite de faixas.");return;}
        videoLane=a->drawingCount()+int(a->audio.tracks.size())-1;videoClip=-1;refreshVideoStrip();commitHistory();galleryAutosave.start();
    }
    void masterVolumeDialog(){
        auto* a=currentAnimation();if(!a||!a->video)return;bool accepted=false;int volume=QInputDialog::getInt(this,"Volume geral","Volume (%)",a->audio.volume,0,100,1,&accepted);
        if(accepted){commitHistory();a->audio.volume=volume;commitHistory();galleryAutosave.start();}
    }
    void audioTrackDialog(int lane){
        auto* a=currentAnimation();int index=lane-a->drawingCount();if(index<0||index>=int(a->audio.tracks.size()))return;auto& track=a->audio.tracks[index];
        QDialog dialog(this);dialog.setWindowTitle("Faixa de áudio");auto* layout=col(&dialog,12,8);auto* form=new QFormLayout;layout->addLayout(form);
        auto* name=new QLineEdit(QString::fromStdString(track.name));name->setMaxLength(100);form->addRow("Nome",name);
        auto* volume=new QSpinBox;volume->setRange(0,100);volume->setSuffix("%");volume->setValue(track.volume);form->addRow("Volume",volume);
        auto* mute=new QCheckBox("Silenciar faixa");mute->setChecked(track.mute);layout->addWidget(mute);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted)return;commitHistory();track.name=name->text().trimmed().left(100).toStdString();track.volume=volume->value();track.mute=mute->isChecked();refreshVideoStrip();commitHistory();galleryAutosave.start();
    }
    void audioClipDialog(int lane,int index){
        auto* a=currentAnimation();if(!a)return;int l=lane-a->drawingCount();if(l<0||l>=int(a->audio.tracks.size())||index<0||index>=int(a->audio.tracks[l].clips.size()))return;
        const auto original=a->audio.tracks[l].clips[index];auto clip=original;
        QDialog dialog(this);dialog.setWindowTitle("Clipe de áudio");auto* layout=col(&dialog,12,8);auto* form=new QFormLayout;layout->addLayout(form);
        auto* file=label(QFileInfo(QString::fromStdString(clip.file)).fileName());file->setWordWrap(true);auto* relink=button("Localizar / substituir áudio");form->addRow(file,relink);
        auto spin=[&](QString title,int min,int max,int value){auto* box=new QSpinBox;box->setRange(min,max);box->setValue(value);form->addRow(title,box);return box;};
        auto* start=spin("Início (quadros)",0,paint::videoLimit-1,clip.start);auto* offset=spin("Corte inicial (quadros)",0,clip.sourceLength-1,clip.offset);
        auto* duration=spin("Duração (quadros)",1,paint::videoLimit,clip.length);auto* volume=spin("Volume (%)",0,100,clip.volume);
        auto* loop=new QCheckBox("Repetir trecho de áudio");loop->setChecked(clip.loop);layout->addWidget(loop);
        auto* info=label("");info->setWordWrap(true);layout->addWidget(info);
        auto sync=[&]{offset->setMaximum(clip.sourceLength-1);duration->setMaximum(std::max(1,std::min(paint::videoLimit-start->value(),loop->isChecked()?paint::videoLimit:clip.sourceLength-offset->value())));info->setText(QString("Início: %1 s · Duração: %2 s").arg(start->value()/60.0,0,'f',3).arg(duration->value()/60.0,0,'f',3));};
        connect(start,&QSpinBox::valueChanged,&dialog,sync);connect(offset,&QSpinBox::valueChanged,&dialog,sync);connect(duration,&QSpinBox::valueChanged,&dialog,sync);connect(loop,&QCheckBox::toggled,&dialog,sync);sync();
        connect(relink,&QPushButton::clicked,&dialog,[&]{auto path=chooseAudio();if(path.isEmpty())return;QByteArray pcm;if(!paint::decodeAudio(path,pcm)){notice("Áudio inválido.");return;}clip.file=QFileInfo(path).absoluteFilePath().toStdString();clip.sourceLength=paint::decodedTicks(pcm);file->setText(QFileInfo(path).fileName());sync();});
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted)return;
        clip.start=start->value();clip.offset=offset->value();clip.length=duration->value();clip.volume=volume->value();clip.loop=loop->isChecked();
        commitHistory();if(!a->audio.change(l,index,l,clip)){notice("O clipe se sobrepõe a outro nesta faixa.");return;}refreshVideoStrip();commitHistory();galleryAutosave.start();
    }
    void duplicateAudio(int lane,int index){
        auto* a=currentAnimation();int l=lane-a->drawingCount();if(l<0||l>=int(a->audio.tracks.size())||index<0||index>=int(a->audio.tracks[l].clips.size()))return;
        auto c=a->audio.tracks[l].clips[index];c.start+=c.length;if(c.start>=paint::videoLimit||c.length>paint::videoLimit-c.start){notice("Limite de duração.");return;}
        commitHistory();int target=a->audio.add(l,c);if(target<0){notice("Não há espaço para duplicar.");return;}videoLane=a->drawingCount()+target;videoClip=int(a->audio.tracks[target].clips.size())-1;refreshVideoStrip();commitHistory();galleryAutosave.start();
    }
    void deleteVideoSelection(){
        auto* a=currentAnimation();if(!a||!a->video||animationPlaying)return;
        if(videoLane<a->drawingCount()){removeAnimationFrame();return;}
        int l=videoLane-a->drawingCount();commitHistory();if(a->audio.erase(l,videoClip)){videoClip=-1;refreshVideoStrip();refreshOnionSkin();commitHistory();galleryAutosave.start();}
    }
    void deleteAudioTrack(int lane){
        auto* a=currentAnimation();int l=lane-a->drawingCount();if(l<0||l>=int(a->audio.tracks.size()))return;
        if(QMessageBox::question(this,"Excluir faixa","Excluir a faixa de áudio e seus clipes?")!=QMessageBox::Yes)return;
        commitHistory();a->audio.tracks.erase(a->audio.tracks.begin()+l);videoLane=a->activeDrawing;videoClip=a->active().selected;refreshVideoStrip();commitHistory();galleryAutosave.start();
    }
    void videoOptions(int lane,int clip){
        auto* a=currentAnimation();if(!a||!a->video)return;videoSelect(lane,clip);QMenu menu;
        if(lane<a->drawingCount()){
            if(clip>=0){menu.addAction("Configurar clipe",this,[this]{frameSettingsDialog();});menu.addAction("Duplicar clipe",this,[this]{addAnimationFrame(true);});menu.addAction("Excluir clipe",this,[this]{removeAnimationFrame();})->setEnabled(a->active().frames.size()>1);}
            menu.addAction("Excluir faixa de desenho",this,[this,lane]{deleteDrawingTrack(lane);})->setEnabled(a->drawingCount()>1);
        }else{
            menu.addAction("Configurar faixa",this,[this,lane]{audioTrackDialog(lane);});
            if(clip>=0){menu.addAction("Configurar / localizar clipe",this,[this,lane,clip]{audioClipDialog(lane,clip);});menu.addAction("Duplicar clipe",this,[this,lane,clip]{duplicateAudio(lane,clip);});menu.addAction("Excluir clipe",this,[this]{deleteVideoSelection();});}
            menu.addAction("Adicionar áudio",this,[this]{importVideoAudio();});menu.addAction("Excluir faixa",this,[this,lane]{deleteAudioTrack(lane);});
        }
        menu.exec(QCursor::pos());
    }
    void editVideoClip(int lane,int index,int target,int start,int length,int trim){
        auto* a=currentAnimation();if(!a||!a->video||animationPlaying)return;commitHistory();rememberCurrentArtwork();
        if(lane>=a->drawingCount()){
            int l=lane-a->drawingCount(),dest=target-a->drawingCount();if(l<0||l>=int(a->audio.tracks.size())||index<0||index>=int(a->audio.tracks[l].clips.size()))return;
            auto c=a->audio.tracks[l].clips[index];c.start=start;c.length=length;
            if(trim!=0){if(c.loop)c.offset=(c.offset+trim%c.sourceLength+c.sourceLength)%c.sourceLength;else c.offset+=trim;}
            if(!a->audio.change(l,index,dest,c)){notice("Posição ou duração inválida, ou sobreposição de clipes.");return;}
            videoLane=target;videoClip=l==dest?index:int(a->audio.tracks[dest].clips.size())-1;videoTick=start;
        }else{
            if(target<0||target>=a->drawingCount())return;auto& t=a->drawing(lane);if(index<0||index>=int(t.frames.size()))return;
            if(target==lane&&length!=t.frames[index].duration){if(paint::durationTicks(t)-t.frames[index].duration+length>paint::videoLimit)return;t.frames[index].duration=std::max(1,length);t.select(index);}
            else if(target==lane){int to=0;for(int i=0;i<int(t.frames.size());++i){int middle=paint::frameStart(t,i)+t.frames[i].duration/2;if(start>=middle)to=i;}t.move(index,to);}
            else{
                auto& dest=a->drawing(target);if(t.frames.size()<=1||dest.frames.size()>=AnimationProject::Track::maxFrames||paint::durationTicks(dest)+t.frames[index].duration>paint::videoLimit){notice("Cada faixa de desenho deve manter pelo menos um clipe.");return;}
                int to=0;while(to<int(dest.frames.size())&&start>=paint::frameStart(dest,to)+dest.frames[to].duration/2)++to;
                auto frame=std::move(t.frames[index]);t.frames.erase(t.frames.begin()+index);t.selected=std::min(t.selected,int(t.frames.size())-1);dest.frames.insert(dest.frames.begin()+to,std::move(frame));dest.selected=to;
            }
            a->activeDrawing=target;videoLane=target;videoClip=a->active().selected;videoTick=paint::frameStart(a->active(),videoClip);applyAnimationCel();
        }
        refreshVideoStrip();refreshOnionSkin();commitHistory();galleryAutosave.start();
    }
    void refreshAnimationStrip(){
        if(!animationStrip)return;QSignalBlocker guard(animationStrip);
        auto* a=currentAnimation();if(!a){animationStrip->clear();if(videoStrip)videoStrip->hide();return;}auto& t=a->active();
        if(a->video){refreshVideoStrip();return;}
        animationStrip->show();if(videoStrip)videoStrip->hide();animationBar->setFixedHeight(124);animationAdd->setText("Quadro");
        if(animationStrip->count()!=int(t.frames.size()))animationStrip->clear();
        for(int i=0;i<int(t.frames.size());++i){
            auto& frame=t.frames[i];QPixmap pm(70,48);pm.fill(Qt::white);QPainter p(&pm);auto thumb=celThumbnail(frame.cel);
            if(!thumb.isNull()){auto size=thumb.size().scaled(pm.size(),Qt::KeepAspectRatio);p.drawImage(QRect(QPoint((pm.width()-size.width())/2,(pm.height()-size.height())/2),size),thumb);}p.end();
            auto* item=animationStrip->item(i);if(!item)item=new QListWidgetItem(animationStrip);item->setIcon(QIcon(pm));item->setText(QString("%1  ·  %2q").arg(i+1).arg(frame.duration));
            item->setSizeHint({96,76});item->setToolTip(QString("Quadro %1 — %2 s. Clique no quadro selecionado para configurar.").arg(i+1).arg(double(frame.duration)/t.fps,0,'f',2));
        }
        animationStrip->setCurrentRow(t.selected);if(auto* selected=animationStrip->currentItem())animationStrip->scrollToItem(selected);
        animationSummary->setText(QString("%1 / %2  ·  %3 FPS  ·  %4 s").arg(t.selected+1).arg(int(t.frames.size())).arg(t.fps).arg(cycleSeconds(t),0,'f',2));
        animationAdd->setEnabled(!animationPlaying&&t.frames.size()<paint::Timeline<AnimationCel>::maxFrames);
    }
    void refreshOnionSkin(){
        canvas->animationGhosts.clear();canvas->animationUnderlays.clear();canvas->animationOverlays.clear();auto* a=currentAnimation();
        if(!animationPlaying)canvas->animationPlaybackImage={};
        if(a&&a->video&&!animationPlaying){
            if(paint::frameAt(a->active(),videoTick)<0){canvas->animationPlaybackImage=renderVideo(*a,videoTick,animationRenderSize(a->timeline.frames[0].cel,1024),a->timeline.frames[0].cel.doc.background!=0);canvas->update();return;}
            refreshVideoOverlays(*a);
        }
        if(!a||animationPlaying||a->onionMode==0){canvas->update();return;}
        auto& t=a->active();
        auto add=[&](int index,int distance,QColor tint){
            if(index<0||index>=int(t.frames.size()))return;
            QImage ghost=celThumbnail(t.frames[index].cel).convertToFormat(QImage::Format_ARGB32_Premultiplied);if(ghost.isNull())return;
            QPainter p(&ghost);p.setCompositionMode(QPainter::CompositionMode_SourceIn);p.fillRect(ghost.rect(),tint);p.end();
            const qreal progress=a->onionCount<=1?0.0:double(distance-1)/(a->onionCount-1);
            const qreal alpha=a->firstOpacity/100.0*(1-progress+progress*a->lastOpacity/100.0);
            canvas->animationGhosts.append(qMakePair(ghost,alpha));
        };
        for(int i=a->onionCount;i>=1;--i){if(a->onionMode==1||a->onionMode==3)add(t.selected-i,i,a->ghostColor(true,i));if(a->onionMode==2||a->onionMode==3)add(t.selected+i,i,a->ghostColor(false,i));}
        canvas->update();
    }
    void applyAnimationCel(){
        auto* a=currentAnimation();if(!a)return;canvas->cancelRasterPointer();auto& t=a->active();auto& cel=t.frames[t.selected].cel;
        storeCel(currentArtwork,cel);document=cel.doc;canvas->doc=&document;canvas->previewLayerId=cel.previewLayer;canvas->colorMode=cel.colorMode;canvas->sourceImage=cel.source;canvas->rasterLayers=cel.rasters;canvas->refreshColorPreview();
        canvas->textDrafts=cel.text;canvas->selectedText=-1;canvas->frameDrafts=cel.panels;canvas->frameSelected.clear();canvas->frameDragging=false;
        canvas->materialLayers=cel.materials;canvas->rulers=cel.rulers;canvas->rulerHandle=-1;canvas->setSelection(cel.selection);setSelectionLayer(false);
        optionValues["frames.mode"]=canvas->frameDrafts.isEmpty()?0:1;canvas->frameMode=optionValues["frames.mode"].toInt();
        canvas->cancelBucketGesture();canvas->lassoDragging=false;canvas->lassoPoints.clear();canvas->textDragMode=0;canvas->cancelEyedropper();refreshReference();updateLayers();refreshAnimationStrip();refreshOnionSkin();canvas->setFocus();
    }
    void switchAnimationFrame(int index){
        auto* a=currentAnimation();if(!a||animationPlaying||index==a->active().selected||index<0||index>=int(a->active().frames.size()))return;
        canvas->cancelRasterPointer();commitHistory();closePanel();rememberCurrentArtwork();a->active().select(index);if(a->video){videoLane=a->activeDrawing;videoClip=index;videoTick=paint::frameStart(a->active(),index);}applyAnimationCel();
    }
    qint64 animationCelBytes(const AnimationCel& cel)const{
        qint64 size=cel.source.sizeInBytes()+cel.preview.sizeInBytes()+cel.selection.sizeInBytes();for(const auto& pixels:cel.rasters)size+=pixels.sizeInBytes();for(const auto& mat:cel.materials)size+=mat.image.sizeInBytes();return size;
    }
    qint64 animationBytes(const AnimationProject& a)const{qint64 size=0;for(int i=0;i<a.drawingCount();++i)for(const auto& f:a.drawing(i).frames)size+=animationCelBytes(f.cel);return size;}
    void addAnimationFrame(bool copy=false){
        auto* a=currentAnimation();if(!a||animationPlaying)return;
        commitHistory();closePanel();rememberCurrentArtwork();auto& t=a->active();
        if(copy&&animationBytes(*a)+animationCelBytes(t.frames[t.selected].cel)>512ll*1024*1024){notice("Limite de memória da animação.");return;}
        int length=copy||a->video?t.frames[t.selected].duration:1;if(a->video&&paint::durationTicks(t)+length>paint::videoLimit){notice("Limite de 10 minutos.");return;}
        bool added=copy?t.duplicate():t.insert(blankCel(document.width,document.height,document.background));if(added&&a->video)t.frames[t.selected].duration=length;if(!added){notice("Limite de 240 quadros.");return;}
        if(a->video){videoLane=a->activeDrawing;videoClip=t.selected;videoTick=paint::frameStart(t,t.selected);}applyAnimationCel();commitHistory();galleryAutosave.start();
    }
    void removeAnimationFrame(){
        auto* a=currentAnimation();if(!a||animationPlaying||a->active().frames.size()<=1)return;
        if(QMessageBox::question(this,"Excluir quadro","Excluir o quadro selecionado?")!=QMessageBox::Yes)return;
        commitHistory();closePanel();rememberCurrentArtwork();a->active().erase();if(a->video){videoLane=a->activeDrawing;videoTick=paint::frameStart(a->active(),a->active().selected);}applyAnimationCel();commitHistory();galleryAutosave.start();
    }
    void moveAnimationFrame(int from,int to){
        auto* a=currentAnimation();if(!a||animationPlaying)return;
        commitHistory();closePanel();rememberCurrentArtwork();if(a->active().move(from,to)){if(a->video){videoLane=a->activeDrawing;videoTick=paint::frameStart(a->active(),a->active().selected);}applyAnimationCel();commitHistory();galleryAutosave.start();}
    }
    void importAnimationFrame(){
        auto* a=currentAnimation();if(!a||animationPlaying)return;
        auto path=QFileDialog::getOpenFileName(this,"Importar imagem como quadro",{},"Imagens (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff)");if(path.isEmpty())return;
        QImageReader reader(path);reader.setAutoTransform(true);const QSize size=reader.size();if(!size.isValid()||qint64(size.width())*size.height()>16000000){notice("Imagem muito grande ou inválida.");return;}
        const auto image=reader.read();if(image.isNull()){notice("Não foi possível abrir a imagem.");return;}
        closePanel();rememberCurrentArtwork();if(animationBytes(*a)+qint64(document.width)*document.height*4>512ll*1024*1024){notice("Limite de memória da animação.");return;}auto cel=blankCel(document.width,document.height,document.background);
        cel.source=QImage(document.width,document.height,QImage::Format_ARGB32_Premultiplied);if(cel.source.isNull())return;cel.source.fill(Qt::transparent);
        {QPainter p(&cel.source);auto fit=image.size().scaled(cel.source.size(),Qt::KeepAspectRatio);p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawImage(QRect(QPoint((cel.source.width()-fit.width())/2,(cel.source.height()-fit.height())/2),fit),image);}
        if(a->video&&paint::durationTicks(a->active())+a->active().frames[a->active().selected].duration>paint::videoLimit){notice("Limite de 10 minutos.");return;}int duration=a->video?a->active().frames[a->active().selected].duration:1;
        if(a->active().insert(std::move(cel))){a->active().frames[a->active().selected].duration=duration;if(a->video){videoLane=a->activeDrawing;videoTick=paint::frameStart(a->active(),a->active().selected);}applyAnimationCel();commitHistory();galleryAutosave.start();}
    }
    void frameSettingsDialog(){
        auto* a=currentAnimation();if(!a||animationPlaying)return;
        QDialog dialog(this);dialog.setWindowTitle("Quadro "+QString::number(a->active().selected+1));auto* layout=col(&dialog,12,8);auto* form=new QFormLayout;layout->addLayout(form);
        auto* duration=new QSpinBox;duration->setObjectName("animationFrameDuration");duration->setRange(1,a->video?paint::videoLimit-paint::durationTicks(a->active())+a->active().frames[a->active().selected].duration:paint::Timeline<AnimationCel>::maxDuration);duration->setValue(a->active().frames[a->active().selected].duration);duration->setSuffix(" quadros");auto* durationRow=new QWidget;auto* dr=row(durationRow,0,6);auto* durationSlider=new QSlider(Qt::Horizontal);durationSlider->setRange(duration->minimum(),duration->maximum());durationSlider->setValue(duration->value());dr->addWidget(duration,0);dr->addWidget(durationSlider,1);form->addRow("Duração",durationRow);
        connect(durationSlider,&QSlider::valueChanged,duration,&QSpinBox::setValue);connect(duration,&QSpinBox::valueChanged,durationSlider,&QSlider::setValue);
        auto* seconds=label("");form->addRow("Tempo",seconds);auto sync=[=]{seconds->setText(QString::number(double(duration->value())/a->active().fps,'f',3)+" s");};connect(duration,&QSpinBox::valueChanged,&dialog,sync);sync();
        auto* controls=row();layout->addLayout(controls);auto* duplicate=button("Duplicar");auto* erase=button("Excluir");auto* before=button("Mover ←");auto* after=button("Mover →");
        for(auto* b:{duplicate,erase,before,after})controls->addWidget(b);
        erase->setEnabled(a->active().frames.size()>1);before->setEnabled(a->active().selected>0);after->setEnabled(a->active().selected+1<int(a->active().frames.size()));duplicate->setEnabled(a->active().frames.size()<paint::Timeline<AnimationCel>::maxFrames);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        int action=0;connect(duplicate,&QPushButton::clicked,&dialog,[&]{action=1;dialog.accept();});connect(erase,&QPushButton::clicked,&dialog,[&]{action=2;dialog.accept();});
        connect(before,&QPushButton::clicked,&dialog,[&]{action=3;dialog.accept();});connect(after,&QPushButton::clicked,&dialog,[&]{action=4;dialog.accept();});
        if(dialog.exec()!=QDialog::Accepted)return;
        if(action==2){removeAnimationFrame();return;}
        commitHistory();a->active().frames[a->active().selected].duration=duration->value();
        if(action==1)addAnimationFrame(true);else if(action==2)removeAnimationFrame();else if(action==3||action==4)moveAnimationFrame(a->active().selected,a->active().selected+(action==3?-1:1));else{refreshAnimationStrip();refreshOnionSkin();}commitHistory();galleryAutosave.start();
    }
    void animationSettingsDialog(){
        auto* a=currentAnimation();if(!a||animationPlaying)return;
        QDialog dialog(this);dialog.setWindowTitle("Configurações da animação");dialog.setMinimumWidth(350);auto* l=col(&dialog,14,8);auto* f=new QFormLayout;l->addLayout(f);
        const auto spin=[&](QString title,int low,int high,int value,QString suffix={}){auto* box=new QSpinBox;box->setRange(low,high);box->setValue(value);box->setSuffix(suffix);f->addRow(title,box);return box;};
        auto* fps=spin("Quadros por segundo",1,60,a->active().fps," FPS");fps->setEnabled(!a->video);fps->setObjectName("animationFps");
        auto* play=new QComboBox;play->setObjectName("animationPlaybackMode");play->addItems(a->video?QStringList{"Repetir","Uma vez"}:QStringList{"Repetir","Ida e volta","Uma vez"});play->setCurrentIndex(a->video?(a->timeline.playback==paint::PlaybackMode::Once?1:0):int(a->timeline.playback));f->addRow("Reprodução",play);
        l->addWidget(divider());l->addWidget(label("Onion skin","section"));f=new QFormLayout;l->addLayout(f);
        auto* mode=new QComboBox;mode->setObjectName("animationOnionMode");mode->addItems({"Desativado","Quadros anteriores","Quadros seguintes","Anteriores e seguintes"});mode->setCurrentIndex(a->onionMode);f->addRow("Exibir",mode);
        auto* count=spin("Quantidade de quadros",1,5,a->onionCount);auto* first=spin("Opacidade do primeiro",0,100,a->firstOpacity,"%");auto* last=spin("Opacidade relativa do último",0,100,a->lastOpacity,"%");
        auto previous=*a;
        QVector<QColor> past,future;for(int i=1;i<=5;++i){past.append(a->ghostColor(true,i));future.append(a->ghostColor(false,i));}
        QVector<QPushButton*> colorButtons;
        auto preview=[&]{a->onionMode=mode->currentIndex();a->onionCount=count->value();a->firstOpacity=first->value();a->lastOpacity=last->value();a->pastColors=past;a->futureColors=future;
            for(int i=0;i<colorButtons.size();++i)colorButtons[i]->setVisible(i%5<count->value());refreshOnionSkin();};
        for(int direction=0;direction<2;++direction){auto* colors=new QWidget;auto* r=row(colors,0,4);auto* values=direction==0?&past:&future;
            for(int i=0;i<5;++i){auto* b=button(QString::number(i+1));b->setIcon(QIcon(colorTile((*values)[i],{22,22})));b->setToolTip("Cor do quadro "+QString::number(i+1));r->addWidget(b);colorButtons.append(b);
                connect(b,&QPushButton::clicked,&dialog,[&,b,values,i]{auto chosen=QColorDialog::getColor((*values)[i],&dialog);if(chosen.isValid()){(*values)[i]=chosen;b->setIcon(QIcon(colorTile(chosen,{22,22})));preview();}});}
            r->addStretch();f->addRow(direction==0?"Anteriores":"Seguintes",colors);
        }
        connect(mode,&QComboBox::currentIndexChanged,&dialog,preview);connect(count,&QSpinBox::valueChanged,&dialog,preview);connect(first,&QSpinBox::valueChanged,&dialog,preview);connect(last,&QSpinBox::valueChanged,&dialog,preview);preview();
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);l->addWidget(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted){a->onionMode=previous.onionMode;a->onionCount=previous.onionCount;a->firstOpacity=previous.firstOpacity;a->lastOpacity=previous.lastOpacity;a->pastColors=previous.pastColors;a->futureColors=previous.futureColors;refreshOnionSkin();return;}
        a->timeline.setFps(fps->value());a->timeline.playback=a->video?(play->currentIndex()==1?paint::PlaybackMode::Once:paint::PlaybackMode::Loop):paint::PlaybackMode(play->currentIndex());
        a->pastColor=past[0];a->futureColor=future[0];rememberCurrentArtwork();refreshAnimationStrip();refreshOnionSkin();commitHistory();galleryAutosave.start();
    }
    void showPlaybackFrame(){
        auto* a=currentAnimation();if(!animationPlaying||!a){stopAnimation();return;}auto& t=a->timeline;
        if(a->video){
            const qint64 soundUs=videoAudioClock?audioPreview.elapsedUs():-1;
            int tick=videoStartTick+int((soundUs>=0?soundUs:animationClock.elapsed()*1000)*60/1000000);
            if(tick>=a->duration()){if(t.playback==paint::PlaybackMode::Once){stopAnimation();return;}videoStartTick=0;animationClock.restart();videoAudioClock=audioPreview.start(0);tick=0;}
            videoTick=tick;int boundary=0;for(int n:videoBoundaries(*a)){if(n>tick)break;boundary=n;}
            if(!playbackCache.contains(boundary)){if(playbackCache.size()>=24)playbackCache.erase(playbackCache.begin());playbackCache[boundary]=renderVideo(*a,tick,animationRenderSize(t.frames[0].cel,1024),t.frames[0].cel.doc.background!=0);}
            canvas->animationPlaybackImage=playbackCache[boundary];canvas->update();videoStrip->setHead(tick,true);
            animationSummary->setText(QString("%1 / %2 s · 60 FPS").arg(tick/60.0,0,'f',2).arg(a->duration()/60.0,0,'f',2));animationTimer.start(15);return;
        }
        if(animationCursor<0||animationCursor>=int(t.frames.size())){stopAnimation();return;}
        auto& frame=t.frames[animationCursor];if(!playbackCache.contains(animationCursor)){if(playbackCache.size()>=24)playbackCache.erase(playbackCache.begin());playbackCache[animationCursor]=renderCel(frame.cel,animationRenderSize(frame.cel,1024),frame.cel.doc.background!=0);}
        canvas->animationPlaybackImage=playbackCache[animationCursor];canvas->update();
        {QSignalBlocker block(animationStrip);animationStrip->setCurrentRow(animationCursor);animationStrip->scrollToItem(animationStrip->currentItem());}
        animationSummary->setText(QString("%1 / %2  ·  %3 FPS").arg(animationCursor+1).arg(int(t.frames.size())).arg(t.fps));
        animationTicks+=frame.duration;const qint64 deadline=qRound64(1000.0*animationTicks/t.fps);animationTimer.start(int(std::clamp<qint64>(deadline-animationClock.elapsed(),1,600000)));
    }
    void startAnimation(){
        auto* a=currentAnimation();if(!a||a->timeline.frames.empty()||animationPlaying)return;
        closePanel();rememberCurrentArtwork();refreshAnimationStrip();
        audioPreview.pcm.clear();if(a->video&&a->audio.clipCount()>0){QStringList missing;QApplication::setOverrideCursor(Qt::WaitCursor);audioPreview.pcm=paint::mixAudio(a->audio,a->duration(),&missing);QApplication::restoreOverrideCursor();
            if(!missing.isEmpty()){notice("Alguns áudios estão ausentes ou inválidos; localize os arquivos nos clipes.");}}
        animationPlaying=true;animationCursor=0;animationDirection=1;animationTicks=0;animationClock.start();playbackCache.clear();canvas->animationGhosts.clear();
        videoStartTick=a->video&&videoTick<a->duration()?videoTick:0;videoAudioClock=a->video&&audioPreview.start(videoStartTick);
        if(a->video&&!audioPreview.pcm.isEmpty()&&!videoAudioClock)notice("Saída de áudio indisponível; reprodução visual mantida.");
        animationPlay->setText("Parar");animationPlay->setIcon(QIcon());
        rail->setEnabled(false);quickTools->setEnabled(false);sizeControls->setEnabled(false);bottomDock->setEnabled(false);
        animationAdd->setEnabled(false);animationSettings->setEnabled(false);animationMore->setEnabled(false);referenceDock->setEnabled(false);
        videoStrip->playing=true;canvas->setFocus();showPlaybackFrame();
    }
    void stopAnimation(){
        if(!animationPlaying)return;animationPlaying=false;animationTimer.stop();playbackCache.clear();audioPreview.stop();audioPreview.pcm.clear();videoAudioClock=false;
        canvas->animationPlaybackImage={};animationPlay->setText("Reproduzir");animationPlay->setIcon(icon("play"));
        for(auto* widget:{rail,quickTools,sizeControls,bottomDock})widget->setEnabled(true);
        animationStrip->setEnabled(true);animationSettings->setEnabled(true);animationMore->setEnabled(true);referenceDock->setEnabled(true);if(videoStrip)videoStrip->playing=false;
        auto* a=currentAnimation();if(a&&a->video){int frame=paint::frameAt(a->active(),videoTick);if(frame>=0&&frame!=a->active().selected){a->active().select(frame);applyAnimationCel();}}
        refreshAnimationStrip();refreshOnionSkin();canvas->update();
    }
    void buildAnimationBar(QVBoxLayout* parentLayout){
        animationBar=block("animationBar");animationBar->setFixedHeight(124);auto* l=col(animationBar,6,3);auto* controls=row(nullptr,0,6);l->addLayout(controls);
        animationPlay=button("Reproduzir","play");animationPlay->setObjectName("animationPlay");controls->addWidget(animationPlay);
        animationAdd=button("Quadro","plus");animationAdd->setObjectName("animationAdd");controls->addWidget(animationAdd);
        animationSummary=label("","muted");controls->addWidget(animationSummary);controls->addStretch();
        animationSettings=button("Configurações","settings-2");animationSettings->setObjectName("animationSettings");controls->addWidget(animationSettings);
        animationMore=button("⋯");animationMore->setObjectName("animationMore");animationMore->setToolTip("Mais opções");controls->addWidget(animationMore);
        animationStrip=new AnimationStrip;animationStrip->setObjectName("animationStrip");animationStrip->setViewMode(QListView::IconMode);
        animationStrip->setFlow(QListView::LeftToRight);animationStrip->setWrapping(false);animationStrip->setMovement(QListView::Snap);animationStrip->setIconSize({70,48});animationStrip->setGridSize({96,76});
        animationStrip->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);animationStrip->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);animationStrip->setDragDropMode(QAbstractItemView::InternalMove);animationStrip->setDefaultDropAction(Qt::MoveAction);animationStrip->setSelectionMode(QAbstractItemView::SingleSelection);
        animationStrip->setSpacing(2);l->addWidget(animationStrip,1);
        videoStrip=new VideoStrip;videoStrip->setObjectName("videoStrip");l->addWidget(videoStrip,1);videoStrip->hide();parentLayout->addWidget(animationBar);animationBar->hide();
        videoStrip->selectClip=[this](int lane,int clip){videoSelect(lane,clip);};videoStrip->scrub=[this](int tick){videoScrub(tick);};
        videoStrip->options=[this](int lane,int clip){videoOptions(lane,clip);};videoStrip->edit=[this](int lane,int index,int target,int start,int length,int trim){editVideoClip(lane,index,target,start,length,trim);};
        videoStrip->resizeHeight=[this](int delta){videoHeight=std::clamp(videoHeight+delta,150,std::max(150,height()/2));animationBar->setFixedHeight(videoHeight);};
        videoStrip->stopPlayback=[this]{stopAnimation();};
        animationStrip->reorder=[this](int from,int to){moveAnimationFrame(from,to);};
        connect(animationStrip,&QListWidget::currentRowChanged,this,[this](int index){switchAnimationFrame(index);});
        connect(animationStrip,&QListWidget::itemClicked,this,[this](QListWidgetItem*){if(animationStrip->pressedSelected)frameSettingsDialog();});
        connectButton(animationPlay,[this]{if(animationPlaying)stopAnimation();else startAnimation();});connectButton(animationAdd,[this]{auto* a=currentAnimation();if(a&&a->video&&videoLane>=a->drawingCount())importVideoAudio();else addAnimationFrame();});
        connectButton(animationSettings,[this]{animationSettingsDialog();});
        connectButton(animationMore,[this]{auto* a=currentAnimation();if(!a)return;QMenu menu;
            if(!a->video){
                menu.addAction("Configurar quadro",this,[this]{frameSettingsDialog();});menu.addAction("Duplicar quadro",this,[this]{addAnimationFrame(true);});
                menu.addAction("Importar imagem como quadro",this,[this]{importAnimationFrame();});menu.addAction("Excluir quadro",this,[this]{removeAnimationFrame();})->setEnabled(a->active().frames.size()>1);
                menu.addSeparator();menu.addAction("Modo de vídeo",this,[this]{convertVideo();});menu.addAction("Adicionar faixa de áudio",this,[this]{importVideoAudio(true);});
            }else{
                menu.addAction("Adicionar faixa de desenho",this,[this]{addDrawingTrack();})->setEnabled(a->drawingCount()<paint::maxVideoTracks);
                menu.addAction("Adicionar faixa de áudio",this,[this]{importVideoAudio(true);});menu.addAction("Faixa de áudio vazia",this,[this]{addEmptyAudioTrack();});
                menu.addAction("Importar clipe de áudio",this,[this]{importVideoAudio();});menu.addAction("Importar imagem como quadro",this,[this]{importAnimationFrame();});
                menu.addAction("Opções da faixa / clipe",this,[this]{videoOptions(videoLane,videoClip);});
                menu.addAction("Volume geral",this,[this]{masterVolumeDialog();});
            }
            menu.addAction("Exportar animação",this,[this]{exportAnimation();});menuAt(animationMore,menu);
        });
        animationTimer.setSingleShot(true);connect(&animationTimer,&QTimer::timeout,this,[this]{auto* a=currentAnimation();if(!a){stopAnimation();return;}if(!a->video&&!a->timeline.advance(animationCursor,animationDirection)){stopAnimation();return;}showPlaybackFrame();});
    }
    struct OutputFrame{int index=0,duration=1;};
    std::vector<OutputFrame> outputFrames(const AnimationProject& a)const{
        std::vector<OutputFrame> frames;
        if(a.video){auto boundaries=videoBoundaries(a);for(size_t i=1;i<boundaries.size();++i)frames.push_back({boundaries[i-1],boundaries[i]-boundaries[i-1]});}
        else for(int i:a.timeline.exportOrder())frames.push_back({i,a.timeline.frames[i].duration});
        return frames;
    }
    QImage renderOutput(const AnimationProject& a,int index,QSize size,bool transparent){
        return a.video?renderVideo(a,index,size,transparent):renderCel(a.timeline.frames[index].cel,size,transparent);
    }
    bool exportAnimationPng(const QString& path,bool transparent,std::function<bool(int,int)> progress={}){
        auto* a=currentAnimation();if(!a)return false;auto& t=a->timeline;auto order=outputFrames(*a);QVector<paint::AnimatedPngFrame> frames;for(auto frame:order)frames.append(paint::AnimatedPngFrame{frame.duration});
        return paint::writeAnimatedPng(path,frames,t.fps,t.playback!=paint::PlaybackMode::Once,[&](int i){
            if(progress&&!progress(i,int(order.size())))return QImage{};const auto& doc=t.frames[0].cel.doc;return renderOutput(*a,order[i].index,QSize(doc.width,doc.height),transparent);
        });
    }
    bool exportAnimationVideo(const QString& path,const QString& ffmpeg,std::function<bool(int,int)> progress={},int quality=23,int percent=100){
        auto* a=currentAnimation();if(!a||ffmpeg.isEmpty())return false;auto& t=a->timeline;auto order=outputFrames(*a);
        if(order.empty())return false;QTemporaryDir folder;if(!folder.isValid())return false;
        const auto& doc=t.frames.front().cel.doc;bool mov=path.endsWith(".mov",Qt::CaseInsensitive);const QString tempOutput=folder.filePath(mov?"result.mov":"result.mp4");
        const QSize size(std::max(1,doc.width*percent/100),std::max(1,doc.height*percent/100));
        const QString wave=folder.filePath("audio.wav");bool withAudio=a->video&&a->audio.clipCount()>0;
        if(withAudio){QStringList missing;auto pcm=paint::mixAudio(a->audio,a->duration(),&missing);if(!missing.isEmpty()){notice("Localize os áudios ausentes antes de exportar.");return false;}if(pcm.isEmpty()||!paint::writeWave(wave,pcm))return false;}
        // Stream exactly one image for each timeline tick. Avoid concat's default 25fps timestamps,
        // which can lose or lengthen single-tick frames at other FPS values.
        QStringList args{"-hide_banner","-loglevel","error","-y","-f","rawvideo","-pixel_format","rgba","-video_size",
            QString("%1x%2").arg(size.width()).arg(size.height()),"-framerate",QString::number(t.fps),"-i","pipe:0"};
        if(withAudio)args<<QStringList{"-i",wave,"-map","0:v:0","-map","1:a:0","-c:a","aac","-b:a","192k","-shortest"};else args<<"-an";
        args<<QStringList{"-vf","pad=ceil(iw/2)*2:ceil(ih/2)*2","-c:v","libx264","-crf",QString::number(quality),"-pix_fmt","yuv420p","-movflags","+faststart",tempOutput};
        QProcess process;process.start(ffmpeg,args);
        if(!process.waitForStarted(5000))return false;
        auto fail=[&]{process.kill();process.waitForFinished(1000);return false;};
        int total=0;for(auto frame:order)total+=frame.duration;
        int tick=0;
        for(auto frame:order){
            auto image=renderOutput(*a,frame.index,size,false).convertToFormat(QImage::Format_RGBA8888);
            if(image.isNull())return fail();const qsizetype size=image.sizeInBytes();
            for(int hold=0;hold<frame.duration;++hold){
                if(progress&&!progress(tick,total+1))return fail();
                // Bound Qt's pending write buffer even for large frames. Each chunk is read from the same cel.
                qsizetype at=0;
                while(at<size){
                    if(process.state()!=QProcess::Running)return fail();
                    const qint64 length=std::min<qint64>(1024*1024,size-at);
                    const qint64 written=process.write(reinterpret_cast<const char*>(image.constBits())+at,length);
                    if(written<=0)return fail();at+=written;
                    while(process.bytesToWrite()>4*1024*1024){
                        if(!process.waitForBytesWritten(250)&&process.state()!=QProcess::Running)return fail();
                        if(progress&&!progress(tick,total+1))return fail();
                    }
                }
                ++tick;
            }
        }
        process.closeWriteChannel();
        while(!process.waitForFinished(150)){if(progress&&!progress(total,total+1))return fail();}
        if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0)return false;
        QFile input(tempOutput);QSaveFile output(path);if(!input.open(QIODevice::ReadOnly)||!output.open(QIODevice::WriteOnly))return false;
        while(!input.atEnd()){auto bytes=input.read(1024*1024);if(bytes.isEmpty()||output.write(bytes)!=bytes.size())return false;}return output.commit();
    }
    void exportAnimation(){
        auto* a=currentAnimation();if(!a||animationPlaying)return;closePanel();rememberCurrentArtwork();
        QDialog dialog(this);dialog.setWindowTitle("Exportar animação");auto* l=col(&dialog,12,8);auto* f=new QFormLayout;l->addLayout(f);
        const QString ffmpeg=paint::ffmpegPath();auto* format=new QComboBox;format->addItems({"PNG animado (APNG)","Sequência PNG","Vídeo MP4","Vídeo MOV"});f->addRow("Formato",format);
        auto* resolution=new QComboBox;resolution->addItems({"Original (100%)","Metade (50%)"});f->addRow("Resolução do vídeo",resolution);
        auto* quality=new QComboBox;quality->addItems({"Alta","Normal","Pequeno"});quality->setCurrentIndex(1);f->addRow("Qualidade do vídeo",quality);
        auto* alpha=new QCheckBox("Fundo transparente");alpha->setChecked(true);l->addWidget(alpha);auto* hint=label("","muted");hint->setWordWrap(true);l->addWidget(hint);
        auto update=[=]{bool movie=format->currentIndex()>=2;alpha->setEnabled(!movie);resolution->setEnabled(movie);quality->setEnabled(movie);
            hint->setText(movie?(ffmpeg.isEmpty()?"Vídeo requer FFmpeg no PATH ou ao lado do executável.":"Exporta um ciclo da animação com áudio, quando presente."):(format->currentIndex()==1?"Imagens numeradas e arquivo de duração / FPS (sem áudio).":"Arquivo animado com duração, transparência e repetição (sem áudio)."));};connect(format,&QComboBox::currentIndexChanged,&dialog,update);update();
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);l->addWidget(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted)return;int mode=format->currentIndex();bool transparent=alpha->isChecked();
        if(mode>=2&&ffmpeg.isEmpty()){QMessageBox::information(this,"Vídeo","Instale FFmpeg e adicione-o ao PATH ou coloque o executável ao lado do programa. APNG e PNG não exigem componentes extras.");return;}
        QString path=mode==1?QFileDialog::getExistingDirectory(this,"Pasta para sequência PNG"):QFileDialog::getSaveFileName(this,"Salvar animação",QString::fromStdWString(gallery.get(currentArtwork).name)+(mode==0?".png":mode==3?".mov":".mp4"),mode==0?"PNG animado (*.png *.apng)":mode==3?"Vídeo MOV (*.mov)":"Vídeo MP4 (*.mp4)");if(path.isEmpty())return;
        // Save to a new subfolder to avoid overwriting other frames.
        QProgressDialog progress("Exportando animação…","Cancelar",0,int(a->timeline.frames.size()),this);progress.setWindowModality(Qt::WindowModal);progress.setMinimumDuration(0);
        auto updateProgress=[&](int n,int total){progress.setMaximum(total);progress.setValue(n);QApplication::processEvents(QEventLoop::ExcludeSocketNotifiers);return !progress.wasCanceled();};
        bool ok=false;
        if(mode==0)ok=exportAnimationPng(path,transparent,updateProgress);
        else if(mode>=2)ok=exportAnimationVideo(path,ffmpeg,updateProgress,quality->currentIndex()==0?18:quality->currentIndex()==2?28:23,resolution->currentIndex()==0?100:50);
        else{
            auto& t=a->timeline;QString root=QDir(path).filePath("Paint-animacao-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz"));QDir dir;
            if(dir.mkpath(root)){ok=true;QJsonArray durations;const auto order=outputFrames(*a);const auto& doc=t.frames[0].cel.doc;for(int i=0;i<int(order.size());++i){if(!updateProgress(i,int(order.size()))){ok=false;break;}const auto& frame=order[i];QString name=QString("quadro_%1.png").arg(i+1,4,10,QChar('0'));auto image=renderOutput(*a,frame.index,{doc.width,doc.height},transparent);if(image.isNull()||!image.save(QDir(root).filePath(name))){ok=false;break;}durations.append(QJsonObject{{"arquivo",name},{"duracaoQuadros",frame.duration}});}
                if(ok)ok=writeJson(QDir(root).filePath("animacao.json"),{{"fps",t.fps},{"reproducao",int(t.playback)},{"quadros",durations}});if(!ok)QDir(root).removeRecursively();}
        }
        progress.close();if(ok)notice("Animação exportada.");else if(!progress.wasCanceled())QMessageBox::warning(this,"Exportar animação","Não foi possível exportar a animação.");
    }
    void buildEditor(){
        editor=block("editor");auto* l=col(editor,0,0);
        editorMiddle=block();middleLayout=row(editorMiddle,0,0);
        canvas=new Canvas;middleLayout->addWidget(canvas,1);l->addWidget(editorMiddle,1);buildAnimationBar(l);
        canvas->lassoMode=[this]{return optionValues.value("lasso.mode",1).toInt();};
        canvas->wandClicked=[this](QPointF point){selectWandPreview(point);};
        canvas->bucketMode=[this]{return std::clamp(optionValues.value("bucket.mode",0).toInt(),0,3);};
        canvas->bucketContinuous=[this]{return optionValues.value("bucket.continuous",false).toBool();};
        canvas->bucketPaint=[this](QPointF point,const QPolygonF& polygon){if(activeTool==9&&!filterMode)applyBucketPreview(point,polygon);};
        canvas->bucketFinished=[this]{updateLayers();refreshReference();commitHistory();galleryAutosave.start();};
        canvas->rasterBegin=[this](QPointF point){return beginRasterGesture(point);};
        canvas->rasterMove=[this](QPointF point){moveRasterGesture(point);};
        canvas->rasterEnd=[this](QPointF point){finishRasterGesture(point);};
        canvas->rasterCancel=[this]{cancelRasterGesture();};
        canvas->brushQuickEyedropper=true;
        eyedropperLayerTarget=button("","layers");eyedropperLayerTarget->setParent(canvas);eyedropperLayerTarget->setObjectName("eyedropperLayerTarget");eyedropperLayerTarget->hide();
        connectButton(eyedropperLayerTarget,[this]{
            for(const auto& layer:document.layers)if(layer.id==eyedropperTargetId){document.active=layer.id;updateLayers();break;}
            eyedropperLayerTarget->hide();canvas->setFocus();
        });
        canvas->colorSampled=[this](QColor color,int layer,QPointF local,bool layerOnly){applyEyedropperSample(color,layer,local,layerOnly);};
        canvas->frameSelectionChanged=[this]{if(activePanel=="Divisor de quadros"){closePanel();framesPanel();}};
        canvas->frameAddRequested=[this]{if(activePanel!="Divisor de quadros"){optionValues["frames.mode"]=0;framesPanel();}};
        canvas->textSelected=[this](int){if(activePanel=="Texto")closePanel();textPanel();};
        canvas->textEmptyClicked=[this](QPointF point){
            QMenu menu(canvas);auto* add=menu.addAction(icon("plus"),"Adicionar texto");if(menu.exec(QCursor::pos())==add)addTextDraft(point);
        };
        // Keep only the seven quick tools, floating in the upper-right corner.
        quickTools=block("quickTools");quickTools->setParent(canvas);quickTools->setAttribute(Qt::WA_StyledBackground,true);auto* h=row(quickTools,4,5);
        auto addQuick=[&](QString name,QString glyph,std::function<void()> fn){auto* b=tool(name,glyph);h->addWidget(b);connectButton(b,fn);};
        addQuick("Visualização","maximize",[this]{viewPanel();});addQuick("Seleção","square-dashed",[this]{selectionPanel();});
        addQuick("Estabilizador","activity",[this]{stabilizerPanel();});
        shapeQuick=tool("Formas","shapes");h->addWidget(shapeQuick);connectButton(shapeQuick,[this]{shapePanel();});addQuick("Régua","ruler",[this]{rulerPanel();});
        addQuick("Materiais","images",[this]{materialsPanel();});addQuick("Preferências","settings-2",[this]{settingsPanel();});
        // Float above the viewport, not in a full-height column that displaces the canvas.
        rail=block("rail");rail->setParent(canvas);rail->setAttribute(Qt::WA_StyledBackground,true);
        rail->setFixedSize(58,578);railLayout=col(rail,3,0);
        toolGroup=new QButtonGroup(this);toolGroup->setExclusive(true);
        for(int i=0;i<15;++i){auto* b=new RailButton(i);railLayout->addWidget(b,0,Qt::AlignHCenter);toolGroup->addButton(b,i);}
        connect(toolGroup,&QButtonGroup::idClicked,this,[this](int i){chooseTool(i);});
        canvas->resized=[this]{placeEditorOverlays();};
        sizeControls=block("sizeControls");sizeControls->setParent(canvas);sizeControls->setAttribute(Qt::WA_StyledBackground,true);auto* cl=row(sizeControls,6,24);
        sizeControls->setFixedHeight(48);cl->addStretch();
        auto makeStep=[&](QString title,QString glyph,std::function<void()> fn){
            auto* t=tool(title,glyph);t->setIcon(icon(glyph,ink));t->setIconSize({19,19});t->setFixedSize(26,28);t->setMinimumSize(26,28);
            connectButton(t,fn);return t;
        };
        sizeBox=new QDoubleSpinBox;sizeBox->setObjectName("compactValue");sizeBox->setAccessibleName("Espessura do pincel");
        sizeBox->setDecimals(1);sizeBox->setRange(.1,1000);sizeBox->setValue(3);sizeBox->setSuffix(" px");sizeBox->setSingleStep(.1);sizeBox->setButtonSymbols(QAbstractSpinBox::NoButtons);sizeBox->setAlignment(Qt::AlignCenter);sizeBox->setFixedWidth(74);
        auto* ss=new QSlider(Qt::Horizontal);ss->setObjectName("compactSlider");ss->setAccessibleName("Espessura do pincel");ss->setRange(0,10000);ss->setValue(thicknessPosition(3));ss->setFixedWidth(150);
        auto* left=row(nullptr,0,5);left->addWidget(makeStep("Diminuir espessura","minus",[this]{sizeBox->stepDown();}));left->addWidget(sizeBox);left->addWidget(ss);left->addWidget(makeStep("Aumentar espessura","plus",[this]{sizeBox->stepUp();}));cl->addLayout(left);
        opacityBox=new QSpinBox;opacityBox->setObjectName("compactValue");opacityBox->setAccessibleName("Opacidade da cor");opacityBox->setRange(0,100);opacityBox->setValue(100);opacityBox->setSuffix("%");opacityBox->setSingleStep(1);opacityBox->setButtonSymbols(QAbstractSpinBox::NoButtons);opacityBox->setAlignment(Qt::AlignCenter);opacityBox->setFixedWidth(59);
        auto* os=new QSlider(Qt::Horizontal);os->setObjectName("compactSlider");os->setAccessibleName("Opacidade da cor");os->setRange(0,100);os->setValue(100);os->setFixedWidth(150);
        auto* right=row(nullptr,0,5);right->addWidget(makeStep("Diminuir opacidade","minus",[this]{opacityBox->stepDown();}));right->addWidget(opacityBox);right->addWidget(os);right->addWidget(makeStep("Aumentar opacidade","plus",[this]{opacityBox->stepUp();}));cl->addLayout(right);cl->addStretch();
        canvas->brushSizeChanged=[this](double value){sizeBox->setValue(value);};
        connect(sizeBox,&QDoubleSpinBox::valueChanged,this,[=](double v){brushSize=qRound(v*10);canvas->cursorSize=v;canvas->update();QSignalBlocker sb(ss);ss->setValue(thicknessPosition(v));updateSpecialGuide();});
        connect(ss,&QSlider::valueChanged,this,[=](int v){sizeBox->setValue(thicknessAt(v));});
        connect(opacityBox,&QSpinBox::valueChanged,this,[=](int v){opacity=v;canvas->selectionBrushOpacity=v;os->setValue(v);updateSwatch();});
        connect(os,&QSlider::valueChanged,opacityBox,&QSpinBox::setValue);
        bottomDock=block("bottomDock");bottomDock->setParent(canvas);bottomDock->setAttribute(Qt::WA_StyledBackground,true);bottomDock->setFixedHeight(58);auto* b=row(bottomDock,0,0);
        auto addDock=[&](QString name,QString glyph,std::function<void()> fn){
            auto* t=tool(name,glyph);t->setObjectName("bottomAction");t->setIconSize({28,28});t->setFixedSize(56,46);
            auto* cell=block("dockCell");auto* layout=row(cell,0,0);layout->addWidget(t,0,Qt::AlignCenter);b->addWidget(cell,1);connectButton(t,fn);return t;
        };
        auto heldTool=std::make_shared<bool>(false);
        quickToggle=addDock("Lápis / Borracha","pencil",[this,heldTool]{if(*heldTool)return;closePanel();selectTool(lastQuickTool==4?5:4);canvas->setFocus();});quickToggle->setObjectName("quickTool");quickToggle->setIconSize({35,35});updateQuickToggle();
        auto* quickHold=new QTimer(quickToggle);quickHold->setSingleShot(true);
        connect(quickToggle,&QAbstractButton::pressed,this,[=]{*heldTool=false;quickHold->start(550);});
        connect(quickHold,&QTimer::timeout,this,[=]{if(quickToggle->isDown()){*heldTool=true;toolsPanel();}});
        connect(quickToggle,&QAbstractButton::released,quickHold,&QTimer::stop);
        quickToggle->setContextMenuPolicy(Qt::CustomContextMenu);connect(quickToggle,&QWidget::customContextMenuRequested,this,[this]{toolsPanel();});
        brushDock=addDock("Tipo de pincel","paintbrush",[this]{openToolOptions(activeTool);});brushDock->setObjectName("brushTip");brushDock->setIconSize({31,31});updateBrushPreview();
        colorDock=addDock("Cor","palette",[this]{colorPanel();});updateSwatch();
        hideDock=addDock("Ocultar barras","chevron-down",[this]{setBarsHidden(!barsHidden);});hideDock->setObjectName("hideBars");
        undoDock=addDock("Desfazer","undo-2",[this]{stepHistory(false);});
        redoDock=addDock("Refazer","redo-2",[this]{stepHistory(true);});
        historyTimer.setSingleShot(true);connect(&historyTimer,&QTimer::timeout,this,[this]{commitHistory();});updateHistoryButtons();
        layersDock=addDock("Camadas","layers",[this]{layersPanel();});
        auto* back=addDock("Voltar","chevron-left",[this]{backPanel();});back->setObjectName("backDock");
        quickTools->show();sizeControls->show();bottomDock->show();placeEditorOverlays();
        // Preserve access to the existing popup mode without adding a ninth dock button.
        canvas->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(canvas,&QWidget::customContextMenuRequested,this,[this](const QPoint& point){
            if(activeTool==4&&quickEyedropper&&canvas->artworkRect().contains(canvas->canvasPoint(point)))return;
            if(!filterMode&&toolPosition==2&&!barsHidden)toolsPanel();
        });
        auto shortcut=[&](QString key,std::function<void()> fn){auto* s=new QShortcut(QKeySequence(key),editor);editableShortcuts[key]=s;s->setContext(Qt::WidgetWithChildrenShortcut);connect(s,&QShortcut::activated,this,[this,key,fn]{if(animationPlaying){if(key=="Esc"||key=="Ctrl+Space")stopAnimation();return;}if(!filterMode||key=="Esc")fn();});};
        shortcut("T",[this]{toolsPanel();});shortcut("B",[this]{if(canvas->hasFocus())selectTool(4);});shortcut("E",[this]{if(canvas->hasFocus())selectTool(5);});shortcut("L",[this]{layersPanel();});shortcut("C",[this]{colorPanel();});shortcut("Esc",[this]{if(canvas->cancelEyedropper())return;if(eyedropperLayerTarget&&eyedropperLayerTarget->isVisible()){eyedropperLayerTarget->hide();return;}if(filterMode||dock->isVisible()||(layerWindow&&layerWindow->isVisible())||(optionWindow&&optionWindow->isVisible()))closePanel();else backPanel();});
        shortcut("Shift+/",[this]{
            QDialog dialog(this);dialog.setWindowTitle("Atalhos de teclado");auto* l=col(&dialog,12,8);auto* form=new QFormLayout;l->addLayout(form);
            for(const auto& item:QList<QPair<QString,QString>>{{"Espaço + arrastar","Mover visualização"},{"Z ou Alt + Espaço + arrastar","Zoom"},{"R ou Shift + Espaço + arrastar","Rotacionar visualização"},{"Roda / Shift + roda","Zoom / rotação"},{"Alt + Ctrl + arrastar","Espessura do pincel"},{"Botão direito","Conta-gotas rápido"},{"Ctrl + Z","Desfazer"},{"Ctrl + Y / Ctrl + Shift + Z","Refazer"},{"B / E","Pincel / borracha"},{"[ / ]","Diminuir / aumentar espessura"},{"T / L / C","Ferramentas / camadas / cor"},{"Ctrl + C / X / V","Copiar / recortar / colar"},{"Ctrl + Espaço","Reproduzir / parar animação"},{"Ctrl + Enter","Adicionar quadro / clipe"},{"Ctrl + Delete","Excluir quadro / clipe"}})form->addRow(label(item.first),label(item.second));
            auto* done=button("Fechar");l->addWidget(done);connect(done,&QPushButton::clicked,&dialog,&QDialog::accept);dialog.exec();
        });
        shortcut("Ctrl+Space",[this]{if(currentAnimation())startAnimation();});
        shortcut("Ctrl+Return",[this]{auto* a=currentAnimation();if(a){if(a->video&&videoLane>=a->drawingCount())importVideoAudio();else addAnimationFrame();}});
        shortcut("Ctrl+Delete",[this]{auto* a=currentAnimation();if(a){if(a->video)deleteVideoSelection();else removeAnimationFrame();}});
        shortcut("Ctrl+Z",[this]{stepHistory(false);});shortcut("Ctrl+Y",[this]{stepHistory(true);});shortcut("Ctrl+Shift+Z",[this]{stepHistory(true);});
        shortcut("Ctrl+C",[this]{if(canvas->hasFocus())copySelection(false);});shortcut("Ctrl+X",[this]{if(canvas->hasFocus())copySelection(true);});shortcut("Ctrl+V",[this]{if(canvas->hasFocus())pasteSelectionPanel();});shortcut("[",[this]{sizeBox->stepDown();});shortcut("]",[this]{sizeBox->stepUp();});
    }
    bool panelToggle(const QString& name){if(activePanel==name&&(dock->isVisible()||(layerWindow&&layerWindow->isVisible())||(optionWindow&&optionWindow->isVisible()))){closePanel();canvas->setFocus();return true;}return false;}
    void updateSwatch(){if(colorDock){colorDock->setIcon(QIcon(colorTile(selectedColor(),{28,28})));colorDock->setIconSize({28,28});}}
    void toolsPanel(){
        if(panelToggle("Ferramentas"))return;auto* w=block("panel");auto* l=col(w,12);auto* g=new QGridLayout;g->setSpacing(6);
        for(int i=0;i<15;++i){auto* b=new QToolButton;b->setIcon(icon(tools[i].glyph));b->setIconSize({25,25});b->setText(QString::fromUtf8(tools[i].name));b->setToolTip(b->text());b->setToolButtonStyle(!prefOn("labels")?Qt::ToolButtonIconOnly:columns==1?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonTextUnderIcon);b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);b->setMinimumHeight(34);b->setCheckable(true);b->setChecked(i==activeTool);g->addWidget(b,i/columns,i%columns);connectButton(b,[this,i]{closePanel();chooseTool(i);});}
        l->addLayout(g);l->addStretch();showPanel("Ferramentas",w,columns==1?270:415,Qt::LeftDockWidgetArea);
    }
    void editTipPattern(const QString& prefix){
        QDialog dialog(this);dialog.setWindowTitle("Padrão da ponta");auto* l=col(&dialog,12,7);auto* editor=new TipPatternEditor;
        editor->setPattern(readImageData(QJsonValue(optionValues.value(prefix+"patternImage").toString())));l->addWidget(editor,0,Qt::AlignHCenter);
        auto* controls=row();l->addLayout(controls);auto* width=new QSpinBox;width->setRange(1,64);width->setValue(12);controls->addWidget(label("Espessura"));controls->addWidget(width);auto* erase=new QCheckBox("Borracha");controls->addWidget(erase);
        connect(width,&QSpinBox::valueChanged,&dialog,[=](int n){editor->thickness=n;});connect(erase,&QCheckBox::toggled,&dialog,[=](bool b){editor->erase=b;});
        auto* actions=row();l->addLayout(actions);auto* import=button("Importar PNG");auto* clear=button("Limpar");auto* save=button("Salvar","check",true);auto* cancel=button("Cancelar");
        for(auto* b:{import,clear,save,cancel})actions->addWidget(b);
        connect(import,&QPushButton::clicked,&dialog,[editor,&dialog]{auto path=QFileDialog::getOpenFileName(&dialog,"Padrão",{},"Imagens (*.png *.jpg *.webp)");if(path.isEmpty())return;QImageReader reader(path);reader.setScaledSize({128,128});auto image=reader.read();if(!image.isNull())editor->setPattern(image);});
        connect(clear,&QPushButton::clicked,&dialog,[=]{editor->setPattern({});});
        connect(save,&QPushButton::clicked,&dialog,&QDialog::accept);connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
        if(dialog.exec()==QDialog::Accepted){optionValues[prefix+"patternImage"]=imageData(editor->pattern());savePrefs();updateBrushPreview();}
    }
    void brushPanel(){
        const int mode=strokeModeForTool(activeTool);
        const bool blur=mode==7,smudge=mode==6,eraser=mode==5,textured=mode!=4,softTool=blur||smudge;
        const QString panelName=blur?"Desfoque":smudge?"Borrar":eraser?"Borrachas":"Pincéis";
        if(panelToggle(panelName))return;
        int* selectedIndex=blur?&blurIndex:smudge?&smudgeIndex:eraser?&eraserIndex:&brushIndex;
        bool* customActive=blur?&customBlurActive:smudge?&customSmudgeActive:eraser?&customEraserActive:&customBrushActive;
        QVector<int>* customCollection=blur?&customBlurs:smudge?&customSmudges:eraser?&customErasers:&customBrushes;
        const QString family=strokeFamily(mode);
        auto* w=block("brushEditor");auto* root=row(w,4,8);
        auto* library=block("brushLibraryDark");auto* lib=col(library,6,5);root->addWidget(library,37);
        auto* collections=new QButtonGroup(w);collections->setExclusive(true);auto* collectionRow=row(nullptr,0,4);lib->addLayout(collectionRow);
        for(int i=0;i<2;++i){auto* b=button(i==0?"Básicos":"Personalizados");b->setObjectName("brushTab");b->setCheckable(true);b->setChecked(i==int((*customActive)));collections->addButton(b,i);collectionRow->addWidget(b,1);}
        auto* search=new QLineEdit;search->setPlaceholderText(softTool?"Buscar ponta":eraser?"Buscar borracha":"Buscar pincel");search->setClearButtonEnabled(true);lib->addWidget(search);auto* onlyFavorites=new QCheckBox("Somente favoritos");lib->addWidget(onlyFavorites);
        auto* list=new QListWidget;list->setObjectName("brushCatalog");list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);lib->addWidget(list,1);
        auto* options=block("panel");auto* opt=col(options,2,6);root->addWidget(options,63);
        auto newId=[=](int base){int id=100+baseTip(base);while(customCollection->contains(id))id+=100;return id;};
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list,&QWidget::customContextMenuRequested,w,[=](QPoint point){
            auto* item=list->itemAt(point);if(!item)return;const int i=item->data(Qt::UserRole).toInt();bool custom=collections->checkedId()==1;
            const QString prefix=QString("%1.%2.%3.").arg(family).arg(custom?"custom":"basic").arg(i);
            QMenu menu;
            menu.addAction(optionValues.value(prefix+"favorite",false).toBool()?"Remover dos favoritos":"Adicionar aos favoritos",this,[=]{optionValues[prefix+"favorite"]=!optionValues.value(prefix+"favorite",false).toBool();savePrefs();closePanel();brushPanel();});
            menu.addAction("Editar padrão da ponta",this,[=]{editTipPattern(prefix);closePanel();brushPanel();});
            menu.addAction("Duplicar ponta como personalizada",this,[=]{const int id=newId(i);const QString dest=QString("%1.custom.%2.").arg(family).arg(id);const auto snapshot=optionValues;for(auto it=snapshot.cbegin();it!=snapshot.cend();++it)if(it.key().startsWith(prefix))optionValues[dest+it.key().mid(prefix.size())]=it.value();optionValues[dest+"name"]=optionValues.value(prefix+"name",brushes[baseTip(i)]).toString()+" cópia";(*customCollection).append(id);(*selectedIndex)=id;(*customActive)=true;savePrefs();closePanel();brushPanel();});
            menu.addAction("Exportar ajustes da ponta",this,[=]{auto path=QFileDialog::getSaveFileName(this,"Exportar ponta","ponta.paintbrush","Ponta Paint (*.paintbrush)");if(path.isEmpty())return;QVariantMap data;for(auto it=optionValues.cbegin();it!=optionValues.cend();++it)if(it.key().startsWith(prefix))data[it.key().mid(prefix.size())]=it.value();if(!writeJson(path,QJsonObject{{"format","PaintInterface-brush-1"},{"family",family},{"base",baseTip(i)},{"settings",QJsonObject::fromVariantMap(data)}}))notice("Falha ao exportar ponta.");});
            menu.addAction("Importar ajustes para ponta personalizada",this,[=]{auto path=QFileDialog::getOpenFileName(this,"Importar ponta",{},"Ponta Paint (*.paintbrush)");if(path.isEmpty())return;auto data=readJson(path);if(data.value("format").toString()!="PaintInterface-brush-1"||data.value("family").toString()!=family){notice("Formato ou família incompatível.");return;}const int base=data.value("base").toInt(-1);if(base<0||base>=brushes.size()){notice("Ponta inválida.");return;}const int id=newId(base);const QString dest=QString("%1.custom.%2.").arg(family).arg(id);auto values=data.value("settings").toObject().toVariantMap();for(auto it=values.cbegin();it!=values.cend();++it)if(it.key().size()<100)optionValues[dest+it.key()]=it.value();(*customCollection).append(id);(*selectedIndex)=id;(*customActive)=true;savePrefs();closePanel();brushPanel();});
            menu.exec(list->viewport()->mapToGlobal(point));
        });

        auto* head=row(nullptr,0,5);opt->addLayout(head);
        auto* name=label(brushes[baseTip(*selectedIndex)],"section");head->addWidget(name,1);
        auto* collapse=tool("Ocultar ajustes","chevron-down");collapse->setFixedSize(27,26);collapse->setMinimumSize(27,26);head->addWidget(collapse);
        auto* preview=new QLabel;preview->setAlignment(Qt::AlignCenter);preview->setMinimumHeight(88);preview->setStyleSheet(eraser?"background:#0b0e13;border-radius:5px;":"background:#f8fafb;border-radius:5px;");opt->addWidget(preview);
        if(blur)preview->setToolTip("Amostra ilustrativa: bordas originais à esquerda e suavizadas à direita");
        auto* advanced=block("panel");auto* adv=col(advanced,0,5);opt->addWidget(advanced,1);
        auto* tabs=new QButtonGroup(w);tabs->setExclusive(true);auto* tabRow=row(nullptr,0,3);adv->addLayout(tabRow);
        const QStringList names={"Básico","Afinamento","Forma","Variação",textured?"Textura":"Tipo","Dinâmica","Ajustes"};
        for(int i=0;i<names.size();++i){auto* b=button(names[i]);b->setObjectName("brushTab");b->setCheckable(true);b->setChecked(i==0);tabs->addButton(b,i);tabRow->addWidget(b,1);}
        auto* scroll=new QScrollArea;scroll->setObjectName("brushScroll");scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);adv->addWidget(scroll,1);
        auto* params=block("panel");auto* pl=col(params,2,5);scroll->setWidget(params);
        opt->addWidget(divider());
        auto* quick=block("panel");auto* ql=col(quick,0,4);opt->addWidget(quick);
        auto key=[this,mode]{return strokeProfileKey(mode);};
        auto defaultSize=[this,mode](int i)->double{return strokeDefaultSize(mode,i);};
        auto brushName=[=]{return optionValues.value(key()+"name",brushes[baseTip(*selectedIndex)]).toString();};
        auto stroke=[eraser,smudge,blur](int id,double width,int amplitude,QColor color,bool large){
            QPixmap pm(large?420:150,large?88:24);pm.fill(large?QColor(eraser?"#0b0e13":"#f8fafb"):QColor(Qt::transparent));
            QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
            if(large&&!eraser){for(int y=0;y<pm.height();y+=11)for(int x=0;x<pm.width();x+=11)if((x/11+y/11)%2)p.fillRect(x,y,11,11,QColor("#ebedf0"));}
            color.setAlpha(std::clamp(amplitude,0,100)*255/100);QPainterPath path;
            qreal W=pm.width(),H=pm.height();path.moveTo(W*.06,H*.65);path.cubicTo(W*.25,H*.05,W*.61,H*.94,W*.94,H*.28);
            const qreal penWidth=std::clamp(width,0.5,large?32.0:9.0);
            if(blur&&large){
                // A synthetic before/after sample of a sharp edge softened by the tip.
                // This is a UI preview only; the document pixels are not modified.
                const QColor light("#c6d6e5"),dark("#455b78");
                const qreal softness=std::clamp((width+6.0)*(id==1?0.65:1.0)*amplitude/100.0,0.0,22.0);
                for(int band=0;band<4;++band){
                    const qreal y=band*H/4;
                    p.fillRect(QRectF(0,y,W*.5,H/4),band%2?dark:light);
                }
                if(softness<0.1){
                    for(int band=0;band<4;++band)p.fillRect(QRectF(W*.5,band*H/4,W*.5,H/4),band%2?dark:light);
                }else{
                    QLinearGradient grad(0,0,0,H);
                    const qreal edge=std::min(softness/H,.12);
                    grad.setColorAt(0,light);
                    for(int band=1;band<4;++band){
                        const qreal t=band*.25;
                        grad.setColorAt(t-edge,band%2?light:dark);
                        grad.setColorAt(t+edge,band%2?dark:light);
                    }
                    grad.setColorAt(1,dark);p.fillRect(QRectF(W*.5,0,W*.5,H),grad);
                }
                p.setPen(QPen(QColor("#f8fafb"),1));p.drawLine(QPointF(W*.5,0),QPointF(W*.5,H));p.end();return pm;
            }
            if(smudge&&large){
                // Illustrative tip preview, not a rendering of the drawing engine.
                p.fillRect(QRectF(0,0,W*.52,H),QColor("#b4c5d8"));
                p.fillRect(QRectF(W*.52,0,W*.48,H),QColor("#586f92"));
                for(int j=6;j>=0;--j){QColor sample("#8299b5");sample.setAlpha((j==0?150:23)*std::clamp(amplitude,0,100)/100);p.setPen(QPen(sample,penWidth+j*2,Qt::SolidLine,Qt::RoundCap));p.drawPath(path);}
                p.end();return pm;
            }
            if(id==0||id==2||id==3||(id>=6&&id<=9)){QColor edge=color;edge.setAlpha(color.alpha()/5);p.setPen(QPen(edge,penWidth+2,Qt::SolidLine,Qt::RoundCap));p.drawPath(path);}
            p.setPen(QPen(color,penWidth,Qt::SolidLine,Qt::RoundCap));p.drawPath(path);p.end();return pm;
        };
        auto previewStroke=[=]{name->setText(brushName());preview->setPixmap(stroke(baseTip(*selectedIndex),sizeBox->value(),opacityBox->value(),eraser?QColor("#edf2f7"):ink,true));};
        auto addQuick=[&](QString title,QString option,double lo,double hi,double step,QString suffix,QDoubleSpinBox* external,QSpinBox* externalInt){
            auto* r=row(nullptr,0,5);ql->addLayout(r);auto* lbl=label(title);lbl->setMinimumWidth(76);r->addWidget(lbl);
            auto* minus=tool("Diminuir "+title,"minus");minus->setObjectName("visualStep");minus->setFixedSize(24,26);minus->setMinimumSize(24,26);r->addWidget(minus);
            auto* v=new QDoubleSpinBox;v->setObjectName("visualValue");v->setRange(lo,hi);v->setDecimals(step<1?1:0);v->setSingleStep(step);v->setSuffix(suffix);v->setButtonSymbols(QAbstractSpinBox::NoButtons);v->setAlignment(Qt::AlignCenter);v->setFixedWidth(68);v->setValue(external?external->value():externalInt->value());r->addWidget(v);
            auto* sl=new QSlider(Qt::Horizontal);sl->setObjectName("visualSlider");sl->setRange(external?0:qRound(lo/step),external?10000:qRound(hi/step));sl->setValue(external?thicknessPosition(v->value()):qRound(v->value()/step));r->addWidget(sl,1);
            auto* plus=tool("Aumentar "+title,"plus");plus->setObjectName("visualStep");plus->setFixedSize(24,26);plus->setMinimumSize(24,26);r->addWidget(plus);
            connect(minus,&QToolButton::clicked,v,&QDoubleSpinBox::stepDown);connect(plus,&QToolButton::clicked,v,&QDoubleSpinBox::stepUp);
            connect(sl,&QSlider::valueChanged,v,[=](int i){v->setValue(external?thicknessAt(i):i*step);});
            connect(v,&QDoubleSpinBox::valueChanged,w,[=](double n){
                QSignalBlocker guard(sl);sl->setValue(external?thicknessPosition(n):qRound(n/step));optionValues[key()+option]=n;
                if(external)external->setValue(n);else externalInt->setValue(qRound(n));previewStroke();
            });
            if(external)connect(external,&QDoubleSpinBox::valueChanged,v,[=](double n){if(w->isVisible())v->setValue(n);});
            else connect(externalInt,&QSpinBox::valueChanged,v,[=](int i){if(w->isVisible())v->setValue(i);});
        };
        addQuick("Espessura","size",.1,1000,.1," px",sizeBox,nullptr);
        addQuick("Opacidade","opacity",0,100,1,"%",nullptr,opacityBox);
        auto rebuild=std::make_shared<std::function<void(int)>>();std::weak_ptr<std::function<void(int)>> weakRebuild=rebuild;
        *rebuild=[=](int tab){
            replaceVisualBody(params);
            auto* body=block("panel");auto* c=col(body,0,5);pl->addWidget(body);
            const QString k=key()+QString::number(tab)+".";
            auto slider=[&](QString id,QString title,int val=0,int lo=0,int hi=100,QString suffix="%"){return visualSlider(c,k+id,title,lo,hi,val,suffix,previewStroke);};
            auto check=[&](QString id,QString title,bool val=false){visualToggle(c,k+id,title,val);};
            auto select=[&](QString id,QString title,QStringList values){auto* form=new QFormLayout;c->addLayout(form);choice(form,k+id,title,values);};
            auto section=[&](QString title){c->addWidget(divider());c->addWidget(label(title,"section"));};
            if(tab==0){
                slider("startSize","Espessura do início",eraser?70:0);slider("endSize","Espessura do fim",eraser?70:0);
                slider("startOpacity","Opacidade do início",eraser?1:100);slider("endOpacity","Opacidade do fim",100);check("fadeEnd","Forçar afinamento no fim");
            }else if(tab==1){
                select("blurShape","Forma de desfoque",{"Desativada","Suave"});slider("blur","Grau de desfoque");slider("begin","Desfoque inicial");slider("middle","Desfoque intermediário");slider("end","Desfoque final");slider("jitter","Variação de desfoque");buildStrokeControls(c,key(),true,false,previewStroke);
            }else if(tab==2){
                select("pattern",softTool?"Padrão da ponta":eraser?"Padrão da borracha":"Padrão do pincel",{"Redondo","Elíptico","Texturizado"});slider("spacing","Espaçamento",5,1,200);slider("patternOpacity","Opacidade do padrão",100);
                if(!softTool)check("saturation","Limitar acúmulo de opacidade",true);check("decrease","Reduzir opacidade");slider("angle","Ângulo inicial",0,-180,180,"°");
                check("rotation","Acompanhar rotação");slider("aspect","Proporção",0,-100,100);check("aa","Suavização de bordas",true);if(!softTool)check("separate","Separar traços",true);
                slider("dots","Pontos");check("addOpacity","Somar opacidade");check("constantOpacity","Opacidade constante");check("less3","Espaçamento abaixo de 3 px");check("msaa","Borda de alta qualidade (MSAA)");
                check("ellipseCenter","Vincular centro à régua elíptica");check("billboard","Billboard na régua de matriz");check("fixedThickness","Espessura fixa");check("perspective","Matriz em perspectiva");check("max30","Limitar espaçamento acima de 30 px");
            }else if(tab==3){
                slider("pos","Variação de posição");slider("size","Variação de espessura");slider("opacity","Variação de opacidade");slider("spacing","Variação de espaçamento");slider("angle","Variação de ângulo");
                check("scatter","Dispersão");check("absolute","Tamanho absoluto das partículas");slider("particle","Tamanho da partícula",5,1,100," px");slider("density","Densidade",100);slider("deviation","Desvio das partículas",0,-100,100);check("center","Ângulo baseado no centro");
            }else if(tab==4){
                if(!textured){
                auto* form=new QFormLayout;c->addLayout(form);auto* type=new QComboBox;type->addItems({"Mono","Água","Duplo","Cor"});type->setCurrentIndex(std::clamp(optionValues.value(k+"type",0).toInt(),0,3));form->addRow("Tipo de pincel",type);
                connect(type,&QComboBox::currentIndexChanged,body,[=](int i){optionValues[k+"type"]=i;if(auto f=weakRebuild.lock())(*f)(4);});
                const int t=type->currentIndex();
                if(t==0)check("separate","Separar traços",true);
                if(t==1){slider("mix","Mistura de cores");slider("wet","Umidade");slider("drag","Arrasto");}
                if(t==2){check("shadowColor","Selecionar cor da sombra");colorField(form,k+"bodyColor","Cor do corpo");check("absoluteShadow","Tamanho absoluto da sombra");slider("shadowSize","Tamanho da sombra");slider("shadowAngle","Ângulo da sombra",0,-180,180,"°");slider("shadowDistance","Distância da sombra");check("shadowTexture","Textura na sombra");}
                section("Textura");
                }
                select("texture","Padrão de textura",{"Desativado","Papel","Grão"});slider("textureOpacity","Opacidade da textura",100);slider("lower","Limite inferior da textura");check("absTexture","Tamanho absoluto da textura");slider("scale","Escala da textura",100,1,300);slider("textureAngle","Ângulo da textura",0,-180,180,"°");slider("moving","Movimento da textura");check("textureAA","Suavizar textura",true);check("invert","Inverter textura");
            }else if(tab==5){
                slider("speedSize","Velocidade — espessura",0,-100,100);slider("speedOpacity","Velocidade — opacidade",0,-100,100);slider("speedBlur","Velocidade — desfoque",0,-100,100);
                section("Pressão");slider("pressureSize","Pressão — espessura",100,-100,100);slider("pressureOpacity","Pressão — opacidade",0,-100,100);slider("pressureBlur","Pressão — desfoque",0,-100,100);
            }else{
                slider("min","Espessura mínima",0,0,1000," px");slider("max","Espessura máxima",1000,1,1000," px");
                if(!textured)select("blend","Modo de mesclagem",blendModes);auto* form=new QFormLayout;c->addLayout(form);auto* rename=new QLineEdit(brushName());form->addRow(softTool?"Nome da ponta":eraser?"Nome da borracha":"Nome do pincel",rename);
                connect(rename,&QLineEdit::editingFinished,body,[=]{auto n=rename->text().trimmed();if(!n.isEmpty()){optionValues[key()+"name"]=n;previewStroke();}});
                buildStrokeControls(c,key(),false,false,previewStroke);if(!textured)check("lock","Bloquear configurações do pincel");
                auto* reset=button("Restaurar configurações","undo-2");c->addWidget(reset);connectButton(reset,[=]{
                    const auto prefix=key();for(auto it=optionValues.begin();it!=optionValues.end();){if(it.key().startsWith(prefix))it=optionValues.erase(it);else ++it;}
                    sizeBox->setValue(defaultSize((*selectedIndex)));opacityBox->setValue(100);previewStroke();if(auto f=weakRebuild.lock())(*f)(6);
                });
            }
            c->addStretch(1);
        };
        auto selectBrush=[=](int i,bool custom){
            optionValues[key()+"size"]=sizeBox->value();optionValues[key()+"opacity"]=opacityBox->value();
            (*selectedIndex)=i;(*customActive)=custom;sizeBox->setValue(optionValues.value(key()+"size",defaultSize(i)).toDouble());opacityBox->setValue(optionValues.value(key()+"opacity",100).toInt());
            updateBrushPreview();brushDock->setToolTip(brushName()+strokeTipHint(mode));previewStroke();(*rebuild)(tabs->checkedId());
        };
        auto populate=std::make_shared<std::function<void()>>();std::weak_ptr<std::function<void()>> weakPopulate=populate;
        *populate=[=]{
            QSignalBlocker guard(list);list->clear();const bool custom=collections->checkedId()==1;
            QVector<int> displayed;if(custom)displayed=*customCollection;else for(int i=0;i<brushes.size();++i)displayed.append(i);
            for(int i:displayed){
                const QString prefix=QString("%1.%2.%3.").arg(family).arg(custom?"custom":"basic").arg(i);
                const QString n=optionValues.value(prefix+"name",brushes[baseTip(i)]).toString();
                if(onlyFavorites->isChecked()&&!optionValues.value(prefix+"favorite",false).toBool())continue;
                if(!n.contains(search->text(),Qt::CaseInsensitive))continue;
                auto* item=new QListWidgetItem(list);item->setData(Qt::UserRole,i);item->setSizeHint(QSize(0,44));
                auto* cell=block("brushCatalogCell");auto* line=row(cell,3,4);
                auto* add=tool(custom?"Remover personalizado":"Adicionar aos personalizados",custom?"minus":"plus");add->setFixedSize(24,28);add->setMinimumSize(24,28);line->addWidget(add);
                auto* sample=block("panel");sample->setAttribute(Qt::WA_TransparentForMouseEvents,true);auto* sampleLayout=col(sample,0,1);
                auto* image=new QLabel;image->setPixmap(stroke(baseTip(i),defaultSize(i),100,QColor("#edf2f7"),false));image->setFixedHeight(22);sampleLayout->addWidget(image);
                auto* title=label(n);title->setStyleSheet("font-size:10px;");sampleLayout->addWidget(title);line->addWidget(sample,1);
                auto* value=label(QString::number(optionValues.value(prefix+"size",defaultSize(i)).toDouble(),'f',1));value->setAttribute(Qt::WA_TransparentForMouseEvents,true);line->addWidget(value);
                auto* edit=tool("Configurações","chevron-left");edit->setText("›");edit->setIcon(QIcon());edit->setToolButtonStyle(Qt::ToolButtonTextOnly);edit->setFixedSize(24,28);edit->setMinimumSize(24,28);line->addWidget(edit);
                list->setItemWidget(item,cell);if(i==(*selectedIndex)&&custom==(*customActive))list->setCurrentItem(item);
                connectButton(edit,[=]{list->setCurrentItem(item);advanced->show();collapse->setToolTip("Ocultar ajustes");});
                connectButton(add,[=]{
                    if(custom){(*customCollection).removeAll(i);if((*customActive)&&(*selectedIndex)==i)selectBrush(baseTip(i),false);clearOptionPrefix(prefix);}
                    else {int id=newId(i);(*customCollection).append(id);const QString dest=QString("%1.custom.%2.").arg(family).arg(id);const auto snapshot=optionValues;for(auto it=snapshot.cbegin();it!=snapshot.cend();++it)if(it.key().startsWith(prefix))optionValues[dest+it.key().mid(prefix.size())]=it.value();}
                    savePrefs();if(auto f=weakPopulate.lock())(*f)();
                });
            }
        };
        connect(tabs,&QButtonGroup::idClicked,w,[=](int i){(*rebuild)(i);});
        connect(collections,&QButtonGroup::idClicked,w,[=](int){(*populate)();});
        connect(search,&QLineEdit::textChanged,w,[=]{(*populate)();});connect(onlyFavorites,&QCheckBox::toggled,w,[=]{(*populate)();});
        connect(list,&QListWidget::currentItemChanged,w,[=](QListWidgetItem* item){if(item)selectBrush(item->data(Qt::UserRole).toInt(),collections->checkedId()==1);});
        connectButton(collapse,[=]{advanced->setVisible(advanced->isHidden());collapse->setToolTip(advanced->isHidden()?"Mostrar ajustes":"Ocultar ajustes");});
        (*populate)();(*rebuild)(0);previewStroke();showPanel(panelName,w,880,Qt::LeftDockWidgetArea);
    }
    static QVector<QColor> defaultSwatches(){return {Qt::black,Qt::white,QColor("#eb3030"),QColor("#fc9321"),QColor("#f9e531"),QColor("#22ab41"),QColor("#10b6de"),QColor("#2158d1"),QColor("#6d37b8"),QColor("#f550b1"),QColor("#8c8c8c"),QColor("#b56b37")};}
    QColor selectedColor() const {QColor c=currentColor.toRgb();if(opacityBox)c.setAlphaF(opacityBox->value()/100.0);return c;}
    static QStringList colorStrings(const QVector<QColor>& colors){QStringList result;for(const auto& c:colors)if(c.isValid())result<<c.name(QColor::HexArgb);return result;}
    static QVector<QColor> readColors(const QStringList& values){QVector<QColor> result;for(const auto& value:values){QColor c(value);if(c.isValid())result.append(c);if(result.size()>=100)break;}return result;}
    void loadColorLibrary(){
        QSettings settings("SrTristeSad","PaintInterface");swatches=readColors(settings.value("colors/palette",colorStrings(defaultSwatches())).toStringList());colorHistory=readColors(settings.value("colors/history").toStringList());colorComponentMode=std::clamp(settings.value("colors/componentMode",0).toInt(),0,1);
    }
    void saveColorLibrary(){
        if(colorTestMode)return;QSettings settings("SrTristeSad","PaintInterface");settings.setValue("colors/palette",colorStrings(swatches));settings.setValue("colors/history",colorStrings(colorHistory));settings.setValue("colors/componentMode",colorComponentMode);
    }
    void rememberColor(QColor c){
        if(!c.isValid())return;c=c.toRgb();colorHistory.removeAll(c);colorHistory.prepend(c);while(colorHistory.size()>100)colorHistory.removeLast();saveColorLibrary();
    }
    void chooseColor(QColor c,bool remember=true){
        if(!c.isValid())return;
        const int alpha=qRound(c.alphaF()*100);c.setAlpha(255);currentColor=c;
        if(opacityBox)opacityBox->setValue(alpha);updateSwatch();updateEyedropperSwatch();
        if(remember)rememberColor(selectedColor());
    }
    void colorPanel(){
        if(canvas->selectionLayerActive)return;
        if(panelToggle("Cor"))return;
        previousColor=selectedColor();
        auto* w=block("panel");w->setObjectName("colorPanel");w->setStyleSheet("#colorPanel, #colorStack, #colorSurface {background:transparent;} #colorPanel QPushButton:checked {background:#506780;border:1px solid #a2bbd4;color:white;}");auto* l=col(w,8,8);
        auto* previewRow=row(nullptr,0,6);
        auto makePreview=[&](QString caption){auto* group=block("panel");auto* layout=col(group,0,2);layout->addWidget(label(caption,"muted"));auto* chip=new ColorChip;chip->setFixedSize(108,36);chip->setIconSize({102,30});chip->setAccessibleName(caption);layout->addWidget(chip);previewRow->addWidget(group);return chip;};
        auto* current=makePreview("Cor atual");current->setObjectName("colorCurrent");auto* previous=makePreview("Cor anterior");previous->setObjectName("colorPrevious");
        auto* swap=button("Trocar");swap->setObjectName("colorSwap");previewRow->addWidget(swap,0,Qt::AlignBottom);previewRow->addStretch();l->addLayout(previewRow);
        auto* tabs=row(nullptr,0,5);auto* tabGroup=new QButtonGroup(w);tabGroup->setExclusive(true);tabGroup->setObjectName("colorPages");
        for(int i=0;i<2;++i){auto* b=button(i?"Paleta":"Seletor");b->setCheckable(true);b->setChecked(i==0);tabGroup->addButton(b,i);tabs->addWidget(b,1);}l->addLayout(tabs);
        auto* stack=new QStackedWidget;stack->setObjectName("colorStack");l->addWidget(stack,1);
        auto* picker=block("panel");auto* pickerLayout=col(picker,0,7);stack->addWidget(picker);
        auto* surface=new ColorSurface;surface->setObjectName("colorSurface");pickerLayout->addWidget(surface);
        auto* hexRow=row(nullptr,0,6);hexRow->addWidget(label("HEX"));auto* hex=new QLineEdit;hex->setObjectName("colorHex");hex->setMaxLength(9);hex->setToolTip("#RRGGBB ou #AARRGGBB (alfa opcional)");hexRow->addWidget(hex,1);
        auto* apply=button("Aplicar");apply->setObjectName("colorHexApply");hexRow->addWidget(apply);auto* copy=tool("Copiar HEX","copy");copy->setObjectName("colorHexCopy");hexRow->addWidget(copy);pickerLayout->addLayout(hexRow);
        auto* valuesRow=row(nullptr,0,5);valuesRow->addWidget(label("Componentes","section"),1);auto* modes=new QButtonGroup(w);modes->setExclusive(true);modes->setObjectName("colorModes");
        for(int i=0;i<2;++i){auto* b=button(i?"RGB":"HSB");b->setCheckable(true);b->setChecked(i==colorComponentMode);modes->addButton(b,i);valuesRow->addWidget(b);}pickerLayout->addLayout(valuesRow);
        QVector<QLabel*> captions;QVector<QSlider*> sliders;QVector<QSpinBox*> inputs;
        for(int i=0;i<4;++i){auto* line=row(nullptr,0,7);auto* caption=label("");caption->setFixedWidth(18);captions<<caption;line->addWidget(caption);
            auto* slider=new QSlider(Qt::Horizontal);slider->setObjectName("colorChannelSlider"+QString::number(i));slider->setMinimumHeight(22);sliders<<slider;line->addWidget(slider,1);
            auto* value=new QSpinBox;value->setObjectName("colorChannel"+QString::number(i));value->setButtonSymbols(QAbstractSpinBox::NoButtons);value->setKeyboardTracking(false);value->setFixedWidth(67);inputs<<value;line->addWidget(value);pickerLayout->addLayout(line);}
        pickerLayout->addStretch();
        auto* palette=block("panel");auto* paletteLayout=col(palette,0,6);stack->addWidget(palette);
        auto* paletteTitle=row(nullptr,0,6);paletteTitle->addWidget(label("Paleta de cores","section"),1);auto* add=button("+ Salvar");add->setObjectName("colorPaletteAdd");paletteTitle->addWidget(add);paletteLayout->addLayout(paletteTitle);
        auto* paletteGrid=new QGridLayout;paletteGrid->setSpacing(4);paletteLayout->addLayout(paletteGrid);
        auto* historyTitle=row(nullptr,0,6);historyTitle->addWidget(label("Histórico","section"),1);auto* clear=button("Limpar");clear->setObjectName("colorHistoryClear");historyTitle->addWidget(clear);paletteLayout->addLayout(historyTitle);
        auto* historyScroll=new QScrollArea;historyScroll->setObjectName("colorHistoryScroll");historyScroll->setWidgetResizable(true);historyScroll->setFrameShape(QFrame::NoFrame);historyScroll->setMinimumHeight(112);historyScroll->setMaximumHeight(145);auto* historyBody=block("panel");auto* historyGrid=new QGridLayout(historyBody);historyGrid->setContentsMargins(0,0,0,0);historyGrid->setSpacing(4);historyScroll->setWidget(historyBody);paletteLayout->addWidget(historyScroll);
        auto* hint=label("Clique em um espaço vazio ou arraste uma cor para salvá-la. Clique com o botão direito para excluir.","muted");hint->setWordWrap(true);paletteLayout->addWidget(hint);paletteLayout->addStretch();
        // Reuse slots to keep drag sources alive while palette/history refreshes.
        QVector<ColorChip*> paletteChips,historyChips;
        auto makeChip=[&](QGridLayout* grid,int i,QString prefix){auto* chip=new ColorChip;chip->setFixedSize(32,32);chip->setIconSize({28,28});chip->setObjectName(prefix+QString::number(i));grid->addWidget(chip,i/8,i%8);return chip;};
        for(int i=0;i<100;++i){paletteChips<<makeChip(paletteGrid,i,"colorPaletteSlot");historyChips<<makeChip(historyGrid,i,"colorHistorySlot");}
        auto refreshLibrary=[=]{const int visible=std::min(100,std::max(32,((int(swatches.size())+8)/8)*8));for(int i=0;i<100;++i){auto* b=paletteChips[i];b->setVisible(i<visible);if(i<visible)b->setColor(i<swatches.size()?swatches[i]:QColor());auto* h=historyChips[i];h->setVisible(i<colorHistory.size());if(i<colorHistory.size())h->setColor(colorHistory[i]);}add->setEnabled(swatches.size()<100);clear->setEnabled(!colorHistory.isEmpty());};
        auto updating=std::make_shared<bool>(false);auto retainedHue=std::make_shared<int>(std::max(0,currentColor.hsvHue()));
        auto gradient=[](QString stops){return "QSlider::groove:horizontal {height:8px;border-radius:4px;background:qlineargradient(x1:0,y1:0,x2:1,y2:0,"+stops+");} QSlider::handle:horizontal {width:13px;margin:-5px 0;background:#f7f8fa;border:1px solid #50647c;border-radius:7px;}";};
        auto stops=[](QColor first,QColor last){return "stop:0 "+first.name()+",stop:1 "+last.name();};
        auto sync=[=]{
            *updating=true;const QColor c=currentColor;int h=c.hsvHue();if(h>=0)*retainedHue=h;else h=*retainedHue;const int s=qRound(c.hsvSaturationF()*100),b=qRound(c.valueF()*100);surface->setHsb(h,s,b);
            current->setColor(selectedColor());previous->setColor(previousColor);hex->setText(c.name(QColor::HexRgb).toUpper());
            const QStringList names=colorComponentMode?QStringList{"R","G","B","A"}:QStringList{"H","S","B","A"};
            const int values[]={colorComponentMode?c.red():h,colorComponentMode?c.green():s,colorComponentMode?c.blue():b,opacityBox->value()};
            for(int i=0;i<4;++i){
                const int max=i==3?100:colorComponentMode?255:i==0?359:100;captions[i]->setText(names[i]);inputs[i]->setRange(0,max);sliders[i]->setRange(0,max);inputs[i]->setSuffix(i==3||(!colorComponentMode&&i>0)?"%":(!colorComponentMode&&i==0?"°":""));inputs[i]->setValue(values[i]);sliders[i]->setValue(values[i]);
                QString colors;
                if(i==3)colors=stops(QColor("#b9c3cf"),c);
                else if(colorComponentMode){QColor lo=c,hi=c;if(i==0){lo.setRed(0);hi.setRed(255);}else if(i==1){lo.setGreen(0);hi.setGreen(255);}else{lo.setBlue(0);hi.setBlue(255);}colors=stops(lo,hi);}
                else if(i==0)colors="stop:0 #ff0000,stop:0.167 #ffff00,stop:0.333 #00ff00,stop:0.5 #00ffff,stop:0.667 #0000ff,stop:0.833 #ff00ff,stop:1 #ff0000";
                else if(i==1)colors=stops(QColor::fromHsv(h,0,c.value()),QColor::fromHsv(h,255,c.value()));
                else colors=stops(Qt::black,QColor::fromHsv(h,c.hsvSaturation(),255));
                sliders[i]->setStyleSheet(gradient(colors));
            }*updating=false;
        };
        auto commit=[=]{rememberColor(selectedColor());refreshLibrary();};
        auto pick=[=](QColor c,bool save){if(!c.isValid())return;*updating=true;chooseColor(c,false);*updating=false;sync();if(save)commit();};
        auto channel=[=](int i,int value){
            if(*updating)return;QColor c=currentColor;int alpha=opacityBox->value();
            if(i==3)alpha=value;
            else if(colorComponentMode){if(i==0)c.setRed(value);else if(i==1)c.setGreen(value);else c.setBlue(value);}
            else{int h=inputs[0]->value(),s=inputs[1]->value(),b=inputs[2]->value();if(i==0)h=value;else if(i==1)s=value;else b=value;*retainedHue=h;c=QColor::fromHsv(h,qRound(s*255/100.0),qRound(b*255/100.0));}
            c.setAlphaF(alpha/100.0);pick(c,false);
        };
        for(int i=0;i<4;++i){connect(sliders[i],&QSlider::valueChanged,w,[=](int v){channel(i,v);if(!*updating&&!sliders[i]->isSliderDown())commit();});connect(sliders[i],&QSlider::sliderReleased,w,commit);connect(inputs[i],&QSpinBox::valueChanged,w,[=](int v){if(*updating)return;channel(i,v);commit();});}
        surface->changed=[=](int h,int s,int b){*retainedHue=h;QColor c=QColor::fromHsv(h,qRound(s*255/100.0),qRound(b*255/100.0));c.setAlphaF(opacityBox->value()/100.0);pick(c,false);};surface->finished=commit;
        auto applyHex=[=]{QString code=hex->text().trimmed();if(!code.startsWith('#'))code.prepend('#');QColor c(code);if((code.size()!=7&&code.size()!=9)||!c.isValid()){notice("HEX inválido. Use RRGGBB ou AARRGGBB.");hex->setFocus();return;}if(code.size()==7)c.setAlphaF(opacityBox->value()/100.0);pick(c,true);};
        connectButton(apply,applyHex);connect(hex,&QLineEdit::returnPressed,w,applyHex);connectButton(copy,[=]{QApplication::clipboard()->setText(currentColor.name(QColor::HexRgb).toUpper());});
        connectButton(previous,[=]{pick(previousColor,true);});connectButton(swap,[=]{const auto old=selectedColor();const auto target=previousColor;previousColor=old;pick(target,true);});
        connect(tabGroup,&QButtonGroup::idClicked,w,[=](int i){stack->setCurrentIndex(i);if(i==1)refreshLibrary();});
        connect(modes,&QButtonGroup::idClicked,w,[=](int i){colorComponentMode=i;saveColorLibrary();sync();});
        current->dragStarted=[=]{tabGroup->button(1)->setChecked(true);stack->setCurrentIndex(1);refreshLibrary();};
        auto store=[=](int i,QColor c){if(!c.isValid()||i<0||i>=100)return;if(i<swatches.size())swatches[i]=c;else if(swatches.size()<100)swatches.append(c);saveColorLibrary();refreshLibrary();};
        connectButton(add,[=]{store(swatches.size(),selectedColor());});
        for(int i=0;i<100;++i){auto* chip=paletteChips[i];chip->dropped=[=](QColor c){store(i,c);};connectButton(chip,[=]{if(i<swatches.size())pick(swatches[i],true);else store(i,selectedColor());});
            chip->setContextMenuPolicy(Qt::CustomContextMenu);connect(chip,&QWidget::customContextMenuRequested,w,[=](QPoint point){if(i>=swatches.size())return;QMenu menu;auto* replace=menu.addAction("Substituir pela cor atual");auto* remove=menu.addAction("Excluir da paleta");auto* before=menu.addAction("Mover para antes");auto* after=menu.addAction("Mover para depois");before->setEnabled(i>0);after->setEnabled(i+1<swatches.size());auto* action=menu.exec(chip->mapToGlobal(point));if(action==replace)store(i,selectedColor());else if(action==remove){swatches.removeAt(i);saveColorLibrary();refreshLibrary();}else if(action==before||action==after){int target=i+(action==before?-1:1);if(target>=0&&target<swatches.size()){swatches.swapItemsAt(i,target);saveColorLibrary();refreshLibrary();}}});
            connectButton(historyChips[i],[=]{if(i<colorHistory.size())pick(colorHistory[i],true);});}
        connectButton(clear,[=]{if(QMessageBox::question(this,"Histórico","Limpar o histórico de cores?")==QMessageBox::Yes){colorHistory.clear();saveColorLibrary();refreshLibrary();}});
        connect(opacityBox,&QSpinBox::valueChanged,w,[=](int){if(!*updating&&activePanel=="Cor"&&w->isVisible())sync();});
        sync();refreshLibrary();showPanel("Cor",w,386,Qt::LeftDockWidgetArea);
    }
    // Export the session preview at document scale, without viewport zoom, rulers,
    // selection marks, tool handles or the transparency checkerboard.
    QImage renderArtwork(QSize size,bool transparent) const{
        if(!canvas||size.width()<1||size.height()<1||qint64(size.width())*size.height()>64000000||document.width<1||document.height<1)return {};
        QImage result(size,QImage::Format_ARGB32_Premultiplied);if(result.isNull())return result;
        result.fill(transparent?Qt::transparent:Qt::white);QPainter p(&result);
        p.setRenderHint(QPainter::Antialiasing,true);p.setRenderHint(QPainter::TextAntialiasing,true);p.setRenderHint(QPainter::SmoothPixmapTransform,true);
        p.scale(double(size.width())/document.width,double(size.height())/document.height);p.translate(document.width/2.0,document.height/2.0);
        p.setClipRect(canvas->artworkRect());canvas->paintPreviewArtwork(p,canvas->artworkRect());p.end();return result;
    }
    void rememberCurrentArtwork(){
        if(rasterAction>=0||currentArtwork<=0||!canvas||pages->currentWidget()!=editor)return;
        if(animations.contains(currentArtwork)){auto& t=animations[currentArtwork].active();t.frames[t.selected].cel=liveCel();storeCel(currentArtwork,t.frames[t.selected].cel);return;}
        documentsByArt[currentArtwork]=document;previewLayersByArt[currentArtwork]=canvas->previewLayerId;rastersByArt[currentArtwork]=canvas->rasterLayers;
        viewDrafts[currentArtwork]=canvas->viewDraft();
        if(prefOn("saveSelection"))selectionsByArt[currentArtwork]=canvas->selectionMask;else selectionsByArt.remove(currentArtwork);
        textDraftsByArt[currentArtwork]=canvas->textDrafts;frameDraftsByArt[currentArtwork]=canvas->frameDrafts;rulerDraftsByArt[currentArtwork]=canvas->rulers;
        materialsByArt[currentArtwork]=canvas->materialLayers;if(canvas->sourceImage.isNull())importedImages.remove(currentArtwork);else importedImages[currentArtwork]=canvas->sourceImage;canvasColorModes[currentArtwork]=canvas->colorMode;
        const double factor=std::min(1.0,144.0/std::max(document.width,document.height));
        artworkPreviews[currentArtwork]=renderArtwork(QSize(std::max(1,qRound(document.width*factor)),std::max(1,qRound(document.height*factor))),document.background!=0);
    }
    // Photoshop version 1, flattened 8-bit composite; no editable layer records.
    bool writeFlatPsd(QIODevice& output,const QImage& image,bool gray)const{
        if(image.isNull())return false;
        QDataStream out(&output);out.setByteOrder(QDataStream::BigEndian);
        out.writeRawData("8BPS",4);out<<quint16(1);const char reserved[6]={};out.writeRawData(reserved,6);
        out<<quint16(gray?1:3)<<quint32(image.height())<<quint32(image.width())<<quint16(8)<<quint16(gray?1:3);
        out<<quint32(0)<<quint32(0)<<quint32(0)<<quint16(0);
        const QImage pixels=image.convertToFormat(gray?QImage::Format_Grayscale8:QImage::Format_RGB32);if(pixels.isNull())return false;
        QByteArray row(image.width(),char(0));
        for(int channel=0;channel<(gray?1:3);++channel)for(int y=0;y<image.height();++y){
            if(gray){if(out.writeRawData(reinterpret_cast<const char*>(pixels.constScanLine(y)),pixels.width())!=pixels.width())return false;}
            else{const auto* source=reinterpret_cast<const QRgb*>(pixels.constScanLine(y));for(int x=0;x<image.width();++x)row[x]=char(channel==0?qRed(source[x]):channel==1?qGreen(source[x]):qBlue(source[x]));if(out.writeRawData(row.constData(),int(row.size()))!=row.size())return false;}
        }
        return out.status()==QDataStream::Ok;
    }
    bool writeArtworkImage(const QString& path,int format,int space,bool transparent,int quality,QString* error=nullptr)const{
        auto fail=[&](QString why){if(error)*error=why;return false;};
        if(format<0||format>2||space<0||space>2||(space==2&&format!=0))return fail("Formato ou espaço de cor não disponível.");
        transparent=transparent&&format==0&&space!=2;
        if(qint64(document.width)*document.height>64000000)return fail("A prévia desta versão exporta até 64 milhões de pixels.");
        QImage image=renderArtwork({document.width,document.height},transparent);if(image.isNull())return fail("Não foi possível renderizar a imagem.");
        const int dpi=canvasDpi.value(currentArtwork,300);image.setDotsPerMeterX(qRound(dpi/.0254));image.setDotsPerMeterY(qRound(dpi/.0254));
        if(space==1){
            if(transparent){
                // Qt's portable PNG writer supports RGBA; preserve alpha while
                // making all three color channels equal.
                image=image.convertToFormat(QImage::Format_ARGB32);
                for(int y=0;y<image.height();++y){auto* line=reinterpret_cast<QRgb*>(image.scanLine(y));for(int x=0;x<image.width();++x){const int g=qGray(line[x]);line[x]=qRgba(g,g,g,qAlpha(line[x]));}}
            }else image=image.convertToFormat(QImage::Format_Grayscale8);
        }else if(space==2)image=image.convertToFormat(QImage::Format_Mono,Qt::ThresholdDither);
        else if(!transparent)image=image.convertToFormat(QImage::Format_RGB32);
        if(image.isNull())return fail("Memória insuficiente para converter a imagem.");
        QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))return fail(file.errorString());
        if(format==2){if(!writeFlatPsd(file,image,space==1)){file.cancelWriting();return fail("Falha ao gravar o PSD consolidado.");}}
        else{QImageWriter writer(&file,format==0?"png":"jpeg");if(format==1)writer.setQuality(std::clamp(quality,1,100));if(!writer.write(image)){file.cancelWriting();return fail(writer.errorString());}}
        if(!file.commit())return fail(file.errorString());return true;
    }
    void exportImagePanel(){
        if(panelToggle("Salvar imagem"))return;
        auto* w=block("panel");w->setObjectName("exportImagePanel");w->setStyleSheet("#exportImagePanel {background:transparent;}");
        auto* l=col(w,10,9);
        auto* header=row(nullptr,0,10);auto* sample=label("");sample->setFixedSize(82,82);sample->setAlignment(Qt::AlignCenter);header->addWidget(sample);
        auto* details=col(nullptr,0,4);auto* artName=label(currentArtwork>0?QString::fromStdWString(gallery.get(currentArtwork).name):"Sem título","heading");artName->setWordWrap(true);details->addWidget(artName);details->addWidget(label(dimensions(document.width,document.height),"muted"));header->addLayout(details,1);l->addLayout(header);l->addWidget(divider());
        auto* form=new QFormLayout;
        auto* format=new QComboBox;format->setObjectName("exportFileType");format->addItems({"PNG","JPEG","PSD — imagem consolidada"});form->addRow("Formato",format);
        auto* space=new QComboBox;space->setObjectName("exportColorSpace");space->addItems({"RGB","Tons de cinza (8 bits)","Monocromático (1 bit)","CMYK"});form->addRow("Espaço de cor",space);
        auto* spaceModel=qobject_cast<QStandardItemModel*>(space->model());if(spaceModel)spaceModel->item(3)->setEnabled(false);space->setItemData(3,"Exportação CMYK com perfis de impressão depende do motor de cor.",Qt::ToolTipRole);
        l->addLayout(form);
        auto* transparent=new QCheckBox("Fundo transparente");transparent->setObjectName("exportTransparent");transparent->setChecked(document.background!=0);l->addWidget(transparent);
        auto* qualityRow=block("panel");auto* qr=row(qualityRow,0,6);qr->addWidget(label("Qualidade JPEG"));auto* quality=new QSlider(Qt::Horizontal);quality->setRange(1,100);quality->setValue(95);quality->setObjectName("exportQuality");qr->addWidget(quality,1);auto* qualityValue=new QSpinBox;qualityValue->setObjectName("visualValue");qualityValue->setAccessibleName("Qualidade JPEG");qualityValue->setRange(1,100);qualityValue->setValue(95);qualityValue->setSuffix("%");qualityValue->setButtonSymbols(QAbstractSpinBox::NoButtons);qualityValue->setAlignment(Qt::AlignCenter);qualityValue->setFixedWidth(52);qr->addWidget(qualityValue);l->addWidget(qualityRow);
        connect(quality,&QSlider::valueChanged,qualityValue,&QSpinBox::setValue);connect(qualityValue,&QSpinBox::valueChanged,quality,&QSlider::setValue);
        auto* aiScale=new QCheckBox("Super-resolução ×2 (IA)");aiScale->setEnabled(false);aiScale->setToolTip("Modelo de super-resolução não integrado.");l->addWidget(aiScale);
        auto* aiProtection=new QCheckBox("Perturbação de IA");aiProtection->setEnabled(false);aiProtection->setToolTip("Recurso não integrado.");l->addWidget(aiProtection);
        auto* note=label("Exporta a composição disponível na prévia, sem as barras e guias.","muted");note->setWordWrap(true);l->addWidget(note);
        auto refresh=[=]{
            const int type=format->currentIndex();
            if(spaceModel)spaceModel->item(2)->setEnabled(type==0);
            if(type!=0&&space->currentIndex()==2){QSignalBlocker guard(space);space->setCurrentIndex(1);}
            const bool supportsAlpha=type==0&&space->currentIndex()!=2;
            transparent->setEnabled(supportsAlpha);qualityRow->setVisible(type==1);
            const double factor=std::min(1.0,78.0/std::max(document.width,document.height));const bool alpha=supportsAlpha&&transparent->isChecked();
            const auto image=renderArtwork({std::max(1,qRound(document.width*factor)),std::max(1,qRound(document.height*factor))},alpha);
            if(!image.isNull()){QPixmap thumb(image.size());thumb.fill(Qt::white);QPainter painter(&thumb);
                if(alpha)for(int y=0;y<thumb.height();y+=6)for(int x=0;x<thumb.width();x+=6)painter.fillRect(x,y,6,6,(x/6+y/6)%2?QColor("#bac3ce"):Qt::white);
                painter.drawImage(0,0,image);painter.end();sample->setPixmap(thumb);}
            note->setText(type==2?"PSD consolidado: camadas e efeitos do motor não são gravados.":space->currentIndex()==1&&alpha?"Cinza com transparência: salvo como RGBA com os canais de cor iguais.":"Exporta a composição disponível na prévia, sem as barras e guias.");
        };
        connect(format,&QComboBox::currentIndexChanged,w,[=](int){refresh();});connect(space,&QComboBox::currentIndexChanged,w,[=](int){refresh();});connect(transparent,&QCheckBox::toggled,w,[=](bool){refresh();});
        auto* actions=row(nullptr,0,7);actions->addStretch();auto* cancel=button("Cancelar");auto* save=button("Salvar","check",true);save->setObjectName("exportSave");actions->addWidget(cancel);actions->addWidget(save);l->addLayout(actions);
        connectButton(cancel,[this]{closePanel();});connectButton(save,[=]{
            const int type=format->currentIndex();const QString ext=type==0?"png":type==1?"jpg":"psd";
            QString title=currentArtwork>0?QString::fromStdWString(gallery.get(currentArtwork).name):"Sem título";
            for(const QChar ch:QString("<>:\"/\\|?*"))title.replace(ch,'_');if(title.trimmed().isEmpty())title="Sem título";
            QFileDialog dialog(this,"Salvar imagem");dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setFileMode(QFileDialog::AnyFile);dialog.setDefaultSuffix(ext);
            dialog.setNameFilter(type==0?"Imagem PNG (*.png)":type==1?"Imagem JPEG (*.jpg *.jpeg)":"Photoshop PSD (*.psd)");dialog.selectFile(title+"."+ext);
            if(dialog.exec()!=QDialog::Accepted||dialog.selectedFiles().isEmpty())return;
            const QString path=dialog.selectedFiles().first();const QString suffix=QFileInfo(path).suffix().toLower();
            if(suffix!=ext&&!(type==1&&suffix=="jpeg")){QMessageBox::warning(this,"Salvar imagem","A extensão do arquivo deve corresponder ao formato selecionado.");return;}
            QString error;if(!writeArtworkImage(path,type,space->currentIndex(),transparent->isEnabled()&&transparent->isChecked(),quality->value(),&error)){QMessageBox::warning(this,"Salvar imagem",error);return;}
            rememberCurrentArtwork();closePanel();notice("Imagem salva.");
        });
        refresh();showPanel("Salvar imagem",w,380);
    }
    void backPanel(){
        if(panelToggle("Voltar"))return;
        closePanel();auto* w=block("panel");auto* l=col(w,6,7);
        auto* save=button("Salvar imagem","image");save->setObjectName("backSaveImage");save->setMinimumHeight(42);l->addWidget(save);
        auto* project=button("Salvar projeto editável","download");project->setMinimumHeight(38);l->addWidget(project);connectButton(project,[this]{exportProject(currentArtwork);});
        if(animations.contains(currentArtwork)){auto* video=button("Exportar animação","download");video->setObjectName("backExportAnimation");l->addWidget(video);connectButton(video,[this]{closePanel();exportAnimation();});}
        auto* gallery=button("Voltar à minha galeria","images");gallery->setObjectName("backToGallery");gallery->setMinimumHeight(42);l->addWidget(gallery);
        save->setContextMenuPolicy(Qt::CustomContextMenu);connect(save,&QWidget::customContextMenuRequested,this,[this,save](QPoint point){QMenu menu;menu.addAction("Salvar projeto editável",this,[this]{exportProject(currentArtwork);});menu.exec(save->mapToGlobal(point));});
        connectButton(save,[this]{closePanel();exportImagePanel();});
        connectButton(gallery,[this]{openGallery();});
        showPanel("Voltar",w,280);
        if(optionWindow&&optionWindow->isVisible()){
            const int panelHeight=animations.contains(currentArtwork)?248:205;optionWindow->setMinimumHeight(panelHeight);optionWindow->resize(optionWindow->width(),panelHeight);
            optionWindow->move(std::max(6,canvas->width()-optionWindow->width()-10),std::max(6,bottomDock->y()-sizeControls->height()-optionWindow->height()-8));placeEditorOverlays();
        }
    }
    void editLayerPreview(int op){
        const int id=document.active;if(document.get(id).locked)return;
        if(!canvas->selectionMask.isNull()){notice("A edição parcial de uma camada depende do motor de pintura.");return;}
        bool edited=false;
        if(auto image=canvas->rasterImage(id);!image.isNull()){
            if(op==0){image=image.convertToFormat(QImage::Format_ARGB32);image.invertPixels(QImage::InvertRgb);}
            else image=image.mirrored(op==1,op==2);
            canvas->setRasterImage(id,image);edited=true;
        }
        for(auto& mat:canvas->materialLayers)if(mat.layerId==id){
            if(op==0){mat.image=mat.image.convertToFormat(QImage::Format_ARGB32);mat.image.invertPixels(QImage::InvertRgb);}
            else{
                const bool horizontal=op==1;mat.image=mat.image.mirrored(horizontal,!horizontal);
                QTransform mirror;mirror.scale(horizontal?-1:1,horizontal?1:-1);
                mat.center=mirror.map(mat.center);mat.angle=-mat.angle;
                if(mat.mode!=0){auto points=mat.points;const int nx=mat.mode==1?1:mat.meshX,ny=mat.mode==1?1:mat.meshY;
                    if(points.size()==(nx+1)*(ny+1))for(int y=0;y<=ny;++y)for(int x=0;x<=nx;++x)mat.points[y*(nx+1)+x]=mirror.map(points[(horizontal?y:ny-y)*(nx+1)+(horizontal?nx-x:x)]);
                }
            }edited=true;
        }
        if(!edited)notice("Nenhum conteúdo de prévia editável nesta camada.");updateLayers();
    }
    void clearLayerPreview(bool refresh=true){
        const int id=document.active;
        if(document.get(id).locked||(refresh&&document.get(id).alpha))return;
        if(auto image=canvas->rasterImage(id);!image.isNull()){
            if(canvas->selectionMask.isNull()||!refresh)canvas->setRasterImage(id,QImage());
            else{image=image.convertToFormat(QImage::Format_ARGB32_Premultiplied);QPainter painter(&image);painter.setCompositionMode(QPainter::CompositionMode_DestinationOut);painter.drawImage(image.rect(),canvas->selectionMask);painter.end();canvas->setRasterImage(id,image);}
        }
        if(canvas->selectionMask.isNull()||!refresh)for(int i=int(canvas->materialLayers.size())-1;i>=0;--i)if(canvas->materialLayers[i].layerId==id)canvas->materialLayers.removeAt(i);
        if(refresh)updateLayers();
    }
    int duplicateActiveLayer(){
        const int old=document.active;const auto image=canvas->rasterImage(old);
        if(canvas->rasterMemoryBytes()+image.sizeInBytes()>512ll*1024*1024){notice("Limite de memória raster atingido.");return 0;}
        const int id=document.duplicate();
        canvas->setRasterImage(id,image);const auto materials=canvas->materialLayers;
        for(auto m:materials)if(m.layerId==old){m.layerId=id;canvas->materialLayers.append(m);}
        return id;
    }
    bool mergeRasterDown(){
        const auto it=std::find_if(document.layers.begin(),document.layers.end(),[this](const paint::Layer& x){return x.id==document.active;});
        if(it==document.layers.end()||it==document.layers.begin())return false;
        const auto top=*it,bottom=*(it-1);
        const auto simple=[this](const paint::Layer& l){return l.kind==paint::RasterLayer&&l.visible&&!l.locked&&!l.alpha&&!l.clip&&l.blend==0&&
            std::none_of(canvas->materialLayers.begin(),canvas->materialLayers.end(),[&](const auto& m){return m.layerId==l.id;});};
        if(!simple(top)||!simple(bottom)){notice("Mescle duas camadas raster normais, visíveis e desbloqueadas.");return false;}
        if(it+1!=document.layers.end()&&(it+1)->clip){notice("Desative o recorte da camada acima antes de mesclar.");return false;}
        auto size=canvas->rasterResolution();
        for(int id:{top.id,bottom.id}){const auto pixels=canvas->rasterImage(id);if(qint64(pixels.width())*pixels.height()>qint64(size.width())*size.height())size=pixels.size();}
        auto result=emptySelectionMask(size);if(result.isNull())return false;
        {QPainter p(&result);p.setRenderHint(QPainter::SmoothPixmapTransform);p.setOpacity(bottom.opacity/100.0);p.drawImage(result.rect(),canvas->rasterImage(bottom.id));
            p.setOpacity(top.opacity/100.0);p.drawImage(result.rect(),canvas->rasterImage(top.id));}
        document.active=top.id;document.erase();document.active=bottom.id;canvas->removeRasterImage(top.id);
        canvas->setRasterImage(bottom.id,result);document.get(bottom.id).opacity=100;
        updateLayers();refreshReference();commitHistory();galleryAutosave.start();return true;
    }
    void setSelectionLayer(bool enabled){
        canvas->setSelectionLayer(enabled);canvas->brushQuickEyedropper=activeTool==4&&!enabled;if(colorDock)colorDock->setEnabled(!enabled);
        if(enabled){closePanel();selectTool(lastQuickTool==5?5:4);canvas->setFocus();}
    }
    void updateLayers(){canvas->update();if(layerWindow&&layerWindow->isVisible()&&refreshLayerPanel)refreshLayerPanel();}
    void layersPanel(bool force=false){
        if(!force&&panelToggle("Camadas"))return;
        if(activePanel!="Camadas"||canvas->trimActive||canvas->gridAdjust||canvas->colorRangeActive||canvas->pasteActive||canvas->selectionDraftActive)closePanel();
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
            auto* preview=new LayerPreview(&document);preview->imageProvider=[this]{double f=std::min(1.0,240.0/std::max(document.width,document.height));return renderArtwork({std::max(1,qRound(document.width*f)),std::max(1,qRound(document.height*f))},document.background!=0);};ll->addWidget(preview,1);
            auto* previewActions=row(nullptr,0,1);ll->addLayout(previewActions);
            auto action=[](QString title,QString glyph,int size=28){
                auto* b=new QToolButton;b->setObjectName("layerAction");b->setIcon(panelIcon(glyph));
                if(title.startsWith("Aumentar")||title.startsWith("Diminuir")){b->setAutoRepeat(true);b->setAutoRepeatDelay(350);b->setAutoRepeatInterval(65);}b->setIconSize({size-7,size-7});
                b->setFixedSize(size,size);b->setAccessibleName(title);b->setToolTip(title);b->setCursor(Qt::PointingHandCursor);return b;};
            auto* add=action("Adicionar camada","plus",29);auto* duplicate=action("Adicionar camada especial","special-layer",29);
            auto* camera=action("Importar imagem","images",29);auto* flipCanvasH=action("Espelhar canvas horizontalmente","flip-horizontal",29);
            auto* flipCanvasV=action("Espelhar canvas verticalmente","flip-vertical",29);
            for(auto* t:{add,duplicate,camera,flipCanvasH,flipCanvasV})previewActions->addWidget(t,1,Qt::AlignCenter);
            body->addWidget(left,1);

            auto* middle=block("layerClear");auto* ml=col(middle,0,4);
            auto* selection=button("Camada de seleção","square-dashed");selection->setObjectName("selectionLayer");ml->addWidget(selection);selection->setCheckable(true);connectButton(selection,[this]{setSelectionLayer(true);layersPanel(true);});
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
                const bool normal=!canvas->selectionLayerActive;
                selection->setChecked(!normal);
                for(QWidget* widget:QList<QWidget*>{op,slider,minus,plus,blend,clip,alpha,invert,transform,flipH,flipV,effects,more})widget->setEnabled(normal&&!a.locked);
                clear->setEnabled(!normal||!a.locked);more->setEnabled(normal);
                del->setEnabled(normal&&document.layers.size()>1&&!a.locked);
                merge->setEnabled(normal&&!a.locked&&document.layers.front().id!=a.id);
                for(int i=0;i<list->count();++i){auto* item=list->item(i);const auto& layer=document.get(item->data(Qt::UserRole).toInt());
                    if(auto* cell=list->itemWidget(item)){
                        if(auto* value=cell->findChild<QLabel*>("layerRowOpacity"))value->setText(QString("%1%").arg(layer.opacity));
                        if(auto* mode=cell->findChild<QLabel*>("layerRowBlend"))mode->setText(blendModes.value(layer.blend,"Normal"));
                        if(auto* name=cell->findChild<QLabel*>("layerRowName"))name->setText(QString::fromStdWString(layer.name)+(layer.locked?"  • Bloqueada":"")+(document.solo==layer.id?"  • Solo":""));
                    }
                }
                preview->update();canvas->update();
            };
            auto refresh=[this,w]{QTimer::singleShot(0,w,[this]{if(refreshLayerPanel)refreshLayerPanel();});};
            refreshLayerPanel=[=]{
                QSignalBlocker guard(list);const int scroll=list->verticalScrollBar()->value();list->clear();
                for(auto it=document.layers.rbegin();it!=document.layers.rend();++it){
                    const int id=it->id;auto* item=new QListWidgetItem(list);item->setData(Qt::UserRole,id);item->setSizeHint({214,std::clamp(pref("layerHeight").toInt(),47,78)});
                    auto* cell=new LayerRow;auto* cr=row(cell,3,4);
                    auto* thumb=label("");thumb->setPixmap(checkerThumbnail(36));if(const auto pixels=canvas->rasterImage(id);!pixels.isNull())thumb->setPixmap(materialThumbnail(pixels,{36,36}));for(const auto& material:canvas->materialLayers)if(material.layerId==id){
                        if(prefOn("wholeThumb")){QImage preview(36,36,QImage::Format_ARGB32_Premultiplied);preview.fill(Qt::transparent);QPainter painter(&preview);const double scale=std::min(36.0/document.width,36.0/document.height);painter.translate(18,18);painter.scale(scale,scale);renderMaterialPlacement(painter,material,canvas->artworkRect());painter.end();thumb->setPixmap(materialThumbnail(preview,{36,36}));}
                        else thumb->setPixmap(materialThumbnail(material.image,{36,36}));break;}thumb->setFixedSize(36,36);cr->addWidget(thumb);
                    auto* eye=action(it->visible?"Visibilidade (segure para Solo)":"Oculta (segure para Solo)",it->visible?"eye":"eye-off",23);eye->setObjectName("layerEye");cr->addWidget(eye);
                    auto* info=block("layerClear");auto* il=col(info,0,1);auto* line=row(nullptr,0,3);
                    auto* name=label(QString::fromStdWString(it->name),"layerRowName");name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);name->setToolTip(QString::fromStdWString(it->name));line->addWidget(name,1);
                    auto* value=label(QString("%1%").arg(it->opacity),"layerRowOpacity");line->addWidget(value);il->addLayout(line);
                    auto* mode=label(blendModes.value(it->blend,"Normal"),"layerRowBlend");il->addWidget(mode);cr->addWidget(info,1);
                    auto* grip=new LayerGrip;grip->setObjectName("layerAction");if(prefOn("leftGrip"))cr->insertWidget(0,grip);else cr->addWidget(grip);
                    list->setItemWidget(item,cell);if(id==document.active&&!canvas->selectionLayerActive)list->setCurrentItem(item);
                    cell->selected=[=]{setSelectionLayer(false);list->setCurrentItem(item);document.active=id;sync();};
                    auto held=std::make_shared<bool>(false);auto* hold=new QTimer(eye);hold->setSingleShot(true);
                    connect(eye,&QAbstractButton::pressed,w,[=]{*held=false;hold->start(500);});
                    connect(hold,&QTimer::timeout,eye,[=]{if(!eye->isDown())return;*held=true;document.toggleSolo(id);sync();for(int j=0;j<list->count();++j){auto* row=list->item(j);if(auto* b=list->itemWidget(row)->findChild<QToolButton*>("layerEye"))b->setIcon(panelIcon(document.get(row->data(Qt::UserRole).toInt()).visible?"eye":"eye-off"));}commitHistory();});
                    connect(eye,&QAbstractButton::released,w,[=]{hold->stop();});
                    connect(eye,&QAbstractButton::clicked,w,[=]{if(!*held)document.toggle(id);refresh();});
                    grip->dropped=[=](QPoint world){auto* target=list->itemAt(list->viewport()->mapFromGlobal(world));if(target&&document.moveLayer(id,target->data(Qt::UserRole).toInt()))refresh();};
                }
                if(canvas->selectionLayerActive){list->setCurrentRow(-1);list->clearSelection();}list->verticalScrollBar()->setValue(scroll);sync();
            };
            connect(list,&QListWidget::currentItemChanged,w,[=](QListWidgetItem* item){if(item){setSelectionLayer(false);document.active=item->data(Qt::UserRole).toInt();sync();}});
            connectButton(add,[=]{setSelectionLayer(false);const int old=document.active;document.add();if(!prefOn("selectNewLayer"))document.active=old;refresh();});
            connectButton(duplicate,[=]{
                setSelectionLayer(false);QMenu m;
                const QList<QPair<QString,int>> kinds={{"Pasta de camadas",paint::FolderLayer},{"Camada vetorial",paint::VectorLayer},{"Camada 3D",paint::ModelLayer},{"Camada de ajuste",paint::AdjustmentLayer},{"Camada de texto",paint::TextLayer}};
                for(const auto& kind:kinds)m.addAction(kind.first,this,[=]{const int id=document.add(kind.second);document.get(id).name=kind.first.toStdWString();refresh();if(kind.second==paint::AdjustmentLayer)filterPanel();else if(kind.second==paint::TextLayer)activateTool(11);else if(kind.second==paint::VectorLayer)activateTool(10);});
                m.addAction("Camada a partir do canvas",this,[=]{
                    const auto size=canvas->rasterResolution();if(canvas->rasterMemoryBytes()+qint64(size.width())*size.height()*4>512ll*1024*1024){notice("Limite de memória raster atingido.");return;}
                    const auto pixels=renderArtwork(size,true);if(pixels.isNull())return;
                    document.active=document.layers.back().id;const int id=document.add();canvas->setRasterImage(id,pixels);refresh();
                });
                m.addAction("Duplicar camada",this,[=]{
                    duplicateActiveLayer();refresh();
                });menuAt(duplicate,m);
            });
            connectButton(camera,[this]{
                const auto path=QFileDialog::getOpenFileName(this,"Importar imagem",{},"Imagens (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff)");
                if(path.isEmpty())return;const auto id=importMaterial(path,"local");if(!id.isEmpty())placeMaterial(id);
            });
            connectButton(flipCanvasH,[this]{if(applyCanvasQuick(4))updateLayers();});
            connectButton(flipCanvasV,[this]{if(applyCanvasQuick(7))updateLayers();});
            connectButton(clear,[this]{if(canvas->selectionLayerActive){canvas->removeSelection();updateLayers();return;}clearLayerPreview();});
            connectButton(invert,[this]{editLayerPreview(0);});
            connectButton(transform,[this]{activateTool(0);});
            connectButton(flipH,[this]{editLayerPreview(1);});
            connectButton(flipV,[this]{editLayerPreview(2);});
            connectButton(merge,[this]{mergeRasterDown();});
            connectButton(effects,[this]{filterPanel();});
            connectButton(del,[=]{if(!document.get(document.active).locked&&document.layers.size()>1){
                const int id=document.active;clearLayerPreview(false);document.erase();canvas->removeRasterImage(id);refresh();
            }});
            connect(bgGroup,&QButtonGroup::idClicked,w,[=](int i){document.background=i;canvas->update();preview->update();});
            connect(slider,&QSlider::valueChanged,op,&QSpinBox::setValue);
            connect(op,&QSpinBox::valueChanged,w,[=](int v){document.get(document.active).opacity=v;sync();});
            connectButton(minus,[=]{op->setValue(op->value()-1);});connectButton(plus,[=]{op->setValue(op->value()+1);});
            connect(blend,&QComboBox::currentIndexChanged,w,[=](int v){document.get(document.active).blend=v;sync();});
            connect(clip,&QToolButton::toggled,w,[=](bool v){document.get(document.active).clip=v;canvas->update();});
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
        applyWindowColor();layerWindow->fit();layerWindow->show();refreshEditorChrome();placeEditorOverlays();
    }
    void setReferenceVisible(bool visible){
        if(!referenceDock)return;QSignalBlocker guard(referenceDock);
        if(visible){if(!referenceDock->isFloating())referenceDock->setFloating(true);refreshReference();referenceDock->show();referenceDock->raise();}
        else referenceDock->hide();
    }
    void refreshReference(){
        if(!referenceCanvas)return;
        referenceCanvas->quickEyedropperEnabled=quickEyedropper;referenceCanvas->eyedropperCurrentLayer=false;
        referenceCanvas->smooth=canvas?canvas->smooth:true;referenceCanvas->grid=false;referenceCanvas->manga=false;
        referenceModeButton->setText(referenceImageMode?"Referências":"Tela");referenceModeButton->setToolTip(referenceImageMode?"Alternar para visão geral da tela":"Alternar para imagens de referência");
        const bool have=!referenceImages.isEmpty(),imageMode=referenceImageMode;
        referenceImportButton->setVisible(imageMode);referenceMenu->setVisible(imageMode);
        referencePrev->setVisible(imageMode&&have);referenceNext->setVisible(imageMode&&have);referenceCount->setVisible(imageMode&&have);
        if(imageMode){
            referenceCanvas->mirrorSource=nullptr;referenceCanvas->rasterLayers.clear();referenceCanvas->colorMode=0;referenceCanvas->monochromeImage=QImage();
            if(have){
                referenceIndex=std::clamp(referenceIndex,0,int(referenceImages.size())-1);
                referenceCanvas->sourceImage=referenceImages[referenceIndex];referenceDocument.width=referenceCanvas->sourceImage.width();referenceDocument.height=referenceCanvas->sourceImage.height();
                referenceCount->setText(QString("%1 / %2").arg(referenceIndex+1).arg(referenceImages.size()));
            }else{referenceCanvas->sourceImage=QImage();referenceDocument.width=1000;referenceDocument.height=750;}
            if(referenceDocument.layers.empty())referenceDocument.add();referenceCanvas->previewLayerId=referenceDocument.active;referenceCanvas->doc=&referenceDocument;
            referencePrev->setEnabled(referenceIndex>0);referenceNext->setEnabled(referenceIndex+1<referenceImages.size());
        }else{referenceCanvas->sourceImage=QImage();referenceCanvas->mirrorSource=canvas;referenceCanvas->doc=&document;}
        referenceCanvas->update();
    }
    void importReference(){
        const auto paths=QFileDialog::getOpenFileNames(this,"Importar referência",QString(),"Imagens (*.png *.jpg *.jpeg *.webp *.bmp)");
        for(const auto& path:paths){QImageReader reader(path);reader.setAutoTransform(true);const auto size=reader.size();
            if(!size.isValid()||qint64(size.width())*size.height()>64000000)continue;auto img=reader.read();if(!img.isNull())referenceImages.append(img);
        }
        if(!referenceImages.isEmpty())referenceIndex=int(referenceImages.size())-1;
        referenceImageMode=true;refreshReference();referenceCanvas->reset();
    }
    void buildReferenceWindow(){
        referenceDock=new QDockWidget("Referência",this);referenceDock->setAllowedAreas(Qt::NoDockWidgetArea);
        referenceDock->setFeatures(QDockWidget::DockWidgetClosable|QDockWidget::DockWidgetMovable|QDockWidget::DockWidgetFloatable);
        auto* pane=block("panel");auto* l=col(pane,5,5);auto* h=row(nullptr,0,4);
        referenceModeButton=button("Tela");h->addWidget(referenceModeButton,1);
        referenceImportButton=button("Importar","plus");h->addWidget(referenceImportButton);
        referenceMenu=button("⋯");h->addWidget(referenceMenu);l->addLayout(h);
        referenceCanvas=new Canvas;referenceCanvas->setMinimumSize(170,150);referenceCanvas->brushQuickEyedropper=true;referenceCanvas->doc=&document;l->addWidget(referenceCanvas,1);
        auto* nav=row(nullptr,0,4);referencePrev=button("‹");referenceNext=button("›");referenceCount=label("");
        nav->addWidget(referencePrev);nav->addStretch();nav->addWidget(referenceCount);nav->addStretch();nav->addWidget(referenceNext);l->addLayout(nav);
        referenceDock->setWidget(pane);addDockWidget(Qt::RightDockWidgetArea,referenceDock);referenceDock->setFloating(true);referenceDock->resize(315,290);referenceDock->hide();
        connectButton(referenceModeButton,[this]{referenceImageMode=!referenceImageMode;refreshReference();referenceCanvas->reset();});
        connectButton(referenceImportButton,[this]{importReference();});
        connectButton(referencePrev,[this]{if(referenceIndex>0){--referenceIndex;refreshReference();referenceCanvas->reset();}});
        connectButton(referenceNext,[this]{if(referenceIndex+1<referenceImages.size()){++referenceIndex;refreshReference();referenceCanvas->reset();}});
        connectButton(referenceMenu,[this]{QMenu menu;menu.addAction("Adicionar referência",this,[this]{importReference();});auto* remove=menu.addAction("Remover referência",this,[this]{if(!referenceImages.isEmpty()){referenceImages.removeAt(referenceIndex);referenceIndex=std::max(0,std::min(referenceIndex,int(referenceImages.size())-1));refreshReference();referenceCanvas->reset();}});remove->setEnabled(!referenceImages.isEmpty());menu.addAction("Restaurar posição",this,[this]{referenceCanvas->reset();});menuAt(referenceMenu,menu);});
        referenceCanvas->colorSampled=[this](QColor color,int,QPointF,bool){if(color.isValid()&&color.alpha()>0){previousColor=selectedColor();chooseColor(color);}};
        connect(referenceDock,&QDockWidget::visibilityChanged,this,[this](bool visible){if(!visible&&pages&&pages->currentWidget()==editor&&!barsHidden&&!filterMode){referenceWanted=false;if(activePanel=="Visualização"&&optionWindow)if(auto* b=optionWindow->findChild<QCheckBox*>("viewReference")){QSignalBlocker guard(b);b->setChecked(false);}}});
    }
    void viewPanel(){
        if(panelToggle("Visualização"))return;auto* w=block("panel");auto* l=col(w,11,9);
        auto* ref=new QCheckBox("Janela de referência");ref->setObjectName("viewReference");ref->setChecked(referenceWanted);l->addWidget(ref);
        connect(ref,&QCheckBox::toggled,w,[this](bool v){referenceWanted=v;setReferenceVisible(v);});
        l->addWidget(divider());
        auto group=[&](QString name,bool checked,QString action,QString id,std::function<void(bool)> change,std::function<void()> configure){
            auto* h=row(nullptr,0,6);auto* toggle=new QCheckBox(name);toggle->setChecked(checked);toggle->setObjectName(id);h->addWidget(toggle,1);auto* settings=button(action);settings->setObjectName(id+"Settings");h->addWidget(settings);l->addLayout(h);connect(toggle,&QCheckBox::toggled,w,change);connectButton(settings,configure);
        };
        group("Grade",canvas->grid,"Ajustes","viewGrid",[this](bool v){canvas->grid=v;canvas->update();},[this]{closePanel();gridPanel();});
        group("Guias de quadrinhos",canvas->manga,"Ajustes","viewManga",[this](bool v){canvas->manga=v;canvas->update();},[this]{closePanel();mangaViewPanel();});
        l->addWidget(divider());l->addWidget(label("Exibição ao ampliar","section"));
        auto* modes=new QButtonGroup(w);modes->setObjectName("viewZoomModes");modes->setExclusive(true);
        auto* h=row(nullptr,0,5);for(int i=0;i<2;++i){auto* b=button(i?"Pixelizada":"Suave");b->setCheckable(true);b->setChecked(i==(canvas->smooth?0:1));b->setObjectName("viewZoomMode");modes->addButton(b,i);h->addWidget(b,1);}l->addLayout(h);
        connect(modes,&QButtonGroup::idClicked,w,[this](int i){canvas->smooth=i==0;canvas->update();refreshReference();});
        auto* reset=button("Ajustar tela");connectButton(reset,[this]{canvas->reset();});l->addWidget(reset);
        showPanel("Visualização",w,350);
    }
    void gridPanel(){
        auto* w=block("panel");auto* l=col(w,11,8);auto* back=button("Voltar","chevron-left");l->addWidget(back,0,Qt::AlignLeft);connectButton(back,[this]{closePanel();viewPanel();});
        auto* enabled=new QCheckBox("Mostrar grade");enabled->setChecked(canvas->grid);l->addWidget(enabled);connect(enabled,&QCheckBox::toggled,w,[this](bool v){canvas->grid=v;canvas->update();});
        auto* f=new QFormLayout;l->addLayout(f);
        auto add=[&](QString n,QString id,int min,int max,int v,int* target){auto* box=new QSpinBox;box->setObjectName(id);box->setRange(min,max);box->setValue(v);box->setSuffix(" px");f->addRow(n,box);connect(box,&QSpinBox::valueChanged,w,[=](int value){*target=value;canvas->update();});return box;};
        auto* a=add("Intervalo 1","gridInterval1",1,8192,canvas->interval,&canvas->interval);auto* b=add("Intervalo 2","gridInterval2",1,8192,canvas->major,&canvas->major);
        auto* c1=button(""),*c2=button("");f->addRow("Cor da grade 1",c1);f->addRow("Cor da grade 2",c2);
        auto swatch=[](QPushButton* btn,QColor color){btn->setText(color.name());btn->setStyleSheet(QString("background:%1;color:%2;").arg(color.name(),color.lightness()>145?"#172336":"white"));};
        auto choose=[&](QString title,QPushButton* btn,QColor* color){swatch(btn,*color);connectButton(btn,[=]{const auto value=QColorDialog::getColor(*color,this,title);if(value.isValid()){*color=value;swatch(btn,value);canvas->update();}});};
        choose("Cor da grade 1",c1,&canvas->gridColor);choose("Cor da grade 2",c2,&canvas->majorColor);
        auto* x=add("Posição X","gridOriginX",-16384,16384,canvas->offsetX,&canvas->offsetX);auto* y=add("Posição Y","gridOriginY",-16384,16384,canvas->offsetY,&canvas->offsetY);
        auto* hint=label("Arraste o ponto azul na tela para mover a origem.","muted");hint->setWordWrap(true);l->addWidget(hint);
        auto* reset=button("Restaurar");l->addWidget(reset);connectButton(reset,[=]{a->setValue(64);b->setValue(256);x->setValue(0);y->setValue(0);canvas->gridColor="#8095ab";canvas->majorColor="#b8c7d6";swatch(c1,canvas->gridColor);swatch(c2,canvas->majorColor);canvas->update();});
        canvas->gridAdjust=true;canvas->gridOriginChanged=[=]{QSignalBlocker bx(x),by(y);x->setValue(canvas->offsetX);y->setValue(canvas->offsetY);};
        visualFinish(l);showPanel("Ajustes da grade",w,350);canvas->update();
    }
    void mangaViewPanel(){
        auto* w=block("panel");auto* l=col(w,10,8);auto* back=button("Voltar","chevron-left");l->addWidget(back,0,Qt::AlignLeft);connectButton(back,[this]{closePanel();viewPanel();});
        auto draft=std::make_shared<MangaViewSettings>(canvas->effectiveManga());
        auto* sample=new QLabel;sample->setFixedHeight(117);sample->setAlignment(Qt::AlignCenter);l->addWidget(sample);
        auto* enabled=new QCheckBox("Mostrar guias");enabled->setChecked(canvas->manga);l->addWidget(enabled);
        auto* f=new QFormLayout;l->addLayout(f);
        auto* unit=new QComboBox;unit->addItems({"Pixels","Milímetros","Polegadas"});f->addRow("Unidade",unit);
        auto* dpi=new QSpinBox;dpi->setRange(1,1200);dpi->setValue(canvasDpi.value(currentArtwork,300));dpi->setSuffix(" dpi");auto* dpiLabel=label("Resolução");f->addRow(dpiLabel,dpi);dpiLabel->hide();dpi->hide();
        using Field=QPair<QDoubleSpinBox*,double MangaViewSettings::*>;
        auto fields=std::make_shared<QVector<Field>>();
        auto add=[&](QString caption,QString id,double MangaViewSettings::*member,bool signedValue=false){
            auto* box=new QDoubleSpinBox;box->setObjectName(id);box->setDecimals(2);box->setRange(signedValue?-16384:0,16384);box->setSuffix(" px");box->setValue((*draft).*member);f->addRow(caption,box);fields->append(qMakePair(box,member));
        };
        add("Largura da guia de papel","mangaPaperW",&MangaViewSettings::paperW);add("Altura da guia de papel","mangaPaperH",&MangaViewSettings::paperH);
        add("Largura final","mangaFinalW",&MangaViewSettings::finalW);add("Altura final","mangaFinalH",&MangaViewSettings::finalH);
        add("Sangria","mangaBleed",&MangaViewSettings::bleed);add("Largura do quadro interno","mangaInnerW",&MangaViewSettings::innerW);add("Altura do quadro interno","mangaInnerH",&MangaViewSettings::innerH);
        add("Deslocamento X","mangaInnerX",&MangaViewSettings::innerX,true);add("Deslocamento Y","mangaInnerY",&MangaViewSettings::innerY,true);
        auto factor=[=]{return unit->currentIndex()==1?25.4/dpi->value():unit->currentIndex()==2?1.0/dpi->value():1.0;};
        auto draw=[=]{
            QPixmap pm(224,112);pm.fill(Qt::transparent);QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);p.translate(112,56);
            const double fit=std::min(210.0/std::max(1.0,draft->paperW),106.0/std::max(1.0,draft->paperH));
            p.scale(fit,fit);QRectF paper(-draft->paperW/2,-draft->paperH/2,draft->paperW,draft->paperH);p.fillRect(paper,Qt::white);p.setClipRect(paper);
            auto line=[&](double width,double height,QPointF center,QColor color){QPen pen(color,1.3);pen.setCosmetic(true);p.setPen(pen);p.setBrush(Qt::NoBrush);p.drawRect(QRectF(center-QPointF(width/2,height/2),QSizeF(width,height)));};
            line(draft->finalW+2*draft->bleed,draft->finalH+2*draft->bleed,{},draft->bleedColor);line(draft->finalW,draft->finalH,{},draft->finalColor);line(draft->innerW,draft->innerH,QPointF(draft->innerX,draft->innerY),draft->innerColor);sample->setPixmap(pm);
        };
        auto showFields=[=]{const double f=factor();const QString suffix=unit->currentIndex()==1?" mm":unit->currentIndex()==2?" pol":" px";
            for(const auto& entry:*fields){QSignalBlocker guard(entry.first);entry.first->setDecimals(unit->currentIndex()==0?0:2);entry.first->setSuffix(suffix);entry.first->setRange(entry.second==&MangaViewSettings::innerX||entry.second==&MangaViewSettings::innerY?-16384*f:0,16384*f);entry.first->setValue(((*draft).*(entry.second))*f);}draw();};
        for(const auto& entry:*fields)connect(entry.first,&QDoubleSpinBox::valueChanged,w,[=](double value){(*draft).*(entry.second)=value/factor();draw();});
        connect(unit,&QComboBox::currentIndexChanged,w,[=](int i){dpiLabel->setVisible(i!=0);dpi->setVisible(i!=0);showFields();});
        connect(dpi,&QSpinBox::valueChanged,w,[=](int){showFields();});
        auto color=[&](QString name,QColor MangaViewSettings::*member){auto* btn=button("");f->addRow(name,btn);auto repaint=[=]{const QColor c=(*draft).*member;btn->setText(c.name());btn->setStyleSheet(QString("background:%1;color:#172336").arg(c.name()));};repaint();connectButton(btn,[=]{const auto c=QColorDialog::getColor((*draft).*member,this,name);if(c.isValid()){(*draft).*member=c;repaint();draw();}});return repaint;};
        auto r1=color("Cor do quadro interno",&MangaViewSettings::innerColor),r2=color("Cor do corte",&MangaViewSettings::finalColor),r3=color("Cor da sangria",&MangaViewSettings::bleedColor);
        auto* modes=new QComboBox;modes->addItems({"Colorido","Escala de cinza","Preto e branco"});modes->setCurrentIndex(canvas->colorMode);f->addRow("Modo de cor",modes);
        auto* reset=button("Restaurar");connectButton(reset,[=]{*draft=canvas->defaultManga();showFields();r1();r2();r3();});l->addWidget(reset);
        auto* actions=row(nullptr,0,6);auto* cancel=button("Cancelar"),*apply=button("Aplicar","check",true);apply->setObjectName("mangaApply");actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);l->addLayout(actions);
        connectButton(cancel,[this]{closePanel();viewPanel();});
        connectButton(apply,[=]{
            if(draft->paperW<1||draft->paperH<1||draft->finalW<1||draft->finalH<1||draft->innerW<1||draft->innerH<1){notice("Informe dimensões válidas.");return;}
            canvas->mangaSettings=*draft;canvas->manga=enabled->isChecked();canvasDpi[currentArtwork]=dpi->value();canvas->colorMode=modes->currentIndex();canvasColorModes[currentArtwork]=canvas->colorMode;canvas->refreshColorPreview();canvas->update();closePanel();viewPanel();
        });
        showFields();showPanel("Guias de quadrinhos",w,410);
    }
    void clearOptionPrefix(const QString& prefix){
        for(auto it=optionValues.begin();it!=optionValues.end();){if(it.key().startsWith(prefix))it=optionValues.erase(it);else ++it;}
    }
    bool retainsToolSetting(const QString& key) const{
        for(const auto& family:QStringList{"brush.","eraser.","smudge.","blur."})if(key.startsWith(family))return true;
        if(key.startsWith("wand."))return prefOn("saveWand");
        if(key.startsWith("bucket."))return prefOn("saveBucket");
        if(key.startsWith("stroke.fade.")||key.contains(".fade.")||key.endsWith(".1.customFade"))return prefOn("saveFade");
        if(key=="shape.type")return prefOn("saveShape");
        if(key.startsWith("filter."))return prefOn("saveFilter");
        return false;
    }
    QVariantMap retainedToolSettings() const{
        QVariantMap result;for(auto it=optionValues.cbegin();it!=optionValues.cend();++it)if(retainsToolSetting(it.key()))result.insert(it.key(),it.value());return result;
    }
    QVariantList brushCollections() const {
        QVariantList all;for(const auto* collection:{&customBrushes,&customErasers,&customSmudges,&customBlurs}){QVariantList ids;for(int i:*collection)ids.append(i);all.append(QVariant(ids));}return all;
    }
    void restoreBrushCollections(const QVariantList& all){
        QVector<int>* collections[]={&customBrushes,&customErasers,&customSmudges,&customBlurs};
        for(int i=0;i<4;++i){collections[i]->clear();for(const auto& id:all.value(i).toList()){int n=id.toInt();if(n>=0&&n<1000000&&baseTip(n)<brushes.size()&&!collections[i]->contains(n))collections[i]->append(n);}}
        if(customBrushActive&&!customBrushes.contains(brushIndex)){customBrushActive=false;brushIndex=baseTip(brushIndex);}if(customEraserActive&&!customErasers.contains(eraserIndex)){customEraserActive=false;eraserIndex=baseTip(eraserIndex);}if(customSmudgeActive&&!customSmudges.contains(smudgeIndex)){customSmudgeActive=false;smudgeIndex=baseTip(smudgeIndex);}if(customBlurActive&&!customBlurs.contains(blurIndex)){customBlurActive=false;blurIndex=baseTip(blurIndex);}
    }
    void savePrefs(){
        QSettings s("SrTristeSad","PaintInterface");
        s.setValue("toolPosition",toolPosition);s.setValue("popupColumns",columns);s.setValue("tips",showTips);
        s.setValue("invertWheel",canvas->invert);s.setValue("undoMessage",undoMessage);s.setValue("quickEyedropper",quickEyedropper);s.setValue("contentsLayerSelection",contentsLayerSelection);
        s.setValue("brushCollections",brushCollections());s.setValue("preferences",preferences);s.setValue("retainedToolSettings",retainedToolSettings());s.sync();
    }
    void closeEvent(QCloseEvent* event) override {canvas->cancelRasterPointer();stopAnimation();if(persistentSession()){rememberCurrentArtwork();saveGallery();}saveColorLibrary();savePrefs();QMainWindow::closeEvent(event);}
    void applyWindowColor(){
        const int mode=pref("windowColor").toInt();
        const QString bg=mode==1?"rgba(38,38,41,209)":mode==2?"rgba(8,10,13,209)":QString();
        // Keep the approved original stylesheet untouched in the default mode.
        for(auto* bar:{rail,quickTools,bottomDock,toolContext})if(bar)bar->setStyleSheet(bg.isEmpty()?QString():QString("#%1 { background:%2; }").arg(bar->objectName(),bg));
        if(optionWindow)optionWindow->setStyleSheet(bg.isEmpty()?QString():"#optionWindow { background:"+bg+"; }");
        if(layerWindow)layerWindow->setStyleSheet(bg.isEmpty()?QString():"#layerWindow { background:"+bg+"; }");
    }
    void applyPreferences(){
        for(auto it=editableShortcuts.cbegin();it!=editableShortcuts.cend();++it)it.value()->setKey(QKeySequence(preferences.value("shortcut."+it.key(),it.key()).toString(),QKeySequence::PortableText));
        applyWindowColor();
        const QColor color(pref("workspace").toString());canvas->workspaceColor=color.isValid()?color:QColor("#dce2ea");
        canvas->allowViewRotation=prefOn("wheelRotation");canvas->showNativePointer=prefOn("nativeCursor");canvas->cursorCross=prefOn("crosshair");
        canvas->brushCursor=std::clamp(pref("brushCursor").toInt(),0,2);canvas->otherCursor=std::clamp(pref("otherCursor").toInt(),0,1);
        canvas->cursorOffset=QPointF(pref("offsetX").toInt(),pref("offsetY").toInt());
        canvas->quickEyedropperEnabled=quickEyedropper;canvas->eyedropperHold.setInterval(std::clamp(pref("eyedropperMs").toInt(),100,2000));canvas->cancelEyedropper();
        if(referenceCanvas){referenceCanvas->eyedropperHold.setInterval(canvas->eyedropperHold.interval());refreshReference();}
        if(!contentsLayerSelection&&eyedropperLayerTarget)eyedropperLayerTarget->hide();
        updateRail();updateLayers();canvas->update();
    }
    void setPref(const QString& key,const QVariant& value){
        preferences[key]=value;
        if(!value.toBool()){
            if(key=="saveSelection")selectionsByArt.clear();
            if(key=="saveShape"){optionValues.remove("shape.type");updateShapeQuick(ShapeOff);}
            if(key=="saveFade"){for(auto it=optionValues.begin();it!=optionValues.end();){if(it.key().contains(".fade.")||it.key().endsWith(".1.customFade"))it=optionValues.erase(it);else ++it;}}
        }
        applyPreferences();savePrefs();
    }
    void settingsPanel(){
        if(panelToggle("Preferências"))return;
        auto* w=block("panel");auto* l=col(w,10,9);w->setObjectName("preferencesPanel");
        auto* navigation=new QComboBox;navigation->setObjectName("preferencesCategory");
        navigation->addItems({"Gestos e entrada","Interface","Pressão e cursor","Caneta digital","Configurações avançadas","Atalhos","Restauração e backup"});
        l->addWidget(navigation);auto* stack=new QStackedWidget;l->addWidget(stack,1);
        connect(navigation,&QComboBox::currentIndexChanged,stack,&QStackedWidget::setCurrentIndex);
        auto page=[&](QString title){auto* p=block("panel");auto* root=col(p,2,8);root->addWidget(label(title,"section"));stack->addWidget(p);return root;};
        auto hint=[&](QVBoxLayout* root,QString text){auto* h=label(text,"muted");h->setWordWrap(true);root->addWidget(h);};
        auto check=[&](QVBoxLayout* root,QString caption,bool value,std::function<void(bool)> fn){auto* b=new QCheckBox(caption);b->setChecked(value);root->addWidget(b);connect(b,&QCheckBox::toggled,w,fn);return b;};
        auto toggle=[&](QVBoxLayout* root,QString key,QString caption){auto* b=check(root,caption,prefOn(key),[this,key](bool v){setPref(key,v);});b->setObjectName("pref_"+key);return b;};
        auto combo=[&](QFormLayout* form,QString caption,QStringList values,int current,std::function<void(int)> fn){auto* box=new QComboBox;box->addItems(values);box->setCurrentIndex(std::clamp(current,0,int(values.size())-1));form->addRow(caption,box);connect(box,&QComboBox::currentIndexChanged,w,fn);return box;};
        auto number=[&](QFormLayout* form,QString caption,QString key,int low,int high,int step,QString suffix={}){
            auto* spin=new QSpinBox;spin->setRange(low,high);spin->setSingleStep(step);spin->setSuffix(suffix);spin->setValue(pref(key).toInt());spin->setObjectName("pref_"+key);form->addRow(caption,spin);
            connect(spin,&QSpinBox::valueChanged,w,[this,key](int n){setPref(key,n);});return spin;
        };
        auto disabled=[&](QVBoxLayout* root,QString caption,QString reason){auto* b=new QCheckBox(caption);b->setEnabled(false);b->setToolTip(reason);root->addWidget(b);};
        auto buttonRow=[&](QVBoxLayout* root,QString caption,std::function<void()> fn){auto* b=button(caption);root->addWidget(b);connectButton(b,fn);return b;};
        auto* gestures=page("Gestos e entrada");
        check(gestures,"Conta-gotas rápido",quickEyedropper,[this](bool v){quickEyedropper=v;applyPreferences();savePrefs();});
        auto* timings=new QFormLayout;number(timings,"Tempo de ativação","eyedropperMs",100,2000,50," ms");gestures->addLayout(timings);
        check(gestures,"Inverter roda do mouse",canvas->invert,[this](bool v){canvas->invert=v;savePrefs();});
        toggle(gestures,"wheelRotation","Permitir rotação da visualização (Shift + roda)");
        disabled(gestures,"Desfazer com dois dedos","Integração de toque pendente.");
        disabled(gestures,"Refazer com três dedos","Integração de toque pendente.");
        disabled(gestures,"Atraso de reconhecimento dos gestos","Integração de toque pendente.");
        hint(gestures,"Os gestos multitoque aguardam a integração de entrada.");gestures->addStretch();
        auto* ui=page("Interface");
        auto* layoutForm=new QFormLayout;
        combo(layoutForm,"Barra de ferramentas",{"Esquerda","Direita","Popup"},toolPosition,[this](int i){toolPosition=i;updateRail();savePrefs();});
        auto* cols=combo(layoutForm,"Colunas do popup",{"1","2","3"},columns-1,[this](int i){columns=i+1;savePrefs();});cols->setObjectName("pref_popupColumns");
        combo(layoutForm,"Cor das janelas",{"Azul original","Grafite","Preto"},pref("windowColor").toInt(),[this](int v){setPref("windowColor",v);});
        number(layoutForm,"Altura das camadas","layerHeight",47,78,1," px");ui->addLayout(layoutForm);
        toggle(ui,"labels","Mostrar nomes das ferramentas");
        check(ui,"Mostrar dicas de ferramentas",showTips,[this](bool v){showTips=v;updateRail();savePrefs();});
        check(ui,"Mensagens de desfazer e refazer",undoMessage,[this](bool v){undoMessage=v;savePrefs();});
        check(ui,"Janela de referência",referenceWanted,[this](bool v){referenceWanted=v;preferences["reference"]=v;setReferenceVisible(v&&pages->currentWidget()==editor&&!barsHidden);savePrefs();});
        toggle(ui,"smoothNew","Suavizar ao ampliar novas obras");
        toggle(ui,"importSuggest","Sugerir ajustes após importar imagem");
        toggle(ui,"leftGrip","Reordenar camadas pelo lado esquerdo");
        toggle(ui,"wholeThumb","Miniaturas de camadas: tela inteira");
        check(ui,"Selecionar camada pelo conta-gotas",contentsLayerSelection,[this](bool v){contentsLayerSelection=v;applyPreferences();savePrefs();});
        auto* c=button("Cor do fundo da área de trabalho");ui->addWidget(c);connectButton(c,[this]{const QColor color=QColorDialog::getColor(canvas->workspaceColor,this,"Fundo da área de trabalho");if(color.isValid())setPref("workspace",color.name());});
        buttonRow(ui,"Restaurar cor do fundo",[this]{setPref("workspace",preferenceDefaults.value("workspace"));});
        hint(ui,"O tema azul translúcido original permanece como padrão.");
        disabled(ui,"Marca d’água em vídeos","Exportação de vídeo ainda não implementada.");ui->addStretch();
        auto* input=page("Pressão e cursor");
        toggle(input,"pressure","Usar pressão da caneta");
        hint(input,"A curva fica salva para integração ao motor de pincéis. Edite os pontos de 0 a 100%.");
        auto* curve=new QTableWidget;curve->setObjectName("pref_pressureCurve");curve->setColumnCount(2);curve->setHorizontalHeaderLabels({"Pressão de entrada %","Resposta %"});curve->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);curve->setMinimumHeight(115);curve->setMaximumHeight(150);input->addWidget(curve);
        auto* graph=new CurveEditor;input->addWidget(graph);auto fillCurve=[=](QVariantList points){graph->setPoints(points);QSignalBlocker blocker(curve);curve->setRowCount(points.size());for(int i=0;i<points.size();++i){const auto point=points[i].toList();if(point.size()!=2)continue;for(int j=0;j<2;++j){auto* cell=new QTableWidgetItem(QString::number(qRound(point[j].toDouble()*100)));if(j==0&&(i==0||i==points.size()-1))cell->setFlags(cell->flags()&~Qt::ItemIsEditable);curve->setItem(i,j,cell);}}};
        auto commitCurve=[=]{QVariantList points;int previous=-1;for(int i=0;i<curve->rowCount();++i){if(!curve->item(i,0)||!curve->item(i,1))continue;bool xOk=false,yOk=false;int x=curve->item(i,0)->text().toInt(&xOk),y=curve->item(i,1)->text().toInt(&yOk);if(!xOk||!yOk||x<=previous||x<0||x>100||y<0||y>100){fillCurve(pref("pressureCurve").toList());notice("Use valores de 0 a 100, com pressão crescente.");return;}previous=x;points.append(QVariant(QVariantList{x/100.0,y/100.0}));}if(points.size()>=2){graph->setPoints(points);setPref("pressureCurve",points);}};
        graph->changed=[=](QVariantList points){fillCurve(points);setPref("pressureCurve",points);};
        fillCurve(pref("pressureCurve").toList());connect(curve,&QTableWidget::cellChanged,w,[=](int,int){commitCurve();});
        auto* curveTools=row(nullptr,0,4);auto* add=button("+ Ponto");auto* remove=button("− Ponto");auto* reset=button("Linear");curveTools->addWidget(add);curveTools->addWidget(remove);curveTools->addWidget(reset);input->addLayout(curveTools);
        connectButton(add,[=]{auto points=pref("pressureCurve").toList();int best=-1;double gap=0;for(int i=0;i+1<points.size();++i){double width=points[i+1].toList()[0].toDouble()-points[i].toList()[0].toDouble();if(width>gap){best=i;gap=width;}}if(best<0||gap<.02||points.size()>=21)return;auto a=points[best].toList(),b=points[best+1].toList();points.insert(best+1,QVariant(QVariantList{qRound((a[0].toDouble()+b[0].toDouble())*50)/100.0,qRound((a[1].toDouble()+b[1].toDouble())*50)/100.0}));fillCurve(points);setPref("pressureCurve",points);});
        connectButton(remove,[=]{int i=curve->currentRow();auto points=pref("pressureCurve").toList();if(i<=0||i>=points.size()-1)return;points.removeAt(i);fillCurve(points);setPref("pressureCurve",points);});
        connectButton(reset,[=]{auto points=preferenceDefaults.value("pressureCurve").toList();fillCurve(points);setPref("pressureCurve",points);});
        buttonRow(input,"Predefinição de pressão leve",[=]{QVariantList points{QVariant(QVariantList{0.0,0.0}),QVariant(QVariantList{.25,.55}),QVariant(QVariantList{.5,.78}),QVariant(QVariantList{1.0,1.0})};fillCurve(points);setPref("pressureCurve",points);});
        auto* cursorForm=new QFormLayout;
        combo(cursorForm,"Cursor do pincel",{"Nenhum","Contorno da espessura","Amostra da ponta"},pref("brushCursor").toInt(),[this](int v){setPref("brushCursor",v);});
        combo(cursorForm,"Outras ferramentas",{"Nenhum","Ícone da ferramenta"},pref("otherCursor").toInt(),[this](int v){setPref("otherCursor",v);});
        auto* x=number(cursorForm,"Deslocamento X","offsetX",-100,100,1," px");auto* y=number(cursorForm,"Deslocamento Y","offsetY",-100,100,1," px");input->addLayout(cursorForm);
        toggle(input,"crosshair","Marca central em cruz");toggle(input,"nativeCursor","Mostrar cursor do mouse");
        buttonRow(input,"Restaurar deslocamento",[=]{x->setValue(0);y->setValue(0);});
        hint(input,"O deslocamento afeta a prévia do cursor; o traço real depende do motor.");input->addStretch();
        auto* stylus=page("Caneta digital");
        hint(stylus,"A integração com drivers de mesas digitalizadoras ainda não está disponível nesta interface.");
        disabled(stylus,"Configurar caneta compatível","Driver pendente.");disabled(stylus,"Rejeição da palma da mão","Entrada multitoque pendente.");disabled(stylus,"Ações dos botões 1 e 2","Driver pendente.");disabled(stylus,"Cursor adaptado à situação","Driver pendente.");stylus->addStretch();
        auto* advanced=page("Configurações avançadas");
        toggle(advanced,"saveWand","Salvar ajustes da varinha mágica");toggle(advanced,"saveBucket","Salvar ajustes do balde");
        toggle(advanced,"saveFade","Salvar afinamento do traço");toggle(advanced,"saveShape","Salvar forma selecionada");
        toggle(advanced,"saveSelection","Manter seleção por obra nesta sessão");toggle(advanced,"saveFilter","Salvar parâmetros de filtros");
        toggle(advanced,"selectNewLayer","Selecionar camada recém-adicionada");
        disabled(advanced,"Salvar parâmetros de camadas de ajuste","Camadas de ajuste reais dependem do motor.");disabled(advanced,"Espessura relativa às dimensões da tela","Motor de pintura pendente.");disabled(advanced,"Previsão do traço","Motor de pintura pendente.");disabled(advanced,"Concluir histórico por toque","Histórico de pintura pendente.");advanced->addStretch();
        auto* keys=page("Atalhos disponíveis");
        const QList<QPair<QString,QString>> keyList={{"B","Pincel"},{"E","Borracha"},{"T","Ferramentas"},{"L","Camadas"},{"C","Cor"},{"[ / ]","Diminuir / aumentar ponta"},{"Esc","Fechar painel ou voltar"},{"Ctrl+C","Copiar seleção"},{"Ctrl+X","Recortar seleção"},{"Ctrl+V","Colar seleção"},{"Espaço + arrastar","Mover tela"},{"Roda","Ampliar / reduzir"},{"Shift + roda","Rotacionar tela"}};
        for(const auto& key:keyList){auto* h=row(nullptr,0,8);h->addWidget(label(key.second),1);
            if(editableShortcuts.contains(key.first)){auto* edit=new QKeySequenceEdit(editableShortcuts.value(key.first)->key());edit->setMaximumSequenceLength(1);h->addWidget(edit);
                connect(edit,&QKeySequenceEdit::editingFinished,w,[this,edit,key]{auto sequence=edit->keySequence();for(auto it=editableShortcuts.cbegin();it!=editableShortcuts.cend();++it)if(it.key()!=key.first&&!sequence.isEmpty()&&it.value()->key()==sequence){notice("Este atalho já está em uso.");edit->setKeySequence(editableShortcuts.value(key.first)->key());return;}preferences["shortcut."+key.first]=sequence.toString(QKeySequence::PortableText);applyPreferences();savePrefs();});}
            else h->addWidget(label(key.first,"muted"));keys->addLayout(h);}
        buttonRow(keys,"Restaurar atalhos",[this]{for(auto it=preferences.begin();it!=preferences.end();)if(it.key().startsWith("shortcut."))it=preferences.erase(it);else ++it;applyPreferences();savePrefs();closePanel();settingsPanel();});keys->addStretch();
        auto* restore=page("Restauração e backup");
        auto resetAction=[&](QString caption,std::function<void()> action){buttonRow(restore,caption,[this,caption,action]{if(QMessageBox::question(this,"Confirmar",caption+"?")!=QMessageBox::Yes)return;action();savePrefs();notice("Configurações restauradas.");});};
        resetAction("Restaurar pincéis básicos",[this]{for(const auto& name:QStringList{"brush","eraser","smudge","blur"})clearOptionPrefix(name+".basic.");updateBrushPreview();});
        resetAction("Remover pincéis personalizados",[this]{for(const auto& name:QStringList{"brush","eraser","smudge","blur"})clearOptionPrefix(name+".custom.");customBrushes.clear();customErasers.clear();customSmudges.clear();customBlurs.clear();customBrushActive=customEraserActive=customSmudgeActive=customBlurActive=false;brushIndex=baseTip(brushIndex);eraserIndex=baseTip(eraserIndex);smudgeIndex=baseTip(smudgeIndex);blurIndex=baseTip(blurIndex);updateBrushPreview();});
        resetAction("Restaurar paleta de cores",[this]{swatches=defaultSwatches();saveColorLibrary();});
        resetAction("Restaurar parâmetros de filtros",[this]{clearOptionPrefix("filter.");});
        resetAction("Remover imagens de referência",[this]{referenceImages.clear();referenceIndex=0;refreshReference();});
        resetAction("Restaurar preferências",[this]{preferences.clear();toolPosition=0;columns=3;showTips=undoMessage=quickEyedropper=contentsLayerSelection=true;canvas->invert=false;referenceWanted=false;setReferenceVisible(false);applyPreferences();closePanel();settingsPanel();});
        buttonRow(restore,"Exportar backup de configurações",[this]{
            const auto path=QFileDialog::getSaveFileName(this,"Backup de configurações","preferencias-paint.json","JSON (*.json)");if(path.isEmpty())return;
            QVariantMap values=preferenceDefaults;for(auto it=preferences.cbegin();it!=preferences.cend();++it)values[it.key()]=it.value();
            QVariantMap backup{{"format","PaintInterface-preferences-1"},{"preferences",values},{"toolSettings",retainedToolSettings()},{"brushCollections",brushCollections()},{"toolPosition",toolPosition},{"columns",columns},{"tips",showTips},{"undoMessage",undoMessage},{"quickEyedropper",quickEyedropper},{"contentsLayerSelection",contentsLayerSelection},{"invertWheel",canvas->invert}};
            QSaveFile file(path);if(!file.open(QIODevice::WriteOnly)){notice("Não foi possível criar o backup.");return;}const QByteArray data=QJsonDocument::fromVariant(backup).toJson();if(file.write(data)!=data.size()||!file.commit()){notice("Falha ao salvar o backup.");return;}notice("Backup salvo.");
        });
        buttonRow(restore,"Importar backup de configurações",[this]{
            const auto path=QFileDialog::getOpenFileName(this,"Restaurar configurações",{},"JSON (*.json)");if(path.isEmpty())return;
            QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>4*1024*1024){notice("Backup inválido.");return;}
            QJsonParseError error;auto doc=QJsonDocument::fromJson(file.readAll(),&error);auto values=doc.toVariant().toMap();
            if(error.error!=QJsonParseError::NoError||values.value("format").toString()!="PaintInterface-preferences-1"){notice("Formato de backup inválido.");return;}
            auto incoming=values.value("preferences").toMap();for(auto it=incoming.cbegin();it!=incoming.cend();++it)if((preferenceDefaults.contains(it.key())&&it.key()!="pressureCurve")||(it.key().startsWith("shortcut.")&&editableShortcuts.contains(it.key().mid(9))))preferences[it.key()]=it.value();
            auto curve=incoming.value("pressureCurve").toList();bool valid=curve.size()>=2&&curve.size()<=21;double previous=-1;for(const auto& point:curve){auto p=point.toList();if(p.size()!=2){valid=false;break;}double x=p[0].toDouble(),y=p[1].toDouble();if(x<=previous||x<0||x>1||y<0||y>1)valid=false;previous=x;}if(valid&&curve.first().toList()[0].toDouble()==0&&previous==1)preferences["pressureCurve"]=curve;
            auto settings=values.value("toolSettings").toMap();for(auto it=settings.cbegin();it!=settings.cend();++it)if(retainsToolSetting(it.key()))optionValues[it.key()]=it.value();
            toolPosition=std::clamp(values.value("toolPosition",0).toInt(),0,2);columns=std::clamp(values.value("columns",3).toInt(),1,3);
            showTips=values.value("tips",true).toBool();undoMessage=values.value("undoMessage",true).toBool();quickEyedropper=values.value("quickEyedropper",true).toBool();contentsLayerSelection=values.value("contentsLayerSelection",true).toBool();canvas->invert=values.value("invertWheel",false).toBool();referenceWanted=prefOn("reference");
            if(values.contains("brushCollections"))restoreBrushCollections(values.value("brushCollections").toList());applyPreferences();savePrefs();closePanel();settingsPanel();notice("Backup restaurado.");
        });
        for(const auto& name:QStringList{"Reiniciar tutoriais","Restaurar ajustes de camadas de ajuste","Restaurar driver de caneta","Desinstalar fontes adicionadas","Limpar cache de padrões dos pincéis"}){auto* b=button(name);b->setEnabled(false);b->setToolTip("Recurso ainda não disponível neste projeto.");restore->addWidget(b);}
        buttonRow(restore,"Sobre e licenças",[this]{QMessageBox::aboutQt(this,"Biblioteca Qt");});
        hint(restore,"Backup local em JSON. Serviços online, conta e sincronização não fazem parte desta versão.");restore->addStretch();
        showPanel("Preferências",w,440);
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
    void colorField(QFormLayout* f,QString key,QString caption,QColor initial=Qt::black,std::function<void()> changed={}){
        auto* b=button("");auto update=[=]{QColor c=optionValues.value(key,initial).value<QColor>();b->setText(c.name());b->setStyleSheet(QString("background:%1;color:%2;").arg(c.name(),c.lightness()>145?"#172336":"white"));};
        update();f->addRow(caption,b);connectButton(b,[=]{QColor c=QColorDialog::getColor(optionValues.value(key,initial).value<QColor>(),this,caption);if(c.isValid()){optionValues[key]=c;update();if(changed)changed();}});
    }
    void configPanel(QString name,int width,std::function<void(QFormLayout*,QVBoxLayout*)> populate){
        if(panelToggle(name))return;auto* w=block("panel");auto* l=col(w,12,8);auto* f=new QFormLayout;f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        l->addLayout(f);populate(f,l);
        auto* note=label("Ajustes da interface · processamento de imagem ainda não integrado.","muted");note->setWordWrap(true);l->addWidget(note);
        auto* ok=button("Concluir","check",true);l->addWidget(ok);connectButton(ok,[this]{closePanel();});showPanel(name,w,width);
    }
    bool selectionRasterAvailable()const{
        return canvas->doc&&!document.layers.empty()&&document.get(document.active).kind==paint::RasterLayer&&
            std::none_of(canvas->materialLayers.begin(),canvas->materialLayers.end(),[this](const auto& m){return m.layerId==document.active;});
    }
    QImage activeRaster()const{return canvas->rasterImage(document.active);}
    void saveSelectionRaster(const QImage& image){
        canvas->setRasterImage(document.active,image);
        if(currentArtwork>0){if(document.active==canvas->previewLayerId)importedImages[currentArtwork]=image;else rastersByArt[currentArtwork]=canvas->rasterLayers;}
        canvas->update();
    }
    void selectOpacity(){
        if(!selectionRasterAvailable()){notice("A camada atual não tem pixels na prévia.");return;}
        canvas->setSelection(canvas->opacitySelection());
    }
    bool copySelection(bool cut){
        if(!selectionRasterAvailable()||activeRaster().isNull()){notice("A camada atual não tem imagem raster na prévia.");return false;}
        if(cut&&(document.get(document.active).locked||document.get(document.active).alpha)){notice("Camada bloqueada.");return false;}
        QImage copy=activeRaster().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QImage mask=canvas->selectionMask;
        if(!mask.isNull()){
            QPainter p(&copy);p.setCompositionMode(QPainter::CompositionMode_DestinationIn);p.drawImage(copy.rect(),mask);p.end();
        }
        // Crop the clipboard to its visible bounds, preserving the source position.
        int left=copy.width(),top=copy.height(),right=-1,bottom=-1;
        for(int y=0;y<copy.height();++y){const auto* line=reinterpret_cast<const QRgb*>(copy.constScanLine(y));for(int x=0;x<copy.width();++x)if(qAlpha(line[x])){left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}}
        if(right<left){notice("Nenhum pixel selecionado.");return false;}
        const QRect bounds(QPoint(left,top),QPoint(right,bottom));selectionClipboard=copy.copy(bounds);
        const double sx=double(document.width)/copy.width(),sy=double(document.height)/copy.height();
        selectionClipboardCenter=QPointF((bounds.x()+bounds.width()/2.0-copy.width()/2.0)*sx,(bounds.y()+bounds.height()/2.0-copy.height()/2.0)*sy);selectionClipboardPhysicalSize=QSizeF(bounds.width()*sx,bounds.height()*sy);
        QApplication::clipboard()->setImage(selectionClipboard);
        if(cut){QImage edited=activeRaster().convertToFormat(QImage::Format_ARGB32_Premultiplied);QPainter p(&edited);
            if(mask.isNull()){p.setCompositionMode(QPainter::CompositionMode_Clear);p.fillRect(edited.rect(),Qt::transparent);}
            else{p.setCompositionMode(QPainter::CompositionMode_DestinationOut);p.drawImage(edited.rect(),mask);}p.end();saveSelectionRaster(edited);}
        return true;
    }
    void clearSelectionLayer(){
        if(!selectionRasterAvailable()||activeRaster().isNull()){notice("A camada atual não tem imagem raster na prévia.");return;}
        if(document.get(document.active).locked||document.get(document.active).alpha){notice("Camada ou alfa bloqueados.");return;}
        QImage edited=activeRaster().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        if(canvas->selectionMask.isNull())edited.fill(Qt::transparent);
        else{QPainter p(&edited);p.setCompositionMode(QPainter::CompositionMode_DestinationOut);p.drawImage(edited.rect(),canvas->selectionMask);p.end();}
        saveSelectionRaster(edited);closePanel();selectionPanel();
    }
    void pasteSelectionPanel(){
        const QImage image=QApplication::clipboard()->image();
        if(image.isNull()){notice("Nenhuma imagem na área de transferência.");return;}
        if(!selectionRasterAvailable()||document.get(document.active).locked){notice("Selecione uma camada raster desbloqueada da prévia.");return;}
        if(qint64(document.width)*document.height>64000000||qint64(image.width())*image.height()>64000000){notice("Imagem grande demais para a prévia.");return;}
        closePanel();canvas->pasteImage=image;canvas->pastePhysicalSize=image==selectionClipboard?selectionClipboardPhysicalSize:QSizeF(image.size());canvas->pasteCenter=image==selectionClipboard?selectionClipboardCenter:QPointF();canvas->pasteActive=true;canvas->update();
        auto* w=block("panel");auto* l=col(w,10,8);auto* note=label("Arraste a imagem para posicionar antes de colar.","muted");note->setWordWrap(true);l->addWidget(note);
        auto* h=row(nullptr,0,6);auto* cancel=button("Cancelar"),*apply=button("Colar","check",true);h->addStretch();h->addWidget(cancel);h->addWidget(apply);l->addLayout(h);
        connectButton(cancel,[this]{closePanel();selectionPanel();});
        connectButton(apply,[this]{
            if(!selectionRasterAvailable()||document.get(document.active).locked){closePanel();return;}
            QImage target=canvas->rasterForEdit(document.active);
            if(target.isNull())return;QPainter p(&target);if(document.get(document.active).alpha)p.setCompositionMode(QPainter::CompositionMode_SourceAtop);p.scale(double(target.width())/document.width,double(target.height())/document.height);p.translate(document.width/2.0,document.height/2.0);p.drawImage(QRectF(canvas->pasteCenter-QPointF(canvas->pastePhysicalSize.width()/2.0,canvas->pastePhysicalSize.height()/2.0),canvas->pastePhysicalSize),canvas->pasteImage);p.end();
            saveSelectionRaster(target);closePanel();selectionPanel();
        });showPanel("Colar",w,330);
    }
    void expandSelectionPanel(){
        if(canvas->selectionMask.isNull()){notice("Crie uma seleção primeiro.");return;}
        closePanel();const QImage base=canvas->selectionMask;canvas->selectionDraftActive=true;canvas->selectionDraft=base;
        auto* w=block("panel");auto* l=col(w,10,8);auto* timer=new QTimer(w);timer->setSingleShot(true);timer->setInterval(80);
        QSpinBox *amount=nullptr,*soft=nullptr;
        amount=visualSlider(l,"selection.expand","Expandir em",-1000,1000,0," px",[=]{timer->start();});
        soft=visualSlider(l,"selection.antialias","Antisserrilhamento",0,30,0," px",[=]{timer->start();});
        auto preview=[=]{if(!canvas->selectionDraftActive||activePanel!="Expandir / contrair")return;const double factor=double(base.width())/document.width;canvas->selectionDraft=selectionDistance(base,amount->value()*factor,soft->value()*factor);canvas->rebuildSelectionOverlay();};
        connect(timer,&QTimer::timeout,w,preview);
        auto* h=row(nullptr,0,6);auto* reset=button("Restaurar"),*cancel=button("Cancelar"),*apply=button("Aplicar","check",true);h->addWidget(reset);h->addStretch();h->addWidget(cancel);h->addWidget(apply);l->addLayout(h);
        connectButton(reset,[=]{amount->setValue(0);soft->setValue(0);preview();});
        connectButton(cancel,[this]{closePanel();selectionPanel();});
        connectButton(apply,[=]{preview();const auto result=canvas->selectionDraft;closePanel();canvas->setSelection(result);selectionPanel();});
        showPanel("Expandir / contrair",w,400);preview();
    }
    QImage matchSelectionColors(const QImage& source,const QMap<int,QPointF>& points,int fuzz,int range,bool alphaOnly=false,bool unpainted=false)const{
        QImage result=emptySelectionMask(source.size());if(points.isEmpty()||source.isNull())return result;
        struct Sample{QPointF p;QRgb c;};QVector<Sample> samples;
        for(auto p:points){const auto pt=canvas->maskPoint(p);const int x=std::clamp(qFloor(pt.x()),0,source.width()-1),y=std::clamp(qFloor(pt.y()),0,source.height()-1);samples.append({QPointF(x,y),source.pixelColor(x,y).rgba()});}
        const double limit=std::max(1.0,510.0*fuzz/100.0),spatial=range*double(source.width())/document.width,limit2=limit*limit,spatial2=spatial*spatial;
        for(int y=0;y<source.height();++y){const auto* in=reinterpret_cast<const QRgb*>(source.constScanLine(y));auto* out=reinterpret_cast<QRgb*>(result.scanLine(y));
            for(int x=0;x<source.width();++x){const QRgb c=qUnpremultiply(in[x]);int best=0;
                for(const auto& s:samples){
                    const double dx=x-s.p.x(),dy=y-s.p.y();if(range&&dx*dx+dy*dy>spatial2)continue;
                    const int dr=qRed(c)-qRed(s.c),dg=qGreen(c)-qGreen(s.c),db=qBlue(c)-qBlue(s.c),da=qAlpha(c)-qAlpha(s.c);
                    const int d2=(alphaOnly||(unpainted&&qAlpha(s.c)<16))?4*da*da:dr*dr+dg*dg+db*db+da*da;
                    if(d2<=limit2)best=std::max(best,qRound(255*std::clamp((limit-std::sqrt(double(d2)))/std::max(1.0,limit*.15),0.0,1.0)));
                    if(best==255)break;
                }
                out[x]=qRgba(best,best,best,best);
            }
        }return result;
    }
    void colorRangePanel(){
        closePanel();canvas->selectionDraftActive=true;canvas->colorRangeActive=true;canvas->colorPointSlot=0;canvas->colorPoints.clear();canvas->selectionDraft=canvas->selectionMask;
        const QImage source=canvas->renderSelectionSource(false,true),base=canvas->selectionMask;
        auto* w=block("panel");auto* l=col(w,10,8);auto* show=new QCheckBox("Mostrar seleção");show->setChecked(true);l->addWidget(show);
        auto* points=new QButtonGroup(w);points->setExclusive(true);points->setObjectName("selectionColorPoints");
        auto* h=row(nullptr,0,5);h->addWidget(label("Pontos"));
        for(int i=0;i<5;++i){auto* btn=button(QString::number(i+1));btn->setCheckable(true);btn->setChecked(i==0);btn->setObjectName("colorPoint");btn->setToolTip("Ponto de referência "+QString::number(i+1));points->addButton(btn,i);h->addWidget(btn,1);}
        auto* remove=button("−");remove->setToolTip("Remover ponto atual");h->addWidget(remove);l->addLayout(h);
        auto* timer=new QTimer(w);timer->setSingleShot(true);timer->setInterval(90);
        auto* fuzzy=visualSlider(l,"selection.fuzzy","Tolerância",0,100,6,"%",[=]{timer->start();});
        auto* range=visualSlider(l,"selection.range","Alcance",0,10000,0," px",[=]{timer->start();});range->setSpecialValueText("Sem limite");
        auto* modes=new QButtonGroup(w);modes->setExclusive(true);auto* mh=row(nullptr,0,5);for(int i=0;i<3;++i){auto* btn=button(QStringList{"Definir","Adicionar","Subtrair"}[i]);btn->setCheckable(true);btn->setChecked(i==0);btn->setObjectName("colorPoint");modes->addButton(btn,i);mh->addWidget(btn,1);}l->addLayout(mh);
        auto preview=[=]{if(!canvas->colorRangeActive||activePanel!="Intervalo de cores")return;canvas->selectionDraft=canvas->colorPoints.isEmpty()?base:composeSelection(base,matchSelectionColors(source,canvas->colorPoints,fuzzy->value(),range->value()),modes->checkedId());canvas->showSelectionDraft=show->isChecked();canvas->rebuildSelectionOverlay();};
        auto syncPoints=[=]{for(int i=0;i<5;++i){auto* btn=points->button(i);btn->setText(QString::number(i+1)+(canvas->colorPoints.contains(i)?" •":""));btn->setChecked(i==canvas->colorPointSlot);}timer->start();};
        canvas->colorPointsChanged=syncPoints;
        connect(points,&QButtonGroup::idClicked,w,[this](int i){canvas->colorPointSlot=i;canvas->update();});
        connectButton(remove,[=]{canvas->colorPoints.remove(canvas->colorPointSlot);syncPoints();canvas->update();});
        connect(modes,&QButtonGroup::idClicked,w,[=](int){timer->start();});connect(show,&QCheckBox::toggled,w,[=](bool){preview();});connect(timer,&QTimer::timeout,w,preview);
        auto* note=label("Escolha um ponto e toque na imagem. Arraste para ajustar.","muted");note->setWordWrap(true);l->addWidget(note);
        auto* actions=row(nullptr,0,5);auto* reset=button("Restaurar"),*cancel=button("Cancelar"),*apply=button("Aplicar","check",true);actions->addWidget(reset);actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);l->addLayout(actions);
        connectButton(reset,[=]{canvas->colorPoints.clear();canvas->colorPointSlot=0;fuzzy->setValue(6);range->setValue(0);modes->button(0)->setChecked(true);syncPoints();preview();});
        connectButton(cancel,[this]{closePanel();selectionPanel();});
        connectButton(apply,[=]{preview();const auto result=canvas->selectionDraft;closePanel();canvas->setSelection(result);selectionPanel();});
        showPanel("Intervalo de cores",w,450);preview();
    }
    // Use the same reference and connected-region algorithm for the wand and bucket.
    // The reference resolution is bounded by maskSize to keep UI latency and memory predictable.
    QImage referenceRegion(const QString& k,QPointF point,bool connected){
        const int ref=std::clamp(optionValues.value(k+"source",2).toInt(),0,2);
        int layer=ref==0?document.active:ref==1?optionValues.value(k+"sourceLayer",document.active).toInt():-1;
        if(layer>=0&&std::none_of(document.layers.begin(),document.layers.end(),[=](const paint::Layer& l){return l.id==layer;}))layer=document.active;
        const bool alphaOnly=optionValues.value(k+"limit",1).toInt()==0;
        const bool unpainted=optionValues.value(k+"unpainted",false).toBool();
        const QImage source=canvas->renderSelectionSource(false,layer<0&&!alphaOnly&&!unpainted,layer);
        if(source.isNull()||!canvas->artworkRect().contains(point))return {};
        QMap<int,QPointF> points;points[0]=point;
        QImage mask=matchSelectionColors(source,points,optionValues.value(k+"tolerance",5).toInt(),0,alphaOnly,unpainted);
        if(!connected||mask.isNull())return mask;
        const int w=mask.width(),h=mask.height();
        paint::raster::Mask bytes(std::size_t(w)*h);
        for(int y=0;y<h;++y){const auto* row=reinterpret_cast<const QRgb*>(mask.constScanLine(y));for(int x=0;x<w;++x)bytes[std::size_t(y)*w+x]=qAlpha(row[x]);}
        const auto pt=canvas->maskPoint(point);
        const auto region=paint::raster::component(bytes,w,h,std::clamp(qFloor(pt.x()),0,w-1),std::clamp(qFloor(pt.y()),0,h-1),optionValues.value(k+"gapRecognition",false).toBool());
        if(region.empty())return {};
        for(int y=0;y<h;++y){auto* row=reinterpret_cast<QRgb*>(mask.scanLine(y));for(int x=0;x<w;++x){const int a=region[std::size_t(y)*w+x];row[x]=qRgba(a,a,a,a);}}
        return mask;
    }
    QImage expandRegion(const QImage& mask,const QString& k,double defaultExpansion,bool underside=false){
        if(mask.isNull())return {};
        const double expand=(optionValues.value(k+"expand",defaultExpansion).toDouble()+(underside?1.0:0.0))*double(mask.width())/document.width;
        return expand?selectionDistance(mask,expand,0):mask;
    }
    void selectWandPreview(QPointF point){
        auto mask=referenceRegion("wand.",point,optionValues.value("wand.continuous",true).toBool());
        if(mask.isNull())return;
        mask=expandRegion(mask,"wand.",.5,optionValues.value("wand.underside",false).toBool());
        canvas->setSelection(composeSelection(canvas->selectionMask,mask,optionValues.value("wand.mode",1).toInt()));
    }
    QImage polygonRegion(const QPolygonF& polygon)const{
        if(polygon.size()<3)return {};
        auto mask=emptySelectionMask(canvas->maskSize());QPainter p(&mask);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);p.setBrush(Qt::white);
        QPolygonF pixelPolygon;for(const auto& point:polygon)pixelPolygon<<canvas->maskPoint(point);
        p.drawPolygon(pixelPolygon);p.end();return mask;
    }
    paint::raster::Stroke rasterStroke;
    QImage rasterBefore,rasterBase;
    int rasterAction=-1,rasterLayerBefore=0;
    QPointF rasterStart,rasterLast;
    QColor rasterFirst,rasterSecond;
    bool rasterAlphaLock=false;
    QPointF rasterPixel(QPointF point)const{
        const auto bounds=canvas->artworkRect();
        return {(point.x()-bounds.left())*rasterBase.width()/bounds.width(),
                (point.y()-bounds.top())*rasterBase.height()/bounds.height()};
    }
    void clearRasterGesture(){
        rasterStroke.clear();rasterBefore=QImage();rasterBase=QImage();rasterAction=-1;
        canvas->rasterGuideKind=0;canvas->rasterGuide.clear();
    }
    void cancelRasterGesture(){
        if(rasterAction<0)return;
        canvas->setRasterImage(rasterLayerBefore,rasterBefore);
        clearRasterGesture();canvas->refreshColorPreview();canvas->update();
    }
    bool beginRasterGesture(QPointF point){
        if(filterMode||animationPlaying||!canvas->doc||canvas->selectionLayerActive||document.layers.empty())return false;
        const int special=activeTool==8?specialMode():-1;
        const int action=activeTool==4?0:activeTool==5?1:special==1?2:special==2?3:special==6?4:special==7?5:-1;
        if(action<0)return false;
        const auto& layer=document.get(document.active);
        if(!selectionRasterAvailable()||layer.locked||!layer.visible){
            notice("Selecione a camada raster editável da prévia.");return false;
        }
        const bool erase=action==1||action==3;
        if(erase&&layer.alpha){notice("Desative o bloqueio de alfa para apagar.");return false;}
        commitHistory();rasterBefore=activeRaster();rasterLayerBefore=document.active;
        rasterBase=canvas->rasterForEdit(document.active);
        if(rasterBase.isNull()){clearRasterGesture();notice("Limite de memória raster atingido.");return false;}
        rasterAlphaLock=layer.alpha;rasterAction=action;rasterStart=rasterLast=point;
        rasterFirst=erase?QColor(Qt::white):canvas->displayColor(currentColor);
        rasterFirst.setAlphaF(opacityBox->value()/100.0);
        rasterSecond=canvas->displayColor(previousColor);rasterSecond.setAlphaF(rasterFirst.alphaF());
        if(action>=4){
            const QString k=specialKey(special);
            if(optionValues.value(k+"gradientMode",0).toInt()==0){rasterSecond=rasterFirst;rasterSecond.setAlpha(0);}
            if(optionValues.value(k+"reverse",false).toBool())std::swap(rasterFirst,rasterSecond);
        }
        if(action<=1){
            const double width=std::max(.1,sizeBox->value()*rasterBase.width()/document.width);
            if(!rasterStroke.begin(rasterBase,canvas->selectionMask,rasterFirst,width,erase,rasterAlphaLock)){clearRasterGesture();return false;}
            canvas->setRasterImage(rasterLayerBefore,rasterBase);
            rasterStroke.segment(canvas->rasterImageRef(rasterLayerBefore),rasterPixel(point),rasterPixel(point));
            canvas->refreshColorPreview();
        }else{
            canvas->rasterGuideKind=action<=3?1:action==4?2:3;
            canvas->rasterGuide.clear();canvas->rasterGuide<<point;if(action>=4)canvas->rasterGuide<<point;
        }
        canvas->update();return true;
    }
    void moveRasterGesture(QPointF point){
        if(rasterAction<0||point==rasterLast)return;
        if(rasterAction<=1){
            rasterStroke.segment(canvas->rasterImageRef(rasterLayerBefore),rasterPixel(rasterLast),rasterPixel(point));canvas->refreshColorPreview();
        }else if(rasterAction<=3){
            if(canvas->rasterGuide.isEmpty()||QLineF(canvas->rasterGuide.last(),point).length()>=.5/canvas->viewScale())canvas->rasterGuide<<point;
        }else canvas->rasterGuide.last()=point;
        rasterLast=point;canvas->update();
    }
    void finishRasterGesture(QPointF point){
        if(rasterAction<0)return;
        moveRasterGesture(point);
        if(document.active!=rasterLayerBefore){cancelRasterGesture();return;}
        QImage result=activeRaster();
        if(rasterAction>=2){
            QImage ink;
            if(rasterAction<=3){QPolygonF pixels;for(const auto& p:canvas->rasterGuide)pixels<<rasterPixel(p);ink=paint::raster::polygonInk(rasterBase.size(),pixels,rasterFirst);}
            else ink=paint::raster::gradientInk(rasterBase.size(),rasterPixel(rasterStart),rasterPixel(point),rasterFirst,rasterSecond,rasterAction==5);
            result=paint::raster::composite(rasterBase,ink,canvas->selectionMask,rasterAction==3,rasterAlphaLock);
        }
        if(result==rasterBase){cancelRasterGesture();return;}
        saveSelectionRaster(result);clearRasterGesture();
        updateLayers();refreshReference();commitHistory();galleryAutosave.start();
    }
    bool applyBucketPreview(QPointF point,const QPolygonF& polygon={}){
        if(!canvas->doc||document.layers.empty()||canvas->selectionLayerActive)return false;
        const auto& layer=document.get(document.active);
        if(layer.kind!=paint::RasterLayer||layer.locked||!layer.visible){notice("Selecione uma camada raster visível e desbloqueada.");return false;}
        if(!selectionRasterAvailable()){notice("O balde edita camadas raster, não materiais editáveis.");return false;}
        const int mode=std::clamp(optionValues.value("bucket.mode",0).toInt(),0,3);
        const bool erase=mode==2||mode==3,enclosed=mode==1||mode==2;
        if(erase&&layer.alpha){notice("Desative o bloqueio de alfa para apagar.");return false;}
        QImage base=enclosed?polygonRegion(polygon):referenceRegion("bucket.",point,true);
        if(base.isNull())return false;
        auto mask=expandRegion(base,"bucket.",enclosed?0.0:1.5);
        const bool under=!erase&&optionValues.value("bucket.underside",false).toBool();
        auto fringe=under?expandRegion(base,"bucket.",enclosed?0.0:1.5,true):QImage();
        if(mask.isNull())return false;
        // Preserve imported pixel dimensions. Blank projects use the same bounded
        // raster size as the reference; the final layer engine will remove this limit.
        auto target=canvas->rasterForEdit(document.active);
        if(target.isNull())return false;
        const auto before=target;
        const QColor color=erase?QColor(Qt::white):canvas->displayColor(currentColor);
        auto makeOverlay=[&](const QImage& coverage){
            QImage overlay(target.size(),QImage::Format_ARGB32_Premultiplied);
            QColor tint=color;tint.setAlpha(qRound(255*opacityBox->value()/100.0));overlay.fill(tint);
            QPainter p(&overlay);p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.setCompositionMode(QPainter::CompositionMode_DestinationIn);p.drawImage(overlay.rect(),coverage);
            if(!canvas->selectionMask.isNull())p.drawImage(overlay.rect(),canvas->selectionMask);
            p.end();return overlay;
        };
        const auto overlay=makeOverlay(mask);
        if(overlay.isNull())return false;
        QPainter painter(&target);
        painter.setCompositionMode(erase?QPainter::CompositionMode_DestinationOut:layer.alpha?QPainter::CompositionMode_SourceAtop:QPainter::CompositionMode_SourceOver);
        painter.drawImage(QPoint(),overlay);
        if(under&&!layer.alpha&&!fringe.isNull()){
            // Apply expanded edge only behind existing pixels. This respects dark
            // antialiased lines instead of painting over them.
            painter.setCompositionMode(QPainter::CompositionMode_DestinationOver);
            painter.drawImage(QPoint(),makeOverlay(fringe));
        }
        painter.end();
        if(target==before)return false;
        saveSelectionRaster(target);return true;
    }
    void selectionPanel(){
        if(panelToggle("Seleção"))return;auto* w=block("panel");auto* l=col(w,10,8);
        const QStringList names={"Remover seleção","Inverter seleção","Limpar camada","Selecionar opacidade","Intervalo de cores","Expandir / contrair","Cortar","Copiar","Colar"};
        const QStringList glyphs={"selection-remove","selection-invert","clear-layer","selection-alpha","image","selection-expand","scissors","copy","clipboard"};
        const QStringList captions={"Remover\nseleção","Inverter\nseleção","Limpar\ncamada","Selecionar\nopacidade","Intervalo\nde cores","Expandir /\ncontrair","Cortar","Copiar","Colar"};
        auto* grid=new QGridLayout;grid->setSpacing(6);l->addLayout(grid);
        for(int i=0;i<names.size();++i){
            auto* b=tool(names[i],"square-dashed");b->setIcon(panelIcon(glyphs[i]));if(b->icon().isNull())b->setIcon(icon(i==4?"image":"square-dashed"));b->setText(captions[i]);b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);b->setObjectName("selectionCommand");b->setMinimumSize(104,64);b->setIconSize({26,26});b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);grid->addWidget(b,i/3,i%3);
            if(i==0||i==5)b->setEnabled(!canvas->selectionMask.isNull());
            if(i==8)b->setEnabled(!QApplication::clipboard()->image().isNull());
            connectButton(b,[this,i]{
                if(i==0){canvas->removeSelection();closePanel();selectionPanel();}
                else if(i==1){canvas->invertSelection();closePanel();selectionPanel();}
                else if(i==2)clearSelectionLayer();
                else if(i==3){selectOpacity();closePanel();selectionPanel();}
                else if(i==4)colorRangePanel();
                else if(i==5)expandSelectionPanel();
                else if(i==6||i==7){if(copySelection(i==6)){closePanel();selectionPanel();}}
                else if(i==8)pasteSelectionPanel();
            });
        }
        showPanel("Seleção",w,405);
    }
    // Original diagram icons for the visual tool selectors.
    QIcon diagram(QString family,int i){
        QPixmap pm(110,80);pm.fill(Qt::transparent);QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        p.translate(55,40);p.setPen(QPen(QColor("#dce7f5"),2.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);
        auto line=[&](qreal x,qreal y,qreal x2,qreal y2){p.drawLine(QPointF(x,y),QPointF(x2,y2));};
        auto rect=[&](qreal x,qreal y,qreal w,qreal h){p.drawRect(QRectF(x,y,w,h));};
        auto ellipse=[&](qreal x,qreal y,qreal w,qreal h){p.drawEllipse(QRectF(x,y,w,h));};
        if(family=="ruler"){
            p.setPen(QPen(QColor("#a9c7eb"),1.4));
            if(i==0){ellipse(-22,-22,44,44);line(-16,16,16,-16);}
            if(i==1){for(int y=-20;y<=20;y+=10)line(-39,y+12,39,y-12);}
            if(i==2){for(int r=9;r<=27;r+=9)ellipse(-r,-r,2*r,2*r);}
            if(i==3){for(int r=12;r<=36;r+=12)ellipse(-r,-r*.64,2*r,r*1.28);}
            if(i==4||i==6){for(int j=0;j<(i==4?12:8);++j){qreal a=j*6.283185/(i==4?12:8);line(0,0,32*cos(a),32*sin(a));}if(i==6)ellipse(-24,-24,48,48);}
            if(i==5){p.setPen(QPen(QColor("#ff806c"),1.6,Qt::DashLine));line(0,-29,0,29);p.setPen(QPen(QColor("#dce7f5"),2));QPolygonF a,b;a<<QPointF(-8,-22)<<QPointF(-34,18)<<QPointF(-8,12);b<<QPointF(8,-22)<<QPointF(34,18)<<QPointF(8,12);p.drawPolygon(a);p.drawPolygon(b);}
            if(i==7){for(int x=-36;x<=36;x+=12)line(x,-27,x,27);for(int y=-27;y<=27;y+=9)line(-36,y,36,y);}
            if(i==8){for(int x=-48;x<=48;x+=12)line(0,-24,x,28);for(int y=-12;y<30;y+=8)line(-(y+26)*.9,y,(y+26)*.9,y);}
            if(i==9){for(int j=0;j<6;++j){qreal a=j*6.283185/6;line(0,0,31*cos(a),31*sin(a));}p.drawArc(QRectF(-27,-27,54,54),30*16,285*16);line(24,-14,14,-19);line(24,-14,24,-25);}
            if(i>0&&i!=5){p.setPen(Qt::NoPen);p.setBrush(QColor("#ff806c"));p.drawEllipse(QPointF(0,0),3,3);}
        }else if(family=="transform"){
            if(i==0){
                line(-35,0,35,0);line(0,-29,0,29);
                for(int sign:{-1,1}){line(sign*35,0,sign*24,-10);line(sign*35,0,sign*24,10);line(0,sign*29,-10,sign*18);line(0,sign*29,10,sign*18);}
            }else if(i==1){
                QPolygonF shape;shape<<QPointF(-21,-26)<<QPointF(21,-26)<<QPointF(35,26)<<QPointF(-35,26);p.drawPolygon(shape);
                for(const auto& pt:shape)p.drawRect(QRectF(pt.x()-3,pt.y()-3,6,6));
            }else{
                rect(-34,-26,68,52);for(int x:{-17,0,17})line(x,-26,x,26);for(int y:{-13,0,13})line(-34,y,34,y);
            }
        }else if(family=="shape"){
            switch(i){case 0:line(-33,24,33,-24);break;case 1:rect(-31,-22,62,44);break;case 2:p.drawRoundedRect(QRectF(-31,-22,62,44),10,10);break;case 3:ellipse(-24,-24,48,48);break;case 4:ellipse(-36,-21,72,42);break;
            case 5:{QPolygonF a;for(int j=0;j<5;++j){qreal t=-1.570796+j*6.283185/5;a<<QPointF(27*cos(t),27*sin(t));}p.drawPolygon(a);break;}
            case 6:line(-33,0,33,0);line(33,0,15,-15);line(33,0,15,15);break;
            case 7:{QPainterPath a;a.moveTo(-26,16);a.cubicTo(-48,-20,38,-37,38,-2);a.cubicTo(38,18,10,23,0,18);a.lineTo(-23,29);a.lineTo(-19,15);p.drawPath(a);break;}
            case 8:{QPainterPath a;a.moveTo(-38,20);a.cubicTo(-30,-34,28,34,38,-20);p.drawPath(a);p.setPen(QPen(QColor("#ff806c"),1.5,Qt::DashLine));line(-38,20,-30,-34);line(38,-20,28,34);break;}
            case 9:{QPolygonF a;a<<QPointF(-40,20)<<QPointF(-18,-20)<<QPointF(12,10)<<QPointF(40,-24);p.drawPolyline(a);break;}
            default:{QPainterPath a;a.moveTo(-40,3);a.cubicTo(-23,-30,-3,34,13,2);a.cubicTo(24,-28,33,-14,40,-7);p.drawPath(a);break;}}
        }else if(family=="frames"){
            rect(-25,-28,50,56);
            if(i==0){line(-10,0,10,0);line(0,-10,0,10);}
            if(i==1){line(-25,0,25,0);line(2,-28,2,0);p.setPen(QPen(QColor("#ff806c"),2,Qt::DashLine));line(-25,-5,25,-5);}
            if(i==2){for(int x:{-25,25})for(int y:{-28,28})p.drawRect(QRectF(x-3,y-3,6,6));line(-25,0,25,0);}
            if(i==3){line(-11,-11,11,11);line(-11,11,11,-11);}
        }else if(family=="canvas"){
            if(i==0||i==1){p.setPen(QPen(QColor("#9cb5d0"),1.5,Qt::DashLine));rect(-35,-26,70,52);p.setPen(QPen(QColor("#edf1f8"),2));rect(-22,-16,44,32);line(22,-16,34,-25);line(-22,16,-34,25);}
            if(i==2){line(-24,-30,-24,17);line(-24,17,35,17);line(24,30,24,-17);line(24,-17,-35,-17);}
            if(i==3||i==6){if(i==6)p.scale(-1,1);p.rotate(-24);rect(-22,-15,44,30);p.rotate(24);p.drawArc(QRectF(-37,-28,74,56),15*16,100*16);line(-31,-14,-36,-2);line(-31,-14,-18,-10);}
            if(i==4||i==7){if(i==7)p.rotate(90);p.setPen(QPen(QColor("#ff806c"),1.5,Qt::DashLine));line(0,-30,0,30);p.setPen(QPen(QColor("#edf1f8"),2));QPolygonF a,b;a<<QPointF(-6,-22)<<QPointF(-34,22)<<QPointF(-6,22);b<<QPointF(6,-22)<<QPointF(34,22)<<QPointF(6,22);p.drawPolygon(a);p.drawPolygon(b);}
            if(i==5){p.setPen(Qt::NoPen);p.setBrush(QColor("#e98679"));ellipse(-28,-20,34,34);p.setBrush(QColor("#83be9f"));ellipse(-6,-20,34,34);p.setBrush(QColor("#83a9d8"));ellipse(-17,0,34,34);}
        }
        return QIcon(pm);
    }
    QButtonGroup* tiles(QVBoxLayout* root,QString key,QStringList names,QString family,int columns,int initial,std::function<void(int)> changed={},QVector<int> iconIds={}){
        auto* grid=new QGridLayout;grid->setSpacing(5);auto* group=new QButtonGroup(this);group->setExclusive(true);
        auto* owner=block("visualTiles");owner->setLayout(grid);grid->setContentsMargins(0,0,0,0);root->addWidget(owner);
        group->setParent(owner);
        const int selected=std::clamp(optionValues.value(key,initial).toInt(),0,static_cast<int>(names.size())-1);
        for(int i=0;i<names.size();++i){auto* b=new QToolButton;b->setObjectName("visualTile");b->setText(names[i]);b->setToolTip(names[i]);b->setAccessibleName(names[i]);b->setIcon(diagram(family,iconIds.isEmpty()?i:iconIds[i]));b->setIconSize({58,43});b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);b->setCheckable(true);b->setChecked(i==selected);b->setMinimumSize(76,72);b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);group->addButton(b,i);grid->addWidget(b,i/columns,i%columns);}
        connect(group,&QButtonGroup::idClicked,owner,[this,key,changed](int i){optionValues[key]=i;if(changed)changed(i);});
        return group;
    }
    QSpinBox* visualSlider(QVBoxLayout* root,QString key,QString caption,int lo,int hi,int initial,QString unit={},std::function<void()> changed={}){
        auto* heading=row(nullptr,0,4);auto* name=label(caption);heading->addWidget(name,1);root->addLayout(heading);
        auto* line=row(nullptr,0,5);auto* minus=tool("Diminuir "+caption,"minus");minus->setObjectName("visualStep");minus->setFixedSize(22,23);line->addWidget(minus);
        auto* val=new QSpinBox;val->setObjectName("visualValue");val->setButtonSymbols(QAbstractSpinBox::NoButtons);val->setAlignment(Qt::AlignCenter);val->setRange(lo,hi);val->setSuffix(unit);val->setFixedWidth(66);val->setValue(optionValues.value(key,initial).toInt());val->setAccessibleName(caption);val->setAlignment(Qt::AlignRight);heading->addWidget(val);
        auto* slider=new QSlider(Qt::Horizontal);slider->setObjectName("visualSlider");slider->setRange(lo,hi);slider->setValue(val->value());line->addWidget(slider,1);
        auto* plus=tool("Aumentar "+caption,"plus");plus->setObjectName("visualStep");plus->setFixedSize(22,23);line->addWidget(plus);root->addLayout(line);
        connect(minus,&QToolButton::clicked,val,&QSpinBox::stepDown);connect(plus,&QToolButton::clicked,val,&QSpinBox::stepUp);
        connect(slider,&QSlider::valueChanged,val,&QSpinBox::setValue);connect(val,&QSpinBox::valueChanged,slider,&QSlider::setValue);
        connect(val,&QSpinBox::valueChanged,val,[this,key,changed](int v){optionValues[key]=v;if(changed)changed();});return val;
    }
    void visualToggle(QVBoxLayout* root,QString key,QString caption,bool initial=false){
        auto* b=new QCheckBox(caption);b->setChecked(optionValues.value(key,initial).toBool());root->addWidget(b);connect(b,&QCheckBox::toggled,b,[this,key](bool v){optionValues[key]=v;});
    }
    void visualFinish(QVBoxLayout* root){auto* b=button("Concluir","check");b->setObjectName("visualDone");root->addWidget(b,0,Qt::AlignRight);connectButton(b,[this]{closePanel();});}
    void replaceVisualBody(QWidget* host){auto* l=host->layout();while(auto* item=l->takeAt(0)){if(auto* w=item->widget()){w->hide();w->setParent(nullptr);w->deleteLater();}delete item;}}
    QPixmap filterSample(int category,int index){
        QPixmap pm(112,72);pm.fill(QColor("#d4dfe8"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        QColor sky("#8eb6d1"),hill("#2b6275"),front("#d17f67"),sun("#f7e0a5");
        auto gray=[](QColor c){int q=qGray(c.rgb());return QColor(q,q,q);};
        if(category==0){if(index==0){sky=sky.lighter(120);hill=hill.darker(125);}else if(index==2){sky=QColor("#bba4d7");hill=QColor("#5a517a");front=QColor("#81b78b");}else if(index==9||index==10||index==8){sky=gray(sky);hill=gray(hill);front=gray(front);sun=gray(sun);if(index==10){sky=Qt::white;hill=Qt::black;front=Qt::black;}}else if(index==12){auto inv=[](QColor c){return QColor(255-c.red(),255-c.green(),255-c.blue());};sky=inv(sky);hill=inv(hill);front=inv(front);sun=inv(sun);}else if(index==13){sky=QColor("#897db2");hill=QColor("#483b72");front=QColor("#e4a0b2");}else if(index>=3&&index<=7){hill=QColor("#435873");front=QColor("#af86ae");}}
        if(category==5){sky=QColor("#8f9eca");hill=QColor("#384256");front=QColor("#d586a2");}
        p.fillRect(pm.rect(),sky);p.setPen(Qt::NoPen);p.setBrush(sun);p.drawEllipse(QPointF(80,19),11,11);
        QPolygonF a;a<<QPointF(0,58)<<QPointF(31,19)<<QPointF(58,43)<<QPointF(77,29)<<QPointF(112,58)<<QPointF(112,72)<<QPointF(0,72);p.setBrush(hill);p.drawPolygon(a);
        QPainterPath b;b.moveTo(0,62);b.quadTo(42,40,70,61);b.quadTo(92,49,112,58);b.lineTo(112,72);b.lineTo(0,72);b.closeSubpath();p.setBrush(front);p.drawPath(b);
        if(category==2){p.setPen(QPen(QColor("#f2f4f8"),2));p.setBrush(Qt::NoBrush);p.drawPolygon(a);if(index==13){p.setPen(QPen(QColor(15,20,28,130),4));p.translate(3,3);p.drawPath(b);}}
        if(category==3){p.fillRect(pm.rect(),QColor("#243447"));QPointF c(56,36);if(index<3){QLinearGradient g(0,0,112,72);g.setColorAt(0,sky);g.setColorAt(1,front);p.fillRect(pm.rect(),g);}else{p.setPen(QPen(QColor("#cbdcf2"),1));for(int i=0;i<20;++i){double t=i*6.283185/20;p.drawLine(c,c+QPointF(80*cos(t),80*sin(t)));}}}
        if(category==6){p.end();return pm.scaled(14+index*2,9+index,Qt::IgnoreAspectRatio,Qt::FastTransformation).scaled(112,72,Qt::IgnoreAspectRatio,Qt::FastTransformation);}
        if(category==1){p.end();return pm.scaled(24+index*2,16+index,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).scaled(112,72,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);}
        if(category==7){p.setPen(QPen(QColor("#e5edf8"),1.5));for(int j=0;j<5;++j){QPainterPath wave;wave.moveTo(0,8+j*14);wave.cubicTo(28,25+j*10,75,-6+j*14,112,8+j*14);p.drawPath(wave);}}
        if(category==8){p.setPen(QPen(QColor("#f3f5f8"),3));p.setBrush(Qt::NoBrush);p.drawRect(QRectF(5,5,102,62));if(index==0){p.drawLine(5,36,107,36);p.drawLine(56,5,56,67);}}
        if(category==9){p.setPen(QPen(QColor("#c9e5fc"),1));for(int j=0;j<18;++j){int x=(j*37)%112,y=(j*29)%72;p.drawLine(x,y,x-5,y+12);}}
        return pm;
    }
    QString strokeOverrideKey(const QString& profile,bool fade) const {
        return profile+(fade?"1.customFade":"6.stabilizer");
    }
    QString effectiveStrokePrefix(const QString& profile,bool fade) const {
        const QString suffix=fade?"fade.":"stabilizer.";
        return optionValues.value(strokeOverrideKey(profile,fade),false).toBool()?profile+suffix:"stroke."+suffix;
    }
    void setStrokeOverride(const QString& profile,bool fade,bool enabled){
        const QString suffix=fade?"fade.":"stabilizer.";
        const QMap<QString,QVariant> defaults=fade
            ?QMap<QString,QVariant>{{"force",false},{"start",40},{"end",40},{"shape",0}}
            :QMap<QString,QVariant>{{"method",0},{"legacy",false},{"constant",0},{"fast",0},{"legacyStrength",0},{"afterStrength",0}};
        if(enabled){
            for(auto it=defaults.cbegin();it!=defaults.cend();++it){
                const QString key=profile+suffix+it.key();
                if(!optionValues.contains(key))optionValues[key]=optionValues.value("stroke."+suffix+it.key(),it.value());
            }
        }
        optionValues[strokeOverrideKey(profile,fade)]=enabled;
    }
    // Both the toolbar and brush tabs use the same independent stabilization/fade profiles.
    void buildStrokeControls(QVBoxLayout* root,const QString& profile,bool fade,bool toolbar,std::function<void()> changed={}){
        auto* overrideCheck=new QCheckBox(toolbar?"Aplicar ao pincel atual":fade?"Afinamento personalizado":"Estabilizador personalizado");
        overrideCheck->setObjectName(fade?"fadeOverride":"stabilizerOverride");
        overrideCheck->setChecked(optionValues.value(strokeOverrideKey(profile,fade),false).toBool());root->addWidget(overrideCheck);
        auto* host=block("panel");auto* detail=col(host,0,4);root->addWidget(host);
        auto rebuild=std::make_shared<std::function<void()>>();std::weak_ptr<std::function<void()>> weak=rebuild;
        *rebuild=[=]{
            replaceVisualBody(host);
            if(!toolbar&&!overrideCheck->isChecked())return;
            const QString prefix=effectiveStrokePrefix(profile,fade);
            auto* child=block("panel");auto* c=col(child,0,5);detail->addWidget(child);
            auto refresh=[=]{if(auto f=weak.lock())(*f)();if(changed)changed();};
            auto toggle=[=](QString id,QString title,bool initial){
                auto* box=new QCheckBox(title);box->setObjectName(fade?"forceFade":"legacyStabilization");
                box->setChecked(optionValues.value(prefix+id,initial).toBool());c->addWidget(box);
                connect(box,&QCheckBox::toggled,child,[=](bool v){optionValues[prefix+id]=v;refresh();});
            };
            auto pair=[=](QString id,QString title,QString left,QString right,bool rebuildOnChange){
                auto* form=new QFormLayout;c->addLayout(form);auto* buttons=block("panel");auto* line=row(buttons,0,4);
                auto* group=new QButtonGroup(buttons);group->setObjectName(fade?"fadeShape":"stabilizerMethod");
                for(int i=0;i<2;++i){
                    auto* b=new QPushButton(i?right:left);b->setCheckable(true);b->setObjectName("strokeChoice");b->setChecked(optionValues.value(prefix+id,0).toInt()==i);
                    group->addButton(b,i);line->addWidget(b,1);
                }
                form->addRow(title,buttons);
                connect(group,&QButtonGroup::idClicked,child,[=](int i){optionValues[prefix+id]=i;if(rebuildOnChange)refresh();else if(changed)changed();});
            };
            auto strength=[=](QString id,QString title,int max){
                auto* v=visualSlider(c,prefix+id,title,0,max,0,{},changed);v->setSpecialValueText("OFF");v->setObjectName("stroke."+id);v->setProperty("strokeValue",true);
            };
            if(fade){
                toggle("force","Forçar afinamento",false);
                auto* settings=block("panel");auto* lengths=col(settings,0,4);c->addWidget(settings);
                auto* startValue=visualSlider(lengths,prefix+"start","Comprimento inicial",0,100,40,"%",changed);startValue->setObjectName("stroke.fadeStart");startValue->setProperty("strokeValue",true);
                auto* endValue=visualSlider(lengths,prefix+"end","Comprimento final",0,100,40,"%",changed);endValue->setObjectName("stroke.fadeEnd");endValue->setProperty("strokeValue",true);
                const bool enabled=optionValues.value(prefix+"force",false).toBool();
                settings->setEnabled(enabled);
                if(enabled)pair("shape","Forma","Suave","Linear",false);
            }else{
                pair("method","Método","Tempo real","Após o traço",true);
                const bool after=optionValues.value(prefix+"method",0).toInt()==1;
                if(after)strength("afterStrength","Estabilização",10);
                else{
                    const bool legacy=optionValues.value(prefix+"legacy",false).toBool();
                    if(legacy)strength("legacyStrength","Estabilização",10);
                    else{strength("constant","Constante",100);strength("fast","Traços rápidos",100);}
                    toggle("legacy","Usar estabilização anterior",false);
                }
            }
        };
        connect(overrideCheck,&QCheckBox::toggled,host,[=](bool enabled){setStrokeOverride(profile,fade,enabled);(*rebuild)();if(changed)changed();});
        (*rebuild)();
    }
    QPixmap strokeControlSample(const QString& profile) const {
        const QString sp=effectiveStrokePrefix(profile,false),fp=effectiveStrokePrefix(profile,true);
        const bool after=optionValues.value(sp+"method",0).toInt()==1,legacy=optionValues.value(sp+"legacy",false).toBool();
        const double constant=after?optionValues.value(sp+"afterStrength",0).toInt()/10.0:legacy?optionValues.value(sp+"legacyStrength",0).toInt()/10.0:optionValues.value(sp+"constant",0).toInt()/100.0;
        const double fast=after||legacy?0.0:optionValues.value(sp+"fast",0).toInt()/100.0;
        const bool fade=optionValues.value(fp+"force",false).toBool(),linear=optionValues.value(fp+"shape",0).toInt()==1;
        const double start=optionValues.value(fp+"start",40).toInt()/100.0,end=optionValues.value(fp+"end",40).toInt()/100.0;
        QPixmap pm(340,62);pm.fill(QColor("#1b283a"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        auto base=[](double x){return 31+15*std::sin(x*.036);};
        auto noise=[](double x){return 4*std::sin(x*.81);};
        QPainterPath raw;raw.moveTo(13,base(13)+noise(13));
        for(int x=14;x<=327;++x)raw.lineTo(x,base(x)+noise(x));
        p.setPen(QPen(QColor("#91a4ba"),1,Qt::DashLine));p.drawPath(raw);
        QPointF previous;
        for(int x=13;x<=327;++x){
            const double t=(x-13)/314.0,speed=.2+.8*t;
            const double strength=std::clamp(constant+(1-constant)*fast*speed,0.0,1.0);
            QPointF pt(x,base(x)+(1-strength)*noise(x));
            double width=1.0;
            if(fade){if(start>0)width=std::min(width,t/start);if(end>0)width=std::min(width,(1-t)/end);if(!linear)width=width*width*(3-2*width);}
            if(x>13){p.setPen(QPen(QColor("#f4f7fb"),std::max(.2,4.0*width),Qt::SolidLine,Qt::RoundCap));p.drawLine(previous,pt);}
            previous=pt;
        }
        return pm;
    }
    void stabilizerPanel(){
        if(panelToggle("Estabilizador"))return;auto* w=block("panel");auto* l=col(w,9,7);
        const QString profile=strokeProfileKey(strokeModeForTool(activeTool));
        auto* sample=new QLabel;sample->setAlignment(Qt::AlignCenter);sample->setMinimumHeight(62);sample->setToolTip("Prévia ilustrativa da suavização e do afinamento");l->addWidget(sample);
        auto repaint=[=]{sample->setPixmap(strokeControlSample(profile));};
        buildStrokeControls(l,profile,false,true,repaint);
        l->addWidget(divider());l->addWidget(label("Afinamento","section"));buildStrokeControls(l,profile,true,true,repaint);
        repaint();visualFinish(l);showPanel("Estabilizador",w,410);
    }
    // Shape selection is independent from the brush stabilizer. IDs remain local to this panel.
    enum ShapeType {ShapeOff,ShapeLine,ShapeRectangle,ShapeCircle,ShapePolygon,ShapeArrow,
                    ShapeEllipse,ShapeRounded,ShapeBezier,ShapePolyline,ShapeBubble};
    QStringList shapeNames() const {
        return {"Livre","Reta","Retângulo","Círculo","Polígono","Seta fina","Elipse","Retângulo arred.","Bézier","Polilinha","Balão"};
    }
    QVector<int> shapeDiagramIds() const {return {10,0,1,3,5,6,4,2,8,9,7};}
    void updateShapeQuick(int type){
        if(!shapeQuick)return;
        shapeQuick->setIcon(type==ShapeOff?icon("shapes"):diagram("shape",shapeDiagramIds().at(type)));
        shapeQuick->setToolTip(type==ShapeOff?"Formas · Livre":"Formas · "+shapeNames().at(type));
    }
    QPixmap shapeSample(int type) const {
        QPixmap pm(340,94);pm.fill(QColor("#e8edf3"));
        QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing,true);
        const QRectF bounds(104,16,132,62);QPainterPath path,fillPath;
        const bool brush=optionValues.value("shape.brushLine",false).toBool();
        const bool fill=type!=ShapeLine&&optionValues.value("shape.fillEnabled",false).toBool();
        const bool sameColor=optionValues.value("shape.fillCurrent",true).toBool();
        const QColor fillColor=sameColor?selectedColor():optionValues.value("shape.fillColor",QColor(Qt::black)).value<QColor>();
        const QPointF c=bounds.center();
        switch(type){
        case ShapeLine:path.moveTo(bounds.bottomLeft());path.lineTo(bounds.topRight());break;
        case ShapeRectangle:path.addRect(bounds);break;
        case ShapeCircle:path.addEllipse(c,31,31);break;
        case ShapePolygon:{
            const int sides=std::clamp(optionValues.value("shape.corners",5).toInt(),3,16);
            for(int i=0;i<sides;++i){const double angle=-1.57079632679+i*6.28318530718/sides;const QPointF pt=c+QPointF(31*std::cos(angle),31*std::sin(angle));if(i==0)path.moveTo(pt);else path.lineTo(pt);}path.closeSubpath();break;
        }
        case ShapeArrow:{
            const QPointF tip(bounds.right(),c.y()),base(bounds.right()-24,c.y());
            path.moveTo(bounds.left(),c.y());path.lineTo(tip);
            path.moveTo(base-QPointF(0,13));path.lineTo(tip);path.lineTo(base+QPointF(0,13));
            fillPath.moveTo(tip);fillPath.lineTo(base-QPointF(0,13));fillPath.lineTo(base+QPointF(0,13));fillPath.closeSubpath();if(fill){path.moveTo(base-QPointF(0,13));path.lineTo(base+QPointF(0,13));}break;
        }
        case ShapeEllipse:path.addEllipse(bounds);break;
        case ShapeRounded:{
            const double radius=std::min(31.0,optionValues.value("shape.radius",20).toDouble()/100.0*31);
            path.addRoundedRect(bounds,radius,radius);break;
        }
        case ShapeBezier:path.moveTo(bounds.bottomLeft());path.cubicTo(bounds.topLeft(),bounds.topRight(),bounds.bottomRight());break;
        case ShapePolyline:path.moveTo(bounds.bottomLeft());path.lineTo(c.x()-34,bounds.top());path.lineTo(c.x()+12,bounds.bottom()-12);path.lineTo(bounds.topRight());break;
        case ShapeBubble:{
            path.moveTo(c.x()-28,bounds.bottom()-8);path.cubicTo(bounds.left()-32,c.y(),bounds.left(),bounds.top()-12,c.x(),bounds.top());
            path.cubicTo(bounds.right()+26,bounds.top()-6,bounds.right()+20,bounds.bottom()-5,c.x()+20,bounds.bottom()-8);
            path.lineTo(c.x()-9,bounds.bottom()+10);path.lineTo(c.x()-4,bounds.bottom()-8);path.closeSubpath();break;
        }
        default:return pm;
        }
        if(fill){
            p.setRenderHint(QPainter::Antialiasing,optionValues.value("shape.antialias",true).toBool());
            if(fillPath.isEmpty()){fillPath=path;fillPath.closeSubpath();}
            p.fillPath(fillPath,fillColor);
        }
        p.setRenderHint(QPainter::Antialiasing,true);
        QColor stroke=selectedColor();
        const double width=std::clamp((sizeBox?sizeBox->value():3.0)*.22,1.0,12.0);
        // The brush path is a schematic outline, not a texture/raster brush rendering.
        p.setPen(QPen(stroke,width,Qt::SolidLine,brush?Qt::RoundCap:Qt::SquareCap,brush?Qt::RoundJoin:Qt::MiterJoin));p.setBrush(Qt::NoBrush);p.drawPath(path);
        return pm;
    }
    void smartShapeSettings(){
        if(panelToggle("Forma inteligente"))return;
        auto* w=block("panel");auto* l=col(w,9,8);
        auto* enabled=new QCheckBox("Forma inteligente");enabled->setObjectName("smartShapeEnabled");enabled->setChecked(optionValues.value("shape.smart",false).toBool());l->addWidget(enabled);
        auto* body=block("panel");auto* c=col(body,0,7);l->addWidget(body);body->setEnabled(enabled->isChecked());
        connect(enabled,&QCheckBox::toggled,body,[=](bool v){optionValues["shape.smart"]=v;body->setEnabled(v);});
        c->addWidget(label("Básico","section"));
        auto* timeLine=row(nullptr,0,6);timeLine->addWidget(label("Tempo de ativação"),1);
        auto* minus=tool("Reduzir tempo","minus");minus->setObjectName("visualStep");minus->setFixedSize(24,27);timeLine->addWidget(minus);
        auto* seconds=new QDoubleSpinBox;seconds->setObjectName("smartShapeTime");seconds->setProperty("strokeValue",true);seconds->setRange(.1,5.0);seconds->setDecimals(2);seconds->setSingleStep(.05);seconds->setSuffix(" s");seconds->setButtonSymbols(QAbstractSpinBox::NoButtons);seconds->setAlignment(Qt::AlignCenter);seconds->setFixedWidth(72);seconds->setValue(optionValues.value("shape.smart.time",.5).toDouble());timeLine->addWidget(seconds);
        auto* timeSlider=new QSlider(Qt::Horizontal);timeSlider->setObjectName("visualSlider");timeSlider->setRange(10,500);timeSlider->setSingleStep(5);timeSlider->setValue(qRound(seconds->value()*100));timeLine->addWidget(timeSlider,2);
        auto* plus=tool("Aumentar tempo","plus");plus->setObjectName("visualStep");plus->setFixedSize(24,27);timeLine->addWidget(plus);c->addLayout(timeLine);
        connect(minus,&QToolButton::clicked,seconds,&QDoubleSpinBox::stepDown);connect(plus,&QToolButton::clicked,seconds,&QDoubleSpinBox::stepUp);
        connect(timeSlider,&QSlider::valueChanged,seconds,[=](int v){seconds->setValue(v/100.0);});
        connect(seconds,&QDoubleSpinBox::valueChanged,timeSlider,[=](double v){QSignalBlocker guard(timeSlider);timeSlider->setValue(qRound(v*100));optionValues["shape.smart.time"]=v;});
        auto* bezier=visualSlider(c,"shape.smart.bezier","Correção de Bézier",0,100,25,"%");
        auto* polyline=visualSlider(c,"shape.smart.polyline","Correção de polilinha",0,100,50,"%");
        auto* resetBasic=button("Restaurar básico","undo-2");resetBasic->setObjectName("smartResetBasic");c->addWidget(resetBasic);
        connectButton(resetBasic,[=]{seconds->setValue(.5);bezier->setValue(25);polyline->setValue(50);});
        c->addWidget(divider());c->addWidget(label("Prioridade das formas","section"));
        const QStringList keys={"line","circle","ellipse","rectangle","polygon","bezier","polyline"};
        const QStringList captions={"Reta","Círculo","Elipse","Retângulo","Polígono regular","Curva de Bézier","Polilinha"};
        QVector<QSpinBox*> priorities;
        for(int i=0;i<keys.size();++i){auto* spin=visualSlider(c,"shape.smart.priority."+keys[i],captions[i],0,200,100,"%");spin->setProperty("shapePriority",true);priorities<<spin;}
        auto* resetPriority=button("Restaurar prioridades","undo-2");resetPriority->setObjectName("smartResetPriority");c->addWidget(resetPriority);
        connectButton(resetPriority,[=]{for(auto* spin:priorities)spin->setValue(100);});
        auto* back=button("Voltar","chevron-left");l->addWidget(back,0,Qt::AlignRight);connectButton(back,[this]{closePanel();shapePanel();});
        showPanel("Forma inteligente",w,450);
    }
    void shapePanel(){
        if(panelToggle("Formas"))return;auto* w=block("panel");auto* l=col(w,9,8);
        auto* host=block("panel");auto* detail=col(host,0,7);
        auto rebuild=[=](int type){
            replaceVisualBody(host);updateShapeQuick(type);
            auto* child=block("panel");auto* c=col(child,0,7);detail->addWidget(child);
            if(type==ShapeOff){
                auto* smart=new QCheckBox("Forma inteligente");smart->setObjectName("shapeSmartToggle");smart->setChecked(optionValues.value("shape.smart",false).toBool());c->addWidget(smart);
                connect(smart,&QCheckBox::toggled,child,[this](bool v){optionValues["shape.smart"]=v;});
                auto* advanced=button("Configurações da forma inteligente","sliders-horizontal");advanced->setObjectName("shapeSmartSettings");c->addWidget(advanced);
                connectButton(advanced,[this]{smartShapeSettings();});return;
            }
            auto* preview=new QLabel;preview->setObjectName("shapeSample");preview->setAlignment(Qt::AlignCenter);preview->setToolTip("Prévia ilustrativa da forma");c->addWidget(preview);
            auto repaint=[=]{preview->setPixmap(shapeSample(type));};
            auto* byBrush=new QCheckBox("Traçar com o pincel");byBrush->setObjectName("shapeBrushLine");byBrush->setChecked(optionValues.value("shape.brushLine",false).toBool());c->addWidget(byBrush);
            if(type==ShapePolygon)visualSlider(c,"shape.corners","Vértices",3,16,5,{},repaint)->setAccessibleName("Vértices do polígono");
            if(type==ShapeRounded)visualSlider(c,"shape.radius","Raio dos cantos",0,100,20,"%",repaint);
            if(type==ShapeArrow){
                auto* arrowForm=new QFormLayout;auto* arrowOptions=block("panel");arrowOptions->setLayout(arrowForm);c->addWidget(arrowOptions);
                choice(arrowForm,"shape.arrowOrder","Traçado da ponta",{"Em um único traço","A partir da ponta","A partir das extremidades"});
                arrowOptions->setVisible(byBrush->isChecked());connect(byBrush,&QCheckBox::toggled,arrowOptions,&QWidget::setVisible);
            }
            connect(byBrush,&QCheckBox::toggled,child,[=](bool v){optionValues["shape.brushLine"]=v;repaint();});
            if(type!=ShapeLine){
                auto* fill=new QCheckBox("Preenchimento");fill->setObjectName("shapeFill");fill->setChecked(optionValues.value("shape.fillEnabled",false).toBool());c->addWidget(fill);
                auto* fillSettings=block("panel");auto* f=col(fillSettings,0,6);c->addWidget(fillSettings);
                auto* aa=new QCheckBox("Suavizar bordas");aa->setObjectName("shapeAntialias");aa->setChecked(optionValues.value("shape.antialias",true).toBool());f->addWidget(aa);
                auto* current=new QCheckBox("Preencher com a cor atual");current->setObjectName("shapeFillCurrent");current->setChecked(optionValues.value("shape.fillCurrent",true).toBool());f->addWidget(current);
                auto* formHost=block("panel");auto* form=new QFormLayout(formHost);f->addWidget(formHost);
                auto* colorButton=button("");colorButton->setObjectName("shapeFillColor");form->addRow("Cor de preenchimento",colorButton);
                auto refreshColor=[=]{const QColor color=optionValues.value("shape.fillColor",QColor(Qt::black)).value<QColor>();colorButton->setText(color.name().toUpper()+" · "+QString::number(qRound(color.alphaF()*100))+"%");colorButton->setStyleSheet(QString("background:%1;color:%2;").arg(color.name(),color.lightness()>145?"#172336":"white"));};
                refreshColor();connectButton(colorButton,[=]{const QColor chosen=QColorDialog::getColor(optionValues.value("shape.fillColor",QColor(Qt::black)).value<QColor>(),this,"Cor de preenchimento",QColorDialog::ShowAlphaChannel);if(chosen.isValid()){optionValues["shape.fillColor"]=chosen;refreshColor();repaint();}});
                fillSettings->setEnabled(fill->isChecked());formHost->setEnabled(!current->isChecked());
                connect(fill,&QCheckBox::toggled,child,[=](bool v){optionValues["shape.fillEnabled"]=v;fillSettings->setEnabled(v);repaint();});
                connect(aa,&QCheckBox::toggled,child,[=](bool v){optionValues["shape.antialias"]=v;repaint();});
                connect(current,&QCheckBox::toggled,child,[=](bool v){optionValues["shape.fillCurrent"]=v;formHost->setEnabled(!v);repaint();});
            }
            if(sizeBox)connect(sizeBox,&QDoubleSpinBox::valueChanged,child,[=]{repaint();});
            if(opacityBox)connect(opacityBox,&QSpinBox::valueChanged,child,[=]{repaint();});
            repaint();
        };
        auto* group=tiles(l,"shape.type",shapeNames(),"shape",4,ShapeOff,rebuild,shapeDiagramIds());group->setObjectName("shapeTypes");
        // Smaller tiles than the general tool catalog, while keeping the labels legible.
        for(auto* b:group->buttons()){auto* tile=qobject_cast<QToolButton*>(b);tile->setMinimumSize(86,54);tile->setIconSize({40,28});}
        l->addWidget(divider());l->addWidget(host);rebuild(std::clamp(optionValues.value("shape.type",ShapeOff).toInt(),0,10));
        visualFinish(l);showPanel("Formas",w,455);
    }
    void rulerPanel(){
        if(panelToggle("Régua"))return;auto* w=block("panel");auto* l=col(w,9,7);
        auto& state=canvas->rulers;
        const QStringList normalNames={"Desativada","Reta","Circular","Elíptica","Radial"};
        const QStringList symmetryNames={"Desativada","Espelho","Caleidoscópio","Rotação","Matriz","Matriz perspectiva"};
        auto update=[this]{canvas->update();};
        auto compact=[](QButtonGroup* group){for(auto* b:group->buttons())if(auto* tile=qobject_cast<QToolButton*>(b)){tile->setMinimumSize(66,54);tile->setIconSize({39,27});}};
        optionValues["ruler.normal"]=state.normal;optionValues["ruler.symmetry"]=state.symmetry;
        l->addWidget(label("Régua","section"));
        auto* normalGroup=tiles(l,"ruler.normal",normalNames,"ruler",5,state.normal,{},QVector<int>{0,1,2,3,4});normalGroup->setObjectName("normalRulerTypes");compact(normalGroup);
        auto* normalHost=block("panel");auto* normalDetail=col(normalHost,0,5);l->addWidget(normalHost);
        auto rebuildNormal=std::make_shared<std::function<void()>>();std::weak_ptr<std::function<void()>> weakNormal=rebuildNormal;
        *rebuildNormal=[=]{
            replaceVisualBody(normalHost);auto& r=canvas->rulers;
            if(r.normal==RulerOff)return;
            auto* child=block("panel");auto* c=col(child,0,5);normalDetail->addWidget(child);
            auto* controls=row(nullptr,0,5);c->addLayout(controls);
            auto* add=tool("Adicionar régua","plus");add->setObjectName("rulerAdd");controls->addWidget(add);
            auto* list=new QComboBox;list->setObjectName("rulerSelect");list->setAccessibleName("Selecionar régua");controls->addWidget(list,1);
            const int type=r.normal,n=int(r.guides.value(type).size());
            for(int i=0;i<n;++i)list->addItem(normalNames.at(type)+" "+QString::number(i+1));
            list->setCurrentIndex(r.selected.value(type,0));add->setEnabled(n<32);
            auto* remove=tool("Excluir régua selecionada","trash-2");remove->setObjectName("rulerDelete");controls->addWidget(remove);
            connect(list,&QComboBox::currentIndexChanged,child,[=](int index){if(index>=0){canvas->rulers.selected[type]=index;update();}});
            connect(add,&QToolButton::clicked,child,[=]{canvas->rulers.addNormal(type);if(auto* guide=canvas->rulers.activeNormal()){guide->rx=std::max(20.0,document.width*.20);guide->ry=std::max(20.0,document.height*.15);}if(auto f=weakNormal.lock())(*f)();update();});
            connect(remove,&QToolButton::clicked,child,[=]{
                canvas->rulers.deleteNormal();const int selected=canvas->rulers.normal;
                optionValues["ruler.normal"]=selected;normalGroup->button(selected)->setChecked(true);
                if(auto f=weakNormal.lock())(*f)();update();
            });
        };
        connect(normalGroup,&QButtonGroup::idClicked,normalHost,[=](int type){
            auto& r=canvas->rulers;const bool newGuide=type!=RulerOff&&r.guides.value(type).isEmpty();r.selectNormal(type);
            if(newGuide)if(auto* guide=r.activeNormal()){guide->rx=std::max(20.0,document.width*.20);guide->ry=std::max(20.0,document.height*.15);}
            (*rebuildNormal)();update();
        });
        (*rebuildNormal)();
        l->addWidget(divider());l->addWidget(label("Régua de simetria","section"));
        auto* symmetryGroup=tiles(l,"ruler.symmetry",symmetryNames,"ruler",3,state.symmetry,{},QVector<int>{0,5,6,9,7,8});symmetryGroup->setObjectName("symmetryRulerTypes");compact(symmetryGroup);
        auto* symHost=block("panel");auto* symDetail=col(symHost,0,6);l->addWidget(symHost);
        auto rebuildSym=std::make_shared<std::function<void()>>();
        *rebuildSym=[=]{
            replaceVisualBody(symHost);auto& r=canvas->rulers;const int type=r.symmetry;
            if(type==SymmetryOff)return;
            auto* child=block("panel");auto* c=col(child,0,6);symDetail->addWidget(child);
            c->addWidget(label(symmetryNames.at(type),"section"));
            // The existing compact sliders are reused; values are synchronized with this artwork.
            auto slider=[=](QString key,QString caption,int min,int max,int initial,QString suffix,std::function<void(int)> setter){
                const QString path="ruler.ui."+key;optionValues[path]=initial;
                auto* spin=visualSlider(c,path,caption,min,max,initial,suffix,[=]{setter(optionValues.value(path).toInt());update();});spin->setObjectName(key);spin->setProperty("strokeValue",true);return spin;
            };
            auto phase=[=]{
                auto* line=row(nullptr,0,6);line->addWidget(label("Fase"),1);
                auto* minus=tool("Diminuir fase","minus");minus->setObjectName("visualStep");minus->setFixedSize(24,27);line->addWidget(minus);
                auto* val=new QDoubleSpinBox;val->setObjectName("rulerPhase");val->setProperty("strokeValue",true);val->setRange(-100,100);val->setDecimals(1);val->setSingleStep(.1);val->setSuffix("%");val->setAlignment(Qt::AlignCenter);val->setButtonSymbols(QAbstractSpinBox::NoButtons);val->setFixedWidth(70);val->setValue(canvas->rulers.phases.value(type,0));line->addWidget(val);
                auto* bar=new QSlider(Qt::Horizontal);bar->setObjectName("visualSlider");bar->setRange(-1000,1000);bar->setValue(qRound(val->value()*10));line->addWidget(bar,2);
                auto* plus=tool("Aumentar fase","plus");plus->setObjectName("visualStep");plus->setFixedSize(24,27);line->addWidget(plus);c->addLayout(line);
                connect(minus,&QToolButton::clicked,val,&QDoubleSpinBox::stepDown);connect(plus,&QToolButton::clicked,val,&QDoubleSpinBox::stepUp);
                connect(bar,&QSlider::valueChanged,val,[=](int v){val->setValue(v/10.0);});
                connect(val,&QDoubleSpinBox::valueChanged,bar,[=](double v){QSignalBlocker lock(bar);bar->setValue(qRound(v*10));canvas->rulers.phases[type]=v;update();});
            };
            if(type==SymmetryMirror){phase();return;}
            if(type==SymmetryKaleidoscope||type==SymmetryRotation){
                slider("rulerDivisions","Divisões",2,100,r.divisions.value(type,6),{},[=](int v){canvas->rulers.divisions[type]=v;});phase();return;
            }
            const bool perspective=type==SymmetryPerspective;
            slider("rulerDivisionX","Divisão X",1,10,perspective?r.perspectiveX:r.arrayX,{},[=](int v){auto& t=canvas->rulers;if(perspective)t.perspectiveX=v;else t.arrayX=v;});
            slider("rulerDivisionY","Divisão Y",1,10,perspective?r.perspectiveY:r.arrayY,{},[=](int v){auto& t=canvas->rulers;if(perspective)t.perspectiveY=v;else t.arrayY=v;});
            if(perspective){slider("rulerDivisionZ","Divisão Z",1,10,r.perspectiveZ,{},[=](int v){canvas->rulers.perspectiveZ=v;});phase();}
            auto* initial=row(nullptr,0,5);initial->addWidget(label("Posição inicial"),1);c->addLayout(initial);
            const auto resetGeometry=[=](int points){
                auto& t=canvas->rulers;auto& g=t.symmetryGuides[type];g=RulerGuide{};g.rx=std::max(30.0,document.width*.25);g.ry=std::max(30.0,document.height*.20);
                if(perspective)t.perspectivePoints=points;update();
            };
            if(perspective){
                auto* presets=new QButtonGroup(child);presets->setObjectName("rulerPerspectivePresets");
                for(int i=1;i<=3;++i){auto* b=button(QString::number(i)+(i==1?" ponto":" pontos"));b->setCheckable(true);b->setObjectName("strokeChoice");presets->addButton(b,i);b->setChecked(r.perspectivePoints==i);initial->addWidget(b);}
                connect(presets,&QButtonGroup::idClicked,child,resetGeometry);
                auto* faces=row(nullptr,0,5);faces->addWidget(label("Face ativa"),1);c->addLayout(faces);
                auto* faceGroup=new QButtonGroup(child);faceGroup->setObjectName("rulerFaces");
                const QStringList names={"Frente","Lado","Topo"};
                for(int i=0;i<3;++i){auto* b=button(names[i]);b->setObjectName("strokeChoice");b->setCheckable(true);faceGroup->addButton(b,i);b->setChecked(r.perspectiveFace==i);faces->addWidget(b);}
                connect(faceGroup,&QButtonGroup::idClicked,child,[=](int i){canvas->rulers.perspectiveFace=i;update();});
            }else{
                auto* reset=button("Restaurar","undo-2");initial->addWidget(reset);connect(reset,&QPushButton::clicked,child,[=]{resetGeometry(0);});
            }
            auto* locked=new QCheckBox("Bloquear guia de matriz");locked->setObjectName("rulerLock");locked->setChecked(r.symLocked());c->addWidget(locked);
            connect(locked,&QCheckBox::toggled,child,[=](bool value){auto& t=canvas->rulers;if(perspective)t.perspectiveLocked=value;else t.arrayLocked=value;update();});
        };
        connect(symmetryGroup,&QButtonGroup::idClicked,symHost,[=](int type){
            auto& r=canvas->rulers;r.symmetry=type;
            if(type!=SymmetryOff&&!r.symmetryGuides.contains(type)){auto& g=r.symmetryGuides[type];g.rx=std::max(30.0,document.width*.25);g.ry=std::max(30.0,document.height*.20);}
            (*rebuildSym)();update();
        });
        (*rebuildSym)();
        l->addWidget(divider());l->addWidget(label("Cor das réguas","section"));
        auto* colors=row(nullptr,0,6);l->addLayout(colors);
        auto colorButton=[=](QString caption,bool symmetry){
            auto* b=button("");b->setObjectName(symmetry?"symmetryRulerColor":"normalRulerColor");colors->addWidget(b,1);
            auto refresh=[=]{const auto color=symmetry?canvas->rulers.symmetryColor:canvas->rulers.normalColor;b->setText(caption+"  "+color.name().toUpper());b->setStyleSheet(QString("background:%1;color:%2;").arg(color.name(),color.lightness()>145?"#172336":"white"));};
            refresh();connect(b,&QPushButton::clicked,w,[=]{
                auto& value=symmetry?canvas->rulers.symmetryColor:canvas->rulers.normalColor;
                const auto chosen=QColorDialog::getColor(value,this,caption,QColorDialog::ShowAlphaChannel);
                if(chosen.isValid()){value=chosen;refresh();update();}
            });
        };
        colorButton("Régua",false);colorButton("Simetria",true);
        visualFinish(l);showPanel("Régua",w,460);
    }
    QImage originalMaterialImage(int kind,int variant,bool gray){
        QImage im(192,192,QImage::Format_ARGB32_Premultiplied);im.fill(Qt::transparent);
        QPainter p(&im);p.setRenderHint(QPainter::Antialiasing);
        const QColor pale=gray?QColor("#e1e1e1"):QColor(214+variant*9,224-variant*17,218-variant*12);
        const QColor dark=gray?QColor("#525252"):QColor(48+variant*36,83+variant*18,108-variant*18);
        const QColor middle=gray?QColor("#a1a1a1"):QColor(107+variant*24,156-variant*17,151+variant*15);
        auto background=[&]{p.fillRect(im.rect(),pale);};
        if(kind==0){ // original woven checks, stripes and diamonds
            background();int step=variant==0?32:variant==1?48:24;
            if(variant==2){p.setPen(Qt::NoPen);p.setBrush(middle);for(int y=-step;y<192+step;y+=step)for(int x=-step;x<192+step;x+=step){QPolygonF d;d<<QPointF(x,y-step/2)<<QPointF(x+step/2,y)<<QPointF(x,y+step/2)<<QPointF(x-step/2,y);p.drawPolygon(d);}}
            else{for(int i=0;i<192;i+=step){p.fillRect(i,0,step/3,192,QColor(dark.red(),dark.green(),dark.blue(),135));p.fillRect(0,i,192,step/3,QColor(dark.red(),dark.green(),dark.blue(),135));p.fillRect(i+step/2,0,2,192,middle);p.fillRect(0,i+step/2,192,2,middle);}}
        }else if(kind==1){background();p.setPen(Qt::NoPen);p.setBrush(dark);int step=variant==0?24:variant==1?32:48;
            for(int y=step/2;y<192;y+=step)for(int x=step/2;x<192;x+=step){if(variant==0)p.drawEllipse(QPointF(x,y),4,4);else if(variant==1)p.drawRect(x-5,y-5,10,10);else{QPolygonF poly;poly<<QPointF(x,y-16)<<QPointF(x+16,y)<<QPointF(x,y+16)<<QPointF(x-16,y);p.drawPolygon(poly);}}
        }else if(kind==2){background();p.end();for(int y=0;y<192;++y){auto* pixels=reinterpret_cast<QRgb*>(im.scanLine(y));for(int x=0;x<192;++x){int n=int((quint32(x*73856093u)^quint32(y*19349663u)^quint32((variant+1)*83492791u))%31)-15;
                    pixels[x]=qRgb(std::clamp(pale.red()+n,0,255),std::clamp(pale.green()+n,0,255),std::clamp(pale.blue()+n,0,255));}}return im;
        }else if(kind==3){p.fillRect(im.rect(),Qt::white);p.setPen(Qt::NoPen);p.setBrush(gray?Qt::black:dark);int step=variant==0?12:variant==1?8:16;double radius=variant==0?2:variant==1?2.4:5;
            for(int y=step/2;y<192;y+=step)for(int x=step/2;x<192;x+=step)p.drawEllipse(QPointF(x,y),radius,radius);
        }else if(kind==4){QLinearGradient g(0,0,0,192);g.setColorAt(0,gray?QColor("#d0d0d0"):QColor("#8fb9d1"));g.setColorAt(.65,pale);g.setColorAt(1,middle);p.fillRect(im.rect(),g);
            p.setPen(Qt::NoPen);p.setBrush(gray?QColor("#757575"):QColor("#476e73"));QPainterPath hills;hills.moveTo(-10,140);hills.cubicTo(35,79,68,154,110,118);hills.cubicTo(147,88,176,123,202,100);hills.lineTo(202,192);hills.lineTo(-10,192);hills.closeSubpath();p.drawPath(hills);p.setBrush(pale);p.drawEllipse(QPointF(146,47),18+variant*5,18+variant*5);
        }else if(kind==5){p.setPen(QPen(Qt::black,3));p.setBrush(Qt::white);QPainterPath bubble;
            if(variant==0){bubble.moveTo(48,132);bubble.cubicTo(-12,91,16,22,96,25);bubble.cubicTo(179,22,201,96,147,131);bubble.lineTo(84,137);bubble.lineTo(43,166);bubble.lineTo(56,137);}
            else if(variant==1){bubble.addRoundedRect(QRectF(18,24,156,120),16,16);QPainterPath tail;tail.moveTo(58,140);tail.lineTo(40,169);tail.lineTo(85,139);tail.closeSubpath();bubble=bubble.united(tail);}
            else{for(int i=0;i<24;++i){const double a=i*6.283185/24,rr=i%2?65:79;QPointF pt(96+rr*std::cos(a),94+rr*.82*std::sin(a));if(i==0)bubble.moveTo(pt);else bubble.lineTo(pt);}}
            bubble.closeSubpath();p.drawPath(bubble);
        }else if(kind==6){background();p.setPen(QPen(Qt::white,2));p.setBrush(middle);int h=variant==0?24:32,w=variant==0?48:32;for(int y=0;y<192;y+=h)for(int x=-w;x<192;x+=w)p.drawRect(x+(y/h%2?w/2:0),y,w,h);}
        else if(kind==7){QLinearGradient g(0,192,192,0);g.setColorAt(0,dark);g.setColorAt(1,Qt::transparent);p.fillRect(im.rect(),g);p.setPen(QPen(pale,2));for(int i=0;i<8;++i){QPainterPath line;line.moveTo(-10,i*28);line.cubicTo(55,i*28-38,115,i*28+42,202,i*28-4);p.drawPath(line);}}
        else if(kind==8){p.setPen(QPen(dark,3));p.drawLine(QPointF(96,168),QPointF(96,28));p.setBrush(middle);for(int i=0;i<4;++i){double y=48+i*26;p.save();p.translate(96,y);p.rotate(-35);p.drawEllipse(QRectF(-48,-12,48,24));p.restore();p.save();p.translate(96,y+8);p.rotate(35);p.drawEllipse(QRectF(0,-12,48,24));p.restore();}}
        else if(kind==9){p.setPen(QPen(dark,3));p.setBrush(middle);if(variant==0){p.drawRoundedRect(QRectF(59,50,74,99),10,10);p.drawArc(QRectF(117,67,48,48),-90*16,180*16);}else if(variant==1){p.drawEllipse(QRectF(43,43,106,106));p.setBrush(pale);p.drawEllipse(QRectF(58,58,76,76));}else{p.drawRoundedRect(QRectF(35,82,122,65),8,8);p.drawRect(54,47,84,35);}}
        else if(kind==10){p.setPen(QPen(dark,3));p.setBrush(pale);if(variant==0)p.drawRoundedRect(QRectF(20,54,152,84),20,20);else if(variant==1)p.drawEllipse(QRectF(38,38,116,116));else{QPolygonF star;for(int i=0;i<10;++i){double a=i*6.283185/10-1.57,r=i%2?32:74;star<<QPointF(96+r*std::cos(a),96+r*std::sin(a));}p.drawPolygon(star);}}
        else if(kind==11){p.setPen(QPen(dark,variant==0?1:2));for(int i=0;i<32;++i){double a=i*6.283185/32;if(variant==0)p.drawLine(QPointF(96+24*std::cos(a),96+24*std::sin(a)),QPointF(96+150*std::cos(a),96+150*std::sin(a)));else p.drawLine(QPointF(-8,i*7),QPointF(200,i*7-48));}}
        else if(kind==12){p.setPen(QPen(dark,2));p.setBrush(Qt::NoBrush);for(int y=0;y<192;y+=32)for(int x=0;x<192;x+=32){p.drawEllipse(QPointF(x+16,y+16),13,13);p.drawEllipse(QPointF(x+16,y+16),5,5);}}
        else if(kind==13){background();p.setPen(QPen(dark,2));p.setBrush(Qt::NoBrush);for(int y=0;y<192;y+=32)for(int x=-32;x<224;x+=32)for(int r=8;r<=24;r+=8)p.drawArc(QRectF(x-r+(y/32%2?16:0),y-r,r*2,r*2),0,180*16);}
        p.end();return im;
    }
    void initializeMaterials(){
        if(!materialCategories.isEmpty())return;
        auto category=[this](QString id,QString name,bool repeat=false){materialCategories.append({id,name,repeat});};
        auto samples=[&](QString id,QString name,int kind,bool repeat,QStringList titles,bool gray=false){
            category(id,name,repeat);for(int i=0;i<titles.size();++i)materialCatalog.append({"original."+id+"."+QString::number(i),titles[i],id,name,originalMaterialImage(kind,i,gray),repeat,false});
        };
        category("trace.body","Referências — corpo inteiro");category("trace.mini","Referências — personagens mini");category("trace.part","Referências — partes do corpo");category("trace.building","Referências — edifícios");
        samples("japan.color","Padrões japoneses — cor",13,true,{"Ondas escalonadas"});samples("japan.gray","Padrões japoneses — cinza",13,true,{"Ondas em cinza"},true);
        samples("cloth.color","Tecidos — cor",0,true,{"Xadrez azul","Xadrez cobre","Losangos"});samples("cloth.gray","Tecidos — cinza",0,true,{"Xadrez monocromático","Trama larga","Losangos cinza"},true);
        samples("pattern.color","Estampas — cor",1,true,{"Poás","Quadrados pequenos","Diamantes"});samples("pattern.gray","Estampas — cinza",1,true,{"Poás cinza","Quadrados cinza"},true);
        samples("geo.color","Geometria — cor",1,true,{"Pontos geométricos","Quadrícula","Losangos geométricos"});samples("geo.gray","Geometria — cinza",1,true,{"Pontos geométricos cinza","Quadrícula cinza"},true);
        samples("texture.color","Texturas — cor",2,true,{"Papel frio","Papel quente"});samples("texture.gray","Texturas — cinza",2,true,{"Grão fino","Papel monocromático"},true);
        samples("tones.color","Retículas — cor",3,true,{"Retícula azul","Retícula fechada","Retícula grande"});samples("tones.gray","Retículas — cinza",3,true,{"Retícula leve","Retícula densa","Retícula larga"},true);
        samples("background.color","Fundos ilustrados — cor",4,false,{"Colinas ao entardecer","Horizonte suave"});samples("background.gray","Fundos ilustrados — cinza",4,false,{"Colinas monocromáticas"},true);
        category("photo.color","Fundos fotográficos — cor");category("photo.gray","Fundos fotográficos — cinza");
        samples("emotion.gray","Fundos de emoção",11,false,{"Foco radial","Linhas de tensão"},true);samples("balloon","Balões de quadrinhos",5,false,{"Balão oval","Balão retangular","Balão de impacto"});
        samples("brick.color","Tijolos e azulejos — cor",6,true,{"Tijolos alternados","Azulejos"});samples("brick.gray","Tijolos e azulejos — cinza",6,true,{"Tijolos cinza","Azulejos cinza"},true);
        samples("effects.color","Fogo, água e luz",7,false,{"Ondas luminosas","Brilho diagonal"});category("effects.gray","Fogo, água e luz — cinza");
        category("animals","Animais");samples("plants","Plantas",8,false,{"Ramo de folhas"});category("insects","Insetos");
        category("living","Pessoas e seres vivos");samples("objects","Objetos e mobiliário",9,false,{"Caneca","Prato","Banco"});category("accessories","Acessórios");category("food","Comidas e bebidas");category("mechanical","Mecânica");
        samples("stamps","Carimbos e adesivos",10,false,{"Selo arredondado","Selo circular","Estrela"});samples("labels","Etiquetas",10,false,{"Etiqueta larga","Etiqueta circular"});
        samples("lace","Rendas e ornamentos",12,true,{"Renda geométrica"});samples("lines","Linhas de efeito",11,false,{"Linhas radiais","Linhas de velocidade"},true);
        samples("forms","Formas decorativas",10,false,{"Placa","Círculo","Estrela"});category("letters","Letras e onomatopeias");category("local","Meus materiais");
    }
    const MaterialItem* findMaterial(const QString& id)const{for(const auto& item:materialCatalog)if(item.id==id)return &item;return nullptr;}
    bool materialInCategory(const MaterialItem& item,QString category)const{return category.isEmpty()||item.category==category||(category=="local"&&item.local);}
    QPixmap materialThumbnail(const QImage& image,QSize size){
        QPixmap pm(size);QPainter p(&pm);for(int y=0;y<size.height();y+=8)for(int x=0;x<size.width();x+=8)p.fillRect(x,y,8,8,((x+y)/8)%2?QColor("#b8c0cc"):QColor("#edf0f3"));
        p.setRenderHint(QPainter::SmoothPixmapTransform);if(!image.isNull()){QSize fit=image.size().scaled(size,Qt::KeepAspectRatio);p.drawImage(QRect(QPoint((size.width()-fit.width())/2,(size.height()-fit.height())/2),fit),image);}
        else{p.setPen(QPen(QColor("#718196"),2));p.drawRect(QRect(QPoint(size.width()/4,size.height()/4),QSize(size.width()/2,size.height()/2)));}
        return pm;
    }
    void saveMaterialLibrary(){
        if(!persistentSession())return;QJsonArray items,favorites,history;
        for(const auto& item:materialCatalog)if(item.local)items.append(QJsonObject{{"id",item.id},{"name",item.name},{"category",item.category},{"tags",item.tags},{"repeat",item.repeat},{"image",imageData(item.image)}});
        for(const auto& id:materialFavorites)favorites.append(id);for(const auto& id:materialHistory)history.append(id);
        const QString path=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/materials.json";QDir().mkpath(QFileInfo(path).absolutePath());
        if(!writeJson(path,{{"format","PaintInterface-materials-1"},{"nextId",nextMaterialId},{"items",items},{"favorites",favorites},{"history",history}}))notice("Não foi possível gravar a biblioteca local.");
    }
    void loadMaterialLibrary(){
        if(!persistentSession())return;initializeMaterials();auto data=readJson(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/materials.json");if(data.value("format").toString()!="PaintInterface-materials-1")return;
        nextMaterialId=std::clamp(data.value("nextId").toInt(1),1,10000000);int count=0;
        for(auto v:data.value("items").toArray()){if(++count>2000)break;auto a=v.toObject();QString id=a.value("id").toString();if(!id.startsWith("local.")||findMaterial(id))continue;auto image=readImageData(a.value("image"));if(image.isNull())continue;materialCatalog.append({id,a.value("name").toString(),a.value("category").toString("local"),a.value("tags").toString(),image,a.value("repeat").toBool(),true});}
        for(auto v:data.value("favorites").toArray())if(findMaterial(v.toString()))materialFavorites.insert(v.toString());
        for(auto v:data.value("history").toArray())if(findMaterial(v.toString())&&materialHistory.size()<100)materialHistory.append(v.toString());
    }
    QString importMaterial(const QString& path,QString category){
        if(path.isEmpty())return {};initializeMaterials();QImageReader reader(path);reader.setAutoTransform(true);const auto size=reader.size();
        if(!size.isValid()||size.width()>8192||size.height()>8192||qint64(size.width())*size.height()>16000000){notice("Imagem inválida ou grande demais para a biblioteca.");return {};}
        QImage image=reader.read();if(image.isNull()){notice("Não foi possível abrir o material.");return {};}
        if(image.width()>4096||image.height()>4096)image=image.scaled(4096,4096,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        if(category.isEmpty())category="local";bool repeat=false;for(const auto& c:materialCategories)if(c.id==category)repeat=c.repeat;
        const QString id="local."+QString::number(nextMaterialId++);materialCatalog.append({id,QFileInfo(path).completeBaseName(),category,"Importado",image,repeat,true});saveMaterialLibrary();return id;
    }
    void rememberMaterial(const QString& id){materialHistory.removeAll(id);materialHistory.prepend(id);while(materialHistory.size()>100)materialHistory.removeLast();saveMaterialLibrary();}
    void placeMaterial(const QString& id){
        const auto* item=findMaterial(id);if(!item||!canvas->doc)return;const MaterialItem selected=*item;
        if(canvas->materialLayers.size()>=64){notice("Limite de prévias de materiais nesta obra.");return;}
        closePanel();auto& draft=canvas->materialDraft;draft=MaterialPlacement{};draft.itemId=selected.id;draft.name=selected.name;draft.image=selected.image;
        draft.repeat=selected.repeat;draft.scale=std::clamp(std::min(double(document.width)/draft.image.width(),double(document.height)/draft.image.height())*(draft.repeat?.22:.60),.01,100.0);
        const MaterialPlacement initial=draft;canvas->materialPlacementActive=true;canvas->update();
        auto* w=block("panel");auto* l=col(w,9,7);auto* title=label(selected.name,"section");title->setWordWrap(true);l->addWidget(title);
        auto* modes=new QButtonGroup(w);modes->setObjectName("materialTransformModes");auto* tabs=row(nullptr,0,4);l->addLayout(tabs);
        const QStringList labels={"Mover / escala","Perspectiva","Malha"};
        for(int i=0;i<3;++i){auto* b=button(labels[i]);b->setCheckable(true);b->setObjectName("strokeChoice");modes->addButton(b,i);b->setChecked(i==0);tabs->addWidget(b,1);}
        auto* host=block("panel");auto* detail=col(host,0,7);l->addWidget(host);
        auto rebuild=[=](int mode){
            canvas->materialChanged={};replaceVisualBody(host);auto& d=canvas->materialDraft;d.mode=mode;if(mode!=0)d.resetPoints();
            auto* child=block("panel");auto* c=col(child,0,6);detail->addWidget(child);
            auto toggle=[=](QString title,bool value,std::function<void(bool)> set){auto* box=new QCheckBox(title);box->setChecked(value);c->addWidget(box);connect(box,&QCheckBox::toggled,child,[=](bool v){set(v);canvas->update();});return box;};
            if(mode==0){
                auto* scale=toggle("Permitir escala",d.allowScale,[=](bool v){canvas->materialDraft.allowScale=v;});scale->setObjectName("materialAllowScale");
                auto* rotate=toggle("Permitir rotação",d.allowRotate,[=](bool v){canvas->materialDraft.allowRotate=v;});rotate->setObjectName("materialAllowRotate");
                auto* repeat=toggle("Repetir",d.repeat,[=](bool v){canvas->materialDraft.repeat=v;});repeat->setObjectName("materialRepeat");
                auto* form=new QFormLayout;c->addLayout(form);
                auto* zoom=new QDoubleSpinBox;zoom->setObjectName("materialZoom");zoom->setDecimals(1);zoom->setRange(1,10000);zoom->setValue(d.scale*100);zoom->setSuffix("%");form->addRow("Escala",zoom);
                auto* angleBox=new QDoubleSpinBox;angleBox->setObjectName("materialAngle");angleBox->setRange(-3600,3600);angleBox->setDecimals(1);angleBox->setSuffix("°");angleBox->setValue(d.angle);form->addRow("Rotação",angleBox);
                zoom->setEnabled(d.allowScale);angleBox->setEnabled(d.allowRotate);connect(scale,&QCheckBox::toggled,zoom,&QWidget::setEnabled);connect(rotate,&QCheckBox::toggled,angleBox,&QWidget::setEnabled);
                connect(zoom,&QDoubleSpinBox::valueChanged,child,[=](double v){canvas->materialDraft.scale=v/100;canvas->update();});
                connect(angleBox,&QDoubleSpinBox::valueChanged,child,[=](double v){canvas->materialDraft.angle=v;canvas->update();});
                canvas->materialChanged=[=]{QSignalBlocker a(zoom),b(angleBox);zoom->setValue(canvas->materialDraft.scale*100);angleBox->setValue(canvas->materialDraft.angle);};
            }else if(mode==2){
                auto* form=new QFormLayout;c->addLayout(form);auto* x=new QSpinBox;auto* y=new QSpinBox;x->setObjectName("materialMeshX");y->setObjectName("materialMeshY");
                for(auto* v:{x,y})v->setRange(2,10);x->setValue(d.meshX);y->setValue(d.meshY);form->addRow("Divisões X",x);form->addRow("Divisões Y",y);
                auto sync=[=]{auto& t=canvas->materialDraft;t.meshX=x->value();t.meshY=y->value();t.resetPoints();canvas->update();};
                connect(x,&QSpinBox::valueChanged,child,[=]{sync();});connect(y,&QSpinBox::valueChanged,child,[=]{sync();});
            }
            auto* smooth=toggle("Suavizar imagem",d.smooth,[=](bool v){canvas->materialDraft.smooth=v;});smooth->setObjectName("materialSmoothing");
            canvas->update();
        };
        connect(modes,&QButtonGroup::idClicked,w,rebuild);rebuild(0);
        auto* actions=row(nullptr,0,5);l->addLayout(actions);auto* reset=button("Restaurar","undo-2"),*cancel=button("Cancelar"),*apply=button("Inserir","check",true);
        apply->setObjectName("materialInsert");cancel->setObjectName("materialCancel");actions->addWidget(reset);actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);
        connectButton(reset,[=]{canvas->materialDraft=initial;const int mode=modes->checkedId();rebuild(mode);});
        connectButton(cancel,[this]{closePanel();materialsPanel();});
        connectButton(apply,[this]{
            if(!canvas->materialPlacementActive)return;auto saved=canvas->materialDraft;saved.layerId=document.add();document.get(saved.layerId).name=saved.name.left(80).toStdWString();canvas->materialLayers.append(saved);rememberMaterial(saved.itemId);
            closePanel();updateLayers();
        });
        showPanel("Posicionar material",w,405);canvas->setFocus();
    }
    void materialsPanel(){
        if(panelToggle("Materiais"))return;initializeMaterials();auto* w=block("panel");auto* l=col(w,8,6);
        auto* tr=row(nullptr,0,4);l->addLayout(tr);auto* tabs=new QButtonGroup(w);tabs->setObjectName("materialTabs");
        const QStringList tabNames={"Todos","Favoritos","Histórico"};
        for(int i=0;i<3;++i){auto* b=button(tabNames[i]);b->setObjectName("strokeChoice");b->setCheckable(true);tabs->addButton(b,i);b->setChecked(i==materialTab);tr->addWidget(b,1);}
        auto* find=tool("Pesquisar materiais","search");find->setObjectName("materialSearchToggle");find->setCheckable(true);tr->addWidget(find);
        auto* search=new QLineEdit(materialQuery);search->setObjectName("materialSearch");search->setPlaceholderText("Buscar por nome");search->setClearButtonEnabled(true);l->addWidget(search);
        find->setChecked(!materialQuery.isEmpty());search->setVisible(find->isChecked());
        auto* nav=row(nullptr,0,5);l->addLayout(nav);auto* back=tool("Voltar às categorias","chevron-left");back->setObjectName("materialBack");nav->addWidget(back);
        auto* heading=label("Materiais","section");heading->setWordWrap(true);nav->addWidget(heading,1);auto* import=tool("Importar imagem local","plus");import->setObjectName("materialImport");nav->addWidget(import);
        auto* list=new QListWidget;list->setObjectName("materialList");list->setMinimumHeight(340);list->setSelectionMode(QAbstractItemView::NoSelection);list->setMovement(QListView::Static);list->setResizeMode(QListView::Adjust);list->setSpacing(3);list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);l->addWidget(list,1);
        auto* empty=label("Nenhum material encontrado.","muted");empty->setObjectName("materialEmpty");empty->setAlignment(Qt::AlignCenter);empty->setWordWrap(true);l->addWidget(empty);
        auto rebuild=std::make_shared<std::function<void()>>();std::weak_ptr<std::function<void()>> weak=rebuild;
        *rebuild=[=]{
            list->clear();const QString query=materialQuery.trimmed();const bool categories=materialTab==0&&materialCategoryId.isEmpty()&&query.isEmpty();
            back->setVisible(materialTab==0&&!materialCategoryId.isEmpty());empty->hide();
            if(categories){
                heading->setText("Categorias");list->setViewMode(QListView::ListMode);list->setGridSize(QSize());list->setIconSize({64,45});
                for(const auto& cat:materialCategories){
                    int count=0;const MaterialItem* first=nullptr;for(const auto& item:materialCatalog)if(materialInCategory(item,cat.id)){++count;if(!first)first=&item;}
                    auto* rowItem=new QListWidgetItem(QIcon(materialThumbnail(first?first->image:QImage(),{64,45})),cat.name+"  ("+QString::number(count)+")",list);rowItem->setData(Qt::UserRole,cat.id);rowItem->setData(Qt::UserRole+1,true);rowItem->setSizeHint({280,52});rowItem->setToolTip(cat.name);
                }return;
            }
            QString name=materialTab==1?"Favoritos":materialTab==2?"Histórico":query.isEmpty()?"Materiais":"Resultados";
            if(materialTab==0&&query.isEmpty())for(const auto& cat:materialCategories)if(cat.id==materialCategoryId)name=cat.name;
            QVector<MaterialItem> items;
            auto include=[&](const MaterialItem& item){return query.isEmpty()||item.name.contains(query,Qt::CaseInsensitive)||item.tags.contains(query,Qt::CaseInsensitive);};
            if(materialTab==2){for(const auto& id:materialHistory)if(const auto* item=findMaterial(id))if(include(*item))items.append(*item);}
            else for(const auto& item:materialCatalog)if((materialTab==1?materialFavorites.contains(item.id):(!query.isEmpty()||materialInCategory(item,materialCategoryId)))&&include(item))items.append(item);
            heading->setText(name+" ("+QString::number(items.size())+")");list->setViewMode(QListView::IconMode);list->setGridSize({140,126});list->setIconSize({126,78});
            if(items.isEmpty()){empty->setText(materialTab==0&&!materialCategoryId.isEmpty()&&query.isEmpty()?"Coleção vazia. Importe uma imagem para adicionar materiais.":"Nenhum material encontrado.");empty->show();return;}
            for(const auto& item:items){
                auto* entry=new QListWidgetItem(list);entry->setData(Qt::UserRole,item.id);entry->setSizeHint({138,122});
                auto* cell=block("materialCell");auto* c=col(cell,3,2);
                auto* thumb=new QToolButton;thumb->setObjectName("materialThumbnail");thumb->setIcon(QIcon(materialThumbnail(item.image,{124,77})));thumb->setIconSize({124,77});thumb->setFixedHeight(78);thumb->setToolTip(item.name);thumb->setAccessibleName("Inserir "+item.name);c->addWidget(thumb);
                auto* foot=row(nullptr,0,2);c->addLayout(foot);auto* nameLabel=label(item.name);nameLabel->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);nameLabel->setToolTip(item.name);foot->addWidget(nameLabel,1);
                auto* star=tool("Favorito","");star->setToolButtonStyle(Qt::ToolButtonTextOnly);star->setObjectName("materialFavorite");star->setCheckable(true);star->setChecked(materialFavorites.contains(item.id));star->setText(star->isChecked()?"★":"☆");star->setMinimumSize(24,24);star->setFixedSize(24,24);star->setIconSize({17,17});foot->addWidget(star);
                const QString id=item.id;connect(thumb,&QToolButton::clicked,cell,[=]{placeMaterial(id);});
                connect(star,&QToolButton::toggled,cell,[=](bool value){star->setText(value?"★":"☆");if(value)materialFavorites.insert(id);else materialFavorites.remove(id);saveMaterialLibrary();if(materialTab==1&&!value)QTimer::singleShot(0,list,[weak]{if(auto f=weak.lock())(*f)();});});
                if(item.local){auto* remove=tool("Remover da biblioteca","minus");remove->setObjectName("materialRemove");remove->setMinimumSize(24,24);remove->setFixedSize(24,24);remove->setIconSize({15,15});foot->addWidget(remove);
                    connect(remove,&QToolButton::clicked,cell,[=]{for(int i=0;i<materialCatalog.size();++i)if(materialCatalog[i].id==id){materialCatalog.removeAt(i);break;}materialFavorites.remove(id);materialHistory.removeAll(id);saveMaterialLibrary();QTimer::singleShot(0,list,[weak]{if(auto f=weak.lock())(*f)();});});}
                list->setItemWidget(entry,cell);
            }
        };
        connect(list,&QListWidget::itemClicked,w,[=](QListWidgetItem* entry){if(entry->data(Qt::UserRole+1).toBool()){materialCategoryId=entry->data(Qt::UserRole).toString();(*rebuild)();}});
        connect(tabs,&QButtonGroup::idClicked,w,[=](int i){materialTab=i;materialCategoryId.clear();(*rebuild)();});
        connect(back,&QToolButton::clicked,w,[=]{materialCategoryId.clear();search->clear();(*rebuild)();});
        connect(find,&QToolButton::toggled,w,[=](bool showing){search->setVisible(showing);if(showing)search->setFocus();else search->clear();});
        connect(search,&QLineEdit::textChanged,w,[=](const QString& value){materialQuery=value;(*rebuild)();});
        connect(import,&QToolButton::clicked,w,[=]{
            const auto path=QFileDialog::getOpenFileName(this,"Importar material",{},"Imagens (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff)");
            const auto id=importMaterial(path,materialCategoryId);if(id.isEmpty())return;materialTab=0;tabs->button(0)->setChecked(true);materialCategoryId="local";search->clear();(*rebuild)();
        });
        (*rebuild)();showPanel("Materiais",w,470);
    }
    void transformPanel(){
        if(panelToggle("Transformar"))return;
        auto* w=block("panel");auto* l=col(w,8,6);
        auto* host=block("panel");auto* body=col(host,0,5);
        const bool supported=selectionRasterAvailable()&&!activeRaster().isNull()&&!document.get(document.active).locked&&document.get(document.active).visible;
        MaterialPlacement initial;
        if(supported){
            auto src=activeRaster().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            QImage part=src,rest(src.size(),src.format());rest.fill(Qt::transparent);
            if(!canvas->selectionMask.isNull()){
                const auto mask=canvas->selectionMask.scaled(src.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                QPainter cut(&part);cut.setCompositionMode(QPainter::CompositionMode_DestinationIn);cut.drawImage(QPoint(),mask);cut.end();
                rest=src;QPainter keep(&rest);keep.setCompositionMode(QPainter::CompositionMode_DestinationOut);keep.drawImage(QPoint(),mask);keep.end();
            }
            int left=src.width(),top=src.height(),right=-1,bottom=-1;
            for(int y=0;y<part.height();++y){const auto* line=reinterpret_cast<const QRgb*>(part.constScanLine(y));for(int x=0;x<part.width();++x)if(qAlpha(line[x])){left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}}
            if(right>=left&&bottom>=top){
                QRect bounds(QPoint(left,top),QPoint(right,bottom));
                const qreal sx=double(document.width)/src.width(),sy=double(document.height)/src.height();
                initial.image=part.copy(bounds);initial.physicalSize=QSizeF(bounds.width()*sx,bounds.height()*sy);
                initial.center=canvas->artworkRect().topLeft()+QPointF((bounds.left()+bounds.width()/2.0)*sx,(bounds.top()+bounds.height()/2.0)*sy);
                initial.meshX=initial.meshY=3;initial.smooth=true;
                canvas->materialDraft=initial;canvas->materialPlacementActive=true;canvas->rasterTransformActive=true;canvas->transformRasterLayer=document.active;canvas->transformRemainder=rest;
            }
        }
        if(!supported&&canvas->selectionMask.isNull()&&!document.get(document.active).locked&&document.get(document.active).visible){
            // Placed materials already have an editable affine/perspective/mesh object.
            // Keep it in its original layer and replace only the preview during the gesture.
            for(int i=0;i<canvas->materialLayers.size();++i)if(canvas->materialLayers[i].layerId==document.active){
                initial=canvas->materialLayers[i];canvas->materialDraft=initial;
                canvas->materialTransformIndex=i;canvas->materialPlacementActive=true;break;
            }
        }
        const bool editable=canvas->materialPlacementActive;
        const bool material=canvas->materialTransformIndex>=0;
        const auto originals=std::make_shared<MaterialPlacement>(initial);
        const auto undo=std::make_shared<QVector<MaterialPlacement>>(),redo=std::make_shared<QVector<MaterialPlacement>>();
        auto* local=row(nullptr,0,5);auto* undoButton=tool("Desfazer transformação","undo-2");auto* redoButton=tool("Refazer transformação","redo-2");
        undoButton->setObjectName("transformUndo");redoButton->setObjectName("transformRedo");local->addWidget(undoButton);local->addWidget(redoButton);local->addStretch();l->addLayout(local);
        auto syncHistory=[=]{undoButton->setEnabled(!undo->isEmpty());redoButton->setEnabled(!redo->isEmpty());};
        auto record=[=](const MaterialPlacement& previous){undo->append(previous);if(undo->size()>50)undo->removeFirst();redo->clear();syncHistory();};
        canvas->materialDragFinished=[=]{if(!editable)return;const auto& a=canvas->materialInitial;const auto& b=canvas->materialDraft;if(a.center!=b.center||a.scale!=b.scale||a.angle!=b.angle||a.points!=b.points)record(a);};
        auto rebuild=[=](int mode){
            replaceVisualBody(host);auto* child=block("panel");auto* c=col(child,0,5);body->addWidget(child);
            if(editable&&canvas->materialDraft.mode!=mode){
                auto& d=canvas->materialDraft;
                // A mode change preserves affine placement. Previous deformation is recoverable through local undo.
                record(d);d.mode=mode;d.resetPoints();canvas->update();
            }
            if(mode==0){
                auto* scale=new QCheckBox("Permitir escala");scale->setChecked(canvas->materialDraft.allowScale);c->addWidget(scale);
                auto* rotate=new QCheckBox("Permitir rotação");rotate->setChecked(canvas->materialDraft.allowRotate);c->addWidget(rotate);
                connect(scale,&QCheckBox::toggled,child,[this](bool v){canvas->materialDraft.allowScale=v;});
                connect(rotate,&QCheckBox::toggled,child,[this](bool v){canvas->materialDraft.allowRotate=v;});
                optionValues["transform.zoom"]=editable?qRound(canvas->materialDraft.scale*100):100;
                visualSlider(c,"transform.zoom","Zoom",1,500,100,"%",[=]{if(editable){canvas->materialDraft.scale=optionValues["transform.zoom"].toInt()/100.0;canvas->update();}});
            }else if(mode==1){
                auto* hint=label("Arraste os quatro cantos para ajustar a perspectiva.","muted");hint->setWordWrap(true);c->addWidget(hint);
            }else{
                optionValues["transform.meshx"]=editable?canvas->materialDraft.meshX:3;optionValues["transform.meshy"]=editable?canvas->materialDraft.meshY:3;
                auto mesh=[=]{if(editable){auto& d=canvas->materialDraft;record(d);d.meshX=optionValues["transform.meshx"].toInt();d.meshY=optionValues["transform.meshy"].toInt();d.resetPoints();canvas->update();}};
                visualSlider(c,"transform.meshx","Divisões X",2,12,3,{},mesh);
                visualSlider(c,"transform.meshy","Divisões Y",2,12,3,{},mesh);
            }
            auto* smooth=new QCheckBox("Suavizar pixels");smooth->setChecked(!editable||canvas->materialDraft.smooth);c->addWidget(smooth);
            connect(smooth,&QCheckBox::toggled,child,[this](bool v){canvas->materialDraft.smooth=v;canvas->update();});
            child->setEnabled(editable);
        };
        const int initialMode=editable?std::clamp(initial.mode,0,2):0;
        optionValues["transform.mode"]=initialMode;
        tiles(l,"transform.mode",{"Mover / tamanho","Perspectiva","Malha"},"transform",3,initialMode,rebuild);
        l->addWidget(host);rebuild(initialMode);
        auto* hint=label(editable?(material?"Material editável: alterações não rasterizam a camada.":"Mova os pontos diretamente na tela."):"Selecione uma camada raster da prévia ou um material visível e desbloqueado, sem seleção parcial para materiais.","muted");hint->setWordWrap(true);l->addWidget(hint);
        auto* actions=row(nullptr,0,5);auto* reset=tool("Restaurar ajustes","undo-2");auto* cancel=button("Cancelar","chevron-left");auto* done=button("Aplicar","check");done->setObjectName("visualDone");
        actions->addWidget(reset);actions->addStretch();actions->addWidget(cancel);actions->addWidget(done);l->addLayout(actions);
        done->setEnabled(editable);reset->setEnabled(editable);syncHistory();
        auto restore=[=](bool back){
            auto& from=back?*undo:*redo;auto& to=back?*redo:*undo;if(from.isEmpty())return;
            to.append(canvas->materialDraft);canvas->materialDraft=from.takeLast();
            // Keep the tab UI in sync with the restored state.
            const int mode=canvas->materialDraft.mode;optionValues["transform.mode"]=mode;
            for(auto* g:w->findChildren<QButtonGroup*>())if(g->button(mode)){g->button(mode)->setChecked(true);break;}
            rebuild(mode);syncHistory();canvas->update();
        };
        connectButton(undoButton,[=]{restore(true);});connectButton(redoButton,[=]{restore(false);});
        connectButton(reset,[=]{if(!editable)return;record(canvas->materialDraft);auto& d=canvas->materialDraft;const int mode=d.mode;d=*originals;if(d.mode!=mode){d.mode=mode;d.resetPoints();}rebuild(mode);canvas->update();});
        connectButton(cancel,[this]{closePanel();});
        connectButton(done,[this]{
            if(canvas->materialTransformIndex>=0&&canvas->materialTransformIndex<canvas->materialLayers.size()){
                canvas->materialLayers[canvas->materialTransformIndex]=canvas->materialDraft;
                closePanel();updateLayers();refreshReference();commitHistory();galleryAutosave.start();return;
            }
            if(!canvas->rasterTransformActive)return;
            QImage result=canvas->transformRemainder;QPainter p(&result);p.setRenderHint(QPainter::Antialiasing,true);
            p.scale(double(result.width())/document.width,double(result.height())/document.height);p.translate(document.width/2.0,document.height/2.0);
            renderMaterialPlacement(p,canvas->materialDraft,canvas->artworkRect());p.end();
            canvas->setRasterImage(canvas->transformRasterLayer,result);canvas->removeSelection();
            closePanel();updateLayers();refreshReference();canvas->update();commitHistory();galleryAutosave.start();
        });
        showPanel("Transformar",w,355);canvas->update();canvas->setFocus();
    }
    void wandPanel(){fillPanel(true);}
    void fillPanel(bool wand){
        const QString name=wand?"Varinha mágica":"Balde";
        if(panelToggle(name))return;
        const QString k=wand?"wand.":"bucket.";
        auto* w=block("panel");auto* l=col(w,8,5);
        auto* limit=row(nullptr,0,4);limit->addWidget(label("Limite"),1);
        auto* limits=new QButtonGroup(w);limits->setExclusive(true);
        for(int i=0;i<2;++i){
            auto* b=button(i==0?"Opacidade":"Cor");b->setObjectName("strokeChoice");b->setCheckable(true);b->setChecked(optionValues.value(k+"limit",1).toInt()==i);limits->addButton(b,i);limit->addWidget(b);
        }
        l->addLayout(limit);connect(limits,&QButtonGroup::idClicked,w,[this,k](int i){optionValues[k+"limit"]=i;});
        auto* strength=visualSlider(l,k+"tolerance","Força",0,100,5,"%");
        auto addCheck=[&](QString key,QString caption,bool initial){
            auto* check=new QCheckBox(caption);check->setChecked(optionValues.value(k+key,initial).toBool());l->addWidget(check);
            connect(check,&QCheckBox::toggled,check,[this,k,key](bool v){optionValues[k+key]=v;});return check;
        };
        auto* unpainted=addCheck("unpainted","Reconhecer áreas não pintadas",false);
        auto* heading=row(nullptr,0,5);heading->addWidget(label("Expansão"),1);
        auto* value=new QDoubleSpinBox;value->setObjectName("visualValue");value->setAccessibleName("Expansão");
        const double defaultExpansion=wand?.5:1.5;value->setDecimals(1);value->setRange(-10,20);value->setSingleStep(.5);value->setSuffix(" px");
        value->setButtonSymbols(QAbstractSpinBox::NoButtons);value->setAlignment(Qt::AlignRight);value->setFixedWidth(78);
        value->setValue(optionValues.value(k+"expand",defaultExpansion).toDouble());heading->addWidget(value);l->addLayout(heading);
        auto* controls=row(nullptr,0,5);l->addLayout(controls);
        auto* minus=tool("Diminuir expansão","minus");minus->setObjectName("visualStep");minus->setFixedSize(22,23);controls->addWidget(minus);
        auto* slider=new QSlider(Qt::Horizontal);slider->setObjectName("visualSlider");slider->setRange(-20,40);slider->setValue(qRound(value->value()*2));controls->addWidget(slider,1);
        auto* plus=tool("Aumentar expansão","plus");plus->setObjectName("visualStep");plus->setFixedSize(22,23);controls->addWidget(plus);
        connect(minus,&QToolButton::clicked,value,&QDoubleSpinBox::stepDown);connect(plus,&QToolButton::clicked,value,&QDoubleSpinBox::stepUp);
        connect(slider,&QSlider::valueChanged,value,[=](int v){value->setValue(v*.5);});
        connect(value,&QDoubleSpinBox::valueChanged,w,[=](double v){QSignalBlocker lock(slider);slider->setValue(qRound(v*2));optionValues[k+"expand"]=v;});
        auto* gaps=addCheck("gapRecognition","Reconhecimento de lacunas",false);
        auto* continuous=addCheck("continuous",wand?"Seleção contínua":"Preenchimento contínuo",wand);
        auto* underside=addCheck("underside","Sob a linha",false);
        l->addWidget(divider());l->addWidget(label("Camada de referência","section"));
        auto* reference=new QButtonGroup(w);reference->setExclusive(true);
        auto* sources=row(nullptr,0,4);l->addLayout(sources);
        const QStringList names={"Atual","Específica","Tela"};
        for(int i=0;i<names.size();++i){
            auto* b=button(names[i]);b->setObjectName("strokeChoice");b->setCheckable(true);b->setChecked(i==optionValues.value(k+"source",2).toInt());reference->addButton(b,i);sources->addWidget(b,1);
        }
        auto* layers=new QComboBox;layers->setObjectName(wand?"wandReferenceLayer":"bucketReferenceLayer");
        for(const auto& layer:document.layers)layers->addItem(QString::fromStdWString(layer.name),layer.id);
        int index=layers->findData(optionValues.value(k+"sourceLayer",document.active));layers->setCurrentIndex(std::max(0,index));
        layers->setVisible(reference->checkedId()==1);l->addWidget(layers);
        connect(reference,&QButtonGroup::idClicked,w,[=](int i){optionValues[k+"source"]=i;layers->setVisible(i==1);if(i==1&&layers->count())optionValues[k+"sourceLayer"]=layers->currentData();});
        connect(layers,&QComboBox::currentIndexChanged,w,[=](int){optionValues[k+"sourceLayer"]=layers->currentData();});
        auto* done=button("Concluir","check");l->addWidget(done,0,Qt::AlignRight);connectButton(done,[this]{closePanel();});
        showPanel(name,w,344,Qt::RightDockWidgetArea,[=]{
            limits->button(1)->click();strength->setValue(5);value->setValue(defaultExpansion);
            unpainted->setChecked(false);gaps->setChecked(false);continuous->setChecked(wand);underside->setChecked(false);reference->button(2)->click();
        });
    }
    void lassoPanel(){
        if(panelToggle("Laço"))return;
        auto* w=block("panel");auto* l=col(w,9,9);
        auto* modes=row(nullptr,0,5);l->addLayout(modes);
        auto* group=new QButtonGroup(w);group->setExclusive(true);
        auto makeTile=[&](QString name,QString glyph,QIcon custom=QIcon()){
            auto* b=tool(name,glyph);if(!custom.isNull())b->setIcon(custom);
            b->setObjectName("visualTile");b->setText(name);b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setIconSize({25,25});b->setMinimumSize(100,64);b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            return b;
        };
        auto selectionIcon=[](bool add){
            QPixmap pm(64,64);pm.fill(Qt::transparent);QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor("#edf2f7"),3,Qt::DashLine,Qt::RoundCap,Qt::RoundJoin));p.drawRoundedRect(QRectF(9,9,46,46),3,3);
            p.setPen(QPen(QColor("#edf2f7"),4,Qt::SolidLine,Qt::RoundCap));
            if(add){p.drawLine(23,32,41,32);p.drawLine(32,23,32,41);}
            else{p.drawLine(24,24,40,40);p.drawLine(40,24,24,40);}
            p.end();return QIcon(pm);
        };
        const QStringList names={"Definir","Adicionar","Subtrair"};
        const QStringList glyphs={"square-dashed","plus","eraser"};
        const int selected=std::clamp(optionValues.value("lasso.mode",1).toInt(),0,2);
        for(int i=0;i<names.size();++i){
            auto* b=makeTile(names[i],glyphs[i],i==1?selectionIcon(true):QIcon());b->setCheckable(true);b->setChecked(i==selected);
            group->addButton(b,i);modes->addWidget(b,1);
        }
        connect(group,&QButtonGroup::idClicked,w,[this](int i){optionValues["lasso.mode"]=i;});
        l->addWidget(divider());
        auto* actions=row(nullptr,0,5);l->addLayout(actions);
        auto* transform=makeTile("Transformar","move");auto* invert=makeTile("Inverter","square-dashed",panelIcon("invert-color"));
        auto* clear=makeTile("Limpar","square-dashed",selectionIcon(false));
        for(auto* b:{transform,invert,clear}){b->setMinimumHeight(57);actions->addWidget(b,1);}
        connectButton(transform,[this]{activateTool(0);});
        connectButton(invert,[this]{canvas->invertSelection();});
        connectButton(clear,[this]{canvas->removeSelection();});
        showPanel("Laço",w,507);
    }
    void updateSpecialGuide(){
        if(!canvas||!sizeBox)return;
        canvas->copyGuide=activeTool==8&&specialMode()>=3&&specialMode()<=5;
        if(!canvas->copyGuide)canvas->copyDragging=false;
        canvas->copyDiameter=sizeBox->value();canvas->update();
    }
    void specialPanel(){
        if(panelToggle("Caneta especial"))return;
        auto* w=block("panel");auto* root=row(w,5,10);
        auto* library=block("brushLibraryDark");auto* catalog=col(library,6,5);root->addWidget(library,36);
        const QStringList names=specialNames();
        const QStringList glyphs={"wand-sparkles","lasso","eraser","images","image","move","sliders-horizontal","droplets"};
        auto* group=new QButtonGroup(w);group->setObjectName("specialModes");group->setExclusive(true);
        for(int i=0;i<names.size();++i){
            auto* b=tool(names[i],glyphs[i]);b->setObjectName("visualTile");b->setText(names[i]);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);b->setIconSize({22,22});b->setMinimumHeight(42);
            b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);b->setCheckable(true);b->setChecked(i==specialMode());
            group->addButton(b,i);catalog->addWidget(b);
        }
        catalog->addStretch();
        auto* params=block("panel");auto* host=col(params,2,6);root->addWidget(params,64);
        auto rebuild=std::make_shared<std::function<void(int)>>();std::weak_ptr<std::function<void(int)>> weak=rebuild;
        *rebuild=[=](int mode){
            replaceVisualBody(params);
            auto* body=block("panel");auto* c=col(body,2,7);host->addWidget(body);
            const QString k=specialKey(mode);
            c->addWidget(label(names[mode],"section"));
            auto* sample=new QLabel;sample->setAlignment(Qt::AlignCenter);sample->setFixedHeight(55);
            QPixmap pm(300,55);pm.fill(QColor("#192331"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
            const QColor strokeColor("#bdcfe2");p.setPen(QPen(strokeColor,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);
            if(mode==0){
                for(int x=18;x<290;x+=15){QPainterPath path;path.moveTo(x,6);path.cubicTo(x-7,19,x+15,31,x,49);p.drawPath(path);}
                for(int y=7;y<50;y+=10){QPainterPath path;path.moveTo(8,y);path.cubicTo(90,y-9,194,y+9,292,y);p.drawPath(path);}
            }else if(mode==1||mode==2){
                QPainterPath region;region.moveTo(22,32);region.cubicTo(65,4,116,13,140,24);region.cubicTo(179,42,229,13,278,18);region.lineTo(260,43);region.lineTo(75,45);region.closeSubpath();
                if(mode==1)p.fillPath(region,strokeColor);else{p.fillRect(QRectF(10,6,280,43),QColor("#627991"));p.fillPath(region,QColor("#192331"));p.setPen(QPen(strokeColor,1,Qt::DashLine));p.drawPath(region);}
            }else if(mode>=6){
                if(mode==6){QLinearGradient g(12,0,288,0);g.setColorAt(0,Qt::transparent);g.setColorAt(1,strokeColor);p.fillRect(QRectF(12,7,276,41),g);}
                else{QRadialGradient g(QPointF(150,27),135);g.setColorAt(0,strokeColor);g.setColorAt(1,Qt::transparent);p.fillRect(QRectF(12,7,276,41),g);}
            }else{
                for(int x:{65,150,235}){p.setBrush(QColor("#8da5c0"));p.drawEllipse(QPointF(x,27),mode==4?17:12,mode==4?17:12);p.setBrush(Qt::NoBrush);p.drawLine(x-5,27,x+5,27);p.drawLine(x,22,x,32);}
                p.setPen(QPen(strokeColor,1,Qt::DashLine));p.drawLine(84,27,132,27);p.drawLine(168,27,217,27);
            }
            p.end();sample->setPixmap(pm);c->addWidget(sample);
            auto quick=[&](QString caption,QString field,bool thickness){
                auto* line=row(nullptr,0,5);auto* title=label(caption);title->setMinimumWidth(105);line->addWidget(title);
                auto* minus=tool("Diminuir "+caption,"minus");minus->setObjectName("visualStep");minus->setFixedSize(24,27);line->addWidget(minus);
                auto* val=new QDoubleSpinBox;val->setObjectName("visualValue");val->setAccessibleName(caption);val->setDecimals(thickness?1:0);val->setRange(thickness?.1:0,thickness?1000:100);val->setSingleStep(thickness?.1:1);val->setSuffix(thickness?" px":"%");val->setButtonSymbols(QAbstractSpinBox::NoButtons);val->setAlignment(Qt::AlignCenter);val->setFixedWidth(72);val->setValue(thickness?sizeBox->value():opacityBox->value());line->addWidget(val);
                auto* slider=new QSlider(Qt::Horizontal);slider->setObjectName("visualSlider");slider->setRange(0,thickness?10000:100);slider->setValue(thickness?thicknessPosition(val->value()):qRound(val->value()));line->addWidget(slider,1);
                auto* plus=tool("Aumentar "+caption,"plus");plus->setObjectName("visualStep");plus->setFixedSize(24,27);line->addWidget(plus);c->addLayout(line);
                connect(minus,&QToolButton::clicked,val,&QDoubleSpinBox::stepDown);connect(plus,&QToolButton::clicked,val,&QDoubleSpinBox::stepUp);
                connect(slider,&QSlider::valueChanged,val,[=](int n){val->setValue(thickness?thicknessAt(n):double(n));});
                connect(val,&QDoubleSpinBox::valueChanged,body,[=](double n){
                    {QSignalBlocker guard(slider);slider->setValue(thickness?thicknessPosition(n):qRound(n));}optionValues[k+field]=n;
                    if(thickness)sizeBox->setValue(n);else opacityBox->setValue(qRound(n));
                });
                if(thickness)connect(sizeBox,&QDoubleSpinBox::valueChanged,val,[=](double n){if(body->isVisible())val->setValue(n);});
                else connect(opacityBox,&QSpinBox::valueChanged,val,[=](int n){if(body->isVisible())val->setValue(n);});
            };
            auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            if(mode==0){
                c->addWidget(label("Tipo de liquificação"));
                const QStringList modes={"Arrastar","Contrair","Expandir","Suavizar","Reverter"};
                auto* types=new QButtonGroup(body);types->setExclusive(true);auto* grid=new QGridLayout;grid->setSpacing(4);c->addLayout(grid);
                const int selected=std::clamp(optionValues.value(k+"liquify",0).toInt(),0,4);
                for(int i=0;i<modes.size();++i){auto* b=button(modes[i]);b->setCheckable(true);b->setChecked(i==selected);types->addButton(b,i);grid->addWidget(b,i/3,i%3);}
                connect(types,&QButtonGroup::idClicked,body,[=](int i){optionValues[k+"liquify"]=i;});
                quick("Espessura","size",true);visualSlider(c,k+"strength","Força",0,100,50,"%");
            }else if(mode==1||mode==2){
                c->addLayout(form);choice(form,k+"fillMode","Método de preenchimento",{"Sobreposição","Saturação","Exclusão"});
                if(mode==2)visualToggle(c,k+"allLayers","Apagar todas as camadas",false);
                quick("Opacidade","opacity",false);visualToggle(c,k+"aa","Suavização de bordas",true);
            }else if(mode>=6){
                c->addLayout(form);choice(form,k+"gradientMode","Modo",{"Cor para transparente","Cor para cor"});
                quick("Opacidade","opacity",false);visualToggle(c,k+"reverse","Inverter gradiente",false);
            }else{
                c->addLayout(form);choice(form,k+"pattern","Padrão da ponta",brushes,mode==4?4:0);
                visualSlider(c,k+"spacing","Espaçamento",1,200,22,"%");visualSlider(c,k+"patternAngle","Ângulo do padrão",-180,180,0,"°");
                visualSlider(c,k+"zoom","Zoom da cópia",1,500,100,"%");visualSlider(c,k+"angle","Ângulo da cópia",-180,180,0,"°");visualSlider(c,k+"jitter","Variação do ângulo",0,100,0,"%");
                auto* sourceForm=new QFormLayout;c->addLayout(sourceForm);auto* source=new QComboBox;
                source->setObjectName("specialCopySource");source->addItems({"Camada atual","Camada específica","Tela"});
                source->setCurrentIndex(std::clamp(optionValues.value(k+"source",2).toInt(),0,2));sourceForm->addRow("Origem da cópia",source);
                auto* layers=new QComboBox;layers->setObjectName("specialCopyLayer");
                for(auto it=document.layers.rbegin();it!=document.layers.rend();++it)layers->addItem(QString::fromStdWString(it->name),it->id);
                const int selectedLayer=layers->findData(optionValues.value(k+"layer",document.active));if(selectedLayer>=0)layers->setCurrentIndex(selectedLayer);
                sourceForm->addRow("Camada",layers);auto updateSource=[=]{sourceForm->setRowVisible(layers,source->currentIndex()==1);};
                connect(source,&QComboBox::currentIndexChanged,body,[=](int i){optionValues[k+"source"]=i;if(i==1&&layers->count())optionValues[k+"layer"]=layers->currentData();updateSource();});
                connect(layers,&QComboBox::currentIndexChanged,body,[=](int){if(layers->count())optionValues[k+"layer"]=layers->currentData();});updateSource();
                quick("Espessura","size",true);quick("Opacidade","opacity",false);
                auto* hint=label("Arraste a mira na tela para definir a origem da cópia.","muted");hint->setWordWrap(true);c->addWidget(hint);
            }
            if(mode==0)delete form;
            auto* reset=button("Restaurar configurações","undo-2");c->addWidget(reset);
            connectButton(reset,[=]{
                for(auto it=optionValues.begin();it!=optionValues.end();){if(it.key().startsWith(k))it=optionValues.erase(it);else ++it;}
                body->hide();sizeBox->setValue(specialDefaultSize(mode));opacityBox->setValue(specialDefaultOpacity(mode));
                if(auto fn=weak.lock())(*fn)(mode);
            });
            c->addStretch();
            if(activePanel=="Caneta especial"&&optionWindow&&optionWindow->isVisible()){
                body->layout()->activate();host->activate();root->activate();
                const int available=std::max(240,canvas->height()-178);
                optionWindow->resize(optionWindow->width(),std::clamp(w->sizeHint().height()+52,240,available));
                placeEditorOverlays();
            }
        };
        connect(group,&QButtonGroup::idClicked,w,[=](int i){
            const QString old=specialKey(specialMode());optionValues[old+"size"]=sizeBox->value();optionValues[old+"opacity"]=opacityBox->value();
            replaceVisualBody(params);optionValues["special.type"]=i;const QString k=specialKey(i);
            sizeBox->setValue(optionValues.value(k+"size",specialDefaultSize(i)).toDouble());opacityBox->setValue(optionValues.value(k+"opacity",specialDefaultOpacity(i)).toInt());
            updateBrushPreview();updateSpecialGuide();(*rebuild)(i);
        });
        (*rebuild)(specialMode());showPanel("Caneta especial",w,730,Qt::LeftDockWidgetArea);
    }
    void vectorPanel(){
        if(panelToggle("Vetor"))return;
        auto* w=block("panel");auto* l=col(w,8,8);
        auto* modes=row(nullptr,0,5);l->addLayout(modes);
        auto* group=new QButtonGroup(w);group->setObjectName("vectorModes");group->setExclusive(true);
        const QStringList modeNames={"Selecionar","Borracha vetorial"};
        for(int i=0;i<modeNames.size();++i){
            auto* b=tool(modeNames[i],i==0?"pen-tool":"eraser");b->setObjectName("visualTile");b->setText(modeNames[i]);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);b->setIconSize({23,23});b->setMinimumHeight(42);
            b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);b->setCheckable(true);
            b->setChecked(i==std::clamp(optionValues.value("vector.tool",0).toInt(),0,1));group->addButton(b,i);modes->addWidget(b,1);
        }
        l->addWidget(divider());
        auto* host=block("panel");auto* detail=col(host,0,7);l->addWidget(host,1);
        // Each page is an interface state, not an operation on the document.
        // Commands are intentionally delegated to the future vector engine.
        enum {SelectPage=0,EraserPage,StylePage,CommandsPage,VerticesPage,SimplifyPage,OrderPage,VertexCommandsPage,ReorderPage};
        auto rebuild=std::make_shared<std::function<void(int)>>();std::weak_ptr<std::function<void(int)>> weak=rebuild;
        *rebuild=[=](int page){
            replaceVisualBody(host);
            auto* body=block("panel");body->setObjectName(QString("vectorPage%1").arg(page));body->setProperty("vectorPage",true);auto* c=col(body,0,7);detail->addWidget(body);
            auto navigate=[weak](int p){if(auto fn=weak.lock())(*fn)(p);};
            auto action=[this](QString command){notice(command+" · necessita do motor vetorial.");};
            auto link=[&](QVBoxLayout* layout,QString name,QString glyph,int target){
                auto* b=button(name);b->setIcon(panelIcon(glyph));b->setMinimumHeight(32);layout->addWidget(b);
                connectButton(b,[=]{navigate(target);});return b;
            };
            auto command=[&](QVBoxLayout* layout,QString name,QString glyph){
                auto* b=button(name);b->setIcon(panelIcon(glyph));b->setMinimumHeight(32);layout->addWidget(b);
                connectButton(b,[=]{action(name);});return b;
            };
            auto header=[&](QString title,int back){
                auto* h=row(nullptr,0,5);auto* b=tool("Voltar","chevron-left");b->setObjectName("visualStep");b->setFixedSize(28,28);
                h->addWidget(b);h->addWidget(label(title,"section"),1);c->addLayout(h);connectButton(b,[=]{navigate(back);});
            };
            auto finish=[&](int back){
                auto* b=button("Concluir","check");b->setObjectName("visualDone");c->addWidget(b,0,Qt::AlignRight);
                connectButton(b,[=]{navigate(back);});
            };
            if(page==SelectPage){
                auto* hint=label("Selecione uma forma ou arraste sobre várias na camada vetorial.","muted");hint->setWordWrap(true);c->addWidget(hint);
                link(c,"Atributos da forma","settings-2",StylePage);
                link(c,"Comandos vetoriais","ellipsis",CommandsPage);
            }else if(page==EraserPage){
                auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);c->addLayout(form);
                auto* eraseMode=new QComboBox;eraseMode->setObjectName("vectorEraseMode");eraseMode->addItems({"Até a interseção","Linha inteira"});
                eraseMode->setCurrentIndex(std::clamp(optionValues.value("vector.erase.mode",0).toInt(),0,1));form->addRow("Modo",eraseMode);
                auto* ends=new QComboBox;ends->setObjectName("vectorEraseEnd");ends->addItems({"Afinada","Arredondada"});
                ends->setCurrentIndex(std::clamp(optionValues.value("vector.erase.end",0).toInt(),0,1));form->addRow("Extremidade do corte",ends);
                auto* sample=new QLabel;sample->setAlignment(Qt::AlignCenter);sample->setFixedHeight(80);c->addWidget(sample);
                auto redraw=[=]{
                    QPixmap pm(300,80);pm.fill(QColor("#192331"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
                    p.setPen(QPen(QColor("#9fb4ce"),3,Qt::SolidLine,Qt::RoundCap));p.drawLine(150,9,150,71);
                    QPainterPath path;path.moveTo(18,58);path.cubicTo(75,0,210,75,282,20);
                    p.setPen(QPen(QColor("#e8edf6"),5,Qt::SolidLine,Qt::RoundCap));p.drawPath(path);
                    p.setPen(QPen(QColor("#ff806c"),5,Qt::DashLine,Qt::RoundCap));
                    if(eraseMode->currentIndex()==1){p.drawPath(path);}else{
                        QPainterPath cut;cut.moveTo(150,37);cut.cubicTo(210,54,244,49,282,20);p.drawPath(cut);
                        if(ends->currentIndex()==0){p.setPen(Qt::NoPen);p.setBrush(QColor("#ff806c"));QPolygonF taper;taper<<QPointF(150,37)<<QPointF(165,35)<<QPointF(165,45);p.drawPolygon(taper);}
                        else{p.setPen(Qt::NoPen);p.setBrush(QColor("#ff806c"));p.drawEllipse(QPointF(150,37),3,3);}
                    }
                    p.end();sample->setPixmap(pm);ends->setEnabled(eraseMode->currentIndex()==0);
                };
                connect(eraseMode,&QComboBox::currentIndexChanged,body,[=](int i){optionValues["vector.erase.mode"]=i;redraw();});
                connect(ends,&QComboBox::currentIndexChanged,body,[=](int i){optionValues["vector.erase.end"]=i;redraw();});redraw();
            }else if(page==StylePage){
                header("Atributos da forma",SelectPage);
                auto* sample=new QLabel;sample->setAlignment(Qt::AlignCenter);sample->setFixedHeight(80);c->addWidget(sample);
                auto repaint=[=]{
                    QPixmap pm(300,80);pm.fill(QColor("#edf1f6"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
                    QPainterPath path;path.moveTo(30,57);path.cubicTo(50,5,115,3,148,38);path.cubicTo(182,70,238,12,270,38);path.lineTo(253,62);path.closeSubpath();
                    const QColor line=optionValues.value("vector.color",QColor(Qt::black)).value<QColor>();
                    const QColor fill=optionValues.value("vector.fillColor",QColor(Qt::transparent)).value<QColor>();
                    const double thickness=std::clamp(optionValues.value("vector.width",3.0).toDouble(),.5,24.0);
                    const bool felt=optionValues.value("vector.pen",0).toInt()==1;
                    p.setPen(QPen(line,thickness,Qt::SolidLine,felt?Qt::RoundCap:Qt::FlatCap,felt?Qt::RoundJoin:Qt::MiterJoin));p.setBrush(fill);p.drawPath(path);p.end();sample->setPixmap(pm);
                };
                auto* form=new QFormLayout;form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);c->addLayout(form);
                auto color=[&](QString key,QString title,QColor initial){
                    auto* b=button("");form->addRow(title,b);
                    auto refresh=[=]{const QColor value=optionValues.value(key,initial).value<QColor>();b->setText(value.alpha()?value.name(QColor::HexRgb):"Sem cor");b->setStyleSheet(value.alpha()?QString("background:%1;color:%2;").arg(value.name(),value.lightness()>145?"#172336":"white"):QString());};
                    refresh();connectButton(b,[=]{
                        const QColor chosen=QColorDialog::getColor(optionValues.value(key,initial).value<QColor>(),this,title,QColorDialog::ShowAlphaChannel);
                        if(chosen.isValid()){optionValues[key]=chosen;refresh();repaint();}
                    });
                };
                color("vector.color","Cor do traço",Qt::black);
                auto* pen=new QComboBox;pen->addItems({"Caneta vetorial (bico)","Caneta vetorial (feltro)"});pen->setCurrentIndex(std::clamp(optionValues.value("vector.pen",0).toInt(),0,1));form->addRow("Tipo de caneta",pen);
                connect(pen,&QComboBox::currentIndexChanged,body,[=](int value){optionValues["vector.pen"]=value;repaint();});
                auto* thicknessControl=block("panel");auto* thicknessRow=row(thicknessControl,0,4);
                auto* less=tool("Diminuir espessura","minus");less->setObjectName("visualStep");less->setFixedSize(24,27);thicknessRow->addWidget(less);
                auto* sz=new QDoubleSpinBox;sz->setObjectName("visualValue");sz->setAccessibleName("Espessura do traço");sz->setDecimals(1);sz->setRange(.1,1000);sz->setSingleStep(.1);sz->setButtonSymbols(QAbstractSpinBox::NoButtons);sz->setAlignment(Qt::AlignCenter);sz->setFixedWidth(72);sz->setSuffix(" px");sz->setValue(optionValues.value("vector.width",3.0).toDouble());thicknessRow->addWidget(sz);
                auto* thicknessSlider=new QSlider(Qt::Horizontal);thicknessSlider->setObjectName("visualSlider");thicknessSlider->setRange(0,10000);thicknessSlider->setValue(thicknessPosition(sz->value()));thicknessRow->addWidget(thicknessSlider,1);
                auto* more=tool("Aumentar espessura","plus");more->setObjectName("visualStep");more->setFixedSize(24,27);thicknessRow->addWidget(more);form->addRow("Espessura",thicknessControl);
                connect(less,&QToolButton::clicked,sz,&QDoubleSpinBox::stepDown);connect(more,&QToolButton::clicked,sz,&QDoubleSpinBox::stepUp);
                connect(thicknessSlider,&QSlider::valueChanged,sz,[=](int value){sz->setValue(thicknessAt(value));});
                connect(sz,&QDoubleSpinBox::valueChanged,body,[=](double value){{QSignalBlocker guard(thicknessSlider);thicknessSlider->setValue(thicknessPosition(value));}optionValues["vector.width"]=value;repaint();});
                color("vector.fillColor","Cor do preenchimento",Qt::transparent);repaint();
                c->addWidget(divider());link(c,"Ordem das formas","layers",OrderPage);command(c,"Excluir formas","trash-2");finish(SelectPage);
            }else if(page==CommandsPage){
                header("Comandos vetoriais",SelectPage);
                link(c,"Editar vértices","pencil",VerticesPage);link(c,"Simplificar vértices","spline",SimplifyPage);
                command(c,"Trazer para frente","arrow-up");command(c,"Enviar para trás","arrow-down");link(c,"Reordenar formas","layers",ReorderPage);
                auto* flips=row(nullptr,0,5);c->addLayout(flips);
                for(auto spec:QVector<QPair<QString,QString>>{{"Espelhar horizontal","flip-horizontal"},{"Espelhar vertical","flip-vertical"}}){
                    auto* b=button(spec.first);b->setIcon(panelIcon(spec.second));flips->addWidget(b,1);connectButton(b,[=]{action(spec.first);});
                }
                command(c,"Converter em polilinha","shapes");command(c,"Converter em curva","spline");
                command(c,"Abrir forma fechada","corner-down-right");command(c,"Fechar forma aberta","check");
                command(c,"Desmarcar formas","square-dashed");command(c,"Excluir formas","trash-2");
            }else if(page==VerticesPage||page==SimplifyPage){
                const bool simplify=page==SimplifyPage;
                header(simplify?"Simplificar vértices":"Editar vértices",CommandsPage);
                auto* sample=new QLabel;sample->setAlignment(Qt::AlignCenter);sample->setFixedHeight(102);c->addWidget(sample);
                auto repaint=[=]{
                    QPixmap pm(300,102);pm.fill(QColor("#edf1f6"));QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
                    const int strength=optionValues.value("vector.simplify.strength",10).toInt();
                    const int threshold=optionValues.value("vector.simplify.angle",7).toInt();
                    const int count=simplify?std::max(4,21-strength*17/100):5;
                    QVector<QPointF> pts;for(int i=0;i<count;++i){qreal t=qreal(i)/(count-1);pts.append(QPointF(16+268*t,51+25*std::sin(t*6.283185)+(simplify?std::sin(t*35)*(100-strength)/45.0:0)));}
                    p.setPen(QPen(QColor("#354b65"),3,Qt::SolidLine,Qt::RoundCap));QPainterPath path;path.moveTo(pts.front());
                    for(int i=1;i<pts.size();++i){const auto a=pts[i-1],b=pts[i];if(simplify&&threshold>90)path.lineTo(b);else path.cubicTo(a+(b-a)*.35+QPointF(0,-6),a+(b-a)*.65+QPointF(0,6),b);}
                    p.drawPath(path);
                    if(!simplify||optionValues.value("vector.simplify.show",true).toBool()){
                        p.setPen(QPen(QColor("#324960"),1));p.setBrush(QColor("#ffffff"));for(auto point:pts)p.drawEllipse(point,3.5,3.5);
                    }
                    if(!simplify&&optionValues.value("vector.vertices.handles",true).toBool()){
                        const int mode=optionValues.value("vector.vertices.handleMode",0).toInt();const QPointF center=pts[count/2];
                        const QPointF left=center+QPointF(-35,mode==2?-24:15),right=center+QPointF(mode==1?50:35,mode==2?8:mode==1?-21:-15);
                        p.setPen(QPen(QColor("#537ca6"),1.5));p.drawLine(left,center);p.drawLine(center,right);p.setBrush(QColor("#537ca6"));p.drawEllipse(left,3,3);p.drawEllipse(right,3,3);p.drawEllipse(center,4,4);
                    }
                    p.end();sample->setPixmap(pm);
                };
                auto check=[&](QString key,QString title,bool initial){
                    auto* toggle=new QCheckBox(title);toggle->setChecked(optionValues.value(key,initial).toBool());c->addWidget(toggle);
                    connect(toggle,&QCheckBox::toggled,body,[=](bool value){optionValues[key]=value;repaint();});
                };
                if(simplify){
                    visualSlider(c,"vector.simplify.strength","Força",0,100,10,"%",repaint);
                    visualSlider(c,"vector.simplify.angle","Limite angular",0,180,7,"°",repaint);check("vector.simplify.show","Mostrar vértices",true);
                }else{
                    check("vector.vertices.handles","Mostrar alças",true);
                    auto* form=new QFormLayout;c->addLayout(form);auto* handleMode=new QComboBox;handleMode->setObjectName("vectorHandleMode");handleMode->addItems({"Suave","Normal","Angular"});
                    handleMode->setCurrentIndex(std::clamp(optionValues.value("vector.vertices.handleMode",0).toInt(),0,2));form->addRow("Tipo de alça",handleMode);
                    connect(handleMode,&QComboBox::currentIndexChanged,body,[=](int mode){optionValues["vector.vertices.handleMode"]=mode;repaint();});
                    link(c,"Comandos dos vértices","ellipsis",VertexCommandsPage);
                }
                repaint();finish(CommandsPage);
            }else if(page==VertexCommandsPage){
                header("Comandos dos vértices",VerticesPage);
                command(c,"Excluir vértices selecionados","trash-2");
            }else if(page==OrderPage||page==ReorderPage){
                header(page==OrderPage?"Ordem das formas":"Reordenar formas",page==OrderPage?StylePage:CommandsPage);
                if(page==OrderPage){command(c,"Trazer para frente","arrow-up");command(c,"Enviar para trás","arrow-down");link(c,"Reordenar formas","layers",ReorderPage);}
                else{auto* hint=label("A lista será preenchida pelas formas da camada vetorial quando o motor estiver integrado.","muted");hint->setWordWrap(true);c->addWidget(hint);auto* empty=new QListWidget;empty->setObjectName("vectorShapeOrder");empty->setMinimumHeight(90);empty->setDragDropMode(QAbstractItemView::InternalMove);c->addWidget(empty);}
            }
            c->addStretch();
            if(activePanel=="Vetor"&&optionWindow&&optionWindow->isVisible()){
                body->layout()->activate();detail->activate();l->activate();
                optionWindow->resize(optionWindow->width(),std::clamp(w->sizeHint().height()+52,240,std::max(240,canvas->height()-178)));placeEditorOverlays();
            }
        };
        connect(group,&QButtonGroup::idClicked,w,[=](int i){optionValues["vector.tool"]=i;updateBrushPreview();(*rebuild)(i==0?SelectPage:EraserPage);});
        (*rebuild)(group->checkedId()==1?EraserPage:SelectPage);showPanel("Vetor",w,470);
    }
    void addTextDraft(QPointF point){
        TextDraft draft;draft.id=nextTextId++;draft.center=point;draft.color=selectedColor();rememberColor(draft.color);
        draft.family=QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
        canvas->textDrafts.append(draft);canvas->selectedText=canvas->textDrafts.size()-1;canvas->update();
        closePanel();textPanel();
    }
    void textPanel(){
        if(panelToggle("Texto"))return;
        auto* w=block("panel");auto* l=col(w,8,8);
        auto* top=row(nullptr,0,5);auto* add=button("Adicionar texto","plus");add->setObjectName("addTextDraft");top->addWidget(add);
        auto* done=button("Concluir","check");done->setObjectName("textDone");top->addStretch();top->addWidget(done);l->addLayout(top);
        connectButton(add,[this]{addTextDraft(QPointF(0,0));});
        connectButton(done,[this]{
            if(auto* draft=canvas->activeText();draft&&draft->content.trimmed().isEmpty()){canvas->textDrafts.removeAt(canvas->selectedText);canvas->selectedText=canvas->textDrafts.size()-1;}
            canvas->selectedText=-1;canvas->update();closePanel();
        });
        if(!canvas->activeText()&&!canvas->textDrafts.isEmpty()){canvas->selectedText=canvas->textDrafts.size()-1;canvas->update();}
        if(!canvas->activeText()){
            auto* hint=label("Clique na tela para escolher a posição ou adicione um texto.","muted");hint->setWordWrap(true);l->addWidget(hint);
            l->addStretch();showPanel("Texto",w,430);return;
        }
        const QStringList names={"Texto","Tamanho","Estilo","Fundo","Espaçamento","Ordem","Excluir"};
        auto* tabs=new QButtonGroup(w);tabs->setObjectName("textTabs");tabs->setExclusive(true);auto* bar=row(nullptr,0,4);l->addLayout(bar);
        for(int i=0;i<names.size();++i){
            auto* b=tool(names[i],QStringList{"type","maximize","palette","square-dashed","sliders-horizontal","layers","eraser"}[i]);
            b->setObjectName("visualTile");b->setText(names[i]);b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);b->setIconSize({19,19});b->setMinimumHeight(43);
            b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);b->setCheckable(true);b->setChecked(i==0);tabs->addButton(b,i);bar->addWidget(b,1);
        }
        l->addWidget(divider());auto* host=block("panel");auto* detail=col(host,0,8);l->addWidget(host,1);
        auto rebuild=std::make_shared<std::function<void(int)>>();std::weak_ptr<std::function<void(int)>> weak=rebuild;
        *rebuild=[=](int page){
            replaceVisualBody(host);
            auto* body=block("panel");auto* c=col(body,0,7);detail->addWidget(body);auto* draft=canvas->activeText();if(!draft)return;
            if(page==0){
                auto* edit=new QTextEdit;edit->setObjectName("textContent");edit->setAcceptRichText(false);edit->setPlaceholderText("Digite seu texto");edit->setPlainText(draft->content);edit->setMinimumHeight(115);c->addWidget(edit);
                connect(edit,&QTextEdit::textChanged,body,[=]{if(auto* t=canvas->activeText()){t->content=edit->toPlainText();canvas->update();}});
                auto* form=new QFormLayout;c->addLayout(form);
                auto* font=new QFontComboBox; font->setObjectName("textFont");font->setCurrentFont(QFont(draft->family));form->addRow("Fonte",font);
                auto* importFont=button("Importar fonte","plus");form->addRow(QString(),importFont);
                connectButton(importFont,[this,font]{const auto path=QFileDialog::getOpenFileName(this,"Importar fonte",{}, "Fontes (*.ttf *.otf *.ttc)");if(path.isEmpty())return;int id=QFontDatabase::addApplicationFont(path);auto families=QFontDatabase::applicationFontFamilies(id);if(families.isEmpty()){notice("Fonte inválida.");return;}font->setCurrentFont(QFont(families.front()));});
                auto* style=new QComboBox;style->setObjectName("textFontStyle");form->addRow("Variação da fonte",style);
                auto fillStyles=[=](QString family,QString selected){
                    QSignalBlocker guard(style);style->clear();style->addItems(QFontDatabase::styles(family));if(style->count()==0)style->addItem("Regular");
                    int index=style->findText(selected);style->setCurrentIndex(index>=0?index:0);
                };
                fillStyles(draft->family,draft->fontStyle);draft->fontStyle=style->currentText();
                connect(font,&QFontComboBox::currentFontChanged,body,[=](const QFont& v){if(auto* t=canvas->activeText()){t->family=v.family();fillStyles(t->family,t->fontStyle);t->fontStyle=style->currentText();canvas->update();}});
                connect(style,&QComboBox::currentTextChanged,body,[=](QString value){if(auto* t=canvas->activeText()){t->fontStyle=value;canvas->update();}});
                auto* alignments=row(nullptr,0,4);c->addLayout(alignments);auto* group=new QButtonGroup(body);group->setExclusive(true);
                const QStringList labels={"Esquerda","Centro","Direita"};
                for(int i=0;i<labels.size();++i){auto* b=tool(labels[i],"list-filter");b->setText(labels[i]);b->setToolButtonStyle(Qt::ToolButtonTextOnly);b->setObjectName("visualTile");b->setCheckable(true);b->setChecked(i==draft->alignment);b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);group->addButton(b,i);alignments->addWidget(b,1);}
                connect(group,&QButtonGroup::idClicked,body,[=](int index){if(auto* t=canvas->activeText()){t->alignment=index;canvas->update();}});
                auto* vertical=new QCheckBox("Escrita vertical");vertical->setChecked(draft->vertical);c->addWidget(vertical);connect(vertical,&QCheckBox::toggled,body,[=](bool value){if(auto* t=canvas->activeText()){t->vertical=value;canvas->update();}});
            }else if(page>=1&&page<=4){
                auto slider=[&](QString title,int TextDraft::* field,int lo,int hi,QString suffix){
                    auto* line=row(nullptr,0,6);auto* heading=label(title);heading->setMinimumWidth(130);line->addWidget(heading);
                    auto* minus=tool("Diminuir "+title,"minus");minus->setObjectName("visualStep");minus->setFixedSize(24,27);line->addWidget(minus);
                    auto* value=new QSpinBox;value->setObjectName("visualValue");value->setAccessibleName(title);value->setRange(lo,hi);value->setSuffix(suffix);value->setButtonSymbols(QAbstractSpinBox::NoButtons);value->setAlignment(Qt::AlignCenter);value->setFixedWidth(72);value->setValue(draft->*field);line->addWidget(value);
                    auto* sl=new QSlider(Qt::Horizontal);sl->setObjectName("visualSlider");sl->setRange(lo,hi);sl->setValue(value->value());line->addWidget(sl,1);
                    auto* plus=tool("Aumentar "+title,"plus");plus->setObjectName("visualStep");plus->setFixedSize(24,27);line->addWidget(plus);c->addLayout(line);
                    connect(minus,&QToolButton::clicked,value,&QSpinBox::stepDown);connect(plus,&QToolButton::clicked,value,&QSpinBox::stepUp);connect(sl,&QSlider::valueChanged,value,&QSpinBox::setValue);connect(value,&QSpinBox::valueChanged,sl,&QSlider::setValue);
                    connect(value,&QSpinBox::valueChanged,body,[=](int n){if(auto* t=canvas->activeText()){t->*field=n;canvas->update();}});
                };
                auto color=[&](QString title,QColor TextDraft::* field){
                    auto* line=row(nullptr,0,6);line->addWidget(label(title),1);auto* b=button("");b->setFixedWidth(96);line->addWidget(b);c->addLayout(line);
                    auto refresh=[=]{if(auto* t=canvas->activeText()){const QColor v=t->*field;b->setText(v.name());b->setStyleSheet(QString("background:%1;color:%2;").arg(v.name(),v.lightness()>145?"#172336":"white"));}};
                    refresh();connectButton(b,[=]{if(auto* t=canvas->activeText()){const QColor chosen=QColorDialog::getColor(t->*field,this,title,field==&TextDraft::background?QColorDialog::ColorDialogOptions{}:QColorDialog::ColorDialogOptions(QColorDialog::ShowAlphaChannel));if(chosen.isValid()){t->*field=chosen;refresh();canvas->update();}}});
                };
                if(page==1)slider("Tamanho",&TextDraft::size,1,1000," px");
                else if(page==2){color("Cor do texto",&TextDraft::color);color("Cor do contorno",&TextDraft::outline);slider("Espessura do contorno",&TextDraft::outlineWidth,0,100," px");}
                else if(page==3){color("Cor de fundo",&TextDraft::background);slider("Opacidade do fundo",&TextDraft::backgroundOpacity,0,100,"%");slider("Margem horizontal",&TextDraft::marginX,0,200,"%");slider("Margem vertical",&TextDraft::marginY,0,200,"%");}
                else{slider("Espaçamento",&TextDraft::letterSpacing,-90,200,"%");slider("Entrelinhas",&TextDraft::rowSpacing,-75,300,"%");}
            }else if(page==5){
                auto* list=new TextOrderList;list->setObjectName("textOrder");list->setDragDropMode(QAbstractItemView::InternalMove);list->setDefaultDropAction(Qt::MoveAction);list->setMinimumHeight(122);c->addWidget(list);
                for(int i=int(canvas->textDrafts.size())-1;i>=0;--i){const auto& t=canvas->textDrafts[i];auto* item=new QListWidgetItem(t.content.trimmed().isEmpty()?"Texto vazio":t.content.simplified().left(70),list);item->setData(Qt::UserRole,t.id);if(i==canvas->selectedText)list->setCurrentItem(item);}
                auto selectId=[=](int id){for(int i=0;i<canvas->textDrafts.size();++i)if(canvas->textDrafts[i].id==id){canvas->selectedText=i;canvas->update();break;}};
                connect(list,&QListWidget::currentItemChanged,body,[=](QListWidgetItem* item){if(item)selectId(item->data(Qt::UserRole).toInt());});
                list->reordered=[=]{
                    QVector<TextDraft> order;const int selected=canvas->activeText()?canvas->activeText()->id:0;
                    for(int i=list->count()-1;i>=0;--i){const int id=list->item(i)->data(Qt::UserRole).toInt();for(const auto& t:canvas->textDrafts)if(t.id==id){order.append(t);break;}}
                    if(order.size()==canvas->textDrafts.size()){canvas->textDrafts=order;selectId(selected);}
                };
                auto* actions=row(nullptr,0,4);c->addLayout(actions);
                for(int direction:{1,-1}){
                    auto* b=button(direction==1?"Trazer para frente":"Enviar para trás");b->setIcon(panelIcon(direction==1?"arrow-up":"arrow-down"));actions->addWidget(b,1);
                    connectButton(b,[=]{
                        const int old=canvas->selectedText,target=old+direction;if(old<0||target<0||target>=canvas->textDrafts.size())return;
                        canvas->textDrafts.swapItemsAt(old,target);canvas->selectedText=target;canvas->update();if(auto fn=weak.lock())(*fn)(5);
                    });
                }
            }else{
                auto* del=button("Excluir texto selecionado");del->setIcon(panelIcon("trash-2"));c->addWidget(del);
                connectButton(del,[this]{if(canvas->activeText()){canvas->textDrafts.removeAt(canvas->selectedText);canvas->selectedText=canvas->textDrafts.size()-1;canvas->update();}closePanel();textPanel();});
            }
            c->addStretch();
            if(activePanel=="Texto"&&optionWindow&&optionWindow->isVisible()){
                body->layout()->activate();detail->activate();l->activate();
                optionWindow->resize(optionWindow->width(),std::clamp(w->sizeHint().height()+52,240,std::max(240,canvas->height()-178)));placeEditorOverlays();
            }
        };
        connect(tabs,&QButtonGroup::idClicked,w,[=](int i){(*rebuild)(i);});
        (*rebuild)(0);showPanel("Texto",w,570);
    }
    void addFrameDraft(){
        const qreal mx=std::min(optionValues.value("frames.marginx",30).toDouble(),std::max(0.0,document.width/2.0-1));
        const qreal my=std::min(optionValues.value("frames.marginy",30).toDouble(),std::max(0.0,document.height/2.0-1));
        const QRectF rect(-document.width/2.0+mx,-document.height/2.0+my,document.width-2*mx,document.height-2*my);
        FrameDraft frame;frame.vertices<<rect.topLeft()<<rect.topRight()<<rect.bottomRight()<<rect.bottomLeft();
        frame.thickness=optionValues.value("frames.stroke",4).toInt();frame.border=optionValues.value("frames.border",QColor(Qt::black)).value<QColor>();
        canvas->frameDrafts.append(frame);canvas->frameSelected.clear();optionValues["frames.mode"]=1;canvas->frameMode=1;
        canvas->update();closePanel();rebuildToolContext();framesPanel();
    }
    void framesPanel(){
        if(panelToggle("Divisor de quadros"))return;
        auto* w=block("panel");auto* l=col(w,9,8);
        auto* group=new QButtonGroup(w);group->setObjectName("frameModes");group->setExclusive(true);
        auto* modes=row(nullptr,0,5);l->addLayout(modes);
        const QStringList names={"Adicionar quadro","Dividir","Selecionar"};
        for(int i=0;i<names.size();++i){
            auto* b=new QPushButton(names[i]);b->setCheckable(true);b->setObjectName("frameMode");b->setMinimumHeight(34);group->addButton(b,i);modes->addWidget(b,1);
        }
        const int mode=std::clamp(optionValues.value("frames.mode",0).toInt(),0,2);
        group->button(mode)->setChecked(true);canvas->frameMode=mode;
        canvas->frameGapX=optionValues.value("frames.gapx",20).toInt();canvas->frameGapY=optionValues.value("frames.gapy",40).toInt();
        connect(group,&QButtonGroup::idClicked,w,[this](int next){optionValues["frames.mode"]=next;canvas->frameMode=next;canvas->update();closePanel();rebuildToolContext();framesPanel();});
        l->addWidget(divider());
        if(mode==0){
            auto* sample=new QLabel;sample->setFixedSize(100,132);sample->setAlignment(Qt::AlignCenter);
            auto* body=row(nullptr,0,12);body->addWidget(sample,0,Qt::AlignTop);auto* settings=block("panel");auto* form=col(settings,0,7);body->addWidget(settings,1);l->addLayout(body);
            auto repaint=[=]{
                QPixmap pm(96,128);pm.fill(Qt::white);QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
                const qreal mx=std::clamp(optionValues.value("frames.marginx",30).toDouble()/std::max(1,document.width)*96,2.0,46.0),my=std::clamp(optionValues.value("frames.marginy",30).toDouble()/std::max(1,document.height)*128,2.0,62.0);
                const int stroke=optionValues.value("frames.stroke",4).toInt();const auto color=optionValues.value("frames.border",QColor(Qt::black)).value<QColor>();
                p.setPen(stroke?QPen(color,std::clamp(stroke/3.0,.6,8.0)):QPen(Qt::NoPen));p.setBrush(Qt::NoBrush);p.drawRect(QRectF(mx,my,96-2*mx,128-2*my));sample->setPixmap(pm);
                const qreal dx=std::clamp(optionValues.value("frames.marginx",30).toDouble(),0.0,std::max(0.0,document.width/2.0-1)),dy=std::clamp(optionValues.value("frames.marginy",30).toDouble(),0.0,std::max(0.0,document.height/2.0-1));
                const auto bounds=canvas->artworkRect().adjusted(dx,dy,-dx,-dy);auto& f=canvas->frameCreationPreview;f.vertices.clear();f.vertices<<bounds.topLeft()<<bounds.topRight()<<bounds.bottomRight()<<bounds.bottomLeft();f.thickness=stroke;f.border=color;canvas->frameCreationPreviewActive=true;canvas->update();
            };
            visualSlider(form,"frames.marginx","Margem horizontal",0,std::min(1000,std::max(0,(document.width-2)/2)),30," px",repaint);
            visualSlider(form,"frames.marginy","Margem vertical",0,std::min(1000,std::max(0,(document.height-2)/2)),30," px",repaint);
            visualSlider(form,"frames.stroke","Espessura da borda",0,100,4," px",repaint);
            auto* f=new QFormLayout;form->addLayout(f);colorField(f,"frames.border","Cor da borda",Qt::black,repaint);repaint();
            auto* add=button("Adicionar quadro","plus",true);add->setObjectName("addFrameDraft");l->addWidget(add);connectButton(add,[this]{addFrameDraft();});
        }else if(mode==1){
            auto sync=[this]{canvas->frameGapX=optionValues.value("frames.gapx",20).toInt();canvas->frameGapY=optionValues.value("frames.gapy",40).toInt();canvas->update();};
            visualSlider(l,"frames.gapx","Intervalo horizontal",0,1000,20," px",sync);
            visualSlider(l,"frames.gapy","Intervalo vertical",0,1000,40," px",sync);
            auto* hint=label("Arraste de uma borda à outra para dividir o quadro, inclusive na diagonal.","muted");hint->setWordWrap(true);l->addWidget(hint);
        }else{
            auto* hint=label(canvas->frameSelected.isEmpty()?"Toque em um quadro ou arraste na diagonal para selecionar vários.":QString("%1 quadro(s) selecionado(s). Arraste os vértices para deformar.").arg(canvas->frameSelected.size()),"muted");
            hint->setWordWrap(true);l->addWidget(hint);
            l->addWidget(label("Atributos do quadro","section"));
            auto* attributes=block("panel");auto* form=col(attributes,0,7);l->addWidget(attributes);
            if(!canvas->frameSelected.isEmpty()){
                const auto& frame=canvas->frameDrafts[*canvas->frameSelected.constBegin()];
                optionValues["frames.edit.stroke"]=frame.thickness;optionValues["frames.edit.border"]=frame.border;optionValues["frames.edit.fill"]=frame.fill;optionValues["frames.edit.alpha"]=frame.fillOpacity;
            }
            auto edit=[this](const QString& key){
                for(int i:canvas->frameSelected){auto& f=canvas->frameDrafts[i];
                    if(key=="stroke")f.thickness=optionValues["frames.edit.stroke"].toInt();
                    else if(key=="border")f.border=optionValues["frames.edit.border"].value<QColor>();
                    else if(key=="fill")f.fill=optionValues["frames.edit.fill"].value<QColor>();
                    else if(key=="alpha")f.fillOpacity=optionValues["frames.edit.alpha"].toInt();
                }canvas->update();
            };
            visualSlider(form,"frames.edit.stroke","Espessura da borda",0,100,4," px",[=]{edit("stroke");});
            auto* f=new QFormLayout;form->addLayout(f);
            colorField(f,"frames.edit.border","Cor da borda",Qt::black,[=]{edit("border");});
            colorField(f,"frames.edit.fill","Cor de preenchimento",Qt::white,[=]{edit("fill");});
            visualSlider(form,"frames.edit.alpha","Opacidade do preenchimento",0,100,0,"%",[=]{edit("alpha");});
            attributes->setEnabled(!canvas->frameSelected.isEmpty());
            auto* del=button("Excluir selecionados");del->setIcon(panelIcon("trash-2"));del->setObjectName("deleteFrameDraft");del->setEnabled(!canvas->frameSelected.isEmpty());l->addWidget(del);
            connectButton(del,[this]{for(int i=int(canvas->frameDrafts.size())-1;i>=0;--i)if(canvas->frameSelected.contains(i))canvas->frameDrafts.removeAt(i);canvas->frameSelected.clear();if(canvas->frameDrafts.isEmpty()){optionValues["frames.mode"]=0;canvas->frameMode=0;}canvas->update();closePanel();framesPanel();});
        }
        auto* done=button("Concluir","check");done->setObjectName("frameDone");l->addWidget(done,0,Qt::AlignRight);connectButton(done,[this]{canvas->frameSelected.clear();canvas->update();closePanel();});
        showPanel("Divisor de quadros",w,510);canvas->update();
    }
    // Operations below affect the editable session preview; the final raster engine
    // will supply multilayer resampling, clipping and document-wide undo.
    bool applyCanvasGeometry(int nw,int nh,const QTransform& mapping,int interpolation=-1){
        if(nw<1||nh<1||nw>16384||nh>16384)return false;
        if(animations.contains(currentArtwork)&&(nw!=document.width||nh!=document.height)){notice("A resolução de uma animação é definida na criação; todos os quadros devem manter a mesma dimensão.");return false;}
        if(nw==document.width&&nh==document.height&&mapping.isIdentity())return true;
        const QPointF ux(mapping.m11(),mapping.m12()),uy(mapping.m21(),mapping.m22());
        const double sx=std::hypot(ux.x(),ux.y()),sy=std::hypot(uy.x(),uy.y());
        const bool similarity=std::abs(sx-sy)<1e-8&&std::abs(QPointF::dotProduct(ux,uy))<1e-8;
        for(const auto& material:canvas->materialLayers)if(material.repeat&&material.mode==0&&!similarity){notice("Redimensionamento não uniforme de textura repetida exige o motor de pintura.");return false;}
        QMap<int,QImage> resized;
        const qint64 bytesPerRaster=qint64(nw)*nh*4;
        int rasterCount=canvas->rasterLayers.size()+(canvas->sourceImage.isNull()?0:1);
        if(rasterCount&&(qint64(nw)*nh>64000000||bytesPerRaster*rasterCount>512ll*1024*1024)){notice("A operação excede o limite de memória raster.");return false;}
        for(const auto& layer:document.layers){
            const auto source=canvas->rasterImage(layer.id);if(source.isNull())continue;QImage result;
            if(interpolation>=0){
                const bool shrink=nw<source.width()||nh<source.height();
                if(interpolation==2){
                    result=emptySelectionMask(QSize(nw,nh));if(result.isNull())return false;
                    QPainter painter(&result);painter.setRenderHint(QPainter::SmoothPixmapTransform,true);painter.drawImage(QRectF(0,0,nw,nh),source);
                }else{
                    const auto mode=interpolation==0||!shrink?Qt::FastTransformation:Qt::SmoothTransformation;
                    result=source.scaled(nw,nh,Qt::IgnoreAspectRatio,mode);
                }
            }else{
                result=emptySelectionMask(QSize(nw,nh));if(result.isNull())return false;
                QPainter painter(&result);painter.translate(nw/2.0,nh/2.0);painter.setWorldTransform(mapping,true);painter.setRenderHint(QPainter::SmoothPixmapTransform,true);painter.drawImage(canvas->artworkRect(),source);
            }
            if(result.isNull())return false;resized.insert(layer.id,result);
        }
        const QTransform linear(mapping.m11(),mapping.m12(),mapping.m21(),mapping.m22(),0,0);
        const double scale=std::sqrt(std::abs(linear.determinant()));
        for(auto& frame:canvas->frameDrafts){frame.vertices=mapping.map(frame.vertices);frame.thickness=std::clamp(qRound(frame.thickness*scale),0,16384);}
        for(auto& text:canvas->textDrafts){text.center=mapping.map(text.center);text.canvasAffine=text.canvasAffine*linear;}
        for(auto& mat:canvas->materialLayers){
            if(mat.mode==0&&similarity){
                auto axis=linear.map(QPointF(std::cos(qDegreesToRadians(mat.angle)),std::sin(qDegreesToRadians(mat.angle))));
                mat.center=mapping.map(mat.center);mat.scale*=sx;
                if(linear.determinant()<0){mat.image=mat.image.mirrored(true,false);axis=-axis;}
                mat.angle=qRadiansToDegrees(std::atan2(axis.y(),axis.x()));
            }else{
                if(mat.mode==0){mat.mode=1;mat.resetPoints();}
                mat.center=mapping.map(mat.center);for(auto& point:mat.points)point=mapping.map(point);
            }
        }
        canvas->sourceImage=resized.take(canvas->previewLayerId);canvas->rasterLayers=std::move(resized);canvas->refreshColorPreview();
        if(currentArtwork>0){
            auto& item=gallery.get(currentArtwork);item.width=nw;item.height=nh;
            importedImages[currentArtwork]=canvas->sourceImage;rastersByArt[currentArtwork]=canvas->rasterLayers;
        }
        QImage transformedMask;
        if(!canvas->selectionMask.isNull()){
            const double factor=std::min(1.0,2048.0/std::max(nw,nh));const QSize size(std::max(1,qRound(nw*factor)),std::max(1,qRound(nh*factor)));
            transformedMask=emptySelectionMask(size);QPainter painter(&transformedMask);painter.scale(double(size.width())/nw,double(size.height())/nh);painter.translate(nw/2.0,nh/2.0);painter.setWorldTransform(mapping,true);
            painter.drawImage(canvas->artworkRect(),canvas->selectionMask);painter.end();
        }
        document.width=nw;document.height=nh;canvas->setSelection(transformedMask);
        canvas->frameSelected.clear();canvas->selectedText=-1;canvas->trimActive=false;canvas->trimDrag=-1;canvas->trimChanged={};
        canvas->reset();updateLayers();return true;
    }
    bool applyCanvasQuick(int op){
        QTransform t;int nw=document.width,nh=document.height;
        if(op==3||op==6){t.rotate(op==3?-90:90);std::swap(nw,nh);}
        else if(op==4)t.scale(-1,1);else if(op==7)t.scale(1,-1);else return false;
        return applyCanvasGeometry(nw,nh,t);
    }
    void canvasOperationPanel(int op){
        if(canvas->trimActive)closePanel();
        if(op==3||op==4||op==6||op==7){if(applyCanvasQuick(op)){closePanel();canvasPanel();}return;}
        auto* w=block("panel");auto* l=col(w,9,8);
        const QStringList names={"Tamanho da tela","Redimensionar","Recortar","Girar à esquerda","Espelhar horizontal","Modo de cor","Girar à direita","Espelhar vertical"};
        auto* back=button("Voltar","chevron-left");connectButton(back,[this]{closePanel();canvasPanel();});auto* title=row(nullptr,0,8);title->addWidget(back);title->addWidget(label(names.value(op),"heading"),1);l->addLayout(title);
        auto* form=new QFormLayout;l->addLayout(form);
        auto* sizeInfo=label(dimensions(document.width,document.height),"muted");l->addWidget(sizeInfo,0,Qt::AlignCenter);
        auto* actions=row(nullptr,0,6);auto* cancel=button("Cancelar");auto* apply=button("Aplicar","check",true);apply->setObjectName("canvasApply");actions->addStretch();actions->addWidget(cancel);actions->addWidget(apply);
        connectButton(cancel,[this]{closePanel();canvasPanel();});
        auto intField=[&](QString caption,QString name,int lo,int hi,int value,QString unit=" px"){
            auto* box=new QSpinBox;box->setObjectName(name);box->setRange(lo,hi);box->setValue(value);box->setSuffix(unit);form->addRow(caption,box);return box;
        };
        if(op==0||op==1){
            const int oldW=document.width,oldH=document.height;const double ratio=double(oldW)/oldH;
            auto* keep=new QCheckBox("Manter proporção");keep->setChecked(true);form->addRow(keep);
            auto* width=intField("Largura","canvasWidth",1,16384,oldW);
            auto* height=intField("Altura","canvasHeight",1,16384,oldH);
            auto sync=[=]{sizeInfo->setText(dimensions(width->value(),height->value()));};
            connect(width,&QSpinBox::valueChanged,w,[=](int v){if(keep->isChecked()){QSignalBlocker guard(height);height->setValue(qRound(v/ratio));}sync();});
            connect(height,&QSpinBox::valueChanged,w,[=](int v){if(keep->isChecked()){QSignalBlocker guard(width);width->setValue(qRound(v*ratio));}sync();});
            if(op==0){
                l->addWidget(label("Origem","section"));auto* grid=new QGridLayout;grid->setSpacing(3);auto* anchors=new QButtonGroup(w);anchors->setExclusive(true);
                const QStringList labels={"Superior esquerda","Superior central","Superior direita","Centro esquerda","Centro","Centro direita","Inferior esquerda","Inferior central","Inferior direita"};
                const QStringList arrows={"↖","↑","↗","←","●","→","↙","↓","↘"};
                for(int i=0;i<9;++i){auto* b=new QToolButton;b->setText(arrows[i]);b->setToolTip(labels[i]);b->setAccessibleName(labels[i]);b->setObjectName("anchorButton");b->setCheckable(true);b->setChecked(i==4);b->setFixedSize(48,35);anchors->addButton(b,i);grid->addWidget(b,i/3,i%3);}
                auto* anchorHost=block("panel");anchorHost->setLayout(grid);l->addWidget(anchorHost,0,Qt::AlignCenter);
                connectButton(apply,[=]{const int nw=width->value(),nh=height->value(),id=anchors->checkedId();QTransform t;t.translate((nw-oldW)*(id%3-1)/2.0,(nh-oldH)*(id/3-1)/2.0);if(applyCanvasGeometry(nw,nh,t)){closePanel();canvasPanel();}});
            }else{
                auto* interp=new QComboBox;interp->setObjectName("canvasInterpolation");interp->addItems({"Vizinho mais próximo (pixel)","Média de cores (pixel)","Bilinear"});interp->setCurrentIndex(2);form->addRow("Interpolação",interp);
                auto* print=new QCheckBox("Opções de impressão");l->addWidget(print);
                auto* printing=block("panel");auto* printForm=new QFormLayout(printing);printing->hide();l->addWidget(printing);
                auto* dpi=new QSpinBox;dpi->setRange(1,1200);dpi->setSuffix(" dpi");dpi->setValue(canvasDpi.value(currentArtwork,300));printForm->addRow("Resolução",dpi);
                auto* mmW=new QDoubleSpinBox;auto* mmH=new QDoubleSpinBox;
                for(auto* v:{mmW,mmH}){v->setDecimals(2);v->setRange(.01,500000);v->setSuffix(" mm");}
                printForm->addRow("Largura",mmW);printForm->addRow("Altura",mmH);
                auto syncMm=[=]{QSignalBlocker a(mmW),b(mmH);mmW->setValue(width->value()*25.4/dpi->value());mmH->setValue(height->value()*25.4/dpi->value());};syncMm();
                connect(print,&QCheckBox::toggled,printing,&QWidget::setVisible);
                connect(width,&QSpinBox::valueChanged,w,[=]{syncMm();});connect(height,&QSpinBox::valueChanged,w,[=]{syncMm();});
                connect(mmW,&QDoubleSpinBox::valueChanged,w,[=](double v){width->setValue(qRound(v*dpi->value()/25.4));syncMm();});
                connect(mmH,&QDoubleSpinBox::valueChanged,w,[=](double v){height->setValue(qRound(v*dpi->value()/25.4));syncMm();});
                connect(dpi,&QSpinBox::valueChanged,w,[=](int v){const double x=mmW->value(),y=mmH->value();{QSignalBlocker a(width),b(height);width->setValue(qRound(x*v/25.4));height->setValue(qRound(y*v/25.4));}sync();syncMm();});
                connectButton(apply,[=]{const int nw=width->value(),nh=height->value();QTransform t;t.scale(double(nw)/oldW,double(nh)/oldH);if(applyCanvasGeometry(nw,nh,t,interp->currentIndex())){canvasDpi[currentArtwork]=dpi->value();closePanel();canvasPanel();}});
            }
        }else if(op==2){
            const int ow=document.width,oh=document.height;
            auto* x=intField("Posição X","trimX",-16384,16384,0);
            auto* y=intField("Posição Y","trimY",-16384,16384,0);
            auto* width=intField("Largura","trimWidth",1,16384,ow);
            auto* height=intField("Altura","trimHeight",1,16384,oh);
            auto* degrees=new QDoubleSpinBox;degrees->setObjectName("trimAngle");degrees->setRange(-180,180);degrees->setDecimals(1);degrees->setSuffix("°");form->addRow("Ângulo",degrees);
            auto sync=[=]{canvas->trimRect=QRectF(x->value()-ow/2.0,y->value()-oh/2.0,width->value(),height->value());canvas->trimAngle=degrees->value();sizeInfo->setText(dimensions(width->value(),height->value()));canvas->update();};
            for(auto* b:{x,y,width,height})connect(b,&QSpinBox::valueChanged,w,[=]{sync();});
            connect(degrees,&QDoubleSpinBox::valueChanged,w,[=]{sync();});
            auto* hint=label("Arraste a área ou seus cantos. O recorte também pode ultrapassar as bordas.","muted");hint->setWordWrap(true);l->addWidget(hint);
            canvas->trimActive=true;canvas->trimDrag=-1;sync();
            canvas->trimChanged=[=]{const auto r=canvas->trimRect;QSignalBlocker a(x),b(y),c(width),d(height);x->setValue(qRound(r.left()+ow/2.0));y->setValue(qRound(r.top()+oh/2.0));width->setValue(qRound(r.width()));height->setValue(qRound(r.height()));sync();};
            connectButton(apply,[=]{const QRectF r=canvas->trimRect;QTransform t;t.rotate(-canvas->trimAngle);t.translate(-r.center().x(),-r.center().y());if(applyCanvasGeometry(width->value(),height->value(),t)){closePanel();canvasPanel();}});
        }else if(op==5){
            auto* modes=new QButtonGroup(w);modes->setExclusive(true);const QStringList colors={"Colorido","Escala de cinza","Preto e branco"};
            for(int i=0;i<colors.size();++i){auto* b=new QRadioButton(colors[i]);b->setChecked(i==canvas->colorMode);modes->addButton(b,i);form->addRow(b);}
            connectButton(apply,[=]{canvas->colorMode=std::clamp(modes->checkedId(),0,2);canvasColorModes[currentArtwork]=canvas->colorMode;canvas->refreshColorPreview();canvas->update();closePanel();canvasPanel();});
        }
        l->addLayout(actions);showPanel("Tela",w,390);
    }
    void canvasPanel(){
        if(panelToggle("Tela"))return;auto* w=block("panel");auto* l=col(w,9,8);
        tiles(l,"canvas.operation",{"Tamanho da tela","Recortar","Redimensionar","Modo de cor","Girar à esquerda","Girar à direita","Espelhar horizontal","Espelhar vertical"},"canvas",2,0,[this](int i){static const int ops[]={0,2,1,5,3,6,4,7};canvasOperationPanel(ops[i]);},{0,2,1,5,3,6,4,7});
        l->addWidget(label(dimensions(document.width,document.height),"muted"),0,Qt::AlignCenter);
        showPanel("Tela",w,375);
    }
    void updateEyedropperSwatch(){
        if(activePanel!="Conta-gotas"||!optionWindow)return;
        if(auto* swatch=optionWindow->findChild<QLabel*>("eyedropperSample")){
            QPixmap pm(44,36);pm.fill(Qt::transparent);QPainter p(&pm);
            for(int y=0;y<36;y+=6)for(int x=0;x<44;x+=6)p.fillRect(x,y,6,6,(x/6+y/6)%2?QColor("#bfc8d1"):Qt::white);
            p.fillRect(pm.rect(),selectedColor());swatch->setPixmap(pm);
        }
        if(auto* value=optionWindow->findChild<QLabel*>("eyedropperHex"))value->setText(currentColor.name(QColor::HexRgb).toUpper());
    }
    void applyEyedropperSample(QColor color,int layer,QPointF local,bool layerOnly){
        if(!layerOnly&&color.isValid()&&color.alpha()>0){previousColor=selectedColor();chooseColor(color);}
        if(!contentsLayerSelection||layer<=0||!eyedropperLayerTarget)return;
        for(const auto& entry:document.layers)if(entry.id==layer){
            eyedropperTargetId=layer;eyedropperLayerTarget->setText(QString::fromStdWString(entry.name));eyedropperLayerTarget->setToolTip("Selecionar camada com conteúdo");eyedropperLayerTarget->adjustSize();
            const int x=std::clamp(qRound(local.x())+12,4,std::max(4,canvas->width()-eyedropperLayerTarget->width()-4));
            const int y=std::clamp(qRound(local.y())+17,4,std::max(4,canvas->height()-eyedropperLayerTarget->height()-112));
            eyedropperLayerTarget->move(x,y);eyedropperLayerTarget->raise();eyedropperLayerTarget->show();break;
        }
    }
    void eyedropperPanel(){
        if(panelToggle("Conta-gotas"))return;
        auto* w=block("panel");auto* l=col(w,10,9);
        l->addWidget(label("Capturar de","section"));
        auto* modes=new QButtonGroup(w);modes->setObjectName("eyedropperSources");modes->setExclusive(true);
        auto* h=row(nullptr,0,5);
        for(int i=0;i<2;++i){auto* b=button(i==0?"Tela":"Camada atual");b->setObjectName("eyedropperSource");b->setCheckable(true);b->setChecked(i==optionValues.value("eyedropper.source",0).toInt());b->setMinimumHeight(35);modes->addButton(b,i);h->addWidget(b,1);}
        l->addLayout(h);canvas->eyedropperCurrentLayer=modes->checkedId()==1;
        connect(modes,&QButtonGroup::idClicked,w,[this](int i){optionValues["eyedropper.source"]=i;canvas->eyedropperCurrentLayer=i==1;});
        auto* sample=row(nullptr,0,10);auto* thumb=label("");thumb->setObjectName("eyedropperSample");thumb->setFixedSize(44,36);sample->addWidget(thumb);
        auto* value=label("");value->setObjectName("eyedropperHex");sample->addWidget(value,1);l->addLayout(sample);
        auto* hint=label("Toque ou arraste sobre a tela para capturar uma cor.","muted");hint->setWordWrap(true);l->addWidget(hint);
        auto* done=button("Concluir","check");l->addWidget(done,0,Qt::AlignRight);connectButton(done,[this]{closePanel();selectTool(lastQuickTool);});
        showPanel("Conta-gotas",w,330);updateEyedropperSwatch();
    }
    void buildEffectControls(QVBoxLayout* body,const QString& k,const QString& n){
        auto slider=[&](QString id,QString title,int lo,int hi,int initial,QString unit){visualSlider(body,k+id,title,lo,hi,initial,unit);};
        auto* form=new QFormLayout;body->addLayout(form);
        if(n=="Curvas de tom"){choice(form,k+"channel","Canal",{"RGB","Vermelho","Verde","Azul"});auto* graph=new CurveEditor;graph->setPoints(optionValues.value(k+"points",CurveEditor::linear()).toList());graph->changed=[this,k](QVariantList v){optionValues[k+"points"]=v;};body->addWidget(graph);return;}
        else if(n=="Equilíbrio de cores"){
            slider("red","Ciano / vermelho",-100,100,0,"%");
            slider("green","Magenta / verde",-100,100,0,"%");
            slider("blue","Amarelo / azul",-100,100,0,"%");
            choice(form,k+"range","Faixa",{"Sombras","Meios-tons","Luzes"});
        }
        else if(n=="Extrair linhas"){
            slider("threshold","Limiar",0,255,128,"");
            slider("strength","Intensidade",0,100,50,"%");
            slider("width","Espessura",1,100,3," px");
        }
        else if(n=="Detectar contorno manuscrito"){
            slider("threshold","Limiar",0,255,128,"");
            slider("width","Espessura",1,100,3," px");
            slider("softness","Suavidade",0,100,50,"%");
        }
        else if(n=="Detectar bordas"){
            slider("threshold","Limiar",0,255,128,"");
            slider("width","Espessura",1,100,3," px");
            slider("softness","Suavidade",0,100,50,"%");
        }
        else if(n=="Alterar cor do desenho"){
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Monocromático"){
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Escala de cinza"){
            slider("strength","Intensidade",0,100,50,"%");
        }
        else if(n=="Preto e branco"){
            slider("threshold","Limiar",0,255,128,"");
            choice(form,k+"method","Método",{"Limiar","Difusão de erro"});
        }
        else if(n=="Posterizar"){
            slider("levels","Níveis",2,32,5,"");
        }
        else if(n=="Inverter cores"){
            choice(form,k+"channel","Canal",{"RGB","Vermelho","Verde","Azul"});
        }
        else if(n=="Mapa de degradê"){
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Sombras");
            colorField(form,k+"color1","Luzes");
        }
        else if(n=="Níveis"){
            slider("black","Entrada preta",0,254,0,"");
            slider("white","Entrada branca",1,255,255,"");
            slider("gamma","Gama × 100",10,300,100,"");
            slider("outBlack","Saída preta",0,255,0,"");
            slider("outWhite","Saída branca",0,255,255,"");
        }
        else if(n=="Substituir cor"){
            slider("tolerance","Tolerância",0,100,50,"%");
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Cor original");
            colorField(form,k+"color1","Nova cor");
        }
        else if(n=="Zoom"){
            slider("radius","Raio",1,200,8," px");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
        }
        else if(n=="Movimento"){
            slider("distance","Distância",0,300,12," px");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Rotação"){
            slider("angle","Ângulo",-180,180,0,"°");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
        }
        else if(n=="Lente"){
            slider("radius","Raio",1,200,8," px");
            slider("softness","Suavidade",0,100,50,"%");
            choice(form,k+"shape","Forma",{"Circular","Hexagonal","Octogonal"});
        }
        else if(n=="Nitidez"){
            slider("radius","Raio",1,200,8," px");
            slider("strength","Intensidade",0,100,50,"%");
        }
        else if(n=="Vidro fosco"){
            slider("size","Tamanho",1,200,20," px");
            slider("strength","Intensidade",0,100,50,"%");
        }
        else if(n=="Contorno duplo"){
            slider("width","Espessura",1,100,3," px");
            slider("outerWidth","Espessura externa",1,100,5," px");
            colorField(form,k+"color0","Cor interna");
            colorField(form,k+"color1","Cor externa");
        }
        else if(n=="Vitral"){
            slider("size","Tamanho",1,200,20," px");
            slider("width","Espessura",1,100,3," px");
            colorField(form,k+"color0","Cor das bordas");
        }
        else if(n=="Borda molhada"){
            slider("width","Espessura",1,100,3," px");
            slider("strength","Intensidade",0,100,50,"%");
            slider("alpha","Opacidade",0,100,100,"%");
        }
        else if(n=="Brilho interno"){
            slider("radius","Raio",1,200,8," px");
            slider("strength","Intensidade",0,100,50,"%");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Brilho externo"){
            slider("radius","Raio",1,200,8," px");
            slider("strength","Intensidade",0,100,50,"%");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Chanfro interno"){
            slider("width","Espessura",1,100,3," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Luz");
            colorField(form,k+"color1","Sombra");
        }
        else if(n=="Chanfro externo"){
            slider("width","Espessura",1,100,3," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Luz");
            colorField(form,k+"color1","Sombra");
        }
        else if(n=="Relevo"){
            slider("width","Espessura",1,100,3," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Luz");
            colorField(form,k+"color1","Sombra");
        }
        else if(n=="Alto-relevo"){
            slider("width","Espessura",1,100,3," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Luz");
            colorField(form,k+"color1","Sombra");
        }
        else if(n=="Alto-relevo HQ"){
            slider("width","Espessura",1,100,3," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("strength","Intensidade",0,100,50,"%");
            colorField(form,k+"color0","Luz");
            colorField(form,k+"color1","Sombra");
        }
        else if(n=="Gota"){
            slider("radius","Raio",1,200,8," px");
            slider("distance","Distância",0,300,12," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("alpha","Opacidade",0,100,100,"%");
        }
        else if(n=="Contorno externo"){
            slider("width","Espessura",1,100,3," px");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Cetim"){
            slider("distance","Distância",0,300,12," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("radius","Raio",1,200,8," px");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Extrusão"){
            slider("distance","Distância",0,300,12," px");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Raios de luz"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("density","Densidade",0,100,50,"%");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Degradê linear"){
            slider("angle","Ângulo",-180,180,0,"°");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Início");
            colorField(form,k+"color1","Fim");
        }
        else if(n=="Degradê circular"){
            slider("scale","Escala",1,200,100,"%");
            slider("alpha","Opacidade",0,100,100,"%");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
            colorField(form,k+"color0","Início");
            colorField(form,k+"color1","Fim");
        }
        else if(n=="Degradê radial"){
            slider("scale","Escala",1,200,100,"%");
            slider("alpha","Opacidade",0,100,100,"%");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
            colorField(form,k+"color0","Início");
            colorField(form,k+"color1","Fim");
        }
        else if(n=="Linhas radiais"){
            slider("density","Densidade",0,100,50,"%");
            slider("width","Espessura",1,100,3," px");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Linhas de velocidade"){
            slider("density","Densidade",0,100,50,"%");
            slider("width","Espessura",1,100,3," px");
            slider("angle","Ângulo",-180,180,0,"°");
            colorField(form,k+"color0","Cor");
        }
        else if(n=="Nuvens"){
            slider("scale","Escala",1,200,100,"%");
            slider("density","Densidade",0,100,50,"%");
            slider("alpha","Opacidade",0,100,100,"%");
            colorField(form,k+"color0","Cor clara");
            colorField(form,k+"color1","Cor escura");
        }
        else if(n=="Código QR"){
            slider("size","Tamanho",1,200,20," px");
            colorField(form,k+"color0","Cor");
            colorField(form,k+"color1","Fundo");
            choice(form,k+"correction","Correção",{"Baixa","Média","Alta"});
            auto* text=new QLineEdit(optionValues.value(k+"text").toString());form->addRow("Conteúdo",text);connect(text,&QLineEdit::textChanged,this,[this,k](const QString& v){optionValues[k+"text"]=v;});
        }
        else if(n=="Aquarela"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("scale","Escala",1,200,100,"%");
            slider("softness","Suavidade",0,100,50,"%");
        }
        else if(n=="Remover fundo"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("softness","Suavidade",0,100,50,"%");
        }
        else if(n=="Fundo de animação"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("levels","Níveis",2,32,5,"");
            slider("width","Espessura",1,100,3," px");
        }
        else if(n=="Fundo de quadrinho"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("levels","Níveis",2,32,5,"");
            slider("width","Espessura",1,100,3," px");
        }
        else if(n=="Desvio cromático"){
            slider("distance","Distância",0,300,12," px");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Glitch"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("distance","Distância",0,300,12," px");
            slider("frequency","Frequência",1,100,10,"");
        }
        else if(n=="Ruído"){
            slider("density","Densidade",0,100,50,"%");
            slider("strength","Intensidade",0,100,50,"%");
            choice(form,k+"type","Tipo",{"Colorido","Monocromático"});
        }
        else if(n=="Jogo retrô"){
            slider("size","Tamanho",1,200,20," px");
            slider("levels","Níveis",2,32,5,"");
        }
        else if(n=="Cromado"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Bloom"){
            slider("threshold","Limiar",0,255,128,"");
            slider("radius","Raio",1,200,8," px");
            slider("strength","Intensidade",0,100,50,"%");
        }
        else if(n=="Filtro de estrelas"){
            slider("threshold","Limiar",0,255,128,"");
            slider("density","Densidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("size","Tamanho",1,200,20," px");
        }
        else if(n=="Translúcido"){
            slider("alpha","Opacidade",0,100,100,"%");
            slider("softness","Suavidade",0,100,50,"%");
        }
        else if(n=="Cristais"){
            slider("size","Tamanho",1,200,20," px");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Hexagonal"){
            slider("size","Tamanho",1,200,20," px");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Quadrada"){
            slider("size","Tamanho",1,200,20," px");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Triangular"){
            slider("size","Tamanho",1,200,20," px");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Pontilhismo"){
            slider("size","Tamanho",1,200,20," px");
            slider("density","Densidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Pontos hexagonais"){
            slider("size","Tamanho",1,200,20," px");
            slider("density","Densidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Pontos quadrados"){
            slider("size","Tamanho",1,200,20," px");
            slider("density","Densidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Expansão"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("radius","Raio",1,200,8," px");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
        }
        else if(n=="Olho de peixe"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("radius","Raio",1,200,8," px");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
        }
        else if(n=="Esférico"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("radius","Raio",1,200,8," px");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
        }
        else if(n=="Ondas"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("frequency","Frequência",1,100,10,"");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Ondulação"){
            slider("strength","Intensidade",0,100,50,"%");
            slider("frequency","Frequência",1,100,10,"");
            slider("angle","Ângulo",-180,180,0,"°");
        }
        else if(n=="Redemoinho"){
            slider("angle","Ângulo",-180,180,0,"°");
            slider("radius","Raio",1,200,8," px");
            slider("centerX","Centro horizontal",0,100,50,"%");
            slider("centerY","Centro vertical",0,100,50,"%");
        }
        else if(n=="Coordenadas polares"){
            slider("angle","Ângulo",-180,180,0,"°");
            choice(form,k+"direction","Direção",{"Retangular para polar","Polar para retangular"});
        }
        else if(n=="Moldura desfocada"){
            slider("width","Espessura",1,100,3," px");
            slider("radius","Raio",1,200,8," px");
            slider("softness","Suavidade",0,100,50,"%");
        }
        else if(n=="Chuva"){
            slider("density","Densidade",0,100,50,"%");
            slider("angle","Ângulo",-180,180,0,"°");
            slider("speed","Velocidade",1,100,35,"%");
            slider("alpha","Opacidade",0,100,100,"%");
        }
        else {body->addWidget(label("Sem parâmetros adicionais.","muted"));}
    }
    void filterPanel(){
        if(filterMode){closePanel();return;}
        if(!prefOn("saveFilter"))clearOptionPrefix("filter.");
        closePanel();selectTool(3);activePanel="Efeitos e filtros";
        filterPreviousOptions.clear();
        for(auto it=optionValues.cbegin();it!=optionValues.cend();++it)
            if(it.key().startsWith("filter."))filterPreviousOptions[it.key()]=it.value();
        filterReferenceVisible=referenceDock->isVisible();filterStatusVisible=statusBar()->isVisible();
        filterMode=true;updateAnimationVisibility();canvas->rulersSuppressed=true;canvas->rulerHandle=-1;canvas->update();canvas->lassoSelecting=false;canvas->wandSelecting=false;canvas->cancelEyedropper();canvas->brushQuickEyedropper=false;canvas->eyedropperActive=false;if(eyedropperLayerTarget)eyedropperLayerTarget->hide();
        rail->hide();quickTools->hide();sizeControls->hide();bottomDock->hide();setReferenceVisible(false);statusBar()->hide();

        auto* w=block("filterCatalog");w->setParent(canvas);w->setAttribute(Qt::WA_StyledBackground,true);
        filterCatalog=w;auto* l=col(w,10,5);
        auto* adjustment=block("filterControls");adjustment->setParent(canvas);adjustment->setAttribute(Qt::WA_StyledBackground,true);filterControls=adjustment;
        auto* adjustmentLayout=row(adjustment,10,8);
        auto* params=block("panel");auto* pl=col(params,0,6);auto* paramScroll=new QScrollArea;paramScroll->setWidgetResizable(true);paramScroll->setFrameShape(QFrame::NoFrame);paramScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);paramScroll->setWidget(params);adjustmentLayout->addWidget(paramScroll,1);
        auto* actions=col(nullptr,0,4);adjustmentLayout->addLayout(actions);
        auto* apply=tool("Aplicar filtro","check");apply->setObjectName("filterApply");
        auto* reset=tool("Restaurar configurações","undo-2");
        auto* cancel=tool("Cancelar filtro","chevron-left");cancel->setText("×");cancel->setIcon(QIcon());cancel->setToolButtonStyle(Qt::ToolButtonTextOnly);
        cancel->setObjectName("filterCancel");
        for(auto* b:{apply,reset,cancel}){b->setFixedSize(32,30);b->setMinimumSize(32,30);actions->addWidget(b);}
        actions->addStretch();
        connectButton(apply,[this]{closePanel(true);notice("Filtro selecionado · processamento depende do motor de desenho.");});
        connectButton(cancel,[this]{closePanel();});
        const QVector<QPair<QString,QStringList>> catalog={
            {"Ajustar cor",{"Brilho e contraste","Curvas de tom","Matiz, saturação e luminosidade","Equilíbrio de cores","Extrair linhas","Detectar contorno manuscrito","Detectar bordas","Alterar cor do desenho","Monocromático","Escala de cinza","Preto e branco","Posterizar","Inverter cores","Mapa de degradê","Níveis","Substituir cor"}},
            {"Desfoque",{"Gaussiano","Zoom","Movimento","Rotação","Lente","Mosaico","Nitidez","Vidro fosco"}},
            {"Estilo",{"Contorno duplo","Vitral","Borda molhada","Brilho interno","Chanfro interno","Chanfro externo","Relevo","Alto-relevo","Alto-relevo HQ","Gota","Contorno externo","Brilho externo","Cetim","Sombra projetada","Extrusão","Raios de luz"}},
            {"Desenho",{"Degradê linear","Degradê circular","Degradê radial","Linhas radiais","Linhas de velocidade","Nuvens","Código QR"}},
            {"Inteligentes",{"Aquarela","Remover fundo"}},
            {"Artístico",{"Fundo de animação","Fundo de quadrinho","Desvio cromático","Glitch","Ruído","Jogo retrô","Cromado","Bloom","Filtro de estrelas","Translúcido"}},
            {"Pixelização",{"Cristais","Hexagonal","Quadrada","Triangular","Pontilhismo","Pontos hexagonais","Pontos quadrados"}},
            {"Transformação",{"Expansão","Olho de peixe","Esférico","Ondas","Ondulação","Redemoinho","Coordenadas polares"}},
            {"Moldura",{"Tabela","Moldura desfocada"}},{"Animação",{"Chuva"}}
        };
        auto* categories=new QButtonGroup(w);categories->setExclusive(true);
        auto* categoryScroll=new QScrollArea;categoryScroll->setObjectName("filterCategories");categoryScroll->setFrameShape(QFrame::NoFrame);
        categoryScroll->setWidgetResizable(true);categoryScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        categoryScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);categoryScroll->setFixedHeight(42);
        auto* categoryStrip=block("panel");auto* tabs=row(categoryStrip,0,4);categoryScroll->setWidget(categoryStrip);l->addWidget(categoryScroll);
        int selected=std::clamp(optionValues.value("filter.category",0).toInt(),-1,static_cast<int>(catalog.size())-1);
        for(int i=-1;i<catalog.size();++i){
            auto* btn=button(i<0?"Todos":catalog[i].first);btn->setObjectName("effectTab");btn->setCheckable(true);
            btn->setChecked(i==selected);categories->addButton(btn,i+1);tabs->addWidget(btn,1);
        }
        auto* list=new QListWidget;list->setObjectName("effectGrid");list->setViewMode(QListView::IconMode);
        list->setFlow(QListView::LeftToRight);list->setWrapping(false);list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);list->setIconSize({112,72});list->setGridSize({126,103});
        list->setWordWrap(true);list->setUniformItemSizes(true);list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);l->addWidget(list,1);
        auto refresh=[=](int c){
            QSignalBlocker guard(list);list->clear();
            auto* original=new QListWidgetItem(QIcon(filterSample(0,-1)),"Original",list);original->setData(Qt::UserRole,-1);
            for(int category=0;category<catalog.size();++category){
                if(c>=0&&category!=c)continue;
                for(int i=0;i<catalog[category].second.size();++i){
                    auto* it=new QListWidgetItem(QIcon(filterSample(category,i)),catalog[category].second[i],list);
                    it->setData(Qt::UserRole,category);it->setToolTip(catalog[category].second[i]+" · amostra ilustrativa");
                }
            }
            list->setCurrentRow(-1);list->horizontalScrollBar()->setValue(0);
        };
        auto keyFor=[=](QListWidgetItem* item){
            if(!item||item->data(Qt::UserRole).toInt()<0)return QString();
            int c=item->data(Qt::UserRole).toInt();QString category=c==0?"Cor":c==8?"Molduras":catalog[c].first;
            return "filter."+category+"."+item->text()+".";
        };
        auto update=[=](int index){
            replaceVisualBody(params);if(index<0)return;
            const QString n=list->item(index)->text();const QString k=keyFor(list->item(index));
            auto* child=block("panel");auto* body=col(child,0,6);pl->addWidget(child);body->addWidget(label(n,"section"));
            if(n=="Original"){adjustment->layout()->activate();placeEditorOverlays();return;}
            if(n=="Brilho e contraste"){visualSlider(body,k+"brightness","Brilho",-100,100,0);visualSlider(body,k+"contrast","Contraste",-100,100,0);}
            else if(n=="Matiz, saturação e luminosidade"){visualSlider(body,k+"hue","Matiz",-180,180,0,"°");visualSlider(body,k+"sat","Saturação",-100,100,0);visualSlider(body,k+"light","Luminosidade",-100,100,0);}
            else if(n=="Tabela"){visualSlider(body,k+"cols","Colunas",1,50,2);visualSlider(body,k+"rows","Linhas",1,50,2);visualSlider(body,k+"line","Borda",0,100,3," px");visualSlider(body,k+"gap","Espaço",0,500,10," px");visualSlider(body,k+"margin","Margem",0,500,10," px");}
            else if(n=="Gaussiano"||n=="Mosaico"){visualSlider(body,k+"radius",n=="Mosaico"?"Tamanho":"Raio",1,100,8," px");}
            else if(n=="Sombra projetada"){visualSlider(body,k+"radius","Raio",0,100,8," px");visualSlider(body,k+"distance","Distância",0,100,8," px");visualSlider(body,k+"angle","Ângulo",-180,180,45,"°");auto* f=new QFormLayout;body->addLayout(f);colorField(f,k+"color","Cor");visualSlider(body,k+"alpha","Opacidade",0,100,75,"%");}
            else buildEffectControls(body,k,n);
            params->adjustSize();paramScroll->setMinimumHeight(std::min(280,params->sizeHint().height()+4));adjustment->layout()->activate();placeEditorOverlays();
        };
        connect(categories,&QButtonGroup::idClicked,w,[=](int id){const int c=id-1;optionValues["filter.category"]=c;refresh(c);list->setCurrentRow(0);});
        connect(list,&QListWidget::currentRowChanged,w,update);
        connectButton(reset,[=]{
            const QString prefix=keyFor(list->currentItem());if(prefix.isEmpty())return;
            for(auto it=optionValues.begin();it!=optionValues.end();){if(it.key().startsWith(prefix))it=optionValues.erase(it);else ++it;}
            update(list->currentRow());
        });
        refresh(selected);list->setCurrentRow(1);w->show();adjustment->show();placeEditorOverlays();canvas->setFocus();
    }

    void openToolOptions(int i){
        switch(i){
        case 0:transformPanel();break;case 1:fillPanel(true);break;case 2:lassoPanel();break;case 3:filterPanel();break;
        case 4:case 5:case 6:case 7:brushPanel();break;
        case 8:specialPanel();break;case 9:fillPanel(false);break;case 10:vectorPanel();break;case 11:textPanel();break;case 12:framesPanel();break;case 13:eyedropperPanel();break;case 14:canvasPanel();break;
        }
    }
    void prepareTool(int i){
        if(i!=activeTool){
            if(i==1&&!prefOn("saveWand"))clearOptionPrefix("wand.");
            if(i==9&&!prefOn("saveBucket"))clearOptionPrefix("bucket.");
        }
    }
    // The rail selects a drawing tool, the properties button opens its actual menu.
    // A second tap on the active tool is a convenient shortcut to those properties.
    // Transform, filter and canvas operations are command modes and open immediately.
    void chooseTool(int i){
        if(animationPlaying)return;
        const bool alreadySelected=i==activeTool;
        prepareTool(i);
        if(!alreadySelected){closePanel();selectTool(i);}
        else if(activePanel=="Ferramentas")closePanel();
        if(alreadySelected||i==0||i==3||i==14)openToolOptions(i);
        else canvas->setFocus();
        if(activePanel.isEmpty())canvas->setFocus();
    }
    // Explicit command entry used by layer actions, captures and internal navigation.
    void activateTool(int i){
        prepareTool(i);selectTool(i);
        if(i==4||i==5)closePanel();else openToolOptions(i);
    }

public:
    MainWindow(){
        setWindowTitle("Paint Interface");resize(1280,820);setMinimumSize(875,710);setDockOptions(QMainWindow::AllowNestedDocks|QMainWindow::AnimatedDocks);statusBar()->setSizeGripEnabled(true);
        pages=new QStackedWidget;setCentralWidget(pages);
        dock=new QDockWidget("Painel",this);dock->setAllowedAreas(Qt::LeftDockWidgetArea|Qt::RightDockWidgetArea);dock->setFeatures(QDockWidget::DockWidgetClosable|QDockWidget::DockWidgetMovable|QDockWidget::DockWidgetFloatable);addDockWidget(Qt::RightDockWidgetArea,dock);dock->hide();
        buildHome();buildGallery();buildEditor();buildReferenceWindow();canvas->mirrorView=referenceCanvas;refreshReference();pages->addWidget(home);pages->addWidget(galleryPage);pages->addWidget(editor);pages->setCurrentWidget(home);
        QSettings prefs("SrTristeSad","PaintInterface");toolPosition=std::clamp(prefs.value("toolPosition",0).toInt(),0,2);columns=std::clamp(prefs.value("popupColumns",3).toInt(),1,3);showTips=prefs.value("tips",true).toBool();canvas->invert=prefs.value("invertWheel",false).toBool();undoMessage=prefs.value("undoMessage",true).toBool();quickEyedropper=prefs.value("quickEyedropper",true).toBool();contentsLayerSelection=prefs.value("contentsLayerSelection",true).toBool();
        preferences=prefs.value("preferences").toMap();referenceWanted=prefOn("reference");const auto saved=prefs.value("retainedToolSettings").toMap();for(auto it=saved.cbegin();it!=saved.cend();++it)if(retainsToolSetting(it.key()))optionValues[it.key()]=it.value();
        restoreBrushCollections(prefs.value("brushCollections").toList());loadColorLibrary();applyPreferences();updateShapeQuick(std::clamp(optionValues.value("shape.type",0).toInt(),0,int(shapeNames().size())-1));galleryAutosave.setSingleShot(true);galleryAutosave.setInterval(400);connect(&galleryAutosave,&QTimer::timeout,this,[this]{saveGallery();});loadGallery();loadMaterialLibrary();galleryReady=true;editorAutosave.setInterval(60000);connect(&editorAutosave,&QTimer::timeout,this,[this]{if(pages->currentWidget()==editor)saveGallery();});if(persistentSession())editorAutosave.start();refreshGallery();qApp->installEventFilter(this);
    }
    bool capture(const QString& path){
        colorTestMode=true;
        resize(1280,820);toolPosition=0;updateRail();
        QDir().mkpath(path);
        showPage(home);QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Inicio.png")))return false;
        openGallery();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Galeria-Vazia.png")))return false;
        const int pasta=gallery.add(L"Ilustrações",true);
        gallery.add(L"Quadrinhos",true);
        gallery.add(L"Estudo",false,1280,1280);
        const int id=gallery.add(L"Sem título",false,1800,2400);
        gallery.add(L"Paisagem",false,1920,1080);
        gallery.enter(pasta);gallery.add(L"Rascunho",false,1000,1400);gallery.back();
        refreshGallery();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Galeria.png")))return false;
        newCanvas();QApplication::processEvents();
        if(!creationDialog||!creationDialog->grab().save(QDir(path).filePath("Nova-Tela.png")))return false;
        auto* creationType=creationDialog->findChild<QComboBox*>("newCanvasType");if(!creationType)return false;
        creationType->setCurrentIndex(1);QApplication::processEvents();
        if(!creationDialog->grab().save(QDir(path).filePath("Nova-Animacao.png")))return false;
        creationDialog->reject();QApplication::processEvents();
        gallery.enter(pasta);refreshGallery();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Galeria-Pasta.png")))return false;
        gallery.back();openDocument(id);
        for(int i=0;i<5;++i)document.add();
        document.get(document.active).opacity=83;document.get(document.active).blend=1;
        document.get(document.layers[1].id).visible=false;sizeBox->setValue(5.0);canvas->zoom=1.35;canvas->update();
        QApplication::processEvents();QDir().mkpath(path);
        if(!grab().save(QDir(path).filePath("Editor.png")))return false;
        {
            numericPopup=new NumericEntryPopup(opacityBox,sizeControls);QApplication::processEvents();
            if(!numericPopup||!numericPopup->isVisible())return false;
            QPixmap image=grab();QPainter painter(&image);painter.drawPixmap(mapFromGlobal(numericPopup->mapToGlobal(QPoint(0,0))),numericPopup->grab());painter.end();
            if(!image.save(QDir(path).filePath("Editor-Entrada-Numerica.png")))return false;
            numericPopup->close();QApplication::processEvents();
        }
        layersPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Camadas.png")))return false;
        for(auto spec:QVector<QPair<int,QString>>{{3,"Editor-Efeitos.png"},{12,"Editor-Quadros.png"},{13,"Editor-Conta-Gotas.png"},{14,"Editor-Tela.png"},{11,"Editor-Texto.png"}}){
            closePanel();activateTool(spec.first);QApplication::processEvents();
            if(!grab().save(QDir(path).filePath(spec.second)))return false;
        }
        for(auto spec:QVector<QPair<int,QString>>{{1,"Varinha"},{2,"Laco"},{8,"Especial"},{9,"Balde"},{10,"Vetor"},{12,"Quadros"},{13,"Conta-Gotas"}}){
            closePanel();selectTool(spec.first);QApplication::processEvents();
            if(!grab().save(QDir(path).filePath("Contexto-"+spec.second+".png")))return false;
        }
        closePanel();selectTool(1);wandPanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Varinha.png")))return false;
        closePanel();selectTool(9);fillPanel(false);QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Balde.png")))return false;
        closePanel();selectTool(4);const auto savedSource=canvas->sourceImage;const int activeBeforeTransform=document.active;
        document.active=canvas->previewLayerId;
        if(canvas->sourceImage.isNull()){QImage example(280,260,QImage::Format_ARGB32_Premultiplied);example.fill(Qt::transparent);QPainter p(&example);p.setBrush(QColor("#506780"));p.setPen(Qt::NoPen);p.drawRoundedRect(QRect(46,38,188,184),24,24);p.end();canvas->sourceImage=example;}
        activateTool(0);QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Transformar.png")))return false;
        if(canvas->rasterTransformActive){for(auto* g:optionWindow->findChildren<QButtonGroup*>())if(g->button(2)){g->button(2)->click();break;}QApplication::processEvents();}
        if(!grab().save(QDir(path).filePath("Editor-Malha.png")))return false;
        closePanel();canvas->sourceImage=savedSource;document.active=activeBeforeTransform;canvas->refreshColorPreview();selectTool(4);
        selectionPanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Selecao.png")))return false;
        closePanel();colorRangePanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Intervalo-Cores.png")))return false;
        closePanel();viewPanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Visualizacao.png")))return false;
        closePanel();gridPanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Grade.png")))return false;
        closePanel();mangaViewPanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Guias-Quadrinhos.png")))return false;
        closePanel();const auto savedRulers=canvas->rulers;canvas->rulers.selectNormal(RulerStraight);rulerPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Regua.png")))return false;
        closePanel();canvas->rulers.symmetry=SymmetryPerspective;auto& captureGuide=canvas->rulers.symGuide();captureGuide.rx=document.width*.25;captureGuide.ry=document.height*.20;
        rulerPanel();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Regua-Perspectiva.png")))return false;
        closePanel();canvas->rulers=savedRulers;canvas->update();
        const int previousMaterialTab=materialTab;const QString previousMaterialCategory=materialCategoryId,previousMaterialQuery=materialQuery;
        materialTab=0;materialCategoryId="cloth.color";materialQuery.clear();materialsPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Materiais.png")))return false;
        closePanel();placeMaterial("original.cloth.color.0");QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Posicionar-Material.png")))return false;
        closePanel();materialTab=previousMaterialTab;materialCategoryId=previousMaterialCategory;materialQuery=previousMaterialQuery;
        closePanel();selectTool(4);openToolOptions(4);QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Pincel.png")))return false;
        closePanel();selectTool(4);colorPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Cores.png")))return false;
        if(auto* pages=optionWindow->findChild<QButtonGroup*>("colorPages"))pages->button(1)->click();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Paleta.png")))return false;
        closePanel();backPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Voltar.png")))return false;
        closePanel();exportImagePanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Salvar-Imagem.png")))return false;
        closePanel();selectTool(4);stabilizerPanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Estabilizador.png")))return false;
        closePanel();const int previousShape=optionValues.value("shape.type",ShapeOff).toInt();
        optionValues["shape.type"]=ShapePolygon;shapePanel();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Formas.png")))return false;
        closePanel();smartShapeSettings();QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Forma-Inteligente.png")))return false;
        optionValues["shape.type"]=previousShape;updateShapeQuick(previousShape);
        closePanel();selectTool(14);canvasOperationPanel(0);QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Tamanho-Tela.png")))return false;
        closePanel();canvasOperationPanel(1);QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Redimensionar.png")))return false;
        closePanel();canvasOperationPanel(2);QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Recortar.png")))return false;
        closePanel();canvasOperationPanel(5);QApplication::processEvents();
        if(!grab().save(QDir(path).filePath("Editor-Modo-Cor.png")))return false;
        openGallery();newCanvas();QApplication::processEvents();
        if(!creationDialog)return false;
        auto* animationType=creationDialog->findChild<QComboBox*>("newCanvasType");auto* animationWidth=creationDialog->findChild<QSpinBox*>("newCanvasWidth");auto* animationHeight=creationDialog->findChild<QSpinBox*>("newCanvasHeight");auto* animationCreate=creationDialog->findChild<QPushButton*>("newCanvasCreate");
        if(!animationType||!animationWidth||!animationHeight||!animationCreate)return false;
        animationType->setCurrentIndex(1);animationWidth->setValue(1080);animationHeight->setValue(720);animationCreate->click();QApplication::processEvents();
        if(!currentAnimation()||!animationBar->isVisible()||document.width!=1080||document.height!=720)return false;
        for(int i=0;i<5;++i){
            canvas->sourceImage=QImage(1080,720,QImage::Format_ARGB32_Premultiplied);canvas->sourceImage.fill(Qt::transparent);
            QPainter p(&canvas->sourceImage);p.setRenderHint(QPainter::Antialiasing);p.setBrush(QColor("#506780"));p.setPen(Qt::NoPen);p.drawEllipse(QPointF(230+130*i,320+((i%2)?-35:35)),70,70);p.end();
            if(i<4)addAnimationFrame();
        }
        rememberCurrentArtwork();refreshAnimationStrip();refreshOnionSkin();QApplication::processEvents();if(!grab().save(QDir(path).filePath("Editor-Animacao.png")))return false;
        if(!convertVideo(false))return false;addDrawingTrack();addEmptyAudioTrack();QApplication::processEvents();return grab().save(QDir(path).filePath("Editor-Video.png"));
    }
    // Smoke checks for CI: exercise the real screen construction and panel layout.
    bool smokeFailure(int line){QFile log("smoke-failure.txt");if(log.open(QIODevice::WriteOnly|QIODevice::Text))log.write(QByteArray("Falha na verificacao de src/main.cpp: ")+QByteArray::number(line)+"\n");qCritical()<<"Smoke failure at line"<<line;return false;}
    bool animationSmoke(){
        colorTestMode=true;resize(1280,820);openGallery();QApplication::processEvents();
        // Regression: exercise the asynchronous creation dialog via the actual gallery
        // button. Changing type after newCanvas() returned used to crash before the timeline.
        auto* newButton=galleryPage->findChild<QPushButton*>("galleryNew");if(!newButton)return smokeFailure(__LINE__);
        newButton->click();QApplication::processEvents();
        if(!creationDialog||!creationDialog->isVisible())return smokeFailure(__LINE__);
        auto* type=creationDialog->findChild<QComboBox*>("newCanvasType");
        auto* presets=creationDialog->findChild<QListWidget*>("newCanvasPresets");
        auto* width=creationDialog->findChild<QSpinBox*>("newCanvasWidth");
        auto* height=creationDialog->findChild<QSpinBox*>("newCanvasHeight");
        auto* fps=creationDialog->findChild<QSpinBox*>("newAnimationFps");
        auto* create=creationDialog->findChild<QPushButton*>("newCanvasCreate");
        if(!type||!presets||!width||!height||!fps||!create||fps->isVisible())return smokeFailure(__LINE__);
        type->setCurrentIndex(1);QApplication::processEvents();
        if(!fps->isVisible()||presets->count()!=6||width->value()!=512||height->value()!=512||width->maximum()!=4096)return smokeFailure(__LINE__);
        presets->setCurrentRow(2);if(width->value()!=640||height->value()!=480)return smokeFailure(__LINE__);
        type->setCurrentIndex(0);QApplication::processEvents();
        if(fps->isVisible()||width->maximum()!=16384||presets->count()<=6)return smokeFailure(__LINE__);
        type->setCurrentIndex(1);QApplication::processEvents();width->setValue(96);height->setValue(64);fps->setValue(12);
        create->click();QApplication::processEvents();
        if(creationDialog||pages->currentWidget()!=editor||document.width!=96||document.height!=64||!currentAnimation())return smokeFailure(__LINE__);
        const int id=currentArtwork;
        if(!animationBar->isVisible()||animationStrip->count()!=1||currentAnimation()->timeline.fps!=12)return smokeFailure(__LINE__);
        // Reopen the saved animation through the gallery details dialog (actual mouse click).
        openGallery();QApplication::processEvents();QListWidgetItem* animationItem=nullptr;
        for(int row=0;row<artworks->count();++row)if(artworks->item(row)->data(Qt::UserRole).toInt()==id){animationItem=artworks->item(row);break;}
        if(!animationItem)return smokeFailure(__LINE__);
        artworks->scrollToItem(animationItem);QApplication::processEvents();
        const auto clickPoint=artworks->visualItemRect(animationItem).center();auto* viewport=artworks->viewport();
        if(!viewport->rect().contains(clickPoint))return smokeFailure(__LINE__);
        bool detailOpened=false;QTimer editTimer;editTimer.setSingleShot(true);
        connect(&editTimer,&QTimer::timeout,this,[&]{
            auto* detail=findChild<QDialog*>("artworkDetailsDialog");
            if(detail){
                if(auto* edit=detail->findChild<QPushButton*>("artworkEdit")){detailOpened=true;edit->click();return;}
                detail->reject();
            }else if(auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget()))modal->reject();
        });
        QMouseEvent press(QEvent::MouseButtonPress,QPointF(clickPoint),QPointF(viewport->mapToGlobal(clickPoint)),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(viewport,&press);
        editTimer.start(0);QMouseEvent release(QEvent::MouseButtonRelease,QPointF(clickPoint),QPointF(viewport->mapToGlobal(clickPoint)),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);QApplication::sendEvent(viewport,&release);editTimer.stop();
        QApplication::processEvents();
        if(!detailOpened||currentArtwork!=id||pages->currentWidget()!=editor||!animationBar->isVisible()||animationStrip->count()!=1)return smokeFailure(__LINE__);
        canvas->sourceImage=QImage(96,64,QImage::Format_ARGB32_Premultiplied);canvas->sourceImage.fill(Qt::transparent);
        {QPainter p(&canvas->sourceImage);p.fillRect(0,0,20,20,Qt::red);}
        document.get(document.active).name=L"Primeiro quadro";addAnimationFrame(true);
        if(currentAnimation()->timeline.frames.size()!=2||canvas->sourceImage.pixelColor(5,5)!=QColor(Qt::red)||document.get(document.active).name!=L"Primeiro quadro")return smokeFailure(__LINE__);
        canvas->sourceImage.fill(Qt::transparent);{QPainter p(&canvas->sourceImage);p.fillRect(40,20,20,20,Qt::blue);}
        currentAnimation()->timeline.setDuration(1,3);switchAnimationFrame(0);
        if(canvas->sourceImage.pixelColor(5,5)!=QColor(Qt::red)||canvas->sourceImage.pixelColor(45,25).alpha()!=0||canvas->animationGhosts.size()!=1)return smokeFailure(__LINE__);
        switchAnimationFrame(1);if(canvas->sourceImage.pixelColor(45,25)!=QColor(Qt::blue)||canvas->animationGhosts.size()!=1)return smokeFailure(__LINE__);
        if(!moveAnimationFrameForTest())return smokeFailure(__LINE__);
        currentAnimation()->timeline.playback=paint::PlaybackMode::PingPong;startAnimation();QApplication::processEvents();
        if(!animationPlaying||canvas->animationPlaybackImage.isNull())return smokeFailure(__LINE__);stopAnimation();
        if(animationPlaying||!canvas->animationPlaybackImage.isNull()||canvas->sourceImage.pixelColor(45,25)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        QTemporaryDir tmp;if(!tmp.isValid())return smokeFailure(__LINE__);
        rememberCurrentArtwork();const auto data=projectData(id);if(data.value("format").toString()!="PaintInterface-animation-1")return smokeFailure(__LINE__);
        const auto path=tmp.filePath("animacao.paintproj");if(!writeJson(path,data)||!importProject(path))return smokeFailure(__LINE__);
        const int restored=gallery.items.back().id;openDocument(restored);QApplication::processEvents();
        auto* a=currentAnimation();if(!a||a->timeline.fps!=12||a->timeline.frames.size()!=2||a->timeline.frames[1].duration!=3||canvas->sourceImage.pixelColor(45,25)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        if(!exportAnimationPng(tmp.filePath("teste.png"),true))return smokeFailure(__LINE__);
        QFile png(tmp.filePath("teste.png"));if(!png.open(QIODevice::ReadOnly))return smokeFailure(__LINE__);auto bytes=png.readAll();if(!bytes.contains("acTL")||!bytes.contains("fcTL")||!bytes.contains("fdAT"))return smokeFailure(__LINE__);
        QImage first(tmp.filePath("teste.png"));if(first.size()!=QSize(96,64)||first.pixelColor(5,5)!=QColor(Qt::red))return smokeFailure(__LINE__);
        // Live thumbnail and click-to-stop without replaying drawing input.
        const auto beforeThumbnail=animationStrip->item(a->timeline.selected)->icon().cacheKey();canvas->sourceImage.fill(Qt::green);commitHistory();
        if(animationStrip->item(a->timeline.selected)->icon().cacheKey()==beforeThumbnail)return smokeFailure(__LINE__);
        startAnimation();QApplication::processEvents();const auto stopPoint=canvas->rect().center();
        QMouseEvent stopPress(QEvent::MouseButtonPress,QPointF(stopPoint),QPointF(canvas->mapToGlobal(stopPoint)),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(canvas,&stopPress);
        QMouseEvent stopRelease(QEvent::MouseButtonRelease,QPointF(stopPoint),QPointF(canvas->mapToGlobal(stopPoint)),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);QApplication::sendEvent(canvas,&stopRelease);
        if(animationPlaying||!canvas->animationPlaybackImage.isNull())return smokeFailure(__LINE__);
        if(!convertVideo(false)||!currentAnimation()->video||currentAnimation()->timeline.fps!=60||currentAnimation()->duration()!=20||videoStrip->isHidden()||!animationStrip->isHidden())return smokeFailure(__LINE__);
        if(videoStrip->scale<=1.8||videoStrip->scale>12.0||videoStrip->startTick!=0)return smokeFailure(__LINE__);
        stepHistory(false);if(currentAnimation()->video||currentAnimation()->timeline.fps!=12||animationStrip->isHidden())return smokeFailure(__LINE__);
        stepHistory(true);if(!currentAnimation()->video||currentAnimation()->duration()!=20)return smokeFailure(__LINE__);
        addDrawingTrack();a=currentAnimation();if(a->drawingCount()!=2||a->activeDrawing!=1||a->active().frames[0].duration!=20)return smokeFailure(__LINE__);
        canvas->sourceImage=QImage(96,64,QImage::Format_ARGB32_Premultiplied);canvas->sourceImage.fill(Qt::transparent);{QPainter p(&canvas->sourceImage);p.fillRect(60,0,16,16,Qt::yellow);}
        commitHistory();rememberCurrentArtwork();
        auto combined=renderVideo(*a,0,{96,64},true);if(combined.pixelColor(5,5)!=QColor(Qt::red)||combined.pixelColor(65,5)!=QColor(Qt::yellow))return smokeFailure(__LINE__);
        addAnimationFrame();if(a->active().frames.size()!=2||a->active().frames[1].duration!=20)return smokeFailure(__LINE__);
        editVideoClip(1,1,1,20,12,0);if(a->active().frames[1].duration!=12)return smokeFailure(__LINE__);
        // PCM mix uses a generated test tone (not music). Test output containers if FFmpeg is installed.
        QByteArray pcm(paint::bytesPerTick*12,'\0');for(int i=0;i<pcm.size()/2;++i)qToLittleEndian<qint16>(qint16(1000),reinterpret_cast<uchar*>(pcm.data())+i*2);
        const auto wave=tmp.filePath("sound.wav");if(!paint::writeWave(wave,pcm))return smokeFailure(__LINE__);
        if(!a->audio.addTrack("Teste"))return smokeFailure(__LINE__);
        paint::AudioClip clip{wave.toStdString(),3,12,0,12,50,false};if(a->audio.add(0,clip)!=0)return smokeFailure(__LINE__);a->audio.volume=50;
        a->audio.tracks[0].volume=50;commitHistory();rememberCurrentArtwork();
        const auto videoData=projectData(restored);if(videoData.value("format").toString()!="PaintInterface-animation-2")return smokeFailure(__LINE__);
        const auto videoPath=tmp.filePath("video.paintproj");if(!writeJson(videoPath,videoData)||!importProject(videoPath))return smokeFailure(__LINE__);
        openDocument(gallery.items.back().id);a=currentAnimation();if(!a||!a->video||a->drawingCount()!=2||a->audio.clipCount()!=1||a->audio.volume!=50||a->duration()!=32)return smokeFailure(__LINE__);
        videoScrub(31);if(videoTick!=31)return smokeFailure(__LINE__);
        videoScrub(0);if(!exportAnimationPng(tmp.filePath("video.png"),true))return smokeFailure(__LINE__);
        const auto ffmpeg=paint::ffmpegPath();
        if(!ffmpeg.isEmpty()){
            QStringList missing;auto mixed=paint::mixAudio(a->audio,a->duration(),&missing);
            if(!missing.isEmpty()||mixed.size()!=a->duration()*paint::bytesPerTick||qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(mixed.constData())+3*paint::bytesPerTick)!=125)return smokeFailure(__LINE__);
            if(!exportAnimationVideo(tmp.filePath("video.mp4"),ffmpeg)||!exportAnimationVideo(tmp.filePath("video.mov"),ffmpeg))return smokeFailure(__LINE__);
            QByteArray exported;if(!paint::decodeAudio(tmp.filePath("video.mp4"),exported)||exported.isEmpty())return smokeFailure(__LINE__);
        }
        const int drawing=gallery.add(L"Ilustração normal",false,96,64);openDocument(drawing);QApplication::processEvents();
        if(animationBar->isVisible()||!canvas->animationGhosts.isEmpty()||!canvas->animationPlaybackImage.isNull())return smokeFailure(__LINE__);
        return true;
    }
    bool behaviorSmoke(){
        colorTestMode=true;canvas->allowViewRotation=true;canvas->invert=false;resize(1280,820);openGallery();QApplication::processEvents();
        const int id=gallery.add(L"Auditoria de comportamento",false,128,128);openDocument(id);QApplication::processEvents();
        if(undoDock->isEnabled()||redoDock->isEnabled())return smokeFailure(__LINE__);
        const int layer=document.active;const int second=document.add();commitHistory();
        if(!undoDock->isEnabled()||document.layers.size()!=2)return smokeFailure(__LINE__);
        stepHistory(false);if(document.layers.size()!=1||document.active!=layer||!redoDock->isEnabled())return smokeFailure(__LINE__);
        stepHistory(true);if(document.layers.size()!=2||document.active!=second)return smokeFailure(__LINE__);
        document.active=layer;const int above=document.add();commitHistory();
        if(document.layers[1].id!=above||document.layers.back().id!=second)return smokeFailure(__LINE__);
        stepHistory(false);if(document.layers.size()!=2)return smokeFailure(__LINE__);
        document.get(document.active).opacity=59;commitHistory();if(redoDock->isEnabled())return smokeFailure(__LINE__);
        auto mouse=[&](QWidget* target,QEvent::Type type,QPoint point,Qt::KeyboardModifiers mods=Qt::NoModifier){
            const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
            const auto buttons=type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton;
            QMouseEvent e(type,QPointF(point),QPointF(target->mapToGlobal(point)),button,buttons,mods);QApplication::sendEvent(target,&e);QApplication::processEvents();
        };
        auto key=[&](int value,bool down){QKeyEvent e(down?QEvent::KeyPress:QEvent::KeyRelease,value,Qt::NoModifier);QApplication::sendEvent(canvas,&e);};
        layersPanel();QApplication::processEvents();auto* selection=layerWindow->findChild<QPushButton*>("selectionLayer");if(!selection)return smokeFailure(__LINE__);
        selection->click();closePanel();if(!canvas->selectionLayerActive||colorDock->isEnabled())return smokeFailure(__LINE__);
        selectTool(4);sizeBox->setValue(16);opacityBox->setValue(100);
        auto center=canvas->rect().center();mouse(canvas,QEvent::MouseButtonPress,center);mouse(canvas,QEvent::MouseMove,center+QPoint(15,0));mouse(canvas,QEvent::MouseButtonRelease,center+QPoint(15,0));
        if(canvas->selectionMask.isNull()||qAlpha(canvas->selectionMask.pixel(64,64))<200)return smokeFailure(__LINE__);
        stepHistory(false);if(!canvas->selectionMask.isNull()||!canvas->selectionLayerActive)return smokeFailure(__LINE__);
        stepHistory(true);if(canvas->selectionMask.isNull())return smokeFailure(__LINE__);
        selectTool(5);sizeBox->setValue(100);opacityBox->setValue(100);mouse(canvas,QEvent::MouseButtonPress,center);mouse(canvas,QEvent::MouseButtonRelease,center);
        if(!canvas->selectionMask.isNull())return smokeFailure(__LINE__);
        setSelectionLayer(false);selectTool(4);canvas->reset();canvas->setFocus();const auto savedZoom=canvas->zoom;
        key(Qt::Key_Z,true);mouse(canvas,QEvent::MouseButtonPress,center);mouse(canvas,QEvent::MouseMove,center+QPoint(70,0));mouse(canvas,QEvent::MouseButtonRelease,center+QPoint(70,0));key(Qt::Key_Z,false);
        if(canvas->zoom<=savedZoom)return smokeFailure(__LINE__);
        canvas->reset();const auto oldAngle=canvas->angle;key(Qt::Key_R,true);mouse(canvas,QEvent::MouseButtonPress,center+QPoint(70,0));mouse(canvas,QEvent::MouseMove,center+QPoint(0,70));mouse(canvas,QEvent::MouseButtonRelease,center+QPoint(0,70));key(Qt::Key_R,false);
        if(std::abs(canvas->angle-oldAngle)<20)return smokeFailure(__LINE__);
        canvas->reset();const auto oldSize=sizeBox->value();const auto mods=Qt::AltModifier|Qt::ControlModifier;mouse(canvas,QEvent::MouseButtonPress,center,mods);mouse(canvas,QEvent::MouseMove,center+QPoint(30,0),mods);mouse(canvas,QEvent::MouseButtonRelease,center+QPoint(30,0),mods);
        if(sizeBox->value()<=oldSize)return smokeFailure(__LINE__);
        // Bucket click, gap recognition, alpha-lock and history on an independent raster preview.
        const int fillArt=gallery.add(L"Auditoria de preenchimento",false,128,128);openDocument(fillArt);QApplication::processEvents();
        canvas->sourceImage=QImage(128,128,QImage::Format_ARGB32_Premultiplied);canvas->sourceImage.fill(Qt::white);
        for(int y=0;y<128;++y)if(y!=64)canvas->sourceImage.setPixelColor(64,y,Qt::black);
        const QImage beforeFill=canvas->sourceImage;commitHistory();
        selectTool(9);currentColor=Qt::red;opacityBox->setValue(100);
        optionValues["bucket.mode"]=0;optionValues["bucket.source"]=0;optionValues["bucket.expand"]=0.0;optionValues["bucket.gapRecognition"]=true;optionValues["bucket.tolerance"]=5;
        const QPoint fillPoint=canvas->rect().center()+QPoint(qRound(-32*canvas->viewScale()),0);
        mouse(canvas,QEvent::MouseButtonPress,fillPoint);mouse(canvas,QEvent::MouseButtonRelease,fillPoint);
        if(canvas->sourceImage.pixelColor(32,64)!=QColor(Qt::red)||canvas->sourceImage.pixelColor(96,64)!=QColor(Qt::white)||canvas->sourceImage.pixelColor(64,20)!=QColor(Qt::black))return smokeFailure(__LINE__);
        stepHistory(false);if(canvas->sourceImage!=beforeFill)return smokeFailure(__LINE__);
        stepHistory(true);if(canvas->sourceImage.pixelColor(32,64)!=QColor(Qt::red))return smokeFailure(__LINE__);
        document.get(document.active).alpha=true;optionValues["bucket.mode"]=3;
        if(applyBucketPreview(QPointF(-32,0)))return smokeFailure(__LINE__);
        document.get(document.active).alpha=false;
        if(!applyBucketPreview(QPointF(-32,0))||canvas->sourceImage.pixelColor(32,64).alpha()!=0)return smokeFailure(__LINE__);
        optionValues["bucket.mode"]=1;currentColor=Qt::green;
        QPolygonF region;region<<QPointF(-55,-55)<<QPointF(-35,-55)<<QPointF(-35,-35)<<QPointF(-55,-35);
        if(!applyBucketPreview(QPointF(-45,-45),region)||canvas->sourceImage.pixelColor(18,18)!=QColor(Qt::green)||canvas->sourceImage.pixelColor(32,64).alpha()!=0)return smokeFailure(__LINE__);
        commitHistory();
        // Raster gestures run through the canvas events (not only the rendering helper).
        const int strokeArt=gallery.add(L"Auditoria de pincel",false,128,128);openDocument(strokeArt);QApplication::processEvents();
        auto screen=[&](int x,int y){return canvas->rect().center()+QPoint(qRound(x*canvas->viewScale()),qRound(y*canvas->viewScale()));};
        auto line=[&](int x1,int y1,int x2,int y2){mouse(canvas,QEvent::MouseButtonPress,screen(x1,y1));mouse(canvas,QEvent::MouseMove,screen(x2,y2));mouse(canvas,QEvent::MouseButtonRelease,screen(x2,y2));};
        selectTool(4);sizeBox->setValue(12);opacityBox->setValue(50);currentColor=Qt::red;
        mouse(canvas,QEvent::MouseButtonPress,screen(-30,0));mouse(canvas,QEvent::MouseMove,screen(30,0));
        mouse(canvas,QEvent::MouseMove,screen(-30,0));mouse(canvas,QEvent::MouseButtonRelease,screen(-30,0));
        if(canvas->sourceImage.isNull())return smokeFailure(__LINE__);
        const auto firstStroke=canvas->sourceImage;const int firstAlpha=firstStroke.pixelColor(64,64).alpha();
        if(firstAlpha<126||firstAlpha>129||firstStroke.pixelColor(64,64).red()<250||firstStroke.pixelColor(64,90).alpha()!=0)return smokeFailure(__LINE__);
        mouse(canvas,QEvent::MouseButtonPress,screen(0,0));mouse(canvas,QEvent::MouseButtonRelease,screen(0,0));
        if(canvas->sourceImage.pixelColor(64,64).alpha()<189||canvas->sourceImage.pixelColor(64,64).alpha()>193)return smokeFailure(__LINE__);
        stepHistory(false);if(canvas->sourceImage!=firstStroke)return smokeFailure(__LINE__);stepHistory(true);
        if(canvas->sourceImage.pixelColor(64,64).alpha()<189)return smokeFailure(__LINE__);
        auto clip=emptySelectionMask(canvas->maskSize());{QPainter p(&clip);p.fillRect(0,0,64,128,Qt::white);}canvas->setSelection(clip);
        currentColor=Qt::blue;opacityBox->setValue(100);line(-32,24,32,24);
        if(canvas->sourceImage.pixelColor(32,88)!=QColor(Qt::blue)||canvas->sourceImage.pixelColor(96,88).alpha()!=0)return smokeFailure(__LINE__);
        canvas->removeSelection();document.get(document.active).alpha=true;line(-32,40,32,40);
        if(canvas->sourceImage.pixelColor(32,104).alpha()!=0)return smokeFailure(__LINE__);
        selectTool(5);sizeBox->setValue(18);opacityBox->setValue(100);const auto lockedStroke=canvas->sourceImage;line(-20,0,20,0);
        if(canvas->sourceImage!=lockedStroke)return smokeFailure(__LINE__);
        document.get(document.active).alpha=false;line(-20,0,20,0);
        if(canvas->sourceImage.pixelColor(64,64).alpha()!=0||canvas->sourceImage.pixelColor(32,88)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        optionValues["special.type"]=1;selectTool(8);opacityBox->setValue(100);currentColor=Qt::green;updateSpecialGuide();
        mouse(canvas,QEvent::MouseButtonPress,screen(-48,-48));mouse(canvas,QEvent::MouseMove,screen(-24,-48));
        mouse(canvas,QEvent::MouseMove,screen(-24,-24));mouse(canvas,QEvent::MouseMove,screen(-48,-24));mouse(canvas,QEvent::MouseButtonRelease,screen(-48,-48));
        if(canvas->sourceImage.pixelColor(28,28)!=QColor(Qt::green))return smokeFailure(__LINE__);
        const int gradientArt=gallery.add(L"Auditoria de gradiente",false,128,128);openDocument(gradientArt);QApplication::processEvents();
        optionValues["special.type"]=6;selectTool(8);opacityBox->setValue(100);currentColor=Qt::red;
        optionValues["special.6.gradientMode"]=0;optionValues["special.6.reverse"]=false;updateSpecialGuide();line(-32,0,32,0);
        if(canvas->sourceImage.isNull()||canvas->sourceImage.pixelColor(8,64).alpha()!=255||canvas->sourceImage.pixelColor(120,64).alpha()!=0||
            canvas->sourceImage.pixelColor(64,64).alpha()<110||canvas->sourceImage.pixelColor(64,64).alpha()>145)return smokeFailure(__LINE__);
        // Switching back to the brush and cancelling a drag must restore the previous pixels.
        selectTool(4);opacityBox->setValue(100);sizeBox->setValue(10);const auto beforeCancel=canvas->sourceImage;
        mouse(canvas,QEvent::MouseButtonPress,screen(-25,25));mouse(canvas,QEvent::MouseMove,screen(25,25));canvas->cancelRasterPointer();
        if(canvas->sourceImage!=beforeCancel)return smokeFailure(__LINE__);
        mouse(canvas,QEvent::MouseButtonRelease,screen(25,25));
        const int multiArt=gallery.add(L"Auditoria multicamadas",false,128,128);openDocument(multiArt);QApplication::processEvents();
        const int bottomId=document.active;selectTool(4);sizeBox->setValue(16);opacityBox->setValue(100);currentColor=Qt::red;line(-42,0,42,0);
        const QImage bottomPixels=canvas->rasterImage(bottomId);
        const int topId=document.add();updateLayers();commitHistory();currentColor=Qt::blue;line(0,-42,0,42);
        const QImage topPixels=canvas->rasterImage(topId);
        if(topPixels.isNull()||bottomPixels.isNull()||canvas->rasterImage(bottomId)!=bottomPixels||
            bottomPixels.pixelColor(64,64)!=QColor(Qt::red)||topPixels.pixelColor(64,64)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        if(renderArtwork(QSize(128,128),true).pixelColor(64,64)!=QColor(Qt::blue)||canvas->contentLayerAt({0,0})!=topId)return smokeFailure(__LINE__);
        document.get(topId).blend=1;
        if(renderArtwork(QSize(128,128),true).pixelColor(64,64)!=QColor(Qt::black))return smokeFailure(__LINE__);
        document.get(topId).opacity=50;
        const QColor multiplied=renderArtwork(QSize(128,128),true).pixelColor(64,64);
        if(multiplied.red()<125||multiplied.red()>129||multiplied.blue()!=0)return smokeFailure(__LINE__);
        document.get(topId).opacity=100;document.get(topId).clip=true;
        if(renderArtwork(QSize(128,128),true).pixelColor(64,32).alpha()!=0||canvas->contentLayerAt({0,-32})!=0||
            canvas->rasterImage(topId).pixelColor(64,32)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        document.get(topId).clip=false;document.get(topId).blend=0;document.get(topId).visible=false;
        if(renderArtwork(QSize(128,128),true).pixelColor(64,64)!=QColor(Qt::red))return smokeFailure(__LINE__);
        document.get(topId).visible=true;
        if(canvas->opacitySelection().pixelColor(64,32).alpha()!=255||canvas->opacitySelection().pixelColor(32,64).alpha()!=0)return smokeFailure(__LINE__);
        document.moveLayer(topId,bottomId);
        if(renderArtwork(QSize(128,128),true).pixelColor(64,64)!=QColor(Qt::red))return smokeFailure(__LINE__);
        document.moveLayer(topId,bottomId);commitHistory();
        const int duplicate=duplicateActiveLayer();commitHistory();clearLayerPreview();
        if(!canvas->rasterImage(duplicate).isNull()||canvas->rasterImage(topId)!=topPixels)return smokeFailure(__LINE__);
        document.erase();canvas->removeRasterImage(duplicate);document.active=topId;commitHistory();
        // Native archive, old primary slot and extra layer pixels round trip together.
        const auto live=liveCel(false);AnimationCel restored;
        if(celData(live,"Teste multicamadas").value("format").toString()!="PaintInterface-project-2"||
            !readCelData(celData(live,"Teste multicamadas"),restored)||restored.source.pixelColor(64,64)!=QColor(Qt::red)||
            restored.rasters.value(topId).pixelColor(64,64)!=QColor(Qt::blue)||
            renderCel(restored,QSize(128,128),true).pixelColor(64,64)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        openDocument(strokeArt);openDocument(multiArt);
        if(canvas->rasterImage(bottomId)!=bottomPixels||canvas->rasterImage(topId)!=topPixels)return smokeFailure(__LINE__);
        document.active=topId;commitHistory();
        if(!mergeRasterDown()||document.layers.size()!=1||canvas->rasterImage(bottomId).pixelColor(64,64)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        stepHistory(false);if(document.layers.size()!=2||canvas->rasterImage(topId)!=topPixels||canvas->rasterImage(bottomId)!=bottomPixels)return smokeFailure(__LINE__);
        QTransform doubleSize;doubleSize.scale(2,2);
        if(!applyCanvasGeometry(256,256,doubleSize,2)||canvas->rasterImage(bottomId).size()!=QSize(256,256)||canvas->rasterImage(topId).size()!=QSize(256,256))return smokeFailure(__LINE__);
        // Delete the primary layer, promoting another without dropping its image.
        document.active=bottomId;clearLayerPreview(false);document.erase();canvas->removeRasterImage(bottomId);
        if(canvas->rasterImage(topId).isNull()||canvas->rasterImage(topId).pixelColor(128,128)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        // Exercise the actual layer compositor for EVERY persisted blend ID.
        const int blendArt=gallery.add(L"Auditoria de mesclagem",false,8,8);openDocument(blendArt);
        const int blendBottom=document.active;QImage bg(8,8,QImage::Format_ARGB32_Premultiplied);bg.fill(QColor(80,120,200,211));
        canvas->setRasterImage(blendBottom,bg);const int blendTop=document.add();QImage fg(8,8,QImage::Format_ARGB32_Premultiplied);fg.fill(QColor(170,120,60,179));canvas->setRasterImage(blendTop,fg);
        const auto asPixel=[](QRgb p){return paint::blend::Pixel{qRed(p),qGreen(p),qBlue(p),qAlpha(p)};};
        for(int mode=0;mode<paint::blend::ModeCount;++mode){
            document.get(blendTop).blend=mode;
            const auto actual=asPixel(renderArtwork(QSize(8,8),true).pixel(4,4));
            const auto expected=paint::blend::compose(mode,asPixel(bg.pixel(4,4)),asPixel(fg.pixel(4,4)));
            QPainter::CompositionMode native;const int tolerance=paint::blend::nativeMode(mode,native)?4:1;
            if(std::abs(actual.a-expected.a)>1||std::abs(actual.r-expected.r)>tolerance||
               std::abs(actual.g-expected.g)>tolerance||std::abs(actual.b-expected.b)>tolerance)return smokeFailure(__LINE__);
        }
        // Clipping also applies to custom modes. Cache must be invalidated when the mode or pixels change.
        bg.fill(Qt::transparent);{QPainter p(&bg);p.fillRect(0,0,4,8,Qt::red);}canvas->setRasterImage(blendBottom,bg);
        fg.fill(Qt::blue);canvas->setRasterImage(blendTop,fg);document.get(blendTop).blend=paint::blend::Invert;document.get(blendTop).clip=true;
        auto clipped=renderArtwork(QSize(8,8),true);
        if(clipped.pixelColor(2,4)!=QColor(Qt::cyan)||clipped.pixelColor(6,4).alpha()!=0)return smokeFailure(__LINE__);
        document.get(blendTop).blend=paint::blend::Subtract;
        if(renderArtwork(QSize(8,8),true).pixelColor(2,4)!=QColor(Qt::red))return smokeFailure(__LINE__);
        const auto blendCel=liveCel(false);AnimationCel reopenedBlend;
        if(!readCelData(celData(blendCel,"Teste de mesclagem"),reopenedBlend)||reopenedBlend.doc.get(blendTop).blend!=paint::blend::Subtract||
           renderCel(reopenedBlend,QSize(8,8),true).pixelColor(2,4)!=QColor(Qt::red))return smokeFailure(__LINE__);
        // A frame insert is an undoable transaction; navigation alone is not.
        const int anim=gallery.add(L"Auditoria de animação",false,96,64);createAnimation(anim,12);openDocument(anim);addAnimationFrame(false);
        if(currentAnimation()->timeline.frames.size()!=2)return smokeFailure(__LINE__);
        switchAnimationFrame(0);commitHistory();stepHistory(false);
        if(currentAnimation()->timeline.frames.size()!=1)return smokeFailure(__LINE__);
        stepHistory(true);if(currentAnimation()->timeline.frames.size()!=2)return smokeFailure(__LINE__);
        return true;
    }
    bool interactionSmoke(){
        colorTestMode=true;resize(1280,820);openGallery();QApplication::processEvents();
        const int id=gallery.add(L"Teste de interação",false,640,480);openDocument(id);QApplication::processEvents();
        auto press=[&](QWidget* w,QPoint point){
            QMouseEvent e(QEvent::MouseButtonPress,QPointF(point),QPointF(w->mapToGlobal(point)),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(w,&e);QApplication::processEvents();
        };
        auto openNumber=[&](QAbstractSpinBox* spin){
            if(!spin)return false;
            auto* edit=spin->findChild<QLineEdit*>();if(!edit)return false;
            press(edit,edit->rect().center());return numericPopup&&numericPopup->isVisible();
        };
        auto numericText=[&](){return numericPopup?numericPopup->findChild<QLineEdit*>("numericText"):nullptr;};
        auto numericKey=[&](const QString& name){
            auto* key=numericPopup?numericPopup->findChild<QPushButton*>(name):nullptr;
            if(!key||!key->isVisible())return false;key->click();QApplication::processEvents();return true;
        };
        for(auto spec:QVector<QPair<int,QString>>{{9,"Balde"},{1,"Varinha mágica"},{2,"Laço"},{6,"Borrar"},{7,"Desfoque"},{8,"Caneta especial"},{10,"Vetor"},{11,"Texto"},{12,"Divisor de quadros"},{13,"Conta-gotas"}}){
            toolGroup->button(spec.first)->click();QApplication::processEvents();
            if(activeTool!=spec.first||!activePanel.isEmpty())return smokeFailure(__LINE__);
            const bool quickContext=spec.first==9||spec.first==1||spec.first==2||spec.first==8||spec.first==10||spec.first==12||spec.first==13;
            if((toolContext&&toolContext->isVisible())!=quickContext||sizeControls->isVisible()!=(spec.first==6||spec.first==7))return smokeFailure(__LINE__);
            brushDock->click();QApplication::processEvents();
            if(activePanel!=spec.second||!optionWindow||!optionWindow->isVisible()||(toolContext&&toolContext->isVisible()))return smokeFailure(__LINE__);
            brushDock->click();if(!activePanel.isEmpty()||activeTool!=spec.first)return smokeFailure(__LINE__);
            toolGroup->button(spec.first)->click();if(activePanel!=spec.second)return smokeFailure(__LINE__);
            closePanel();
        }
        toolGroup->button(4)->click();if(activeTool!=4||!activePanel.isEmpty())return smokeFailure(__LINE__);
        if(!openNumber(sizeBox)||!numericText()||!numericKey("numericClear")||!numericKey("numericDigit1")||!numericKey("numericDecimal")||!numericKey("numericDigit4")||!numericKey("numericConfirm"))return smokeFailure(__LINE__);
        if(std::abs(sizeBox->value()-1.4)>.001||brushSize!=14||(numericPopup&&numericPopup->isVisible()))return smokeFailure(__LINE__);
        if(!openNumber(sizeBox)||!numericText())return smokeFailure(__LINE__);
        numericText()->setText("3,7");if(!numericKey("numericNext")||std::abs(sizeBox->value()-3.7)>.001||!numericText())return smokeFailure(__LINE__);
        if(numericPopup->findChild<QPushButton*>("numericDecimal")->isVisible())return smokeFailure(__LINE__);
        numericText()->setText("73");QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);QApplication::sendEvent(numericText(),&enter);QApplication::processEvents();
        if(opacityBox->value()!=73||opacity!=73||(numericPopup&&numericPopup->isVisible()))return smokeFailure(__LINE__);
        if(!openNumber(opacityBox))return smokeFailure(__LINE__);numericText()->setText("invalid");
        if(!numericKey("numericConfirm")||!numericPopup||!numericPopup->isVisible()||opacity!=73)return smokeFailure(__LINE__);
        numericText()->setText("12");QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(numericText(),&escape);QApplication::processEvents();
        if(opacity!=73||(numericPopup&&numericPopup->isVisible()))return smokeFailure(__LINE__);
        if(!openNumber(opacityBox))return smokeFailure(__LINE__);numericText()->setText("500");if(!numericKey("numericConfirm")||opacity!=100)return smokeFailure(__LINE__);
        if(!openNumber(opacityBox))return smokeFailure(__LINE__);numericText()->setText("10");press(canvas,QPoint(120,30));
        if(opacity!=100||(numericPopup&&numericPopup->isVisible()))return smokeFailure(__LINE__);
        auto sliders=sizeControls->findChildren<QSlider*>();if(sliders.size()!=2)return smokeFailure(__LINE__);
        auto* slider=sliders[1];const QPoint sliderPoint(slider->width()*3/4,slider->height()/2);press(slider,sliderPoint);
        QMouseEvent release(QEvent::MouseButtonRelease,QPointF(sliderPoint),QPointF(slider->mapToGlobal(sliderPoint)),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);QApplication::sendEvent(slider,&release);QApplication::processEvents();
        if(opacityBox->value()<65||opacityBox->value()>85)return smokeFailure(__LINE__);
        layersPanel();QApplication::processEvents();auto* layerOpacity=layerWindow->findChild<QSpinBox*>("layerOpacity");
        if(!openNumber(layerOpacity))return smokeFailure(__LINE__);numericText()->setText("42");if(!numericKey("numericConfirm")||document.get(document.active).opacity!=42||!layerWindow->isVisible())return smokeFailure(__LINE__);
        press(canvas,QPoint(120,30));if(layerWindow->isVisible())return smokeFailure(__LINE__);
        toolGroup->button(1)->click();brushDock->click();QApplication::processEvents();QDoubleSpinBox* expansion=nullptr;
        for(auto* spin:optionWindow->findChildren<QDoubleSpinBox*>())if(spin->accessibleName()=="Expansão")expansion=spin;
        if(!openNumber(expansion)||!numericKey("numericClear")||!numericKey("numericDigit5")||!numericKey("numericSign")||!numericKey("numericConfirm")||expansion->value()!=-5)return smokeFailure(__LINE__);
        closePanel();toolGroup->button(3)->click();QApplication::processEvents();if(!filterMode||activeTool!=3)return smokeFailure(__LINE__);closePanel();
        if(filterMode||activeTool!=1||!canvas->wandSelecting)return smokeFailure(__LINE__);
        openGallery();newCanvas();QApplication::processEvents();if(!creationDialog)return smokeFailure(__LINE__);
        auto* width=creationDialog->findChild<QSpinBox*>("newCanvasWidth");auto* height=creationDialog->findChild<QSpinBox*>("newCanvasHeight");
        if(!openNumber(width)||!numericText())return smokeFailure(__LINE__);numericText()->setText("640");
        if(!numericKey("numericNext")||width->value()!=640||!numericText())return smokeFailure(__LINE__);
        numericText()->setText("480");if(!numericKey("numericConfirm")||height->value()!=480)return smokeFailure(__LINE__);
        creationDialog->reject();QApplication::processEvents();return true;
    }
    bool moveAnimationFrameForTest(){
        moveAnimationFrame(1,0);if(currentAnimation()->timeline.selected!=0||canvas->sourceImage.pixelColor(45,25)!=QColor(Qt::blue))return false;
        moveAnimationFrame(0,1);return currentAnimation()->timeline.selected==1;
    }
    bool smoke(){
        colorTestMode=true;swatches=defaultSwatches();colorHistory.clear();colorComponentMode=0;
        const auto savedPreferences=preferences;
        preferences["labels"]=false;preferences["eyedropperMs"]=700;preferences["workspace"]="#b8c4d2";preferences["brushCursor"]=1;
        applyPreferences();
        if(static_cast<RailButton*>(toolGroup->button(4))->showCaption||canvas->eyedropperHold.interval()!=700||canvas->workspaceColor!=QColor("#b8c4d2")||canvas->brushCursor!=1)return smokeFailure(__LINE__);
        preferences=savedPreferences;applyPreferences();
        openGallery();QApplication::processEvents();
        const int testFolder=gallery.add(L"Pasta de teste",true);
        const int testArt=gallery.add(L"Obra de teste",false,1280,1280);
        refreshGallery();
        if(artworks->count()!=2||artworks->item(0)->text()!="Pasta de teste"||
           artworks->item(1)->text()!="Obra de teste"||artworks->iconSize()!=QSize(148,148))return smokeFailure(__LINE__);
        setGallerySelection(true);artworks->item(1)->setSelected(true);
        if(!gallery.selected.count(testArt)||!gallery.move(testFolder))return smokeFailure(__LINE__);
        setGallerySelection(false);gallery.enter(testFolder);refreshGallery();
        if(artworks->count()!=1||artworks->item(0)->text()!="Obra de teste")return smokeFailure(__LINE__);
        gallery.back();refreshGallery();
        if(!galleryPage->findChild<QPushButton*>("galleryNew")||!galleryPage->findChild<QPushButton*>("galleryFolder")||
           !galleryPage->findChild<QPushButton*>("galleryImport"))return smokeFailure(__LINE__);
        QTemporaryDir tmp;QImage sample(32,24,QImage::Format_ARGB32);sample.fill(Qt::blue);
        const QString imagePath=tmp.filePath("Importado.png");
        if(!sample.save(imagePath)||!importImageFile(imagePath)||importedImages.size()!=1)return smokeFailure(__LINE__);
        const int importedId=importedImages.firstKey();openDocument(importedId);
        if(canvas->sourceImage.size()!=QSize(32,24))return smokeFailure(__LINE__);
        rememberCurrentArtwork();auto native=projectData(importedId);if(native.value("layers").toArray().size()!=1||readImageData(native.value("source")).size()!=sample.size()||blendModes.size()!=28)return smokeFailure(__LINE__);
        backPanel();QApplication::processEvents();
        auto* exportButton=optionWindow->findChild<QPushButton*>("backSaveImage");if(!exportButton||!optionWindow->findChild<QPushButton*>("backToGallery"))return smokeFailure(__LINE__);
        exportButton->click();QApplication::processEvents();auto* exportFormat=optionWindow->findChild<QComboBox*>("exportFileType");auto* exportAlpha=optionWindow->findChild<QCheckBox*>("exportTransparent");
        if(!exportFormat||!exportAlpha||exportFormat->count()!=3)return smokeFailure(__LINE__);exportFormat->setCurrentIndex(1);if(exportAlpha->isEnabled())return smokeFailure(__LINE__);exportFormat->setCurrentIndex(0);if(!exportAlpha->isEnabled())return smokeFailure(__LINE__);
        const QString pngExport=tmp.filePath("export.png"),jpgExport=tmp.filePath("export.jpg"),psdExport=tmp.filePath("export.psd");
        if(!writeArtworkImage(pngExport,0,0,true,95)||QImage(pngExport).size()!=sample.size()||QImage(pngExport).pixelColor(10,10)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        if(!writeArtworkImage(jpgExport,1,0,false,95)||QImage(jpgExport).size()!=sample.size())return smokeFailure(__LINE__);
        if(!writeArtworkImage(psdExport,2,0,false,95))return smokeFailure(__LINE__);QFile psd(psdExport);if(!psd.open(QIODevice::ReadOnly)||psd.read(4)!="8BPS"||psd.size()!=40+3*32*24)return smokeFailure(__LINE__);
        closePanel();
        selectionPanel();QApplication::processEvents();if(optionWindow->findChildren<QToolButton*>("selectionCommand").size()!=9)return smokeFailure(__LINE__);
        selectOpacity();if(canvas->selectionMask.isNull()||qAlpha(canvas->selectionMask.pixel(0,0))!=255)return smokeFailure(__LINE__);
        canvas->invertSelection();if(qAlpha(canvas->selectionMask.pixel(0,0))!=0)return smokeFailure(__LINE__);
        canvas->removeSelection();QMap<int,QPointF> testPoints;testPoints[0]=QPointF(0,0);
        auto cm=matchSelectionColors(canvas->renderSelectionSource(false,true),testPoints,6,0);
        if(qAlpha(cm.pixel(0,0))!=255)return smokeFailure(__LINE__);canvas->setSelection(cm);
        if(!copySelection(false)||selectionClipboard.size()!=QSize(32,24))return smokeFailure(__LINE__);
        canvas->removeSelection();closePanel();
        const QImage beforeTransform=canvas->sourceImage;
        document.active=canvas->previewLayerId;activateTool(0);QApplication::processEvents();
        if(!canvas->rasterTransformActive||rail->isVisible()||bottomDock->isVisible()||!optionWindow->isVisible())return smokeFailure(__LINE__);
        auto oldCenter=canvas->materialDraft.center;canvas->beginMaterialDrag(oldCenter);canvas->moveMaterialDrag(oldCenter+QPointF(5,3));
        if(canvas->materialDraft.center==oldCenter||canvas->sourceImage!=beforeTransform)return smokeFailure(__LINE__);
        closePanel();if(canvas->rasterTransformActive||canvas->sourceImage!=beforeTransform||!bottomDock->isVisible())return smokeFailure(__LINE__);
        selectTool(4);
        referenceWanted=true;setReferenceVisible(true);QApplication::processEvents();
        if(!referenceDock->isFloating()||!referenceDock->isVisible()||referenceCanvas->mirrorSource!=canvas)return smokeFailure(__LINE__);
        if(referenceCanvas->samplePatch(QPointF(0,0),false).pixelColor(4,4)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        QImage referenceTest(12,8,QImage::Format_ARGB32);referenceTest.fill(Qt::red);referenceImages.append(referenceTest);
        referenceModeButton->click();QApplication::processEvents();
        if(!referenceImageMode||referenceCanvas->sourceImage.size()!=QSize(12,8)||referenceCanvas->mirrorSource)return smokeFailure(__LINE__);
        if(referenceCanvas->samplePatch(QPointF(0,0),false).pixelColor(4,4)!=QColor(Qt::red))return smokeFailure(__LINE__);
        referenceModeButton->click();referenceImages.clear();referenceWanted=false;setReferenceVisible(false);
        activateTool(13);QApplication::processEvents();
        auto* choices=optionWindow->findChild<QButtonGroup*>("eyedropperSources");if(!choices||choices->buttons().size()!=2||!canvas->eyedropperActive)return smokeFailure(__LINE__);
        if(canvas->samplePatch(QPointF(0,0),false).pixelColor(4,4)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        const int imageLayer=document.active;document.add();
        choices->button(1)->click();if(!canvas->eyedropperCurrentLayer||canvas->samplePatch(QPointF(0,0),true).pixelColor(4,4).alpha()!=0)return smokeFailure(__LINE__);
        if(canvas->contentLayerAt(QPointF(0,0))!=imageLayer)return smokeFailure(__LINE__);
        choices->button(0)->click();applyEyedropperSample(Qt::blue,imageLayer,QPointF(120,120),false);
        if(currentColor!=QColor(Qt::blue))return smokeFailure(__LINE__);
        if(contentsLayerSelection){if(!eyedropperLayerTarget->isVisible())return smokeFailure(__LINE__);eyedropperLayerTarget->click();if(document.active!=imageLayer)return smokeFailure(__LINE__);}
        selectTool(4);if(canvas->eyedropperActive||activePanel=="Conta-gotas"||!canvas->brushQuickEyedropper)return smokeFailure(__LINE__);
        currentColor=Qt::black;updateSwatch();
        const auto initialPalette=swatches;const auto initialHistory=colorHistory;const int initialColorMode=colorComponentMode,initialOpacity=opacityBox->value();
        colorPanel();QApplication::processEvents();
        auto* colorHex=optionWindow->findChild<QLineEdit*>("colorHex");
        auto* hexApply=optionWindow->findChild<QPushButton*>("colorHexApply");
        auto* colorModes=optionWindow->findChild<QButtonGroup*>("colorModes");
        auto* colorPages=optionWindow->findChild<QButtonGroup*>("colorPages");
        if(!colorHex||!hexApply||!colorModes||!colorPages)return smokeFailure(__LINE__);
        colorHex->setText("#804080C0");hexApply->click();
        if(currentColor.toRgb()!=QColor("#4080C0")||opacityBox->value()!=50||colorHistory.isEmpty())return smokeFailure(__LINE__);
        colorModes->button(1)->click();
        auto* redChannel=optionWindow->findChild<QSpinBox*>("colorChannel0");
        auto* alphaChannel=optionWindow->findChild<QSpinBox*>("colorChannel3");
        if(!redChannel||!alphaChannel||redChannel->value()!=64)return smokeFailure(__LINE__);
        redChannel->setValue(32);alphaChannel->setValue(70);
        if(currentColor.red()!=32||opacityBox->value()!=70)return smokeFailure(__LINE__);
        opacityBox->setValue(35);if(alphaChannel->value()!=35)return smokeFailure(__LINE__);
        colorPages->button(1)->click();
        auto* addColor=optionWindow->findChild<QPushButton*>("colorPaletteAdd");if(!addColor)return smokeFailure(__LINE__);
        const auto count=swatches.size();addColor->click();if(swatches.size()!=count+1||swatches.last()!=selectedColor())return smokeFailure(__LINE__);
        for(int i=0;i<105;++i)rememberColor(QColor(i,10,20));
        if(colorHistory.size()!=100||colorHistory.first()!=QColor(104,10,20))return smokeFailure(__LINE__);
        closePanel();swatches=initialPalette;colorHistory=initialHistory;colorComponentMode=initialColorMode;opacityBox->setValue(initialOpacity);currentColor=Qt::black;updateSwatch();
        stabilizerPanel();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        const QString stabProfile=strokeProfileKey(4);
        auto* constant=optionWindow->findChild<QSpinBox*>("stroke.constant");
        auto* method=optionWindow->findChild<QButtonGroup*>("stabilizerMethod");
        auto* customStab=optionWindow->findChild<QCheckBox*>("stabilizerOverride");
        auto* customFade=optionWindow->findChild<QCheckBox*>("fadeOverride");
        if(!constant||!method||!customStab||!customFade)return smokeFailure(__LINE__);
        constant->setValue(25);customStab->setChecked(true);QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        constant=optionWindow->findChild<QSpinBox*>("stroke.constant");
        if(!constant||constant->value()!=25||customFade->isChecked())return smokeFailure(__LINE__);
        constant->setValue(74);
        if(optionValues.value("stroke.stabilizer.constant").toInt()!=25||optionValues.value(stabProfile+"stabilizer.constant").toInt()!=74)return smokeFailure(__LINE__);
        method=optionWindow->findChild<QButtonGroup*>("stabilizerMethod");method->button(1)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(!optionWindow->findChild<QSpinBox*>("stroke.afterStrength")||optionWindow->findChild<QSpinBox*>("stroke.fast"))return smokeFailure(__LINE__);
        customFade->setChecked(true);QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        auto* force=optionWindow->findChild<QCheckBox*>("forceFade");if(!force)return smokeFailure(__LINE__);
        force->setChecked(true);QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        auto* fadeStart=optionWindow->findChild<QSpinBox*>("stroke.fadeStart");
        if(!fadeStart||!fadeStart->isEnabled()||!optionWindow->findChild<QButtonGroup*>("fadeShape"))return smokeFailure(__LINE__);
        fadeStart->setValue(58);
        if(optionValues.value(stabProfile+"fade.start").toInt()!=58||optionValues.value("stroke.fade.start",40).toInt()!=40)return smokeFailure(__LINE__);
        customStab->setChecked(false);QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(!customFade->isChecked()||!optionWindow->findChild<QSpinBox*>("stroke.constant"))return smokeFailure(__LINE__);
        closePanel();
        if(!applyCanvasQuick(6)||document.width!=24||document.height!=32||canvas->sourceImage.size()!=QSize(24,32))return smokeFailure(__LINE__);
        if(canvas->samplePatch(QPointF(0,0),false).pixelColor(4,4)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        if(!applyCanvasQuick(3)||document.width!=32||document.height!=24)return smokeFailure(__LINE__);
        openGallery();newCanvas();QApplication::processEvents();
        if(!creationDialog||!creationDialog->isVisible()||dock->isVisible())return smokeFailure(__LINE__);
        auto* presets=creationDialog->findChild<QListWidget*>("newCanvasPresets");
        auto* width=creationDialog->findChild<QSpinBox*>("newCanvasWidth");
        auto* height=creationDialog->findChild<QSpinBox*>("newCanvasHeight");
        if(!presets||!width||!height)return smokeFailure(__LINE__);
        presets->setCurrentRow(1);
        if(width->value()!=1280||height->value()!=1280)return smokeFailure(__LINE__);
        auto* create=creationDialog->findChild<QPushButton*>("newCanvasCreate");
        if(!create)return smokeFailure(__LINE__);create->click();QApplication::processEvents();
        if(pages->currentWidget()!=editor||document.width!=1280||!canvas->sourceImage.isNull())return smokeFailure(__LINE__);
        int id=gallery.add(L"Teste",false,1000,800);openDocument(id);QApplication::processEvents();
        if(pages->currentWidget()!=editor||document.layers.size()!=1)return smokeFailure(__LINE__);
        // Check the actual floating rail's geometry and its existing position setting.
        int previousPosition=toolPosition;toolPosition=0;updateRail();QApplication::processEvents();
        if(rail->parentWidget()!=canvas||rail->width()!=58||rail->height()<500||!rail->isVisible()||
            rail->x()!=6||toolGroup->buttons().size()!=15||bottomDock->parentWidget()!=canvas||
            sizeControls->parentWidget()!=canvas||bottomDock->geometry().bottom()!=canvas->height()-1||
            sizeControls->geometry().bottom()+1!=bottomDock->y()||
            quickTools->parentWidget()!=canvas||quickTools->geometry().right()!=canvas->width()-11||
            quickTools->y()!=10||quickTools->findChildren<QToolButton*>(QString(),Qt::FindDirectChildrenOnly).size()!=7||
            editor->layout()->count()!=2||animationBar->isVisible())return smokeFailure(__LINE__);
        if(bottomDock->width()!=canvas->width()||bottomDock->height()!=58||bottomDock->findChildren<QToolButton*>().size()!=8||
           sizeControls->height()!=48||std::abs(sizeControls->geometry().center().x()-canvas->rect().center().x())>1||
           std::abs(rail->geometry().center().y()-(canvas->height()-58-48)/2)>2||
           sizeBox->buttonSymbols()!=QAbstractSpinBox::NoButtons||opacityBox->buttonSymbols()!=QAbstractSpinBox::NoButtons||
           icon("chevron-up").isNull()||icon("chevron-down").isNull()||icon("check").isNull())return smokeFailure(__LINE__);
        toolPosition=1;updateRail();if(rail->geometry().right()!=canvas->width()-7)return smokeFailure(__LINE__);
        toolPosition=2;updateRail();if(rail->isVisible())return smokeFailure(__LINE__);
        toolPosition=previousPosition;updateRail();
        const double savedBrushSize=sizeBox->value();const int savedBrushOpacity=opacityBox->value();
        quickToggle->click();if(activeTool!=5)return smokeFailure(__LINE__);
        sizeBox->setValue(19.5);opacityBox->setValue(76);
        brushDock->click();QApplication::processEvents();
        if(activePanel!="Borrachas"||!optionWindow||!optionWindow->isVisible())return smokeFailure(__LINE__);
        QPushButton* textureTab=nullptr;for(auto* b:optionWindow->findChildren<QPushButton*>("brushTab")){
            if(b->text()=="Tipo")return smokeFailure(__LINE__);if(b->text()=="Textura")textureTab=b;
        }
        if(!textureTab)return smokeFailure(__LINE__);textureTab->click();QApplication::processEvents();
        quickToggle->click();if(activeTool!=4||sizeBox->value()!=savedBrushSize||opacityBox->value()!=savedBrushOpacity||activePanel=="Borrachas")return smokeFailure(__LINE__);
        quickToggle->click();if(activeTool!=5||sizeBox->value()!=19.5||opacityBox->value()!=76)return smokeFailure(__LINE__);
        quickToggle->click();if(activeTool!=4)return smokeFailure(__LINE__);
        activateTool(6);QApplication::processEvents();
        if(activePanel!="Borrar"||!optionWindow||!optionWindow->isVisible()||lastQuickTool!=4)return smokeFailure(__LINE__);
        textureTab=nullptr;for(auto* b:optionWindow->findChildren<QPushButton*>("brushTab")){
            if(b->text()=="Tipo")return smokeFailure(__LINE__);if(b->text()=="Textura")textureTab=b;
        }
        if(!textureTab)return smokeFailure(__LINE__);textureTab->click();QApplication::processEvents();
        sizeBox->setValue(23.5);opacityBox->setValue(61);
        selectTool(4);if(sizeBox->value()!=savedBrushSize||opacityBox->value()!=savedBrushOpacity||activePanel=="Borrar")return smokeFailure(__LINE__);
        activateTool(6);if(sizeBox->value()!=23.5||opacityBox->value()!=61)return smokeFailure(__LINE__);
        activateTool(7);QApplication::processEvents();
        if(activePanel!="Desfoque"||!optionWindow||!optionWindow->isVisible()||lastQuickTool!=4)return smokeFailure(__LINE__);
        textureTab=nullptr;for(auto* b:optionWindow->findChildren<QPushButton*>("brushTab")){
            if(b->text()=="Tipo")return smokeFailure(__LINE__);if(b->text()=="Textura")textureTab=b;
        }
        if(!textureTab)return smokeFailure(__LINE__);textureTab->click();QApplication::processEvents();
        sizeBox->setValue(37.5);opacityBox->setValue(42);
        activateTool(6);if(activePanel!="Borrar"||sizeBox->value()!=23.5||opacityBox->value()!=61)return smokeFailure(__LINE__);
        activateTool(7);if(activePanel!="Desfoque"||sizeBox->value()!=37.5||opacityBox->value()!=42)return smokeFailure(__LINE__);
        selectTool(4);if(sizeBox->value()!=savedBrushSize||opacityBox->value()!=savedBrushOpacity||activePanel=="Desfoque")return smokeFailure(__LINE__);
        activateTool(8);QApplication::processEvents();
        if(activePanel!="Caneta especial"||!optionWindow||!optionWindow->isVisible())return smokeFailure(__LINE__);
        auto* special=optionWindow->findChild<QButtonGroup*>("specialModes");if(!special||special->buttons().size()!=8)return smokeFailure(__LINE__);
        sizeBox->setValue(88.5);
        for(int i=1;i<8;++i){special->button(i)->click();QApplication::processEvents();if(specialMode()!=i||canvas->copyGuide!=(i>=3&&i<=5))return smokeFailure(__LINE__);}
        special->button(5)->click();QApplication::processEvents();
        auto* source=optionWindow->findChild<QComboBox*>("specialCopySource");
        auto* sourceLayer=optionWindow->findChild<QComboBox*>("specialCopyLayer");
        if(!source||!sourceLayer||sourceLayer->count()!=int(document.layers.size()))return smokeFailure(__LINE__);
        source->setCurrentIndex(1);if(!sourceLayer->isVisible())return smokeFailure(__LINE__);
        canvas->moveCopyOrigin(QPointF(canvas->width()/2.0,canvas->height()/2.0));
        if(std::abs(canvas->copyOrigin.x()-.5)>.01||std::abs(canvas->copyOrigin.y()-.5)>.01)return smokeFailure(__LINE__);
        special->button(0)->click();if(sizeBox->value()!=88.5||canvas->copyGuide)return smokeFailure(__LINE__);
        selectTool(4);if(sizeBox->value()!=savedBrushSize||opacityBox->value()!=savedBrushOpacity||canvas->copyGuide)return smokeFailure(__LINE__);
        activateTool(10);QApplication::processEvents();
        if(activePanel!="Vetor"||!optionWindow||!optionWindow->isVisible())return smokeFailure(__LINE__);
        auto* vectorModes=optionWindow->findChild<QButtonGroup*>("vectorModes");if(!vectorModes||vectorModes->buttons().size()!=2)return smokeFailure(__LINE__);
        vectorModes->button(1)->click();QApplication::processEvents();
        auto* eraserMode=optionWindow->findChild<QComboBox*>("vectorEraseMode");auto* eraserEnd=optionWindow->findChild<QComboBox*>("vectorEraseEnd");
        if(!eraserMode||!eraserEnd||eraserMode->count()!=2||eraserEnd->count()!=2)return smokeFailure(__LINE__);
        eraserMode->setCurrentIndex(1);if(eraserEnd->isEnabled())return smokeFailure(__LINE__);eraserMode->setCurrentIndex(0);if(!eraserEnd->isEnabled())return smokeFailure(__LINE__);
        vectorModes->button(0)->click();QApplication::processEvents();
        auto clickVector=[&](const QString& text){for(auto* b:optionWindow->findChildren<QPushButton*>())if(b->isVisible()&&b->text()==text){b->click();QApplication::processEvents();return true;}return smokeFailure(__LINE__);};
        if(!clickVector("Comandos vetoriais")||!clickVector("Editar vértices")||!optionWindow->findChild<QComboBox*>("vectorHandleMode"))return smokeFailure(__LINE__);
        if(!clickVector("Concluir")||!clickVector("Simplificar vértices")||!optionWindow->findChild<QWidget*>("vectorPage5"))return smokeFailure(__LINE__);
        selectTool(4);if(activePanel=="Vetor"||sizeBox->value()!=savedBrushSize)return smokeFailure(__LINE__);
        activateTool(11);QApplication::processEvents();
        if(activePanel!="Texto"||!canvas->textEditing||!optionWindow->isVisible())return smokeFailure(__LINE__);
        auto* addText=optionWindow->findChild<QPushButton*>("addTextDraft");if(!addText)return smokeFailure(__LINE__);
        addText->click();QApplication::processEvents();
        auto* editText=optionWindow->findChild<QTextEdit*>("textContent");auto* textTabs=optionWindow->findChild<QButtonGroup*>("textTabs");
        if(!editText||!textTabs||textTabs->buttons().size()!=7||!canvas->activeText())return smokeFailure(__LINE__);
        editText->setPlainText("Teste de texto");if(canvas->activeText()->content!="Teste de texto"||textDraftGeometry(*canvas->activeText()).path.isEmpty())return smokeFailure(__LINE__);
        for(int i=1;i<=6;++i){textTabs->button(i)->click();QApplication::processEvents();if(!optionWindow->isVisible())return smokeFailure(__LINE__);}
        textTabs->button(0)->click();QApplication::processEvents();
        if(optionWindow->findChild<QTextEdit*>("textContent")->toPlainText()!="Teste de texto")return smokeFailure(__LINE__);
        const int firstTextId=canvas->activeText()->id;addTextDraft(QPointF(25,45));QApplication::processEvents();
        if(canvas->textDrafts.size()!=2||canvas->activeText()->center!=QPointF(25,45))return smokeFailure(__LINE__);
        auto* secondEdit=optionWindow->findChild<QTextEdit*>("textContent");if(!secondEdit)return smokeFailure(__LINE__);secondEdit->setPlainText("Segundo texto");
        textTabs=optionWindow->findChild<QButtonGroup*>("textTabs");if(!textTabs)return smokeFailure(__LINE__);textTabs->button(5)->click();QApplication::processEvents();
        auto* orderList=optionWindow->findChild<QListWidget*>("textOrder");if(!orderList||orderList->count()!=2)return smokeFailure(__LINE__);
        for(auto* b:optionWindow->findChildren<QPushButton*>())if(b->isVisible()&&b->text()=="Enviar para trás"){b->click();break;}
        QApplication::processEvents();if(canvas->textDrafts.back().id!=firstTextId)return smokeFailure(__LINE__);
        textTabs->button(6)->click();QApplication::processEvents();
        for(auto* b:optionWindow->findChildren<QPushButton*>())if(b->isVisible()&&b->text()=="Excluir texto selecionado"){b->click();break;}
        QApplication::processEvents();if(canvas->textDrafts.size()!=1||canvas->textDrafts.front().id!=firstTextId)return smokeFailure(__LINE__);
        selectTool(4);if(canvas->textEditing||activePanel=="Texto"||sizeBox->value()!=savedBrushSize)return smokeFailure(__LINE__);
        optionValues["frames.mode"]=0;activateTool(12);QApplication::processEvents();
        auto* addFrame=optionWindow->findChild<QPushButton*>("addFrameDraft");
        if(!addFrame||!canvas->frameEditing)return smokeFailure(__LINE__);
        addFrame->click();QApplication::processEvents();if(canvas->frameDrafts.size()!=1||canvas->frameMode!=1)return smokeFailure(__LINE__);
        canvas->splitPreviewFrames(QPointF(0,-document.height),QPointF(0,document.height));
        if(canvas->frameDrafts.size()!=2)return smokeFailure(__LINE__);
        auto* frameModes=optionWindow->findChild<QButtonGroup*>("frameModes");if(!frameModes)return smokeFailure(__LINE__);
        frameModes->button(2)->click();QApplication::processEvents();
        canvas->selectPreviewFrames(QPointF(-document.width,-document.height),QPointF(document.width,document.height));QApplication::processEvents();
        if(canvas->frameSelected.size()!=2)return smokeFailure(__LINE__);
        auto* deleteFrame=optionWindow->findChild<QPushButton*>("deleteFrameDraft");if(!deleteFrame||!deleteFrame->isEnabled())return smokeFailure(__LINE__);
        deleteFrame->click();QApplication::processEvents();if(!canvas->frameDrafts.isEmpty())return smokeFailure(__LINE__);
        selectTool(4);if(canvas->frameEditing||activePanel=="Divisor de quadros")return smokeFailure(__LINE__);
        hideDock->click();QApplication::processEvents();
        if(!barsHidden||quickTools->isVisible()||sizeControls->isVisible()||rail->isVisible()||!hideDock->isVisible())return smokeFailure(__LINE__);
        hideDock->click();QApplication::processEvents();
        if(barsHidden||!quickTools->isVisible()||!sizeControls->isVisible())return smokeFailure(__LINE__);
        for(auto f:{&MainWindow::brushPanel,&MainWindow::colorPanel,&MainWindow::viewPanel,&MainWindow::settingsPanel,&MainWindow::toolsPanel}){(this->*f)();QApplication::processEvents();if(!optionWindow||!optionWindow->isVisible()||dock->isVisible()||optionWindow->parentWidget()!=canvas)return smokeFailure(__LINE__);}
        for(int i:{0,1,2,3,6,7,8,9,10,11,12,13,14}){
            closePanel();activateTool(i);QApplication::processEvents();
            if(i==3){
                if(!filterMode||!filterCatalog||!filterCatalog->isVisible()||!filterControls||!filterControls->isVisible()||activeTool!=i||
                   rail->isVisible()||quickTools->isVisible()||sizeControls->isVisible()||bottomDock->isVisible())return smokeFailure(__LINE__);
                auto* list=filterCatalog->findChild<QListWidget*>("effectGrid");
                if(!list||list->flow()!=QListView::LeftToRight||list->isWrapping())return smokeFailure(__LINE__);
                QPushButton* all=nullptr;for(auto* b:filterCatalog->findChildren<QPushButton*>("effectTab"))if(b->text()=="Todos")all=b;
                if(!all)return smokeFailure(__LINE__);all->click();if(list->count()!=77)return smokeFailure(__LINE__);
                auto* cancel=filterControls->findChild<QToolButton*>("filterCancel");if(!cancel)return smokeFailure(__LINE__);
                cancel->click();QApplication::processEvents();
                if(filterMode||rail->isVisible()!=(toolPosition!=2)||!quickTools->isVisible()||sizeControls->isVisible()!=strokeControlsVisible()||!bottomDock->isVisible())return smokeFailure(__LINE__);
            }else if(!optionWindow||!optionWindow->isVisible()||activeTool!=i)return smokeFailure(__LINE__);
        }
        closePanel();viewPanel();QApplication::processEvents();
        auto* zoomModes=optionWindow->findChild<QButtonGroup*>("viewZoomModes");if(!zoomModes||zoomModes->buttons().size()!=2)return smokeFailure(__LINE__);
        zoomModes->button(1)->click();if(canvas->smooth)return smokeFailure(__LINE__);zoomModes->button(0)->click();if(!canvas->smooth)return smokeFailure(__LINE__);
        auto* gridSettings=optionWindow->findChild<QPushButton*>("viewGridSettings");if(!gridSettings)return smokeFailure(__LINE__);gridSettings->click();QApplication::processEvents();
        auto* interval1=optionWindow->findChild<QSpinBox*>("gridInterval1");auto* originX=optionWindow->findChild<QSpinBox*>("gridOriginX");if(!interval1||!originX||!canvas->gridAdjust)return smokeFailure(__LINE__);
        interval1->setValue(19);canvas->moveGridOrigin(canvas->artworkRect().topLeft()+QPointF(22,33));if(canvas->interval!=19||originX->value()!=22||canvas->offsetY!=33)return smokeFailure(__LINE__);
        closePanel();if(canvas->gridAdjust)return smokeFailure(__LINE__);mangaViewPanel();QApplication::processEvents();
        auto* bleed=optionWindow->findChild<QDoubleSpinBox*>("mangaBleed");auto* mangaApply=optionWindow->findChild<QPushButton*>("mangaApply");if(!bleed||!mangaApply)return smokeFailure(__LINE__);
        bleed->setValue(31);mangaApply->click();QApplication::processEvents();if(canvas->mangaSettings.bleed!=31||activePanel!="Visualização")return smokeFailure(__LINE__);
        closePanel();selectTool(4);rulerPanel();if(activePanel!="Régua"||!optionWindow->isVisible())return smokeFailure(__LINE__);
        auto* rulerNormals=optionWindow->findChild<QButtonGroup*>("normalRulerTypes");auto* rulerSymmetry=optionWindow->findChild<QButtonGroup*>("symmetryRulerTypes");
        if(!rulerNormals||!rulerSymmetry||rulerNormals->buttons().size()!=5||rulerSymmetry->buttons().size()!=6)return smokeFailure(__LINE__);
        rulerNormals->button(RulerStraight)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(!canvas->rulers.activeNormal()||canvas->rulers.guides[RulerStraight].size()!=1)return smokeFailure(__LINE__);
        auto* addRuler=optionWindow->findChild<QToolButton*>("rulerAdd");if(!addRuler)return smokeFailure(__LINE__);addRuler->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        auto* selectRuler=optionWindow->findChild<QComboBox*>("rulerSelect");if(!selectRuler||selectRuler->count()!=2||selectRuler->currentIndex()!=1)return smokeFailure(__LINE__);
        selectRuler->setCurrentIndex(0);if(canvas->rulers.selected.value(RulerStraight)!=0)return smokeFailure(__LINE__);
        rulerSymmetry->button(SymmetryPerspective)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(canvas->rulers.normal!=RulerStraight||canvas->rulers.symmetry!=SymmetryPerspective)return smokeFailure(__LINE__);
        auto* rulerX=optionWindow->findChild<QSpinBox*>("rulerDivisionX");auto* rulerZ=optionWindow->findChild<QSpinBox*>("rulerDivisionZ");auto* rulerLock=optionWindow->findChild<QCheckBox*>("rulerLock");
        if(!rulerX||!rulerZ||!rulerLock||rulerX->maximum()!=10)return smokeFailure(__LINE__);rulerX->setValue(7);rulerZ->setValue(5);rulerLock->setChecked(true);
        if(canvas->rulers.perspectiveX!=7||canvas->rulers.perspectiveZ!=5||!canvas->rulers.symLocked())return smokeFailure(__LINE__);
        auto* presetsRuler=optionWindow->findChild<QButtonGroup*>("rulerPerspectivePresets");if(!presetsRuler)return smokeFailure(__LINE__);presetsRuler->button(3)->click();
        if(canvas->rulers.perspectivePoints!=3)return smokeFailure(__LINE__);
        const auto startGuide=canvas->rulers.activeNormal()->center;
        if(!canvas->hitRulerHandle(startGuide,true))return smokeFailure(__LINE__);canvas->moveRulerHandle(startGuide+QPointF(30,20));canvas->rulerHandle=-1;
        if(canvas->rulers.activeNormal()->center!=startGuide+QPointF(30,20))return smokeFailure(__LINE__);
        auto* deleteRuler=optionWindow->findChild<QToolButton*>("rulerDelete");if(!deleteRuler)return smokeFailure(__LINE__);deleteRuler->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(canvas->rulers.guides[RulerStraight].size()!=1||canvas->rulers.symmetry!=SymmetryPerspective)return smokeFailure(__LINE__);
        canvas->rulers.normalColor=QColor("#654321");const auto previousRulerState=canvas->rulers;canvas->rulers=RulerState{};canvas->rulers=previousRulerState;
        if(canvas->rulers.normalColor!=QColor("#654321"))return smokeFailure(__LINE__);
        rulerNormals->button(RulerOff)->click();rulerSymmetry->button(SymmetryOff)->click();canvas->update();
        closePanel();shapePanel();QApplication::processEvents();
        if(!optionWindow->isVisible()||optionWindow->findChildren<QToolButton*>("visualTile").size()!=11)return smokeFailure(__LINE__);
        auto* shapeTypes=optionWindow->findChild<QButtonGroup*>("shapeTypes");
        auto* smart=optionWindow->findChild<QCheckBox*>("shapeSmartToggle");if(!shapeTypes||!smart||shapeTypes->checkedId()!=ShapeOff)return smokeFailure(__LINE__);
        smart->setChecked(true);
        auto* smartSettings=optionWindow->findChild<QPushButton*>("shapeSmartSettings");if(!smartSettings)return smokeFailure(__LINE__);smartSettings->click();QApplication::processEvents();
        auto* smartTime=optionWindow->findChild<QDoubleSpinBox*>("smartShapeTime");if(!smartTime||!smartTime->isEnabled()||smartTime->minimum()!=.1||smartTime->maximum()!=5.0)return smokeFailure(__LINE__);
        int priorityCount=0;QSpinBox* firstPriority=nullptr;for(auto* spin:optionWindow->findChildren<QSpinBox*>())if(spin->property("shapePriority").toBool()){++priorityCount;if(!firstPriority)firstPriority=spin;}
        if(priorityCount!=7||!firstPriority)return smokeFailure(__LINE__);
        smartTime->setValue(1.25);firstPriority->setValue(145);optionWindow->findChild<QPushButton*>("smartResetBasic")->click();
        if(smartTime->value()!=.5||firstPriority->value()!=145)return smokeFailure(__LINE__);
        optionWindow->findChild<QPushButton*>("smartResetPriority")->click();if(firstPriority->value()!=100)return smokeFailure(__LINE__);
        closePanel();shapePanel();QApplication::processEvents();shapeTypes=optionWindow->findChild<QButtonGroup*>("shapeTypes");
        shapeTypes->button(ShapeLine)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(optionWindow->findChild<QCheckBox*>("shapeFill")||!optionWindow->findChild<QCheckBox*>("shapeBrushLine"))return smokeFailure(__LINE__);
        shapeTypes->button(ShapePolygon)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        auto* fill=optionWindow->findChild<QCheckBox*>("shapeFill");auto* fillCurrent=optionWindow->findChild<QCheckBox*>("shapeFillCurrent");
        if(!fill||!fillCurrent||fillCurrent->isEnabled())return smokeFailure(__LINE__);fill->setChecked(true);if(!fillCurrent->isEnabled())return smokeFailure(__LINE__);
        fillCurrent->setChecked(false);if(optionValues.value("shape.fillCurrent",true).toBool())return smokeFailure(__LINE__);
        shapeTypes->button(ShapeArrow)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        auto* brushLine=optionWindow->findChild<QCheckBox*>("shapeBrushLine");if(!brushLine)return smokeFailure(__LINE__);brushLine->setChecked(true);
        if(!shapeQuick->toolTip().contains("Seta fina"))return smokeFailure(__LINE__);
        shapeTypes->button(ShapeOff)->click();
        closePanel();canvasPanel();QApplication::processEvents();
        auto canvasTiles=optionWindow->findChildren<QToolButton*>("visualTile");if(canvasTiles.size()!=8)return smokeFailure(__LINE__);
        canvasTiles.front()->click();QApplication::processEvents();
        if(optionWindow->findChildren<QToolButton*>("anchorButton").size()!=9)return smokeFailure(__LINE__);
        auto* widthCanvas=optionWindow->findChild<QSpinBox*>("canvasWidth");auto* heightCanvas=optionWindow->findChild<QSpinBox*>("canvasHeight");
        if(!widthCanvas||!heightCanvas)return smokeFailure(__LINE__);widthCanvas->setValue(1200);if(heightCanvas->value()!=960)return smokeFailure(__LINE__);
        auto* canvasApply=optionWindow->findChild<QPushButton*>("canvasApply");if(!canvasApply)return smokeFailure(__LINE__);canvasApply->click();QApplication::processEvents();
        if(document.width!=1200||document.height!=960||gallery.get(currentArtwork).width!=1200)return smokeFailure(__LINE__);
        canvasOperationPanel(2);QApplication::processEvents();if(!canvas->trimActive||!optionWindow->findChild<QDoubleSpinBox*>("trimAngle"))return smokeFailure(__LINE__);
        auto* trimW=optionWindow->findChild<QSpinBox*>("trimWidth");if(!trimW)return smokeFailure(__LINE__);trimW->setValue(900);
        closePanel();if(canvas->trimActive||document.width!=1200)return smokeFailure(__LINE__);
        closePanel();layersPanel();QApplication::processEvents();
        if(!layerWindow||!layerWindow->isVisible()||dock->isVisible()||layerWindow->parentWidget()!=canvas)return smokeFailure(__LINE__);
        document.add();layersPanel(true);QApplication::processEvents();if(document.layers.size()!=2)return smokeFailure(__LINE__);
        layersPanel();if(layerWindow->isVisible())return smokeFailure(__LINE__);layersPanel();if(!layerWindow->isVisible())return smokeFailure(__LINE__);
        QPointF outside(100,25);QMouseEvent press(QEvent::MouseButtonPress,outside,canvas->mapToGlobal(outside.toPoint()),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&press);if(layerWindow->isVisible())return smokeFailure(__LINE__);
        closePanel();const int rulerTestArt=currentArtwork;const int rulerOtherArt=gallery.add(L"Outra obra de teste",false,800,800);
        openDocument(rulerOtherArt);if(canvas->rulers.normalColor==QColor("#654321"))return smokeFailure(__LINE__);
        canvas->rulers.symmetryColor=QColor("#113355");openDocument(rulerTestArt);
        if(canvas->rulers.normalColor!=QColor("#654321")||canvas->rulers.symmetryColor==QColor("#113355")||canvas->rulers.guides.value(RulerStraight).size()!=1)return smokeFailure(__LINE__);
        const int materialTestArt=gallery.add(L"Materiais de teste",false,800,800);openDocument(materialTestArt);
        materialTab=0;materialCategoryId.clear();materialQuery.clear();materialsPanel();QApplication::processEvents();
        auto* catalogList=optionWindow->findChild<QListWidget*>("materialList");auto* catalogTabs=optionWindow->findChild<QButtonGroup*>("materialTabs");auto* materialSearch=optionWindow->findChild<QLineEdit*>("materialSearch");
        if(!catalogList||!catalogTabs||!materialSearch||catalogList->count()<30||materialCatalog.size()<30)return smokeFailure(__LINE__);
        materialSearch->setText("Xadrez");QApplication::processEvents();if(catalogList->count()<2||catalogList->viewMode()!=QListView::IconMode)return smokeFailure(__LINE__);
        auto* firstFavorite=optionWindow->findChild<QToolButton*>("materialFavorite");if(!firstFavorite)return smokeFailure(__LINE__);firstFavorite->setChecked(true);
        materialSearch->clear();catalogTabs->button(1)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        if(catalogList->count()!=1||materialFavorites.size()!=1)return smokeFailure(__LINE__);
        auto* thumbTest=optionWindow->findChild<QToolButton*>("materialThumbnail");if(!thumbTest)return smokeFailure(__LINE__);thumbTest->click();QApplication::processEvents();
        if(!canvas->materialPlacementActive||activePanel!="Posicionar material"||document.layers.size()!=1)return smokeFailure(__LINE__);
        auto* modes=optionWindow->findChild<QButtonGroup*>("materialTransformModes");if(!modes||modes->buttons().size()!=3)return smokeFailure(__LINE__);
        modes->button(1)->click();if(canvas->materialDraft.points.size()!=4)return smokeFailure(__LINE__);
        modes->button(2)->click();QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        auto* meshX=optionWindow->findChild<QSpinBox*>("materialMeshX");if(!meshX)return smokeFailure(__LINE__);meshX->setValue(3);if(canvas->materialDraft.points.size()!=20)return smokeFailure(__LINE__);
        closePanel();if(canvas->materialPlacementActive||!canvas->materialLayers.isEmpty()||document.layers.size()!=1)return smokeFailure(__LINE__);
        const QString importedMaterial=importMaterial(imagePath,"local");if(importedMaterial.isEmpty()||!findMaterial(importedMaterial))return smokeFailure(__LINE__);
        placeMaterial(importedMaterial);QApplication::processEvents();auto* insertMaterial=optionWindow->findChild<QPushButton*>("materialInsert");
        if(!insertMaterial)return smokeFailure(__LINE__);insertMaterial->click();QApplication::processEvents();
        if(canvas->materialPlacementActive||document.layers.size()!=2||canvas->materialLayers.size()!=1||materialHistory.value(0)!=importedMaterial)return smokeFailure(__LINE__);
        const int materialLayerId=document.active;if(canvas->contentLayerAt(QPointF(0,0))!=materialLayerId)return smokeFailure(__LINE__);
        const auto originalMaterial=canvas->materialLayers.first();
        activateTool(0);QApplication::processEvents();if(canvas->materialTransformIndex!=0||!canvas->materialPlacementActive)return smokeFailure(__LINE__);
        canvas->beginMaterialDrag(originalMaterial.center);canvas->moveMaterialDrag(originalMaterial.center+QPointF(15,0));
        if(canvas->materialDraft.center==originalMaterial.center||canvas->materialLayers.first().center!=originalMaterial.center)return smokeFailure(__LINE__);
        closePanel();if(canvas->materialTransformIndex!=-1||canvas->materialLayers.first().center!=originalMaterial.center)return smokeFailure(__LINE__);
        activateTool(0);QApplication::processEvents();canvas->beginMaterialDrag(originalMaterial.center);canvas->moveMaterialDrag(originalMaterial.center+QPointF(10,0));
        auto* applyTransform=optionWindow->findChild<QPushButton*>("visualDone");if(!applyTransform)return smokeFailure(__LINE__);
        applyTransform->click();QApplication::processEvents();if(canvas->materialLayers.first().center==originalMaterial.center||canvas->materialTransformIndex!=-1)return smokeFailure(__LINE__);
        if(canvas->samplePatch(QPointF(0,0),true).pixelColor(4,4)!=QColor(Qt::blue))return smokeFailure(__LINE__);
        openDocument(rulerOtherArt);if(!canvas->materialLayers.isEmpty())return smokeFailure(__LINE__);openDocument(materialTestArt);
        if(canvas->materialLayers.size()!=1||document.layers.size()!=2||canvas->materialLayers.first().itemId!=importedMaterial)return smokeFailure(__LINE__);
        document.get(document.active).name=L"Material salvo";document.get(document.active).opacity=57;
        document.background=2;backPanel();QApplication::processEvents();auto* returnButton=optionWindow->findChild<QPushButton*>("backToGallery");if(!returnButton)return smokeFailure(__LINE__);returnButton->click();
        if(pages->currentWidget()!=galleryPage||!artworkPreviews.contains(materialTestArt))return smokeFailure(__LINE__);
        openDocument(materialTestArt);if(document.layers.size()!=2||document.get(document.active).name!=L"Material salvo"||document.get(document.active).opacity!=57||document.background!=2)return smokeFailure(__LINE__);
        const int emptyExport=gallery.add(L"Exportação vazia",false,48,24);openDocument(emptyExport);
        const QString transparentExport=tmp.filePath("empty.png");if(!writeArtworkImage(transparentExport,0,0,true,95)||QImage(transparentExport).pixelColor(0,0).alpha()!=0)return smokeFailure(__LINE__);
        const QString opaqueExport=tmp.filePath("white.png");if(!writeArtworkImage(opaqueExport,0,0,false,95)||QImage(opaqueExport).pixelColor(0,0)!=QColor(Qt::white))return smokeFailure(__LINE__);
        openGallery();QApplication::processEvents();return pages->currentWidget()==galleryPage;
    }
};

int main(int argc,char** argv){
    QApplication app(argc,argv);app.setStyle(new DirectSliderStyle);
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
      #toolContext { background:rgba(16,24,39,209); border:1px solid rgba(255,255,255,30); border-radius:8px; }
      #toolContext QLabel { color:#e9eff8; background:transparent; }
      #toolContext QToolButton { background:transparent; border:1px solid transparent; border-radius:5px; }
      #toolContext QToolButton:checked { background:#506780; border-color:#a2bbd4; }
      #toolContext QToolButton:hover { background:#344456; }
      #toolContext QSpinBox, #toolContext QDoubleSpinBox { color:#e9eff8; background:#243449; border:1px solid #405269; }
      #quickTools { background:rgba(16,24,39,209); border:0; border-radius:8px; }
      #quickTools QToolButton { background:transparent; border:0; }
      #quickTools QToolButton:hover { background:rgba(255,255,255,26); border-radius:6px; }
      #quickTools QToolButton:pressed { background:rgba(255,255,255,44); border-radius:6px; }
      #quickTools QToolButton:disabled, #bottomDock QToolButton:disabled, #sizeControls QToolButton:disabled { background:transparent; border:0; }
      #rail { background:rgba(16,24,39,209); border:0; border-radius:8px; }
      #rail QToolButton { background:transparent; border:0; padding:0; }
      #editor { background:#dce2ea; }
      #animationBar { background:#263344; border-top:1px solid #46576b; }
      #animationBar #animationStrip { background:#192331; border:0; }
      #animationBar #animationStrip::item { background:#303c4c; border:1px solid #46576b; border-radius:4px; padding:1px; color:#dae3ef; }
      #animationBar #animationStrip::item:hover:!selected { background:#3d5064; border-color:#71869c; }
      #animationBar #animationStrip::item:selected { background:#506780; border:1px solid #b2c5d7; }
      #animationBar QPushButton { min-height:23px; padding:3px 8px; }

      #sizeControls { background:transparent; border:0; }
      #bottomDock { background:rgba(16,24,39,209); }
      #dockCell, #bottomDock QToolButton, #sizeControls QToolButton { background:transparent; border:0; }
      #bottomDock QToolButton:hover { background:rgba(255,255,255,26); border-radius:6px; }
      #bottomDock QToolButton:pressed { background:rgba(255,255,255,44); border-radius:6px; }
      #sizeControls QToolButton:hover { background:rgba(36,50,69,20); border-radius:4px; }
      #sizeControls #compactValue, #sizeControls #compactValue QLineEdit { color:#243245; background:transparent; border:0; padding:0; font-size:14px; }
      #sizeControls #compactValue:focus, #sizeControls #compactValue QLineEdit:focus { background:transparent; border:0; }
      #sizeControls #compactValue:hover { color:#172336; }
      #sizeControls QToolButton:pressed { background:rgba(36,50,69,35); border-radius:4px; }
      #sizeControls QSlider { background:transparent; }
      #sizeControls QSlider::groove:horizontal { height:6px; border-radius:3px; background:#8995a4; }
      #sizeControls QSlider::sub-page:horizontal { border-radius:2px; background:#344154; }
      #sizeControls QSlider::handle:horizontal { width:13px; margin:-4px 0; border:1px solid #f5f7fa; border-radius:6px; background:#344154; }
      #divider { color:rgba(255,255,255,30); background:rgba(255,255,255,30); max-height:1px; }
      #heading { font-size:17px; font-weight:600; background:transparent; }
      #section { font-weight:600; color:#ffb3a3; background:transparent; }
      #muted { color:#a9b8cb; background:transparent; }
      #gallery, #emptyPage, #artworks { background:#f3f5f8; color:#172336; }
      #galleryModalShade { background:rgba(0,0,0,75); }
      #newCanvasDialog { background:#343e4c; border:1px solid #526071; border-radius:9px; }
      #newCanvasDialog QLabel { background:transparent; }
      #newCanvasDialog #newCanvasPresets { background:#192331; border:0; border-radius:5px; }
      #newCanvasDialog #newCanvasPresets::item { padding:5px; color:#edf2f7; border:0; }
      #newCanvasDialog #newCanvasPresets::item:hover:!selected { background:#304358; }
      #newCanvasDialog #newCanvasPresets::item:selected { background:#506780; border:0; }
      #newCanvasDialog #panel { background:transparent; }
      #newCanvasDialog QToolButton { font-size:22px; }
      #lightMuted { color:#485b72; background:transparent; }
      #emptyTitle { color:#172336; font-size:23px; font-weight:600; background:transparent; }
      #artworks { border:0; border-radius:0; padding:12px; outline:none; }
      #artworks::item { background:transparent; color:#172336; border:1px solid transparent; border-radius:3px; padding:2px; }
      #artworks::item:hover { background:#e6ebf2; }
      #artworks::item:selected { background:#dae5f1; color:#172336; border:1px solid #7f9bbd; }
      QPushButton,QToolButton { background:#283950; color:#e9eff8; border:1px solid #42536b; border-radius:6px; padding:6px 10px; }
      QToolButton { border:1px solid transparent; padding:3px; background:transparent; }
      QPushButton:hover,QToolButton:hover { background:#3a4e68; border-color:#61758e; }
      QPushButton:pressed,QToolButton:pressed { background:#405974; }
      QPushButton[primary="true"],QToolButton:checked { background:#ff806c; color:#172336; border:1px solid #ffa797; font-weight:600; }
      QPushButton[primary="true"]:hover { background:#ffa08e; }
      QPushButton[primary="true"]:pressed { background:#ed715e; border-color:#f79b8c; }
      QPushButton:focus, QToolButton:focus { border-color:#8ea8c2; }
      QPushButton:checked { background:#506780; color:#ffffff; border-color:#a2bbd4; }
      QPushButton:disabled,QToolButton:disabled { color:#75859a; background:#202d40; border-color:#344359; }
      QLineEdit,QSpinBox,QDoubleSpinBox,QComboBox { background:#101b2b; color:#edf1f8; border:1px solid #465970; border-radius:5px; padding:5px; selection-background-color:#ff806c; selection-color:#172336; }
      QLineEdit:focus,QSpinBox:focus,QDoubleSpinBox:focus,QComboBox:focus { border-color:#ff806c; }
      QLineEdit:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled,QComboBox:disabled { color:#8595a9; border-color:#38475a; }
      QComboBox::drop-down { subcontrol-origin:padding; subcontrol-position:top right; width:20px; border:0; }
      QComboBox::down-arrow { image:url(:/assets/icons/svg/chevron-down.svg); width:12px; height:12px; }
      QSpinBox::up-arrow,QDoubleSpinBox::up-arrow { image:url(:/assets/icons/svg/chevron-up.svg); width:12px; height:12px; }
      QSpinBox::down-arrow,QDoubleSpinBox::down-arrow { image:url(:/assets/icons/svg/chevron-down.svg); width:12px; height:12px; }
      QSpinBox::up-button,QDoubleSpinBox::up-button,QSpinBox::down-button,QDoubleSpinBox::down-button { width:18px; border:0; background:transparent; }
      QSpinBox::up-button:hover,QDoubleSpinBox::up-button:hover,QSpinBox::down-button:hover,QDoubleSpinBox::down-button:hover { background:#3a4e68; }
      QComboBox QAbstractItemView,QMenu { background:#24354a; color:#edf1f8; border:1px solid #485d77; selection-background-color:#506780; outline:none; }
      QMenu { padding:4px; }
      QMenu::item { padding:8px 20px; border-radius:4px; }
      QMenu::item:selected { background:#506780; color:white; }
      QMenu::item:disabled { color:#8291a4; }
      QMenu::separator { height:1px; background:#46576b; margin:4px 6px; }
      QListWidget { background:#111d2e; border:1px solid #43536a; border-radius:5px; padding:3px; outline:none; }
      QListWidget::item { padding:7px; border-radius:4px; }
      QListWidget::item:hover:!selected { background:#304358; }
      QListWidget::item:selected { background:#506780; border:1px solid #a2bbd4; color:#ffffff; }
      #brushEditor, #brushEditor #panel, #brushEditor QLabel, #brushEditor QSlider { background:transparent; }
      #brushLibraryDark { background:#192331; border-radius:6px; }
      #brushEditor #brushCatalog { background:transparent; border:0; padding:2px; }
      #brushEditor #brushCatalog::item { background:#293645; border:0; padding:1px; border-radius:4px; }
      #brushEditor #brushCatalog::item:hover:!selected { background:#3a4e64; }
      #brushEditor #brushCatalog::item:selected { background:#526b83; }
      #brushEditor #brushCatalogCell, #brushEditor #brushScroll, #brushEditor #brushScroll QWidget#panel { background:transparent; border:0; }
      #brushEditor QPushButton#brushTab { background:#243449; color:#edf2f7; border:0; padding:6px 3px; font-size:11px; border-radius:4px; }
      #brushEditor QPushButton#brushTab:checked { background:#526b83; color:white; }
      #optionWindow #brushEditor #visualSlider::handle:horizontal { width:10px; height:10px; margin:-2px 0; border:0; border-radius:5px; background:#f5f7fa; }
      #optionWindow #brushEditor #visualSlider::groove:horizontal { height:6px; background:#6c7a8d; border-radius:3px; }
      #optionWindow #brushEditor #visualSlider::sub-page:horizontal { background:#b2c5d7; border-radius:3px; }
      #brushLibrary,#brushList { background:#f2f5f8; color:#172336; border-radius:7px; }
      #brushList::item:selected { background:#ffd9cf; color:#172336; }
      #layerCell { background:transparent; }
      #layerWindow, #optionWindow { background:rgba(16,24,39,209); border-radius:10px; border:1px solid rgba(255,255,255,30); }
      #optionScroll { background:transparent; border:0; }
      #optionWindow #panel, #optionWindow QWidget[vectorPage="true"], #optionWindow QLabel { background:transparent; }
      #optionWindow #visualTiles { background:transparent; }
      #optionWindow #materialList { background:#192331; border:0; border-radius:5px; padding:3px; }
      #optionWindow #materialList::item { color:#e9eff8; border-bottom:1px solid #334358; }
      #optionWindow #materialList::item:hover { background:#344456; }
      #optionWindow #materialCell { background:#243449; border:1px solid #405269; border-radius:5px; }
      #optionWindow QToolButton#materialThumbnail { background:transparent; border:0; padding:0; }
      #optionWindow QToolButton#materialFavorite, #optionWindow QToolButton#materialRemove { background:transparent; border:0; padding:0; }
      #optionWindow QToolButton#materialFavorite:checked { background:#835d32; border-radius:4px; }

      #optionWindow QToolButton#visualTile { background:#202d3e; color:#e9eff8; border:1px solid #405269; border-radius:5px; padding:3px; font-size:11px; }
      #optionWindow QToolButton#visualTile:checked { background:#506780; border:1px solid #a2bbd4; color:white; font-weight:600; }
      #optionWindow QToolButton#visualTile:hover { border-color:#9cbbdb; }
      #optionWindow QPushButton#effectTab { background:#202d3e; padding:5px 3px; font-size:11px; border-radius:4px; border:1px solid #405269; }
      #optionWindow QPushButton#effectTab:checked, #optionWindow QPushButton#frameMode:checked, #optionWindow QPushButton#eyedropperSource:checked, #optionWindow QPushButton#viewZoomMode:checked, #optionWindow QPushButton#colorPoint:checked { background:#506780; border-color:#a2bbd4; color:#ffffff; }
      #optionWindow #effectGrid { background:#192331; border:0; padding:3px; border-radius:5px; }
      #optionWindow #effectGrid::item { padding:2px; border:1px solid transparent; color:#e9eff8; font-size:11px; }
      #optionWindow #effectGrid::item:selected { background:#42566d; border:1px solid #9dbbd8; }
      #optionWindow QPushButton#strokeChoice { background:#243449; color:#edf2f7; padding:6px 4px; border:1px solid #405269; border-radius:4px; }
      #optionWindow QPushButton#strokeChoice:checked { background:#526b83; color:white; border-color:#a2bbd4; }
      #optionWindow #visualValue, #optionWindow #visualValue QLineEdit, #optionWindow QSpinBox[strokeValue="true"], #optionWindow QSpinBox[strokeValue="true"] QLineEdit, #optionWindow QDoubleSpinBox[strokeValue="true"], #optionWindow QDoubleSpinBox[strokeValue="true"] QLineEdit { background:transparent; border:none; padding:0; color:#e9eff8; }
      #optionWindow #visualStep { background:transparent; border:0; }
      #optionWindow #visualStep:hover, #filterControls #visualStep:hover { background:rgba(255,255,255,25); border-radius:4px; }
      #optionWindow #visualStep:pressed, #filterControls #visualStep:pressed { background:rgba(255,255,255,44); border-radius:4px; }
      #optionWindow #visualSlider::groove:horizontal { height:6px; background:#111a26; border-radius:3px; }
      #optionWindow #visualSlider::sub-page:horizontal { background:#9bb4d0; border-radius:3px; }
      #optionWindow #visualSlider::handle:horizontal { width:14px; margin:-4px 0; border:0; border-radius:7px; background:#f5f7fa; }
      #optionWindow #visualDone { background:#465e77; color:white; padding:6px 13px; border:1px solid #627f9c; }
      #filterCatalog, #filterControls { background:rgba(16,24,39,209); border-radius:10px; border:1px solid rgba(255,255,255,30); }
      #filterCatalog #panel, #filterControls #panel, #filterControls QLabel, #filterControls QSlider { background:transparent; }
      #filterCategories, #filterCategories QWidget { background:transparent; border:0; }
      #filterCatalog QPushButton#effectTab { background:#202d3e; padding:5px 7px; font-size:11px; border-radius:4px; border:1px solid #405269; }
      #filterCatalog QPushButton#effectTab:checked { background:#506780; border-color:#a2bbd4; color:white; }
      #filterCatalog #effectGrid { background:transparent; border:0; padding:1px; border-radius:5px; }
      #filterCatalog #effectGrid::item { background:#192331; padding:2px; border:1px solid #405269; color:#e9eff8; font-size:11px; }
      #filterCatalog #effectGrid::item:selected { background:#506780; border:1px solid #a2bbd4; }
      #filterControls #visualValue, #filterControls #visualValue QLineEdit { background:transparent; border:none; padding:0; color:#e9eff8; }
      #filterControls #visualStep { background:transparent; border:0; }
      #filterControls #visualSlider::groove:horizontal { height:6px; background:#728196; border-radius:3px; }
      #filterControls #visualSlider::sub-page:horizontal { background:#b2c5d7; border-radius:3px; }
      #filterControls #visualSlider::handle:horizontal { width:14px; margin:-4px 0; border:0; border-radius:7px; background:#f5f7fa; }
      #filterControls #filterApply { background:#506780; border-radius:4px; }
      #filterControls #filterCancel { font-size:22px; }
      #optionWindow #anchorButton:checked { background:#506780; color:white; border:1px solid #a2bbd4; }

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
      #layerWindow QToolButton:pressed { background:rgba(255,255,255,44); border-radius:4px; }
      #layerWindow QToolButton:checked { background:#506780; border-radius:4px; }
      #layerWindow QToolButton:disabled { background:transparent; }
      #layerWindow #selectionLayer { background:#243447; border:0; padding:4px 8px; text-align:left; }
      #layerWindow #selectionLayer:hover, #layerWindow #selectionLayer:checked { background:#506780; }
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
      QCheckBox { spacing:7px; padding:4px; background:transparent; }
      QCheckBox::indicator { width:13px; height:13px; background:#192331; border:1px solid #718198; border-radius:3px; }
      QCheckBox::indicator:checked { background:#506780; border-color:#a2bbd4; image:url(:/assets/icons/svg/check.svg); }
      QCheckBox::indicator:hover { border-color:#b2c5d7; }
      QCheckBox::indicator:disabled { background:#263344; border-color:#46576b; }
      QCheckBox:disabled { color:#8595a9; }
      QScrollBar:vertical { background:transparent; width:10px; }
      QScrollBar:horizontal { background:transparent; height:10px; }
      QScrollBar::handle:vertical { background:#718198; border-radius:4px; min-height:24px; }
      QScrollBar::handle:horizontal { background:#718198; border-radius:4px; min-width:24px; }
      QScrollBar::handle:hover { background:#9baec4; }
      QScrollBar::add-page,QScrollBar::sub-page { background:transparent; }
      QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0px; }
      QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal { width:0px; }
      #artworks QScrollBar::handle { background:#a2afbf; }
      QStatusBar { background:#172335; color:#b4c2d5; border-top:1px solid #344359; }
    )QSS");
    MainWindow window;window.show();
    if(app.arguments().contains("--smoke")){QApplication::processEvents();return window.smoke()?0:1;}
    if(app.arguments().contains("--behavior-smoke")){QApplication::processEvents();return window.behaviorSmoke()?0:1;}
    if(app.arguments().contains("--interaction-smoke")){QApplication::processEvents();return window.interactionSmoke()?0:1;}
    if(app.arguments().contains("--animation-smoke")){QApplication::processEvents();return window.animationSmoke()?0:1;}
    const auto args=app.arguments();int captureIndex=args.indexOf("--capture");
    if(captureIndex>=0&&captureIndex+1<args.size()){QApplication::processEvents();return window.capture(args[captureIndex+1])?0:1;}
    return app.exec();
}





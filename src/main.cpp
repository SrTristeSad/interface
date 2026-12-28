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
const QStringList blendModes={"Normal","Multiply","Screen","Overlay","Darken","Lighten","Add","Difference"};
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
        setFixedSize(36,29);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::TextAntialiasing);
        p.setPen(Qt::NoPen);
        if(isChecked()||isDown()) {p.setBrush(QColor("#53677d"));p.drawRoundedRect(rect().adjusted(0,0,-1,-1),4,4);}
        else if(underMouse()){p.setBrush(QColor(255,255,255,25));p.drawRoundedRect(rect().adjusted(0,0,-1,-1),4,4);}
        const auto glyph=icon().pixmap(19,19);
        p.drawPixmap(QRect(8,1,20,20),glyph);
        QFont f=font();f.setPixelSize(7);p.setFont(f);p.setPen(Qt::white);
        // Fit long captions inside the fixed width; never wrap or widen the rail.
        const QFontMetricsF fm(f);
        const qreal advance=fm.horizontalAdvance(caption);
        const qreal factor=std::min<qreal>(1.0,34.0/std::max<qreal>(1.0,advance));
        p.save();p.translate(width()/2.0,26.0);p.scale(factor,1.0);
        p.drawText(QPointF(-advance/2.0,0),caption);p.restore();
        if(hasFocus()){QPen outline(QColor("#a8c1dc"),1,Qt::DotLine);p.setPen(outline);p.setBrush(Qt::NoBrush);p.drawRoundedRect(rect().adjusted(1,1,-2,-2),4,4);}
    }
};
}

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
    Canvas* canvas=nullptr; QLabel *docLabel=nullptr,*layerCount=nullptr;
    QWidget *rail=nullptr,*editorMiddle=nullptr; QHBoxLayout* middleLayout=nullptr; QVBoxLayout* railLayout=nullptr;
    QButtonGroup* toolGroup=nullptr;
    QToolButton *colorDock=nullptr,*quickToggle=nullptr,*brushDock=nullptr,*hideDock=nullptr;
    QWidget *editorHeader=nullptr,*sizeControls=nullptr;
    bool barsHidden=false;
    int lastQuickTool=4;
    QDoubleSpinBox* sizeBox=nullptr; QSpinBox* opacityBox=nullptr;
    int activeTool=4,brushIndex=0,brushSize=30,opacity=100,toolPosition=0,columns=3;
    bool showTips=true,undoMessage=true;
    QColor currentColor=Qt::black,previousColor=Qt::black;
    QVector<QColor> swatches={Qt::black,Qt::white,QColor("#eb3030"),QColor("#fc9321"),QColor("#f9e531"),QColor("#22ab41"),QColor("#10b6de"),QColor("#2158d1"),QColor("#6d37b8"),QColor("#f550b1"),QColor("#8c8c8c"),QColor("#b56b37")};
    QStringList brushes={"Caneta suave","Caneta dura","Caneta com sangramento","Marcador suave","Marcador duro","Marcador desvanecido","Aerógrafo normal","Aerógrafo triangular","Aerógrafo trapézio 20%","Aerógrafo trapézio 40%","Lápis nº 2","Aquarela opaca"};
    QListWidget* layerList=nullptr;
    void notice(const QString& msg){statusBar()->showMessage(msg,4500);}
    void connectButton(QAbstractButton* b,std::function<void()> fn){connect(b,&QAbstractButton::clicked,this,[fn]{fn();});}
    void closePanel(){dock->hide();activePanel.clear();}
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
        activePanel=name;dock->setWindowTitle(name);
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
        auto& item=gallery.get(id);currentArtwork=id;document=paint::Document{};document.width=item.width;document.height=item.height;document.add();
        showPage(editor);setBarsHidden(false);selectTool(4);canvas->doc=&document;canvas->reset();canvas->grid=false;canvas->manga=false;
        docLabel->setText(QString::fromStdWString(item.name)+"  ·  "+dimensions(item.width,item.height));updateLayers();canvas->setFocus();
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
        barsHidden=hidden;editorHeader->setVisible(!hidden);sizeControls->setVisible(!hidden);
        rail->setVisible(!hidden&&toolPosition!=2);
        if(hidden){closePanel();referenceDock->hide();}
        // Keep the bottom dock available so the same arrow restores the workspace.
        QIcon arrow=icon("chevron-down");
        if(hidden){auto pix=arrow.pixmap(64,64);QTransform flip;flip.rotate(180);arrow=QIcon(pix.transformed(flip,Qt::SmoothTransformation));}
        hideDock->setIcon(arrow);hideDock->setToolTip(hidden?"Restaurar barras":"Ocultar barras");
        canvas->setFocus();
    }
    void selectTool(int i){
        activeTool=i;
        if(i==4||i==5){lastQuickTool=i;updateQuickToggle();}
        if(auto* b=toolGroup->button(i))b->setChecked(true);
    }
    void placeRail(){
        const int x=toolPosition==1?std::max(6,canvas->width()-rail->width()-6):6;
        const int y=std::max(4,(canvas->height()-rail->height())/2);
        rail->move(x,y);rail->raise();
    }
    void updateRail(){
        rail->setVisible(!barsHidden&&toolPosition!=2);placeRail();
        for(int i=0;i<15;++i)if(auto* b=toolGroup->button(i))b->setToolTip(showTips?QString::fromUtf8(tools[i].name):"");
    }
    void buildEditor(){
        editor=block("editor");auto* l=col(editor,0,0);auto* header=block("chrome");editorHeader=header;auto* h=row(header,8,8);
        auto* back=tool("Voltar à galeria","chevron-left");h->addWidget(back);docLabel=label("Documento","heading");h->addWidget(docLabel);h->addStretch();
        auto addQuick=[&](QString name,QString glyph,std::function<void()> fn){auto* b=tool(name,glyph);h->addWidget(b);connectButton(b,fn);};
        addQuick("Visualização","maximize",[this]{viewPanel();});addQuick("Seleção","square-dashed",[this]{auxPanel("Seleção",{"Selecionar tudo","Inverter seleção","Limpar seleção"});});
        addQuick("Estabilizador","activity",[this]{auxPanel("Estabilizador",{"Ativar estabilizador","Suavização"},true);});
        addQuick("Formas","shapes",[this]{auxPanel("Formas",{"Linha","Retângulo","Elipse"});});addQuick("Régua","ruler",[this]{auxPanel("Régua",{"Reta","Simetria","Perspectiva"});});
        addQuick("Materiais","images",[this]{notice("Materiais requerem um motor de imagens.");});addQuick("Preferências","settings-2",[this]{settingsPanel();});l->addWidget(header);
        connectButton(back,[this]{openGallery();});
        editorMiddle=block();middleLayout=row(editorMiddle,0,0);
        canvas=new Canvas;middleLayout->addWidget(canvas,1);l->addWidget(editorMiddle,1);
        // Float above the viewport, not in a full-height column that displaces the canvas.
        rail=block("rail");rail->setParent(canvas);rail->setAttribute(Qt::WA_StyledBackground,true);
        rail->setFixedSize(42,443);railLayout=col(rail,3,0);
        toolGroup=new QButtonGroup(this);toolGroup->setExclusive(true);
        for(int i=0;i<15;++i){auto* b=new RailButton(i);railLayout->addWidget(b,0,Qt::AlignHCenter);toolGroup->addButton(b,i);}
        connect(toolGroup,&QButtonGroup::idClicked,this,[this](int i){selectTool(i);if(i==11)auxPanel("Texto",{"Negrito","Itálico","Contorno"});});
        canvas->resized=[this]{placeRail();};placeRail();
        sizeControls=block("sizeControls");auto* cl=row(sizeControls,6,24);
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
        connect(os,&QSlider::valueChanged,opacityBox,&QSpinBox::setValue);l->addWidget(sizeControls);
        auto* bottom=block("bottomDock");bottom->setFixedHeight(58);auto* b=row(bottom,0,0);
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
        addDock("Camadas","layers",[this]{layersPanel();});
        addDock("Voltar","chevron-left",[this]{openGallery();});l->addWidget(bottom);
        // Preserve access to the existing popup mode without adding a ninth dock button.
        canvas->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(canvas,&QWidget::customContextMenuRequested,this,[this](const QPoint&){if(toolPosition==2&&!barsHidden)toolsPanel();});
        auto shortcut=[&](QString key,std::function<void()> fn){auto* s=new QShortcut(QKeySequence(key),editor);s->setContext(Qt::WidgetWithChildrenShortcut);connect(s,&QShortcut::activated,this,fn);};
        shortcut("T",[this]{toolsPanel();});shortcut("B",[this]{if(canvas->hasFocus())selectTool(4);});shortcut("E",[this]{if(canvas->hasFocus())selectTool(5);});shortcut("L",[this]{layersPanel();});shortcut("C",[this]{colorPanel();});shortcut("Esc",[this]{if(dock->isVisible())closePanel();else openGallery();});
        shortcut("[",[this]{sizeBox->stepDown();});shortcut("]",[this]{sizeBox->stepUp();});
    }
    bool panelToggle(const QString& name){if(activePanel==name&&dock->isVisible()){closePanel();return true;}return false;}
    void updateSwatch(){if(colorDock){QPixmap p(28,28);p.fill(Qt::transparent);QPainter q(&p);q.setRenderHint(QPainter::Antialiasing);q.setBrush(currentColor);q.setPen(QPen(Qt::white,1.5));q.drawRoundedRect(QRectF(2,2,24,24),5,5);colorDock->setIcon(QIcon(p));colorDock->setIconSize({28,28});}}
    void toolsPanel(){
        if(panelToggle("Ferramentas"))return;auto* w=block("panel");auto* l=col(w,12);auto* g=new QGridLayout;g->setSpacing(6);
        for(int i=0;i<15;++i){auto* b=new QToolButton;b->setIcon(icon(tools[i].glyph));b->setIconSize({25,25});b->setText(QString::fromUtf8(tools[i].name));b->setToolTip(b->text());b->setToolButtonStyle(columns==1?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonTextUnderIcon);b->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);b->setMinimumHeight(34);b->setCheckable(true);b->setChecked(i==activeTool);g->addWidget(b,i/columns,i%columns);connectButton(b,[this,i]{selectTool(i);closePanel();});}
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
    void updateLayers(){canvas->update();}
    void layersPanel(bool force=false){
        if(!force&&panelToggle("Camadas"))return;
        auto* w=block("panel");auto* l=col(w,12,8);auto* top=row();top->addWidget(label(QString("%1 camadas").arg(document.layers.size()),"heading"));top->addStretch();
        auto* add=tool("Adicionar camada","plus");auto* del=tool("Excluir camada","minus");del->setEnabled(document.layers.size()>1);top->addWidget(add);top->addWidget(del);l->addLayout(top);
        auto* list=new QListWidget;list->setSpacing(3);l->addWidget(list,1);
        auto* props=block();auto* pl=col(props,0,7);auto* op=new QSpinBox;op->setRange(0,100);op->setSuffix("%");auto* slider=new QSlider(Qt::Horizontal);slider->setRange(0,100);
        auto* opacityRow=row();opacityRow->addWidget(label("Opacidade"));opacityRow->addWidget(slider,1);opacityRow->addWidget(op);pl->addLayout(opacityRow);
        auto* blend=new QComboBox;blend->addItems(blendModes);auto* form=new QFormLayout;form->addRow("Mesclagem",blend);pl->addLayout(form);
        auto* clip=new QCheckBox("Recorte");auto* alpha=new QCheckBox("Bloqueio alfa");auto* lock=new QCheckBox("Bloquear");auto* checks=row();checks->addWidget(clip);checks->addWidget(alpha);pl->addLayout(checks);pl->addWidget(lock);
        auto* rename=button("Renomear camada");pl->addWidget(rename);
        auto* background=new QComboBox;background->addItems({"Branco","Transparente claro","Transparente escuro"});background->setCurrentIndex(document.background);auto* bgform=new QFormLayout;bgform->addRow("Fundo",background);pl->addLayout(bgform);l->addWidget(props);
        auto sync=[=]{auto& a=document.get(document.active);QSignalBlocker b1(op),b2(slider),b3(blend),b4(clip),b5(alpha),b6(lock);op->setValue(a.opacity);slider->setValue(a.opacity);blend->setCurrentIndex(a.blend);clip->setChecked(a.clip);alpha->setChecked(a.alpha);lock->setChecked(a.locked);};
        auto populate=[=]{
            QSignalBlocker guard(list);list->clear();auto* selection=new QListWidgetItem("Camada de seleção (visual)",list);selection->setFlags(Qt::NoItemFlags);selection->setSizeHint({230,34});
            for(auto it=document.layers.rbegin();it!=document.layers.rend();++it){const int id=it->id;auto* item=new QListWidgetItem(list);item->setData(Qt::UserRole,id);item->setSizeHint({250,48});
                auto* cell=block("layerCell");auto* cr=row(cell,4,6);auto* eye=tool(it->visible?"Visibilidade (segure para Solo)":"Oculta (segure para Solo)","eye");eye->setCheckable(true);eye->setChecked(it->visible);eye->setFixedSize(35,35);cr->addWidget(eye);
                auto* thumb=label("");thumb->setFixedSize(32,32);thumb->setStyleSheet("background:#e4e9ef;border:1px solid #8090a2;border-radius:3px;");cr->addWidget(thumb);
                auto* title=button(QString::fromStdWString(it->name)+(document.solo==id?" • Solo":""));title->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);cr->addWidget(title,1);auto* solo=button("S");solo->setToolTip("Alternar Solo");solo->setFixedWidth(30);cr->addWidget(solo);list->setItemWidget(item,cell);
                if(id==document.active)list->setCurrentItem(item);
                connectButton(title,[=]{document.active=id;list->setCurrentItem(item);sync();});
                auto started=std::make_shared<QElapsedTimer>();connect(eye,&QAbstractButton::pressed,w,[started]{started->start();});connectButton(eye,[=]{if(started->isValid()&&started->elapsed()>=500)document.toggleSolo(id);else document.toggle(id);layersPanel(true);});
                connectButton(solo,[=]{document.toggleSolo(id);layersPanel(true);});
            }sync();};
        connect(list,&QListWidget::currentItemChanged,w,[=](QListWidgetItem* item){if(item&&item->data(Qt::UserRole).isValid()){document.active=item->data(Qt::UserRole).toInt();sync();}});
        connectButton(add,[=]{document.add();layersPanel(true);});connectButton(del,[=]{document.erase();layersPanel(true);});
        connect(slider,&QSlider::valueChanged,op,&QSpinBox::setValue);connect(op,&QSpinBox::valueChanged,w,[=](int v){document.get(document.active).opacity=v;slider->setValue(v);});
        connect(blend,&QComboBox::currentIndexChanged,w,[=](int v){document.get(document.active).blend=v;});
        connect(clip,&QCheckBox::toggled,w,[=](bool v){document.get(document.active).clip=v;});connect(alpha,&QCheckBox::toggled,w,[=](bool v){document.get(document.active).alpha=v;});connect(lock,&QCheckBox::toggled,w,[=](bool v){document.get(document.active).locked=v;});
        connect(background,&QComboBox::currentIndexChanged,w,[=](int v){document.background=v;canvas->update();});
        connectButton(rename,[=]{bool ok;auto& a=document.get(document.active);auto s=QInputDialog::getText(this,"Renomear camada","Nome",QLineEdit::Normal,QString::fromStdWString(a.name),&ok).trimmed();if(ok&&!s.isEmpty()&&s.size()<=80){a.name=s.toStdWString();layersPanel(true);}});
        populate();showPanel("Camadas",w,385);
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
    QMap<QString,QSet<QString>> auxSettings;
    void auxPanel(QString name,QStringList options,bool slider=false){
        if(panelToggle(name))return;auto* w=block("panel");auto* l=col(w,14,10);
        for(auto& option:options){auto* check=new QCheckBox(option);check->setChecked(auxSettings[name].contains(option));l->addWidget(check);connect(check,&QCheckBox::toggled,w,[=](bool v){if(v)auxSettings[name].insert(option);else auxSettings[name].remove(option);});}
        if(slider){auto* n=new QSpinBox;n->setRange(0,100);n->setValue(auxSettings[name].contains("Intensidade")?100:0);l->addWidget(n);connect(n,&QSpinBox::valueChanged,w,[=](int v){if(v)auxSettings[name].insert("Intensidade");else auxSettings[name].remove("Intensidade");});}
        auto* note=label("Ajustes de interface; não processam pixels.","muted");note->setWordWrap(true);l->addWidget(note);l->addStretch();showPanel(name,w,300);
    }
public:
    MainWindow(){
        setWindowTitle("Paint Interface");resize(1280,820);setMinimumSize(875,710);setDockOptions(QMainWindow::AllowNestedDocks|QMainWindow::AnimatedDocks);statusBar()->setSizeGripEnabled(true);
        pages=new QStackedWidget;setCentralWidget(pages);
        dock=new QDockWidget("Painel",this);dock->setAllowedAreas(Qt::LeftDockWidgetArea|Qt::RightDockWidgetArea);dock->setFeatures(QDockWidget::DockWidgetClosable|QDockWidget::DockWidgetMovable|QDockWidget::DockWidgetFloatable);addDockWidget(Qt::RightDockWidgetArea,dock);dock->hide();
        referenceDock=new QDockWidget("Referência",this);auto* refCanvas=new Canvas;refCanvas->doc=&document;refCanvas->setMinimumSize(170,150);referenceDock->setWidget(refCanvas);referenceDock->setAllowedAreas(Qt::RightDockWidgetArea|Qt::LeftDockWidgetArea);addDockWidget(Qt::RightDockWidgetArea,referenceDock);referenceDock->hide();
        buildHome();buildGallery();buildEditor();pages->addWidget(home);pages->addWidget(galleryPage);pages->addWidget(editor);pages->setCurrentWidget(home);
        QSettings prefs("SrTristeSad","PaintInterface");toolPosition=std::clamp(prefs.value("toolPosition",0).toInt(),0,2);columns=std::clamp(prefs.value("popupColumns",3).toInt(),1,3);showTips=prefs.value("tips",true).toBool();canvas->invert=prefs.value("invertWheel",false).toBool();undoMessage=prefs.value("undoMessage",true).toBool();updateRail();refreshGallery();
    }
    // Smoke checks for CI: exercise the real screen construction and panel layout.
    bool smoke(){
        openGallery();newCanvas();QApplication::processEvents();
        if(activePanel!="Nova tela"||!dock->isVisible())return false;
        int id=gallery.add(L"Teste",false,1000,800);openDocument(id);QApplication::processEvents();
        if(pages->currentWidget()!=editor||document.layers.size()!=1)return false;
        // Check the actual floating rail's geometry and its existing position setting.
        int previousPosition=toolPosition;toolPosition=0;updateRail();QApplication::processEvents();
        if(rail->parentWidget()!=canvas||rail->width()!=42||rail->height()!=443||!rail->isVisible()||
            rail->x()!=6||std::abs(rail->geometry().center().y()-canvas->rect().center().y())>2||
            toolGroup->buttons().size()!=15)return false;
        toolPosition=1;updateRail();if(rail->geometry().right()!=canvas->width()-7)return false;
        toolPosition=2;updateRail();if(rail->isVisible())return false;
        toolPosition=previousPosition;updateRail();
        quickToggle->click();if(activeTool!=5)return false;
        quickToggle->click();if(activeTool!=4)return false;
        hideDock->click();QApplication::processEvents();
        if(!barsHidden||editorHeader->isVisible()||sizeControls->isVisible()||rail->isVisible()||!hideDock->isVisible())return false;
        hideDock->click();QApplication::processEvents();
        if(barsHidden||!editorHeader->isVisible()||!sizeControls->isVisible())return false;
        for(auto f:{&MainWindow::brushPanel,&MainWindow::colorPanel,&MainWindow::viewPanel,&MainWindow::settingsPanel,&MainWindow::toolsPanel}){(this->*f)();QApplication::processEvents();if(!dock->isVisible())return false;}
        layersPanel();document.add();layersPanel(true);QApplication::processEvents();if(document.layers.size()!=2)return false;
        closePanel();openGallery();QApplication::processEvents();return pages->currentWidget()==galleryPage;
    }
};

int main(int argc,char** argv){
    QApplication app(argc,argv);app.setStyle("Fusion");app.setFont(QFont("Segoe UI",10));
    app.setStyleSheet(R"QSS(
      QWidget { background:#1b283a; color:#e9eff8; }
      QMainWindow, QStackedWidget { background:#172336; }
      #home { background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #314764,stop:1 #131c2d); }
      #brand { font-size:54px; font-weight:700; background:transparent; }
      #homeSubtitle { color:#b2c0d3; font-size:15px; background:transparent; }
      #chrome { background:#172335; }
      #rail { background:rgba(16,24,39,209); border:0; border-radius:8px; }
      #rail QToolButton { background:transparent; border:0; padding:0; }
      #editor, #sizeControls { background:#dce2ea; }
      #bottomDock { background:rgba(16,24,39,224); }
      #dockCell, #bottomDock QToolButton, #sizeControls QToolButton { background:transparent; border:0; }
      #bottomDock QToolButton:hover { background:rgba(255,255,255,26); border-radius:6px; }
      #bottomDock QToolButton:pressed { background:rgba(255,255,255,44); border-radius:6px; }
      #sizeControls QToolButton:hover { background:rgba(36,50,69,20); border-radius:4px; }
      #sizeControls #compactValue { color:#243245; background:transparent; border:0; padding:0; font-size:14px; }
      #sizeControls #compactValue:focus { background:#f1f4f8; border:0; }
      #sizeControls QSlider { background:transparent; }
      #sizeControls QSlider::groove:horizontal { height:5px; border-radius:2px; background:#8995a4; }
      #sizeControls QSlider::sub-page:horizontal { border-radius:2px; background:#344154; }
      #sizeControls QSlider::handle:horizontal { width:13px; margin:-4px 0; border:0; border-radius:6px; background:#344154; }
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
    return app.exec();
}



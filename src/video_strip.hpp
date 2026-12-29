#pragma once
#include <QtWidgets>
#include <cmath>
#include <functional>
#include <algorithm>

// Timeline view only. All edits are committed by MainWindow after validation;
// dragging paints a temporary preview and never mutates a project mid-gesture.
class VideoStrip final:public QWidget {
public:
    struct Clip { int start=0,length=1;QString title;QImage image;bool missing=false; };
    struct Lane { QString name;bool audio=false; QVector<Clip> clips; };
    QVector<Lane> lanes;
    int playhead=0,selectedLane=0,selectedClip=0,total=1;
    bool playing=false;
    std::function<void(int,int)> selectClip;
    std::function<void(int)> scrub;
    std::function<void(int,int)> options;
    std::function<void(int,int,int,int,int,int)> edit; // from lane, index, to lane, start, length, left trim
    std::function<void(int)> resizeHeight;
    std::function<void()> stopPlayback;
    int startTick=0;double scale=1.8;int firstLane=0;
    // Fit short sequences without changing their timing or manual zoom controls.
    void resetView(int duration){startTick=0;firstLane=0;scale=std::clamp(520.0/std::max(1,duration),1.8,12.0);}
    explicit VideoStrip(QWidget* parent=nullptr):QWidget(parent){
        setMinimumHeight(83);setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);
        setToolTip("Arraste os clipes ou suas bordas. Ctrl + roda: zoom. Roda: rolar. Arraste a régua verticalmente para ajustar a altura.");
    }
    void setHead(int tick,bool follow=false){playhead=std::clamp(tick,0,std::max(0,total-1));if(follow&&(xAt(playhead)>width()-10||xAt(playhead)<labelWidth))startTick=std::max(0,playhead-int((width()-labelWidth)/scale/2));update();}
    void revealLane(int lane){if(lane<firstLane)firstLane=lane;else if(lane>=firstLane+visibleLanes())firstLane=std::max(0,lane-visibleLanes()+1);}
protected:
    static constexpr int labelWidth=108,ruler=24,laneHeight=36;
    QPoint origin;int from=-1,index=-1,mode=0,originalStart=0,originalLength=1,dragLane=-1,dragStart=0,dragLength=1,lastY=0;
    bool moved=false;
    int visibleLanes()const{return std::max(1,(height()-ruler)/laneHeight);}
    double xAt(int tick)const{return labelWidth+(tick-startTick)*scale;}
    int tickAt(double x)const{return std::clamp(startTick+int(std::lround((x-labelWidth)/scale)),0,36000);}
    int laneAt(double y)const{return y<ruler?-1:std::clamp(firstLane+int(y-ruler)/laneHeight,0,std::max(0,int(lanes.size())-1));}
    QRectF clipRect(int lane,const Clip& c)const{return {xAt(c.start),double(ruler+(lane-firstLane)*laneHeight+3),std::max(1.0,c.length*scale),laneHeight-6.0};}
    int hit(int lane,QPointF p)const{if(lane<0||lane>=lanes.size()||p.x()<labelWidth)return -1;for(int i=0;i<lanes[lane].clips.size();++i)if(clipRect(lane,lanes[lane].clips[i]).contains(p))return i;return -1;}
    int snap(int tick,int exceptLane,int exceptIndex)const{
        int best=tick;double d=8.0/scale;auto near=[&](int p){if(std::abs(p-tick)<=d){d=std::abs(p-tick);best=p;}};
        near(0);near(playhead);for(int l=0;l<lanes.size();++l)for(int c=0;c<lanes[l].clips.size();++c)if(l!=exceptLane||c!=exceptIndex){const auto& x=lanes[l].clips[c];near(x.start);near(x.start+x.length);}return best;
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),QColor("#192331"));p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.fillRect(QRect(0,0,width(),ruler),QColor("#303c4c"));
        p.setFont(QFont(font().family(),9));p.setPen(QColor("#d2dce8"));p.drawText(QRect(8,0,labelWidth-14,ruler),Qt::AlignVCenter|Qt::AlignLeft,"Faixas");
        // Track backgrounds precede the time grid so vertical marks remain visible.
        p.save();p.setClipRect(QRect(labelWidth,0,std::max(0,width()-labelWidth),height()));
        for(int l=firstLane;l<lanes.size();++l){
            int y=ruler+(l-firstLane)*laneHeight;if(y>=height())break;
            p.fillRect(QRect(labelWidth,y,width()-labelWidth,laneHeight),QColor(l%2?"#263344":"#1d2a3a"));
            p.setPen(QColor("#3b4a5d"));p.drawLine(labelWidth,y+laneHeight-1,width(),y+laneHeight-1);
        }
        int interval=1;for(int n:{1,5,10,15,30,60,120,300,600,1800,3600})if(n*scale>=64){interval=n;break;}else interval=n;
        for(int t=(startTick/interval)*interval;t<=tickAt(width())+interval;t+=interval){
            double x=xAt(t);p.setPen(QColor("#3d4b5d"));p.drawLine(QPointF(x,ruler),QPointF(x,height()));
            p.setPen(QColor("#8091a5"));p.drawLine(QPointF(x,ruler-5),QPointF(x,ruler));
            p.setPen(QColor("#d2dce8"));p.drawText(QPointF(x+4,15),QString::number(t/60.0,'f',interval<60?2:0)+"s");
        }
        for(int l=firstLane;l<lanes.size();++l){
            int y=ruler+(l-firstLane)*laneHeight;if(y>=height())break;
            for(int i=0;i<lanes[l].clips.size();++i){
                const auto& c=lanes[l].clips[i];const auto hitRect=clipRect(l,c);if(hitRect.right()<labelWidth||hitRect.left()>width())continue;
                // The visual spacing does not alter the hit rectangle or trim position.
                auto r=hitRect;if(r.width()>4)r.adjust(.5,0,-.5,0);
                bool selected=l==selectedLane&&i==selectedClip;
                p.setBrush(QColor(c.missing?"#87515a":lanes[l].audio?selected?"#5a8990":"#426d74":selected?"#7690a7":"#506780"));
                p.setPen(QPen(QColor(selected?"#e1e8ef":"#657b90"),selected?1.5:1));p.drawRoundedRect(r,3,3);
                if(r.width()<8)continue;
                p.save();p.setClipRect(r.adjusted(2,1,-2,-1),Qt::IntersectClip);
                auto content=r.adjusted(5,2,-5,-2);
                if(!lanes[l].audio&&!c.image.isNull()&&content.width()>=28){
                    QSizeF imageSize=c.image.size();imageSize.scale(QSizeF(std::min(content.width(),39.0),content.height()),Qt::KeepAspectRatio);
                    QRectF thumb(QPointF(content.left(),content.center().y()-imageSize.height()/2),imageSize);
                    p.fillRect(thumb,QColor("#eef2f6"));p.drawImage(thumb,c.image);content.setLeft(thumb.right()+5);
                }
                if(content.width()>12){
                    p.setPen(Qt::white);p.drawText(content,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(c.title,Qt::ElideRight,int(content.width())));
                }
                if(selected&&r.width()>=24){
                    p.setPen(QPen(QColor("#e1e8ef"),1));p.drawLine(QPointF(r.right()-3,r.center().y()-4),QPointF(r.right()-3,r.center().y()+4));
                    if(lanes[l].audio)p.drawLine(QPointF(r.left()+3,r.center().y()-4),QPointF(r.left()+3,r.center().y()+4));
                }
                p.restore();
            }
        }
        if(moved&&from>=0&&index>=0&&dragLane>=0){Clip c;c.start=dragStart;c.length=dragLength;p.setPen(QPen(QColor("#ecf1f5"),2,Qt::DashLine));p.setBrush(Qt::NoBrush);p.drawRoundedRect(clipRect(dragLane,c),3,3);}
        const double x=xAt(playhead);p.setPen(QPen(QColor("#ff806c"),2));p.drawLine(QPointF(x,ruler-4),QPointF(x,height()));
        p.setPen(Qt::NoPen);p.setBrush(QColor("#ff806c"));QPolygonF marker;marker<<QPointF(x-5,ruler-6)<<QPointF(x+5,ruler-6)<<QPointF(x,ruler+1);p.drawPolygon(marker);p.restore();
        for(int l=firstLane;l<lanes.size();++l){int y=ruler+(l-firstLane)*laneHeight;if(y>=height())break;
            bool selected=l==selectedLane;p.fillRect(QRect(0,y,labelWidth,laneHeight),QColor(selected?"#41576b":"#263344"));
            p.fillRect(QRect(0,y,3,laneHeight-1),QColor(selected?"#a2bbd4":lanes[l].audio?"#426d74":"#506780"));
            p.setPen(QColor("#dce5ee"));p.drawText(QRect(9,y,labelWidth-15,laneHeight),Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(lanes[l].name,Qt::ElideRight,labelWidth-15));
            p.setPen(QColor("#3b4a5d"));p.drawLine(0,y+laneHeight-1,labelWidth,y+laneHeight-1);}
        p.setPen(QColor("#526379"));p.drawLine(labelWidth,0,labelWidth,height());
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(playing){if(stopPlayback)stopPlayback();e->accept();return;}
        origin=e->position().toPoint();lastY=origin.y();moved=false;from=laneAt(origin.y());index=hit(from,origin);mode=0;
        if(e->button()==Qt::RightButton){if(from>=0&&options)options(from,index);return;}
        if(e->button()!=Qt::LeftButton)return;
        if(origin.y()<ruler){mode=4;if(scrub)scrub(tickAt(origin.x()));return;}
        if(from<0)return;
        if(selectClip)selectClip(from,index);
        if(index<0){if(origin.x()>=labelWidth&&scrub)scrub(tickAt(origin.x()));return;}
        const auto c=lanes[from].clips[index];const auto r=clipRect(from,c);
        originalStart=dragStart=c.start;originalLength=dragLength=c.length;dragLane=from;
        mode=std::abs(origin.x()-r.right())<5?2:lanes[from].audio&&std::abs(origin.x()-r.left())<5?3:1;
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        if(!(e->buttons()&Qt::LeftButton)||mode==0)return;
        auto pos=e->position().toPoint();if(mode==4){if(std::abs(pos.y()-origin.y())>7&&resizeHeight){resizeHeight(lastY-pos.y());lastY=pos.y();}else if(scrub)scrub(tickAt(pos.x()));return;}
        if((pos-origin).manhattanLength()>4)moved=true;if(!moved||from<0||index<0)return;
        int delta=int(std::lround((pos.x()-origin.x())/scale));dragLane=from;dragLength=originalLength;dragStart=originalStart;
        if(mode==1){int l=laneAt(pos.y());if(l>=0&&l<lanes.size()&&lanes[l].audio==lanes[from].audio)dragLane=l;dragStart=std::clamp(snap(originalStart+delta,from,index),0,36000-originalLength);}
        else if(mode==2)dragLength=std::max(1,snap(originalStart+originalLength+delta,from,index)-originalStart);
        else if(mode==3){dragStart=std::clamp(snap(originalStart+delta,from,index),0,originalStart+originalLength-1);dragLength=originalStart+originalLength-dragStart;}
        update();
    }
    void mouseReleaseEvent(QMouseEvent*)override{
        if(moved&&mode>=1&&mode<=3&&edit)edit(from,index,dragLane,dragStart,dragLength,mode==3?dragStart-originalStart:0);
        mode=0;moved=false;update();
    }
    void mouseDoubleClickEvent(QMouseEvent* e)override{int l=laneAt(e->position().y());if(l>=0&&options)options(l,hit(l,e->position()));}
    void wheelEvent(QWheelEvent* e)override{
        int delta=e->angleDelta().y();if(e->modifiers()&Qt::ControlModifier){int tick=tickAt(e->position().x());scale=std::clamp(scale*(delta>0?1.25:.8),.15,18.0);startTick=std::max(0,tick-int((e->position().x()-labelWidth)/scale));}
        else if(e->modifiers()&Qt::ShiftModifier)firstLane=std::clamp(firstLane-(delta>0?1:-1),0,std::max(0,int(lanes.size())-visibleLanes()));
        else startTick=std::clamp(startTick-int(delta/120.0*80/scale),0,std::max(0,total-1));
        update();e->accept();
    }
};

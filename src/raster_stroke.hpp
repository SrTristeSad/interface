#pragma once

#include <QImage>
#include <QPainter>
#include <QPolygonF>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QRectF>
#include <algorithm>
#include <cmath>

namespace paint::raster {

// Compose against the pre-gesture pixels, not against each preceding dab.
// This keeps the requested opacity constant even when a stroke doubles back.
inline QImage composite(const QImage& base, const QImage& ink, const QImage& selection,
                        bool erase, bool alphaLock) {
    if (base.isNull() || ink.isNull() || base.size()!=ink.size() || (erase && alphaLock)) return base;
    QImage overlay=ink.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (!selection.isNull()) {
        QPainter clip(&overlay);
        clip.setRenderHint(QPainter::SmoothPixmapTransform);
        clip.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        clip.drawImage(overlay.rect(),selection);
    }
    QImage result=base.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&result);
    painter.setCompositionMode(erase ? QPainter::CompositionMode_DestinationOut :
        alphaLock ? QPainter::CompositionMode_SourceAtop : QPainter::CompositionMode_SourceOver);
    painter.drawImage(QPoint(),overlay);
    painter.end();
    return result;
}

class Stroke {
    QImage base_, coverage_, selection_;
    QColor color_;
    double width_=1;
    bool erase_=false, alphaLock_=false;
public:
    bool begin(const QImage& base, const QImage& selection, QColor color, double width,
               bool erase, bool alphaLock) {
        clear();
        if (base.isNull() || width<=0 || !std::isfinite(width) || (erase && alphaLock)) return false;
        base_=base.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        coverage_=QImage(base.size(),QImage::Format_ARGB32_Premultiplied);
        if (coverage_.isNull()) { clear(); return false; }
        coverage_.fill(Qt::transparent);
        if (!selection.isNull()) selection_=selection.size()==base.size()?selection:
            selection.scaled(base.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        color_=color; width_=width; erase_=erase; alphaLock_=alphaLock;
        return true;
    }
    void clear(){base_={};coverage_={};selection_={};}
    bool active()const{return !base_.isNull();}
    bool segment(QImage& target,QPointF from,QPointF to) {
        if (!active() || target.size()!=base_.size() || !std::isfinite(from.x()) ||
            !std::isfinite(from.y()) || !std::isfinite(to.x()) || !std::isfinite(to.y())) return false;
        const double pad=width_/2+2;
        const QRect dirty=QRectF(from,to).normalized().adjusted(-pad,-pad,pad,pad).toAlignedRect().intersected(base_.rect());
        if(dirty.isEmpty()) return false;
        {
            QPainter p(&coverage_);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::white,width_,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(from==to){p.setPen(Qt::NoPen);p.setBrush(Qt::white);p.drawEllipse(to,width_/2,width_/2);}
            else p.drawLine(from,to);
        }
        QImage ink(dirty.size(),QImage::Format_ARGB32_Premultiplied);
        ink.fill(color_);
        {
            QPainter p(&ink);p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            p.drawImage(ink.rect(),coverage_,dirty);
        }
        const auto patch=composite(base_.copy(dirty),ink,selection_.isNull()?QImage():selection_.copy(dirty),erase_,alphaLock_);
        QPainter p(&target);p.setCompositionMode(QPainter::CompositionMode_Source);p.drawImage(dirty.topLeft(),patch);
        return true;
    }
};

inline QImage polygonInk(QSize size,const QPolygonF& points,QColor color){
    if(points.size()<3)return {};
    QImage result(size,QImage::Format_ARGB32_Premultiplied);if(result.isNull())return {};
    result.fill(Qt::transparent);QPainter p(&result);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);p.setBrush(color);p.drawPolygon(points);return result;
}
inline QImage gradientInk(QSize size,QPointF from,QPointF to,QColor first,QColor last,bool radial){
    const double length=std::hypot(to.x()-from.x(),to.y()-from.y());
    if(length<.01||!std::isfinite(length))return {};
    QImage result(size,QImage::Format_ARGB32_Premultiplied);if(result.isNull())return {};
    result.fill(Qt::transparent);QPainter p(&result);
    if(radial){QRadialGradient g(from,length);g.setColorAt(0,first);g.setColorAt(1,last);p.fillRect(result.rect(),g);}
    else{QLinearGradient g(from,to);g.setColorAt(0,first);g.setColorAt(1,last);p.fillRect(result.rect(),g);}
    return result;
}
} // namespace paint::raster

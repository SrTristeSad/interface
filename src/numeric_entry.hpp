#pragma once

#include <QtWidgets>
#include <QPointer>
#include <QRegularExpression>
#include <QScreen>
#include <QMouseEvent>
#include <QKeyEvent>
#include <functional>
#include <algorithm>
#include <cmath>

// A single numeric-entry interaction for every editor panel and creation dialog.
// The underlying spin box remains the source of truth (range, precision, signals).
class NumericEntryPopup final : public QWidget {
    QVector<QPointer<QAbstractSpinBox>> fields;
    int index=0;
    QLineEdit* entry=nullptr;
    QLabel* caption=nullptr;
    QPushButton *decimal=nullptr,*sign=nullptr,*next=nullptr;

    QAbstractSpinBox* field() const {
        return index>=0&&index<fields.size()?fields[index].data():nullptr;
    }
    static bool available(QAbstractSpinBox* f) {
        return f&&f->isVisible()&&f->isEnabled()&&!f->isReadOnly();
    }
    int following() const {
        for(int i=index+1;i<fields.size();++i)if(available(fields[i]))return i;
        return -1;
    }
    QPushButton* key(const QString& text,const QString& name,const std::function<void()>& action) {
        auto* b=new QPushButton(text,this);
        b->setObjectName(name);b->setFocusPolicy(Qt::NoFocus);b->setCursor(Qt::PointingHandCursor);
        b->setMinimumSize(46,36);connect(b,&QPushButton::clicked,this,action);
        return b;
    }
    void place() {
        auto* target=field();if(!available(target)){close();return;}
        const QRect anchor(target->mapToGlobal(QPoint(0,0)),target->size());
        QScreen* screen=QGuiApplication::screenAt(anchor.center());
        if(!screen)screen=QGuiApplication::primaryScreen();
        if(!screen)return;
        const auto bounds=screen->availableGeometry();
        int x=anchor.center().x()-width()/2;
        int y=anchor.top()-height()-8;
        if(y<bounds.top()+4)y=anchor.bottom()+8;
        x=std::clamp(x,bounds.left()+4,std::max(bounds.left()+4,bounds.right()-width()-3));
        y=std::clamp(y,bounds.top()+4,std::max(bounds.top()+4,bounds.bottom()-height()-3));
        move(x,y);
    }
    void load() {
        auto* target=field();if(!available(target)){close();return;}
        QString value,title=target->accessibleName();bool fraction=false,negative=false;
        if(auto* v=qobject_cast<QDoubleSpinBox*>(target)){
            value=QString::number(v->value(),'f',v->decimals());fraction=v->decimals()>0;negative=v->minimum()<0;
            if(title.isEmpty())title=v->suffix().trimmed();
        }else if(auto* v=qobject_cast<QSpinBox*>(target)){
            value=QString::number(v->value());negative=v->minimum()<0;
            if(title.isEmpty())title=v->suffix().trimmed();
        }
        caption->setText(title);
        caption->setVisible(!title.isEmpty());
        decimal->setVisible(fraction);sign->setVisible(negative);next->setVisible(following()>=0);
        entry->setStyleSheet({});entry->setText(value);
        adjustSize();place();entry->setFocus(Qt::OtherFocusReason);entry->selectAll();
    }
    bool apply() {
        auto* target=field();if(!available(target)){close();return false;}
        QString value=entry->text().trimmed();value.replace(',','.');
        bool ok=false;const double number=value.toDouble(&ok);
        // No scientific notation, separators, NaN or overflow; decimal comma is accepted.
        static const QRegularExpression numberPattern(QStringLiteral("^[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)$"));
        if(!ok||!std::isfinite(number)||!numberPattern.match(value).hasMatch()){
            entry->setStyleSheet("border:1px solid #ff806c;");entry->setFocus();return false;
        }
        if(auto* v=qobject_cast<QDoubleSpinBox*>(target)){
            v->setValue(std::clamp(number,v->minimum(),v->maximum()));
        }else if(auto* v=qobject_cast<QSpinBox*>(target)){
            if(value.contains('.')){entry->setStyleSheet("border:1px solid #ff806c;");entry->setFocus();return false;}
            v->setValue(int(std::clamp(number,double(v->minimum()),double(v->maximum()))));
        }else return false;
        return true;
    }
    void confirm(bool advance) {
        if(!apply()||!isVisible())return;
        if(advance){const int n=following();if(n>=0){index=n;load();return;}}
        close();
    }
protected:
    bool eventFilter(QObject* watched,QEvent* e) override {
        if(watched==entry&&e->type()==QEvent::KeyPress){
            const int k=static_cast<QKeyEvent*>(e)->key();
            if(k==Qt::Key_Escape){close();return true;}
            if(k==Qt::Key_Return||k==Qt::Key_Enter){confirm(false);return true;}
            if(k==Qt::Key_Tab){confirm(true);return true;}
        }
        return QWidget::eventFilter(watched,e);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(!rect().contains(e->position().toPoint())){
            setAttribute(Qt::WA_NoMouseReplay);close();e->accept();return;
        }
        QWidget::mousePressEvent(e);
    }
public:
    explicit NumericEntryPopup(QAbstractSpinBox* target,QWidget* scope)
        :QWidget(target->window(),Qt::Popup|Qt::FramelessWindowHint) {
        setObjectName("numericEntry");setAttribute(Qt::WA_DeleteOnClose);setAttribute(Qt::WA_StyledBackground);
        setAttribute(Qt::WA_NoMouseReplay);
        setStyleSheet(R"QSS(
          #numericEntry { background:#303c4c; border:1px solid #596b80; border-radius:9px; }
          #numericEntry QLabel { background:transparent; color:#e9eff8; }
          #numericEntry #numericCaption { color:#acbbcd; font-size:11px; }
          #numericEntry QLineEdit { background:#172336; border:1px solid #52657a; border-radius:5px; color:#f5f7fa; font-size:22px; padding:4px; selection-background-color:#ff806c; selection-color:#172336; }
          #numericEntry QPushButton { color:#e9eff8; background:#202d3e; border:1px solid #43566d; border-radius:5px; font-size:15px; padding:3px; }
          #numericEntry QPushButton:hover { background:#506780; }
          #numericEntry QPushButton:pressed { background:#6a8199; }
          #numericEntry #numericConfirm { background:#ff806c; color:#172336; border:1px solid #ffad9f; font-weight:600; }
        )QSS");
        if(scope)for(auto* f:scope->findChildren<QAbstractSpinBox*>())if(available(f)&&(qobject_cast<QSpinBox*>(f)||qobject_cast<QDoubleSpinBox*>(f)))fields.append(f);
        index=-1;for(int i=0;i<fields.size();++i)if(fields[i].data()==target){index=i;break;}
        if(index<0){fields.prepend(target);index=0;}
        auto* root=new QVBoxLayout(this);root->setContentsMargins(9,8,9,9);root->setSpacing(5);
        auto* title=new QLabel("Entrada numérica",this);root->addWidget(title);
        caption=new QLabel(this);caption->setObjectName("numericCaption");caption->setWordWrap(true);root->addWidget(caption);
        auto* input=new QHBoxLayout;input->setSpacing(4);root->addLayout(input);
        entry=new QLineEdit(this);entry->setObjectName("numericText");entry->setAccessibleName("Valor numérico");
        entry->setAlignment(Qt::AlignRight);entry->setMaxLength(24);entry->setMinimumWidth(125);entry->installEventFilter(this);input->addWidget(entry,1);
        auto* clear=key("×","numericClear",[this]{entry->clear();});clear->setMinimumSize(33,36);
        clear->setToolTip("Limpar valor");input->addWidget(clear);
        auto* grid=new QGridLayout;grid->setSpacing(4);root->addLayout(grid);
        const QString digits="789456123";
        for(int i=0;i<digits.size();++i){const QString digit=digits.mid(i,1);grid->addWidget(key(digit,"numericDigit"+digit,[this,digit]{entry->insert(digit);}),i/3,i%3);}
        auto* back=key("","numericBackspace",[this]{entry->backspace();});
        back->setIcon(QIcon(":/assets/icons/svg/delete.svg"));back->setIconSize(QSize(20,20));
        back->setAccessibleName("Apagar dígito");back->setToolTip("Apagar dígito");grid->addWidget(back,0,3);
        sign=key("±","numericSign",[this]{QString s=entry->text();if(s.startsWith('-'))s.remove(0,1);else s.prepend('-');entry->setText(s);entry->setCursorPosition(s.size());});
        sign->setToolTip("Alternar sinal");grid->addWidget(sign,1,3);
        next=key("","numericNext",[this]{confirm(true);});
        next->setIcon(QIcon(":/assets/icons/svg/arrow-right.svg"));next->setIconSize(QSize(20,20));
        next->setAccessibleName("Próximo campo");next->setToolTip("Próximo campo");grid->addWidget(next,2,3);
        grid->addWidget(key("0","numericDigit0",[this]{entry->insert("0");}),3,0);
        decimal=key(".","numericDecimal",[this]{const QString candidate=entry->text();if(entry->hasSelectedText()||(!candidate.contains('.')&&!candidate.contains(',')))entry->insert(".");});grid->addWidget(decimal,3,1);
        auto* done=key("OK","numericConfirm",[this]{confirm(false);});done->setToolTip("Confirmar valor");grid->addWidget(done,3,2,1,2);
        setMinimumWidth(235);
        connect(entry,&QLineEdit::textChanged,this,[this]{if(!entry->styleSheet().isEmpty())entry->setStyleSheet({});});
        load();show();raise();entry->setFocus();entry->selectAll();
    }
};

// Keep all existing stylesheet geometry; only change slider click semantics.
class DirectSliderStyle final : public QProxyStyle {
public:
    DirectSliderStyle():QProxyStyle(QStringLiteral("Fusion")){}
    int styleHint(QStyle::StyleHint hint,const QStyleOption* opt=nullptr,const QWidget* w=nullptr,QStyleHintReturn* ret=nullptr) const override {
        if(hint==QStyle::SH_Slider_AbsoluteSetButtons)return int(Qt::LeftButton|Qt::MiddleButton);
        if(hint==QStyle::SH_Slider_PageSetButtons)return int(Qt::RightButton);
        return QProxyStyle::styleHint(hint,opt,w,ret);
    }
};

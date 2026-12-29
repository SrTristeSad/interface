#pragma once
#include <algorithm>
#include <stdexcept>
#include <string>
#include <set>
#include <vector>
#include <map>
#include <cmath>
#include <utility>

namespace paint {
struct Item { int id, parent; bool folder; std::wstring name; int width=0,height=0; };
struct Gallery {
    std::vector<Item> items;
    std::set<int> selected, trash;
    int current=0, next=1;
    Item& get(int id) {
        for(auto& item:items) if(item.id==id) return item;
        throw std::out_of_range("item");
    }
    int add(std::wstring name,bool folder,int w=0,int h=0) {
        if(name.find_first_not_of(L" \t\r\n")==std::wstring::npos || name.size()>100 ||
            (!folder&&(w<1||w>16384||h<1||h>16384))) throw std::invalid_argument("item");
        int id=next++; items.push_back({id,current,folder,std::move(name),w,h}); return id;
    }
    void enter(int id) {
        auto& item=get(id);
        if(!item.folder||item.parent!=current) throw std::invalid_argument("folder");
        current=id; selected.clear();
    }
    bool back() {
        selected.clear(); if(!current) return false; current=get(current).parent; return true;
    }
    bool trashed(int id) {
        for(int p=id;p;p=get(p).parent)if(trash.count(p))return true;
        return false;
    }
    bool remove(int id) {if(!id||trashed(id))return false;trash.insert(id);selected.erase(id);return true;}
    bool recover(int id) {return trash.erase(id)>0;}
    bool reorder(int id,int delta) {
        auto from=std::find_if(items.begin(),items.end(),[&](const Item& a){return a.id==id;});
        if(from==items.end()||!delta||trashed(id))return false;
        auto to=from;
        do {if(delta<0){if(to==items.begin())return false;--to;}else{++to;if(to==items.end())return false;}}
        while(to->parent!=from->parent||trashed(to->id));
        std::iter_swap(from,to);return true;
    }
    int duplicate(int id) {
        Item original=get(id);if(original.folder||trashed(id))return 0;
        original.id=next++;original.name=original.name.substr(0,90)+L" cópia";items.push_back(original);return original.id;
    }
    bool canMove(int dest) {
        if(dest && (!get(dest).folder||trashed(dest))) return false;
        for(int id:selected) {
            if(trashed(id))return false;
            for(int p=dest;p;p=get(p).parent) if(p==id) return false;
        }
        return !selected.empty();
    }
    bool move(int dest) {
        if(!canMove(dest)) return false;
        for(int id:selected) get(id).parent=dest;
        selected.clear(); return true;
    }
};
enum LayerKind { RasterLayer, FolderLayer, VectorLayer, AdjustmentLayer, ModelLayer, TextLayer };
struct Layer { int id; std::wstring name; bool visible=true,clip=false,alpha=false,locked=false; int opacity=100,blend=0,kind=RasterLayer; };
struct Document {
    int width=1000,height=1000,next=1,active=0,solo=0,background=0;
    std::vector<Layer> layers;
    std::map<int,bool> before;
    void restore() {
        if(!solo) return;
        for(auto& l:layers) l.visible=before.at(l.id);
        solo=0; before.clear();
    }
    Layer& get(int id) {
        for(auto& l:layers) if(l.id==id) return l;
        throw std::out_of_range("layer");
    }
    const Layer& get(int id) const {
        for(const auto& l:layers) if(l.id==id) return l;
        throw std::out_of_range("layer");
    }
    int add(int kind=RasterLayer) {
        restore();
        auto selected=std::find_if(layers.begin(),layers.end(),[this](const Layer& layer){return layer.id==active;});
        active=next++;Layer layer{active,L"Camada "+std::to_wstring(active)};layer.kind=kind;
        layers.insert(selected==layers.end()?layers.end():selected+1,std::move(layer));return active;
    }
    void erase() {
        restore(); if(layers.size()<=1) return;
        auto it=std::find_if(layers.begin(),layers.end(),[&](auto& l){return l.id==active;});
        auto idx=std::distance(layers.begin(),it); layers.erase(it);
        active=layers[std::min<size_t>(idx,layers.size()-1)].id;
    }
    int duplicate() {
        restore();
        auto it=std::find_if(layers.begin(),layers.end(),[&](const auto& l){return l.id==active;});
        if(it==layers.end())throw std::out_of_range("layer");
        Layer copy=*it; copy.id=next++; copy.name=copy.name.substr(0,72)+L" cópia";
        active=copy.id; layers.insert(it+1,std::move(copy)); return active;
    }
    bool moveLayer(int id,int target) {
        restore();
        auto from=std::find_if(layers.begin(),layers.end(),[&](const auto& l){return l.id==id;});
        auto to=std::find_if(layers.begin(),layers.end(),[&](const auto& l){return l.id==target;});
        if(from==layers.end()||to==layers.end()||from==to)return false;
        if(from<to) std::rotate(from,from+1,to+1);
        else std::rotate(to,from,from+1);
        active=id;return true;
    }
    void toggle(int id) { restore(); auto& l=get(id); l.visible=!l.visible; }
    void toggleSolo(int id) {
        get(id); if(solo==id){restore();return;}
        if(!solo) for(auto& l:layers) before[l.id]=l.visible;
        solo=id; for(auto& l:layers) l.visible=l.id==id;
    }
};
// Frame-by-frame timeline, independent from Qt and the future raster engine.
// Duration is measured in whole ticks at the project's FPS.
enum class PlaybackMode { Loop=0, PingPong=1, Once=2 };
template<class Cel> struct Timeline {
    struct Frame { Cel cel{}; int duration=1; };
    static constexpr int maxFrames=240, maxDuration=600;
    std::vector<Frame> frames;
    int selected=0,fps=12;
    PlaybackMode playback=PlaybackMode::Loop;
    void setFps(int value){fps=std::clamp(value,1,60);}
    void setDuration(int index,int ticks){if(index>=0&&index<int(frames.size()))frames[index].duration=std::clamp(ticks,1,maxDuration);}
    bool select(int index){if(index<0||index>=int(frames.size()))return false;selected=index;return true;}
    bool insert(Cel cel,bool after=true,int duration=1){
        if(frames.size()>=maxFrames)return false;
        const int index=frames.empty()?0:std::clamp(selected+(after?1:0),0,int(frames.size()));
        frames.insert(frames.begin()+index,Frame{std::move(cel),std::clamp(duration,1,maxDuration)});selected=index;return true;
    }
    bool duplicate(){if(frames.empty())return false;const auto copy=frames[selected];return insert(copy.cel,true,copy.duration);}
    bool erase(){if(frames.size()<=1)return false;frames.erase(frames.begin()+selected);selected=std::min(selected,int(frames.size())-1);return true;}
    bool move(int from,int to){
        if(from<0||to<0||from>=int(frames.size())||to>=int(frames.size())||from==to)return false;
        if(from<to)std::rotate(frames.begin()+from,frames.begin()+from+1,frames.begin()+to+1);
        else std::rotate(frames.begin()+to,frames.begin()+from,frames.begin()+from+1);
        if(selected==from)selected=to;
        else if(from<to&&selected>from&&selected<=to)--selected;
        else if(to<from&&selected>=to&&selected<from)++selected;
        return true;
    }
    double seconds()const{long ticks=0;for(const auto& frame:frames)ticks+=frame.duration;return double(ticks)/std::max(1,fps);}
    // Advance a playback cursor without mutating the frame being edited.
    bool advance(int& index,int& direction)const{
        if(frames.empty())return false;
        const int n=int(frames.size());if(n==1)return playback!=PlaybackMode::Once;
        int next=index+direction;
        if(next>=0&&next<n){index=next;return true;}
        if(playback==PlaybackMode::Once)return false;
        if(playback==PlaybackMode::Loop){index=next>=n?0:n-1;return true;}
        direction=-direction;index=std::clamp(index+direction,0,n-1);return true;
    }
    std::vector<int> exportOrder()const{
        std::vector<int> order;for(int i=0;i<int(frames.size());++i)order.push_back(i);
        if(playback==PlaybackMode::PingPong)for(int i=int(frames.size())-2;i>0;--i)order.push_back(i);
        return order;
    }
};
struct Preset { const wchar_t* name; int w,h,dpi=0; };
inline const std::vector<Preset> presets={
 {L"SD (rápido)",1024,768},{L"Quadrado 1:1",1280,1280},{L"Paisagem 4:3",1024,768},
 {L"Paisagem 16:9",1280,720},{L"Cabeçalho",1500,500},{L"Adesivo",370,320},
 {L"Vertical",690,4096},{L"Quadrinhos",2576,3648},{L"Cartão postal",1748,1181,300},
 {L"A4",1754,1240,150},{L"A5",1240,874,150},{L"B4",2085,1476,150},{L"B5",1476,1039,150}};
inline int pixels(int n,int dpi,int base){return std::clamp(int(std::lround(double(n)*dpi/base)),1,16384);}
}


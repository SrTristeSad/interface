#include "model.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)){std::cerr<<"Failed: " #x "\n";return 1;} }while(0)
int main(){
    paint::Gallery g; auto a=g.add(L"Pasta",true); g.enter(a);
    auto b=g.add(L"Subpasta",true); auto c=g.add(L"Tela",false,512,1024);
    CHECK(g.back()&&g.current==0);
    g.selected.insert(a); CHECK(!g.move(b)); CHECK(g.get(a).parent==0);
    g.enter(a); g.selected.insert(c); CHECK(g.move(0)); CHECK(g.get(c).parent==0);
    paint::Document d; int x=d.add(),y=d.add(); d.toggle(x);
    d.toggleSolo(x); CHECK(d.get(x).visible&&!d.get(y).visible);
    d.toggleSolo(y); CHECK(!d.get(x).visible&&d.get(y).visible);
    d.restore(); CHECK(!d.get(x).visible&&d.get(y).visible);
    d.erase(); CHECK(d.layers.size()==1&&d.active==x); d.erase(); CHECK(d.layers.size()==1);
    int copy=d.duplicate(); CHECK(d.layers.size()==2&&d.active==copy&&d.get(copy).name!=d.get(x).name);
    CHECK(d.moveLayer(copy,x)&&d.layers.front().id==copy&&d.layers.back().id==x);
    CHECK(!d.moveLayer(copy,9999));
    CHECK(paint::pixels(1754,300,150)==3508);
    std::cout<<"Model OK\n";
}

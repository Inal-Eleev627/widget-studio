#include "graphics/drop_renderer.hpp"
#include <cstdio>
#include <cstdlib>

static void expect(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}
int main() {
    using namespace studio;
    Space water;
    water.items.resize(9);
    Frame shape{800,1.f};
    water.open_shape.radii.fill(.5f);
    set_diameters(shape,290,768,&water);
    expect(!inside(shape,{605,400}) && inside(shape,{580,400}),"custom outline hit test");
    expect(item_at(water,shape,{307,326})==0,"icons fit the drawn outline");
    Frame f{800};
    set_diameters(f,600,300);
    expect(on_anchor(f,anchor_point(f)) && !on_anchor(f,{400,400}),"collapsed drag handle");
    expect(!on_anchor(shape,anchor_point(shape)),"no open handle");
    expect(inside(f,{665,400}),"independent large closed size");
    f.progress=1;
    set_diameters(f,600,300);
    expect(!inside(f,{565,400}) && item_at(water,f,{327,342})==0,"rescaled icon and contour");
    f=Frame{800};
    expect(inside(f,{400,400}),"collapsed centre");
    expect(!inside(f,{600,400}),"transparent margin");
    expect(item_at(water,f,{400,400})==-1,"no accidental launch in collapsed state");
    f.progress=1;
    expect(inside(f,{600,400}),"expanded surface");
    expect(!inside(f,{15,15}),"outside silhouette");
    expect(item_at(water,f,{400,400})==4,"middle icon");
    expect(item_at(water,f,{214,252})==0,"top left icon");
    expect(item_at(water,f,{400,145})==-1,"title cannot launch files");
    f.progress=.35f;
    expect(item_at(water,f,{400,400})==-1,"motion has no clickable targets");
    f.progress=1;
    water.items.clear();
    expect(item_at(water,f,{400,400})==-1,"empty");
    for(int count=1;count<=max_items;++count){
        water.items.resize(count);
        bool seen[max_items]={};
        for(long y=0;y<800;y+=9)
            for(long x=0;x<800;x+=9){
                int hit=item_at(water,f,{x,y});
                if(hit>=0){
                    expect(hit<count && inside(f,{x,y}),"hit outside bounds");
                    seen[hit]=true;
                }
            }
        for(int i=0;i<count;++i) expect(seen[i],"every item must be reachable");
    }
}

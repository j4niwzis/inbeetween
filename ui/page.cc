import std;
import skiff.app;
#ifdef IB_DESKTOP
import skiff.app.window;
import skiff.platform.window;
import skiff.platform.events;
#else
#include <skiff/app.h>

extern "C" void show_pixels(unsigned*);
extern "C" void install_keyboard();
extern "C" int viewport_width();
#endif
#include "editor.hpp"
namespace ib {
using namespace skiff::ui;

enum class Kind { button, range, label, viewport };
struct Fields{
    std::string text;
    int value=0;
    bool disabled=false;
    int pressed=-1;
    bool operator==(const Fields&) const=default;
};
struct Spec{
    const char* id;
    const char* label;
    Action action;
    int low=0,high=0;
    Fields evaluate(const Editor& e)const{
        Fields f{label};
        switch(action){
        case Action::play:f.text=e.playing?"Пауза":"Пуск";break;
        case Action::counter:f.text=std::format("{:03} / 096",e.frame+1);break;
        case Action::time:f.value=e.frame;break;
        case Action::bend:f.value=int(std::round(e.bend()));break;
        case Action::angleLabel:f.text=std::to_string(int(std::round(e.bend())))+"°";break;
        case Action::degrees:f.text=std::to_string(int(std::round(e.yaw)))+"°";break;
        case Action::yaw:f.value=int(std::round(e.yaw));break;
        case Action::ink:f.pressed=bool(e.mask&1);break;
        case Action::bones:f.pressed=bool(e.mask&2);break;
        case Action::wire:f.pressed=bool(e.mask&4);break;
        case Action::turn:f.pressed=e.orbit;break;
        case Action::add:if(e.keys[e.frame])f.text="Заменить";break;
        case Action::drop:f.disabled=!e.keys[e.frame];break;
        case Action::clear:f.disabled=!e.count();break;
        case Action::count:
            f.text=e.preview?"Угол изменён. Поставьте ключ.":
                !e.count()?"Базовый цикл":e.count()==1?"1 ключ · добавьте второй":
                std::format("Всего {} · кадр {}",e.count(),e.frame+1);
            break;
        default:break;
        }
        return f;
    }
};
unsigned* pixels(const Editor&);
#ifdef IB_DESKTOP
#include "scene.hpp"
#else
inline constexpr auto hint="Тяните по сцене, чтобы повернуть камеру. Пробел — пуск или пауза. Стрелки — по кадрам.";
inline Look panel(){return vbox(14);}
inline Look strip(){return hbox(10);}
#endif
// A custom page leaf. Skiff handles event delivery and model observation.
template<Kind K> struct Element : skiff::web::Node{
    using Out=skiff::model::Types<Command>;
    Spec spec;
    Fields shown;
    Command pending{Action::none};
    bool dragging=false;
    float x=0,y=0;
    explicit Element(Spec s):spec(s),shown(s.evaluate(Editor{})){}
    static constexpr std::string_view tag(){
        if constexpr(K==Kind::range)return "input";
        if constexpr(K==Kind::button)return "button";
        if constexpr(K==Kind::viewport)return "canvas";
        return "span";
    }
    void read(const Editor& e){
        Fields fresh=spec.evaluate(e);
        if(fresh!=shown){shown=std::move(fresh);markDirty();}
    }
    void markup(skiff::web::Markup& m){
        m.attr("id",spec.id);
        if constexpr(K==Kind::range){
            m.attr("type","range");m.attr("min",std::to_string(spec.low));m.attr("max",std::to_string(spec.high));
            m.attr("aria-label",spec.label);m.value(std::to_string(shown.value));m.listen("input");
        }else if constexpr(K==Kind::viewport){
            m.attr("width","960");m.attr("height","640");m.attr("aria-label",spec.label);
            for(auto name:{"pointerdown","pointermove","pointerup","pointercancel","pointerleave"})m.listen(name);
        }else{
            m.text(shown.text);
            if constexpr(K==Kind::button){
                m.attr("type","button");m.listen("click");
                if(shown.disabled)m.attr("disabled","disabled");
                if(shown.pressed>=0)m.attr("aria-pressed",shown.pressed?"true":"false");
            }
        }
    }
    bool onDom(skiff::web::Part,std::string_view event,std::string_view value){
        pending={spec.action};
        if constexpr(K==Kind::button)return event=="click"&&!shown.disabled;
        if constexpr(K==Kind::range){
            int n=0;
            auto [p,err]=std::from_chars(value.data(),value.data()+value.size(),n);
            if(event!="input"||err!=std::errc{}||p!=value.data()+value.size())return false;
            pending.x=float(std::clamp(n,spec.low,spec.high));return true;
        }
        if constexpr(K==Kind::viewport){
            if(event!="pointerdown"&&event!="pointermove"){dragging=false;return false;}
            if(event=="pointermove"&&!dragging)return false;
#ifdef IB_DESKTOP
            return false; // Page type required for ModelOf. Only OnScene is mounted.
#else
            float a=0,b=0;
            const auto s=std::string(value);
            if(std::sscanf(s.c_str(),"%f,%f",&a,&b)!=2)return false;
            if(event=="pointerdown"){dragging=true;x=a;y=b;}
            pending={Action::drag,(a-x)*280.f/std::max(1,viewport_width()),(b-y)*.35f};
            x=a;y=b;return true;
#endif
        }
        return false;
    }
    Command onPress()const{return pending;}
};
template<Kind K> struct Leaf{
    Spec spec;
    auto on(OnPage)const{return Element<K>(spec);}
#ifdef IB_DESKTOP
    auto on(OnScene)const{return Native<K>(spec);}
#endif
};
template<Kind K> auto item(Spec spec){return bound<Editor>(Leaf<K>{spec});}
auto edit(Command c){
    return model::over<Editor>([c](Editor e){e.apply(c);return e;});
}
auto page(){
    auto button=[](const char* id,const char* name,Action a){return item<Kind::button>({id,name,a});};
    auto label=[](const char* id,const char* name,Action a=Action::none){return item<Kind::label>({id,name,a});};
    auto slider=[](const char* id,const char* name,Action a,int lo,int hi){return item<Kind::range>({id,name,a,lo,hi});};
    using enum Action;
    return state<Editor>(handlers(handle<Command>([](const Command& c){return edit(c);})),
      column(panel(),
        row(strip(),label("brand","INBETWEEN"),label("shot","02   /   СГИБ ЛОКТЯ"),label("fps","24 fps")),
        item<Kind::viewport>({"stage","Рука в движении. Потяните для поворота камеры.",drag}),
        row(strip(),button("prev","−1",prev),button("play","Пуск",play),button("next","+1",next),
            slider("frame","Кадр",time,0,95),label("counter","",counter)),
        row(strip(),label("joint","Локоть"),slider("bend","Сгиб локтя",bend,0,135),label("angle","",angleLabel),
            button("ink","Контур",ink),button("bones","Кости",bones),button("wire","Сетка",wire)),
        row(strip(),label("keys","Ключи"),button("add","Поставить",add),button("drop","Убрать",drop),
            button("clear","Очистить",clear),label("count","",count)),
        row(strip(),label("view","Камера"),slider("yaw","Поворот камеры",yaw,-180,180),label("degrees","",degrees),
            button("turn","Облёт",turn),button("home","Сброс",home)),
        Text(hint)));
}
unsigned* pixels(const Editor& e){
    unsigned* p=render(e.frame,e.bend(),e.yaw,e.pitch,e.mask);
    constexpr unsigned ink=0xff4c3424, muted=0xffa3a292,accent=0xff3049b7;
    for(int y=616;y<619;++y)for(int x=24;x<936;++x)p[y*960+x]=(x-24)*95<=e.frame*912?ink:muted;
    for(int i=0;i<frames;++i){
        int x=24+i*912/95;
        if(e.keys[i])for(int j=-6;j<=6;++j)for(int k=std::abs(j)-6;k<=6-std::abs(j);++k)
            p[(604+j)*960+x+k]=i==e.frame?accent:ink;
        if(i==e.frame)for(int y=612;y<=622;++y)for(int k=-2;k<=2;++k)p[y*960+x+k]=ink;
    }
    return p;
}
struct Hooks{
    std::optional<Editor> previous;
    double last=0,credit=0;
#ifndef IB_DESKTOP
    template<class M> void start(M&){install_keyboard();}
#endif
    template<class M> void frame(M& m,double seconds){
        const auto& e=*m.template look<Editor>();
        if(previous&&(e.playing||e.orbit)){
            credit+=std::clamp(seconds-last,0.,.25)*24;
            // Suppress rounding noise when the clock lands exactly on a frame.
            int steps=int(credit+1e-8);credit-=steps;
            if(steps)(void)m.apply(model::over<Editor>([steps](Editor x){x.advance(steps);return x;}));
        }else credit=0;
        last=seconds;
        const auto& now=*m.template look<Editor>();
#ifndef IB_DESKTOP
        if(!previous||*previous!=now)show_pixels(pixels(now));
#endif
        previous=now;
    }
};
}
#ifdef IB_DESKTOP
#include "desktop.hpp"
#else
SKIFF_APP(ib::page,ib::Hooks)
extern "C" void keyboard(int code){
    using enum ib::Action;
    (void)skiff_app_t::model().apply(ib::edit({code==0?play:code<0?prev:next}));
    skiff_app_t::settle();
}
#endif

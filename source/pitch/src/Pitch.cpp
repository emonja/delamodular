#include <rack.hpp>
#include <cstdio>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace rack;
Plugin* pluginInstance;

namespace {
double hz(double m) { return 440.*std::exp2((m-69.)/12.); }
double volts(double m) { return (m-60.)/12.; }

// Plain numbers are MIDI. An explicit unit selects another reference.
bool parsePitch(std::string s, float& out) {
    for (char& c : s) c = std::tolower((unsigned char)c);
    auto pos = s.find_first_not_of(" \t");
    if (pos == std::string::npos) return false;
    const char* p = s.c_str()+pos;
    char* end = nullptr;
    double m;
    if (*p >= 'a' && *p <= 'g') {
        static const int notes[] = {9,11,0,2,4,5,7};
        int n = notes[*p++ - 'a'];
        if (*p=='#') { ++n; ++p; }
        else if (*p=='b') { --n; ++p; }
        double octave = std::strtol(p,&end,10);
        if (p==end) return false;
        m = 12.*(octave+1.)+n;
    } else {
        m = std::strtod(p,&end);
        if (p==end) return false;
        while (*end==' ') ++end;
        if (!std::strncmp(end,"hz",2)) { m=69.+12.*std::log2(m/440.); end+=2; }
        else if (*end=='v') { m=60.+12.*m; ++end; }
        else if (!std::strncmp(end,"midi",4)) end+=4;
    }
    while (*end==' ') ++end;
    if (*end || !std::isfinite(m) || m<-.00012 || m>127.00012) return false;
    out = clamp(float(m),0.f,127.f);
    return true;
}
struct PitchQuantity : engine::ParamQuantity {
    void setDisplayValueString(std::string s) override {
        float value;
        if (parsePitch(s,value)) setValue(value);
    }
    std::string getDisplayValueString() override {
        return string::f("%.5f",getValue());
    }
};
struct Pitch : Module {
    enum { TUNE, DOWN, UP, SNAP, HEAR, COUNT };
    enum { CV, AUDIO };
    bool last[3]={};
    float cached=-1, frequency=440, gain=0;
    double phase=0;
    Pitch() {
        config(COUNT,0,2,0);
        auto q=configParam<PitchQuantity>(TUNE,0,127,69,"Pitch"," MIDI");
        q->description="Enter A4, Db4, 69, 440 Hz or 0.75 V";
        configButton(DOWN,"Octave down");
        configButton(UP,"Octave up");
        configButton(SNAP,"Round to nearest note");
        configButton(HEAR,"Hold to audition");
        configOutput(CV,"Pitch (1 V/oct)");
        configOutput(AUDIO,"Sine audition");
    }
    void process(const ProcessArgs& args) override {
        float m=params[TUNE].getValue();
        for (int i=0;i<3;i++) {
            bool pressed=params[DOWN+i].getValue()>.5f;
            if (pressed && !last[i]) {
                float v=i==2 ? std::round(m) : m+(i==0?-12:12);
                if (v>=0 && v<=127) params[TUNE].setValue(m=v);
            }
            last[i]=pressed;
        }
        if (m!=cached) { cached=m; frequency=hz(m); }
        outputs[CV].setVoltage(volts(m));
        bool play=params[HEAR].getValue()>.5f;
        gain+=clamp((play?1.f:0.f)-gain,-args.sampleTime/.009f,args.sampleTime/.006f);
        float sample=0;
        if (gain>0) {
            phase+=frequency*args.sampleTime;
            phase-=std::floor(phase);
            sample=5.f*gain*std::sin(2*M_PI*phase);
        } else phase=0;
        outputs[AUDIO].setVoltage(sample);
    }
};

NVGcolor gray(int c) {return nvgRGB(c,c,c);}
void rect(NVGcontext* v,float x,float y,float w,float h,float r,NVGcolor col) {
    nvgBeginPath(v); nvgRoundedRect(v,x,y,w,h,r); nvgFillColor(v,col); nvgFill(v);
}
void disc(NVGcontext* v,float r,int a,int b) {
    nvgBeginPath(v); nvgCircle(v,0,0,r);
    nvgFillPaint(v,nvgLinearGradient(v,-r*.5f,-r,r*.5f,r,gray(a),gray(b))); nvgFill(v);
}
struct Screw : TransparentWidget {
    Screw(){box.size=Vec(13,13);}
    void draw(const DrawArgs& a) override {
        auto v=a.vg;
        nvgSave(v); nvgTranslate(v,6.5,7.1);
        disc(v,6.4,75,45); nvgTranslate(v,0,-.6);
        disc(v,6.1,248,105); disc(v,5.65,90,247); disc(v,5.15,255,89);
        nvgRotate(v,-M_PI/4);
        rect(v,-5.4,-.75,10.8,1.85,.4,gray(229));
        rect(v,-5.4,-.9,10.8,1.6,.4,gray(65));
        rect(v,-5.1,-.7,10.2,.85,.2,gray(27));
        nvgRestore(v);
    }
};
struct Dial : app::Knob {
    Dial(){box.size=Vec(66,66); smooth=false; minAngle=-.75*M_PI; maxAngle=.75*M_PI;}
    void draw(const DrawArgs& a) override {
        auto v=a.vg;
        float m=getParamQuantity()?getParamQuantity()->getValue():69;
        nvgSave(v); nvgTranslate(v,33,33);
        nvgBeginPath(v); nvgCircle(v,0,2,33); nvgFillColor(v,nvgRGBA(45,0,15,85)); nvgFill(v);
        disc(v,32.6,66,8);
        float ang=minAngle+(maxAngle-minAngle)*m/127;
        nvgBeginPath(v);
        for(int i=0;i<240;i++){
            float t=i*M_PI/120, r=31.4+.65*std::cos(20*t);
            float x=r*std::sin(t+ang),y=-r*std::cos(t+ang);
            if(i) nvgLineTo(v,x,y); else nvgMoveTo(v,x,y);
        }
        nvgClosePath(v); nvgFillPaint(v,nvgLinearGradient(v,-10,-32,15,32,gray(84),gray(12))); nvgFill(v);
        disc(v,29.6,15,52); disc(v,28.9,57,22);
        nvgRotate(v,ang);
        rect(v,-1.9,-31,3.8,17,1.8,gray(12));
        rect(v,-1.3,-30.7,2.6,16,1.3,nvgRGB(250,237,212)); nvgRestore(v);
    }
};
template<int id> struct Key : app::Switch {
    static constexpr bool arrow=id==Pitch::DOWN || id==Pitch::UP;
    Key(){momentary=true; box.size=arrow?Vec(30,30):Vec(20,20);}
    void draw(const DrawArgs& a) override {
        auto v=a.vg;
        bool on=getParamQuantity() && getParamQuantity()->getValue()>.5f;
        nvgSave(v); nvgTranslate(v,box.size.x/2,box.size.y/2);
        if(arrow) {
            rect(v,-15,-15,30,30,3,gray(9));
            rect(v,-14,-14,28,27,2,gray(76));
            rect(v,-13.5,on?-12:-13.6,27,26,2,gray(on?20:38));
            int d=id==Pitch::UP?-1:1;
            nvgBeginPath(v); nvgMoveTo(v,-5,-2*d); nvgLineTo(v,0,3*d); nvgLineTo(v,5,-2*d);
            nvgStrokeColor(v,gray(245)); nvgStrokeWidth(v,1.65); nvgLineCap(v,NVG_ROUND); nvgStroke(v);
        } else {
            disc(v,10,46,6); disc(v,9.25,9,66);
            if(id==Pitch::SNAP) {
                disc(v,8.6,66,18); disc(v,2.45,on?255:163,on?250:72);
            } else {
                nvgBeginPath(v); nvgCircle(v,0,0,8.8);
                nvgFillPaint(v,nvgLinearGradient(v,0,-9,0,9,on?nvgRGB(251,115,159):gray(255),nvgRGB(210,186,155))); nvgFill(v);
            }
        }
        nvgRestore(v);
    }
};
struct Screen : TransparentWidget {
    Pitch* source=nullptr;
    Screen(){box.size=Vec(106,71);}
    void draw(const DrawArgs& a) override {
        rect(a.vg,0,0,106,71,4,gray(45));
        rect(a.vg,1,1,104,69,3,gray(6));
    }
    void drawLayer(const DrawArgs& a,int layer) override {
        if(layer!=1) return;
        auto font=APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));
        if(!font) return;
        auto v=a.vg;
        float m=source?source->params[Pitch::TUNE].getValue():69;
        int n=std::round(m);
        const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        auto ink=nvgRGB(255,249,232);
        nvgSave(v); nvgFontFaceId(v,font->handle);
        auto print=[&](float x,float y,float size,int align,std::string t){
            nvgFillColor(v,ink); nvgFontSize(v,size); nvgTextAlign(v,align|NVG_ALIGN_MIDDLE);
            nvgText(v,x,y,t.c_str(),nullptr);
        };
        print(6,14,21,NVG_ALIGN_LEFT,string::f("%s%d",names[n%12],n/12-1));
        print(100,14,10,NVG_ALIGN_RIGHT,string::f("MIDI %d",n));
        print(53,31,13,NVG_ALIGN_CENTER,string::f("%.2f Hz",hz(m)));
        print(53,45,13,NVG_ALIGN_CENTER,string::f("%+.5f V",volts(m)));
        print(4,60,7,NVG_ALIGN_LEFT,"-50"); print(102,60,7,NVG_ALIGN_RIGHT,"+50");
        rect(v,20,60,66,.7,0,ink);
        for(int i=-5;i<=5;i++) rect(v,52.65+i*6.6,i?57:54,.7,i?5:11,0,ink);
        rect(v,51.9+(m-n)*66,54,2.2,12,.6,nvgRGB(255,106,169));
        nvgRestore(v);
    }
};
struct PitchWidget : ModuleWidget {
    PitchWidget(Pitch* m) {
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance,"res/Pitch.svg")));
        box.size=Vec(120,380);
        for(float x:{10.f,110.f}) for(float y:{9.f,371.f})
            addChild(createWidgetCentered<Screw>(Vec(x,y)));
        auto display=createWidgetCentered<Screen>(Vec(60,92)); display->source=m; addChild(display);
        addParam(createParamCentered<Dial>(Vec(60,174.8),m,Pitch::TUNE));
        addParam(createParamCentered<Key<Pitch::DOWN>>(Vec(35.4,234.5),m,Pitch::DOWN));
        addParam(createParamCentered<Key<Pitch::UP>>(Vec(84.6,234.5),m,Pitch::UP));
        addParam(createParamCentered<Key<Pitch::SNAP>>(Vec(30.7,272.4),m,Pitch::SNAP));
        addParam(createParamCentered<Key<Pitch::HEAR>>(Vec(30.7,299.3),m,Pitch::HEAR));
        addOutput(createOutputCentered<PJ301MPort>(Vec(34.8,337.4),m,Pitch::CV));
        addOutput(createOutputCentered<PJ301MPort>(Vec(85.2,337.4),m,Pitch::AUDIO));
    }
};
}
Model* modelPitch=createModel<Pitch,PitchWidget>("Pitch");
void init(Plugin* p) {pluginInstance=p; p->addModel(modelPitch);}


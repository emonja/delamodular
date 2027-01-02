#include <rack.hpp>
#include "Telegraph.hpp"
#include <mutex>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

using namespace rack;
using namespace telegraph;

Plugin* pluginInstance;

struct TelegraphModule : Module {
    const bool isMorse;
    Mailbox programs;
    std::mutex sourceMutex;
    std::string source;
    std::atomic<unsigned> revision{0};
    std::atomic<unsigned> substitutions{0};
    std::atomic<bool> resetRequested{false};
    std::atomic<uint32_t> status{IDLE};
    std::atomic<int> unitProgress{0};
    std::atomic<float> displayValue{0.f};
    dsp::SchmittTrigger clockTrigger, resetTrigger;
    dsp::PulseGenerator trigPulse, eocPulse;

    explicit TelegraphModule(bool morseType) : isMorse(morseType) {
        publishText(morseType?"LANGUAGE IS TIME.":"LANGUAGE IS RHYTHM.");
    }

    void publishText(std::string text) {
        text=limitText(std::move(text));
        std::lock_guard<std::mutex> lock(sourceMutex);
        if(source==text && revision.load()!=0) return;
        source=std::move(text);
        auto* p=isMorse?encodeMorse(source):encodeBaudot(source);
        substitutions.store(static_cast<unsigned>(p->substitutions),std::memory_order_relaxed);
        programs.publish(p);
        revision.fetch_add(1,std::memory_order_release);
    }

    std::string getText() {
        std::lock_guard<std::mutex> lock(sourceMutex);
        return source;
    }
    void collectRetired() {std::lock_guard<std::mutex> lock(sourceMutex);programs.collect();}

    json_t* dataToJson() override {
        json_t* root=json_object();
        auto t=getText();
        json_object_set_new(root,"text",json_string(t.c_str()));
        return root;
    }
    void dataFromJson(json_t* root) override {
        json_t* t=json_object_get(root,"text");
        if(json_is_string(t))publishText(json_string_value(t));
        resetRequested.store(true,std::memory_order_release);
    }
    void onReset(const ResetEvent& e) override {
        Module::onReset(e);
        publishText(isMorse?"LANGUAGE IS TIME.":"LANGUAGE IS RHYTHM.");
        resetRequested.store(true,std::memory_order_release);
    }
    bool resetEdge(float input) {
        bool edge=resetTrigger.process(input,.1f,1.f);
        return resetRequested.exchange(false,std::memory_order_acq_rel)||edge;
    }
    void resetCommon() {
        programs.apply();
        trigPulse.reset();
        eocPulse.reset();
        status.store(IDLE,std::memory_order_relaxed);
        unitProgress.store(0,std::memory_order_relaxed);
    }
};

struct Baudot : TelegraphModule {
    enum ParamId { LENGTH, AMOUNT, TIE, NUM_PARAMS };
    enum InputId { CLOCK, RESET, LENGTH_CV, NUM_INPUTS };
    enum OutputId { CLOCK_THRU, TRIG, GATE, EOC, NUM_OUTPUTS };
    BaudotTransport transport;
    float period=.25f;  // first tick uses a conservative fallback until two edges measured
    float sinceEdge=0.f;
    bool seenClock=false, wasConnected=false, held=false;
    float gateRemaining=0.f;

    Baudot() : TelegraphModule(false) {
        config(NUM_PARAMS,NUM_INPUTS,NUM_OUTPUTS,0);
        configParam(LENGTH,.01f,1.f,.6f,"Gate length","%",0,100);
        configParam(AMOUNT,-1.f,1.f,0.f,"Length CV amount","%",0,100);
        configSwitch(TIE,0.f,1.f,0.f,"Consecutive ones",{"Split","Tie"});
        configInput(CLOCK,"Clock");
        configInput(RESET,"Reset");
        configInput(LENGTH_CV,"Gate length CV (1 V = 10 percentage points at full amount)");
        configOutput(CLOCK_THRU,"Clock thru");
        configOutput(TRIG,"One-bit trigger");
        configOutput(GATE,"One-bit gate");
        configOutput(EOC,"End of text cycle");
        configBypass(CLOCK,CLOCK_THRU);
        displayValue.store(.6f);
    }
    void clearTransport() {
        transport.reset();
        held=false;gateRemaining=0.f;
        resetCommon();
    }

    void process(const ProcessArgs& a) override {
        float clock=inputs[CLOCK].getVoltage();
        bool connected=inputs[CLOCK].isConnected();
        outputs[CLOCK_THRU].setVoltage(clock);
        float length=effectiveGate(params[LENGTH].getValue(),inputs[LENGTH_CV].getVoltage(),params[AMOUNT].getValue());
        displayValue.store(length,std::memory_order_relaxed);
        bool edge=clockTrigger.process(clock,.1f,1.f);
        bool reset=resetEdge(inputs[RESET].getVoltage());
        if(wasConnected && !connected) {
            reset=true;
            seenClock=false;
            sinceEdge=0.f;
        }
        wasConnected=connected;
        sinceEdge=std::min(60.f,sinceEdge+a.sampleTime);
        if(edge) {
            if(seenClock)period=std::max(a.sampleTime*2.f,sinceEdge);
            seenClock=true;
            sinceEdge=0.f;
        }
        bool forceLow=false;
        if(reset)clearTransport();
        else if(edge) {
            bool boundary=programs.active && transport.boundary(*programs.active);
            if(boundary) {
                eocPulse.trigger(PULSE_SEC);
                programs.apply();
                transport.reset();
            }
            else if(!transport.started) programs.apply();
            if(programs.active) {
                bool tie=params[TIE].getValue()>.5f;
                bool wasHigh=held || gateRemaining>0.f;
                BaudotTick t=transport.advance(*programs.active,tie,!programs.hasPending());
                if(t.valid) {
                    status.store(static_cast<uint32_t>(t.tag)|(static_cast<uint32_t>(t.code)<<8)|(static_cast<uint32_t>(t.bit)<<16),std::memory_order_relaxed);
                    if(t.high) {
                        trigPulse.trigger(PULSE_SEC);
                        // Tie holds through successive one bits; split always has a low sample.
                        forceLow=!tie && wasHigh;
                        held=t.hold;
                        float desired=period*length;
                        if(!tie)desired=std::min(desired,std::max(a.sampleTime,period-a.sampleTime));
                        gateRemaining=std::max(a.sampleTime,desired);
                    } else {held=false;gateRemaining=0.f;}
                } else {
                    status.store(IDLE,std::memory_order_relaxed);
                    held=false;gateRemaining=0.f;
                }
            }
        }
        // A stopped clock can hold a tie; a reset or cable removal releases it.
        outputs[TRIG].setVoltage(trigPulse.process(a.sampleTime)?10.f:0.f);
        outputs[EOC].setVoltage(eocPulse.process(a.sampleTime)?10.f:0.f);
        outputs[GATE].setVoltage(!forceLow && (held||gateRemaining>0.f)?10.f:0.f);
        if(!held&&!forceLow)gateRemaining=std::max(0.f,gateRemaining-a.sampleTime);
    }
};

struct Samuel : TelegraphModule {
    enum ParamId { NUM_PARAMS };
    enum InputId { CLOCK, RESET, NUM_INPUTS };
    enum OutputId { CLOCK_THRU, TRIG, GATE, DOT, DASH, EOC, NUM_OUTPUTS };
    MorseTransport transport;
    dsp::PulseGenerator dotPulse,dashPulse;
    bool gate=false,wasConnected=false;

    Samuel() : TelegraphModule(true) {
        config(NUM_PARAMS,NUM_INPUTS,NUM_OUTPUTS,0);
        configInput(CLOCK,"Clock (one Morse unit)");
        configInput(RESET,"Reset");
        configOutput(CLOCK_THRU,"Clock thru");
        configOutput(TRIG,"Dot or dash trigger");
        configOutput(GATE,"Morse signal");
        configOutput(DOT,"Dot trigger");
        configOutput(DASH,"Dash trigger");
        configOutput(EOC,"End of text cycle");
        configBypass(CLOCK,CLOCK_THRU);
    }
    void clearTransport() {
        transport.reset();gate=false;
        dotPulse.reset();dashPulse.reset();
        resetCommon();
    }

    void process(const ProcessArgs& a) override {
        float clock=inputs[CLOCK].getVoltage();
        bool connected=inputs[CLOCK].isConnected();
        outputs[CLOCK_THRU].setVoltage(clock);
        bool edge=clockTrigger.process(clock,.1f,1.f);
        bool reset=resetEdge(inputs[RESET].getVoltage());
        if(wasConnected&&!connected)reset=true;
        wasConnected=connected;
        if(reset)clearTransport();
        else if(edge) {
            bool boundary=programs.active && transport.boundary(*programs.active);
            if(boundary) {
                eocPulse.trigger(PULSE_SEC);
                programs.apply();
                transport.reset();
            }
            else if(!transport.started)programs.apply();
            if(programs.active) {
                MorseTick t=transport.advance(*programs.active);
                gate=t.valid&&t.high;
                if(!t.valid){
                    status.store(IDLE,std::memory_order_relaxed);
                    unitProgress.store(0,std::memory_order_relaxed);
                } else {
                    const Segment& s=t.segment;
                    uint32_t value=static_cast<uint32_t>(s.tag)
                      | (static_cast<uint32_t>(s.pattern)<<8)
                      | (static_cast<uint32_t>(s.count)<<16)
                      | (static_cast<uint32_t>(s.element)<<20)
                      | (static_cast<uint32_t>(s.high?0:s.ticks)<<24);
                    status.store(value,std::memory_order_relaxed);
                    unitProgress.store((t.total<<8)|t.elapsed,std::memory_order_relaxed);
                    if(t.trigger){
                        trigPulse.trigger(PULSE_SEC);
                        if(t.dash)dashPulse.trigger(PULSE_SEC);
                        else dotPulse.trigger(PULSE_SEC);
                    }
                }
            }
        }
        // Gate lengths and spaces are counted in actual external clock intervals.
        outputs[GATE].setVoltage(gate?10.f:0.f);
        outputs[TRIG].setVoltage(trigPulse.process(a.sampleTime)?10.f:0.f);
        outputs[DOT].setVoltage(dotPulse.process(a.sampleTime)?10.f:0.f);
        outputs[DASH].setVoltage(dashPulse.process(a.sampleTime)?10.f:0.f);
        outputs[EOC].setVoltage(eocPulse.process(a.sampleTime)?10.f:0.f);
    }
};

static NVGcolor screenPink(){return nvgRGB(255,194,215);}
static NVGcolor screenDim(){return nvgRGB(154,103,126);}
static NVGcolor screenBlack(){return nvgRGB(23,21,22);}
static std::shared_ptr<window::Font> monoFont(){
    return APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));
}
static void fillRect(NVGcontext* vg,float x,float y,float w,float h,NVGcolor color){
    nvgBeginPath(vg);nvgRect(vg,x,y,w,h);nvgFillColor(vg,color);nvgFill(vg);
}

struct TelegraphTextField : ui::TextField {
    TelegraphModule* owner=nullptr;
    std::string remembered;
    unsigned observedRevision=0;
    int firstRow=0;
    const float cellWidth=6.6f, lineHeight=12.4f, fontSize=11.f, inset=3.f;
    struct Row {std::vector<int> cols;};

    explicit TelegraphTextField(TelegraphModule* m,bool morse):owner(m){
        multiline=true;
        text=owner?owner->getText():(morse?"LANGUAGE IS TIME.":"LANGUAGE IS RHYTHM.");
        remembered=text;
        cursor=selection=0;
        if(owner)observedRevision=owner->revision.load(std::memory_order_acquire);
    }

    std::vector<Row> layout() const {
        int columns=std::max(1,static_cast<int>((box.size.x-2*inset)/cellWidth));
        std::vector<Row> rows;
        Row row;row.cols.push_back(0);
        for(size_t i=0;i<text.size();){
            size_t previous=i;
            uint32_t cp=nextCodepoint(text,i);
            if(cp=='\n'){
                rows.push_back(std::move(row));
                row=Row{};row.cols.push_back(static_cast<int>(i));
                continue;
            }
            if(static_cast<int>(row.cols.size())>columns){
                rows.push_back(std::move(row));
                row=Row{};row.cols.push_back(static_cast<int>(previous));
            }
            row.cols.push_back(static_cast<int>(i));
        }
        rows.push_back(std::move(row));
        return rows;
    }

    std::pair<int,int> caretPosition(const std::vector<Row>& rows,int idx) const {
        for(int r=static_cast<int>(rows.size())-1;r>=0;--r){
            const auto& c=rows[r].cols;
            if(idx>=c.front()){
                auto it=std::upper_bound(c.begin(),c.end(),idx);
                int n=std::max(0,static_cast<int>(it-c.begin())-1);
                return {r,n};
            }
        }
        return {0,0};
    }

    int getTextPosition(math::Vec pos) override {
        auto rows=layout();
        int r=std::max(0,std::min(static_cast<int>(rows.size())-1,firstRow+static_cast<int>(std::floor((pos.y-inset)/lineHeight))));
        int c=std::max(0,std::min(static_cast<int>(rows[r].cols.size())-1,static_cast<int>(std::round((pos.x-inset)/cellWidth))));
        return rows[r].cols[c];
    }

    void step() override {
        ui::TextField::step();
        if(!owner)return;
        unsigned current=owner->revision.load(std::memory_order_acquire);
        if(current!=observedRevision) {
            // External patch loads or Initialize replace the editor content.
            text=owner->getText();
            remembered=text;
            cursor=selection=std::min(cursor,static_cast<int>(text.size()));
            firstRow=0;
            observedRevision=current;
        } else if(text!=remembered){
            text=limitText(text);
            cursor=std::min(cursor,static_cast<int>(text.size()));
            selection=std::min(selection,static_cast<int>(text.size()));
            owner->publishText(text);
            remembered=text;
            observedRevision=owner->revision.load(std::memory_order_acquire);
        }
        owner->collectRetired();
    }

    void draw(const DrawArgs& args) override {
        auto font=monoFont();
        if(!font)return;
        auto rows=layout();
        const int visible=std::max(1,static_cast<int>((box.size.y-2*inset)/lineHeight));
        auto cp=caretPosition(rows,cursor);
        bool focused=APP->event && APP->event->getSelectedWidget()==this;
        if(focused){
            if(cp.first<firstRow)firstRow=cp.first;
            if(cp.first>=firstRow+visible)firstRow=cp.first-visible+1;
        }else firstRow=0;
        firstRow=std::max(0,std::min(firstRow,std::max(0,static_cast<int>(rows.size())-visible)));
        auto* vg=args.vg;
        nvgSave(vg);
        nvgScissor(vg,0,0,box.size.x,box.size.y);
        nvgFontFaceId(vg,font->handle);nvgFontSize(vg,fontSize);
        nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_TOP);
        int lo=std::min(cursor,selection),hi=std::max(cursor,selection);
        for(int r=firstRow;r<static_cast<int>(rows.size())&&r<firstRow+visible;++r){
            float y=inset+(r-firstRow)*lineHeight;
            const auto& boundaries=rows[r].cols;
            for(size_t c=0;c+1<boundaries.size();++c){
                float x=inset+static_cast<float>(c)*cellWidth;
                bool selected=focused&&boundaries[c]>=lo&&boundaries[c]<hi;
                if(selected)fillRect(vg,x,y,cellWidth,lineHeight,screenPink());
                nvgFillColor(vg,selected?screenBlack():screenPink());
                nvgText(vg,x,y,text.c_str()+boundaries[c],text.c_str()+boundaries[c+1]);
            }
        }
        if(text.empty()&&!focused){
            nvgFillColor(vg,screenDim());
            nvgText(vg,inset,inset,"Click to enter text",nullptr);
        }
        if(focused && cp.first>=firstRow && cp.first<firstRow+visible){
            float x=inset+cp.second*cellWidth,y=inset+(cp.first-firstRow)*lineHeight;
            fillRect(vg,x,y,1.f,lineHeight,screenPink());
        }
        nvgRestore(vg);
    }
};

static std::string tagText(uint8_t tag) {
    switch(tag){case TAG_FIGS:return "FIGS";case TAG_LTRS:return "LTRS";case TAG_CR:return "CR";case TAG_LF:return "LF";case ' ':return "SP";default:return std::string(1,static_cast<char>(tag));}
}

struct TelegraphStatus : widget::TransparentWidget {
    TelegraphModule* owner;
    bool isMorse;
    TelegraphStatus(TelegraphModule* m,bool morse):owner(m),isMorse(morse){}
    void draw(const DrawArgs& args) override {
        auto font=monoFont();if(!font)return;
        auto* vg=args.vg;
        nvgSave(vg);nvgScissor(vg,0,0,box.size.x,box.size.y);
        nvgBeginPath(vg);nvgMoveTo(vg,0,.5f);nvgLineTo(vg,box.size.x,.5f);nvgStrokeColor(vg,screenPink());nvgStrokeWidth(vg,.7f);nvgStroke(vg);
        nvgFontFaceId(vg,font->handle);nvgFontSize(vg,11.f);
        nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_MIDDLE);
        uint32_t st=owner?owner->status.load(std::memory_order_relaxed): (isMorse?('A'|(2u<<8)|(2u<<16)):('A'|(3u<<8)));
        float y=box.size.y/2+1;
        nvgFillColor(vg,screenPink());
        if(st==IDLE){
            nvgFillColor(vg,screenDim());
            nvgText(vg,3.f,y,"AWAITING CLOCK",nullptr);
        }else{
            auto tag=tagText(st&255);
            nvgText(vg,3.f,y,tag.c_str(),nullptr);
            nvgBeginPath(vg);nvgMoveTo(vg,36.f,3.f);nvgLineTo(vg,36.f,box.size.y-2.f);nvgStrokeColor(vg,screenPink());nvgStrokeWidth(vg,.7f);nvgStroke(vg);
            if(!isMorse){
                unsigned code=(st>>8)&31,bit=(st>>16)&7;
                float w=24.f;
                for(unsigned i=0;i<5;++i){
                    float x=43.f+i*w;
                    if(i==bit)fillRect(vg,x-3.f,3.f,16.f,box.size.y-5.f,screenPink());
                    nvgFillColor(vg,i==bit?screenBlack():screenPink());
                    nvgText(vg,x,y,(code&(1u<<i))?"1":"0",nullptr);
                }
            }else{
                unsigned pattern=(st>>8)&255,count=(st>>16)&15,element=(st>>20)&15,gap=(st>>24)&15;
                float x=43.f;
                for(unsigned i=0;i<count;++i){
                    bool dash=pattern&(1u<<i);
                    float width=dash?12.f:3.5f;
                    nvgFillColor(vg,(!gap&&i==element)?screenPink():screenDim());
                    nvgBeginPath(vg);nvgRoundedRect(vg,x,y-2.f,width,4.f,1.f);nvgFill(vg);
                    if(!gap&&i==element) fillRect(vg,x,y+4.f,width,.8f,screenPink());
                    x+=width+6.f;
                }
                if(gap){
                    nvgFillColor(vg,screenDim());
                    nvgText(vg,43.f+std::max(0.f,x-43.f),y,gap==1?"":"SPACE",nullptr);
                }
                if(owner){
                    int u=owner->unitProgress.load(std::memory_order_relaxed);
                    char buffer[20];std::snprintf(buffer,sizeof(buffer),"%d/%d",u&255,(u>>8)&255);
                    nvgTextAlign(vg,NVG_ALIGN_RIGHT|NVG_ALIGN_MIDDLE);
                    nvgFillColor(vg,screenPink());nvgText(vg,box.size.x-3.f,y,buffer,nullptr);
                }
            }
        }
        if(owner&&owner->substitutions.load(std::memory_order_relaxed)>0&&!isMorse){
            nvgTextAlign(vg,NVG_ALIGN_RIGHT|NVG_ALIGN_MIDDLE);
            nvgFillColor(vg,screenDim());nvgText(vg,box.size.x-3.f,y,"?",nullptr);
        }
        nvgRestore(vg);
    }
};

struct ValueDisplay : widget::TransparentWidget {
    TelegraphModule* owner;
    explicit ValueDisplay(TelegraphModule* m):owner(m){}
    void draw(const DrawArgs& args) override {
        auto font=monoFont();if(!font)return;
        float value=owner?owner->displayValue.load(std::memory_order_relaxed):.6f;
        char str[16];
        std::snprintf(str,sizeof(str),"%d%%",static_cast<int>(std::round(value*100)));
        nvgFontFaceId(args.vg,font->handle);nvgFontSize(args.vg,11);
        nvgTextAlign(args.vg,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
        nvgFillColor(args.vg,screenPink());
        nvgText(args.vg,box.size.x/2,box.size.y/2,str,nullptr);
    }
};

static void addScrews(ModuleWidget* w){
    for(float x:{4.f,97.6f})for(float y:{4.f,124.5f})
        w->addChild(createWidgetCentered<ScrewSilver>(mm2px(Vec(x,y))));
}
static void addEditor(ModuleWidget* w,TelegraphModule* m,bool morse){
    auto* field=new TelegraphTextField(m,morse);
    field->box.pos=mm2px(Vec(9.4f,22.7f));field->box.size=mm2px(Vec(82.8f,19.9f));
    w->addChild(field);
    auto* status=new TelegraphStatus(m,morse);
    status->box.pos=mm2px(Vec(9.5f,43.f));status->box.size=mm2px(Vec(82.6f,7.4f));
    w->addChild(status);
    if(!morse){
        auto* val=new ValueDisplay(m);
        val->box.pos=mm2px(Vec(13.5f,85.f));val->box.size=mm2px(Vec(17.f,5.4f));
        w->addChild(val);
    }
}

struct BaudotWidget:ModuleWidget {
    BaudotWidget(Baudot* m){
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance,"res/Baudot.svg")));
        addScrews(this);addEditor(this,m,false);
        addParam(createParamCentered<RoundLargeBlackKnob>(mm2px(Vec(22,73.5)),m,Baudot::LENGTH));
        addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(51,73.5)),m,Baudot::AMOUNT));
        addParam(createParamCentered<CKSS>(mm2px(Vec(78.5,73.5)),m,Baudot::TIE));
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(51,87.8)),m,Baudot::LENGTH_CV));
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(21,104.8)),m,Baudot::CLOCK));
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(50.8,104.8)),m,Baudot::RESET));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(80.6,104.8)),m,Baudot::CLOCK_THRU));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(21,119.5)),m,Baudot::TRIG));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(50.8,119.5)),m,Baudot::GATE));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(80.6,119.5)),m,Baudot::EOC));
    }
};
struct SamuelWidget:ModuleWidget {
    SamuelWidget(Samuel* m){
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance,"res/Samuel.svg")));
        addScrews(this);addEditor(this,m,true);
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(13.9,104.8)),m,Samuel::CLOCK));
        addInput(createInputCentered<PJ301MPort>(mm2px(Vec(38.5,104.8)),m,Samuel::RESET));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(63.1,104.8)),m,Samuel::CLOCK_THRU));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(87.7,104.8)),m,Samuel::EOC));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(13.9,119.5)),m,Samuel::TRIG));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(38.5,119.5)),m,Samuel::GATE));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(63.1,119.5)),m,Samuel::DOT));
        addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(87.7,119.5)),m,Samuel::DASH));
    }
};

Model* modelBaudot=createModel<Baudot,BaudotWidget>("Baudot");
Model* modelSamuel=createModel<Samuel,SamuelWidget>("Samuel");
void init(Plugin* p){
    pluginInstance=p;
    p->addModel(modelBaudot);
    p->addModel(modelSamuel);
}


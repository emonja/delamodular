#include "plugin.hpp"
#include <atomic>

struct OM : Module {
 static double clamp(double a,double lo,double hi){return a<lo?lo:a>hi?hi:a;}
 enum { RATE, WIND=5, RUN=10, FAST=15, MASS=20, DRAG, LINK, LOCK, RESET, MASTER, NP };
 enum { CV, KICK=5, MC=10, DC, LC, HOLD, RW, EXT, TMP, NI };
 enum { TR, POS=5, VEL=10, X=15, V, R, EVENT, END, CLK, NO };
 struct Arm {
  double q=0,u=0,w=0,f=0;
  int left=0;
  dsp::SchmittTrigger kick;
  dsp::PulseGenerator pulse;
 } a[5];
 std::atomic<float> angle[5]{},deck{0},sync{0};
 std::atomic<int> count[5]{};
 dsp::SchmittTrigger rewind,button;
 dsp::PulseGenerator event,finish;
 double x=0,v=0;
 bool first=true,aligned=false,done=false;
 dsp::SchmittTrigger clockIn;
 dsp::PulseGenerator clockPulse;
 double phase=0,elapsed=0,externalBpm=0;
 bool seen=false;
 int bpm[5]={119,121,120,118,122};
 OM(){
  config(NP,NI,NO,0);
  for(int i=0;i<5;i++){
   std::string s=std::to_string(i+1)+" / ";
   configParam(RATE+i,-10,10,(bpm[i]-120)*100.f/120,s+"Offset","%");
   configParam(WIND+i,1,257,257,s+"Next winding (257 = infinite)"," beats")->snapEnabled=true;
   configSwitch(RUN+i,0,1,1,s+"Run",{"Paused","Running"});
   configSwitch(FAST+i,0,1,1,s+"Range",{"Slow","Clock"});
   configInput(CV+i,s+"Offset (2 percentage points/V)");
   configInput(KICK+i,s+"Impulse");
   configOutput(TR+i,s+"Beat");configOutput(POS+i,s+"Position");configOutput(VEL+i,s+"Velocity");
  }
  configParam(MASS,12,160,18,"Mass");configParam(DRAG,0,200,5,"Friction");
  configParam(LINK,0,1,1,"Coupling","%",0,100);
  configSwitch(LOCK,0,1,0,"Platform",{"Free","Locked"});
  configParam(MASTER,20,300,120,"Master tempo"," bpm");
  configInput(EXT,"External clock (one pulse per beat)");
  configInput(TMP,"Internal tempo (20 bpm/V)");
  configOutput(CLK,"Reference clock");
  configButton(RESET,"Rewind all");
  configInput(MC,"Mass");configInput(DC,"Friction");configInput(LC,"Coupling");
  configInput(HOLD,"Lock gate");configInput(RW,"Rewind");
  configOutput(X,"Platform position");configOutput(V,"Platform velocity");
  configOutput(R,"Coherence");configOutput(EVENT,"Synchronization");configOutput(END,"All exhausted");
 }
 // Older patches stored absolute rates. Fit them around a common reference.
 void paramsFromJson(json_t* list) override {
  Module::paramsFromJson(list);
  double lo=200,hi=40,old[5]={};
  for(size_t j=0;j<json_array_size(list);++j){
   auto obj=json_array_get(list,j);
   int id=json_integer_value(json_object_get(obj,"id"));
   if(id==MASTER)return;
   if(id<0||id>=5)continue;
   double val=json_number_value(json_object_get(obj,"value"));
   if(val<40||val>200)continue;
   old[id]=val;lo=std::min(lo,val);hi=std::max(hi,val);
  }
  if(lo<=hi){
   double ref=(lo>=108&&hi<=132)?120:(hi+lo)/2;
   params[MASTER].setValue(ref);
   for(int i=0;i<5;i++)if(old[i])params[i].setValue(clamp(100*(old[i]/ref-1),-10,10));
  }
 }
 double reference(double dt){
  double tempo=clamp(params[MASTER].getValue()+20*inputs[TMP].getVoltage(),20,300);
  if(inputs[EXT].isConnected()){
   elapsed+=dt;
   if(clockIn.process(inputs[EXT].getVoltage())){
    if(seen&&elapsed>0)externalBpm=clamp(60/elapsed,20,300);
    elapsed=0;seen=true;clockPulse.trigger(.001f);
   }
   // Free-run at the last measured tempo if the transport stops.
   if(externalBpm>0)tempo=externalBpm;
   phase=0;
  }else{
   if(seen){seen=false;externalBpm=0;elapsed=0;}
   clockIn.process(0.f);
   phase+=dt*tempo/60;
   if(phase>=1){phase-=1;clockPulse.trigger(.001f);}
  }
  outputs[CLK].setVoltage(clockPulse.process(dt)?10:0);
  return tempo;
 }
 void onReset(const ResetEvent& e) override {Module::onReset(e);first=true;phase=elapsed=externalBpm=0;seen=false;clockPulse.reset();clockIn.reset();}
 void process(const ProcessArgs& args) override {
  bool reset=rewind.process(inputs[RW].getVoltage());
  reset=button.process(params[RESET].getValue())||reset||first;
  if(reset){first=false;done=aligned=false;event.reset();finish.reset();}
  bool locked=params[LOCK].getValue()>.5||inputs[HOLD].getVoltage()>=1;
  if(reset||locked)x=v=0;
  double h=args.sampleTime,sum=0;
  double tempo=reference(h);
  int n=0;
  bool active[5];
  for(int i=0;i<5;i++){
   auto& p=a[i];
   double offset=clamp(params[RATE+i].getValue()+2*inputs[CV+i].getVoltage(),-10,10);
   double w=tempo*(1+.01*offset)*3.141592653589793/60;
   if(params[FAST+i].getValue()<.5)w/=16;
   if(p.w>0)p.u*=w/p.w;
   p.w=w;
   if(reset){
    int deg[]={0,68,152,197,305};
    double phase=deg[i]*3.141592653589793/180;
    p.q=sin(phase);p.u=w*cos(phase);p.pulse.reset();
    p.left=std::lround(params[WIND+i].getValue());if(p.left>=257)p.left=-1;
   }
   bool kick=p.kick.process(inputs[KICK+i].getVoltage());
   active[i]=p.left!=0&&params[RUN+i].getValue()>.5;
   if(!active[i])continue;
   if(kick)p.u=clamp(p.u+.7*w,-2*w,2*w);
   p.f=-w*w*1.35*sin(1.45*p.q)/1.45+(.398*w)*(1-4*p.q*p.q)*p.u;
   sum+=p.f;n++;
  }
  double mass=clamp(params[MASS].getValue()+14.8f*inputs[MC].getVoltage(),12.f,160.f);
  double drag=clamp(params[DRAG].getValue()+20*inputs[DC].getVoltage(),0.f,200.f);
  double link=clamp(params[LINK].getValue()+.1f*inputs[LC].getVoltage(),0.f,1.f);
  double acc=locked?0:-(link*sum+drag*v+12*x)/(mass+5-n);
  v=clamp(v+h*acc,-20.,20.);x=clamp(x+h*v,-10.,10.);
  double b=0,c=0;int live=0;bool empty=true;
  for(int i=0;i<5;i++){
   auto& p=a[i];
   if(active[i]){
    double old=p.q;
    p.u=clamp(p.u+h*(p.f-link*acc),-3*p.w,3*p.w);
    p.q+=h*p.u;
    if(fabs(p.q)>1.8){p.q=copysign(1.8,p.q);p.u*=-.25;}
    if((old<0&&p.q>=0)||(old>0&&p.q<=0)){
     p.pulse.trigger(.001f);
     if(p.left>0&&--p.left==0)p.u=p.q=0;
    }
    if(p.left){
     double len=sqrt(p.q*p.q+p.u*p.u/(p.w*p.w)+1e-15);
     b+=p.q/len;c+=p.u/(p.w*len);live++;
    }
   }
   empty&=p.left==0;
   angle[i]=p.q;count[i]=p.left;
   outputs[TR+i].setVoltage(p.pulse.process(h)?10:0);
   outputs[POS+i].setVoltage(active[i]?clamp(5*p.q,-5.,5.):0);
   outputs[VEL+i].setVoltage(active[i]?clamp(5*p.u/p.w,-5.,5.):0);
  }
  double r=live>=2?sqrt(b*b+c*c)/live:0;
  if(!aligned&&r>=.95){aligned=true;event.trigger(.001f);}
  if(r<.90)aligned=false;
  if(empty&&!done){finish.trigger(.001f);done=true;}
  sync=r;deck=clamp(x,-1.,1.);
  outputs[X].setVoltage(clamp(10*x,-5.,5.));outputs[V].setVoltage(clamp(2*v,-5.,5.));
  outputs[R].setVoltage(10*r);outputs[EVENT].setVoltage(event.process(h)?10:0);
  outputs[END].setVoltage(finish.process(h)?10:0);
 }
};

struct Plate : TransparentWidget {
 OM* m=nullptr;
 void draw(const DrawArgs& args) override {
  auto vg=args.vg;
  auto ink=nvgRGB(19,16,21),blue=nvgRGB(86,164,191);
  auto rect=[&](float x,float y,float w,float h,NVGcolor col){
   nvgBeginPath(vg);nvgRect(vg,x,y,w,h);nvgFillColor(vg,col);nvgFill(vg);
  };
  float shift=m?10*m->deck.load():0;
  rect(12+shift,53,276,2,blue);
  nvgFontFaceId(vg,APP->window->uiFont->handle);
  nvgFontSize(vg,9);nvgTextAlign(vg,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
  for(int i=0;i<5;i++){
   int x=30+i*60;
   nvgSave(vg);nvgTranslate(vg,x+shift,54);
   nvgRotate(vg,m ? .48f*m->angle[i].load():(i-2)*.17f);
   rect(-.75,-32,1.5,32,ink);rect(-4,-30,8,9,blue);
   nvgRestore(vg);
   int beats=m?m->count[i].load():-1;
   nvgFillColor(vg,ink);
   nvgText(vg,x,62,beats<0?"INF":std::to_string(beats).c_str(),nullptr);
  }
  rect(315,322,120*(m?m->sync.load():0),2,blue);
 }
};
struct OMWidget : ModuleWidget {
 OMWidget(OM* m){
  setModule(m);box.size=Vec(450,380);
  setPanel(createPanel(asset::plugin(pluginInstance,"res/OM.svg")));
  auto panel=new Plate;panel->m=m;panel->box.size=box.size;addChild(panel);
  auto knob=[&](int x,int y,int id){addParam(createParamCentered<RoundBlackKnob>(Vec(x,y),m,id));};
  auto sw=[&](int x,int y,int id){addParam(createParamCentered<CKSS>(Vec(x,y),m,id));};
  auto in=[&](int x,int y,int id){addInput(createInputCentered<PJ301MPort>(Vec(x,y),m,id));};
  auto out=[&](int x,int y,int id){addOutput(createOutputCentered<PJ301MPort>(Vec(x,y),m,id));};
  for(int i=0;i<5;i++){
   int x=30+60*i;
   sw(x-13,109,OM::FAST+i);sw(x+13,109,OM::RUN+i);
   knob(x,151,OM::RATE+i);knob(x,193,OM::WIND+i);
   in(x-14,234,OM::CV+i);in(x+14,234,OM::KICK+i);
   out(x,278,OM::TR+i);out(x,318,OM::POS+i);out(x,358,OM::VEL+i);
  }
  for(int i=0;i<3;i++){knob(347,82+44*i,OM::MASS+i);in(413,82+44*i,OM::MC+i);out(330+45*i,305,OM::X+i);}
  knob(319,40,OM::MASTER);in(356,40,OM::EXT);in(393,40,OM::TMP);out(430,40,OM::CLK);
  sw(340,214,OM::LOCK);addParam(createParamCentered<LEDButton>(Vec(410,214),m,OM::RESET));
  in(340,242,OM::HOLD);in(410,242,OM::RW);
  out(340,356,OM::EVENT);out(410,356,OM::END);
 }
};
Model* modelOntologicalMetronomes=createModel<OM,OMWidget>("OntologicalMetronomes");


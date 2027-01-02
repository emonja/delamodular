#include <engine/Engine.hpp>
#undef PRIVATE
#include <rack.hpp>
#include <cassert>
#include <cstdio>
extern "C" __declspec(dllimport) void* LoadLibraryA(const char*);
extern "C" __declspec(dllimport) void* GetProcAddress(void*,const char*);
using namespace rack;
int main(){
 rack::random::init(); Context ctx;contextSet(&ctx);ctx.engine=new engine::Engine;
 auto h=LoadLibraryA("DeLaModularMaybe/plugin.dll");assert(h);
 auto entry=(void(*)(Plugin*))GetProcAddress(h,"init");assert(entry);
 Plugin plugin;entry(&plugin);
 assert(plugin.models.size()==1 && plugin.models.front()->slug=="Maybe");
 for(int sr:{44100,48000,96000}){
  auto m=plugin.models.front()->createModule();
  assert(m->getNumInputs()==11 && m->getNumOutputs()==5 && m->getNumParams()==7);
  Module::ProcessArgs a={};a.sampleRate=sr;a.sampleTime=1.f/sr;
  auto param=[&](int id,float x){m->params[id].setValue(x);};
  auto in=[&](int id,float v){m->inputs[id].channels=1;m->inputs[id].setVoltage(v);};
  auto tick=[&](float v){
   in(1,v);m->process(a);a.frame++;
   int bits=0;for(int i=0;i<5;i++)if(m->outputs[i].getVoltage()>0)bits|=1<<i;
   return bits;
  };
  for(int i=0;i<5;i++){m->outputs[i].channels=1;param(2+i,1);}
  assert(tick(0)==0 && tick(5)==31);
  param(0,0);assert(tick(4)==31 && m->outputs[3].getVoltage()==4);
  assert(tick(.11f)==31 && tick(.1f)==0 && tick(10)==0);
  in(0,10);assert(tick(10)==0 && tick(0)==0);
  in(3,0);assert(tick(10)==3);in(3,3);assert(tick(5)==31 && m->outputs[4].getVoltage()==3);
  in(3,0);tick(0);m->inputs[3].channels=0;
  in(6,-10);param(3,0);in(7,10);assert(tick(10)==30);tick(0);
  in(6,0);in(7,0);in(0,0);param(0,1);param(1,0);
  in(3,0);assert(tick(10)==1);in(3,8);assert(tick(10)==1);assert(tick(0)==0);
  in(3,0);tick(0);m->inputs[3].channels=0;
  for(int i=0;i<5;i++)param(i+2,0);
  assert(tick(10)==0);tick(0);
  for(int i=0;i<5;i++)param(i+2,1.f-i*.25f);
  int count[5]={};const int n=50000;
  for(int k=0;k<n;k++){
   int mask=tick(10);assert(mask && !(mask&(mask-1)));
   for(int i=0;i<5;i++)count[i]+=!!(mask&(1<<i));
   assert(tick(0)==0);
  }
  printf("%d Hz EXCL:",sr);
  for(int i=0;i<5;i++){printf(" %.2f",100.*count[i]/n);assert(fabs(double(count[i])/n-(4-i)*.1)<.015);}
  assert(!count[4]);
  in(0,-5);int hits=0;
  for(int k=0;k<n;k++){hits+=tick(10)!=0;tick(0);}
  printf(" master 50%%: %.2f%%",100.*hits/n);assert(abs(hits-n/2)<1000);
  param(1,1);param(2,.5);param(3,.5);hits=0;int both=0;
  for(int k=0;k<n;k++){int v=tick(10);hits+=v&1;both+=((v&3)==3);tick(0);}
  printf(" IND 25%%: %.2f%% joint: %.2f%%\n",100.*hits/n,100.*both/n);
  assert(abs(hits-n/4)<1000 && abs(both-n/16)<600);
  delete m;
 }
}


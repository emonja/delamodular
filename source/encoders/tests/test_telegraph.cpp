#include "../src/Telegraph.hpp"
#include <cassert>
#include <cmath>
#include <memory>
#include <iostream>
using namespace telegraph;

std::string bits(const Program& p) {
    std::string s;
    for (size_t i=0;i<p.frames.size()*5;++i)s+=bitAt(p,i)?'1':'0';
    return s;
}
int main(){
    {
        std::unique_ptr<Program> p(encodeBaudot("ABCD"));
        assert(bits(*p)=="11000100110111010010");
        assert(p->frames.size()==4);
    }
    {
        std::unique_ptr<Program> p(encodeBaudot("A 1?B"));
        assert(p->frames.size()==7);
        const int expected[]={3,4,27,23,25,31,25};
        for(size_t i=0;i<p->frames.size();++i)assert(p->frames[i].code==expected[i]);
        assert(p->frames[2].tag==TAG_FIGS && p->frames[5].tag==TAG_LTRS);
    }
    {
        std::unique_ptr<Program> p(encodeBaudot("1"));
        assert(p->frames.size()==3);
        assert(p->frames[0].code==27 && p->frames[1].code==23 && p->frames[2].code==31);
    }
    {
        std::unique_ptr<Program> p(encodeBaudot("A"));
        BaudotTransport t;
        auto first=t.advance(*p,true);
        assert(first.high && first.hold && first.bit==0);
        auto second=t.advance(*p,true);
        assert(second.high && !second.hold && second.bit==1);
        for(int i=0;i<3;++i) assert(!t.advance(*p,true).high);
        assert(t.boundary(*p));
        assert(t.advance(*p,false).bit==0);
        t.reset();
        assert(!t.started && t.next==0);
        assert(!t.advance(*p,false).hold);
    }
    {
        std::unique_ptr<Program> p(encodeBaudot("U"));
        BaudotTransport t;
        assert(t.advance(*p,true).hold);
        assert(t.advance(*p,true).hold);
        assert(!t.advance(*p,true).hold);
    }
    {
        std::unique_ptr<Program> p(encodeMorse("A"));
        assert(p->segments.size()==4);
        assert(p->segments[0].ticks==1 && p->segments[0].high);
        assert(p->segments[1].ticks==1 && !p->segments[1].high);
        assert(p->segments[2].ticks==3 && p->segments[2].high);
        assert(p->segments[3].ticks==7 && !p->segments[3].high);
        MorseTransport t;
        std::string gate;
        int dot=0,dash=0;
        do{
            auto u=t.advance(*p);gate+=u.high?'1':'0';
            if(u.trigger){if(u.dash)++dash;else ++dot;}
        }while(!t.boundary(*p));
        assert(gate=="101110000000" && dot==1 && dash==1);
        assert(t.advance(*p).trigger);
    }
    {
        std::unique_ptr<Program> p(encodeMorse("ET A"));
        std::vector<int> lengths;
        for(auto& s:p->segments)lengths.push_back(s.ticks);
        assert((lengths==std::vector<int>{1,3,3,7,1,1,3,7}));
        MorseTransport t;
        int ticks=0;
        do{t.advance(*p);++ticks;}while(!t.boundary(*p));
        assert(ticks==1+3+3+7+1+1+3+7);
    }
    {
        std::unique_ptr<Program> p(encodeMorse("EE"));
        MorseTransport t;
        assert(t.advance(*p).trigger);
        auto u=t.advance(*p);
        assert(!u.high&&u.total==3);
        for(int i=0;i<2;++i){u=t.advance(*p);assert(!u.high&&u.total==3);}
        assert(t.advance(*p).trigger);
    }
    {
        std::unique_ptr<Program> p(encodeBaudot("  "));
        assert(p->frames.size()==2 && bits(*p)=="0010000100");
        std::unique_ptr<Program> m(encodeMorse("   \n"));
        assert(m->segments.empty());
        std::unique_ptr<Program> m2(encodeMorse("a?"));
        assert(!m2->segments.empty());
    }
    {
        assert(std::abs(effectiveGate(.6f,2.f,1.f)-.8f)<1e-6);
        assert(std::abs(effectiveGate(.6f,2.f,-1.f)-.4f)<1e-6);
        assert(effectiveGate(.6f,100.f,1.f)==1.f);
    }
    {
        Mailbox q;
        q.publish(encodeBaudot("A"));
        q.apply();assert(bits(*q.active)=="11000");
        q.publish(encodeBaudot("B"));q.publish(encodeBaudot("C"));
        assert(bits(*q.active)=="11000");
        q.apply();assert(bits(*q.active)=="01110");
        q.collect();
    }
    std::cout<<"All Baudot and Samuel encoder, transport, and CV tests passed.\n";
}


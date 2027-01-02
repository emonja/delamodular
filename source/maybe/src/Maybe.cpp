#include <rack.hpp>
using namespace rack;
Plugin* pluginInstance;

struct Maybe : Module {
    static constexpr int N = 5;
    enum Params { MASTER, MODE, CHANCE, NUM_PARAMS = CHANCE+N };
    enum Inputs { MASTER_CV, GATE, CV=GATE+N, NUM_INPUTS=CV+N };
    bool high[N] = {};
    bool passed[N] = {};

    Maybe() {
        config(NUM_PARAMS, NUM_INPUTS, N, N);
        configParam(MASTER, 0.f, 1.f, 1.f, "Master chance", "%", 0.f, 100.f);
        configInput(MASTER_CV, "Master chance (+10 percentage points/V)");
        configSwitch(MODE, 0.f, 1.f, 1.f, "Mode", {"Exclusive", "Independent"});
        for (int i=0;i<N;i++) {
            std::string row = std::to_string(i+1);
            configParam(CHANCE+i, 0.f, 1.f, .5f, "Chance "+row, "%", 0.f, 100.f);
            configInput(GATE+i, "Trigger / gate "+row);
            configInput(CV+i, "Chance "+row+" (+10 percentage points/V)");
            configOutput(i, "Accepted gate "+row);
            configLight(i, "Pass "+row);
        }
    }
    void onReset(const ResetEvent& e) override {
        Module::onReset(e);
        for (int i=0;i<N;i++) high[i]=passed[i]=false;
    }
    float probability(int param, int input) {
        return clamp(params[param].getValue()+0.1f*inputs[input].getVoltage(),0.f,1.f);
    }
    static bool toss(float p) {
        return p>=1.f || (p>0.f && random::uniform()<p);
    }
    void process(const ProcessArgs& args) override {
        // Resolve every edge before selecting a winner, including simultaneous falls.
        float v=0.f, voltage[N], weight[N]={};
        double total=0;
        bool busy=false;
        for (int i=0;i<N;i++) {
            if (inputs[GATE+i].isConnected()) v=inputs[GATE+i].getVoltage();
            voltage[i]=v;
            if (v<=.1f) high[i]=passed[i]=false;
            if (!high[i] && v>=1.f) {
                high[i]=true;
                weight[i]=probability(CHANCE+i,CV+i);
                total+=weight[i];
            }
            busy |= passed[i];
        }
        if (total>0) {
            float master=probability(MASTER,MASTER_CV);
            if (params[MODE].getValue()>=.5f) {
                for (int i=0;i<N;i++)
                    if (weight[i]>0.f) passed[i]=toss(master*weight[i]);
            } else if (!busy && toss(master)) {
                // A separate density draw keeps MASTER effective after normalization.
                double draw=random::uniform()*total;
                int winner=-1;
                for (int i=0;i<N;i++) {
                    if (weight[i]<=0.f) continue;
                    winner=i;
                    draw-=weight[i];
                    if (draw<0) break;
                }
                if (winner>=0) passed[winner]=true;
            }
        }
        for (int i=0;i<N;i++) {
            outputs[i].setVoltage(passed[i]?voltage[i]:0.f);
            lights[i].setSmoothBrightness(passed[i]?1.f:0.f,args.sampleTime);
        }
    }
};

struct MaybeWidget : ModuleWidget {
    MaybeWidget(Maybe* m) {
        setModule(m);
        setPanel(createPanel(asset::plugin(pluginInstance,"res/Maybe.svg")));
        box.size=Vec(150,380);
        for (float x:{10.f,140.f}) for (float y:{9.f,370.4f})
            addChild(createWidgetCentered<ScrewSilver>(Vec(x,y)));
        addParam(createParamCentered<RoundHugeBlackKnob>(Vec(41,92),m,Maybe::MASTER));
        addInput(createInputCentered<PJ301MPort>(Vec(92,92),m,Maybe::MASTER_CV));
        addParam(createParamCentered<CKSS>(Vec(128,92),m,Maybe::MODE));
        for (int i=0;i<Maybe::N;i++) {
            float y=170+38*i;
            addInput(createInputCentered<PJ301MPort>(Vec(27,y),m,Maybe::GATE+i));
            addParam(createParamCentered<RoundBlackKnob>(Vec(60,y),m,Maybe::CHANCE+i));
            addInput(createInputCentered<PJ301MPort>(Vec(92,y),m,Maybe::CV+i));
            addChild(createLightCentered<MediumLight<YellowLight>>(Vec(112,y),m,i));
            addOutput(createOutputCentered<PJ301MPort>(Vec(132,y),m,i));
        }
    }
};
Model* modelMaybe=createModel<Maybe,MaybeWidget>("Maybe");
void init(Plugin* p) {pluginInstance=p;p->addModel(modelMaybe);}

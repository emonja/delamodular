#include "plugin.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

constexpr int stepCount = 4;

// Each step keeps a rolling history. A playing voice owns a read-only window.
struct Voice {
    std::vector<float> history;
    int write = 0;
    int recorded = 0;
    int read = 0;
    int played = 0;
    int length = 0;
    int attack = 1;
    int release = 1;

    bool playing() const {
        return played < length;
    }

    void stop() {
        played = length;
    }

    void clear() {
        write = recorded = read = played = length = 0;
    }

    int next(int index) const {
        return index + 1 == static_cast<int>(history.size()) ? 0 : index + 1;
    }

    void record(float voltage, int size) {
        history[write] = voltage;
        write = next(write);
        recorded = std::min(recorded + 1, size);
    }

    bool start(int size, int attackFrames, int releaseFrames) {
        if (playing() || recorded < 3) {
            return false;
        }
        length = std::min(recorded, size);
        played = 0;
        const int capacity = static_cast<int>(history.size());
        read = (write + capacity - length) % capacity;
        attack = std::min(attackFrames, (length - 1) / 2);
        release = std::min(releaseFrames, (length - 1) / 2);
        return true;
    }

    float render() {
        const float rise = static_cast<float>(played) / attack;
        const float fall = static_cast<float>(length - 1 - played) / release;
        const float voltage = history[read] * std::min(1.f, std::min(rise, fall));
        read = next(read);
        ++played;
        return voltage;
    }
};

struct Narrow : Module {
    enum ParamIds {
        REC_ARM, PLAY_ARM = REC_ARM + stepCount, SIZE = PLAY_ARM + stepCount,
        SIZE_GLOBAL = SIZE + stepCount, REC_ALL, REC_RANDOM, PLAY_ALL, PLAY_RANDOM,
        STEP, RESET, PANIC, VOLUME, ATTACK, RELEASE, STEP_ATTACK,
        STEP_RELEASE = STEP_ATTACK + stepCount, NUM_PARAMS = STEP_RELEASE + stepCount
    };
    enum InputIds {
        CLOCK_IN, SIGNAL_IN, SYNC_IN, VOLUME_CV, REC_GATE,
        PLAY_GATE = REC_GATE + stepCount, NUM_INPUTS = PLAY_GATE + stepCount
    };
    enum OutputIds {
        CLOCK_THRU, SIGNAL_THRU, TRIG_OUT, SYNC_OUT, MIX_OUT, STEP_OUT,
        NUM_OUTPUTS = STEP_OUT + stepCount
    };
    enum LightIds {
        REC_LIGHT, PLAY_LIGHT = REC_LIGHT + stepCount, ACTIVE_LIGHT = PLAY_LIGHT + stepCount,
        REC_ALL_LIGHT = ACTIVE_LIGHT + stepCount, PLAY_ALL_LIGHT, NUM_LIGHTS
    };
    enum class Transport { Waiting, Ready, Active };

    std::array<Voice, stepCount> voices;
    dsp::SchmittTrigger clockEdge, syncEdge;
    dsp::BooleanTrigger stepButton, resetButton, panicButton;
    dsp::BooleanTrigger recAllButton, recRandomButton, playAllButton, playRandomButton;
    dsp::PulseGenerator handoff, playbackTrigger;
    Transport transport = Transport::Ready;
    int current = -1;
    bool hadSyncIn = false;
    bool hadSyncOut = false;
    float sampleRate = 0.f;

    Narrow() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        for (int i = 0; i < stepCount; ++i) {
            const std::string n = std::to_string(i + 1);
            configSwitch(REC_ARM + i, 0.f, 1.f, 0.f, "Record arm " + n, {"Off", "Armed"});
            configSwitch(PLAY_ARM + i, 0.f, 1.f, 0.f, "Play arm " + n, {"Off", "Armed"});
            configParam(SIZE + i, 50.f, 1000.f, 250.f, "Size " + n, " ms");
            configParam(STEP_ATTACK + i, 0.f, 250.f, 0.f, "Attack " + n, " ms");
            configParam(STEP_RELEASE + i, 0.f, 500.f, 0.f, "Release " + n, " ms");
            configInput(REC_GATE + i, "Record arm " + n);
            configInput(PLAY_GATE + i, "Play arm " + n);
            configOutput(STEP_OUT + i, "Step " + n);
        }
        configParam(SIZE_GLOBAL, 0.25f, 2.f, 1.f, "Global size multiplier", "%", 0.f, 100.f);
        configParam(VOLUME, 0.f, 1.f, 1.f, "Mix volume", "%", 0.f, 100.f);
        configParam(ATTACK, 1.f, 250.f, 5.f, "Attack", " ms");
        configParam(RELEASE, 1.f, 500.f, 5.f, "Release", " ms");
        configButton(REC_ALL, "Record all");
        configButton(REC_RANDOM, "Randomize record arms");
        configButton(PLAY_ALL, "Play all");
        configButton(PLAY_RANDOM, "Randomize play arms");
        configButton(STEP, "Manual step (standalone)");
        configButton(RESET, "Queue step 1 or start a stopped chain");
        configButton(PANIC, "Silence all playback");
        configInput(CLOCK_IN, "Clock");
        configInput(SIGNAL_IN, "Signal");
        configInput(SYNC_IN, "Sync handoff");
        configInput(VOLUME_CV, "Mix volume CV");
        configOutput(CLOCK_THRU, "Clock thru");
        configOutput(SIGNAL_THRU, "Signal thru");
        configOutput(TRIG_OUT, "Playback start trigger");
        configOutput(SYNC_OUT, "Sync handoff");
        configOutput(MIX_OUT, "Narrow mix");
        configBypass(CLOCK_IN, CLOCK_THRU);
        configBypass(SIGNAL_IN, SIGNAL_THRU);
    }

    void clearTransport(bool waits) {
        current = -1;
        transport = waits ? Transport::Waiting : Transport::Ready;
        handoff.reset();
    }

    void clearCapture() {
        for (auto& voice : voices) {
            voice.clear();
        }
        playbackTrigger.reset();
        clockEdge.reset();
        syncEdge.reset();
        clearTransport(inputs[SYNC_IN].isConnected());
    }

    void onSampleRateChange(const SampleRateChangeEvent& event) override {
        sampleRate = event.sampleRate;
        const int capacity = std::max(3, static_cast<int>(std::ceil(sampleRate)));
        for (auto& voice : voices) {
            voice.history.resize(capacity);
        }
        clearCapture();
    }

    void onReset(const ResetEvent& event) override {
        Module::onReset(event);
        clearCapture();
    }

    static void copyPort(Input& input, Output& output) {
        const int channels = input.getChannels();
        if (channels == 0) {
            output.setChannels(1);
            output.setVoltage(0.f);
            return;
        }
        output.setChannels(channels);
        for (int c = 0; c < channels; ++c) {
            output.setVoltage(input.getVoltage(c), c);
        }
    }

    static void mono(Output& output, float voltage) {
        output.setChannels(1);
        output.setVoltage(voltage);
    }

    bool allArmed(int first) {
        for (int i = 0; i < stepCount; ++i) {
            if (params[first + i].getValue() <= 0.5f) {
                return false;
            }
        }
        return true;
    }

    void setArms(int first, bool all, bool randomize) {
        if (!all && !randomize) {
            return;
        }
        const bool enable = !allArmed(first);
        for (int i = 0; i < stepCount; ++i) {
            params[first + i].setValue((randomize ? random::uniform() < 0.5f : enable) ? 1.f : 0.f);
        }
    }

    bool armed(int param, int gate) {
        auto& input = inputs[gate];
        if (input.isConnected()) {
            return input.getVoltage() >= 2.f;
        }
        return params[param].getValue() > 0.5f;
    }

    int frames(float ms) const {
        return std::max(1, static_cast<int>(std::lround(ms * sampleRate / 1000.f)));
    }

    int fadeTime(int overrideId, int globalId) {
        const float local = params[overrideId].getValue();
        return frames(local > 0.f ? local : params[globalId].getValue());
    }

    int sizeFor(int step, float multiplier) {
        const float ms = clamp(params[SIZE + step].getValue() * multiplier, 50.f, 1000.f);
        return std::max(3, std::min(static_cast<int>(voices[step].history.size()), frames(ms)));
    }

    int advance(bool linked, bool syncOutPatched) {
        if (transport == Transport::Waiting) {
            return -1;
        }
        if (transport == Transport::Ready) {
            transport = Transport::Active;
            current = 0;
        }
        else if (current == stepCount - 1 && linked) {
            // The next module was armed on step 4 and takes this same shared edge.
            transport = Transport::Waiting;
            current = -1;
        }
        else {
            current = (current + 1) % stepCount;
        }
        if (current == stepCount - 1 && syncOutPatched) {
            handoff.trigger(0.001f);
        }
        return current;
    }

    void process(const ProcessArgs& args) override {
        copyPort(inputs[CLOCK_IN], outputs[CLOCK_THRU]);
        copyPort(inputs[SIGNAL_IN], outputs[SIGNAL_THRU]);

        const bool syncInPatched = inputs[SYNC_IN].isConnected();
        const bool syncOutPatched = outputs[SYNC_OUT].isConnected();
        const bool linked = syncInPatched || syncOutPatched;
        if (hadSyncIn != syncInPatched || hadSyncOut != syncOutPatched) {
            clearTransport(syncInPatched);
            hadSyncIn = syncInPatched;
            hadSyncOut = syncOutPatched;
        }

        const bool clock = clockEdge.process(inputs[CLOCK_IN].getNormalVoltage(0.f), 0.1f, 2.f);
        const bool sync = syncEdge.process(inputs[SYNC_IN].getNormalVoltage(0.f), 0.1f, 2.f);
        const bool manual = stepButton.process(params[STEP].getValue() > 0.5f);
        const bool reset = resetButton.process(params[RESET].getValue() > 0.5f);
        const bool panic = panicButton.process(params[PANIC].getValue() > 0.5f);
        const bool recAll = recAllButton.process(params[REC_ALL].getValue() > 0.5f);
        const bool recRandom = recRandomButton.process(params[REC_RANDOM].getValue() > 0.5f);
        const bool playAll = playAllButton.process(params[PLAY_ALL].getValue() > 0.5f);
        const bool playRandom = playRandomButton.process(params[PLAY_RANDOM].getValue() > 0.5f);
        setArms(REC_ARM, recAll, recRandom);
        setArms(PLAY_ARM, playAll, playRandom);
        lights[REC_ALL_LIGHT].setBrightness(allArmed(REC_ARM) ? 1.f : 0.f);
        lights[PLAY_ALL_LIGHT].setBrightness(allArmed(PLAY_ARM) ? 1.f : 0.f);

        if (reset) {
            clearTransport(false);
        }
        const int selected = !reset && (clock || (manual && !linked))
            ? advance(linked, syncOutPatched) : -1;
        // A sync arriving on the same sample as a clock arms the *following* edge.
        if (sync && transport == Transport::Waiting) {
            transport = Transport::Ready;
        }
        if (panic) {
            for (auto& voice : voices) {
                voice.stop();
            }
            playbackTrigger.reset();
        }

        const float multiplier = params[SIZE_GLOBAL].getValue();
        const bool hasSignal = inputs[SIGNAL_IN].isConnected();
        const float signal = inputs[SIGNAL_IN].getNormalVoltage(0.f);
        float mix = 0.f;
        for (int i = 0; i < stepCount; ++i) {
            auto& voice = voices[i];
            const bool rec = armed(REC_ARM + i, REC_GATE + i);
            const bool play = armed(PLAY_ARM + i, PLAY_GATE + i);
            lights[REC_LIGHT + i].setBrightness(rec ? 1.f : 0.f);
            lights[PLAY_LIGHT + i].setBrightness(play ? 1.f : 0.f);
            lights[ACTIVE_LIGHT + i].setBrightness(current == i ? 1.f : 0.f);

            if (selected == i && play && !panic && voice.start(sizeFor(i, multiplier),
                    fadeTime(STEP_ATTACK + i, ATTACK), fadeTime(STEP_RELEASE + i, RELEASE))) {
                playbackTrigger.trigger(0.001f);
            }
            float voltage = 0.f;
            if (voice.playing()) {
                voltage = voice.render();
            }
            else if (rec && hasSignal && !voice.history.empty()) {
                voice.record(signal, sizeFor(i, multiplier));
            }
            mono(outputs[STEP_OUT + i], voltage);
            mix += voltage;
        }

        const float volumeCv = clamp(inputs[VOLUME_CV].getNormalVoltage(10.f) * 0.1f, 0.f, 1.f);
        mono(outputs[MIX_OUT], mix * params[VOLUME].getValue() * volumeCv);
        mono(outputs[TRIG_OUT], playbackTrigger.process(args.sampleTime) ? 10.f : 0.f);
        mono(outputs[SYNC_OUT], handoff.process(args.sampleTime) ? 10.f : 0.f);
    }
};

struct PanicButton : app::SvgSwitch {
    PanicButton() {
        momentary = true;
        addFrame(window::Svg::load(asset::plugin(pluginInstance, "res/NarrowPanic.svg")));
    }
};

struct NarrowWidget : ModuleWidget {
    NarrowWidget(Narrow* module) {
        setModule(module);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/NarrowPanel.svg")));

        addChild(createWidget<ScrewSilver>(Vec(15, 0)));
        addChild(createWidget<ScrewSilver>(Vec(270, 0)));
        addChild(createWidget<ScrewSilver>(Vec(15, 365)));
        addChild(createWidget<ScrewSilver>(Vec(270, 365)));

        const float steps[] = {65.f, 103.f, 141.f, 179.f};
        for (int i = 0; i < stepCount; ++i) {
            const float x = steps[i];
            addParam(createLightParamCentered<VCVLightLatch<RedLight>>(
                Vec(x, 82), module, Narrow::REC_ARM + i, Narrow::REC_LIGHT + i));
            addInput(createInputCentered<PJ301MPort>(Vec(x, 119), module, Narrow::REC_GATE + i));
            addParam(createParamCentered<RoundBlackKnob>(Vec(x, 156), module, Narrow::SIZE + i));
            addParam(createLightParamCentered<VCVLightLatch<GreenLight>>(
                Vec(x, 207), module, Narrow::PLAY_ARM + i, Narrow::PLAY_LIGHT + i));
            addInput(createInputCentered<PJ301MPort>(Vec(x, 245), module, Narrow::PLAY_GATE + i));
            addChild(createLightCentered<MediumLight<YellowLight>>(Vec(x, 273), module, Narrow::ACTIVE_LIGHT + i));
            addOutput(createOutputCentered<PJ301MPort>(Vec(x, 301), module, Narrow::STEP_OUT + i));
        }


        addParam(createLightParamCentered<VCVLightButton<RedLight>>(
            Vec(219, 82), module, Narrow::REC_ALL, Narrow::REC_ALL_LIGHT));
        addParam(createParamCentered<VCVButton>(Vec(219, 119), module, Narrow::REC_RANDOM));
        addParam(createParamCentered<RoundBlackKnob>(Vec(219, 156), module, Narrow::SIZE_GLOBAL));
        addParam(createLightParamCentered<VCVLightButton<GreenLight>>(
            Vec(219, 207), module, Narrow::PLAY_ALL, Narrow::PLAY_ALL_LIGHT));
        addParam(createParamCentered<VCVButton>(Vec(219, 245), module, Narrow::PLAY_RANDOM));

        addInput(createInputCentered<PJ301MPort>(Vec(269, 81), module, Narrow::SIGNAL_IN));
        addOutput(createOutputCentered<PJ301MPort>(Vec(269, 119), module, Narrow::SIGNAL_THRU));
        addInput(createInputCentered<PJ301MPort>(Vec(269, 157), module, Narrow::CLOCK_IN));
        addOutput(createOutputCentered<PJ301MPort>(Vec(269, 205), module, Narrow::CLOCK_THRU));
        addParam(createParamCentered<VCVButton>(Vec(269, 251), module, Narrow::STEP));
        addOutput(createOutputCentered<PJ301MPort>(Vec(269, 297), module, Narrow::TRIG_OUT));

        addParam(createParamCentered<PanicButton>(Vec(25, 341), module, Narrow::PANIC));
        addParam(createParamCentered<VCVButton>(Vec(63, 341), module, Narrow::RESET));
        addInput(createInputCentered<PJ301MPort>(Vec(103, 341), module, Narrow::SYNC_IN));
        addOutput(createOutputCentered<PJ301MPort>(Vec(141, 341), module, Narrow::SYNC_OUT));
        addInput(createInputCentered<PJ301MPort>(Vec(193, 341), module, Narrow::VOLUME_CV));
        addParam(createParamCentered<RoundBlackKnob>(Vec(231, 341), module, Narrow::VOLUME));
        addOutput(createOutputCentered<PJ301MPort>(Vec(269, 341), module, Narrow::MIX_OUT));
    }

    void appendContextMenu(ui::Menu* menu) override {
        auto* narrow = dynamic_cast<Narrow*>(module);
        if (!narrow) {
            return;
        }
        menu->addChild(new ui::MenuSeparator);
        menu->addChild(createMenuLabel("Playback envelope"));
        addTimeMenu(menu, narrow, "Global attack", Narrow::ATTACK, {1, 5, 20, 50, 100, 250});
        addTimeMenu(menu, narrow, "Global release", Narrow::RELEASE, {1, 5, 20, 50, 100, 250, 500});
        for (int i = 0; i < stepCount; ++i) {
            menu->addChild(createSubmenuItem("Step " + std::to_string(i + 1), "", [=](ui::Menu* stepMenu) {
                addTimeMenu(stepMenu, narrow, "Attack", Narrow::STEP_ATTACK + i, {0, 1, 5, 20, 50, 100, 250});
                addTimeMenu(stepMenu, narrow, "Release", Narrow::STEP_RELEASE + i, {0, 1, 5, 20, 50, 100, 250, 500});
            }));
        }
    }

    static void addTimeMenu(ui::Menu* menu, Narrow* narrow, const std::string& title,
            int paramId, const std::vector<int>& times) {
        menu->addChild(createSubmenuItem(title, "", [=](ui::Menu* submenu) {
            for (int ms : times) {
                const std::string name = ms == 0 ? "Use global" : std::to_string(ms) + " ms";
                submenu->addChild(createCheckMenuItem(name, "",
                    [=]() { return narrow->params[paramId].getValue() == ms; },
                    [=]() { narrow->getParamQuantity(paramId)->setValue(static_cast<float>(ms)); }));
            }
        }));
    }
};

} // namespace

Model* modelNarrow = createModel<Narrow, NarrowWidget>("Narrow");

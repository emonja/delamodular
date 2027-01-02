#include "plugin.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

struct BlindPanel : Module {
    enum ParamIds { REC_ARM_PARAM, PLAY_ARM_PARAM, SIZE_PARAM, NUM_PARAMS };
    enum InputIds { CLOCK_INPUT, SIGNAL_INPUT, NUM_INPUTS };
    enum OutputIds { CLOCK_OUTPUT, SIGNAL_OUTPUT, NARROW_OUTPUT, NUM_OUTPUTS };
    enum LightIds { REC_ARM_LIGHT, PLAY_ARM_LIGHT, NUM_LIGHTS };

    dsp::SchmittTrigger clockTrigger;
    std::vector<float> buffer;
    float sampleRate = 0.f;
    int writeIndex = 0;
    int recordedFrames = 0;
    int readIndex = 0;
    int readFrames = 0;
    int playLength = 0;
    int fadeFrames = 0;

    BlindPanel() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        configSwitch(REC_ARM_PARAM, 0.f, 1.f, 0.f, "Record arm", {"Off", "Armed"});
        configSwitch(PLAY_ARM_PARAM, 0.f, 1.f, 0.f, "Play arm", {"Off", "Armed"});
        configParam(SIZE_PARAM, 50.f, 1000.f, 250.f, "Buffer size", " ms");
        configInput(CLOCK_INPUT, "Clock");
        configInput(SIGNAL_INPUT, "Signal");
        configOutput(CLOCK_OUTPUT, "Clock thru");
        configOutput(SIGNAL_OUTPUT, "Signal thru");
        configOutput(NARROW_OUTPUT, "Narrow");
        configBypass(CLOCK_INPUT, CLOCK_OUTPUT);
        configBypass(SIGNAL_INPUT, SIGNAL_OUTPUT);
    }

    void clearCapture() {
        writeIndex = 0;
        recordedFrames = 0;
        readIndex = 0;
        readFrames = 0;
        playLength = 0;
        clockTrigger.reset();
    }

    void onSampleRateChange(const SampleRateChangeEvent& event) override {
        sampleRate = event.sampleRate;
        buffer.resize(std::max(1, static_cast<int>(std::ceil(sampleRate))));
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
        for (int channel = 0; channel < channels; ++channel) {
            output.setVoltage(input.getVoltage(channel), channel);
        }
    }

    void process(const ProcessArgs&) override {
        copyPort(inputs[CLOCK_INPUT], outputs[CLOCK_OUTPUT]);
        copyPort(inputs[SIGNAL_INPUT], outputs[SIGNAL_OUTPUT]);

        const bool recArmed = params[REC_ARM_PARAM].getValue() > 0.5f;
        const bool playArmed = params[PLAY_ARM_PARAM].getValue() > 0.5f;
        lights[REC_ARM_LIGHT].setBrightness(recArmed ? 1.f : 0.f);
        lights[PLAY_ARM_LIGHT].setBrightness(playArmed ? 1.f : 0.f);
        const bool edge = clockTrigger.process(
            inputs[CLOCK_INPUT].getNormalVoltage(0.f), 0.1f, 2.f);

        auto& output = outputs[NARROW_OUTPUT];
        output.setChannels(1);
        output.setVoltage(0.f);

        const int capacity = static_cast<int>(buffer.size());
        if (capacity == 0) {
            return;
        }

        // The active playback window, including its release, is read-only.
        if (readFrames == playLength) {
            const int size = std::max(1, std::min(capacity, static_cast<int>(
                std::lround(params[SIZE_PARAM].getValue() * sampleRate / 1000.f))));

            if (edge && playArmed && recordedFrames > 0) {
                playLength = std::min(recordedFrames, size);
                readFrames = 0;
                readIndex = (writeIndex + capacity - playLength) % capacity;
                fadeFrames = std::max(1, std::min(
                    playLength / 2, static_cast<int>(std::lround(sampleRate * 0.005f))));
            }
            else {
                if (recArmed && inputs[SIGNAL_INPUT].isConnected()) {
                    buffer[writeIndex] = inputs[SIGNAL_INPUT].getVoltage();
                    if (++writeIndex == capacity) {
                        writeIndex = 0;
                    }
                    recordedFrames = std::min(recordedFrames + 1, size);
                }
                return;
            }
        }

        const int distanceToEnd = playLength - 1 - readFrames;
        const int fadePosition = std::min(fadeFrames, std::min(readFrames, distanceToEnd));
        const float gain = static_cast<float>(fadePosition) / fadeFrames;
        output.setVoltage(buffer[readIndex] * gain);
        if (++readIndex == capacity) {
            readIndex = 0;
        }
        ++readFrames;
    }
};

struct BlindPanelWidget : ModuleWidget {
    BlindPanelWidget(BlindPanel* module) {
        setModule(module);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/BlindPanel.svg")));

        const float left = app::RACK_GRID_WIDTH;
        const float right = box.size.x - 2 * app::RACK_GRID_WIDTH;
        const float bottom = box.size.y - app::RACK_GRID_WIDTH;
        addChild(createWidget<ScrewSilver>(Vec(left, 0)));
        addChild(createWidget<ScrewSilver>(Vec(right, 0)));
        addChild(createWidget<ScrewSilver>(Vec(left, bottom)));
        addChild(createWidget<ScrewSilver>(Vec(right, bottom)));

        addLabel("IN", 34, 36);
        addLabel("THRU", 86, 36);
        addLabel("CLOCK", 60, 57);
        addLabel("SIGNAL", 60, 115);
        addLabel("REC ARM", 32, 178);
        addLabel("PLAY ARM", 88, 178);
        addLabel("SIZE", 60, 243);
        addLabel("NARROW OUT", 60, 311);

        addInput(createInputCentered<PJ301MPort>(
            Vec(34, 89), module, BlindPanel::CLOCK_INPUT));
        addOutput(createOutputCentered<PJ301MPort>(
            Vec(86, 89), module, BlindPanel::CLOCK_OUTPUT));
        addInput(createInputCentered<PJ301MPort>(
            Vec(34, 147), module, BlindPanel::SIGNAL_INPUT));
        addOutput(createOutputCentered<PJ301MPort>(
            Vec(86, 147), module, BlindPanel::SIGNAL_OUTPUT));

        addParam(createLightParamCentered<VCVLightLatch<RedLight>>(
            Vec(32, 211), module, BlindPanel::REC_ARM_PARAM, BlindPanel::REC_ARM_LIGHT));
        addParam(createLightParamCentered<VCVLightLatch<GreenLight>>(
            Vec(88, 211), module, BlindPanel::PLAY_ARM_PARAM, BlindPanel::PLAY_ARM_LIGHT));
        addParam(createParamCentered<RoundBlackKnob>(
            Vec(60, 278), module, BlindPanel::SIZE_PARAM));
        addOutput(createOutputCentered<PJ301MPort>(
            Vec(60, 344), module, BlindPanel::NARROW_OUTPUT));
    }

    void addLabel(const char* text, float x, float y) {
        auto* label = createWidget<ui::Label>(Vec(x - 44, y));
        label->box.size = Vec(88, 18);
        label->text = text;
        label->fontSize = 10.f;
        label->color = nvgRGB(220, 220, 220);
        label->alignment = ui::Label::CENTER_ALIGNMENT;
        addChild(label);
    }
};

Model* modelBlindPanel = createModel<BlindPanel, BlindPanelWidget>("BlindPanel");

// Generic JUCE wrapper: one plugin per effect, chosen at build time by EVOFX_ID.
#include <juce_audio_processors/juce_audio_processors.h>
#include "evofx/Registry.h"

class EvoFxProcessor : public juce::AudioProcessor {
public:
    EvoFxProcessor()
        : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), true)
                                          .withOutput("Out", juce::AudioChannelSet::stereo(), true)),
          fx(create()), state(*this, nullptr, "evofx", layout(*fx)) {
        for (auto& p : fx->params) raw.push_back(state.getRawParameterValue(p.id));
    }
    const juce::String getName() const override { return JucePlugin_Name; }
    void prepareToPlay(double sampleRate, int) override { pull(); fx->prepare(sampleRate); setLatencySamples(fx->latency()); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto out = l.getMainOutputChannelSet();
        return out == l.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
                if (auto bpm = pos->getBpm()) fx->setTempo(static_cast<float>(*bpm));
        pull();
        fx->process(buffer.getArrayOfWritePointers(), juce::jmin(buffer.getNumChannels(), 2), buffer.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& data) override {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, data);
    }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size)) state.replaceState(juce::ValueTree::fromXml(*xml));
    }
private:
    static std::unique_ptr<evofx::Effect> create() {
        for (auto& e : evofx::registry())
            if (juce::String(e.id) == EVOFX_ID) return e.create();
        jassertfalse;
        return nullptr;
    }
    static juce::AudioProcessorValueTreeState::ParameterLayout layout(const evofx::Effect& e) {
        juce::AudioProcessorValueTreeState::ParameterLayout out;
        for (auto& p : e.params) {
            const juce::ParameterID id{p.id, 1};
            if (p.choices != nullptr) {
                out.add(std::make_unique<juce::AudioParameterChoice>(id, p.name,
                        juce::StringArray::fromTokens(p.choices, "|", ""), static_cast<int>(p.def)));
            } else {
                juce::NormalisableRange<float> range(p.min, p.max);
                // Log-like knobs for wide positive ranges (frequencies, times).
                if (p.min > 0 && p.max / p.min >= 20) range.setSkewForCentre(std::sqrt(p.min * p.max));
                out.add(std::make_unique<juce::AudioParameterFloat>(id, p.name, range, p.def,
                        juce::AudioParameterFloatAttributes().withLabel(p.unit)));
            }
        }
        return out;
    }
    void pull() { for (size_t i = 0; i < raw.size(); ++i) fx->set(static_cast<int>(i), raw[i]->load()); }
    std::unique_ptr<evofx::Effect> fx;
    juce::AudioProcessorValueTreeState state;
    std::vector<std::atomic<float>*> raw;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EvoFxProcessor(); }

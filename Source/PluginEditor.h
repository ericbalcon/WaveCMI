#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class WaveCMIEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit WaveCMIEditor(WaveCMIProcessor&);
    ~WaveCMIEditor() override;
    void resized() override;
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff151411)); }

    static constexpr int baseW = 1600, baseH = 900;   // 16:9

private:
    WaveCMIProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    std::unique_ptr<juce::FileChooser> chooser;
    std::map<juce::String, float> lastSent;
    bool uiReady = false;
    int tick = 0;

    void timerCallback() override;
    void emit(const juce::String& id, const juce::var& obj);
    void handle(const juce::String& id, const juce::var& v);
    void sendAllParams(bool onlyChanged);
    void applyScale(int idx);
    juce::File presetDir() const;
    juce::File libraryDir() const;
    juce::Array<juce::File> libraryDirs() const;
    void sendAudioFile(const juce::File& f, bool fromLibrary);
    void sendLibrary(const juce::String& msg);
    juce::File dataDir() const;
    std::optional<juce::WebBrowserComponent::Resource> getResource(const juce::String& url);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveCMIEditor)
};

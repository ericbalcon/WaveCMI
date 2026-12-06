// Parameter definitions shared by the processor (APVTS) and documented for the UI.
// IDs: register params "r<i>_<key>", globals "g_<key>", effects "fx_<key>", sliders "sl<i>", switches "sw<i>".
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace wcmi {

enum class Kind { Lin, Exp, Int, Bool, Choice };
struct PDef { const char* key; const char* name; Kind kind; double mn, mx, def; const char* choices; };

// automatable per-register parameters (structural ones such as root/range/rate live in the state)
static const PDef REG_PARAMS[] = {
    {"map", "Keyboard", Kind::Bool, 0, 1, 0, nullptr},
    {"tune", "Tune", Kind::Lin, -24, 24, 0, nullptr},
    {"att", "Attack", Kind::Exp, 0.001, 5, 0.005, nullptr},
    {"dec", "Decay", Kind::Exp, 0.01, 8, 0.6, nullptr},
    {"sus", "Sustain", Kind::Lin, 0, 1, 0.9, nullptr},
    {"rel", "Damping", Kind::Exp, 0.01, 8, 0.4, nullptr},
    {"cutoff", "Filter", Kind::Lin, 0, 1, 1, nullptr},
    {"reso", "Resonance", Kind::Lin, 0, 0.95, 0.1, nullptr},
    {"track", "Filter Track", Kind::Lin, 0, 1, 1, nullptr},
    {"vol", "Level", Kind::Lin, 0, 1, 0.9, nullptr},
    {"vel", "Velocity", Kind::Lin, 0, 1, 0.6, nullptr},
    {"lrate", "Vibrato Rate", Kind::Exp, 0.1, 12, 5, nullptr},
    {"ldepth", "Vibrato Depth", Kind::Lin, 0, 1, 0, nullptr},
    {"ldelay", "Vibrato Delay", Kind::Lin, 0, 3, 0.3, nullptr},
    {"ltarget", "Vibrato On", Kind::Choice, 0, 2, 0, "Pitch|Filter|Level"},
    {"loop", "Loop", Kind::Bool, 0, 1, 0, nullptr},
    {"send", "FX Send", Kind::Lin, 0, 1, 0.3, nullptr},
    {"bits", "Resolution", Kind::Int, 3, 16, 8, nullptr},
    {"start", "Start Point", Kind::Lin, 0, 0.9, 0, nullptr},
};
static const PDef GLOBAL_PARAMS[] = {
    {"g_series", "System", Kind::Choice, 0, 1, 1, "Series I|Series II"},
    {"g_master", "Master Level", Kind::Lin, 0, 1, 0.8, nullptr},
    {"g_hiss", "Hiss", Kind::Lin, 0, 1, 0.06, nullptr},
    {"g_spread", "Channel Spread", Kind::Lin, 0, 1, 0.4, nullptr},
    {"sl0", "Slider 1", Kind::Lin, 0, 1, 0, nullptr},
    {"sl1", "Slider 2", Kind::Lin, 0, 1, 1, nullptr},
    {"sl2", "Slider 3", Kind::Lin, 0, 1, 1, nullptr},
    {"sw0", "Switch 1", Kind::Bool, 0, 1, 0, nullptr},
    {"sw1", "Switch 2", Kind::Bool, 0, 1, 0, nullptr},
    {"fx_drOn", "Drive On", Kind::Bool, 0, 1, 0, nullptr},
    {"fx_drive", "Drive Amount", Kind::Lin, 0, 1, 0.3, nullptr},
    {"fx_chOn", "Chorus On", Kind::Bool, 0, 1, 0, nullptr},
    {"fx_chRate", "Chorus Rate", Kind::Lin, 0, 1, 0.6, nullptr},
    {"fx_chDepth", "Chorus Depth", Kind::Lin, 0, 1, 0.5, nullptr},
    {"fx_chMix", "Chorus Mix", Kind::Lin, 0, 1, 0.5, nullptr},
    {"fx_dlOn", "Delay On", Kind::Bool, 0, 1, 0, nullptr},
    {"fx_dlTime", "Delay Time", Kind::Exp, 10, 2000, 375, nullptr},
    {"fx_dlSync", "Delay Sync", Kind::Choice, 0, 6, 0, "Free|1/4|1/8|1/8.|1/16|1/4T|1/2"},
    {"fx_dlFb", "Delay Feedback", Kind::Lin, 0, 0.95, 0.35, nullptr},
    {"fx_dlTone", "Delay Tone", Kind::Lin, 0, 1, 0.6, nullptr},
    {"fx_dlPing", "Delay Ping-Pong", Kind::Bool, 0, 1, 1, nullptr},
    {"fx_dlLevel", "Delay Level", Kind::Lin, 0, 1, 0.35, nullptr},
    {"fx_rvOn", "Reverb On", Kind::Bool, 0, 1, 1, nullptr},
    {"fx_rvSize", "Reverb Size", Kind::Lin, 0, 1, 0.55, nullptr},
    {"fx_rvDamp", "Reverb Damping", Kind::Lin, 0, 1, 0.45, nullptr},
    {"fx_rvPre", "Reverb Pre-Delay", Kind::Lin, 0, 250, 20, nullptr},
    {"fx_rvLevel", "Reverb Level", Kind::Lin, 0, 1, 0.3, nullptr},
    {"fx_eqLow", "EQ Low", Kind::Lin, -1, 1, 0, nullptr},
    {"fx_eqHigh", "EQ High", Kind::Lin, -1, 1, 0, nullptr},
};
static constexpr int NUM_REG_PARAMS = (int)(sizeof(REG_PARAMS) / sizeof(REG_PARAMS[0]));
static constexpr int NUM_GLOBAL_PARAMS = (int)(sizeof(GLOBAL_PARAMS) / sizeof(GLOBAL_PARAMS[0]));

inline juce::String regId(int r, const char* key) { return "r" + juce::String(r) + "_" + key; }

inline juce::NormalisableRange<float> rangeFor(const PDef& d) {
    if (d.kind == Kind::Exp) {
        const float mn = (float)d.mn, mx = (float)d.mx;
        return juce::NormalisableRange<float>(mn, mx,
            [](float s, float e, float n) { return s * std::pow(e / s, n); },
            [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); },
            [](float s, float e, float v) { return juce::jlimit(s, e, v); });
    }
    if (d.kind == Kind::Int) return juce::NormalisableRange<float>((float)d.mn, (float)d.mx, 1.0f);
    return juce::NormalisableRange<float>((float)d.mn, (float)d.mx);
}

inline std::unique_ptr<juce::RangedAudioParameter> makeParam(const juce::String& id, const juce::String& name, const PDef& d) {
    const juce::ParameterID pid{id, 1};
    if (d.kind == Kind::Bool) return std::make_unique<juce::AudioParameterBool>(pid, name, d.def > 0.5);
    if (d.kind == Kind::Choice) return std::make_unique<juce::AudioParameterChoice>(pid, name, juce::StringArray::fromTokens(d.choices, "|", ""), (int)d.def);
    if (d.kind == Kind::Int) return std::make_unique<juce::AudioParameterInt>(pid, name, (int)d.mn, (int)d.mx, (int)d.def);
    return std::make_unique<juce::AudioParameterFloat>(pid, name, rangeFor(d), (float)d.def);
}

} // namespace wcmi

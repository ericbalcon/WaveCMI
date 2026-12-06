// Host test: loads the built VST3 like a DAW would, without opening the editor.
// Checks: sound out of the box, every automatable parameter changes the sound, state round-trip.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <cstdio>

static double rmsOf(const juce::AudioBuffer<float>& b) { double t = 0; for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < b.getNumSamples(); ++i) t += b.getSample(c, i) * b.getSample(c, i); return std::sqrt(t / (b.getNumSamples() * b.getNumChannels())); }

static juce::AudioBuffer<float> renderNote(juce::AudioPluginInstance& p, int note, double secs, double offAt, int vel = 110) {
    const double sr = 44100; const int bs = 256; const int total = (int)(secs * sr);
    juce::AudioBuffer<float> out(2, total), blk(2, bs);
    p.reset();
    for (int pos = 0; pos < total; pos += bs) {
        juce::MidiBuffer m; int n = std::min(bs, total - pos);
        if (pos == 0) m.addEvent(juce::MidiMessage::noteOn(1, note, (juce::uint8)vel), 0);
        int off = (int)(offAt * sr); if (off >= pos && off < pos + n) m.addEvent(juce::MidiMessage::noteOff(1, note), off - pos);
        blk.setSize(2, n, false, false, true); blk.clear(); p.processBlock(blk, m);
        for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, blk, c, 0, n);
    }
    return out;
}
static double diffDb(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    double t = 0; int n = std::min(a.getNumSamples(), b.getNumSamples());
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { double d = a.getSample(c, i) - b.getSample(c, i); t += d * d; }
    return 20 * std::log10(std::sqrt(t / (2.0 * n)) / std::max(1e-12, rmsOf(a)));
}

// map the display names the host sees back to our parameter IDs
static juce::String idOf(juce::AudioProcessorParameter* p) {
    static const char* keys[][2] = {{"Keyboard","map"},{"Tune","tune"},{"Attack","att"},{"Decay","dec"},{"Sustain","sus"},{"Damping","rel"},{"Filter","cutoff"},{"Resonance","reso"},{"Filter Track","track"},{"Level","vol"},{"Velocity","vel"},{"Vibrato Rate","lrate"},{"Vibrato Depth","ldepth"},{"Vibrato Delay","ldelay"},{"Vibrato On","ltarget"},{"Loop","loop"},{"FX Send","send"},{"Resolution","bits"},{"Start Point","start"}};
    static const char* glob[][2] = {{"System","g_series"},{"Master Level","g_master"},{"Hiss","g_hiss"},{"Channel Spread","g_spread"},{"Slider 1","sl0"},{"Slider 2","sl1"},{"Slider 3","sl2"},{"Switch 1","sw0"},{"Switch 2","sw1"},
      {"Drive On","fx_drOn"},{"Drive Amount","fx_drive"},{"Chorus On","fx_chOn"},{"Chorus Rate","fx_chRate"},{"Chorus Depth","fx_chDepth"},{"Chorus Mix","fx_chMix"},{"Delay On","fx_dlOn"},{"Delay Time","fx_dlTime"},{"Delay Sync","fx_dlSync"},{"Delay Feedback","fx_dlFb"},{"Delay Tone","fx_dlTone"},{"Delay Ping-Pong","fx_dlPing"},{"Delay Level","fx_dlLevel"},
      {"Reverb On","fx_rvOn"},{"Reverb Size","fx_rvSize"},{"Reverb Damping","fx_rvDamp"},{"Reverb Pre-Delay","fx_rvPre"},{"Reverb Level","fx_rvLevel"},{"EQ Low","fx_eqLow"},{"EQ High","fx_eqHigh"}};
    auto n = p->getName(100);
    for (auto& g : glob) if (n == g[0]) return g[1];
    if (n.length() > 2 && n[1] == ' ' && n[0] >= 'A' && n[0] <= 'H') { auto rest = n.substring(2); for (auto& k : keys) if (rest == k[0]) return "r" + juce::String(n[0] - 'A') + "_" + k[1]; }
    return {};
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::printf("usage: HostTest <WaveCMI.vst3>\n"); return 2; }
    juce::AudioPluginFormatManager fm; fm.addDefaultFormats();
    juce::OwnedArray<juce::PluginDescription> types; juce::VST3PluginFormat vst3;
    vst3.findAllTypesForFile(types, argv[1]);
    if (types.isEmpty()) { std::printf("plugin not found\n"); return 2; }
    juce::String err;
    auto p = fm.createPluginInstance(*types[0], 44100, 256, err);
    if (!p) { std::printf("load failed: %s\n", err.toRawUTF8()); return 2; }
    p->enableAllBuses(); p->disableNonMainBuses();
    p->setPlayConfigDetails(0, 2, 44100, 256); p->prepareToPlay(44100, 256);
    int fails = 0;
    auto base = renderNote(*p, 60, 1.5, 0.9);
    double r = rmsOf(base); bool ok = r > 0.005;
    std::printf("%-34s %.4f rms  %s\n", "sound without editor (reg A)", r, ok ? "OK" : "FAIL"); fails += !ok;

    auto& params = p->getParameters();
    std::printf("%d parameters exposed to the host\n", params.size());
    // every automatable parameter of register A + globals/effects must change the sound
    juce::StringArray skipSilentOk = {"r0_map"};
    for (auto* prm : params) {
        auto id = idOf(prm);
        if (!(id.startsWith("r0_") || id.startsWith("g_") || id.startsWith("fx_") || id.startsWith("sl") || id.startsWith("sw"))) continue;
        float old = prm->getValue();
        float nv = old > 0.5f ? 0.1f : 0.9f;
        if (id == "fx_dlTime" || id == "fx_dlFb" || id == "fx_dlTone" || id == "fx_dlPing" || id == "fx_dlLevel" || id == "fx_dlSync") { params[0]->getValue(); }
        // context so that the parameter is heard
        auto setById = [&](const juce::String& k, float v) { for (auto* q : params) if (idOf(q) == k) q->setValueNotifyingHost(v); };
        if (id.startsWith("fx_dl") && id != "fx_dlOn") setById("fx_dlOn", 1);
        if (id.startsWith("fx_ch") && id != "fx_chOn") setById("fx_chOn", 1);
        if (id.startsWith("fx_dr") && id != "fx_drOn") setById("fx_drOn", 1);
        if (id == "r0_reso") setById("r0_cutoff", 0.6f);
        if (id == "r0_lrate" || id == "r0_ldelay" || id == "r0_ltarget") setById("r0_ldepth", 0.5f);
        if (id == "sw1") setById("r0_loop", 0);
        const bool longNote = id == "r0_loop" || id == "sw1"; const double secs = longNote ? 4.0 : 2.5, offT = longNote ? 3.5 : 0.6;
        auto a = renderNote(*p, id == "r0_track" ? 36 : 60, secs, offT, id == "r0_vel" ? 40 : 110);
        prm->setValueNotifyingHost(nv);
        auto b = renderNote(*p, id == "r0_track" ? 36 : 60, secs, offT, id == "r0_vel" ? 40 : 110);
        prm->setValueNotifyingHost(old);
        if (id.startsWith("fx_dl") && id != "fx_dlOn") setById("fx_dlOn", 0);
        if (id.startsWith("fx_ch") && id != "fx_chOn") setById("fx_chOn", 0);
        if (id.startsWith("fx_dr") && id != "fx_drOn") setById("fx_drOn", 0);
        if (id == "r0_reso") setById("r0_cutoff", 1);
        if (id == "sw1") setById("r0_loop", 1);
        if (id == "r0_lrate" || id == "r0_ldelay" || id == "r0_ltarget") setById("r0_ldepth", 0);
        double d = diffDb(a, b);
        bool pass = d > -45 || (id == "r0_start" && d > -60);
        // sw0 (sustain) only shows after note-off, sw1 (loop) only on non-looping sounds: tolerated if tiny
        std::printf("%-34s %7.1f dB  %s\n", (id + " (" + prm->getName(40) + ")").toRawUTF8(), d, pass ? "OK" : "FAIL"); fails += !pass;
    }
    // state round trip: change a few params, save, reload in a fresh instance, compare sound
    for (auto* q : params) { auto k = idOf(q); if (k == "r0_cutoff") q->setValueNotifyingHost(0.4f); if (k == "fx_rvOn") q->setValueNotifyingHost(0.0f); if (k == "g_hiss") q->setValueNotifyingHost(0.0f); }
    juce::MemoryBlock st; p->getStateInformation(st);
    auto ref = renderNote(*p, 60, 1.5, 0.9);
    auto p2 = fm.createPluginInstance(*types[0], 44100, 256, err);
    p2->setPlayConfigDetails(0, 2, 44100, 256); p2->prepareToPlay(44100, 256);
    p2->setStateInformation(st.getData(), (int)st.getSize());
    auto got = renderNote(*p2, 60, 1.5, 0.9);
    double d = diffDb(ref, got); ok = d < -30;
    std::printf("%-34s %7.1f dB difference, state %zu bytes  %s\n", "state save / restore", d, st.getSize(), ok ? "OK" : "FAIL"); fails += !ok;
    p->releaseResources(); p2->releaseResources();
    std::printf("\n%s (%d failures)\n", fails ? "SOME TESTS FAILED" : "ALL HOST TESTS PASSED", fails);
    return fails ? 1 : 0;
}

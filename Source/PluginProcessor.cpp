#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BinaryData.h"

// parsed on demand (no static juce::var: it would be destroyed after JUCE at DLL unload)
static juce::var factoryMeta() { return juce::JSON::parse(juce::String::fromUTF8(BinaryData::defaults_json, BinaryData::defaults_jsonSize)); }

using namespace wcmi;

juce::AudioProcessorValueTreeState::ParameterLayout WaveCMIProcessor::createLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (int r = 0; r < NREG; ++r) {
        auto grp = std::make_unique<juce::AudioProcessorParameterGroup>("reg" + juce::String(r), "Register " + juce::String::charToString((juce::juce_wchar)('A' + r)), " | ");
        for (auto& d : REG_PARAMS) {
            PDef dd = d;
            if (r == 0 && juce::String(d.key) == "map") dd.def = 1;   // register A plays on the keyboard by default
            if (juce::String(d.key) == "loop") dd.def = (double)factoryMeta()[r]["loop"];
            grp->addChild(makeParam(regId(r, d.key), juce::String::charToString((juce::juce_wchar)('A' + r)) + " " + d.name, dd));
        }
        layout.add(std::move(grp));
    }
    for (auto& d : GLOBAL_PARAMS) layout.add(makeParam(d.key, d.name, d));
    return layout;
}

WaveCMIProcessor::WaveCMIProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Sampling Input", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createLayout()) {
    for (int r = 0; r < NREG; ++r)
        for (auto& d : REG_PARAMS) regRaw[r].push_back(apvts.getRawParameterValue(regId(r, d.key)));
    for (auto& d : GLOBAL_PARAMS) globRaw.push_back(apvts.getRawParameterValue(d.key));
    for (int i = 0; i < 3; ++i) patchA[i].store(patch[i]);
    for (int i = 0; i < 2; ++i) swpA[i].store(swp[i]);
    trash.reserve(64);
    // factory registers so the instrument plays before the editor has ever been opened
    auto meta = factoryMeta();
    for (int r = 0; r < NREG; ++r) {
        auto m = meta[r]; auto& s = structural[r];
        s.root = (double)m["root"]; s.rate = (double)m["rate"]; s.loopS = (double)m["loopS"]; s.loopE = (double)m["loopE"];
        s.maxv = (int)m["maxv"]; s.lo = (int)m["lo"]; s.hi = (int)m["hi"]; structPending[r] = true;
        int size = 0; auto* data = BinaryData::getNamedResource(("reg" + juce::String(r) + "_raw").toRawUTF8(), size);
        if (data && size > 1) {
            auto b = std::make_shared<Buffer>(); b->rate = s.rate; b->d.resize((size_t)size / 2);
            auto* p = reinterpret_cast<const uint8_t*>(data);
            for (size_t i = 0; i < b->d.size(); ++i) { int v = p[2 * i] | (p[2 * i + 1] << 8); if (v > 32767) v -= 65536; b->d[i] = (float)v / 32767.0f; }
            current[r] = b;
        }
    }
}

bool WaveCMIProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void WaveCMIProcessor::prepareToPlay(double sr, int block) {
    sampleRateHz = sr;
    engine.prepare(sr, std::max(block, 16) * 2);
    {
        const juce::SpinLock::ScopedLockType sl(swapLock);
        for (int r = 0; r < NREG; ++r) {
            if (current[r]) { active[r] = current[r]; engine.data[r] = active[r].get(); }
            hasPending[r] = false;
            structPending[r] = true;
        }
        seqPending = seqStore; seqHasPending = true;
    }
}

void WaveCMIProcessor::readParams() {
    for (int r = 0; r < NREG; ++r) {
        auto& p = engine.R[r]; auto& v = regRaw[r];
        int k = 0;
        p.map = v[k++]->load() > 0.5f; p.tune = v[k++]->load(); p.att = v[k++]->load(); p.dec = v[k++]->load(); p.sus = v[k++]->load();
        p.rel = v[k++]->load(); p.cutoff = v[k++]->load(); p.reso = v[k++]->load(); p.track = v[k++]->load(); p.vol = v[k++]->load();
        p.vel = v[k++]->load(); p.lrate = v[k++]->load(); p.ldepth = v[k++]->load(); p.ldelay = v[k++]->load();
        p.ltarget = (int)std::lround(v[k++]->load()); p.loop = v[k++]->load() > 0.5f; p.send = v[k++]->load();
        p.bits = (int)std::lround(v[k++]->load()); p.start = v[k++]->load();
    }
    int k = 0; auto& g = engine.g; auto& f = engine.fx;
    g.series = (int)std::lround(globRaw[k++]->load()) + 1; g.master = globRaw[k++]->load(); g.hiss = globRaw[k++]->load(); g.spread = globRaw[k++]->load();
    double sl[3]; sl[0] = globRaw[k++]->load(); sl[1] = globRaw[k++]->load(); sl[2] = globRaw[k++]->load();
    int sw[2]; sw[0] = globRaw[k++]->load() > 0.5f; sw[1] = globRaw[k++]->load() > 0.5f;
    f.drOn = globRaw[k++]->load() > 0.5f; f.drive = globRaw[k++]->load();
    f.chOn = globRaw[k++]->load() > 0.5f; f.chRate = globRaw[k++]->load(); f.chDepth = globRaw[k++]->load(); f.chMix = globRaw[k++]->load();
    f.dlOn = globRaw[k++]->load() > 0.5f; f.dlTime = globRaw[k++]->load(); f.dlSync = (int)std::lround(globRaw[k++]->load()); f.dlFb = globRaw[k++]->load();
    f.dlTone = globRaw[k++]->load(); f.dlPing = globRaw[k++]->load() > 0.5f; f.dlLevel = globRaw[k++]->load();
    f.rvOn = globRaw[k++]->load() > 0.5f; f.rvSize = globRaw[k++]->load(); f.rvDamp = globRaw[k++]->load(); f.rvPre = globRaw[k++]->load(); f.rvLevel = globRaw[k++]->load();
    f.eqLow = globRaw[k++]->load(); f.eqHigh = globRaw[k++]->load();
    int pt[3] = {patchA[0].load(), patchA[1].load(), patchA[2].load()}, sp[2] = {swpA[0].load(), swpA[1].load()};
    int hold = g.hold;
    applyPatching(g, pt, sl, sp, sw);
    int newHold = g.hold; g.hold = hold; engine.setHold(newHold);
}

void WaveCMIProcessor::applyPendingSwaps() {
    const juce::SpinLock::ScopedTryLockType sl(swapLock);
    if (!sl.isLocked()) return;
    for (int r = 0; r < NREG; ++r) {
        if (structPending[r]) {
            auto& s = structural[r]; auto& p = engine.R[r];
            p.root = s.root; p.maxv = s.maxv; p.lo = s.lo; p.hi = s.hi; p.rate = s.rate; p.loopS = s.loopS; p.loopE = s.loopE;
            structPending[r] = false;
        }
        if (hasPending[r] && trash.size() < trash.capacity()) {
            if (active[r]) { engine.killRegister(r); trash.push_back({std::move(active[r]), juce::Time::getMillisecondCounter()}); }
            active[r] = std::move(pending[r]);
            engine.data[r] = active[r] ? active[r].get() : nullptr;
            hasPending[r] = false;
        }
    }
    if (seqHasPending) { engine.seqEv.swap(seqPending); engine.seqLen = seqLen; seqHasPending = false; }
}

void WaveCMIProcessor::freeOldTrash() {
    std::vector<std::shared_ptr<Buffer>> toFree;
    {
        const juce::SpinLock::ScopedLockType sl(swapLock);
        auto now = juce::Time::getMillisecondCounter();
        for (size_t i = 0; i < trash.size();) {
            if (now - trash[i].t > 2000) { toFree.push_back(std::move(trash[i].b)); trash.erase(trash.begin() + (long)i); }
            else ++i;
        }
    }
}

void WaveCMIProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    const int N = buffer.getNumSamples();
    auto inBus = getBusBuffer(buffer, true, 0);
    // ---- recording from the sampling input
    if (recArmed.load() && inBus.getNumChannels() > 0 && !recBuf.empty()) {
        float pk = 0; int pos = recPos.load();
        for (int i = 0; i < N; ++i) {
            float s = 0; for (int c = 0; c < inBus.getNumChannels(); ++c) s += inBus.getSample(c, i);
            s /= (float)inBus.getNumChannels(); pk = std::max(pk, std::abs(s));
            if (!recRunning.load() && std::abs(s) > recThr) recRunning = true;
            if (recRunning.load() && pos < (int)recBuf.size()) recBuf[(size_t)pos++] = s;
        }
        recPos = pos; recLevel = recLevel.load() * 0.8f + pk * 0.2f;
        if (pos >= (int)recBuf.size()) { recArmed = false; recDone = true; }
    }
    readParams();
    applyPendingSwaps();
    if (panicReq.exchange(false)) engine.panic();
    if (resetReq.exchange(false)) engine.resetState();

    // ---- transport / sequencer
    bool hostPlaying = false; double ppq = 0, bpm = internalTempo.load();
    if (auto* ph = getPlayHead()) {
        if (auto pos = ph->getPosition()) {
            if (auto b = pos->getBpm()) bpm = *b;
            hostPlaying = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) ppq = *q; else hostPlaying = false;
        }
    }
    const bool useHost = hostPlaying && !engine.seqEv.empty();
    const bool wasInternal = engine.seqPlay;
    engine.seqPlay = internalPlay.load() && !useHost;
    if (wasInternal && !engine.seqPlay) engine.stopSeq();
    if (engine.seqPlay && !wasInternal) engine.seqPos = 0;
    engine.seqTempo = useHost ? bpm : internalTempo.load();

    // ---- notes from the UI keyboard
    {
        int s1, n1, s2, n2; noteFifo.prepareToRead(noteFifo.getNumReady(), s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) { auto& m = notes[(size_t)(s1 + i)]; if (m.on) engine.noteOn(m.n, m.v); else engine.noteOff(m.n); }
        for (int i = 0; i < n2; ++i) { auto& m = notes[(size_t)(s2 + i)]; if (m.on) engine.noteOn(m.n, m.v); else engine.noteOff(m.n); }
        noteFifo.finishedRead(n1 + n2);
    }

    // ---- render in segments split at MIDI events (sample accurate)
    buffer.clear();
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
    std::vector<float>* dummy = nullptr; (void)dummy;
    int pos = 0;
    auto renderTo = [&](int end) {
        while (pos < end) {
            int n = std::min(end - pos, 256);
            engine.runSeq(n, engine.seqTempo / 60.0 / sampleRateHz, useHost, ppq + (double)pos * bpm / 60.0 / sampleRateHz);
            engine.render(L + pos, R + pos, n);
            pos += n;
        }
    };
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        renderTo(juce::jlimit(0, N, meta.samplePosition));
        if (msg.isNoteOn()) engine.noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) engine.noteOff(msg.getNoteNumber());
        else if (msg.isPitchWheel()) engine.g.bend = (msg.getPitchWheelValue() - 8192) / 8192.0 * 2;
        else if (msg.isController() && msg.getControllerNumber() == 1) engine.g.mw = msg.getControllerValue() / 127.0;
        else if (msg.isController() && msg.getControllerNumber() == 64) {
            if (auto* p = apvts.getParameter("sw0")) p->setValueNotifyingHost(msg.getControllerValue() > 63 ? 1.0f : 0.0f);
            engine.setHold(msg.getControllerValue() > 63 && swpA[0].load() == SW_SUSTAIN ? 1 : 0);
            sliderDirty = true;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.panic();
    }
    renderTo(N);
    if (buffer.getNumChannels() > 2) for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, N);

    // ---- status for the UI (try-lock only)
    const juce::SpinLock::ScopedTryLockType sl(statusLock);
    if (sl.isLocked()) {
        if (status.voices.capacity() < MAXV) return;   // reserved on the message thread
        status.voices.clear();
        engine.forEachActive([&](int r, double p, int ch) { if (status.voices.size() < status.voices.capacity()) status.voices.push_back({(double)r, p, (double)ch}); });
        for (int r = 0; r < NREG; ++r) status.lv[r] = engine.lvOut[r];
        status.beat = (engine.seqPlay || useHost) ? engine.curBeat : -1;
        status.hostPlaying = useHost;
    }
}

WaveCMIProcessor::Status WaveCMIProcessor::getStatus() {
    Status s;
    const juce::SpinLock::ScopedLockType sl(statusLock);
    if (status.voices.capacity() < MAXV) status.voices.reserve(MAXV);
    s = status;
    freeOldTrash();
    return s;
}

// ------------------------------------------------------------------ UI calls
void WaveCMIProcessor::uiSetParam(const juce::String& id, double value) {
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(id))) {
        float n = p->convertTo0to1((float)value);
        if (std::abs(p->getValue() - n) > 1e-6f) { p->beginChangeGesture(); p->setValueNotifyingHost(n); p->endChangeGesture(); }
    }
}

void WaveCMIProcessor::uiSetStructural(int r, const juce::String& key, double v) {
    if (r < 0 || r >= NREG) return;
    const juce::SpinLock::ScopedLockType sl(swapLock);
    auto& s = structural[r];
    if (key == "root") s.root = v; else if (key == "maxv") s.maxv = (int)v; else if (key == "lo") s.lo = (int)v; else if (key == "hi") s.hi = (int)v;
    else if (key == "rate") s.rate = v; else if (key == "loopS") s.loopS = v; else if (key == "loopE") s.loopE = v;
    else return;
    structPending[r] = true;
}

juce::String WaveCMIProcessor::int16ToB64(const float* d, size_t n) {
    juce::MemoryBlock mb(n * 2);
    auto* p = static_cast<uint8_t*>(mb.getData());
    for (size_t i = 0; i < n; ++i) { int v = juce::jlimit(-32768, 32767, (int)std::lround(d[i] * 32767.0f)); p[2 * i] = (uint8_t)(v & 255); p[2 * i + 1] = (uint8_t)((v >> 8) & 255); }
    return juce::Base64::toBase64(mb.getData(), mb.getSize());
}

std::vector<float> WaveCMIProcessor::b64ToFloat(const juce::String& b64) {
    juce::MemoryOutputStream mo;
    juce::Base64::convertFromBase64(mo, b64);
    auto n = mo.getDataSize() / 2; std::vector<float> out(n);
    auto* p = static_cast<const uint8_t*>(mo.getData());
    for (size_t i = 0; i < n; ++i) { int v = p[2 * i] | (p[2 * i + 1] << 8); if (v > 32767) v -= 65536; out[i] = (float)v / 32767.0f; }
    return out;
}

void WaveCMIProcessor::uiSetRegisterPcm(int r, double rate, const juce::String& b64) {
    if (r < 0 || r >= NREG) return;
    std::shared_ptr<Buffer> nb;
    if (b64.isNotEmpty()) { auto b = std::make_shared<Buffer>(); b->d = b64ToFloat(b64); b->rate = rate; if (!b->d.empty()) nb = b; }
    const juce::SpinLock::ScopedLockType sl(swapLock);
    current[r] = nb; pending[r] = nb; hasPending[r] = true;
    structural[r].rate = rate; structPending[r] = true;
}

void WaveCMIProcessor::uiNote(int n, double v, bool on) {
    int s1, n1, s2, n2; noteFifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0) notes[(size_t)s1] = {n, (float)v, on}; else if (n2 > 0) notes[(size_t)s2] = {n, (float)v, on};
    noteFifo.finishedWrite(n1 + n2);
}
void WaveCMIProcessor::uiPanic() { panicReq = true; }

void WaveCMIProcessor::uiSetSeq(const juce::var& ev, double len, double tempo) {
    std::vector<SeqEvent> v; juce::String s;
    if (auto* arr = ev.getArray()) {
        v.reserve((size_t)arr->size());
        for (auto& e : *arr) if (auto* a = e.getArray(); a && a->size() >= 5) {
            SeqEvent se{(double)(*a)[0], (double)(*a)[1], (int)(*a)[2], (int)(*a)[3], (double)(*a)[4]}; v.push_back(se);
            s << se.beat << "," << se.dur << "," << se.note << "," << se.reg << "," << se.vel << ";";
        }
    }
    const juce::SpinLock::ScopedLockType sl(swapLock);
    seqStore = v; seqPending = std::move(v); seqLen = std::max(0.25, len); seqHasPending = true; seqString = s; seqTempo = tempo;
    if (tempo > 0) internalTempo = tempo;
}
void WaveCMIProcessor::uiTransport(bool play, double tempo) { if (tempo > 0) internalTempo = tempo; internalPlay = play; }

static int destIndex(const juce::String& s, bool slider) {
    if (slider) { const char* n[] = {"NONE", "VIBRATO", "FILTER", "VOLUME", "PITCH", "RESONANCE"}; for (int i = 0; i < 6; ++i) if (s == n[i]) return i; }
    else { const char* n[] = {"NONE", "SUSTAIN", "LOOP", "VIBRATO", "OCTAVE UP"}; for (int i = 0; i < 5; ++i) if (s == n[i]) return i; }
    return 0;
}
void WaveCMIProcessor::uiSetPatch(const juce::var& p, const juce::var& s) {
    if (auto* a = p.getArray()) for (int i = 0; i < 3 && i < a->size(); ++i) { patch[i] = destIndex((*a)[i].toString(), true); patchA[i] = patch[i]; }
    if (auto* a = s.getArray()) for (int i = 0; i < 2 && i < a->size(); ++i) { swp[i] = destIndex((*a)[i].toString(), false); swpA[i] = swp[i]; }
}

void WaveCMIProcessor::recArm(double thr) {
    recArmed = false; recRunning = false; recDone = false;
    recRate = sampleRateHz; recBuf.assign((size_t)(sampleRateHz * 120), 0.f); recPos = 0; recThr = (float)thr;
    recArmed = true;
}
void WaveCMIProcessor::recStop() { if (recArmed.load()) { recArmed = false; recDone = true; } }
bool WaveCMIProcessor::takeRecording(juce::String& b64, double& rate) {
    if (!recDone.exchange(false)) return false;
    int n = recPos.load(); if (n <= 0) return false;
    float pk = 0; for (int i = 0; i < n; ++i) pk = std::max(pk, std::abs(recBuf[(size_t)i]));
    std::vector<float> d(recBuf.begin(), recBuf.begin() + n); if (pk > 0) for (auto& x : d) x *= 0.95f / pk;
    b64 = int16ToB64(d.data(), d.size()); rate = recRate; recBuf.clear(); recBuf.shrink_to_fit();
    return true;
}

// ------------------------------------------------------------------ state
void WaveCMIProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("WaveCMI");
    root.setProperty("version", JucePlugin_VersionString, nullptr);
    root.appendChild(apvts.copyState(), nullptr);
    {
        const juce::SpinLock::ScopedLockType sl(swapLock);
        for (int r = 0; r < NREG; ++r) {
            juce::ValueTree reg("Reg"); auto& s = structural[r];
            reg.setProperty("i", r, nullptr); reg.setProperty("root", s.root, nullptr); reg.setProperty("maxv", s.maxv, nullptr);
            reg.setProperty("lo", s.lo, nullptr); reg.setProperty("hi", s.hi, nullptr); reg.setProperty("rate", s.rate, nullptr);
            reg.setProperty("loopS", s.loopS, nullptr); reg.setProperty("loopE", s.loopE, nullptr);
            if (current[r]) {
                juce::MemoryBlock mb(current[r]->d.size() * 2); auto* p = static_cast<int16_t*>(mb.getData());
                for (size_t i = 0; i < current[r]->d.size(); ++i) p[i] = (int16_t)juce::jlimit(-32768, 32767, (int)std::lround(current[r]->d[i] * 32767.0f));
                reg.setProperty("pcm", mb, nullptr); reg.setProperty("pcmRate", current[r]->rate, nullptr);
            }
            root.appendChild(reg, nullptr);
        }
        root.setProperty("seq", seqString, nullptr); root.setProperty("seqLen", seqLen, nullptr); root.setProperty("seqTempo", seqTempo, nullptr);
    }
    root.setProperty("patch", juce::String(patch[0]) + "," + juce::String(patch[1]) + "," + juce::String(patch[2]), nullptr);
    root.setProperty("swp", juce::String(swp[0]) + "," + juce::String(swp[1]), nullptr);
    root.setProperty("uiScale", uiScaleIndex.load(), nullptr);
    root.setProperty("ui", getUiState(), nullptr);
    juce::MemoryOutputStream mo(dest, false);
    root.writeToStream(mo);
}

void WaveCMIProcessor::setStateInformation(const void* data, int size) {
    auto root = juce::ValueTree::readFromData(data, (size_t)size);
    if (!root.isValid() || !root.hasType("WaveCMI")) return;
    auto params = root.getChildWithName(apvts.state.getType());
    if (params.isValid()) apvts.replaceState(params);
    {
        const juce::SpinLock::ScopedLockType sl(swapLock);
        for (auto reg : root) {
            if (!reg.hasType("Reg")) continue;
            int r = reg.getProperty("i"); if (r < 0 || r >= NREG) continue;
            auto& s = structural[r];
            s.root = reg.getProperty("root", 60); s.maxv = reg.getProperty("maxv", 8); s.lo = reg.getProperty("lo", 24); s.hi = reg.getProperty("hi", 108);
            s.rate = reg.getProperty("rate", 32000); s.loopS = reg.getProperty("loopS", 0.5); s.loopE = reg.getProperty("loopE", 0.95);
            structPending[r] = true;
            std::shared_ptr<Buffer> nb;
            if (auto* mb = reg.getProperty("pcm").getBinaryData()) {
                auto b = std::make_shared<Buffer>(); auto n = mb->getSize() / 2; b->d.resize(n);
                auto* p = static_cast<const int16_t*>(mb->getData()); for (size_t i = 0; i < n; ++i) b->d[i] = p[i] / 32767.0f;
                b->rate = reg.getProperty("pcmRate", s.rate); nb = b;
            }
            current[r] = nb; pending[r] = nb; hasPending[r] = true;
        }
        seqString = root.getProperty("seq").toString(); seqLen = root.getProperty("seqLen", 4); seqTempo = root.getProperty("seqTempo", 120);
        std::vector<SeqEvent> v;
        for (auto& tok : juce::StringArray::fromTokens(seqString, ";", "")) {
            auto f = juce::StringArray::fromTokens(tok, ",", ""); if (f.size() < 5) continue;
            v.push_back({f[0].getDoubleValue(), f[1].getDoubleValue(), f[2].getIntValue(), f[3].getIntValue(), f[4].getDoubleValue()});
        }
        seqStore = v; seqPending = v; seqHasPending = true;
    }
    internalTempo = (double)seqTempo;
    auto pt = juce::StringArray::fromTokens(root.getProperty("patch").toString(), ",", "");
    for (int i = 0; i < 3 && i < pt.size(); ++i) { patch[i] = pt[i].getIntValue(); patchA[i] = patch[i]; }
    auto sp = juce::StringArray::fromTokens(root.getProperty("swp").toString(), ",", "");
    for (int i = 0; i < 2 && i < sp.size(); ++i) { swp[i] = sp[i].getIntValue(); swpA[i] = swp[i]; }
    uiScaleIndex = (int)root.getProperty("uiScale", 0);
    uiSetState(root.getProperty("ui").toString());
}

juce::AudioProcessorEditor* WaveCMIProcessor::createEditor() { return new WaveCMIEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WaveCMIProcessor(); }

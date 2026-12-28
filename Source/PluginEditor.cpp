#include "PluginEditor.h"
#include "BinaryData.h"

static const float SCALES[3] = {1.0f, 0.85f, 0.7f};

WaveCMIEditor::WaveCMIEditor(WaveCMIProcessor& p) : AudioProcessorEditor(p), proc(p) {
    using Opt = juce::WebBrowserComponent::Options;
    auto opts = Opt{}
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withResourceProvider([this](const juce::String& url) { return getResource(url); });
#if JUCE_WINDOWS
    opts = opts.withBackend(Opt::Backend::webview2)
               .withWinWebView2Options(Opt::WinWebView2{}.withUserDataFolder(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("WaveCMI_WebView2")));
#endif
    const char* events[] = {"hello", "uiState", "param", "rp", "pcm", "note", "panic", "seq", "transport", "patch", "presetList", "presetSave",
                            "presetLoad", "presetDelete", "exportFile", "importFile", "loadAudio", "recArm", "recStop", "uiScale", "uiError", "libScan", "libLoad", "libImport", "libOpen"};
    for (auto* e : events) {
        juce::String id(e);
        opts = opts.withEventListener(id, [this, id](const juce::var& v) { handle(id, v); });
    }
    web = std::make_unique<juce::WebBrowserComponent>(opts);
    addAndMakeVisible(*web);

    // choose the largest fixed scale that fits the screen (remembered in the plugin state)
    int idx = juce::jlimit(0, 2, proc.uiScaleIndex.load());
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
        auto area = d->userArea;
        while (idx < 2 && (baseW * SCALES[idx] > area.getWidth() || baseH * SCALES[idx] > area.getHeight() - 60)) ++idx;
    }
    proc.uiScaleIndex = idx;
    setSize((int)(baseW * SCALES[idx]), (int)(baseH * SCALES[idx]));
    web->goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
    startTimerHz(30);
}

WaveCMIEditor::~WaveCMIEditor() { stopTimer(); }

void WaveCMIEditor::resized() { if (web) web->setBounds(getLocalBounds()); }

void WaveCMIEditor::applyScale(int idx) {
    idx = juce::jlimit(0, 2, idx);
    proc.uiScaleIndex = idx;
    setSize((int)(baseW * SCALES[idx]), (int)(baseH * SCALES[idx]));
}

std::optional<juce::WebBrowserComponent::Resource> WaveCMIEditor::getResource(const juce::String& url) {
    auto path = url.fromFirstOccurrenceOf(juce::WebBrowserComponent::getResourceProviderRoot(), false, false);
    if (path.isEmpty() || path == "/" || path == "index.html" || path == "/index.html") {
        std::vector<std::byte> data((size_t)BinaryData::index_htmlSize);
        std::memcpy(data.data(), BinaryData::index_html, data.size());
        return juce::WebBrowserComponent::Resource{std::move(data), "text/html; charset=utf-8"};
    }
    return std::nullopt;
}

juce::File WaveCMIEditor::dataDir() const {
    auto d = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TripperMusic").getChildFile("WaveCMI");
    d.createDirectory(); return d;
}
juce::File WaveCMIEditor::libraryDir() const { auto d = dataDir().getChildFile("Library"); d.createDirectory(); return d; }

static const char* AUDIO_EXT = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.caf";
static bool hiddenName(const juce::String& n) { return n.startsWithChar('.') || n.startsWith("__"); }
static bool isAudioFile(const juce::File& f) {
    auto e = f.getFileExtension().toLowerCase();
    return e == ".wav" || e == ".aif" || e == ".aiff" || e == ".flac" || e == ".mp3" || e == ".ogg" || e == ".m4a" || e == ".caf";
}

// Reads an audio file, mixes to mono, normalises and sends it to the UI ("audioData").
void WaveCMIEditor::sendAudioFile(const juce::File& f, bool fromLibrary) {
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f)); if (!rd) return;
    auto n = (int)std::min<juce::int64>(rd->lengthInSamples, (juce::int64)(rd->sampleRate * 600));
    if (n <= 0) return;
    juce::AudioBuffer<float> b((int)rd->numChannels, n); rd->read(&b, 0, n, 0, true, true);
    std::vector<float> m((size_t)n, 0.f); float pk = 0;
    for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < n; ++i) m[(size_t)i] += b.getSample(c, i) / (float)b.getNumChannels();
    for (auto x : m) pk = std::max(pk, std::abs(x)); if (pk > 0) for (auto& x : m) x *= 0.95f / pk;
    auto* o = new juce::DynamicObject(); o->setProperty("name", f.getFileNameWithoutExtension()); o->setProperty("sr", rd->sampleRate);
    o->setProperty("lib", fromLibrary);
    o->setProperty("b64", WaveCMIProcessor::int16ToB64(m.data(), m.size())); emit("audioData", juce::var(o));
}

// Built-in library installed with the plugin (personal builds ship samples there; the public build ships none).
static juce::File builtinLibraryDir() {
#if JUCE_MAC
    return juce::File("/Library/Application Support/Eric Tripper/WaveCMI/Library");
#else
    return juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory).getChildFile("Eric Tripper").getChildFile("WaveCMI").getChildFile("Library");
#endif
}
juce::Array<juce::File> WaveCMIEditor::libraryDirs() const {
    juce::Array<juce::File> a; a.add(libraryDir());
    auto b = builtinLibraryDir(); if (b.isDirectory()) a.add(b);
    return a;
}

// Library: one category per sub-folder of the library folders (loose files go to GENERAL). Same-named categories are merged.
void WaveCMIEditor::sendLibrary(const juce::String& msg) {
    std::map<juce::String, juce::StringArray> byCat;
    juce::StringArray order;
    auto add = [&](const juce::String& cat, const juce::Array<juce::File>& files) {
        for (auto& f : files) {
            if (!isAudioFile(f) || hiddenName(f.getFileName()) || f.getFullPathName().contains("__MACOSX")) continue;
            if (!byCat.count(cat)) order.add(cat);
            byCat[cat].addIfNotAlreadyThere(f.getFileName());
        }
    };
    for (auto& root : libraryDirs()) {
        for (auto& d : root.findChildFiles(juce::File::findDirectories, false))
            if (!hiddenName(d.getFileName())) add(d.getFileName(), d.findChildFiles(juce::File::findFiles, true));
        add("GENERAL", root.findChildFiles(juce::File::findFiles, false));
    }
    order.sortNatural();
    if (order.contains("GENERAL")) { order.removeString("GENERAL"); order.add("GENERAL"); }
    juce::Array<juce::var> cats;
    for (auto& c : order) {
        auto names = byCat[c]; names.sortNatural();
        juce::Array<juce::var> arr; for (auto& n : names) arr.add(n);
        auto* o = new juce::DynamicObject(); o->setProperty("name", c); o->setProperty("files", arr); cats.add(juce::var(o));
    }
    auto* o = new juce::DynamicObject(); o->setProperty("cats", cats); o->setProperty("path", libraryDir().getFullPathName());
    if (msg.isNotEmpty()) o->setProperty("msg", msg);
    emit("libList", juce::var(o));
}

// Copies a chosen folder into the library: its sub-folders become categories; files directly inside it form a category named after it.
static int importIntoLibrary(const juce::File& src, const juce::File& lib) {
    int count = 0;
    juce::Array<juce::File> loose;
    for (auto& f : src.findChildFiles(juce::File::findFilesAndDirectories, false)) {
        if (hiddenName(f.getFileName())) continue;
        if (f.isDirectory()) {
            auto dst = lib.getChildFile(f.getFileName());
            for (auto& a : f.findChildFiles(juce::File::findFiles, true)) {
                if (!isAudioFile(a) || hiddenName(a.getFileName())) continue;
                auto rel = a.getRelativePathFrom(f);
                if (rel.contains("__MACOSX")) continue;
                auto t = dst.getChildFile(rel); t.getParentDirectory().createDirectory();
                if (a.copyFileTo(t)) ++count;
            }
        } else if (isAudioFile(f)) loose.add(f);
    }
    if (!loose.isEmpty()) {
        auto dst = lib.getChildFile(src.getFileName()); dst.createDirectory();
        for (auto& f : loose) if (f.copyFileTo(dst.getChildFile(f.getFileName()))) ++count;
    }
    return count;
}

juce::File WaveCMIEditor::presetDir() const { auto d = dataDir().getChildFile("Presets"); d.createDirectory(); return d; }

void WaveCMIEditor::emit(const juce::String& id, const juce::var& obj) { if (web) web->emitEventIfBrowserIsVisible(id, obj); }

void WaveCMIEditor::sendAllParams(bool onlyChanged) {
    auto* o = new juce::DynamicObject(); int n = 0;
    for (auto* prm : proc.getParameters()) {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(prm); if (!rp) continue;
        float v = rp->convertFrom0to1(rp->getValue());
        auto id = rp->getParameterID();
        auto it = lastSent.find(id);
        if (onlyChanged && it != lastSent.end() && std::abs(it->second - v) < 1e-5f) continue;
        lastSent[id] = v; o->setProperty(id, v); ++n;
    }
    if (n > 0 || !onlyChanged) emit("params", juce::var(o)); else delete o;
}

void WaveCMIEditor::timerCallback() {
    ++tick;
    if (!uiReady) return;
    auto st = proc.getStatus();
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> vs; for (auto& v : st.voices) { juce::Array<juce::var> a; a.add(v[0]); a.add(v[1]); a.add(v[2]); vs.add(a); }
    juce::Array<juce::var> lv; for (int i = 0; i < 8; ++i) lv.add(st.lv[i]);
    o->setProperty("vs", vs); o->setProperty("lv", lv); o->setProperty("beat", st.beat); o->setProperty("host", st.hostPlaying);
    o->setProperty("rec", proc.getRecLevel());
    emit("st", juce::var(o));
    if (tick % 3 == 0) sendAllParams(true);
    juce::String b64; double rate;
    if (proc.takeRecording(b64, rate)) { auto* r = new juce::DynamicObject(); r->setProperty("sr", rate); r->setProperty("b64", b64); emit("recData", juce::var(r)); }
}

static juce::var obj1(const char* k, const juce::var& v) { auto* o = new juce::DynamicObject(); o->setProperty(k, v); return juce::var(o); }

void WaveCMIEditor::handle(const juce::String& id, const juce::var& v) {
    if (id == "hello") {
        auto* o = new juce::DynamicObject();
        o->setProperty("ui", proc.getUiState());
        o->setProperty("scale", proc.uiScaleIndex.load());
        o->setProperty("version", JucePlugin_VersionString);
        emit("restore", juce::var(o));
        uiReady = true; lastSent.clear(); sendAllParams(false);
    }
    else if (id == "uiState") proc.uiSetState(v["json"].toString());
    else if (id == "param") { auto pid = v["id"].toString(); float val = (float)(double)v["v"]; proc.uiSetParam(pid, val); lastSent[pid] = val; }
    else if (id == "rp") proc.uiSetStructural((int)v["i"], v["k"].toString(), (double)v["v"]);
    else if (id == "pcm") proc.uiSetRegisterPcm((int)v["i"], (double)v["rate"], v["b64"].toString());
    else if (id == "note") proc.uiNote((int)v["n"], (double)v["v"], (bool)v["on"]);
    else if (id == "panic") proc.uiPanic();
    else if (id == "seq") proc.uiSetSeq(v["ev"], (double)v["len"], (double)v["tempo"]);
    else if (id == "transport") proc.uiTransport((bool)v["play"], (double)v["tempo"]);
    else if (id == "patch") proc.uiSetPatch(v["patch"], v["swp"]);
    else if (id == "uiScale") applyScale((int)v["i"]);
    else if (id == "uiError") dataDir().getChildFile("ui-errors.txt").appendText(juce::Time::getCurrentTime().toString(true, true) + "  " + v["msg"].toString() + "\n");
    else if (id == "presetList") {
        juce::Array<juce::var> names;
        for (auto& f : presetDir().findChildFiles(juce::File::findFiles, false, "*.cmi")) names.add(f.getFileNameWithoutExtension());
        emit("presetList", obj1("names", names));
    }
    else if (id == "presetSave") {
        auto name = juce::File::createLegalFileName(v["name"].toString()); if (name.isEmpty()) return;
        presetDir().getChildFile(name + ".cmi").replaceWithText(v["data"].toString());
        handle("presetList", {});
    }
    else if (id == "presetLoad") {
        auto f = presetDir().getChildFile(juce::File::createLegalFileName(v["name"].toString()) + ".cmi");
        auto* o = new juce::DynamicObject(); o->setProperty("name", v["name"]); o->setProperty("data", f.existsAsFile() ? f.loadFileAsString() : juce::String());
        emit("presetData", juce::var(o));
    }
    else if (id == "presetDelete") { presetDir().getChildFile(juce::File::createLegalFileName(v["name"].toString()) + ".cmi").deleteFile(); handle("presetList", {}); }
    else if (id == "exportFile") {
        auto data = v["data"].toString(), name = juce::File::createLegalFileName(v["name"].toString());
        chooser = std::make_unique<juce::FileChooser>("Export instrument", dataDir().getChildFile(name + ".cmi"), "*.cmi");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                             [data](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) f.withFileExtension("cmi").replaceWithText(data); });
    }
    else if (id == "importFile") {
        chooser = std::make_unique<juce::FileChooser>("Import instrument", dataDir(), "*.cmi;*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) emit("importData", obj1("data", f.loadFileAsString())); });
    }
    else if (id == "loadAudio") {
        chooser = std::make_unique<juce::FileChooser>("Load audio files", juce::File::getSpecialLocation(juce::File::userMusicDirectory), AUDIO_EXT);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& fc) { for (auto& f : fc.getResults()) sendAudioFile(f, false); });
    }
    else if (id == "libScan") sendLibrary({});
    else if (id == "libLoad") {
        auto root = libraryDir(); auto cat = v["cat"].toString(), file = v["file"].toString();
        if (file.containsAnyOf("/\\") || file.contains("..") || cat.containsAnyOf("/\\") || cat.contains("..")) return;
        juce::ignoreUnused(root);
        for (auto& dir : libraryDirs()) {
            juce::File f;
            if (cat == "GENERAL" && dir.getChildFile(file).existsAsFile()) f = dir.getChildFile(file);
            else for (auto& a : dir.getChildFile(cat).findChildFiles(juce::File::findFiles, true, file)) { f = a; break; }
            if (f.existsAsFile() && f.isAChildOf(dir)) { sendAudioFile(f, true); break; }
        }
    }
    else if (id == "libOpen") libraryDir().startAsProcess();
    else if (id == "libImport") {
        chooser = std::make_unique<juce::FileChooser>("Choose a folder of samples to add to the WaveCMI library", juce::File::getSpecialLocation(juce::File::userHomeDirectory));
        juce::Component::SafePointer<WaveCMIEditor> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& fc) {
                if (safe == nullptr) return;
                auto src = fc.getResult(); auto lib = safe->libraryDir();
                if (!src.isDirectory()) { safe->sendLibrary({}); return; }
                juce::Thread::launch([safe, src, lib] {
                    const int n = importIntoLibrary(src, lib);
                    juce::MessageManager::callAsync([safe, n] { if (safe != nullptr) safe->sendLibrary("LIBRARY: " + juce::String(n) + " FILES ADDED"); });
                });
            });
    }
    else if (id == "recArm") proc.recArm((double)v["thr"]);
    else if (id == "recStop") proc.recStop();
}

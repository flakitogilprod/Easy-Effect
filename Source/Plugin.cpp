#include "DSP.h"
using APVTS = juce::AudioProcessorValueTreeState;
static const char* names[] { "THROW", "REVERSE", "STUTTER", "DEMON", "TAPE", "DOUBLER", "PHONE", "DELAY", "REVERB" };
static const char* knob1[] { "Tiempo", "Segmento", "Division", "Semitonos", "Drive", "Ancho", "Corte grave", "Tiempo", "Tamano" };
static const char* knob2[] { "Feedback", "-", "Repeticiones", "Brillo", "Tono", "Profundidad", "Corte agudo", "Feedback", "Damping" };
struct Region { int fx; double a, b; };
struct Factory { const char* name; int mask; float p1, p2, mix; };
static const Factory factory[] {
 {"Vocal Doubler",32,.5f,.4f,.5f}, {"Wide Vocal",32,1,.6f,.6f}, {"Deep Voice",8,.3f,.8f,1}, {"Demon Voice",8+16,.75f,.45f,.9f},
 {"Telephone Vocal",64,.3f,.4f,1}, {"Stutter Effect",4,.25f,.3f,1}, {"Reverse Vocal",2,1,0,1}, {"Delay Throw",1,.5f,.55f,.6f},
 {"Radio Vocal",64+16,.2f,.7f,.8f}, {"Professional Vocal",16+256,.2f,.8f,.25f}, {"Urban Vocal",16+32+128,.4f,.5f,.3f},
 {"Dembow Vocal",32+128,.3f,.3f,.3f}, {"Reggaeton Vocal",32+128+256,.5f,.4f,.3f}, {"Trap Vocal",16+1+256,.5f,.5f,.3f} };

class Proc : public juce::AudioProcessor {
public:
    static constexpr int bins = 60000; // 10 min a 100 puntos/s
    APVTS state { *this, nullptr, "EASY", layout() };
    std::vector<std::atomic<float>> peaks = std::vector<std::atomic<float>>(bins);
    std::atomic<double> time { 0 }; std::atomic<float> inPk { 0 }, outPk { 0 };
    juce::SpinLock lock; std::vector<Region> regions; std::vector<std::vector<Region>> undos, redos;
    Unit unit[9];
    Proc() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())) { regions.reserve(256); }
    static APVTS::ParameterLayout layout() {
        APVTS::ParameterLayout l;
        auto f = [&](juce::String id, float def, float max = 1.f) { l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1}, id, 0.f, max, def)); };
        auto t = [&](juce::String id) { l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id,1}, id, false)); };
        for (int i = 0; i < 9; ++i) { juce::String s(i); f("a"+s, .5f); f("b"+s, .4f); f("m"+s, .5f); t("on"+s); }
        f("fin", .03f, 1); f("fout", .05f, 1); f("wet", 1); t("bypass");
        return l;
    }
    float val(const juce::String& id) const { return state.getRawParameterValue(id)->load(); }
    void set(const juce::String& id, float v) { auto* p = state.getParameter(id); p->setValueNotifyingHost(p->convertTo0to1(v)); }
    void edit(std::vector<Region> next) { undos.push_back(regions); redos.clear(); put(std::move(next)); }
    void put(std::vector<Region> next) { if (next.size() > 256) next.resize(256); const juce::SpinLock::ScopedLockType s(lock); regions.assign(next.begin(), next.end()); }
    void history(std::vector<std::vector<Region>>& from, std::vector<std::vector<Region>>& to) { if (from.empty()) return; to.push_back(regions); put(from.back()); from.pop_back(); }
    void prepareToPlay(double sr, int) override { for (auto& u : unit) u.prepare(sr); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals nd;
        double bpm = 120, t0 = 0; bool playing = false;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
            bpm = pos->getBpm().orFallback(120.0); t0 = pos->getTimeInSeconds().orFallback(0.0); playing = pos->getIsPlaying();
        }
        bpm = juce::jmax(20.0, bpm); time = t0;
        inPk = b.getMagnitude(0, b.getNumSamples());
        if (val("bypass") > .5f) { outPk = inPk.load(); return; }
        float p[9][4]; for (int i = 0; i < 9; ++i) { juce::String s; s << i; p[i][0] = val("a"+s); p[i][1] = val("b"+s); p[i][2] = val("m"+s); p[i][3] = val("on"+s); unit[i].block(i, p[i][0], p[i][1]); }
        const double fin = val("fin"), fout = val("fout"); const float wet = val("wet");
        const juce::SpinLock::ScopedTryLockType guard(lock);
        float* L = b.getWritePointer(0); float* R = b.getWritePointer(1);
        for (int s = 0; s < b.getNumSamples(); ++s) {
            const double t = t0 + s / getSampleRate(); const float dry[2] { L[s], R[s] }; float x[2] { L[s], R[s] };
            const int bin = (int)(t * 100);
            if (playing && bin >= 0 && bin < bins) {
                const float m = juce::jmax(std::abs(x[0]), std::abs(x[1]));
                const bool fresh = s == 0 || bin != (int)((t - 1 / getSampleRate()) * 100);
                peaks[(size_t)bin] = fresh ? m : juce::jmax(m, peaks[(size_t)bin].load());
            }
            float env[9]; for (int i = 0; i < 9; ++i) env[i] = p[i][3];
            if (playing && guard.isLocked()) for (auto& r : regions) if (t >= r.a && t < r.b) {
                const double in = fin > 0 ? (t - r.a) / fin : 1, out = fout > 0 ? (r.b - t) / fout : 1;
                env[r.fx] = juce::jmax(env[r.fx], (float)juce::jlimit(0.0, 1.0, juce::jmin(in, out)));
            }
            for (int i = 0; i < 9; ++i) unit[i].process(i, x, env[i], p[i][0], p[i][1], p[i][2], bpm);
            L[s] = dry[0] + (x[0] - dry[0]) * wet; R[s] = dry[1] + (x[1] - dry[1]) * wet;
        }
        outPk = b.getMagnitude(0, b.getNumSamples());
    }
    juce::ValueTree snapshot() {
        auto v = state.copyState(); v.removeChild(v.getChildWithName("REGIONS"), nullptr);
        juce::ValueTree rs("REGIONS"); for (auto& r : regions) rs.appendChild({ "R", {{"fx",r.fx},{"a",r.a},{"b",r.b}} }, nullptr);
        v.appendChild(rs, nullptr); return v;
    }
    void restore(const juce::ValueTree& v) {
        if (!v.hasType("EASY")) return;
        state.replaceState(v.createCopy()); std::vector<Region> next;
        for (auto r : v.getChildWithName("REGIONS")) next.push_back({ juce::jlimit(0, 8, (int)r["fx"]), r["a"], r["b"] });
        put(next);
    }
    void getStateInformation(juce::MemoryBlock& m) override { if (auto x = snapshot().createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) restore(juce::ValueTree::fromXml(*x)); }
    const juce::String getName() const override { return "EASY EFFECT"; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {} const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer {
    Proc& p; int fx = 5; double page = 0, from = -1, to = -1;
    static constexpr double span = 8;
    juce::ComboBox presets; juce::ToggleButton live { "EN VIVO" }, bypass { "BYPASS" };
    juce::TextButton cmd[9], tabs[9]; juce::Slider k[6]; juce::Label lab[6];
    std::unique_ptr<APVTS::SliderAttachment> att[6]; std::unique_ptr<APVTS::ButtonAttachment> liveAtt, byAtt;
    std::unique_ptr<juce::FileChooser> chooser; juce::Array<juce::File> user;
    const juce::Colour green { 0xff39ff5a };
    static juce::File folder() { auto f = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("FlakitoGilProd/EasyEffect"); f.createDirectory(); return f; }
    void list() {
        presets.clear(juce::dontSendNotification);
        for (int i = 0; i < 14; ++i) presets.addItem(factory[i].name, i + 1);
        presets.addSeparator(); user = folder().findChildFiles(juce::File::findFiles, false, "*.easyfx");
        for (int i = 0; i < user.size(); ++i) presets.addItem(user[i].getFileNameWithoutExtension(), 100 + i);
    }
    void reset() { for (auto* q : p.getParameters()) q->setValueNotifyingHost(q->getDefaultValue()); }
    void load(const juce::File& f) { if (auto x = juce::parseXML(f)) p.restore(juce::ValueTree::fromXml(*x)); }
    void choose() {
        const int id = presets.getSelectedId(); if (id >= 100) { load(user[id - 100]); return; } if (id < 1) return;
        reset(); const auto& f = factory[id - 1];
        for (int i = 0; i < 9; ++i) if (f.mask & (1 << i)) { juce::String s(i); p.set("on"+s, 1); p.set("a"+s, f.p1); p.set("b"+s, f.p2); p.set("m"+s, f.mix); }
    }
    void file(bool save) {
        chooser = std::make_unique<juce::FileChooser>(save ? "Guardar / exportar preset" : "Cargar / importar preset", folder(), "*.easyfx");
        const int flags = save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting : juce::FileBrowserComponent::openMode;
        chooser->launchAsync(flags | juce::FileBrowserComponent::canSelectFiles, [this, save](const juce::FileChooser& c) {
            auto f = c.getResult(); if (f == juce::File()) return;
            if (save) { if (auto x = p.snapshot().createXml()) x->writeTo(f.withFileExtension("easyfx")); list(); } else load(f);
        });
    }
    void select(int i) {
        fx = i; juce::String s(i); const juce::String ids[] { "a"+s, "b"+s, "m"+s, "fin", "fout", "wet" };
        const char* text[] { knob1[i], knob2[i], "Mix", "Fade In (s)", "Fade Out (s)", "Wet/Dry" };
        for (int j = 0; j < 6; ++j) { att[j].reset(); att[j] = std::make_unique<APVTS::SliderAttachment>(p.state, ids[j], k[j]); lab[j].setText(text[j], juce::dontSendNotification); }
        liveAtt.reset(); liveAtt = std::make_unique<APVTS::ButtonAttachment>(p.state, "on"+s, live);
        for (int j = 0; j < 9; ++j) tabs[j].setToggleState(j == i, juce::dontSendNotification);
    }
    juce::Rectangle<int> wave() const { return { 10, 84, getWidth() - 20, getHeight() - 270 }; }
    double toTime(int x) const { auto r = wave(); return page + span * juce::jlimit(0.0, 1.0, (x - r.getX()) / (double)r.getWidth()); }
public:
    Editor(Proc& pr) : AudioProcessorEditor(pr), p(pr) {
        auto& lf = getLookAndFeel();
        lf.setColour(juce::Slider::rotarySliderFillColourId, green); lf.setColour(juce::Slider::thumbColourId, green);
        lf.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff24242a)); lf.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff167a2c));
        const char* c[] { "Guardar", "Cargar", "Borrar", "Reset", "Undo", "Redo", "Clear", "<", ">" };
        for (int i = 0; i < 9; ++i) { cmd[i].setButtonText(c[i]); addAndMakeVisible(cmd[i]); tabs[i].setButtonText(names[i]); addAndMakeVisible(tabs[i]); tabs[i].onClick = [this, i] { select(i); }; }
        cmd[0].onClick = [this] { file(true); }; cmd[1].onClick = [this] { file(false); };
        cmd[2].onClick = [this] { const int id = presets.getSelectedId(); if (id >= 100) { user[id - 100].moveToTrash(); list(); } };
        cmd[3].onClick = [this] { reset(); }; cmd[4].onClick = [this] { p.history(p.undos, p.redos); };
        cmd[5].onClick = [this] { p.history(p.redos, p.undos); }; cmd[6].onClick = [this] { p.edit({}); };
        cmd[7].onClick = [this] { page = juce::jmax(0.0, page - span); }; cmd[8].onClick = [this] { page += span; };
        for (int i = 0; i < 6; ++i) { k[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); k[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 16); lab[i].setJustificationType(juce::Justification::centred); addAndMakeVisible(k[i]); addAndMakeVisible(lab[i]); }
        addAndMakeVisible(presets); addAndMakeVisible(live); addAndMakeVisible(bypass);
        list(); presets.setTextWhenNothingSelected("Presets"); presets.onChange = [this] { choose(); };
        byAtt = std::make_unique<APVTS::ButtonAttachment>(p.state, "bypass", bypass);
        const int w = p.state.state.getProperty("w", 850), h = p.state.state.getProperty("h", 500);
        select(5); setResizable(true, true); setResizeLimits(720, 430, 1400, 850); setSize(w, h); startTimerHz(30);
    }
    void timerCallback() override { const double t = p.time; if (t != lastTime) { page = std::floor(t / span) * span; lastTime = t; } repaint(); }
    double lastTime = 0;
    void resized() override {
        const int W = getWidth(), H = getHeight();
        presets.setBounds(190, 10, W - 410, 28); live.setBounds(W - 210, 10, 100, 28); bypass.setBounds(W - 105, 10, 95, 28);
        for (int i = 0; i < 9; ++i) { cmd[i].setBounds(10 + i * (W - 20) / 9, 48, (W - 20) / 9 - 4, 28); tabs[i].setBounds(10 + i * (W - 20) / 9, H - 178, (W - 20) / 9 - 4, 30); }
        for (int i = 0; i < 6; ++i) { const int x = 10 + i * (W - 60) / 6; lab[i].setBounds(x, H - 140, (W - 60) / 6, 18); k[i].setBounds(x, H - 122, (W - 60) / 6, 90); }
        p.state.state.setProperty("w", W, nullptr); p.state.state.setProperty("h", H, nullptr);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff101013)); g.setColour(green); g.drawRect(getLocalBounds(), 2);
        g.setFont(juce::Font(juce::FontOptions(24.f, juce::Font::bold | juce::Font::italic))); g.drawText("EASY EFFECT", 12, 8, 175, 32, juce::Justification::left);
        g.setFont(juce::Font(juce::FontOptions(16.f, juce::Font::italic))); g.drawText("Flakito Gil Prod", getWidth() - 190, getHeight() - 28, 175, 22, juce::Justification::right);
        auto r = wave(); g.setColour(juce::Colours::black); g.fillRect(r);
        auto xOf = [&](double t) { return r.getX() + (float)((t - page) / span * r.getWidth()); };
        g.setColour(juce::Colours::lightgrey);
        for (int x = 0; x < r.getWidth(); ++x) {
            const int bin = (int)(toTime(r.getX() + x) * 100);
            if (bin >= 0 && bin < Proc::bins) { const float a = juce::jmin(1.f, p.peaks[(size_t)bin].load()) * r.getHeight() * .48f; g.drawVerticalLine(r.getX() + x, r.getCentreY() - a, r.getCentreY() + a + 1); }
        }
        auto zone = [&](double a, double b, int f) {
            const float x1 = juce::jmax((float)r.getX(), xOf(a)), x2 = juce::jmin((float)r.getRight(), xOf(b)); if (x2 <= x1) return;
            g.setColour(green.withAlpha(.3f)); g.fillRect(x1, (float)r.getY(), x2 - x1, (float)r.getHeight());
            g.setColour(juce::Colours::white); g.setFont(12.f); g.drawText(names[f], (int)x1 + 2, r.getY() + 2 + f * 13, 70, 13, juce::Justification::left);
        };
        for (auto& z : p.regions) zone(z.a, z.b, z.fx);
        if (from >= 0) zone(juce::jmin(from, to), juce::jmax(from, to), fx);
        g.setColour(juce::Colours::white); const float ph = xOf(p.time); if (ph >= r.getX() && ph <= r.getRight()) g.drawVerticalLine((int)ph, (float)r.getY(), (float)r.getBottom());
        const float levels[] { p.inPk, p.outPk };
        for (int i = 0; i < 2; ++i) { g.setColour(green); g.fillRect(10, getHeight() - 24 + i * 9, (int)(200 * juce::jmin(1.f, levels[i])), 6); }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!wave().contains(e.getPosition())) return;
        if (e.mods.isRightButtonDown()) { auto next = p.regions; const double t = toTime(e.x);
            next.erase(std::remove_if(next.begin(), next.end(), [t](const Region& z) { return t >= z.a && t < z.b; }), next.end()); p.edit(next); return; }
        from = to = toTime(e.x);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (from >= 0) to = toTime(e.x); }
    void mouseUp(const juce::MouseEvent&) override {
        if (from >= 0 && std::abs(to - from) > .02) { auto next = p.regions; next.push_back({ fx, juce::jmin(from, to), juce::jmax(from, to) }); p.edit(next); }
        from = -1;
    }
};
juce::AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }

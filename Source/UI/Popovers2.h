#pragma once
// Overview (All bands), Help (guide + Mix & Mastering cases + shortcuts), Preset browser, Instance list overlay.
#include "Popovers1.h"
#include "UseCases.h"

namespace fidiu::ui {

// ------------------------------------------------------------------------------------------------
class OverviewPop : public PopCard {
public:
    // 24 rows no longer fit the 900 px window, so the rows live in a scrollable Viewport with a capped popover height.
    static constexpr int kRow = 32, kHead = 36, kW = 400, kH = 340;
    OverviewPop(Ctx c, PlotComponent& p) : cx(c), plot(p) {
        rows.owner = this;
        vp.setViewedComponent(&rows, false);
        vp.setScrollBarsShown(true, false);
        vp.setScrollBarThickness(8);
        addAndMakeVisible(vp);
        setSize(kW, kH);
        vp.setViewPosition(0, juce::jmax(0, plot.sel * kRow - 2 * kRow));
    }
    ~OverviewPop() override { rows.owner = nullptr; vp.setViewedComponent(nullptr, false); }
    void refresh() { rows.repaint(); repaint(); }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g);
        drawSection(g, tr("All bands", "Toate benzile"), { 14, 12, 200, 18 });
        int n = 0; for (int i = 0; i < kNumBands; ++i) n += cx.ps.b[(size_t) i].on.getBool() ? 1 : 0;
        g.setColour(pal().text3); g.setFont(mono(10.5f));
        g.drawText(juce::String(n) + " / " + juce::String(kNumBands), juce::Rectangle<int>(getWidth() - 14 - 80, 12, 80, 18), juce::Justification::centredRight);
    }
    void resized() override {
        vp.setBounds(0, kHead, getWidth(), getHeight() - kHead - 8);
        rows.setSize(vp.getMaximumVisibleWidth(), kNumBands * kRow + 4);
    }
private:
    struct Rows : public juce::Component {
        OverviewPop* owner = nullptr;
        void paint(juce::Graphics& g) override {
            if (owner == nullptr) return;
            auto& cx = owner->cx; auto& plot = owner->plot; const auto& pl = pal();
            for (int i = 0; i < kNumBands; ++i) {
                auto row = juce::Rectangle<int>(10, i * kRow, getWidth() - 20, 30);
                if (!g.getClipBounds().intersects(row)) continue;
                auto& h = cx.ps.b[(size_t) i]; const bool on = h.on.getBool();
                if (plot.isMulti(i)) { g.setColour(bandColour(i).withAlpha(0.14f)); g.fillRoundedRectangle(row.toFloat(), 7.0f); }
                g.setColour(on ? bandColour(i) : pl.text3.withAlpha(0.5f)); g.fillEllipse((float) row.getX() + 8, (float) row.getCentreY() - 6, 12, 12);
                g.setColour(juce::Colours::black.withAlpha(0.75f)); g.setFont(uiBold(9.0f)); g.drawText(juce::String(i + 1), row.withX(row.getX() + 8).withWidth(12), juce::Justification::centred);
                g.setColour(on ? pl.text : pl.text3); g.setFont(uiSemi(12.0f)); g.drawText(PlotComponent::typeName(h.type.getInt()), row.withTrimmedLeft(30).withWidth(110), juce::Justification::centredLeft);
                g.setFont(mono(11.0f)); g.drawText(fmtHz(h.freq.get()), row.withTrimmedLeft(140).withWidth(70), juce::Justification::centredLeft);
                if (hasGain(h.type.getInt())) { g.setColour(on ? pl.amber : pl.text3); g.drawText(fmtDb(h.tGain.get()), row.withTrimmedLeft(212).withWidth(66), juce::Justification::centredLeft); g.setColour(on ? pl.sky : pl.text3); g.drawText(fmtDb(h.nGain.get()), row.withTrimmedLeft(280).withWidth(66), juce::Justification::centredLeft); }
                g.setColour(on ? pl.green : pl.text3); g.setFont(uiBold(10.0f)); g.drawText(on ? "ON" : "OFF", row.removeFromRight(40), juce::Justification::centred);
            }
        }
        void mouseDown(const juce::MouseEvent& e) override {
            if (owner == nullptr) return;
            const int i = e.y / kRow; if (i < 0 || i >= kNumBands) return;
            auto& cx = owner->cx; auto& plot = owner->plot;
            if (e.x > getWidth() - 56) { cx.ps.b[(size_t) i].on.toggle(); cx.commit(); }
            else if (e.mods.isShiftDown() || e.mods.isCommandDown()) plot.selectToggle(i); else plot.selectOnly(i);
            repaint(); owner->repaint();
        }
    };
    Ctx cx; PlotComponent& plot;
    juce::Viewport vp; Rows rows;
};

// ------------------------------------------------------------------------------------------------
class HelpPop : public PopCard {
public:
    HelpPop() {
        tabs.setItems({ tr("Guide", "Ghid"), tr("Mix & Mastering", "Mix & Mastering"), tr("Shortcuts", "Scurt\304\203turi") }); tabs.setSmall(true); addAndMakeVisible(tabs);
        tabs.onChange = [this](int) { rebuild(); };
        view.setViewedComponent(&body, false); view.setScrollBarsShown(true, false); addAndMakeVisible(view); rebuild();
    }
    static constexpr int kW = 560, kH = 600;
    void rebuild() {
        body.items.clear(); const int t = tabs.getSelected();
        if (t == 0) {
            body.add("", tr("What is Split EQ?", "Ce este Split EQ?"), tr("Fidiu Split EQ separates every signal into a Transient stream (attacks, clicks, consonants) and a Tonal stream (sustain, body, harmonics). Every band can boost, cut or compress each stream independently. Processing is 64-bit with zero latency.",
                "Fidiu Split EQ separ\304\203 semnalul \303\256n flux Transient (atacuri, clicuri, consoane) \310\231i flux Tonal (sustain, corp, armonici). Fiecare band\304\203 poate amplifica, atenua sau comprima separat fiecare flux. Procesare pe 64 de bi\310\233i, latenț\304\203 zero."));
            body.add("", tr("Bands", "Benzi"), tr("Double-click the display to add a band, drag to set frequency and gain, scroll to change Q. Right-click for the band menu. Shift/Cmd-click selects several bands to move them together.",
                "Dublu-click pe afi\310\231aj pentru a ad\304\203uga o band\304\203, trage pentru frecven\310\233\304\203 \310\231i c\303\242\310\231tig, rotița schimb\304\203 Q. Click-dreapta deschide meniul. Shift/Cmd-click selecteaz\304\203 mai multe benzi."));
            body.add("", "Spectrum Grab", tr("Hold the mouse still over the analyzer, or press and hold, and the labelled peaks become draggable: drag one to create a Bell on it.",
                "Ține mouse-ul nemi\310\231cat peste analizor sau ap\304\203sa\310\233i lung \310\231i v\303\242rfurile etichetate pot fi trase: trage unul ca s\304\203 creezi un Bell pe el."));
            body.add("", tr("Dynamics", "Dinamic\304\203"), tr("Open Dynamics on the band panel to compress or expand the Transient or the Tonal stream of that band only when it crosses the threshold. Auto sets Attack, Release, Threshold and Ratio for you.",
                "Deschide Dynamics \303\256n panoul benzii pentru a comprima sau expanda fluxul Transient sau Tonal doar c\303\242nd dep\304\203\310\231e\310\231te pragul. Auto seteaz\304\203 Attack, Release, Threshold \310\231i Ratio."));
            body.add("", "Smart Analyze", tr("Source > Smart Analyze listens to the signal and proposes a band plan for the chosen profile. 'All tracks' also unmasks the other Split EQ instances. Strength scales the result, Undo restores the previous state.",
                "Source > Smart Analyze ascult\304\203 semnalul \310\231i propune un plan de benzi pentru profilul ales. 'Toate pistele' demascheaz\304\203 \310\231i celelalte instan\310\233e Split EQ. Intensitatea scaleaz\304\203 rezultatul, Anuleaz\304\203 revine la starea anterioar\304\203."));
            body.add("", "Tracking Bypass", tr("One switch bypasses every instance at once with level matching, so you can judge the whole mix honestly at zero latency.",
                "Un singur buton ocole\310\231te toate instan\310\233ele cu egalizare de volum, ca s\304\203 judeci corect \303\256ntregul mix, la latenț\304\203 zero."));
            body.add("", tr("Analyzer", "Analizor"), tr("A single 8192-point FFT (Blackman-Harris window, 2x zero-padded) with a +4.5 dB/oct tilt around 1 kHz, like a modern EQ analyzer. The filled curve is the plugin output (Post), the thin white curve the input (Pre); the Analyzer button in the footer chooses Pre, Post and SC. With only Transient or only Tonal shown, the display switches to that stream.",
                "Un singur FFT de 8192 puncte (fereastr\304\203 Blackman-Harris, zero-padding 2x) cu pant\304\203 de +4,5 dB/oct \303\256n jurul 1 kHz, ca un analizor modern de EQ. Curba umplut\304\203 e ie\310\231irea pluginului (Post), cea sub\310\233ire alb\304\203 intrarea (Pre); butonul Analyzer din subsol alege Pre, Post \310\231i SC. C\303\242nd e afi\310\231at doar Transient sau doar Tonal, afi\310\231ajul trece pe acel flux."));
            body.add("", tr("Display range", "Plaja afi\310\231ajului"), tr("The selector next to the dB scale (Auto, 3, 6, 12, 30 dB) sets the gain axis of the display. The grey scale on the right is the analyzer level, the orange scale the band gain.",
                "Selectorul de l\303\242ng\304\203 scala dB (Auto, 3, 6, 12, 30 dB) seteaz\304\203 axa de c\303\242\310\231tig. Scala gri din dreapta e nivelul analizorului, cea portocalie c\303\242\310\231tigul benzilor."));
            body.add("", tr("Rendering: CPU | GPU", "Randare: CPU | GPU"), tr("The CPU | GPU switch above the display shows and sets how the analyzer is drawn; the lit side is the one in use. GPU (OpenGL) uses the least CPU. CPU is the safest option next to other plug-ins with their own graphics. If the driver fails, the plug-in falls back to CPU automatically.",
                "Comutatorul CPU | GPU de deasupra afi\310\231ajului arat\304\203 \310\231i seteaz\304\203 cum e desenat analizorul; partea aprins\304\203 e cea \303\256n uz. GPU (OpenGL) consum\304\203 cel mai pu\310\233in CPU. CPU e varianta cea mai sigur\304\203 al\303\242turi de alte plug-in-uri cu grafic\304\203 proprie. Dac\304\203 driverul e\310\231ueaz\304\203, plug-in-ul trece automat pe CPU."));
            body.add("", tr("Themes", "Teme"), tr("The theme menu in the header offers Pro Studio, Marble & Obsidian, Graphite, Studio Noir, a softened Daylight and three Neon themes (Cyan, Magenta, Lime). All keep high text contrast so the curves and values stay easy to read.",
                "Meniul de teme din antet ofer\304\203 Pro Studio, Marble & Obsidian, Graphite, Studio Noir, un Daylight mai blând \310\231i trei teme Neon (Cyan, Magenta, Lime). Toate p\304\203streaz\304\203 un contrast ridicat al textului, ca s\304\203 r\304\203m\303\242n\304\203 u\310\231or de citit curbele \310\231i valorile."));
        } else if (t == 1) {
            juce::String last;
            for (auto& u : useCases()) {
                const juce::String grp(u.group);
                if (grp != last) { last = grp; body.add(grp == "mix" ? tr("MIX", "MIX") : grp == "master" ? tr("MASTERING", "MASTERING") : grp == "sound" ? tr("SOUND DESIGN & DIALOGUE", "SOUND DESIGN & DIALOG") : tr("WORKFLOW", "WORKFLOW"), {}, {}, true); }
                body.add("", juce::String::fromUTF8(prefs().ro ? u.titleRo : u.titleEn), juce::String::fromUTF8(prefs().ro ? u.descRo : u.descEn));
            }
        } else {
            struct K { const char* k; const char* en; const char* ro; };
            static const K ks[] = { { "Ctrl/Cmd+Z", "Undo", "Anuleaz\304\203" }, { "Ctrl/Cmd+Y", "Redo", "Reface" }, { "Del", "Remove selected band", "\310\230terge banda selectat\304\203" }, { "Ctrl/Cmd+C / V", "Copy / paste band(s)", "Copiaz\304\203 / lipe\310\231te band\304\203" },
                { "Shift/Cmd-click", "Multi-select bands", "Selectare multipl\304\203" }, { "Double-click", "Add band / reset knob", "Adaug\304\203 band\304\203 / reset knob" }, { "Scroll", "Q of the band / zoom on the axis", "Q / zoom pe ax\304\203" }, { "Space", "Demo signal (preview only)", "Semnal demo (doar preview)" } };
            for (auto& k : ks) body.add("", k.k, juce::String::fromUTF8(prefs().ro ? k.ro : k.en));
        }
        body.layoutFor(view.getMaximumVisibleWidth() > 0 ? view.getMaximumVisibleWidth() : kW - 28);
        repaint();
    }
    void resized() override { tabs.setBounds(14, 14, getWidth() - 28, 26); view.setBounds(10, 50, getWidth() - 20, getHeight() - 60); body.layoutFor(view.getMaximumVisibleWidth()); }
private:
    struct Body : juce::Component {
        struct It { juce::String tag, title, desc; bool header = false; juce::TextLayout tl; float y = 0, h = 0; };
        std::vector<It> items; int W = 100;
        void add(const juce::String& tag, const juce::String& title, const juce::String& desc, bool header = false) { items.push_back({ tag, title, desc, header, {}, 0, 0 }); }
        void layoutFor(int w) {
            W = juce::jmax(100, w); float y = 4;
            for (auto& it : items) {
                if (it.header) { it.y = y + 8; it.h = 20; y += 32; continue; }
                juce::AttributedString a; a.setWordWrap(juce::AttributedString::byWord);
                a.append(it.title + "\n", uiBold(12.5f), pal().text); a.append(it.desc, ui(11.5f), pal().text2);
                it.tl.createLayout(a, (float) W - 28.0f); it.y = y; it.h = it.tl.getHeight() + 14; y += it.h + 6;
            }
            setSize(W, (int) y + 8);
        }
        void paint(juce::Graphics& g) override {
            for (auto& it : items) {
                if (it.header) { g.setColour(pal().amber); g.setFont(uiBold(10.5f)); g.drawText(it.tag, 8, (int) it.y, W - 16, 18, juce::Justification::centredLeft); continue; }
                auto r = juce::Rectangle<float>(4, it.y, (float) W - 8, it.h);
                g.setColour(juce::Colours::black.withAlpha(pal().light ? 0.03f : 0.22f)); g.fillRoundedRectangle(r, 8.0f);
                g.setColour(pal().line); g.drawRoundedRectangle(r, 8.0f, 1.0f);
                it.tl.draw(g, r.reduced(10.0f, 7.0f));
            }
        }
    } body;
    FSeg tabs; juce::Viewport view;
};

// ------------------------------------------------------------------------------------------------
class PresetBrowser : public PopCard, private juce::ListBoxModel, private juce::TextEditor::Listener {
public:
    explicit PresetBrowser(FidiuSplitEQAudioProcessor& p) : proc(p) {
        search.setTextToShowWhenEmpty(tr("Search presets...", "Caut\304\203 preseturi..."), pal().text3); search.addListener(this);
        search.setColour(juce::TextEditor::backgroundColourId, juce::Colours::black.withAlpha(0.3f)); search.setColour(juce::TextEditor::textColourId, pal().text); search.setColour(juce::TextEditor::outlineColourId, pal().line2);
        search.setFont(ui(12.5f)); addAndMakeVisible(search);
        catModel.owner = this; cats.setModel(&catModel); cats.setRowHeight(26);   // owner FIRST: setModel() calls getNumRows() immediately (null owner = host crash, read of 0xB74) addAndMakeVisible(cats);
        list.setModel(this); list.setRowHeight(26); addAndMakeVisible(list);
        for (auto* l : { &cats, &list }) { l->setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); l->setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack); }
        save.setButtonText(tr("Save user preset", "Salveaz\304\203 preset")); save.accent(pal().amber); addAndMakeVisible(save);
        save.onClick = [this] {
            auto* aw = new juce::AlertWindow(tr("Save preset", "Salveaz\304\203 preset"), tr("Preset name", "Nume preset"), juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor("n", proc.getActivePresetDisplayName()); aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); aw->addButton(tr("Cancel", "Renun\310\233\304\203"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([sp = juce::Component::SafePointer<PresetBrowser>(this), &pr = proc, aw](int r) { if (r == 1) { pr.saveUserPreset(aw->getTextEditorContents("n")); if (sp) sp->rebuild(); } delete aw; }), false); };
        rebuild();
    }
    static constexpr int kW = 520, kH = 460;
    std::function<void()> onPicked;
    void rebuild() {
        cn.clear(); cn.add(tr("All", "Toate")); cn.add(tr("User", "Utilizator"));
        for (auto& e : fidiu::getFactoryPresets()) { const juce::String c(e.category); if (!cn.contains(c)) cn.add(c); }
        filter(); cats.updateContent(); cats.selectRow(catIdx); list.updateContent(); repaint();
    }
    void resized() override {
        search.setBounds(14, 14, getWidth() - 28, 28); cats.setBounds(10, 50, 150, getHeight() - 100); list.setBounds(166, 50, getWidth() - 176, getHeight() - 100);
        save.setBounds(14, getHeight() - 42, getWidth() - 28, 30);
    }
private:
    FidiuSplitEQAudioProcessor& proc; juce::TextEditor search; juce::ListBox cats, list; FButton save{ "", FButton::Flat };
    juce::StringArray cn; int catIdx = 0; struct Row { juce::String name; int factory = -1; juce::File file; }; std::vector<Row> rows;
    struct CatModel : juce::ListBoxModel {
        PresetBrowser* owner = nullptr; int getNumRows() override { return owner != nullptr ? owner->cn.size() : 0; }
        void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool sel) override { if (sel) { g.setColour(pal().amber.withAlpha(0.14f)); g.fillRoundedRectangle(2, 1, (float) w - 4, (float) h - 2, 6.0f); } g.setColour(sel ? pal().amber : pal().text2); g.setFont(uiSemi(12.0f)); g.drawText(owner->cn[r], 10, 0, w - 14, h, juce::Justification::centredLeft); }
        void selectedRowsChanged(int r) override { if (owner != nullptr && r >= 0 && r != owner->catIdx) { owner->catIdx = r; owner->filter(); owner->list.updateContent(); owner->list.repaint(); } }
    } catModel;
    void filter() {
        rows.clear(); const auto q = search.getText().trim().toLowerCase();
        if (catIdx <= 1) { // User presets first when browsing "User", after factory in "All"
            auto addUser = [&] { for (auto& f : proc.getUserPresetFiles()) { const auto n = f.getFileNameWithoutExtension(); if (q.isEmpty() || n.toLowerCase().contains(q)) rows.push_back({ n, -1, f }); } };
            if (catIdx == 1) addUser();
            if (catIdx == 0) { const auto& fp = fidiu::getFactoryPresets(); for (size_t i = 0; i < fp.size(); ++i) { const juce::String n(fp[i].name); if (q.isEmpty() || n.toLowerCase().contains(q)) rows.push_back({ n, (int) i, {} }); } addUser(); }
        } else { const auto& fp = fidiu::getFactoryPresets(); for (size_t i = 0; i < fp.size(); ++i) if (juce::String(fp[i].category) == cn[catIdx]) { const juce::String n(fp[i].name); if (q.isEmpty() || n.toLowerCase().contains(q)) rows.push_back({ n, (int) i, {} }); } }
    }
    void textEditorTextChanged(juce::TextEditor&) override { filter(); list.updateContent(); list.repaint(); }
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool sel) override {
        if (r < 0 || r >= (int) rows.size()) return; const bool cur = rows[(size_t) r].factory >= 0 && rows[(size_t) r].factory == proc.getCurrentFactoryPreset();
        if (sel || cur) { g.setColour(pal().sky.withAlpha(sel ? 0.18f : 0.10f)); g.fillRoundedRectangle(2, 1, (float) w - 4, (float) h - 2, 6.0f); }
        g.setColour(cur ? pal().sky : pal().text); g.setFont(ui(12.5f)); g.drawText(rows[(size_t) r].name, 10, 0, w - 14, h, juce::Justification::centredLeft, true);
    }
    void listBoxItemClicked(int r, const juce::MouseEvent&) override { pick(r); }
    void returnKeyPressed(int r) override { pick(r); }
    // The preset is applied (and the popover closed) from a deferred message, never from inside the ListBox's own mouse callback:
    // closing the popover there destroyed the list while it was still handling the click (use-after-free -> host crash).
    void pick(int r) {
        if (r < 0 || r >= (int) rows.size()) return; const int factory = rows[(size_t) r].factory; const juce::File file = rows[(size_t) r].file;
        juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PresetBrowser>(this), factory, file] { if (sp) sp->applyPick(factory, file); });
    }
    void applyPick(int factory, const juce::File& file) {
        if (factory >= 0) proc.loadFactoryPreset(factory); else proc.loadUserPreset(file);
        if (onPicked) { auto cb = onPicked; cb(); }   // may destroy this object: nothing may touch members afterwards
    }
};

// ------------------------------------------------------------------------------------------------
class InstanceOverlay : public PopCard {
public:
    explicit InstanceOverlay(FidiuSplitEQAudioProcessor& p) : proc(p) {
        filter.setTextToShowWhenEmpty(tr("Filter...", "Filtreaz\304\203..."), pal().text3); filter.setFont(ui(12.0f));
        filter.setColour(juce::TextEditor::backgroundColourId, juce::Colours::black.withAlpha(0.3f)); filter.setColour(juce::TextEditor::textColourId, pal().text); filter.setColour(juce::TextEditor::outlineColourId, pal().line2);
        filter.onTextChange = [this] { refresh(); }; addAndMakeVisible(filter); close.setButtonText(juce::String::fromUTF8("\342\234\225")); addAndMakeVisible(close);
    }
    std::function<void()> onClose; static constexpr int kH = 210;
    void refresh() { peers = fidiu::InstanceRegistry::getInstance().getPeerInstances(proc.getInstanceId()); const auto q = filter.getText().toLowerCase(); peers.erase(std::remove_if(peers.begin(), peers.end(), [&](auto& p) { return q.isNotEmpty() && !p.displayName.toLowerCase().contains(q); }), peers.end()); repaint(); }
    void resized() override { close.setBounds(getWidth() - 14 - 28, 10, 28, 24); filter.setBounds(getWidth() - 14 - 28 - 8 - 180, 10, 180, 24); close.onClick = [this] { if (onClose) onClose(); }; }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); drawSection(g, tr("Instance list", "Lista de instan\310\233e"), { 14, 12, 180, 18 });
        g.setColour(pal().green); g.setFont(mono(11.0f)); g.drawText(juce::String((int) peers.size() + 1) + " " + tr("open", "deschise"), juce::Rectangle<int>(150, 12, 90, 18), juce::Justification::centredLeft);
        const int cw = 196, ch = 34; int x = 14, y = 46; const auto sel = proc.getSelectedMaskingPeerId();
        for (auto& p : peers) {
            auto r = juce::Rectangle<float>((float) x, (float) y, (float) cw - 6, (float) ch - 4); const bool s = p.id == sel;
            g.setColour(juce::Colours::black.withAlpha(0.25f)); g.fillRoundedRectangle(r, 7.0f); g.setColour(s ? pal().green : pal().line2); g.drawRoundedRectangle(r, 7.0f, 1.0f);
            g.setColour(pal().text); g.setFont(uiSemi(11.5f)); g.drawText(p.displayName, r.reduced(10, 0), juce::Justification::centredLeft, true);
            x += cw; if (x + cw > getWidth()) { x = 14; y += ch; }
        }
        if (peers.empty()) { g.setColour(pal().text3); g.setFont(ui(12.0f)); g.drawText(tr("No other Split EQ instance found in this session.", "Nicio alt\304\203 instan\310\233\304\203 Split EQ \303\256n aceast\304\203 sesiune."), juce::Rectangle<int>(14, 60, getWidth() - 28, 24), juce::Justification::centredLeft); }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        const int cw = 196, ch = 34; int x = 14, y = 46;
        for (auto& p : peers) { if (juce::Rectangle<int>(x, y, cw - 6, ch - 4).contains(e.getPosition())) { if (e.mods.isRightButtonDown() || e.getNumberOfClicks() > 1) fidiu::InstanceRegistry::getInstance().openInstanceEditor(p.id); else { proc.setSelectedMaskingPeer(p.id, p.displayName); repaint(); } return; }
            x += cw; if (x + cw > getWidth()) { x = 14; y += ch; } }
    }
private:
    FidiuSplitEQAudioProcessor& proc; juce::TextEditor filter; FButton close{ "", FButton::Icon }; std::vector<fidiu::PeerInstanceInfo> peers;
};

// ------------------------------------------------------------------------------------------------
// Masking picker: choose which other Split EQ instance in the session this track is compared against.
class MaskPop : public PopCard {
public:
    MaskPop(Ctx c, std::function<void()> changed) : cx(c), onChanged(std::move(changed)) { refresh(); }
    static constexpr int kW = 360;
    int wantedHeight() const { return 12 + 22 + 34 + 10 + (int) juce::jmax<size_t>(1, peers.size()) * 32 + 40; }
    void refresh() { peers = fidiu::InstanceRegistry::getInstance().getPeerInstances(cx.proc.getInstanceId()); repaint(); }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); const auto& pl = pal(); drawSection(g, tr("Inter-instance masking", "Mascare \303\256ntre instan\310\233e"), juce::Rectangle<int>(14, 12, getWidth() - 28, 18));
        const bool on = cx.ps.g.maskingOn.getBool(); auto sw = juce::Rectangle<float>((float) getWidth() - 14 - 46, 34, 46, 24);
        g.setColour(on ? pl.violet.withAlpha(0.9f) : juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(sw, 12.0f);
        g.setColour(juce::Colours::white); g.fillEllipse(sw.getX() + (on ? 24.0f : 3.0f), sw.getY() + 3, 18, 18);
        g.setColour(pl.text); g.setFont(uiSemi(12.5f)); g.drawText(on ? tr("Masking on", "Mascare activ\304\203") : tr("Masking off", "Mascare oprit\304\203"), juce::Rectangle<int>(14, 34, 180, 24), juce::Justification::centredLeft);
        const auto sel = cx.proc.getSelectedMaskingPeerId(); int y = 70;
        if (peers.empty()) { g.setColour(pl.text3); g.setFont(ui(11.5f)); g.drawText(tr("Open Split EQ on another track to compare.", "Deschide Split EQ pe alt\304\203 pist\304\203 pentru comparare."), juce::Rectangle<int>(14, y, getWidth() - 28, 30), juce::Justification::centredLeft, true); y += 32; }
        for (auto& p : peers) {
            auto r = juce::Rectangle<float>(10, (float) y, (float) getWidth() - 20, 28); const bool s = p.id == sel;
            g.setColour(s ? pl.violet.withAlpha(0.18f) : juce::Colours::black.withAlpha(0.2f)); g.fillRoundedRectangle(r, 7.0f); g.setColour(s ? pl.violet : pl.line2); g.drawRoundedRectangle(r, 7.0f, 1.0f);
            g.setColour(s ? pl.violet : pl.text3); g.fillEllipse(r.getX() + 10, r.getCentreY() - 4, 8, 8);
            g.setColour(pl.text); g.setFont(uiSemi(12.0f)); g.drawText(p.displayName, r.withTrimmedLeft(28).withTrimmedRight(70), juce::Justification::centredLeft, true);
            g.setColour(pl.text2); g.setFont(uiSemi(10.5f)); g.drawText(tr("Open", "Deschide"), r.removeFromRight(62), juce::Justification::centred);
            y += 32;
        }
        g.setColour(pl.text3); g.setFont(ui(10.5f)); g.drawText(tr("Red zones show where the chosen track masks this one.", "Zonele ro\310\231ii arat\304\203 unde pista aleas\304\203 mascheaz\304\203 aceast\304\203 pist\304\203."), juce::Rectangle<int>(14, getHeight() - 30, getWidth() - 28, 20), juce::Justification::centredLeft, true);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (juce::Rectangle<int>(10, 30, getWidth() - 20, 32).contains(e.getPosition())) { cx.ps.g.maskingOn.toggle(); if (cx.ps.g.maskingOn.getBool()) prefs().anSC = true; onChanged(); repaint(); return; }
        int y = 70; if (peers.empty()) y += 32;
        for (auto& p : peers) {
            if (e.y >= y && e.y < y + 28) {
                if (e.x > getWidth() - 74) fidiu::InstanceRegistry::getInstance().openInstanceEditor(p.id);
                else { cx.proc.setSelectedMaskingPeer(p.id, p.displayName); cx.ps.g.maskingOn.commitBool(true); prefs().anSC = true; prefs().save(); onChanged(); }
                repaint(); return; }
            y += 32;
        }
    }
private:
    Ctx cx; std::function<void()> onChanged; std::vector<fidiu::PeerInstanceInfo> peers;
};

} // namespace fidiu::ui

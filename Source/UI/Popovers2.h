#pragma once
// Overview (All bands), Help (guide + Mix & Mastering cases + shortcuts), Preset browser, Instance list overlay.
#include "Popovers1.h"
#include "UseCases.h"

namespace fidiu::ui {

// ------------------------------------------------------------------------------------------------
class OverviewPop : public PopCard {
public:
    // V1 "matrix" columns: BAND (solo tag) | ON | TYPE | FREQ | Q | SLOPE | TRANSIENT | TONAL | STEREO | DYNAMICS | GR METER.
    // 24 rows live in a scrollable Viewport. Left click selects (Shift / Ctrl multi-select), click on ON toggles, right click opens the band menu.
    static constexpr int kRow = 32, kHead = 58, kW = 860, kH = 380;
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
        g.setColour(pal().text3.withAlpha(0.7f)); g.setFont(uiSemi(9.5f));
        g.drawText(tr("Right-click a row for the band menu", "Click dreapta pe un r\303\242nd pentru meniul benzii"), juce::Rectangle<int>(130, 12, getWidth() - 260, 18), juce::Justification::centred);
        static const char* en[11] = { "BAND", "ON", "TYPE", "FREQ", "Q", "SLOPE", FIDIU_GLYPH_T " TRANSIENT", FIDIU_GLYPH_N " TONAL", "STEREO", "DYNAMICS", "GR METER" };
        static const char* ro[11] = { "BANDA", "ACTIV", "TIP", "FRECVEN\310\232\304\202", "Q", "PANT\304\202", FIDIU_GLYPH_T " TRANSIENT", FIDIU_GLYPH_N " TONAL", "STEREO", "DINAMIC\304\202", "METRU GR" };
        g.setFont(uiBold(9.5f)); g.setColour(pal().text3);
        for (int c = 0; c < 11; ++c) g.drawText(juce::String::fromUTF8(prefs().ro ? ro[c] : en[c]), juce::Rectangle<int>(10 + kCol[c] + 4, 36, kCol[c + 1] - kCol[c], 16), juce::Justification::centredLeft);
        g.setColour(pal().line2.withAlpha(0.6f)); g.drawLine(10.0f, (float) kHead - 2.0f, (float) getWidth() - 10.0f, (float) kHead - 2.0f, 1.0f);
    }
    void resized() override {
        vp.setBounds(0, kHead, getWidth(), getHeight() - kHead - 8);
        rows.setSize(vp.getMaximumVisibleWidth(), kNumBands * kRow + 4);
    }
private:
    static constexpr int kCol[12] = { 0, 70, 116, 200, 272, 322, 388, 456, 524, 616, 696, 820 };
    struct Rows : public juce::Component {
        OverviewPop* owner = nullptr;
        void paint(juce::Graphics& g) override {
            if (owner == nullptr) return;
            auto& cx = owner->cx; auto& plot = owner->plot; const auto& pl = pal();
            static const char* stSh[6] = { "Stereo", "Left", "Right", "Mid", "Side", "Pan/W" };
            static const char* stCode[6] = { "St", "L", "R", "M", "S", "PW" };
            for (int i = 0; i < kNumBands; ++i) {
                auto row = juce::Rectangle<int>(10, i * kRow, getWidth() - 20, 30);
                if (!g.getClipBounds().intersects(row)) continue;
                auto& h = cx.ps.b[(size_t) i]; const bool on = h.on.getBool();
                auto cell = [&](int c, int pad = 4) { return juce::Rectangle<int>(row.getX() + kCol[c] + pad, row.getY(), kCol[c + 1] - kCol[c] - pad, row.getHeight()); };
                if (plot.isMulti(i)) { g.setColour(bandColour(i).withAlpha(0.14f)); g.fillRoundedRectangle(row.toFloat(), 7.0f); }
                const bool sT = h.soloT.getBool(), sN = h.soloN.getBool();
                // BAND: dot with number + solo tag
                g.setColour(on ? bandColour(i) : pl.text3.withAlpha(0.5f)); g.fillEllipse((float) row.getX() + 8, (float) row.getCentreY() - 6, 12, 12);
                g.setColour(juce::Colours::black.withAlpha(0.75f)); g.setFont(uiBold(9.0f)); g.drawText(juce::String(i + 1), row.withX(row.getX() + 8).withWidth(12), juce::Justification::centred);
                if (sT || sN) { g.setColour(sT && sN ? pl.coral : (sT ? transColour(pl) : tonalColour(pl))); g.setFont(uiBold(10.0f)); g.drawText(sT && sN ? "S" : (sT ? "ST" : "SN"), juce::Rectangle<int>(row.getX() + 26, row.getY(), 36, row.getHeight()), juce::Justification::centredLeft); }
                // ON / OFF
                g.setColour(on ? pl.green : pl.text3); g.setFont(uiBold(10.0f)); g.drawText(on ? "ON" : "OFF", cell(1), juce::Justification::centredLeft);
                const int ty = h.type.getInt();
                g.setColour(on ? pl.text : pl.text3); g.setFont(uiSemi(11.5f)); g.drawText(PlotComponent::typeName(ty), cell(2), juce::Justification::centredLeft);
                g.setFont(mono(11.0f)); g.drawText(fmtHz(h.freq.get()), cell(3), juce::Justification::centredLeft);
                const bool cut = ty == 3 || ty == 4;
                g.setColour(on ? pl.text2 : pl.text3);
                g.drawText(juce::String(h.q.get(), 2), cell(4), juce::Justification::centredLeft);
                g.setColour(on ? pl.green : pl.text3); g.drawText(juce::String(eq::kSlopeDb[juce::jlimit(0, 8, h.slope.getInt())]) + " dB/oct", cell(5), juce::Justification::centredLeft);
                if (hasGain(ty)) { g.setColour(on ? pl.amber : pl.text3); g.drawText(fmtDb(h.tGain.get()), cell(6), juce::Justification::centredLeft); g.setColour(on ? tonalColour(pl) : pl.text3); g.drawText(fmtDb(h.nGain.get()), cell(7), juce::Justification::centredLeft); }
                // STEREO: one name when linked, T:x N:y when split
                { const int st = juce::jlimit(0, 5, h.stereo.getInt()), sn = juce::jlimit(0, 5, h.nStereo.getInt()); const bool lk = h.link.getBool();
                  g.setFont(uiSemi(10.5f));
                  if (!lk && st != sn) { g.setColour(on ? transColour(pl) : pl.text3); g.drawText(juce::String("T:") + stCode[st], cell(8).withWidth(40), juce::Justification::centredLeft); g.setColour(on ? pl.sky : pl.text3); g.drawText(juce::String("N:") + stCode[sn], cell(8).withTrimmedLeft(40), juce::Justification::centredLeft); }
                  else { g.setColour(on ? (st != 0 ? pl.violet : pl.text2) : pl.text3); g.drawText(stSh[st], cell(8), juce::Justification::centredLeft); } }
                // DYNAMICS
                { const bool dT = h.dynT.on.getBool(), dN = h.dynN.on.getBool(); const int mT = h.dynT.range.get() > 0.0f ? 1 : 0, mN = h.dynN.range.get() > 0.0f ? 1 : 0;   // sign of the Dynamic Range: negative = compression, positive = expansion
                  juce::String d = "OFF";
                  if (dT && dN) d = juce::String("T:") + (mT == 0 ? "C" : "E") + " N:" + (mN == 0 ? "C" : "E");
                  else if (dT) d = juce::String("T:") + (mT == 0 ? "Cmp" : "Exp"); else if (dN) d = juce::String("N:") + (mN == 0 ? "Cmp" : "Exp");
                  g.setFont(uiSemi(10.5f)); g.setColour((dT || dN) ? (dT && !dN ? transColour(pl) : (dN && !dT ? tonalColour(pl) : pl.coral)) : pl.text3); g.drawText(d, cell(9), juce::Justification::centredLeft);
                  // GR METER: two stacked bars (top Transient, bottom Tonal)
                  const float grT = (float) cx.proc.bandTransGrDb[(size_t) i].load(), grN = (float) cx.proc.bandTonalGrDb[(size_t) i].load();
                  auto m = cell(10, 6).toFloat().withTrimmedRight(8.0f); const float topY = m.getCentreY() - 5.0f, botY = m.getCentreY() + 1.0f;
                  g.setColour(pl.bg.withAlpha(0.8f)); g.fillRoundedRectangle(m.getX(), topY, m.getWidth(), 4.0f, 1.5f); g.fillRoundedRectangle(m.getX(), botY, m.getWidth(), 4.0f, 1.5f);
                  const float wT = m.getWidth() * juce::jlimit(0.0f, 1.0f, std::abs(grT) / 30.0f), wN = m.getWidth() * juce::jlimit(0.0f, 1.0f, std::abs(grN) / 30.0f);
                  if (wT > 1.0f) { g.setColour(pl.green); g.fillRoundedRectangle(m.getX(), topY, wT, 4.0f, 1.5f); }
                  if (wN > 1.0f) { g.setColour(pl.green); g.fillRoundedRectangle(m.getX(), botY, wN, 4.0f, 1.5f); }
                  }
            }
        }
        void mouseDown(const juce::MouseEvent& e) override {
            if (owner == nullptr) return;
            const int i = e.y / kRow; if (i < 0 || i >= kNumBands) return;
            auto& cx = owner->cx; auto& plot = owner->plot;
            if (e.mods.isPopupMenu()) { if (!plot.isMulti(i)) plot.selectOnly(i); repaint(); owner->repaint(); plot.openBandMenu(i, juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)); return; }
            if (e.x >= 10 + kCol[1] && e.x < 10 + kCol[2]) { toggleBandOn(cx.ps.b[(size_t) i]); cx.commit(); }
            else if (e.mods.isShiftDown() || e.mods.isCommandDown()) plot.selectToggle(i); else plot.selectOnly(i);
            repaint(); owner->repaint();
        }
    };
    Ctx cx; PlotComponent& plot;
    juce::Viewport vp; Rows rows;
};

// ------------------------------------------------------------------------------------------------
class HelpPop : public PopCard, private juce::Timer {
public:
    explicit HelpPop(FidiuSplitEQAudioProcessor* pr = nullptr) : procPtr(pr) {
        bgAlpha = 0xF5;   // 96 % so the spectrum behind does not disturb reading
        tabs.setItems({ tr("Guide", "Ghid"), tr("Mix & Mastering", "Mix & Mastering"), tr("Shortcuts", "Scurt\304\203turi"), tr("About", "Despre") }); tabs.setSmall(true); addAndMakeVisible(tabs);
        tabs.onChange = [this](int) { setProf(tabs.getSelected() == 3 && diag); rebuild(); };
        body.onSecret = [this] { if (tabs.getSelected() != 3 || procPtr == nullptr) return; diag = ! diag; setProf(diag); const int y = view.getViewPositionY(); rebuild(); view.setViewPosition(0, y); };
        view.setViewedComponent(&body, false); view.setScrollBarsShown(true, false); addAndMakeVisible(view);
        body.onZoom = [this](float dir) {   // Ctrl / Cmd + mouse wheel: text size 70 % .. 180 %, the reading position stays
            auto& sc = Body::textScale(); const float ns = juce::jlimit(0.7f, 1.8f, sc * (dir > 0.0f ? 1.08f : 1.0f / 1.08f)); if (ns == sc) return;
            const double ratio = body.getHeight() > 0 ? (double) view.getViewPositionY() / (double) body.getHeight() : 0.0;
            sc = ns; body.layoutFor(view.getMaximumVisibleWidth() > 0 ? view.getMaximumVisibleWidth() : kW - 28);
            view.setViewPosition(0, (int) std::lround(ratio * body.getHeight())); body.repaint();
        };
        rebuild();
    }
    static constexpr int kW = 560, kH = 600;
    void rebuild() {
        body.items.clear(); const int t = tabs.getSelected();
        if (t == 0) {
            body.add("", tr("What is Split EQ?", "Ce este Split EQ?"), tr("Fidiu Split EQ separates every signal into a Transient stream (attacks, clicks, consonants) and a Tonal stream (sustain, body, harmonics). Every band can boost, cut or compress each stream independently. Processing is 64-bit with zero latency.",
                "Fidiu Split EQ separ\304\203 semnalul \303\256n flux Transient (atacuri, clicuri, consoane) \310\231i flux Tonal (sustain, corp, armonici). Fiecare band\304\203 poate amplifica, atenua sau comprima separat fiecare flux. Procesare pe 64 de bi\310\233i, latenț\304\203 zero."));
            body.add("", tr("Bands", "Benzi"), tr("Double-click the display to add a band, drag to set frequency and gain, scroll to change Q. Right-click for the band menu. Shift/Cmd-click selects several bands to move them together. The floating band panel is lit in the colour of the selected band and glides to the next node when you select another band.",
                "Dublu-click pe afi\310\231aj pentru a ad\304\203uga o band\304\203, trage pentru frecven\310\233\304\203 \310\231i c\303\242\310\231tig, roti\310\233a schimb\304\203 Q. Click-dreapta deschide meniul. Shift/Cmd-click selecteaz\304\203 mai multe benzi. Panoul benzii e luminat \303\256n culoarea benzii selectate \310\231i alunec\304\203 lin spre urm\304\203torul nod c\303\242nd selectezi alt\304\203 band\304\203."));
            body.add("", tr("Band Preview", "Previzualizare band\304\203"), tr("Move the cursor over the display and pause for a moment: a translucent preview of the band you would add fades in and then follows the cursor smoothly (Low / High Cut at the side edges, a shelf at the extreme top or bottom of those edges, a Bell elsewhere). It fades out over a node, on the curve or when the cursor leaves. Double-click adds exactly that band. The grid lines near the cursor glow faintly.",
                "Mut\304\203 cursorul pe afi\310\231aj \310\231i opre\310\231te-te o clip\304\203: apare lin o previzualizare translucid\304\203 a benzii pe care ai ad\304\203uga-o \310\231i apoi urm\304\203re\310\231te fluid cursorul (Low / High Cut pe marginile laterale, shelf la extremele de sus sau de jos ale marginilor, Bell \303\256n rest). Dispare c\303\242nd e\310\231ti peste un nod, pe curb\304\203 sau c\303\242nd cursorul pleac\304\203. Dublu-click adaug\304\203 exact acea band\304\203. Liniile de grid din jurul cursorului str\304\203lucesc discret."));
            body.add("", "Spectrum Grab", tr("Keep the cursor still for about 0.4 s in the lower half of the display (or press and hold): the spectrum is drawn as a separate layer (white outline, warm fill) over the dimmed display. The layer is a slow peak hold of the live spectrum (about 2 s hold, then a slow fall), so the outline and the labels stay calm while the signal keeps moving. Amber labels with the frequency mark the prominent peaks and are re-evaluated all the time: a lasting peak keeps its label, a new peak fades its label in after about 0.4 s, a vanished one fades out (a label stays at least ~1.5 s), so the labels stay calm and easy to pick. Move to a label or its dot (it snaps magnetically): a ghost node appears on the peak. Press and drag: a Bell is created at once at the peak's frequency and Q, and the node stays on the peak (grey). The gain follows the vertical distance you drag (down = cut, up = boost), the EQ curve turns thin and dim so you can read the exact gain, and the spectrum deforms at the peak. On release the node becomes a normal node on the curve. Hovering a node hides Grab so the node and its window take over. Esc or a click on empty space leaves Grab.",
                "\310\232ine cursorul nemi\310\231cat ~0,4 s \303\256n jum\304\203tatea de jos a afi\310\231ajului (sau apas\304\203 lung): spectrul este desenat ca strat separat (contur alb, umplere cald\304\203) peste afi\310\231ajul estompat. Stratul este un peak hold lent al spectrului live (~2 s men\310\233inere, apoi c\304\203dere lent\304\203), deci conturul \310\231i etichetele r\304\203m\303\242n calme chiar dac\304\203 semnalul se mi\310\231c\304\203. Etichete chihlimbar cu frecven\310\233a marcheaz\304\203 v\303\242rfurile proeminente \310\231i sunt reevaluate permanent: un v\303\242rf stabil \303\256\310\231i p\304\203streaz\304\203 eticheta, unul nou prime\310\231te eticheta treptat abia dup\304\203 ~0,4 s, unul disp\304\203rut dispare treptat (o etichet\304\203 r\304\203m\303\242ne cel pu\310\233in ~1,5 s), deci etichetele sunt calme \310\231i u\310\231or de ales. Treci peste o etichet\304\203 sau punctul ei (se prinde magnetic): pe v\303\242rf apare un nod fantom\304\203. Apas\304\203 \310\231i trage: se creeaz\304\203 imediat un Bell la frecven\310\233a \310\231i Q-ul v\303\242rfului, iar nodul r\304\203m\303\242ne pe v\303\242rf (gri). Gain-ul urm\304\203re\310\231te distan\310\233a pe vertical\304\203 tras\304\203 (\303\256n jos = cut, \303\256n sus = boost), curba EQ devine sub\310\233ire \310\231i estompat\304\203 ca s\304\203 cite\310\231ti exact gain-ul, iar spectrul se deformeaz\304\203 la v\303\242rf. La eliberare nodul devine unul normal pe curb\304\203. Hover pe un nod ascunde Grab, ca nodul \310\231i fereastra lui s\304\203 preia controlul. Esc sau click pe spa\310\233iu gol \303\256nchide Grab."));
            body.add("", tr("Dynamics", "Dinamic\304\203"), tr("The DYNAMICS section of the band panel compresses or expands the Transient or the Tonal stream of that band when it crosses the threshold (a combined node drives both streams). Dynamic Range is the red ring around each gain knob: -30 to +30 dB, left = compression, right = expansion (bright red = the range you set, dark red = the rest up to 30 dB; the \"<|>\" mark sits on the ring at the gain value and the range and the orange gain reduction start from it; gain and range are limited to +-30 dB and the total never leaves +-30 dB). The amber arc on the ring is the live gain reduction; on the ring, the side of the range sign is shaded dark red (brightest at the gain) and the opposite side is almost black. On the graph, when a band is dynamic the thick curve is the live response and oscillates between the nodes and the Range markers; the static curve becomes a thin line (the nodes sit on it) and the selected band's Dynamic Range is a thin dotted line in the band colour through the markers (dashes for Transient / combined, dots for Tonal). The small up / down triangles of the selected node mark the Dynamic Range (gain + range, limited to +-30 dB): drag them up or down to set the range; a combined node changes both ranges together. The display range follows the marker like it follows a node, and the gain and range knobs drag at a fixed pace (60 dB over 300 px, Shift = fine). Threshold goes down to -90 dB; at the top of its slider it is Auto. Attack and Release sit at 50 % = Auto; move them away from the centre to set them by hand. The Stereo window of the inspector stays open when you click elsewhere in the inspector or on another node (it then shows that node's options); it closes on a click on the graph outside the nodes or on the Stereo button again, and in Spectrum Grab it fades away together with the inspector. With Unlink on, it follows the stream (Transient or Tonal) of the node you click.",
                "Sec\310\233iunea DYNAMICS din panoul benzii comprim\304\203 sau expandeaz\304\203 fluxul Transient sau Tonal c\303\242nd dep\304\203\310\231e\310\231te pragul (un nod combinat comand\304\203 ambele fluxuri). Dynamic Range este inelul ro\310\231u din jurul fiec\304\203rui potentiometru de gain: de la -30 la +30 dB, st\303\242nga = compresie, dreapta = expansiune (ro\310\231u viu = range-ul setat, ro\310\231u \303\256nchis = restul p\303\242n\304\203 la 30 dB; semnul \"<|>\" st\304\203 pe inel la valoarea gain-ului, iar plaja \310\231i reducerea portocalie pornesc de la el; gain-ul \310\231i plaja sunt limitate la +-30 dB, iar totalul nu iese din +-30 dB). Arcul galben de pe inel este reducerea de gain live; pe inel, partea semnului plajei este umbrit\304\203 \303\256n ro\310\231u \303\256nchis (cea mai deschis\304\203 la gain), iar partea opus\304\203 e aproape neagr\304\203. Pe grafic, \303\256n banda dinamic\304\203 curba gro\304\203s\304\203 este r\304\203spunsul live \310\231i oscileaz\304\203 \303\256ntre noduri \310\231i marcajele de plaj\304\203; curba static\304\203 devine o linie sub\310\233ire (nodurile stau pe ea), iar Plaja dinamic\304\203 a benzii selectate e o linie punctat\304\203 sub\310\233ire \303\256n culoarea benzii prin marcaje (liniu\310\233e pentru Transient / combinat, puncte pentru Tonal). Triunghiurile sus / jos ale nodului selectat marcheaz\304\203 Plaja dinamic\304\203 (gain + plaj\304\203, limitat la +-30 dB): trage-le \303\256n sus sau \303\256n jos ca s\304\203 setezi plaja; un nod combinat modific\304\203 am\303\242ndou\304\203 plajele. Scala afi\310\231at\304\203 urm\304\203re\310\231te marcajul ca \310\231i un nod, iar knob-urile de gain \310\231i plaj\304\203 se trag cu ritm fix (60 dB la 300 px, Shift = fin). Threshold coboar\304\203 p\303\242n\304\203 la -90 dB; sus pe slider este Auto. Attack \310\231i Release la 50 % = Auto; mut\304\203-le din centru pentru a le seta manual. Fereastra Stereo din inspector r\304\203m\303\242ne deschis\304\203 c\303\242nd dai click \303\256n alt\304\203 parte a inspectorului sau pe alt nod (\303\256n acel caz arat\304\203 op\310\233iunile nodului); se \303\256nchide la click pe grafic \303\256n afara nodurilor sau pe butonul Stereo, iar la Spectrum Grab dispare \303\256mpreun\304\203 cu inspectorul. Cu Unlink activ, urm\304\203re\310\231te fluxul (Transient sau Tonal) al nodului pe care dai click."));
            body.add("", "Smart Analyze", tr("Source > Smart Analyze listens to the signal and proposes a band plan for the chosen profile. 'All tracks' also unmasks the other Split EQ instances. Strength scales the result, Undo restores the previous state.",
                "Source > Smart Analyze ascult\304\203 semnalul \310\231i propune un plan de benzi pentru profilul ales. 'Toate pistele' demascheaz\304\203 \310\231i celelalte instan\310\233e Split EQ. Intensitatea scaleaz\304\203 rezultatul, Anuleaz\304\203 revine la starea anterioar\304\203."));
            body.add("", "Masking", tr("Masking compares this track with another Split EQ instance in the session. Open the Instance list from the bottom bar: the green card is this track, the violet one the track you compare against (click a card to pick it and switch masking on; double-click or right-click opens that instance's window). Each card carries a dot in the colour of its mixer track when the host reports it. The red dashed line is the spectrum of the other track; the red map shows where it masks this track: it lights up only where the other track dominates, at full strength from the bottom up to the 0 dB line and fading out towards the top of the graph. It stays on between the hits of a rhythmic track and fades out slowly. The brackets under the graph name the most masked frequency ranges (up to three). The window of the other instance has a title bar in the colour of its track, stays on top and does not get a second taskbar button.",
                "Masking compar\304\203 aceast\304\203 pist\304\203 cu alt\304\203 instan\310\233\304\203 Split EQ din sesiune. Deschide Lista de instan\310\233e din bara de jos: cardul verde este aceast\304\203 pist\304\203, cel violet pista cu care compari (click pe un card o alege \310\231i porne\310\231te masking-ul; dublu-click sau click dreapta deschide fereastra acelei instan\310\233e). Fiecare card are o bulin\304\203 \303\256n culoarea pistei din mixer, dac\304\203 gazda o raporteaz\304\203. Linia punctat\304\203 ro\310\231ie este spectrul celeilalte piste; harta ro\310\231ie arat\304\203 unde ea mascheaz\304\203 aceast\304\203 pist\304\203: se aprinde doar unde cealalt\304\203 pist\304\203 domin\304\203, la intensitate plin\304\203 de jos p\303\242n\304\203 la linia de 0 dB \310\231i estomp\303\242ndu-se spre marginea de sus a graficului. R\304\203m\303\242ne vizibil\304\203 \303\256ntre loviturile unei piste ritmice \310\231i se stinge lent. Parantezele de sub grafic indic\304\203 cele mai mascate intervale de frecven\310\233\304\203 (maximum trei). Fereastra celeilalte instan\310\233e are bara de titlu \303\256n culoarea pistei ei, st\304\203 deasupra \310\231i nu mai apare cu un al doilea buton \303\256n bara de activit\304\203\310\233i."));
            body.add("", "Tracking Bypass", tr("One switch bypasses every instance at once with level matching, so you can judge the whole mix honestly at zero latency.",
                "Un singur buton ocole\310\231te toate instan\310\233ele cu egalizare de volum, ca s\304\203 judeci corect \303\256ntregul mix, la latenț\304\203 zero."));
            body.add("", "Listen", tr("The Listen button in the bottom bar opens one window for what you hear: Transient, Tonal or Split Mix (in the order of the knobs below), and the Delta icon (red = you hear only what the plug-in changes). Below it: the Transient, Tonal and Output gain knobs, and the Level Match of Tracking Bypass with its live dB. The button shows the current state (and Delta when it is on).",
                "Butonul Listen din bara de jos deschide o singur\304\203 fereastr\304\203 pentru ce auzi: Transient, Tonal sau Split Mix (\303\256n ordinea poten\310\233iometrelor de dedesubt) \310\231i iconi\310\233a Delta (ro\310\231u = auzi doar ce schimb\304\203 plug-in-ul). Mai jos: poten\310\233iometrele de gain Transient, Tonal \310\231i Output, plus Level Match-ul de la Tracking Bypass cu valoarea live \303\256n dB. Butonul arat\304\203 starea curent\304\203 (\310\231i Delta, c\303\242nd e pornit)."));
            body.add("", "Compress | Expand", tr("In Global Dynamics each stream has a Compress | Expand switch with two colours: lime = Compress, ultramarine = Expand. The Range ring takes the colour of the active mode, and its value stays unsigned.",
                "\303\216n Global Dynamics fiecare flux are un comutator Compress | Expand cu dou\304\203 culori: lime = Compress, ultramarin = Expand. Inelul Range ia culoarea modului activ, iar valoarea r\304\203mne f\304\203r\304\203 semn."));
            body.add("", tr("Analyzer", "Analizor"), tr("A single 8192-point FFT (Blackman-Nuttall window, 2x zero-padded) with a +4.5 dB/oct tilt around 1 kHz, like a modern EQ analyzer. The filled curve is the plugin output (Post), the thin white curve the input (Pre); the Analyzer button in the footer chooses Pre, Post and SC and shows what is active (e.g. Pre+Post+SC). Its window stays open while you work: it closes only when you click the Analyzer button again (or the instance tab to its left). With only Transient or only Tonal shown, the display switches to that stream.",
                "Un singur FFT de 8192 puncte (fereastr\304\203 Blackman-Nuttall, zero-padding 2x) cu pant\304\203 de +4,5 dB/oct \303\256n jurul 1 kHz, ca un analizor modern de EQ. Curba umplut\304\203 e ie\310\231irea pluginului (Post), cea sub\310\233ire alb\304\203 intrarea (Pre); butonul Analyzer din subsol alege Pre, Post \310\231i SC \310\231i arat\304\203 ce e activ (de ex. Pre+Post+SC). Fereastra lui r\304\203m\303\242ne deschis\304\203 c\303\242t lucrezi: se \303\256nchide doar c\303\242nd ap\304\203si din nou pe butonul Analyzer (sau pe fila instan\310\233ei din st\303\242nga lui). C\303\242nd e afi\310\231at doar Transient sau doar Tonal, afi\310\231ajul trece pe acel flux."));
            body.add("", tr("Transient and Tonal", "Transient \310\231i Tonal"), tr("Transient is shown as an outlined diamond, Tonal (sustain) as an outlined circle in blue; both are outlines only and optically the same size (the selected node gets a thicker outline). The main yellow curve is a single line where both agree and forks into a Transient and a Tonal line exactly where the band's shape starts and ends. Both lines are kept thin so the graph stays airy.",
                "Transient apare ca romb doar contur, Tonal (sustain) ca bulin\304\203 albastr\304\203 doar contur; ambele sunt doar contur \310\231i egale optic (nodul selectat are conturul mai gros). Curba principal\304\203 galben\304\203 e o singur\304\203 linie unde cele dou\304\203 coincid \310\231i se desparte \303\256ntr-o linie Transient \310\231i una Tonal exact unde \303\256ncepe \310\231i unde se termin\304\203 forma benzii. Liniile sunt sub\310\233iri, ca graficul s\304\203 r\304\203m\303\242n\304\203 aerisit."));
            body.add("", tr("Split markers and disabled bands", "Marcaje de split \310\231i benzi dezactivate"), tr("Rest the cursor on the graph: a ring appears with a small diamond above (Transient) and a small dot below (Tonal). Drag the ring's centre area as usual to create a band whose Transient and Tonal nodes sit exactly on top of each other (a normal EQ), or grab the diamond or the dot to create a band and move only that stream. A disabled band keeps its nodes on the graph, greyed out, and can be re-enabled from its menu or power button; Delete removes it. Compression and expansion indicators are green.",
                "Las\304\203 cursorul pe grafic: apare un cerc cu un romb mic deasupra (Transient) \310\231i o bulin\304\203 mic\304\203 dedesubt (Tonal). Creezi banda ca \303\256n mod obi\310\231nuit, cu nodurile Transient \310\231i Tonal suprapuse perfect (un EQ clasic), sau prinzi rombul ori bulina ca s\304\203 creezi banda \310\231i s\304\203 mi\310\231ti doar acel flux. O band\304\203 dezactivat\304\203 \303\256\310\231i p\304\203streaz\304\203 nodurile pe grafic, gri, \310\231i se reactiveaz\304\203 din meniu sau din butonul power; \310\230terge o elimin\304\203. Indicatorii de compresie \310\231i expansiune sunt verzi."));
            body.add("", tr("Low / High Cut nodes", "Noduri Low / High Cut"), tr("A cut node sits at the height of its Q: Q 1.00 is the 0 dB line, dragging the node up raises Q (resonance at the knee), dragging it down lowers it (down to 0.03; the node spans -30 .. +30 dB, Q 0.03 .. 31.6), and the gain range opens up automatically. Left / right changes the frequency, from 10 Hz up to 30 kHz. The curve follows the analog response all the way to the right edge, and the area under it is filled down to the bottom. Bell, Notch and shelf curves also continue along the analog response above Nyquist (to 30 kHz).",
                "Un nod de cut st\304\203 la \303\256n\304\203l\310\233imea Q-ului s\304\203u: Q 1.00 este linia de 0 dB, tr\304\203g\303\242nd nodul \303\256n sus cre\310\231ti Q (rezonan\310\233\304\203 la genunchi), \303\256n jos \303\256l mic\310\231orezi (p\303\242n\304\203 la 0.03; nodul acoper\304\203 -30 .. +30 dB, Q 0.03 .. 31.6), iar domeniul de gain se deschide automat. St\303\242nga / dreapta schimb\304\203 frecven\310\233a, de la 10 Hz la 30 kHz. Curba urm\304\203re\310\231te r\304\203spunsul analog p\303\242n\304\203 la marginea din dreapta, iar zona de sub ea este umplut\304\203 p\303\242n\304\203 jos."));
            body.add("", tr("Knob drag feel", "Sensibilitatea knob-urilor"), tr("Dragging a knob vertically: Frequency and Q move 0.035 octave per pixel, the Gain knob moves (display range / 214) dB per pixel (0.014 dB per pixel on the 3 dB scale, coarser on larger ranges), every other knob needs about 285 px for its full travel. Hold Shift for a 6 x finer move. Double-click a knob to type a value; Ctrl + right-click resets it to its default (Alt / Cmd + click also resets).",
                "Tragerea vertical\304\203 a unui knob: Frecven\310\233a \310\231i Q se mi\310\231c\304\203 cu 0,035 octave pe pixel, knob-ul Gain se mi\310\231c\304\203 cu (plaja afi\310\231at\304\203 / 214) dB pe pixel (0,014 dB pe pixel la scara de 3 dB, mai grosier la plaje mai mari), orice alt knob are nevoie de ~285 px pentru \303\256ntreg parcursul. \310\233ine Shift pentru o mi\310\231care de 6 ori mai fin\304\203. Dublu click pe un knob = scrii o valoare; Ctrl + click dreapta \303\256l reseteaz\304\203 la valoarea implicit\304\203 (Alt / Cmd + click reseteaz\304\203 tot).")); 
            body.add("", tr("Q scale", "Scara Q"), tr("On every filter type (Bell, shelves, Notch and cuts) the Q value 1.00 means a filter Q of 0.7071: Q 1.00 on a shelf or cut is the flat, maximally smooth response. Presets and sessions saved with the older scale are converted once (Q x 1.414) so they sound exactly the same.",
                "Pe toate tipurile de filtru (Bell, shelf, Notch \310\231i cut) valoarea Q 1.00 \303\256nseamn\304\203 un Q real de 0.7071: Q 1.00 la shelf sau cut este r\304\203spunsul plat, cel mai neted. Preseturile \310\231i sesiunile salvate cu scara veche sunt convertite o singur\304\203 dat\304\203 (Q x 1.414), deci sun\304\203 identic."));
            body.add("", tr("Node bubble", "Bubble-ul nodului"), tr("Hover a node: a compact bubble (frosted like the menus) with a pointer appears, whether or not the inspector is open. Top row: power, frequency (drag up / down or double-click to type), headphones (solo) and x (delete band). For Bell and shelves a Gain row follows (drag up / down or double-click to type; it edits the node under the cursor: Transient, Tonal or both for a combined node). Then Q (drag or double-click to type). Bottom: filter shape, slope (cut filters, with a step arrow) and a menu to change the shape (for Low / High Cut it also lists quick slopes: 12 / 24 / 48 dB/oct; Q stays active on cut filters and shapes the knee). It stays visible and follows the node while you drag it (live values). The bubble never covers another node: when a Transient and a Tonal node (or two bands) are close it moves above / below, shifted to the side, or beside the node. A shelf node sits on its own curve (at half its gain, where the shelf is halfway). Right-click opens the full node menu; when several bands sit under the node it starts with a Bands here list that selects any of them and brings it on top.",
                "Treci cu mouse-ul peste un nod: apare un bubble mic cu o s\304\203geat\304\203, indiferent dac\304\203 inspectorul e deschis. R\303\242ndul de sus: power, frecven\310\233a (tragi sus / jos sau dublu click ca s\304\203 scrii), c\304\203\310\231ti (solo) \310\231i x (\310\231terge banda). La Bell \310\231i shelf urmeaz\304\203 un r\303\242nd Gain (tragi sus / jos sau dublu click ca s\304\203 scrii; modific\304\203 nodul de sub cursor: Transient, Tonal sau ambele la un nod combinat). Apoi Q (tragi sau dublu click). Jos: forma filtrului, panta (la filtrele de t\304\203iere, cu s\304\203geat\304\203 de pas) \310\231i un meniu pentru schimbarea formei (la Low / High Cut ofer\304\203 \310\231i pante rapide: 12 / 24 / 48 dB/oct; Q r\304\203m\303\242ne activ la filtrele de t\304\203iere \310\231i modeleaz\304\203 genunchiul). R\304\203m\303\242ne vizibil \310\231i urm\304\203re\310\231te nodul c\303\242nd \303\256l tragi (valori live). Bubble-ul nu acoper\304\203 niciodat\304\203 alt nod: c\303\242nd un nod Transient \310\231i unul Tonal (sau dou\304\203 benzi) sunt aproape, se mut\304\203 deasupra / dedesubt, deplasat lateral, sau l\303\242ng\304\203 nod. Nodul de shelf st\304\203 pe propria curb\304\203 (la jum\304\203tate din gain, unde shelf-ul e la mijloc). Click dreapta deschide meniul complet al nodului; c\303\242nd mai multe benzi sunt sub nod, \303\256ncepe cu o list\304\203 Benzi aici care selecteaz\304\203 oricare band\304\203 \310\231i o aduce deasupra."));
            body.add("", tr("Band panel", "Panoul benzii"), tr("The inspector is a compact floating bell anchored under the graph (the -R dB line of the vertical scale stays above it, so it never jumps: only its horizontal position follows the selected node, and it turns see-through while you drag a node). On a very small window it hides itself. Left: power, filter type, stereo and slope. Centre: FREQ, GAIN (one knob for a combined node, TRANS and TONAL for a split band, with the Dynamic Range ring) and Q. Right: previous / next band, close and SOLO (Transient, Tonal or both). The \302\273 button above GAIN opens the Dynamics section between GAIN and Q (Threshold with level light and gain reduction, detector scope and source, Ratio, Attack, Release); it also opens by itself when dynamics is switched on, and \302\253 closes it. A click on an empty part of the graph closes the panel.",
                "Inspectorul este un clopot compact plutitor, ancorat sub grafic (linia -R dB a scalei verticale r\304\203m\303\242ne deasupra lui, deci nu mai s\304\203re: doar pozi\310\233ia orizontal\304\203 urm\304\203re\310\231te nodul selectat, iar c\303\242nd tragi un nod devine transparent). Pe o fereastr\304\203 foarte mic\304\203 se ascunde singur. St\303\242nga: power, tip filtru, stereo \310\231i pant\304\203. Centru: FREQ, GAIN (un potentiometru la nodul combinat, TRANS \310\231i TONAL la banda split, cu inelul Dynamic Range) \310\231i Q. Dreapta: banda anterioar\304\203 / urm\304\203toare, \303\256nchide \310\231i SOLO (Transient, Tonal sau ambele). Butonul \302\273 de deasupra lui GAIN deschide sec\310\233iunea Dynamics \303\256ntre GAIN \310\231i Q (Threshold cu lumin\304\203 de nivel \310\231i reducere de gain, domeniul \310\231i sursa detectorului, Ratio, Attack, Release); se deschide singur c\303\242nd porne\310\231ti dinamica, iar \302\253 o \303\256nchide. Un click pe o zon\304\203 goal\304\203 a graficului \303\256nchide panoul."));
            body.add("", tr("Combined node and split", "Nod combinat \310\231i split"), tr("A new band starts as ONE yellow node with a small diamond above (Transient) and a dot below (Tonal): it behaves like a node of any other EQ and moves both gains together. Drag the diamond or the dot and the band splits into separate Transient and Tonal nodes (the yellow node disappears). The node menu has Split and Combine to switch back and forth; Combine gives both streams the gain of the node you clicked. The small bubble next to a node only shows the frequency and Solo; everything else is in the band panel.",
                "O band\304\203 nou \303\256ncepe ca UN singur nod galben cu un romb mic deasupra (Transient) \310\231i o bulin\304\203 dedesubt (Tonal): se comport\304\203 ca un nod din orice alt EQ \310\231i mut\304\203 ambele gain-uri \303\256mpreun\304\203. Tragi de romb sau de bulin\304\203 \310\231i banda se desparte \303\256n noduri separate Transient \310\231i Tonal (nodul galben dispare). Meniul nodului are Split \310\231i Combin\304\203 ca s\304\203 treci \303\256nainte \310\231i \303\256napoi; Combin\304\203 d\304\203 ambelor fluxuri gain-ul nodului pe care ai ap\304\203sat. Bula mic\304\203 de l\303\242ng\304\203 nod arat\304\203 doar frecven\310\233a \310\231i Solo; restul este \303\256n panoul benzii."));
            body.add("", tr("Slope", "Panta"), tr("Every filter shape has a Slope menu (6, 12, 18, 24, 30, 36, 48, 72 and 96 dB/oct): on cuts it is the roll-off, on Bell, Notch and shelves it sets how steep the skirts are, independent of Q. Open it from the band panel, from the node menu, or turn the mouse wheel over a cut node. 72 and 96 dB/oct cascade 6 and 8 filter stages.",
                "Fiecare form\304\203 de filtru are un meniu Pant\304\203 (6, 12, 18, 24, 30, 36, 48, 72 \310\231i 96 dB/oct): la cut e panta de t\304\203iere, la Bell, Notch \310\231i shelf stabile\310\231te c\303\242t de abrupte sunt poalele, independent de Q. Se deschide din panoul benzii, din meniul nodului sau cu rotița mouse-ului peste un nod cut. 72 \310\231i 96 dB/oct folosesc 6 \310\231i 8 etaje de filtru."));
            body.add("", tr("Window size", "Dimensiunea ferestrei"), tr("Drag the window edge to any size: only the graph grows or shrinks, text, buttons and panels keep their size. The size button in the bottom bar offers presets. After a resize, hover and Spectrum Grab stay off until the mouse really moves. Deleting a band closes its bubble at once. Mini mode: when the window gets short, the inspector disappears as soon as its top edge reaches the -R line; only Help and Delta stay on the right (Theme, Reset, RO/EN and All bands come back when the window grows). In the bottom bar the instance / masking section keeps its place as long as possible: when space gets tight it moves into the free gap, drops the \"Split EQ - \" prefix, then All bands disappears, and last its text is shortened. The size button offers Mini / Medium / Large / Full screen presets, computed from the display the window is on. Interface scale (size button menu): Auto (from the usable height of the display: 100 % below 1600 px, 125 % below 2000, 150 % below 2600, 200 % above) or 100 to 200 %. It scales buttons, text, the inspector and the bars; the graph takes the rest, and the size presets are multiplied by the scale. Band fills are translucent glass curtains: strongest next to the curve, fading away from it.",
                "Trage marginea ferestrei la orice dimensiune: doar graficul cre\310\231te sau se mic\310\231oreaz\304\203, textul, butoanele \310\231i panourile \310\231i p\304\203streaz\304\203 m\304\203rimea. Butonul de dimensiune din bara de jos ofer\304\203 presetari. Dup\304\203 redimensionare, hover-ul \310\231i Spectrum Grab r\304\203m\303\242n oprite p\303\242n\304\203 c\303\242nd mouse-ul se mi\310\231c\304\203 cu adev\304\203rat. \310\230tergerea unei benzi \303\256nchide imediat bula ei. Modul Mini: c\303\242nd fereastra devine joas\304\203, inspectorul dispare imediat ce marginea lui de sus ajunge la linia -R; r\304\203m\303\242n doar Help \310\231i Delta \303\256n dreapta (Tema, Reset, RO/EN \310\231i Toate benzile revin la m\304\203rirea ferestrei). \303\216n bara de jos, sec\310\233iunea instan\310\233\304\203 / masking \303\256\310\231i p\304\203streaz\304\203 locul c\303\242t se poate: c\303\242nd se \303\256ngusteaz\304\203, trece \303\256n spa\310\233iul liber, pierde prefixul \"Split EQ - \", apoi dispare Toate benzile, iar la urm\304\203 textul se scurteaz\304\203. Butonul de dimensiune ofer\304\203 presetarile Mini / Mediu / Mare / Ecran complet, calculate din ecranul pe care se afl\304\203 fereastra. Scalarea interfe\310\233ei (meniul butonului de dimensiune): Auto (din \303\256n\304\203l\310\233imea util\304\203 a ecranului: 100 % sub 1600 px, 125 % sub 2000, 150 % sub 2600, 200 % peste) sau \303\256ntre 100 \310\231i 200 %. Scaleaz\304\203 butoanele, textul, inspectorul \310\231i barele; graficul ocup\304\203 restul, iar presetarile de dimensiune se \303\256nmul\310\233esc cu scala. Umplerile benzilor sunt perdele de sticl\304\203 transparente: cele mai intense l\304\203ng\304\203 curb\304\203, estomp\303\242ndu-se spre exterior."));
            body.add("", tr("Display range", "Plaja afi\310\231ajului"), tr("The yellow selector at the top of the dB scale (Auto, 3, 6, 12, 30 dB) sets the gain axis of the display. The grey scale on the right (0 to -120 dB) is the analyzer level and is shared with the level meters, whose peak value sits above the bars; the orange scale is the band gain. The scale grows to the next step only when a gain passes the current one by about 8 % (3 dB -> at +3.2 dB) and returns when it is back at that step (+3.0 dB), for positive and negative gains alike; the 'Auto-Adjust Display Range' item in the range menu turns the growth off for the fixed ranges. The range selector takes the place of the top gain label, on the same row as the 0 dB of the grey scale and the +R line; the -R line sits a fixed distance above the bottom (where the inspector lives), so a taller window only gives the graph more room. The level meters start at 0 dB and run down to the bottom of the graph (about -129 dB).",
                "Selectorul galben (f\304\203r\304\203 s\304\203geat\304\203) din capul scalei dB (Auto, 3, 6, 12, 30 dB) seteaz\304\203 axa de c\303\242\310\231tig. Scala gri din dreapta (0 la -120 dB) e nivelul analizorului \310\231i e comun cu metrele, a c\304\203ror valoare de v\303\242rf st\304\203 deasupra barelor; cea portocalie e c\303\242\310\231tigul benzilor. Scala trece la treapta urm\304\203toare doar c\303\242nd un c\303\242\310\231tig dep\304\203\310\231e\310\231te treapta curent\304\203 cu aproximativ 8 % (3 dB -> la +3,2 dB) \310\231i revine c\303\242nd ajunge \303\256napoi la acea treapt\304\203 (+3,0 dB), la fel pentru c\303\242\310\231tiguri pozitive \310\231i negative; op\310\233iunea 'Ajustare automat\304\203 a scalei' din meniul de plaj\304\203 opre\310\231te cre\310\231terea la plajele fixe. Selectorul de plaj\304\203 ia locul etichetei de c\303\242\310\231tig de sus, pe acela\310\231i r\303\242nd cu 0 dB al scalei gri \310\231i cu linia +R; linia -R st\304\203 la o distan\310\233\304\203 fix\304\203 deasupra marginii de jos (unde e inspectorul), deci o fereastr\304\203 mai \303\256nalt\304\203 d\304\203 mai mult loc doar graficului. Metrele pornesc de la 0 dB \310\231i coboar\304\203 p\303\242n\304\203 jos, la marginea graficului (aproximativ -129 dB)."));
            body.add("", tr("Rendering: CPU | GPU", "Randare: CPU | GPU"), tr("The CPU | GPU switch above the display shows and sets how the analyzer is drawn; the lit side is the one in use. GPU (OpenGL) uses the least CPU. CPU is the safest option next to other plug-ins with their own graphics. If the driver fails, the plug-in falls back to CPU automatically.",
                "Comutatorul CPU | GPU de deasupra afi\310\231ajului arat\304\203 \310\231i seteaz\304\203 cum e desenat analizorul; partea aprins\304\203 e cea \303\256n uz. GPU (OpenGL) consum\304\203 cel mai pu\310\233in CPU. CPU e varianta cea mai sigur\304\203 al\303\242turi de alte plug-in-uri cu grafic\304\203 proprie. Dac\304\203 driverul e\310\231ueaz\304\203, plug-in-ul trece automat pe CPU."));
            body.add("", tr("Themes", "Teme"), tr("The gear button in the top right opens a menu with the Theme (Pro Studio, Marble & Obsidian, Graphite, Studio Noir, a softened Daylight and three Neon themes (Cyan, Magenta, Lime)) and the Language (English / Romanian). All themes keep high text contrast so the curves and values stay easy to read.",
                "Butonul cu ro\310\233i din\310\233at\304\203 din dreapta-sus deschide un meniu cu Tema (Pro Studio, Marble & Obsidian, Graphite, Studio Noir, un Daylight mai bl\303\242nd \310\231i trei teme Neon (Cyan, Magenta, Lime)) \310\231i Limba (English / Rom\303\242n\304\203). Toate temele p\304\203streaz\304\203 un contrast ridicat al textului, ca s\304\203 r\304\203m\303\242n\304\203 u\310\231or de citit curbele \310\231i valorile."));
            body.add("", tr("Performance", "Performan\310\233\304\203"), tr("The graph is drawn with cached layers (background, grid and labels are redrawn only when the size, theme, range or zoom changes), the spectrum uses fewer points per curve (peaks are kept) and, without keyboard focus (while the DAW or another plug-in has it), the display is refreshed less often. With CPU rendering the display refreshes at up to 30 fps while you hover or edit (60 fps only while you drag), at about 20 fps when only the spectrum or the live gain reduction moves, and at about 10 fps without focus, so a busy host stays responsive; with GPU rendering nothing changes. Live gain reduction on the nodes follows the same rates. 'Reduced animations' in the gear menu turns the live gain-reduction animation (node arcs, dynamic ribbons) and the cursor glow off and makes the spectrum coarser, for very heavy projects. The About tab shows how long each part of the audio and of the display takes.",
                "Graficul folose\310\231te straturi \303\256n cache (fundalul, grila \310\231i etichetele se redeseneaz\304\203 doar la schimbarea m\304\203rimii, temei, plajei sau zoom-ului), spectrul folose\310\231te mai pu\310\233ine puncte pe curb\304\203 (v\303\242rfurile r\304\203m\303\242n) \310\231i, f\304\203r\304\203 focus de tastatur\304\203 (c\303\242nd \310\231l are DAW-ul sau alt plugin), afi\310\231ajul se actualizeaz\304\203 mai rar. Cu randare pe CPU afi\310\231ajul se actualizeaz\304\203 p\303\242n\304\203 la 30 fps c\303\242nd treci cu cursorul sau editezi (60 fps doar c\303\242nd tragi), ~20 fps c\303\242nd se mi\310\231c\304\203 doar spectrul sau gain reduction live \310\231i ~10 fps f\304\203r\304\203 focus, ca gazda s\304\203 r\304\203m\303\242n\304\203 fluid\304\203; cu randare pe GPU nu se schimb\304\203 nimic. Gain reduction live de pe noduri urmeaz\304\203 acelea\310\231i rate. 'Anima\310\233ii reduse' din meniul cu ro\310\233i din\310\233at\304\203 opre\310\231te anima\310\233ia live de gain reduction (arcurile de pe noduri, panglicile dinamice) \310\231i str\304\203lucirea din jurul cursorului \310\231i face spectrul mai grosier, pentru proiecte foarte grele. Tabul Despre arat\304\203 c\303\242t dureaz\304\203 fiecare parte a audio-ului \310\231i a afi\310\231ajului."));
            body.add("", tr("Presets", "Preseturi"), tr("Click the preset name for a menu with one submenu per category (Vocals, Drums, ...), then User and Browse / Search. The preset browser has two columns: categories on the left (Default, User Presets, then the factory categories) and the presets of the selected category on the right, without the category name repeated. Typing in Search looks through all categories at once. 'Save user preset' stores your own settings; the arrows next to the name step through the factory list. The Templates category holds Flat 5 / 6 / 7: 5, 6 or 7 flat (0 dB) bands already on the graph, Low Shelf first, High Shelf last and Bells between, as a starting point. At the bottom of the preset menu, Save overwrites the active user preset and Save as... asks for a name. Your own presets can be deleted (with a confirmation) from User > Delete... or by right-clicking them in the browser; factory presets can never be deleted.",
                "Click pe numele presetului deschide un meniu cu c\303\242te un submeniu pe categorie (Vocals, Drums, ...), apoi User \310\231i R\304\203sfoie\310\231te / Caut\304\203. Browserul de preseturi are dou\304\203 coloane: categoriile \303\256n st\303\242nga (Default, User Presets, apoi categoriile din fabric\304\203) \310\231i presetele categoriei selectate \303\256n dreapta, f\304\203r\304\203 numele categoriei repetat. C\304\203utarea ia \303\256n calcul toate categoriile deodat\304\203. 'Salveaz\304\203 preset' p\304\203streaz\304\203 set\304\203rile tale; s\304\203ge\310\233ile de l\303\242ng\304\203 nume parcurg lista din fabric\304\203. Categoria Templates con\310\233ine Flat 5 / 6 / 7: 5, 6 sau 7 benzi plate (0 dB) deja pe grafic, Low Shelf la \303\256nceput, High Shelf la sf\303\242r\310\231it \310\231i Bell-uri la mijloc, ca punct de plecare. La baza meniului de preseturi, Salveaz\304\203 suprascrie presetul t\304\203u activ, iar Salveaz\304\203 ca... cere un nume. Presetele tale pot fi \310\231terse (cu confirmare) din User > \310\230terge... sau cu click dreapta pe ele \303\256n browser; presetele din f\303\242brica nu pot fi \310\231terse niciodat\304\203."));
        } else if (t == 1) {
            body.add(tr("MIX - HOW TO WORK", "MIX - CUM LUCREZI"), {}, {}, true);
            body.add("", tr("1. Listen, then cut", "1. Ascult\304\203, apoi taie"), tr("Start with the analyzer on Post (thin white line = Pre) and find what sticks out. Cut before you boost: a narrow Tonal Bell (Q 3-8) with -2 to -4 dB on a resonance, a broad one (Q 0.7-1.5) for mud around 200-400 Hz. Use the Transient stream for problems tied to attacks (clicks, pick noise, harsh consonants) and the Tonal stream for body, boom and ringing.",
                "\303\216ncepe cu analizorul pe Post (linia alb\304\203 sub\310\233ire = Pre) \310\231i vezi ce iese \303\256n fa\310\233\304\203. Taie \303\256nainte s\304\203 amplifici: un Bell \303\256ngust pe Tonal (Q 3-8) cu -2 p\303\242n\304\203 la -4 dB pe o rezonan\310\233\304\203, unul larg (Q 0,7-1,5) pentru noroiul din jur de 200-400 Hz. Folose\310\231te fluxul Transient pentru probleme legate de atac (clicuri, zgomot de pan\304\203, consoane aspre) \310\231i fluxul Tonal pentru corp, bubuit \310\231i ringing."));
            body.add("", tr("2. Typical starting points", "2. Puncte de plecare tipice"), tr("Vocal: Low Cut 80-100 Hz, Tonal cut at 250-400 Hz, Transient shelf +1 to +2 dB above 6 kHz for presence, a dynamic Tonal cut at 3-5 kHz for harshness. Drums: Transient +2 to +4 dB at 3-5 kHz for snap, Tonal cut at 300-500 Hz against box. Kick: Transient lift at 2-4 kHz for the click, Tonal Low Shelf for weight. Bass: keep it Tonal-focused, carve the kick's fundamental, High Cut above 5-8 kHz.",
                "Voce: Low Cut 80-100 Hz, t\304\203iere Tonal la 250-400 Hz, shelf Transient +1 p\303\242n\304\203 la +2 dB peste 6 kHz pentru prezen\310\233\304\203, t\304\203iere dinamic\304\203 Tonal la 3-5 kHz pentru asprime. Tobe: Transient +2 p\303\242n\304\203 la +4 dB la 3-5 kHz pentru snap, t\304\203iere Tonal la 300-500 Hz contra efectului de cutie. Kick: ridicare Transient la 2-4 kHz pentru click, Low Shelf Tonal pentru greutate. Bas: lucreaz\304\203 mai ales pe Tonal, f\304\203 loc fundamentalei kick-ului, High Cut peste 5-8 kHz."));
            body.add("", tr("3. Fix masking between tracks", "3. Rezolv\304\203 masking-ul \303\256ntre piste"), tr("Open Masking, pick the other instance and watch where the red zones appear on the display (the brackets under the graph name the most masked ranges, up to three): cut the less important track there. Smart Analyze with 'All tracks' proposes a plan that also unmasks the other Split EQ instances; lower Strength if it sounds too forceful, and use Undo to compare.",
                "Deschide Masking, alege instan\310\233a cealalt\304\203 \310\231i urm\304\203re\310\231te unde apar zonele ro\310\231ii pe afi\310\231aj (parantezele de sub grafic indic\304\203 cele mai mascate intervale, maximum trei): taie \303\256n acele zone pista mai pu\310\233in important\304\203. Smart Analyze cu 'Toate pistele' propune un plan care demaschez\304\203 \310\231i celelalte instan\310\233e Split EQ; scade Intensitatea dac\304\203 sun\304\203 prea for\310\233at \310\231i folose\310\231te Anuleaz\304\203 pentru compara\310\233ii."));
            body.add("", tr("4. Judge honestly", "4. Judec\304\203 corect"), tr("Compare with Tracking Bypass (level-matched, so louder never fools you) and use Delta to hear only what the EQ changes. Keep the output gain so that bypass and processed sound equally loud before deciding.",
                "Compar\304\203 cu Tracking Bypass (cu egalizare de volum, ca mai tare s\304\203 nu te p\304\203c\304\203leasc\304\203) \310\231i folose\310\231te Delta ca s\304\203 auzi doar ce schimb\304\203 EQ-ul. \310\232ine c\303\242\310\231tigul de ie\310\231ire astfel \303\256nc\303\242t bypass-ul \310\231i semnalul procesat s\304\203 sune la fel de tare \303\256nainte s\304\203 decizi."));
            body.add(tr("MASTERING - HOW TO WORK", "MASTERING - CUM LUCREZI"), {}, {}, true);
            body.add("", tr("1. Small, broad moves", "1. Mi\310\231c\304\203ri mici \310\231i largi"), tr("Work with +/-0.5 to 1.5 dB and low Q (0.4-1.0). Use the 3 dB or 6 dB display range so small gains are easy to see. Use Linear latency mode when the phase of the whole mix matters and the latency does not (offline bounce, mastering chain); use Zero latency while tracking or monitoring live.",
                "Lucreaz\304\203 cu +/-0,5 p\303\242n\304\203 la 1,5 dB \310\231i Q mic (0,4-1,0). Folose\310\231te plaja de afi\310\231aj de 3 dB sau 6 dB ca s\304\203 vezi u\310\231or c\303\242\310\231tigurile mici. Folose\310\231te modul de laten\310\233\304\203 Linear c\303\242nd conteaz\304\203 faza \303\256ntregului mix, iar laten\310\233a nu deranjeaz\304\203 (bounce offline, lan\310\233 de mastering); folose\310\231te Zero latency c\303\242nd \303\256nregistrezi sau monitorizezi live."));
            body.add("", tr("2. Dynamic tone control", "2. Control dinamic al tonului"), tr("Instead of a static cut for harshness at 2-5 kHz, put a Tonal band in Compress mode with a 1-3 dB range: it only acts when that region jumps out. The Dynamic Ribbon on the display shows exactly how much the band is moving at that moment.",
                "\303\216n loc de o t\304\203iere static\304\203 pentru asprimea de la 2-5 kHz, pune o band\304\203 Tonal \303\256n modul Compress cu un range de 1-3 dB: ac\310\233ioneaz\304\203 doar c\303\242nd zona respectiv\304\203 iese \303\256n fa\310\233\304\203. Dynamic Ribbon de pe afi\310\231aj arat\304\203 exact c\303\242t se mi\310\231c\304\203 banda \303\256n acel moment."));
            body.add("", tr("3. Punch versus sustain", "3. Punch contra sustain"), tr("Global Dynamics shapes the whole mix: a little Transient expansion adds punch and definition without raising the level, a little Tonal compression glues the body. Make small changes, then A/B with Tracking Bypass.",
                "Global Dynamics modeleaz\304\203 \303\256ntregul mix: pu\310\233in\304\203 expandare pe Transient adaug\304\203 punch \310\231i defini\310\233ie f\304\203r\304\203 s\304\203 ridice nivelul, pu\310\233in\304\203 compresie pe Tonal lipe\310\231te corpul. F\304\203 schimb\304\203ri mici, apoi compar\304\203 A/B cu Tracking Bypass."));
            body.add("", tr("4. Lows and width", "4. Joase \310\231i l\304\203\310\233ime"), tr("Use the stereo placement of a band to keep the low end centered (narrow the bands under ~120 Hz) and open the highs gently. High Cut is analog-matched, so a cut at 10-16 kHz keeps its slope all the way to 20 kHz instead of bending at the top.",
                "Folose\310\231te plasarea stereo a unei benzi ca s\304\203 p\304\203strezi joasele \303\256n centru (\303\256ngusteaz\304\203 benzile sub ~120 Hz) \310\231i deschide u\310\231or \303\256naltele. High Cut e potrivit analog, deci o t\304\203iere la 10-16 kHz \303\256\310\231i p\304\203streaz\304\203 panta p\303\242n\304\203 la 20 kHz, f\304\203r\304\203 s\304\203 se \303\256ndoaie \303\256n cap\304\203t."));
            body.add(tr("USE CASES", "CAZURI DE UTILIZARE"), {}, {}, true);
            juce::String last;
            for (auto& u : useCases()) {
                const juce::String grp(u.group);
                if (grp != last) { last = grp; body.add(grp == "mix" ? tr("MIX", "MIX") : grp == "master" ? tr("MASTERING", "MASTERING") : grp == "sound" ? tr("SOUND DESIGN & DIALOGUE", "SOUND DESIGN & DIALOG") : tr("WORKFLOW", "WORKFLOW"), {}, {}, true); }
                body.add("", juce::String::fromUTF8(prefs().ro ? u.titleRo : u.titleEn), juce::String::fromUTF8(prefs().ro ? u.descRo : u.descEn));
            }
        } else if (t == 2) {
            struct K { const char* k; const char* en; const char* ro; };
            static const K ks[] = { { "Ctrl/Cmd+Z", "Undo", "Anuleaz\304\203" }, { "Ctrl/Cmd+Y", "Redo", "Reface" }, { "Del", "Remove selected band", "\310\230terge banda selectat\304\203" }, { "Ctrl/Cmd+C / V", "Copy / paste band(s)", "Copiaz\304\203 / lipe\310\231te band\304\203" },
                { "Shift/Cmd-click", "Multi-select bands", "Selectare multipl\304\203" }, { "Double-click", "Add band / type a value on a knob", "Adaug\304\203 band\304\203 / scrie o valoare pe knob" }, { "Ctrl + right-click", "Reset a control to its default", "Reseteaz\304\203 controlul la valoarea implicit\304\203" }, { "Scroll", "Q of the band / zoom on the axis", "Q / zoom pe ax\304\203" }, { "Space", "Demo signal (preview only)", "Semnal demo (doar preview)" },
                { "Esc", "Leave Spectrum Grab / EQ Sketch", "Ie\310\231i din Spectrum Grab / EQ Sketch" }, { "Alt-click on a node", "Bypass that band", "Ocole\310\231te banda" }, { "Hold still (lower half)", "Spectrum Grab", "Spectrum Grab" },
                { "Ctrl/Cmd + wheel (Help)", "Make the Help text smaller / larger", "Mic\310\231oreaz\304\203 / m\304\203re\310\231te textul din Help" } };
            for (auto& k : ks) body.add("", k.k, juce::String::fromUTF8(prefs().ro ? k.ro : k.en));
        } else {
            body.add("", "Fidiu Split EQ", tr("Version 2.0.4  -  by Fidiu Audio.", "Versiunea 2.0.4  -  de Fidiu Audio.") + juce::String("  |  Build ") + juce::String(__DATE__) + " " + juce::String(__TIME__) + " UTC");
            body.add("", tr("Presets", "Preseturi"), juce::String((int) fidiu::getFactoryPresets().size()) + tr(" factory presets (including Templates Flat 5 / 6 / 7) plus your own user presets.", " preseturi din f\303\242brica (inclusiv Templates Flat 5 / 6 / 7) \310\231i preseturile tale.") );
            body.add("", tr("Format", "Format"), tr("VST3, 24 bands, each with a Transient and a Tonal stream.", "VST3, 24 de benzi, fiecare cu flux Transient \310\231i Tonal."));
            if (procPtr != nullptr && diag) {   // diagnostics stay hidden until Shift + click on the version line
                const auto& u = procPtr->profUs; const int nb = procPtr->profBlock.load();
                auto f = [&](int k) { return juce::String(u[(size_t) k].load(), 0) + " us"; };
                const double budget = nb > 0 ? 1.0e6 * nb / juce::jmax(1.0, procPtr->getSampleRate()) : 0.0;
                body.add("", tr("CPU (diagnostics)", "CPU (diagnostic)"),
                    tr("Audio time per block (smoothed), measured while this tab is open.\nTotal ", "Timp audio pe bloc (mediat), m\304\203surat c\303\242t timp tabul e deschis.\nTotal ") + f(0) + "  (peak " + f(6) + ",  " + tr("budget ", "buget ") + juce::String(budget, 0) + " us,  " + juce::String(nb) + " smp)"
                    + "\nBlock setup (once per block): " + f(7) + "\nSplit + analyze (per sample): " + f(1) + "\nGlobal Dynamics: " + f(2) + "\nBands: " + f(3) + "\nLinear Phase: " + f(4) + "\nMix / output / analyzer feed: " + f(5));
                {
                    const auto* st = fidiu::ui::pp::stats();
                    const char* nm[] = { "Root paint (bar, logo, background)", "Graph paint (total)", "Band panel paint", "Meters paint", "Graph tick (data, curves)", "UI timer (all, incl. tick)",
                        "   graph: background + grid (cached)", "   graph: cursor read-out + glow", "   graph: spectrum fills", "   graph: curves + ribbons", "   graph: nodes", "   graph: pre-spectrum fills", "      curves: band fills (curtain)", "      curves: main curve + forks", "      curves: dynamic ribbons" };
                    juce::String t = tr("Message-thread jobs of this editor (while this tab is open). avg / peak ms, count per second, busy ms per second.", "Lucr\304\203ri pe thread-ul principal ale acestui editor (c\303\242t timp tabul e deschis). medie / peak ms, apeluri pe secund\304\203, ms ocupate pe secund\304\203.");
                    t << "\nState: " << (fidiu::ui::pp::stGpu() ? "GPU" : "CPU") << ",  " << (fidiu::ui::pp::stFocus() ? "focus: yes" : "focus: NO") << ",  repaint every " << fidiu::ui::pp::stEvery() << " timer ticks";
                    t << "\nUI timer gap (last second): avg " << juce::String(fidiu::ui::pp::gap().shownAvg, 1) << " ms,  max " << juce::String(fidiu::ui::pp::gap().shownMax, 0) << " ms  (60 Hz = 16.7 ms)";
                    double busy = 0.0;
                    for (int k = 0; k < fidiu::ui::pp::kCount; ++k) {
                        t << "\n" << nm[k] << ": " << juce::String(st[k].ema, 1) << " / " << juce::String(st[k].peak, 1) << " ms,  " << st[k].fps << "/s,  " << juce::String(st[k].busyMs, 0) << " ms/s";
                        if (k != 4 && k < 6) busy += st[k].busyMs;   // the tick runs inside the timer; the graph sections are parts of the graph paint
                    }
                    t << "\nTotal (paints + timer): " << juce::String(busy, 0) << " ms/s  (" << juce::String(busy / 10.0, 0) << " % of the UI thread)";
                    body.add("", tr("UI (diagnostics)", "Interfa\310\233\304\203 (diagnostic)"), t);
                }
            }
        }
        body.layoutFor(view.getMaximumVisibleWidth() > 0 ? view.getMaximumVisibleWidth() : kW - 28);
        repaint();
    }
    void resized() override { tabs.setBounds(14, 14, getWidth() - 28, 26); view.setBounds(10, 50, getWidth() - 20, getHeight() - 60); body.layoutFor(view.getMaximumVisibleWidth()); }
    ~HelpPop() override { setProf(false); stopTimer(); }
private:
    FidiuSplitEQAudioProcessor* procPtr = nullptr; bool diag = false;
    void setProf(bool on) {
        if (procPtr == nullptr) return;
        procPtr->profOn.store(on); fidiu::ui::pp::on() = on; if (on) fidiu::ui::pp::reset();
        if (on) startTimerHz(3); else stopTimer();
    }
    void timerCallback() override { if (tabs.getSelected() == 3) { const int y = view.getViewPositionY(); rebuild(); view.setViewPosition(0, y); } }
    struct Body : juce::Component {
        struct It { juce::String tag, title, desc; bool header = false; juce::TextLayout tl; float y = 0, h = 0; };
        std::vector<It> items; int W = 100; std::function<void(float)> onZoom; std::function<void()> onSecret;
        void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isShiftDown() && onSecret && ! items.empty() && (float) e.y <= items[0].y + items[0].h + 4.0f) onSecret(); }
        static float& textScale() { static float v = 1.0f; return v; }   // Ctrl + wheel in Help: kept while the plug-in stays loaded
        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& d) override {
            if ((e.mods.isCtrlDown() || e.mods.isCommandDown()) && onZoom) { if (d.deltaY != 0.0f) onZoom(d.deltaY > 0.0f ? 1.0f : -1.0f); return; }
            juce::Component::mouseWheelMove(e, d);
        }
        void add(const juce::String& tag, const juce::String& title, const juce::String& desc, bool header = false) { items.push_back({ tag, title, desc, header, {}, 0, 0 }); }
        void layoutFor(int w) {
            W = juce::jmax(100, w); float y = 4;
            for (auto& it : items) {
                const float sc = textScale();
                if (it.header) { it.y = y + 8; it.h = 20.0f * sc; y += 12.0f + 20.0f * sc; continue; }
                juce::AttributedString a; a.setWordWrap(juce::AttributedString::byWord);
                a.append(it.title + "\n", uiBold(15.0f * sc), pal().text); a.append(it.desc, ui(14.0f * sc), pal().text2);
                it.tl.createLayout(a, (float) W - 28.0f); it.y = y; it.h = it.tl.getHeight() + 14; y += it.h + 6;
            }
            setSize(W, (int) y + 8);
        }
        void paint(juce::Graphics& g) override {
            for (auto& it : items) {
                if (it.header) { g.setColour(pal().amber); g.setFont(uiBold(11.5f * textScale())); g.drawText(it.tag, 8, (int) it.y, W - 16, (int) (18.0f * textScale()), juce::Justification::centredLeft); continue; }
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
// Delete a USER preset after a confirmation (factory presets are never deletable). done() runs after the file was removed.
inline void confirmDeleteUserPreset(FidiuSplitEQAudioProcessor& proc, juce::File f, juce::LookAndFeel& lf, std::function<void()> done) {
    auto* aw = new juce::AlertWindow(tr("Delete preset", "\310\230terge preset"), tr("Delete the preset \"", "\310\230tergi presetul \"") + f.getFileNameWithoutExtension() + "\"?", juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel(&lf); aw->addButton(tr("Delete", "\310\230terge"), 1, juce::KeyPress(juce::KeyPress::returnKey)); aw->addButton(tr("Cancel", "Renun\310\233\304\203"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    aw->enterModalState(true, juce::ModalCallbackFunction::create([&proc, f, done, aw](int r) { if (r == 1) { proc.deleteUserPreset(f); if (done) done(); } delete aw; }), false);
}

class PresetBrowser : public PopCard, private juce::ListBoxModel, private juce::TextEditor::Listener {
public:
    explicit PresetBrowser(FidiuSplitEQAudioProcessor& p) : proc(p) {
        bgAlpha = 0xF5;   // 96 % (#121317)
        search.setTextToShowWhenEmpty(tr("Search presets...", "Caut\304\203 preseturi..."), pal().text3); search.addListener(this);
        search.setColour(juce::TextEditor::backgroundColourId, juce::Colours::black.withAlpha(0.3f)); search.setColour(juce::TextEditor::textColourId, pal().text); search.setColour(juce::TextEditor::outlineColourId, pal().line2);
        search.setFont(ui(14.0f)); addAndMakeVisible(search);
        catModel.owner = this; cats.setModel(&catModel); cats.setRowHeight(30);   // owner FIRST: setModel() calls getNumRows() immediately (null owner = host crash, read of 0xB74)
        addAndMakeVisible(cats);   // (this call used to sit inside the comment above, so the category list was never shown)
        list.setModel(this); list.setRowHeight(30); addAndMakeVisible(list);
        for (auto* l : { &cats, &list }) { l->setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); l->setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack); }
        save.setButtonText(tr("Save user preset", "Salveaz\304\203 preset")); save.accent(pal().amber); addAndMakeVisible(save);
        save.onClick = [this] {
            auto* aw = new juce::AlertWindow(tr("Save preset", "Salveaz\304\203 preset"), tr("Preset name", "Nume preset"), juce::MessageBoxIconType::NoIcon);
            aw->setLookAndFeel(&getLookAndFeel()); aw->addTextEditor("n", proc.getActivePresetDisplayName()); aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); aw->addButton(tr("Cancel", "Renun\310\233\304\203"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([sp = juce::Component::SafePointer<PresetBrowser>(this), &pr = proc, aw](int r) { if (r == 1) { pr.saveUserPreset(aw->getTextEditorContents("n")); if (sp) sp->rebuild(); } delete aw; }), false); };
        rebuild();
    }
    static constexpr int kW = 520, kH = 460;
    std::function<void()> onPicked;
    void rebuild() {
        // Every factory preset is parsed from its name "Category - Item"; a name without the separator ("Default", "Fidiu Reference Split") goes to "Default". Nothing is dropped.
        const auto& fp = fidiu::getFactoryPresets(); fCat.assign(fp.size(), {}); fItem.assign(fp.size(), {});
        cn.clear(); cn.add("Default"); cn.add(tr("User Presets", "Preseturi utilizator"));
        for (size_t i = 0; i < fp.size(); ++i) {
            const juce::String n(fp[i].name); const int k = n.indexOf(" - ");
            if (k > 0 && n.substring(0, k).trim().isNotEmpty()) { fCat[i] = n.substring(0, k).trim(); fItem[i] = n.substring(k + 3).trim(); } else { fCat[i] = "Default"; fItem[i] = n; }
            if (fItem[i].isEmpty()) fItem[i] = n;
            if (!cn.contains(fCat[i])) cn.add(fCat[i]);
        }
        if (!catInit) {   // first category = that of the active preset, otherwise the first one that has presets
            catInit = true; const int cur = proc.getCurrentFactoryPreset(); catIdx = 0;
            if (cur >= 0 && (size_t) cur < fCat.size()) { const int k = cn.indexOf(fCat[(size_t) cur]); if (k >= 0) catIdx = k; }
        }
        catIdx = juce::jlimit(0, cn.size() - 1, catIdx);
        filter();
        if (rows.empty() && catIdx != 1) { for (int c = 0; c < cn.size() && rows.empty(); ++c) { if (c == 1) continue; catIdx = c; filter(); } }   // never show an empty list
        cats.updateContent(); list.updateContent(); cats.selectRow(catIdx); cats.scrollToEnsureRowIsOnscreen(catIdx); list.scrollToEnsureRowIsOnscreen(0); repaint();
    }
    void resized() override {
        search.setBounds(14, 14, juce::jmax(40, getWidth() - 28), 28);
        const int colH = juce::jmax(40, getHeight() - 100), inner = juce::jmax(120, getWidth() - 20), leftW = juce::jmax(60, juce::roundToInt((float) inner * 0.38f)), gap = 6;   // categories ~38 %, presets ~62 %
        cats.setBounds(10, 50, leftW, colH); list.setBounds(10 + leftW + gap, 50, juce::jmax(60, inner - leftW - gap), colH);
        save.setBounds(14, getHeight() - 42, getWidth() - 28, 30);
    }
private:
    FidiuSplitEQAudioProcessor& proc; juce::TextEditor search; juce::ListBox cats, list; FButton save{ "", FButton::Flat };
    juce::StringArray cn; int catIdx = 0; bool catInit = false; std::vector<juce::String> fCat, fItem; /* parsed category / item of each factory preset */ struct Row { juce::String name; int factory = -1; juce::File file; juce::String display; }; std::vector<Row> rows;
    struct CatModel : juce::ListBoxModel {
        PresetBrowser* owner = nullptr; int getNumRows() override { return owner != nullptr ? owner->cn.size() : 0; }
        void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool sel) override { if (sel) { g.setColour(pal().amber.withAlpha(0.14f)); g.fillRoundedRectangle(2, 1, (float) w - 4, (float) h - 2, 6.0f); } const bool srch = owner->search.getText().trim().isNotEmpty(); g.setColour(srch ? pal().text3 : (sel ? pal().amber : pal().text2)); g.setFont(uiSemi(14.0f)); g.drawText(owner->cn[r], 10, 0, w - 34, h, juce::Justification::centredLeft, true); g.drawText(">", w - 24, 0, 16, h, juce::Justification::centredRight); }
        void selectedRowsChanged(int r) override { if (owner != nullptr && r >= 0 && r != owner->catIdx) { owner->search.clear(); owner->catIdx = r; owner->filter(); owner->list.updateContent(); owner->list.repaint(); } }
    } catModel;
    // Names look like "Category - Item": the item part is shown without the repeated category prefix. With text in Search, all categories are searched.
    static juce::String itemOf(const juce::String& full, const juce::String& category) {
        const auto pre = category + " - "; if (category.isNotEmpty() && full.startsWith(pre)) return full.substring(pre.length());
        const int k = full.indexOf(" - "); return k > 0 ? full.substring(k + 3) : full;
    }
    void filter() {
        rows.clear(); const auto q = search.getText().trim().toLowerCase(); const auto& fp = fidiu::getFactoryPresets();
        auto addUser = [&](bool searching) { for (auto& f : proc.getUserPresetFiles()) { const auto n = f.getFileNameWithoutExtension(); if (!searching || n.toLowerCase().contains(q)) rows.push_back({ n, -1, f, searching ? tr("User Presets", "Preseturi utilizator") + " - " + n : n }); } };
        if (q.isNotEmpty()) {   // search: all categories at once
            for (size_t i = 0; i < fp.size(); ++i) { const juce::String n(fp[i].name); if (n.toLowerCase().contains(q)) rows.push_back({ n, (int) i, {}, n }); }
            addUser(true); return;
        }
        if (catIdx == 1) { addUser(false); return; }
        for (size_t i = 0; i < fp.size() && i < fCat.size(); ++i) if (fCat[i] == cn[catIdx]) rows.push_back({ juce::String(fp[i].name), (int) i, {}, fItem[i] });
    }
    void textEditorTextChanged(juce::TextEditor&) override { filter(); list.updateContent(); list.repaint(); cats.repaint(); }
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem(int r, juce::Graphics& g, int w, int h, bool sel) override {
        if (r < 0 || r >= (int) rows.size()) return; const bool cur = rows[(size_t) r].factory >= 0 && rows[(size_t) r].factory == proc.getCurrentFactoryPreset();
        if (sel || cur) { g.setColour(pal().sky.withAlpha(sel ? 0.18f : 0.10f)); g.fillRoundedRectangle(2, 1, (float) w - 4, (float) h - 2, 6.0f); }
        g.setColour(cur ? pal().sky : pal().text); g.setFont(ui(14.0f)); g.drawText(rows[(size_t) r].display, 10, 0, w - 14, h, juce::Justification::centredLeft, true);
    }
    void listBoxItemClicked(int r, const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) {   // right-click: user presets offer Delete (factory presets are never touched, and a right-click never loads anything)
            if (r < 0 || r >= (int) rows.size() || rows[(size_t) r].factory >= 0) return;
            const juce::File f = rows[(size_t) r].file; juce::PopupMenu m;
            m.addItem(tr("Delete", "\310\230terge"), true, false, [sp = juce::Component::SafePointer<PresetBrowser>(this), f] { if (sp == nullptr) return;
                confirmDeleteUserPreset(sp->proc, f, sp->getLookAndFeel(), [sp] { if (sp) sp->rebuild(); }); });
            const auto sp = e.getScreenPosition(); fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&list).withTargetScreenArea(juce::Rectangle<int>(sp.x, sp.y, 1, 1)).withMinimumWidth(120)); return; }
        pick(r); }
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
// Theme selector popover - same glass style as the preset browser (#121317 at 96 %, 1 px border, shadow, fade + slide)
class ThemePop : public PopCard {
public:
    ThemePop(int current, std::function<void(int)> pick) : cur(current), onPick(std::move(pick)) { bgAlpha = 0xF5; }
    static constexpr int kW = 230, kRow = 30;
    static int heightFor() { return 16 + kNumThemes * kRow; }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g);
        for (int i = 0; i < kNumThemes; ++i) {
            const auto r = rowRect(i).toFloat(); const bool hv = i == hover;
            if (hv || i == cur) { g.setColour(pal().amber.withAlpha(hv ? 0.16f : 0.09f)); g.fillRoundedRectangle(r, 6.0f); }
            g.setColour(i == cur ? pal().amber : pal().text); g.setFont(uiSemi(12.5f));
            g.drawText(themeName(i), r.withTrimmedLeft(12.0f).withTrimmedRight(30.0f), juce::Justification::centredLeft, true);
            if (i == cur) g.drawText(juce::String::fromUTF8("\342\234\223"), r.withTrimmedRight(10.0f), juce::Justification::centredRight);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override { setHover(rowAt(e.position.toInt())); }
    void mouseExit(const juce::MouseEvent&) override { setHover(-1); }
    void mouseUp(const juce::MouseEvent& e) override { const int i = rowAt(e.position.toInt()); if (i >= 0 && onPick) { auto cb = onPick; cb(i); } }
private:
    int cur = 0, hover = -1; std::function<void(int)> onPick;
    juce::Rectangle<int> rowRect(int i) const { return { 8, 8 + i * kRow, getWidth() - 16, kRow - 2 }; }
    int rowAt(juce::Point<int> p) const { for (int i = 0; i < kNumThemes; ++i) if (rowRect(i).contains(p)) return i; return -1; }
    void setHover(int h) { if (h != hover) { hover = h; repaint(); } }
};

// ------------------------------------------------------------------------------------------------
class InstanceOverlay : public PopCard {
public:
    InstanceOverlay(FidiuSplitEQAudioProcessor& p, ParamSet& pset, std::function<void()> changed) : proc(p), ps(pset), onChanged(std::move(changed)) {
        filter.setTextToShowWhenEmpty(tr("Filter...", "Filtreaz\304\203..."), pal().text3); filter.setFont(ui(12.0f));
        filter.setColour(juce::TextEditor::backgroundColourId, juce::Colours::black.withAlpha(0.3f)); filter.setColour(juce::TextEditor::textColourId, pal().text); filter.setColour(juce::TextEditor::outlineColourId, pal().line2);
        filter.onTextChange = [this] { refresh(); }; addAndMakeVisible(filter); close.setButtonText(juce::String::fromUTF8("\342\234\225")); addAndMakeVisible(close);
    }
    std::function<void()> onClose; static constexpr int kH = 210;
    void refresh() {
        peers = fidiu::InstanceRegistry::getInstance().getPeerInstances(proc.getInstanceId()); const auto q = filter.getText().toLowerCase();
        peers.erase(std::remove_if(peers.begin(), peers.end(), [&](auto& p) { return q.isNotEmpty() && !p.displayName.toLowerCase().contains(q); }), peers.end());
        me.id = proc.getInstanceId(); me.displayName = proc.getInstanceDisplayName(); me.trackColour = fidiu::InstanceRegistry::getInstance().getTrackColourForId(me.id);
        meShown = q.isEmpty() || me.displayName.toLowerCase().contains(q); repaint();
    }
    juce::Rectangle<int> switchRect() const { return { getWidth() - 14 - 28 - 8 - 180 - 14 - 46, 10, 46, 24 }; }
    void resized() override { close.setBounds(getWidth() - 14 - 28, 10, 28, 24); filter.setBounds(getWidth() - 14 - 28 - 8 - 180, 10, 180, 24); close.onClick = [this] { if (onClose) onClose(); }; }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); drawSection(g, tr("Instance list", "Lista de instan\310\233e"), { 14, 12, 180, 18 });
        {   // masking switch: the one place where the partner track is chosen and masking is switched on / off
            const auto& pl = pal(); const bool on = ps.g.maskingOn.getBool(); const auto id = proc.getSelectedMaskingPeerId();
            const auto nm = id ? fidiu::InstanceRegistry::getInstance().getDisplayNameForId(id) : juce::String();
            auto sw = switchRect().toFloat();
            g.setColour(on ? pl.violet.withAlpha(0.9f) : juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(sw, 12.0f);
            if (!on) { g.setColour(pl.line2); g.drawRoundedRectangle(sw.reduced(0.5f), 12.0f, 1.0f); }
            g.setColour(juce::Colours::white); g.fillEllipse(sw.getX() + (on ? 24.0f : 3.0f), sw.getY() + 3, 18, 18);
            g.setColour(on ? pl.violet : pl.text2); g.setFont(uiSemi(12.0f));
            g.drawText(tr("Masking", "Mascare") + (on && nm.isNotEmpty() ? "  vs " + nm : juce::String()), juce::Rectangle<int>(sw.getX() - 270, 10, 262, 24), juce::Justification::centredRight, true);
            g.setColour(pl.text3); g.setFont(ui(10.5f));
            g.drawText(on && nm.isNotEmpty() ? (prefs().ro ? juce::String(juce::CharPointer_UTF8("Zonele ro\310\231ii din grafic arat\304\203 unde ")) + nm + juce::String(juce::CharPointer_UTF8(" mascheaz\304\203 aceast\304\203 pist\304\203.")) : "The red zones on the graph show where " + nm + " masks this track.")
                                             : tr("Pick a track to switch masking on against it.", "Alege o pist\304\203 ca s\304\203 por\310\231ti mascarea fa\310\233\304\203 de ea."), juce::Rectangle<int>(14, getHeight() - 24, getWidth() - 28, 16), juce::Justification::centredLeft);
        }
        g.setColour(pal().green); g.setFont(mono(11.0f)); g.drawText(juce::String((int) peers.size() + 1) + " " + tr("open", "deschise"), juce::Rectangle<int>(150, 12, 90, 18), juce::Justification::centredLeft);
        const int cw = 196, ch = 34; int x = 14, y = 46; const auto sel = proc.getSelectedMaskingPeerId();
        auto drawCard = [&](const fidiu::PeerInstanceInfo& p, bool isMe) {
            auto r = juce::Rectangle<float>((float) x, (float) y, (float) cw - 6, (float) ch - 4); const bool s = !isMe && p.id == sel; const bool on = ps.g.maskingOn.getBool();
            g.setColour(juce::Colours::black.withAlpha(0.25f)); g.fillRoundedRectangle(r, 7.0f);
            if (isMe) { g.setColour(pal().green.withAlpha(0.10f)); g.fillRoundedRectangle(r, 7.0f); }
            else if (s) { g.setColour(pal().violet.withAlpha(on ? 0.14f : 0.07f)); g.fillRoundedRectangle(r, 7.0f); }
            g.setColour(isMe ? pal().green : s ? pal().violet.withAlpha(on ? 1.0f : 0.5f) : pal().line2); g.drawRoundedRectangle(r, 7.0f, (isMe || s) ? 1.5f : 1.0f);
            const auto dot = juce::Rectangle<float>(r.getX() + 10.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
            if (p.trackColour != 0) { g.setColour(juce::Colour(p.trackColour)); g.fillEllipse(dot); } else { g.setColour(pal().text3.withAlpha(0.6f)); g.drawEllipse(dot.reduced(0.5f), 1.0f); }
            g.setColour(pal().text); g.setFont(uiSemi(11.5f)); g.drawText(p.displayName, r.withTrimmedLeft(24).withTrimmedRight(6), juce::Justification::centredLeft, true);
            x += cw; if (x + cw > getWidth()) { x = 14; y += ch; }
        };
        if (meShown) drawCard(me, true);
        for (auto& p : peers) drawCard(p, false);
        if (peers.empty()) { g.setColour(pal().text3); g.setFont(ui(12.0f)); g.drawText(tr("No other Split EQ instance found in this session.", "Nicio alt\304\203 instan\310\233\304\203 Split EQ \303\256n aceast\304\203 sesiune."), juce::Rectangle<int>(14, 60, getWidth() - 28, 24), juce::Justification::centredLeft); }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (switchRect().expanded(4, 2).contains(e.getPosition())) {   // masking on / off (needs a partner: without one the click only asks for a pick)
            if (!ps.g.maskingOn.getBool() && !proc.getSelectedMaskingPeerId()) { repaint(); return; }
            ps.g.maskingOn.toggle(); if (ps.g.maskingOn.getBool()) { prefs().anSC = true; prefs().save(); } if (onChanged) onChanged(); repaint(); return;
        }
        const int cw = 196, ch = 34; int x = 14, y = 46;
        if (meShown) {   // this track's own card: always shown, nothing to pick (a track is not compared with itself)
            if (juce::Rectangle<int>(x, y, cw - 6, ch - 4).contains(e.getPosition())) return;
            x += cw; if (x + cw > getWidth()) { x = 14; y += ch; }
        }
        for (auto& p : peers) {
            if (juce::Rectangle<int>(x, y, cw - 6, ch - 4).contains(e.getPosition())) {
                if (e.mods.isRightButtonDown() || e.getNumberOfClicks() > 1) fidiu::InstanceRegistry::getInstance().openInstanceEditor(p.id);
                else { proc.setSelectedMaskingPeer(p.id, p.displayName); ps.g.maskingOn.commitBool(true); prefs().anSC = true; prefs().save(); if (onChanged) onChanged(); repaint(); }
                return; }
            x += cw; if (x + cw > getWidth()) { x = 14; y += ch; } }
    }
private:
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; std::function<void()> onChanged; juce::TextEditor filter; FButton close{ "", FButton::Icon }; std::vector<fidiu::PeerInstanceInfo> peers; fidiu::PeerInstanceInfo me; bool meShown = true;
};

// ------------------------------------------------------------------------------------------------
// Masking picker: choose which other Split EQ instance in the session this track is compared against.
class MaskPop : public PopCard {
public:
    MaskPop(Ctx c, std::function<void()> changed) : cx(c), onChanged(std::move(changed)) { refresh(); }
    static constexpr int kW = 360;
    int wantedHeight() const { return 12 + 22 + 34 + 10 + std::max(1, (int) peers.size()) * 32 + 40; }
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

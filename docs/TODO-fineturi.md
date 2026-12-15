# Fidiu Split EQ V2.0.4 — listă de fineturi și teste rămase
(salvată 2026-12-08; la momentul asta codul e verificat doar sintactic, fără build MSVC/test în DAW de partea mea)

## 1. Analyzer — fineturi vizuale (doar `SpectrumAnalyzer.h`, constantele sunt în clasă)
- [ ] Verificat în FL: acul de 1 kHz fără „piciorușe" la −100…−120 dB după mutarea porții de scurgere (`kLeakDb` 85; dacă rămân urme → 80).
- [ ] Zgomot roz vs referința: netezire acum `kNoiseSmoothHalf=9`, `kNoiseSmooth=0.95` (prea lin → 7; mai lin → 12).
- [ ] Nivel zgomot la înalte: `kNoiseCompHiDb=-4` (prea sus → −2). Compară la 5k / 10k / 20k.
- [ ] Salt/vârf la marginea dreaptă (20 kHz) pe curba de zgomot — de verificat dacă mai apare.
- [ ] Comparație cu Speed = Slow la ambele (referința era pe Slow în teste; decay `{20,34,70}` dB/s).
- [ ] Opțional: `kBridgeOnHz` / pantă mai abruptă pentru valea dintre armonici fără a lărgi acele.
- [ ] Opțional: Pre/Post EMA mai lung (încetinește atacul de 50 ms).

## 2. Interfață — mici rectificări
- [ ] Revizuit textele de ajutor din bara de sus (ex. „Hold still on the spectrum: Grab") — poziție/lungime la ferestre mici.
- [ ] Panoul Analyzer (Pre/Post/SC, Speed, Tilt, Freeze, Peak hold, Spectrum Grab): aliniere, text trunchiat („Spectru…"), spațiere pe scale mici.
- [ ] Bubble-ul nodului și BandPanel: verificat pe toate cele 24 de benzi, la margini (10 Hz / 20 kHz) și cu Dynamics extins.
- [ ] Meniuri pe GPU: confirmat după fiecare schimbare de randare (CPU↔GPU) și după Resize.
- [ ] Previzualizare bandă (Bell/Notch) pe scale mici (3/6 dB) — zona Notch din ultimele ~10 % din înălțime.
- [ ] Auto-range: comportament la preset-uri cu câștig mare, apoi revenire.

## 3. Funcții netestate încă (de testat în FL)
- [ ] **Analyzer Pre / Post / SC-Ext**: comutare, nivel și culoare corecte pentru fiecare.
- [ ] **Sidechain / „vs Choose track…" / „Open instance"**: rutare în FL, listarea pistelor, comportament când instanța țintă dispare.
- [ ] **Masking**: afișare și comportament cu sursă SC; coerență cu curba Pre/Post.
- [ ] **Freeze** și **Peak hold**: oprirea/reluarea corectă, interacțiunea cu Speed.
- [ ] **Spectrum Grab**: hold ~420 ms, deformarea live, fără activare accidentală lângă meniuri.
- [ ] **Tilt** (reglaj 0…): corespondența cu referință la valori ≠ 4,5 dB/oct.
- [ ] **Transient / Tonal split** cu Linear / Natural / Zero latency: curbe T/N în analyzer.
- [ ] Salvare/încărcare proiect cu analyzer setat (Speed, Tilt, Pre/Post) — se restaurează?
- [ ] Stabilitate: două instanțe + referința, schimbare rată de eșantionare, închidere/deschidere editor repetată.

## 3b. Help (pop-up „Help" din bara de sus) — de actualizat la fiecare schimbare
Pop-up-ul se deschide din `PluginEditor.cpp` (`bHelp` → `showPop(5)` → `HelpPop`); conținutul e în definiția `HelpPop` (regăsește-o cu `grep -rn "struct HelpPop" Source`). Textele sunt bilingve (`tr("EN", "RO")`) — ține ambele limbi la zi.
După fiecare lot de modificări, verifică și actualizează:
- [ ] Analyzer: Pre / Post / SC-Ext, Speed (Slow / Medium / Fast), Tilt, Freeze, Peak hold, „Spectrum Grab".
- [ ] Gesturi pe grafic: dublu-click = adaugă bandă, ține apăsat pe spectru = Grab, scroll = Q, click dreapta = meniu.
- [ ] Masking și sidechain: ce face, cum se alege sursa („vs Choose track…", „Open instance").
- [ ] Randare CPU / GPU și mesajul „GPU active".
- [ ] Moduri de latență (Linear / Natural / Zero) și split-ul Transient / Tonal.
- [ ] Intervalul (Auto / 3 / 6 / 12 / 30 / 36 dB) și previzualizarea benzii.
- [ ] Orice scurtătură sau buton nou adăugat; scoate din Help ce a dispărut.
- [ ] Număr versiune în Help / titlu (V2.0.4) la următoarea versiune.
- [ ] Verificat că textul încape în pop-up pe ambele limbi (fără trunchiere).

## 4. Reguli permanente (de ținut minte)
- Nu se modifică: `PluginEditor.cpp/.h`, `Widgets.h`, `BandPanel.h`, `SpectrumGL.h`, `CMakeLists.txt`, `forceSoftwareRenderer()`, `detachGl()`, `serviceGl()`, `fidiuMenuHost`, meniuri, debounce la Resize.
- Fără schimbări la ID-urile de parametri, cele 24 de benzi, cele 301 preset-uri; DSP neatins fără comandă explicită.
- Fără avertismente noi la C++20/MSVC.
- **Help la zi (regulă permanentă, 2026-12-08):** de fiecare dată când implementez o schimbare care afectează comportamentul, butoanele, gesturile sau setările, actualizez automat și textul din Help (EN + RO) în același lot și menționez în raport ce s-a schimbat în Help. Dacă schimbarea nu afectează Help-ul, nu-l modific. Dacă textul Help se află într-un fișier din lista înghețată, modific doar conținutul textului de Help, nimic altceva din acel fișier, și spun asta explicit în raport.

## Jurnal 2026-12-08 (după-amiază)
- [x] GPU: linia roșie la podea pe toată lățimea (sinus) — `PlotComponent.h`, lambda `add`: strat doar-umplere + straturi doar-contur pe porțiunile deasupra podelei (ca pe CPU). `SpectrumGL.h` neatins. De verificat în FL: sinus pe GPU fără linie jos; pink noise/muzică pe GPU arată ca înainte.
- [x] Analyzer: `kNoiseSmooth` 0.95→0.8, prag ton `dev-8/8` (≥16 dB = ton), fereastră joase `3000/f` (max ±40) pentru adânciturile de ~200 Hz.
- [x] Sinus: flancurile acului ajung acum până la podea (continuare a flancului cu 16 dB/coloană în loc de tăiere la −130), `kLeakSkirtDbPerCol`. GPU: punctele plotate sunt limitate la baseline (nicio umplere sub grafic).
- NOTĂ DEPLOY: modificările GPU sunt în `PlotComponent.h`; dacă pe GitHub se urcă doar `SpectrumAnalyzer.h`, linia de jos pe GPU rămâne. Urcă ambele fișiere (sau tot zip-ul).
- [x] Aspect referința „bule care împing linia în sus": netezire asimetrică (`kNoiseSmoothValley` 0.95 / `kNoiseSmoothPeak` 0.5) + atac afișaj 50→30 ms (`riseI`). Release neschimbat. Dacă vârfurile par prea nervoase: `riseI` înapoi la 40–50.
- [x] Detaliu la joase / joase-medii: fereastră de netezire `1500/f` (min 6 coloane la ≤300 Hz → 9 la ≥800 Hz, max 40) și intensitate 80 % sub 300 Hz. Dacă 200–500 Hz mai are nevoie de detaliu: coboară `6.0f` din `6.0f + 3.0f * fh`; dacă sub 200 Hz e prea zimțat: urcă `1500.0f`.
- [x] Înalte (≥10–16 kHz) pe muzică: agregarea coloanelor multi-bin trece treptat de la RMS pur la 35 % RMS + 65 % maxim (`kAggRmsWeightHi`, `aggRmsWeight`), cu compensarea zgomotului (`aggBias`) ca pink noise să rămână neschimbat. Dacă muzica la HF e prea sus: urcă `kAggRmsWeightHi` (spre 0.6); prea jos: coboară-l (spre 0.2). Dacă pink noise la HF s-a mișcat: ajustează ancorele `ay[]` (5k–20k).
- [x] Joase (<200 Hz): fereastră `700/f` (max 24), intensitate 55 % sub 150 Hz → 80 % la 300 Hz → 100 % de la 800 Hz, ca să se distingă fundamentala unui kick de a unui bas. Mai mult detaliu: coboară `700.0f`; mai rotund: urcă-l.
- [x] Runda 15:09: baza acului (skirt 16→6 dB/coloană, `kLeakSkirtDbPerCol`); joase: bridging blând sub 100 Hz (`kBridgeLoDbPerCol` 1.6 dB/col, dispare spre 300 Hz); atac mai lent la joase (30 ms ≥1 kHz → 70 ms ≤150 Hz, `riseTab`); înalte: `kAggRmsWeightHi` 0.35→0.2 + puțin mai puțină netezire peste 6–12 kHz. Dacă joasele sunt prea „umflate": `kBridgeLoDbPerCol` spre 2.5; prea zimțate: spre 1.0.
- [x] Runda video (4 clipuri, 15:31): măsurat pe cadre — referința are linie de bază mai netedă și vârfuri mai înalte (p95 +2.6 dB vs +1.7 la noi), noi aveam zgomot fin pe tot spectrul (|d2| 0.19 vs 0.14 dB/col pe pink noise); atac referința ~2.1 dB/cadru vs 2.4 la noi, release median referința 0.70 vs 0.88 la noi. Aplicat: netezire în funcție de mărimea abaterii (zgomot fin <2 dB eliminat aproape complet, „bule" ≥5 dB păstrate 65 %; `kNoiseSmoothGrain/Peak/Valley/ValleyBig`), baza acului: `kLeakDb` 85→76. De decis după test: release ceva mai lent (referința ~20 % mai lent) și atac ~15 % mai lent.
- [x] Dinamică (ambele pe Slow, măsurat din clipuri): release Slow 20→18.5 dB/s, atac 30→34 ms (HF) / 74 ms (LF). Diferențele măsurate au fost mici (release ~9 %, atac ~15 %), în marja de eroare a măsurătorii din video.
- 2026-12-08 UI: tab 'Analyzer Pre+Post+SC' (label include SC, latime fixa pt cel mai lung text); fereastra Analyzer se inchide doar cu tabul Analyzer sau tabul instanta din stanga. Help EN+RO actualizat. (PluginEditor.cpp, Popovers2.h editate la cererea explicita a utilizatorului)

## Log 2026-12-08 (măsurători pe 3 clipuri: muzică / pink / sinus 1 kHz, Slow, Pre+Post+SC)
- Sinus 1 kHz (-16.4 dBFS): referința vârf -16.7 dB, al nostru -8.7 -> `kPureToneDb=8` (coboară ac izolat, dev48 ramp 28->40 dB; muzica are dev48 p99 ~7, max ~18).
- Corp ac: referința ~1.2 coloane mai lat (-5..-70 dB sub vârf) -> `kNeedleFatDb=10` (vecinii acului ridicați la flanc-10 dB, 200 Hz..3.5 kHz).
- Bază ac: a noastră se evazează la 141 Hz lățime la -99 dB sub vârf vs 82 Hz la referința -> `kLeakSkirtDbPerCol` 6 -> 12.
- Zimțare HF pink (12-19 kHz): 0.13 vs 0.29 referința -> `kHfSmoothRelax=0.35` (netezirea scade de la 4 kHz la 65% la 10 kHz+).
- NEREZOLVAT (de decis): muzica e cu ~4.5 dB mai jos decât referința pe tot spectrul (pink e egal în mijloc, LF -3 dB) și cu ~-10..-13 dB peste 12 kHz (floor HF al referinței ~ -45 dB la 19 kHz vs -59 la noi). Posibil `kNoiseCompDb` mai mic pentru conținut non-zgomot.
- 2026-12-08 (cerut de utilizator, risc acceptat): "music lift" – nivel ridicat doar pentru conținut ne-zgomot. Discriminator: std lent (tau 2 s) al nivelului broadband (pink ~0.2 dB, muzică 2-4 dB), `musF` = smoothstep((std-0.8)/2.5), profil dB `musicLiftDb()` (2.8..4 în mijloc, 5.8 la 8k, până la 12 la 20k) adăugat coloanelor non-floor. Limitări: un pad/drone staționar e tratat ca zgomot (fără lift); 2 s tranziție la start/stop. Reglaj: `kMusicModStartDb/RangeDb`, tabelul `my[]`.
- 2026-12-08 (video 3: muzică / pink / sinus, cadru cu cadru, ~10 fps): muzică & sinus ~aceleași (metre egale; vârf sinus -16.5 vs -17.4). Găsit: (1) pink: primele ~8 s ours +3 dB (mijloc) / +5 (5-12k) / +9 (12-19k) peste referința = music lift declanșat fals de salt de nivel la start (varianță EMA 2 s) -> resetare la salt >6 dB + praguri 0.35/0.6; (2) pink stabil: ours -3 dB sub 400 Hz, ~-1 dB peste -> ancore `ax/ay` rectificate (9 ancore); (3) ac sinus la același nivel relativ: ours 1-2 coloane mai îngust (vârf 12 Hz vs 29 Hz la -3 dB) -> `kNeedleFatDb` 10 -> 0.6 (dilatare 1 coloană); (4) bază ac OK (92 vs 95 Hz la -110 dB); (5) release sinus după oprire: ours ~-35..-43 dB/s, referința ~-50..-65 dB/s (mai rapid; la muzică și pink release-ul e egal) – neschimbat; profil music lift redus (0.5..6 dB).
- 2026-12-08 17:10: la cererea utilizatorului (muzicalitate > pink noise) revenit la calibrarea testată; păstrat DOAR resetul music-lift la salt de nivel >6 dB. Varianta cu recalibrare pink/ac mai lat/praguri noi salvată ca idee: ay={3,2.5,2.2,.6,.4,-.5,-2.1,-2.1,-1.5}, kNeedleFatDb=0.6, lift my redus, praguri 0.35/0.6.
- 2026-12-08 17:50 (clip cu fereastra referința redimensionată, 33 s): px/dB real al referinței măsurat pe fiecare cadru din etichetele dB (2.4 ... 8.2 px/dB în clip; scara verticală e independentă de cea EQ, deci panta VIZUALĂ se schimbă cu mărimea ferestrei). Cu scara reală, L(1 kHz) referința = -54 dB constant la toate mărimile (ours -54.7). Verificat: în clipurile v3/v4 anterioare referința avea 5.75-5.78 px/dB = scara folosită -> măsurătorile vechi rămân valide. Diferențe pink (92 cadre stabile, ours-ref): -3 dB sub 300 Hz, -1.8 la 500, ~0 la 2k, -1.3 la 5k, -1 la 8-11k, -1.3 la 14k, -2 la 17-19k; rugozitate 12-18k 0.09 vs 0.29 -> ay[] rectificat (10 ancore), kHfSmoothRelax 0.35->0.55.
- Reguli de măsurat ulterior: ferestrele referința și ale noastre trebuie comparate în dB, cu px/dB citit din etichetele dB ale ferestrei (nu din px).
- 2026-12-08 18:30 (6 clipuri: pink/sinus/muzică × Slow/Fast, scara px/dB reală din etichete): 
  * Pink Slow: diferență ours-ref ±0.5 dB pe 20 Hz-5 kHz, +0.5..1.3 la HF în primele ~8 s, apoi ~0. Pink Fast: ours +1.2 dB peste referința (mijloc), +1.7 HF, converge spre +0.5 după ~9 s.
  * Sinus: vârf -16.7 vs -16.6 (Slow), -16.8 vs -16.9 (Fast): identic.
  * Muzică: ours sub referința cu 4-6 dB în mijloc, 2-5 dB LF, 5.7 dB la 8k, 8 la 11k, 12-14 dB peste 14 kHz (Slow și Fast la fel) -> music lift activat (praguri 0.35/0.6, profil `my[]` = deficitul măsurat).
  * Release după oprire: Slow ours ~34 dB/s constant vs referința 60 dB/s sus -> ~24 jos; Fast: ours TOT 34 dB/s (PlotComponent::updateSpectra folosea 34 dB/s fix, indiferent de Speed) vs referința ~170 dB/s -> rată pe Speed (Slow 24..60, Medium 46..100 (nemăsurat), Fast 90..170 dB/s).
  * Pink Fast: `speedCompDb` (+1.2 dB comp la Fast, +0.6 Medium).
  * Nemăsurat: Speed Medium (toate valorile sunt interpolări).
- 2026-12-08 19:10 REMAP VITEZE (cerut): old Slow/Medium/Fast ≈ referința Medium/Fast/Very Fast (verificat: clip 1 Split Slow vs P-Medium; clip 2 Fast~VeryFast (0-10.7 s), Medium~Fast (12.5-27 s), Slow~Medium (28-35 s), OCR din popup). Nou: Medium = old Slow, Fast = old Medium, Slow = ~1.6x mai lent (referința Slow vs Medium pe muzică: cădere mediană 0.6x, atac 0.72x, activitate 0.57x). kDecayDbPerSec {11,18.5,34}; kRiseTau {480,300,170}; kFallTau {2400,1500,900}; kPullTau {4200,2600,1600}; atac main curve x1.4 la Slow; speedCompDb Fast 0.6. Old Fast (≈ Very Fast) nu mai există (param analyzerSpeed are 3 valori; al 4-lea ar schimba parametrul).
  * Muzică ours-ref (median dB): Slow~PMedium: LF ±2, 1-2k -2, 8-13k -2.7, >=14k -5..-6.5 (treaptă ~3 dB la 13.5-14k); Fast~PVeryFast și Medium~PFast: mijloc -3..-4.7, >=14k -6..-8 -> music lift pe viteză `musicLiftDb(f,speed)`.
  * Atenție: deficitul pe muzică diferă de la melodie la melodie (clip v6: -4 mijloc/-13 HF; v7: -1.5/-6): profilul e calibrat pe clipurile v7. Nemăsurat: noul Slow (estimat din rapoarte referința), referința Very Slow.

## Plan după modificările de interfață (19:34)
- Păstrăm calibrarea sinusului neschimbată (vârf -16.7 dB, ac, bază).
- Reluăm: pink noise (nivel/pantă/zimțare pe Slow/Medium/Fast) și test cu SAW (armonice, comportament la frecvențe înalte), totul comparat cu referință în dB reali (scara px/dB citită din etichetele ferestrei).
- De verificat atunci: noul Slow (estimat), Medium=vechiul Slow, Fast=vechiul Medium; music lift per melodie.

## Probleme/idei de interfață (colectate, 19:42) — de analizat DOAR când utilizatorul spune "analizează și generează zip"
- BUG: când referința e deschis lângă Split EQ și se face resize (probabil al ferestrei referința), se activează hover și Spectrum Grab în Split EQ. Clip atașat (uploads/20261208-1741-13_0969242.mp4) – neanalizat încă. Ipoteze de verificat: mouse-ul rămâne "nemișcat" deasupra spectrului (Grab pornește la hold-still), mouseExit nu e trimis când altă fereastră preia resize-ul; hover state rămas blocat.
- UI (19:47, clip 41de0445-...1746-23.mp4, neanalizat): la resize, referința NU scalează textul/meniurile/popup-urile (rămân la mărime fixă în px, doar zona de grafic crește/scade). La Split EQ se scalează TOT (text inclus) -> text foarte mic, ilizibil la ferestre mici. De făcut (când se cere): UI cu dimensiuni fixe în px pentru text, bară, popup-uri; doar plot-ul se redimensionează; eventual dimensiune minimă a ferestrei.
- BUG (19:50, clip fb2fc918-...1749-13.mp4, neanalizat): după ștergerea unei benzi apar ferestre (probabil popover/panou de bandă/meniu care rămâne sau se redeschide după delete). De investigat: closePop()/showPop la ștergere, BandPanel/hover după remove, timer care redeschide popup-ul pentru banda ștearsă.

## UI: resize / hover / delete (clipurile 19:42–19:50)
- Resize liber (min 1180x700, fara aspect lock, fara scalare): chrome (text, header, bara de jos, popup-uri, panou) la marime fixa in px; doar graficul se redimensioneaza. Preset-ul din header se adapteaza la latimea disponibila. Meniul de marime = preseturi de fereastra.
- Dupa resize: hover/Spectrum Grab/bubble suprimate pana la miscare reala a mouse-ului (>4 px); popup-urile se inchid la resize.
- Stergere banda: bubble-ul se inchide imediat (nu mai ramane pe pozitia goala).
- Ramas de verificat in FL: fereastra neagra dupa resize (GL re-attach neschimbat), pozitii popup dupa resize.

## Topic colectat (20:36): vizualizarea split-ului Transient / Tonal (referinta: Eventide SplitEQ 2, clip 46a357d9…1817-18)
- Clip = Eventide SplitEQ 2: curba neutra (alb/gri), nodul are 2 culori (transient verde / tonal turcoaz), banda selectata = coloana verticala umbrita pe domeniul ei.
- Cerinte user (fara schimbarea temei/culorilor generale): (1) nod Transient = ROMB, Tonal = BULINA (si in toate meniurile/etichetele unde apar T/N); (2) fara linia care uneste nodurile T si N; (3) culoare Transient diferita de galbenul curbei totale; (4) liniile T/N mai subtiri, eventual cu glow slab ca la linia galbena; (5) curba totala mai bine definita ca referința (mai putin glow, nu mai groasa); (6) curba nu mai urmareste Transient-ul.
- Stare: doar colectat, neimplementat (asteapta "implementeaza").
- Punct 6 precizat (20:42): ca la Eventide — curba principala se desparte in doua curbe (Transient si Tonal) exact de unde incepe shape-ul (ex. Bell) si se reuneste unde se termina; in afara shape-ului ramane o singura curba. Coloana umbrita a benzii: raspuns user inca nelamurit.
- Coloana umbrita a benzii: NU (20:44, user: aglomereaza graficul).
- IMPLEMENTAT (20:5x): Theme.h `transColour()` (portocaliu derivat din amber, folosit pentru Transient in curbe/noduri/spectru/chip/bubble/panou/popup-uri); Transient=romb, Tonal=bulina (noduri + chip); linia dintre noduri scoasa; `strokeSplit()` = curba principala (amber 2.0 px, glow 0.08) se desparte in T/N (1.5 px, glow 0.06-0.07) doar unde |T-N|>0.7 px; glow curba redus; Help EN+RO. Widgets.h: `diamondDot()`. De verificat in FL: nuanta portocalie pe teme, tranzitia la capetele shape-ului.
- METRE (21:1x): axa analizor/metre in pixeli (0 dB la 34 px de sus, -120 jos, uniform; bare pana la 4 px de jos), valoarea de varf pe rand propriu deasupra (font 11.5), selector range galben (Widgets.h fgColour) mutat in varf; Help EN+RO.
- 21:55 batch: linii noduri dinamic scoase (gradient + cap); spectru iesire mult mai stins (specOutColour, fill 0.075/line 0.52); furci T/N la aceeasi grosime cu curba principala (2.0), glow 0.15, gradient amber->culoare pe ~26 px; PANTE: param slope extins cu 30/72/96 dB/oct APPENDED (indici 6,7,8; meniurile sorteaza prin eq::kSlopeOrder), DSP (DynamicSplitBand.h) cu 5/12/16 poli la cut si 3/6/8 etaje la bell/shelf, biquads[8]; slopeBtn vizibil la TOATE formele, knobul slope ascuns (Q vizibil la toate), meniul Slope din nod activ pt toate; axa metre: 0 la 22 px, -120 la H-16, valoare peak sus; selector range fara sageata. De verificat la ureche: bell/shelf 72/96, cut 30/72/96, automatizare slope existenta (normalizare 0..8).
- 22:1x Make Dynamic: tinteste fluxul NODULUI apasat (romb=Transient, bulina=Tonal) in loc de fereastra Dynamics (implicit Tonal); fereastra Dynamics comuta pe acel flux; default Transient attack/release = Tonal (24/180 ms).
- 22:40 batch: furci T/N cu easing 70 px (culoare+glow), prag 0.3 px; romb/bulina (FIDIU_GLYPH_T/N) in segmente, etichete, meniu nod, overview, bara de jos; indicatori dinamica (arc, bila, plafon, GR meter, punct live) verzi (pl.green); banda dezactivata = noduri gri (param nou UI-only `placed`, setBandOn/toggleBandOn/deleteBand; Delete sterge, Disable pastreaza); spectru iesire si mai stins (mix 0.75, 0.06/0.42); markere split (inel + romb sus T + bulina jos N) cand cursorul sta ~220 ms, trag de romb/bulina = creez banda si misc doar acel flux; ancora blocata cat cursorul e pe marker. De verificat in FL: stare veche fara `placed`, undo/redo la disable, prev/next bands cu benzi dezactivate.

## Panou nou (Band + Dynamics) — 2026-12-08
- BandPanel.h refăcut: kW 790, înălțime fixă 200 (+104 la "Detalii"). Rând sus: power "BAND", tip, slope, stereo, nr. bandă, ✕. Rând knoburi: FREQ, Q | ◆ TRANSIENT, ● TONAL | SOLO ◆/● + LEGAT (T+N / Separat = param stereoLink, aceleași mutări ca în meniul Stereo).
- Rând DYN mereu vizibil (power, ◆/● flux, Compress/Expand, GR, curbă mică, prag·raport verde); "Detalii" deschide cele 6 knoburi + curba mare; SIDECHAIN rezumat + "Setări" (selectoare). Dinamica nu mai e roșie (verde).
- Etichetă de versiune: text simplu "v2.0.4" în placa de brand (nu mai e pastilă).
- Help: secțiune "Panoul benzii". Backup anterior: Fidiu-Split-EQ-V2.0.4-BACKUP-inainte-de-panou-nou.zip
- Neimplementat: pin al panoului, estompare la tragere (urmărirea + alunecarea existau deja prin layoutPanel/panelFx).

## Analiza clipului 20261208-2150 — 2026-12-09
- Markere split: apar după 650 ms de repaus (era 220), fade-in 200 ms, rază de prindere 9.5 px (era 11) → mai puține benzi create din greșeală.
- Lock T+N: param nou UI `b{n}_lockTN`; Ctrl + click dreapta pe nod (sau meniu nod, sau buton "Blochează" în panou, sau lacăt în bubble) unește T și N într-un nod cu lacăt; blocat → drag mută ambele (mode 'L'), knoburile T/N din panou se mișcă împreună. Resetat de preseturi.
- NodeBubble redus la o singură linie 150x38: frecvență (drag/dublu-click), solo (căști), lacăt T+N. Power, T/N solo, "...", ×, T/N/Q scoase (sunt în panou / meniul nodului / Delete).
- Panou: GR doar când "Detalii" e închis; panoul nu mai urcă peste chip-urile Transient/Tonal/Masking (limită sus pb.Y+36); caption "STEREO LEGAT" pentru seg-ul de stereo link (diferit de lock).

## Nod combinat / split, flicker GPU, închidere ferestre — 2026-12-09
- Lacătul T+N scos peste tot (param, bubble, buton panou, Ctrl+click dreapta). În loc: param UI `b{n}_splitTN` (false = combinat). Bandă nouă = UN nod galben (culoarea curbei) cu romb deasupra și bulină dedesubt (ca la hover); tras de nod = T+N împreună; tras de romb/bulină = split (nodul galben dispare). Meniul nodului: "Separă Transient / Tonal" / "Combină Transient + Tonal". Bandă creată din markerul de hover = split din start. Combinat efectiv doar dacă !split și |T−N|<0.05 (preseturi/automatizări cu T≠N apar separate). Knob T/N din panou → split.
- Bubble: doar frecvență + solo (124x38).
- Panou: kW 664 (era 790, −16%); cu "Detalii" deschis dispar GR, curba mică și threshold/ratio din rândul DYN.
- closeFloating(): când ultima bandă dispare (ștergere, Reset, preset Default) se închid meniuri, popovere, instOverlay, panou, bubble.
- Schimbare limbă/temă: panoul revine cu aceeași bandă selectată, Details/Setări și flux, fără fade-in.
- GPU↔CPU: contextul GL atașat rămâne atașat (sceneOn false = doar clear page); nu mai detach/attach la comutare → fără flicker și fără dismissAllActiveMenus. Primul atașare (dacă ai pornit pe CPU) tot clipește o dată. Atenție: în modul CPU contextul GL rămâne viu după ce a fost pornit o dată; se detașează la hide/pierdere focus/resize/închidere editor.


## Inspector nou (dinamica semnata, Threshold -90 dB, culori per tema, knob-uri fara liniute)
- DSP: Dynamic Range semnat -30..+30 dB (negativ = compresie, pozitiv = expansiune), pastilele Compress/Expand si Ceiling scoase din UI si din DSP (ceilingDb fix 30; parametrii raman in APVTS doar pentru compatibilitate cu sesiuni vechi). Threshold -90..0 dB, Auto real (urmareste media lenta ~2 s a detectorului, +1 dB).
- Migrare automata a sesiunilor / preseturilor vechi (atribut `dynSigned`): Range = Mode==Expand ? +R : -R.
- Attack / Release: centru (50%) = Auto (flag-urile existente dynAttAuto/dynRelAuto), in afara centrului = manual; revenirea in centru = Auto.
- Inspector: FILTER | LEVEL (gain + inel Range verde) | DYNAMICS (Threshold slider cu lumina de nivel + bara GR, Attack, Release, Ratio slider); SOLO sus (T / N / ambele); nod combinat = un singur set de controale care scrie in ambele fluxuri; fluxul se alege automat dupa nodul/knob-ul selectat. Fara minigrafice, fara Details.
- Culori: Transient magenta, Tonal albastru, per tema (Palette::trans / tonal); `transColour` / `tonalColour`.
- Knob-uri: fara liniuta, doar arc luminos; punct mic la valoarea neutra (bipolar sau Auto la centru).
- Grafic: animatia dinamicii pleaca de la linia 0 dB spre nod (linie subtire + bila), cap la limita corecta pentru compresie/expansiune.
- De testat in FL: preset vechi cu Expand / Compress, Auto threshold pe sidechain extern, Attack/Release Auto <-> manual, nod combinat cu dinamica, solo T/N/ambele, teme (mai ales Neon Magenta si Daylight), text in panoul de 648 px (RO), pozitionarea panoului mai inalt (274 px) la fereastra minima.
- Level: scos discul colorat (arata ca o selectie); nod combinat: animatia dinamica pe grafic = o singura linie galbena (liveC / drawLiveLine).
- Level varianta 1 (inel Range subtire, mai departat, gain mare); grafic: fara bila si fara linia de ancorare (ramane linia galbena la combinat); Solo inspector: click pe pozitia activa opreste solo (FSeg::setReselect).
- Defaulturi: Ratio 2:1, Threshold Auto (ambele fluxuri); presetele fara dinamica activa primesc Auto/2:1/Attack+Release Auto, cele cu dinamica isi pastreaza valorile.
- Paritate inspector / meniu click dreapta: Slope din inspector se aplica acum tuturor benzilor selectate; alegerea tipului reactiveaza banda (ca in meniu); gain pe nod combinat se propaga pe ambele fluxuri si la celelalte benzi selectate; Alt+rotita (Range) si Alt+click (banda dinamica) folosesc Range semnat si scriu in ambele fluxuri la nod combinat.
- Scala verticala EQ: 3 dB si 6 dB din 1 in 1, 12 dB din 3 in 3, 30 dB din 10 in 10 (-30..+30) (si la 36 dB); pasul urmareste range-ul tinta (si in Auto), nu valoarea animata.
- Butoane power mai mici si discrete (header 20 px, DYNAMICS 16 px; icon 13 px, tenta si contur slabe).
- Pastile (FButton / FSeg): fundal mult mai sters, contur luminos mai puternic pe starea activa; textul ramane elementul principal.
- Culori benzi: 24 de culori fixe care evita culorile rezervate (magenta, albastru cer, galben, verde menta); vezi bandColour in Theme.h.
- Spectrum Grab: bula mica a nodului dispare cat timp grab e activ; fade-in 520 ms (era 180), fade-out 140 ms.

- Spectrum Grab: inspectorul (fade-out ~380 ms) și bula nodului (fade-out lent) dispar cu fade; revin automat după Grab. FadeSlide::closeMs, NodeBubble::slowFade.
- Indicator dinamic pe nod: arcul verde crește spre STÂNGA din vârf = compresie, spre DREAPTA = expansiune.

- Panou inspector COMPACT + extins (încercare; backup: Fidiu-Split-EQ-V2.0.4-BACKUP-inainte-de-panou-compact.zip): implicit doar header (power, shape, stereo, solo, buton Dynamics ›, nav, delete) + rând FREQ | Q (SLOPE la Low/High Cut) | LEVEL, ~538×153 px. Dynamics ‹ extinde la 596×206: Threshold/Attack/Release/Ratio + selectoare sidechain sub knoburile de filtru (fără „Settings ›" și fără sumar duplicat). Se deschide automat când dinamica se pornește (inel Range, meniu, Alt+click) sau când selectezi o bandă cu dinamică.
- Ancorare jos (doar X urmărește nodul); sare sus doar când nodul intră în zona panoului, cu histerezis. La drag de nod panoul devine transparent 0.28 și click-through. Click pe fundal gol închide panoul (exista deja).
- FGainKnob redus la 96×90 (inel Range 27, gain 18); rândul de jos arată „LEVEL" sau Comp/Exp când Range ≠ 0.

- Fereastra Analyzer redesenată: grupuri SOURCE / REFERENCE / RESPONSE + rând Freeze · Peak hold · Grab (toggle-uri cu punct de stare), coloană fixă de etichete, „Open instance" ca icoană, nota despre Grab → tooltip, 300 px lățime. Ancorată deasupra butonului Analyzer cu săgeată în jos, cu 26 px liberi peste rândul de etichete al axei.
- Fereastra Analyzer rămâne deschisă: la click oriunde în plugin, la pierderea focusului (click în DAW / alte ferestre), la Reset / ștergerea ultimei benzi, la redimensionare (doar se repoziționează) și la schimbarea limbii / temei (se redeschide). Se închide doar cu butonul ei; deschiderea altei ferestre (Source, Global Dynamics, Stereo...) o înlocuiește.

## Lot 1-3 (implementat, doar sintaxă verificată, netestat în FL)
- Lot 1: CPU/GPU mutat în Analyzer → rândul "Render [CPU|GPU]" (+ punct coral pe butonul Analyzer dacă GPU e cerut dar indisponibil); chipurile CPU/GPU și eticheta Render scoase de sus.
- Lot 1: Masking unificat: chip Masking = on/off (fără partener deschide lista de instanțe); tabul "Split EQ - Master" deschide lista cu comutatorul Masking; bbInst arată "Nume ⇄ vs Partener" cu punct violet; Analyzer: "Schimbă..." deschide lista. MaskPop (case 8) rămâne nefolosit.
- Lot 2: chip global SOLO / AUDIȚIE (✕ = șterge solo-urile; al doilea click = Split Mix); noduri solo: inel pulsant + insignă "S", restul noduri la ~35 %; Ctrl/Cmd+click pe solo adaugă la set. (Curba principală NU e estompată încă; reset solo la preset factory exista deja.)
- Lot 3: noduri suprapuse: prioritate selectat → cel mai recent atins, insignă cu număr, click din nou (fără drag) rotește, Tab / Shift+Tab și ‹ › în ordinea frecvenței; noduri T/N stivuite: la hover apar ◆ (stânga) și ● (dreapta), tragi marcajul = doar fluxul acela. (Lista din click-dreapta pentru noduri suprapuse NU e făcută.)

## Automatizare din DAW (click dreapta) + dublu-click reset (doar sintaxă, netestat)
- `hostParamMenu()` (Widgets.h): click dreapta pe control cere meniul gazdei (`getHostContext()->getContextMenuForParameter`, `showNativeMenu`); dacă gazda nu are meniu → meniu propriu (Reset / Copiază / Lipește / Scrie valoarea).
- Conectat: FKnob, FGainKnob (inel = Dynamic Range, corp = Gain), prag, raport, Power bandă, Solo ◆/● (◆● → Solo Transient), chip Masking; nod: submeniu „Automatizare" (Frecvență, Gain T/N, Q, on/off).
- Dublu-click = reset la implicit: FKnob (centre-Auto → Auto), FGainKnob (inel → 0, corp → gain implicit); scrierea valorii e acum în meniul click-dreapta. De verificat în FL ce apare.

## DE IMPLEMENTAT (aprobat de utilizator, neimplementat): rând Sidechain varianta D
- Selectoarele Broadband/In-Band și All/Split/External devin iconițe (24 px, ~104 + ~156 px lățime): Broadband = bare spectru, In-Band = clopot cu fereastră luminată, All = undă, Split = ◆ (Transient) / ● (Tonal) după fluxul editat (◆● la nod combinat), External = săgeată în cutie.
- Valoarea curentă scrisă în dreapta titlului SIDECHAIN: „In-Band · Split ◆".
- Tooltip RO/EN cu numele + o propoziție la hover. Culori neschimbate (amber domeniu, sky sursă).
- Mockup: /tmp/mock5/sidechain.png (varianta D).

## Threshold: mâner iconiță (implementat, doar sintaxă)
- Mânerul slider-ului Threshold = pătrat rotunjit cu „A" (Auto, amber) sau liniuță orizontală (manual). Textele de sub slider (AUTO / valoare dB / GR) scoase; valoarea e în tooltip. Tub mai înalt (112 px).

## Rând Sidechain varianta D (implementat acum, doar sintaxă)
- Iconițe pentru domeniu (Broadband / In-Band) și sursă (All / Split ◆ ● ◆● după flux / External), tooltip pe fiecare item (RO/EN), valoarea curentă „In-Band · Split ◆" lângă titlu (înlocuită de „External: no input" când e cazul). Selectoare: 104 + 156 px. (Mutat din „DE IMPLEMENTAT".)

## Simboluri Low/High Shelf (implementat, doar sintaxă)
- icons::shape: Low Shelf = două linii deschise spre stânga care se unesc spre dreapta + liniuță; High Shelf = oglinda („<" deschis spre dreapta + liniuță stânga). Folosite la butonul de tip din inspector. Meniul de tip are doar text în codul curent (fără iconițe).

## Lot Inspector 2 (implementat, doar sintaxă verificată, nerulat)
- Inspector cu înălțime constantă (200 px): închis (460 px) = header + FREQ / Q / GAIN lipite de stânga; `»` / `«` deschide partea dreaptă (Threshold, Sidechain iconițe, Ratio, Attack, Release, "◆ TRANSIENT" între etichetele A/R). Lățimea deschisă depinde de nod combinat / split (al doilea knob de gain).
- Tipul benzii = doar simbol + chevron (numele în tooltip); lista are simbol + text. Slope sub tip (dezactivat/estompat la tipuri fără slope). Q rămâne vizibil, gri la Low/High Cut.
- GAIN mare (față r 28, inel 38), FREQ/Q/GAIN cu etichetele aliniate; power Dynamics mic în stânga-sus a inelului fluxului editat (vizibil mereu; pornirea deschide partea dreaptă).
- Arcuri knob 3 -> 1,8 px (toate FKnob), arc gain 2,2 px. Inel Dynamic Range 9 px: 6 px Range (verde) + 3 px bandă GR (ambră, gradient de luminozitate). Bara subțire GR de la Threshold eliminată.
- Threshold: tub 10 px cu gradient ca metrele OUT (coral sus -> ambră -> verde), nivelul detectorului umple de jos; handle icon "A"/liniuță rămâne mobil.
- Balon hover (nume + valoare, ~150 ms, sub knob, live la drag, fade) pe FREQ, Q, GAIN (corp / inel = "Dynamic Range"), Threshold, Ratio, Attack, Release; valorile de sub knob-uri și tooltip-urile lungi ale lor eliminate. Valoare implicită ca tick deasupra FREQ / Q / GAIN.
- NU implementat (de confirmat): iconițele analizor / ✕ la hover pe inel (✕ există deja în header, "bare" nu are funcție definită); culoarea GR (acum ambră); chip A mobil vs fix.

## Lot Inspector 3 (implementat, doar sintaxă verificată, nerulat)
- Inel GAIN: pista nu mai e gri solid (opacitate înmulțită, nu înlocuită); balonul hover e opac.
- FREQ / Q strânse la stânga (52 px lățime comp.), cele 2 GAIN apropiate (80 px pas), toate cu inelele și etichetele aliniate jos cu ATTACK / RELEASE (y inel jos = 164).
- Rând 2: Slope (activ pe TOATE tipurile; motorul îl suportă) + Solo cu iconițe (◆ ● ◆●, tooltip cu numele). Panoul închis fără spațiu gol.
- Stereo: buton cât numele scurt (Stereo, L, R, Mid, Side, P/W), meniul / popover-ul păstrează numele întregi; lățimea panoului e variabilă (min 288), centrul rămâne sub săgeată.
- Power Dynamics pe flux: Transient stânga-sus a knobului, Tonal dreapta-sus, unul singur (ambră) la nod combinat; culoarea fluxului; fără power permanent între inele; click-ul selectează și fluxul. Click dreapta = meniul DAW al parametrului.
- Partea dreaptă (» / «) strânsă: Sidechain selectoare 60 + 94 px (iconițe mai mici), Ratio fără valoare lângă slider (doar balon), ATTACK / RELEASE apropiate, simbolul fluxului (◆ / ● / ◆●) între etichete în loc de „TRANSIENT"; lățime deschisă = rx + 228.
- Navigarea ‹ n › și ✕ ridicate cu ~4 px.

## Decizii notate (nimplementate) – 2026-12-10: grafic + formă inspector

### A. Range vertical rezervă banda panoului (în loc de săritura panoului)
- Linia -30 dB a graficului stă deasupra inspectorului; nodurile/curba EQ nu mai intră sub panou, deci panoul nu mai sare sus (dispare logica `panelAbove` + histerezis din `layoutPanel()`).
- Banda de jos (200 px panou + marja de jos + pian) e rezervată permanent, nu doar când panoul e deschis (altfel graficul ar sări la fiecare selecție).
- Spectrul se desenează în continuare pe toată înălțimea, în spatele panoului; doar grila/curba EQ/etichetele dB sunt mapate deasupra panoului (curbele HP/LP pot coborî sub -30 în spatele lui).
- Valabil pentru toate range-urile (±3/6/12/30): minimul display-ului e mereu deasupra panoului.
- Fallback ca în referința: sub un prag de înălțime a graficului (~250 px utili pentru EQ deasupra panoului) panoul dispare, banda rezervată se eliberează, graficul ia toată înălțimea; histerezis de câțiva px la prag; rescalare eventual animată ~150 ms. Nodurile se editează din meniul lor / meniul host-ului.
- Mockup: /tmp/mock5/range1.png (schematic).

### B. Forma inspectorului: varianta 4 (sertar + contur în culoarea benzii), cu TOATE colțurile rotunjite
- Contur fin (~1.2 px) + strălucire discretă (drop-shadow ~10 px, alpha ~0.33) în culoarea benzii selectate (amber/coral/albastru etc.), sus cu crestătură/săgeată către nod.
- Modificare față de mockup: și colțurile de jos rotunjite (nu drepte); panoul rămâne plutitor, fără lipire de marginea de jos.
- Fundal: gradient vertical fin (#191c24 → #121419), hit-test urmează forma, controalele din colțuri păstrate în interiorul razei.
- Mockup: /tmp/mock5/shape1.png (var. 4 și 6; în mockup colțurile de jos erau drepte).

### C. Inspector mai jos (~158 px în loc de 200) – notat, nimplementat
- Antet pe un singur rând: power, tip, Stereo, slope, Solo, »/«, nav, ✕. Rândul 2 dispare.
- Knoburi FREQ/Q/GAIN neschimbate (GAIN 80×108), urcate cu ~30 px; dimensiuni ~486×158 închis, ~546×158 deschis.
- Deschis: Threshold + Sidechain (selectoare) sus, ATTACK/RELEASE (d=40) și RATIO (slider orizontal) pe rândul de jos; ◆/● între ATTACK și RELEASE.
- Câștig: ~15% scară verticală EQ la fereastră de 560 px (4,9 → 5,6 px/dB). Combinat cu A (−30 dB deasupra panoului) și forma B.
- De verificat: "0.0 dB" de deasupra GAIN vs. power Dynamics; panou lângă marginea graficului (săgeata necentrată sub nod).
- Mockup: /tmp/mock5/compact1.png

### D. Inspector în formă de "clopot/arc" (notat, nimplementat) – 2026-12-10
- Siluetă simetrică: centrul (FREQ · GAIN · Q, nodul deasupra GAIN) ușor boltit; aripi: stânga = power, tip, Stereo, slope, Solo; dreapta = nav ‹ n ›, ✕, buton "Dynamics »/«".
- Alegerea utilizatorului: varianta 4 "lentilă discretă" – boltă sus ~14 px, jos ~6 px, înălțime ~136 px, contur cu gradient fin (amber sus → estompat jos) + strălucire discretă; colțurile de sus cu raza mai mare (de ales între 28 și 40 px în loc de 16).
- Deschis (Dynamics): partea centrală se lărgește în platou (Threshold, Sidechain, ATTACK/RELEASE, RATIO) – ~970 px lățime, înălțime constantă; aripile rămân simetrice. Fără crestătură/săgeată către nod (nodul stă deasupra GAIN).
- Banda split (2 knoburi GAIN): poziționare de decis. Fallback pentru grafice înguste (<~1000 px) pentru panoul deschis: de decis.
- Mockupuri: /tmp/mock5/bell1.png, bell2.png, arc1.png, arc2.png.
- (actualizare D) Utilizatorul a ales 4c: raza colțurilor de sus 40 px, dar linia de sus trebuie să continue în colț fără "umăr/bump": conturul de sus = un singur arc convex (fără inflexiune), colțul pornește pe tangenta curbei (Bézier cubic, nu arc circular). Același principiu jos. Mockup: /tmp/mock5/arc4.png (variantele A exp. 2.2, B exp. 3, C exp. 1.8; de ales).
- (actualizare D, final aspect) Contur: NU mai amber. Alegere: "Frosted neutru" (var. 1 din glass1.png) cu rim-ul variantei 4, dar mai discret.
  - Fundal: rgba(24,27,36) translucid; în JUCE fără blur real alpha ~0.72 (cu blur real ~0.58); gradient vertical fin #1b1e27 → #12141a; lumină interioară sus ~6–8% alb, estompată pe primele ~35% din înălțime.
  - Rim: fir 1 px, gradient vertical alb: sus ~0.42, mijloc ~0.06, jos ~0.12 (mai discret decât 0.55 / 0.08 / 0.18 din var. 4).
  - Umbră: drop-shadow negru ~0 10 22 alpha 0.5 (fără strălucire galbenă).
  - Blur real al graficului din spate = etapă ulterioară (imagine cache redusă, doar cât panoul e vizibil); inițial doar translucid.
  - Forma: silueta A (arc convex, exponent 2.2, colțuri sus 40 px, jos 16 px, tangent-continuu).
  - Mockup: /tmp/mock5/glass1.png.
- (actualizare D, rim) Rim-ul preia foarte puțin din culoarea benzii selectate: alb amestecat cu ~20% culoarea benzii (tint = mix(alb, culoare_bandă, 0.2)); opacitățile rămân 0.42/0.06/0.12. Inner highlight rămâne alb. Mockup: /tmp/mock5/glass2.png (amber, albastru, coral, verde).
- (actualizare D, rim – FINAL) Amestec culoare bandă în rim = 35% (tint = mix(alb, culoare_bandă, 0.35)); comparat cu 22% și 50% în glass3.png / glass4.png. Opacități rim 0.42/0.06/0.12; constanta de amestec trebuie să fie ușor de reglat.
- (actualizare D, banda split) Alegere: varianta 1 – cele două GAIN alăturate în centru: FREQ · TRANS · TONAL · Q; panou ~712 px (față de 640 combinat), nodul deasupra spațiului dintre cele două GAIN. Etichete "TRANS"/"TONAL" (ca la referința), față ◆ roz (Transient) și ● albastru (Tonal). Powerul Dynamics Transient sus-stânga primului GAIN, Tonal sus-dreapta celui de-al doilea; de verificat să nu atingă "0.0 dB". Silueta A cu W=712 (c=356). Mockup: /tmp/mock5/split1.png.

### E. Dynamics ca la referința (notat, nimplementat) – 2026-12-10
- Referință: clipul utilizatorului cu referință (27cddcf-...mp4). Butonul cu săgeți duble (» închis, « amber deschis; textul "Dynamics" doar în tooltip) stă sus-dreapta lui GAIN, pe "umărul" panoului, între GAIN și Q (la banda split: între TRANS și TONAL).
- La click, secțiunea Dynamics (Threshold, Sidechain, ATTACK/RELEASE, RATIO) se INSEREAZĂ între GAIN și Q: Q și aripa dreaptă (navigare, Solo) glisează ~320 px spre dreapta. Secțiunea e o "plăcuță" cu fundal ușor diferit, margine în unghi spre GAIN și margine ondulată (S) spre Q.
- Nuanța plăcuței împrumută foarte discret culoarea benzii (alpha ~10%); mockup: /tmp/mock5/plate1.png (amber, albastru, coral, verde). Silueta: arc convex centrat deasupra GAIN, cu platou peste secțiunea deschisă (u = 0 între GAIN și capătul plăcuței).
- Aripile: stânga = power, tip, Stereo, slope; dreapta = nav ‹ n ›, ✕, Solo (rândul 2).
- Mockupuri: /tmp/mock5/dynbtn2.png, dynbtn3.png.
- (actualizare E, FINAL) Tinta plăcuței Dynamics = culoarea benzii la 10% opacitate (constantă ușor de reglat; 6–7% dacă se vrea și mai discret, >14% prea colorat). Mockup: /tmp/mock5/plate1.png.

### F. Inspector compact pe lățime, fără fallback (decis 2026-12-10, nimplementat)
- Inspectorul rămâne ÎNTREG și cu Dynamics deschis: fără etaj deasupra, fără tăiere la margine, fără derulare laterală.
- Lățimi țintă: combinat 513 px închis / 775 deschis; split 597 închis / 859 deschis (înainte 640/961 și 712/1033).
- Cum: aripa dreaptă ~118 px (‹ n › la rw..rw+36, ✕ la W-34), Solo mutat în aripa dreaptă pe rândul 2 (aripa stângă: power, tip, Stereo, pantă); spații FREQ/GAIN/Q ~12 px; plăcuța Dynamics 222 px (prag, scope+sursă, Ratio inline 116 px, ATTACK/RELEASE knoburi d38, ◆ jos), tentă = culoarea benzii 10%, chevron spre GAIN, margine ondulată spre Q.
- Editor min 1180 px => plot ≥ ~1100 px, deci cazul cel mai larg (859) încape cu rezervă.
- Cardul care acoperă Q = doar plasă de siguranță (practic nefolosit).
- Mockup de referință: compact2.png.

### G. Alternativă „un singur knob GAIN + chip-uri T/N" (ULTIMA ALTERNATIVĂ, nu se implementează acum; 2026-12-10)
- DECIZIE CURENTĂ: rămânem pe varianta cu 2 knoburi GAIN (TRANS/TONAL), secțiunea F (lățimi 597 închis / 859 deschis).
- Alternativa, păstrată doar ca rezervă dacă lățimea devine problemă: un singur knob GAIN + 2 chip-uri sub el (`T +3.0`, `N −2.0`), activ = aprins în culoarea lui (roz ◆ / albastru ●), inactiv estompat dar cu valoarea vizibilă.
- Urmează ținta activă: power, cifra de deasupra knobului, simbolul din plăcuța Dynamics, setările de Dynamics/range.
- Lățimi: split 513 închis / 775 deschis (ca Combinat).
- Întrebări deschise: tragerea nodului pe grafic = ținta activă? Dynamics separat pe T și N?
- Mockup de referință: single1.png.

## Lot Inspector 4 (implementat 2026-12-10, doar sintaxă verificată, NERULAT în FL) – secțiunile A–F
- BandPanel.h: siluetă „clopot” (arc convex unic 2.2, colț sus 40 / jos 16, 136 px), sticlă mată (fill ~0.74 + gradient + highlight sus), rim 35 % culoarea benzii, umbră cache-uită (imagine, nu la fiecare repaint). Fără săgeată către nod. hitTest doar în siluetă (marginea transparentă kPad=12 nu mâncă click-uri).
- Layout compact (coordonate față de marginea siluetei): stânga power/tip/Stereo + slope; FREQ 214, GAIN 287 (split 287+371), Q 360 (split 444); dreapta ‹ n › + ✕ + Solo (rândul 2). Lățimi: combinat 513 / 775, split 597 / 859.
- Dynamics: buton » / « (galben deschis) sus-dreapta de GAIN (între cele două GAIN la split); plăcuța se INSEREAZĂ între GAIN și Q (+262 px la Q și aripa dreaptă), tentă = culoarea benzii 10 %, margine chevron spre GAIN și S-curve spre Q; conține Threshold (tub 100 px, DynWidgets `kTubeH` acum membru), scope+sursă, Ratio, Attack/Release, simbolul ◆/●. Titlul „SIDECHAIN” scos (rămâne doar avertismentul „External: no input”).
- PluginEditor.cpp layoutPanel: scoasă săritura `panelAbove`; panoul ancorat jos (scala verticală are deja -R la ~71 % din înălțimea graficului, deci linia -R rămâne deasupra panoului la orice mărime ≥ minim); panoul se ascunde când înălțimea utilă a graficului < 250 px (revine la 270, histerezis).
- Help (EN+RO) „Panoul benzii” rescris.
- De verificat în FL: aspect siluetă/sticlă, poziții (Q tick vs buton », ✕ vs ‹ n ›), pragul Threshold față de buton, comportament la resize minim (1180×700, cu pian), plăcuța la split + deschis, hitTest, nod tras sub -R (panoul devine transparent).
- Rămas: chevron mai pronunțat, centrare arc în starea deschisă, blur real al sticlei (etapă ulterioară), selectarea benzilor suprapuse etc. (restanțele vechi).
- Meniu tip filtru: simbolurile mărite ~2x (52x32 px în loc de 26x16), Inspector 4 (netestat în FL).
- Corecții după clipurile 20261210-1714/1719 (implementate, doar sintaxă): etichete TRANS / TONAL la split (FGainKnob `labelFn`); plăcuța Dynamics cu marginea stângă la x0p−12 și Threshold mutat +6 px (handle-ul „A” nu mai atinge chevron-ul); butoanele de power Dynamics 20 px, puțin mai sus/în afară; „External: no input” și slider Ratio separate (Ratio coborât 4 px); inelul Dynamic Range ușor mai calm (alpha 0.85 / 0.40). De verificat în FL.
- URMĂTORUL SUBIECT: revenim la spectru (calibrare/aspect vs referința; la referința spectrul e umplut, la noi doar linie).

## Spectru pe înalte – saw 220 Hz / 1 kHz (implementat 2026-12-10, doar sintaxă, NERULAT în FL)
- Clipuri: 20261210-1801-34 (saw 220 Hz) și 20261210-1802-37 (saw 1 kHz), Split EQ vs referința. Am portat în Python (`/tmp/spx/port.py`) lanțul FFT → coloane → noiseComp → bridgeValleys: modelul reproduce exact defectele (salt de la ~3.5 kHz, platou −7 dB, vale la 8–10 kHz, văi umplute pe saw 1 kHz).
- Cauze: (1) `kBridgeOnHz` 3500 cu pantă 4.5 dB/coloană lega văile chiar și între armonici rezolvate; (2) peste ~3 kHz coloana (10–25 binuri) e medie de putere → o armonică izolată pierde 5–8 dB.
- Fix (SpectrumAnalyzer.h): `tonePeakBlend` ridică coloanele „ton" (>16 dB peste media dB locală) spre valoarea de vârf a coloanei (2.5 kHz → 5 kHz, plin de la 5 kHz) + `bridgeValleys` cu surse tonale: pantă 30 dB/coloană și platou de ±1 coloană (armonici la ≤4 coloane se contopesc într-un platou ca la referința, cele mai late păstrează văi adânci). Totul scalat cu (1 − musF): muzica rămâne ca înainte (calibrată separat). Verificat offline: zgomot roz neschimbat (0.00 dB), sinus 1 kHz neschimbat.
- De verificat în FL: saw 220 Hz și 1 kHz vs referința; muzică (nu trebuie să se schimbe); sinus la 5 și 10 kHz; zgomot roz.

## Spectru pe înalte – a doua rundă (5 clipuri: saw 220/1k, sinus 5k/10k, zgomot roz)
- Scădere ton izolat în funcție de frecvență (`pureToneDbAt`: 8 dB ≤2k, 5 dB la 5k, 13.5 la 10k, 13 la 20k).
- Fustă de scurgere mai abruptă sus (`skirtDbAt`: 12 dB/col până la 3.5k, 40 dB/col de la 8k).
- Fără „cârlig” la 20 kHz: −3 dB suplimentar pentru tonuri peste ~12 kHz (în `tonePeakBlend`).
- Model offline vs build anterior: sinus 5k +3.0 dB, 10k ≈−5, 19k ≈−8; 1k/2k neschimbat. Lățimea bazei sinusurilor neschimbată în model (de verificat în FL). Zgomotul roz și muzica nu trebuie să se schimbe.

## Spectru pe înalte – verificare în FL (Post only, 3 clipuri, 19:24–19:26 UTC)
- Sinus 10 kHz: vârf −6.3 vs referința −7.4; armonica 2 la 20 kHz −15.4 vs −15.3 → OK. Baza acului încă lată (~7.5–11 kHz) vs ac subțire în referința (de rezolvat).
- Zgomot roz: la paritate (1k ≈ −43/−45, 20k ≈ −34).
- Saw 220: platou 4–7 kHz ≈ −34 = referința, dar dip la 10–12 kHz ≈ −45 (referința ≈ −35) și fundamentala cu ~4 dB mai jos; cauza: armonicile din pieptene dens erau marcate „ton pur”. Fix: gardă `iso` (peste 3.5 kHz scăderea de ton pur se estompează pentru armonici cu vecini apropiați ca nivel). De verificat în FL.

## Axa de frecvență ca la referința
- Graficul se întinde până la 30 kHz (`kViewMaxHz`), fără etichete/divizări/spectru peste 20 kHz; spectrul se oprește la 20 kHz. Noduri și parametri rămân 10 Hz–20 kHz (crearea de bandă la dreapta e limitată la 20 kHz).
- Divizare nouă la 15 Hz; etichetele 10 Hz și 15 Hz sunt ascunse (prima etichetă: 20).
- De verificat în FL: zoom/pan la margini, creare High Cut/Shelf în zona 20–30 kHz, hover.

## Bubble nod în stil referința + inspector opac la drag
- Bubble nou (152×80 + săgeată 7 px): rând 1 power · frecvență · căști (mici, discrete) · ✕ șterge banda; rând 2 „Q: 0.995” (drag/dublu click); rând 3 pictogramă formă · pantă „12 dB/oct” (sau numele tipului) · săgeți pas pantă (doar Low/High Cut) · ˅ meniu tip (cu pictograme mari). Culoare tentată cu culoarea benzii; săgeata arată spre nod.
- Apare la hover indiferent dacă inspectorul e deschis (`panelCovers = false`); plasarea evită inspectorul.
- Inspectorul nu mai devine transparent la tragerea unui nod.
- Pictograme Low/High Shelf redesenate ca trepte (platou sus→jos și invers), linie 1.9 px.
- De verificat în FL: poziționarea bubble-ului lângă inspector, ✕ (șterge banda), power, Q drag, meniul de tip, săgeata de pantă.
- Încă de făcut (din mesajul user): mai puțin spațiu irosit în toate ferestrele (inspector, popover-e) — de strâns marginile.

## Tipografie: DM Sans (mai subțire, mai rotunjită)
- Inter + JetBrains Mono înlocuite cu DM Sans (OFL), instanțe statice 400 / 500 / 600 (opsz 14), în `Resources/Fonts/DMSans-*.ttf`. Cifrele sunt TABULARE (lățime egală, coaptă în fișier) și 0 este ovalul simplu (fără bară/punct; nicio caracteristică OpenType care îl schimbă).
- JUCE: `Theme.h` (`regular`=400, `semi`=500, `bold`=600, `mono`=500 = fontul cifrelor), `CMakeLists.txt` (`juce_add_binary_data`). Licență: `Resources/Fonts/DMSans-OFL.txt`.
- Preview HTML: fonturile sunt încorporate (base64), fără rețea și fără FOUT; canvasul se redesenează după `document.fonts`; greutăți 600→500 și 700→600.
- De verificat în FL: dimensiunile (DM Sans are înălțimea literelor mici puțin mai mică decât Inter) — dacă textul pare prea mic, se ridică `rd()` în Theme.h.

## Preview HTML: meniul de tip al bubble-ului (`#nbmenu`, `typeMenu`)
- Rânduri cu simbol SVG colorat (Bell galben, Low Shelf cer, High Shelf violet, Low/High Cut verde, Notch coral) + ✓ la tipul activ; pentru Low/High Cut apar butoanele 12 / 24 / 48 dB/oct (panta activă evidențiată), aplicate pe selecția multiplă. Meniul se poziționează în interiorul plotului, fără să iasă din fereastră.
- Doar în preview; în pluginul JUCE meniul de tip are pictogramele, dar nu are încă butoanele rapide de pantă (în bubble există săgeata de pas).

## Preview HTML: Low Cut / High Cut ca în referința
- `cutMagDb(isHigh,x,q,slope)`: cascadă Butterworth cu n = POLES[slope] poli, din secțiuni de ordin 2 (+ una de ordin 1 la n impar); panta asimptotică rămâne 6 dB/oct pe pol. Q acționează doar pe cea mai ascuțită secțiune, ca raport față de 0.7071: Q=0.7071 → maxim plat (−3 dB la colț), Q mare → bump de rezonanță înainte de colț, Q mic → genunchi rotunjit. La 6 dB/oct nu există secțiune pentru Q. Fără NaN/valori extreme (limitat la −240…+24 dB).
- Drag nod: frecvența fără rotunjire în timpul mișcării + `invalidate(120)`; cheia bulei include `b.slope`, iar bula arată panta (`12 dB/oct`) la Low/High Cut.
- Panoul: knobul Q rămâne activ la Low/High Cut, alături de PANTĂ; schimbarea pantei (knob, `#bSlope`, meniul bulei) se aplică tuturor benzilor Low/High Cut din selecție.
- Doar în preview; în pluginul JUCE filtrele cut păstrează calculul actual (de portat dacă vrei).

- Pantele: lista exactă din referință (6, 12, 18, 24, 30, 36, 48, 72, 96 dB/oct) și în preview (SLOPES + POLES = dB/6); pluginul JUCE o avea deja.

## Portat în JUCE (din preview)
- Bubble: meniul de tip (cu pictogramele mari) are la Low/High Cut și pantele rapide 12 / 24 / 48 dB/oct (aplicate pe selecția multiplă, doar pe benzile cut).
- Q rămâne activ la Low/High Cut în panou (DSP-ul și afișajul foloseau deja Q la cut; 1.00 = Butterworth plat). Lista de pante era deja cea din referință (6…96).
- Schimbarea pantei (panou, meniul nodului, bubble) afectează doar benzile Low/High Cut din selecție.
- Drag nod: frecvența fără rotunjire la 0.1 Hz în timpul tragerii.
- Include și tot ce era notat mai sus: bubble referința, inspector opac la drag, tipografie DM Sans, spectru înalte (runda 2 + garda `iso`), axă 30 kHz.

## Crash FL 2026-12-11 09:25:59 UTC (Access violation scriere la 0x110, `Fidiu Split EQ.vst3` + 0x5149B1, thread UI)
- Cauză neidentificată (fără PDB nu se poate simboliza offset-ul). Întărit, fără să fie dovedit că era cauza: fonturile nu mai pot rămâne null (fallback), ✕ din bubble șterge banda asincron (după întoarcerea din evenimentul mouse).
- De aflat de la user: ce făcea la crash (deschidere editor, hover pe nod, ✕ din bubble, meniu de tip, schimbare pantă, Reset, redimensionare), și dacă build-ul anterior (fără bubble/DM Sans) mergea.

- Workflow: PDB nu se producea (JUCE VST3 e MODULE library: /DEBUG era doar în SHARED linker flags). Adăugat CMAKE_MODULE_LINKER_FLAGS_RELEASE și încărcare build/**/*.pdb.

## 2026-12-11 – interfața nu se deschide (fără crash) + jurnal de diagnostic
- Arhiva PDB primită era goală (0 octeți); fără log nou. Ipoteza utilizatorului: problema a apărut odată cu implementarea Low/High Cut (Q activ, pante, bubble).
- Adăugat `Source/Diagnostics.{h,cpp}`: `fidiuTrace()` scrie în `%TEMP%\FidiuSplitEQ-trace.log` (procesor, setState, createEditor, etapele constructorului editorului, fonturi, primul paint/resized) + handler vectorial care notează offset-ul în modul și stiva la orice excepție din codul pluginului. Înregistrat în CMakeLists.

## 2026-12-11 (2) – jurnal real: crash la primul text după încărcarea fonturilor DM Sans
- trace.log: `fonts: DM Sans loaded` apoi AV 0xC0000005 la +0x5155F1 (acces 0x110), în build() al editorului, la 1 ms după încărcarea fonturilor (acelasi lanț ca la crash-ul din setState: +0x4D0424 ← +0x4B7378 ← +0x4B3A26 ← +0x3756B8). Ableton a căzut separat (+0x394B5A).
- Ipoteză: DirectWrite acceptă datele fontului dar fața e inutilizabilă → null în JUCE la primul măsurat/desen. Fix: probă SEH (`fidiuGuardedCall`) a fiecărui typeface (lățime, ascent, contur glifă); dacă pică → fontul de sistem. + breadcrumbs în build() (laf/plot/panel/bubble).

## 2026-12-11 (3) – CAUZA REALĂ a „interfața nu se deschide" (găsită cu PDB + trace.log)
- Simbolizare: +0x5159F1 = `BandPanel::rebind()` +0xB1, apelat din ctor `BandPanel` (ultima linie), din `build()`. Fonturile erau OK (proba SEH a trecut).
- Bug: la „Q activ pe Low/High Cut" comentariul `//` a fost lipit pe aceeași linie cu `cq.onChanged...; kQ = mk(cq);` → tot restul liniei a devenit comentariu → `kQ` rămânea nul → `rebind()` îl dereferenția (acces 0x110). Reparat: comentariul pe linie separată.
- Lecție: după editări cu python pe linii lungi, verifică că niciun `//` nu înghite cod (scan heuristic făcut, fără alte cazuri).
- Fonturile / proba SEH / trace.log rămân (inofensive), pot fi scoase mai târziu.

## 2026-12-11 (4) – discuție: spectru până la Nyquist + iconițe (NEIMPLEMENTAT, doar decizii)
- Clip FL 11:47 (53 cadre): la noi spectrul e tăiat vertical la 20 kHz (forțat −130 peste 20k); referința continuă până la Nyquist (~24 kHz la 48k) și abia acolo are muchia verticală (slightly slanted ~2 px). Fără etichete/grilă peste 20k rămâne.
- Plan: coloanele „fine" să acopere 10 Hz–30 kHz; date reale până la min(sr/2, 30k), podea dincolo; tilt/calibrări (pureToneDbAt, skirtDbAt, tonePeakBlend) se prelungesc constant de la 20k; muchia Nyquist ușor înclinată; sample rate din prepareToPlay.
- Măsurat (mediană pe cadre, ±2 dB): noi sub referința cu 3–5 dB la 3–8k, ~7 dB la 11–12k, ~10 dB la 13–19k pe muzică → suspect: pureToneDbAt (13 dB la 10–20k) + −3 dB peste 12k din v3 aplicate și pe conținut care nu e ton pur. De verificat cu audio din clip (are flux audio) înainte de a atinge.
- DECIS (utilizator): iconițele creion + pian se mută pe rândul etichetelor de frecvență, în stânga lui „20" (varianta a). De implementat la cerere.

## 2026-12-11 (5) – IMPLEMENTAT: spectru până la Nyquist + iconițe pe rândul etichetelor
- `SpectrumAnalyzer.h`: `kFine = 1024 + 55 = 1079` coloane, ACELAȘI pas ln (`kFineStepLn = ln(2000)/1023`): primele 1024 coloane (10 Hz–20 kHz) sunt identice → toate constantele „pe coloană" rămân valabile; coloanele 20–30,1 kHz continuă grila. `buildLut`: fineF/fineNF din pasul nucleului. Calibrările (pureToneDbAt, skirtDbAt, aggBias, musicLift, noiseComp) se prelungesc constant (jlimit), tilt 4.5 dB/oct continuă.
- `nyquistCut(FineArr&, sr)`: aplicat doar pe copiile publicate în snapshot (fTrans/fTonal/fPre/fPost/fPeak): peste sr/2 curba coboară ~95 dB pe 3,5 % din frecvență (~5 coloane ≈ 2 px), apoi −150. 48 kHz → muchie la 24 kHz, 44,1 → 22,05, 96 → nicio muchie (vedere până la 30 kHz).
- `PlotComponent.h`: `sampleFine`/`sampleFineMax` folosesc `kFineStepLn` (nu ln(2000) fix); scoasă forțarea la −130 peste 20 kHz (rămâne doar pentru `specP`, curba grosieră). Peste 20 kHz tot fără etichete/grilă.
- `PluginEditor.cpp`: creion + pian mutate pe rândul etichetelor (centru = marginea de jos a plotului − 13), la stânga lui „20", 24×22 px.
- NEFĂCUT (separat): diferența de nivel pe înalte pe muzică (~10 dB sub referința la 13–19 kHz).

## 2026-12-11 (6) – feedback după test: muchia OK; spațiu dreapta + linia de la bază
- Măsurat pe captură: gridline-uri ours 299,5 px/decadă (10k=928, 20k=1018), referința 314 px/dec (10k=2164, 20k=2259); muchia referința la ~24,4 kHz ✓ (a noastră ~23,4–24 kHz). referința: linia EQ galbenă merge până la 16 px de rail (2319 vs meter 2335); la noi era un gutter de 64 px pentru etichetele dB.
- `PlotComponent.h`: `kRightPad = 16` (în loc de 64): graficul ajunge până la rail, etichetele de câștig/dB se desenează PESTE capătul din dreapta (x = W−56 / W−40..W−6), ca la referința. Domeniul rămâne 10 Hz–30 kHz.
- Linia de pe fundul graficului (după muchie): axa analizorului limitează valorile de podea la `bottom − kSpecEndPx(2)`, dar pragul de „podea" era `bottom − 1` → conturul nu se tăia niciodată. Acum prag = `bottom − kSpecEndPx − 0.05` (CPU `fillSpectrum` + GL runs). Rulările păstrează UN punct de podea la fiecare capăt, deci muchia / acul coboară tot până jos, dar fără linie orizontală pe fund.

## Comparatie High/Low Cut vs referința (analiza, neimplementat)
- referința: tragere verticala a nodului de cut schimba Q (nod ~ 20*log10(Qdisp) dB); Q observat 0.10..2.07; domeniul afisat se extinde 12->30 dB. La noi: dragBand muta doar frecventa pentru cut (fara gain), Q doar din knob/bubble/scroll; Q param 0.2..18.
- referința: noduri cut pana la 10 Hz si 30000 Hz. La noi: clamp 10..20000.
- Curba referința = analog 2nd-order exact (rms 0.03-0.4 dB), chiar si langa Nyquist. La noi LP 12.1k seamana cu biquad digital (bilinear), HP 9.2k cu analog (neconcludent, ±2 dB).
- Coada plata la dreapta in curba noastra (~22.6 kHz+): clamp de frecventa/dB in evaluare; referința continua sa cada.
- Umplere: referința umple de sub curba pana jos (gradient); noi umplem intre 0 dB si curba.
- Optiuni: Q prin drag vertical, extindere 10..30k, analog-matched biquad, fill sub curba, Q min 0.1.

## Implementat A-E (cut-uri)
- A: nod cut la 20*log10(Q), drag vertical = Q (0.1..18), range auto include nodul; tooltip "Q x".
- B: freq param 10..30000 (DSP clamp 0.485*sr), UI clamp 30k.
- C: Low Cut analog-matched (zero dublu in DC, castig potrivit la f0, fallback legacy >2.5 dB); curba cut continua analog peste 0.45*sr (fara coada plata).
- D: fill cut sub curba pana jos cu gradient.
- E: Q min 0.1 (param), Q efectiv cut min 0.05; popup ajutor actualizat.

## Range (16:13)
- Range max 30 dB (tier 36 scos); curba cut-ului (negativa) nu mai forteaza range-ul: se numara doar excursiile pozitive + gain-urile nodurilor + inaltimea nodului cut. Drag nod gain limitat la +-30.
- FREQ '30 Hz' deasupra knob-ului = tick-ul valorii implicite (design inspector), valoarea reala apare la hover.

## 16:19
- Bubble: drag pe freq/Q folosea e.y local - lastY ecran -> salt la 20k; acum getScreenY.
- Inspector: knob-urile arata valoarea CURENTA deasupra inelului (nu default).
- Cut: extensia peste Nyquist foloseste f0 efectiv (min(f0,0.485*sr)) -> fara cot ciudat la High Cut >20k.

## 17:10 - clip comparativ cut/shelf (rezolvat)
- Q param 0.0316..31.6 (nod cut -30..+30 dB ca referința); DSP clamp Q 0.02..40.
- High Shelf analog-matched pe tot domeniul, inclusiv colt > Nyquist (pana la 30k): boost = inversul cut-ului (acelasi f0/Q); testat nativ: eroare < 0.9 dB fata de analog.
- Low Shelf: |LS(g)| = g + |HS(-g)| -> acelasi design matched (inainte: legacy cu erori 3-20 dB peste 8 kHz).
- Cut-uri: fallback numeric (Nelder-Mead + LS numerator) cand designul inchis e slab (colt aproape/peste Nyquist, Q mic); colt real pana la 30k; HC eroare < 1.2 dB, LC < 3.4 dB (>-60 dB).
- Display: extensie analoga peste 0.45*sr si pentru High Shelf; cotul din curba cut disparut.
- Banda noua = mereu Stereo/linked/pan 0/width 100 (resetBandParams), indiferent de default-ul slotului (banda 2 era Mid din fabrica).
- Ramas: Low Shelf cu Q mare (>=4) si corner ~8k cade pe filtrul vechi (eroare ~10 dB la 20k).

## Decizie 12.12 (neimplementat, in asteptare "Implementeaza")
- Romb (Transient) si bulina (Tonal) doar contur, ~1.8 px, egale optic (varianta B: diagonala romb ~1.2 x diametrul bulinei), aceeasi marime de baza peste tot: chip-uri antet, butoane inspector (TRANS/TONAL, selector flux), noduri grafic, tooltip. Selectat = contur mai gros + halo; oprit = contur gri.
- Noduri pe grafic (mockup aprobat): romb (T) deasupra nodului, bulina (N) dedesubt, liniuta scurta de legatura; selectat = halo + contur ~2.4 px, hover = opacitate plina, neselectat = contur ~1.8 px estompat (~55%); tooltip cu romb/bulina contur + valoare in loc de "T"/"N". Romb half-diag ~1.2 x raza bulinei.
- Glow nod combinat (mockup aprobat 12.12): cauza dublului glow = cele 2 discuri pline proprii (r12 @30% + r17 @18%, PlotComponent ~909-910) + discul de selectie r16 @25% (~883). Inlocuire cu UN singur glow radial (gradient, fara treapta): neselectat r~20 @30%, hover r~22 @42%, selectat r~26 @55%; fara disc separat de selectie (selectia = contur mai gros 2.4 px + glow mai larg). Romb/bulina: neselectat 55% opacitate, hover/selectat 100%.

## 12.12 IMPLEMENTAT: romb/bulina contur egale + glow unic
- Theme.h: drawTransShape/drawTonalShape/transShapePath (romb half-diag 1.2 x raza bulinei); FIDIU_GLYPH_T/N acum ◇/○ (text: meniuri, tooltip, etichete).
- Widgets.h: chip-uri + iconite split (splitT/N/Both) contur; DynWidgets: butoane TRANS/TONAL din inspector (contur, combinat = romb+bulina).
- PlotComponent: nod combinat = un singur glow radial (r20/22/26, 30/42/55%), fara discul de selectie dublu; romb/bulina markere contur (neselectat 55%, hover/selectat 100%, selectat 2.4 px); noduri split T/N contur cu centru inchis + numarul in culoarea benzii; markere stack/preview contur.
- Ajutor EN/RO actualizat.
- Nu e verificat vizual in plugin (doar sintaxa). De urmarit: lizibilitatea numarului pe nodurile split, glyph-urile ◇/○ in fontul DM Sans (fallback).

## Fereastra compacta (decizii 12.12, neimplementat)
- Coborare dimensiuni minime (acum 1180x700): inaltime ~340-380, latime ~820.
- Mod compact automat (grafic < ~250 px): inspectorul dispare (pragul existent 250/270 px din layoutPanel, azi nu se atinge niciodata la 700 px); scara EQ se intinde: linia -R (ex. -30) chiar deasupra randului de etichete de frecventa (20, 50, 100...), nu in spatiul rezervat inspectorului (azi EQ ocupa 3%..71% din inaltimea graficului: kGainTop/kGainSpan). Tranzitie animata, histerezis.
- Mod compact: sus dispar Delta, Reset, RO/EN; jos dispare "All bands". Restul barii de jos ramane.
- In fereastra mare, fara selectie, scara ramane cea normala (fara salturi).
- Compact: inspectorul NU se afiseaza nici la click pe nod (layoutPanel iese deja inainte de show cand panelTooSmall). Apare doar la resize peste prag (si doar daca e o banda selectata), cu fade-in scurt (~160 ms); la micsorare sub prag, fade-out (~160 ms; azi hide ~90 ms). Histerezis 250/270 px pastrat.

## Umplere banda tip "perdea" (varianta B aprobata 12.12, neimplementat)
- Gradient vertical (fillBand): bell/shelf = intens langa curba (~20%, selectata ~24%) -> ~2% spre linia de 0 dB; cut = intens la curba -> ~2% jos. Margine luminoasa ~1.6 px in culoarea benzii, doar unde curba difera de 0 dB (~90% opacitate). Fara reflexie diagonala (C/D = posibil mai tarziu, doar pe banda selectata).
- Se aplica in fillBand (PlotComponent ~794) si in runs-ul GL daca exista echivalent; T/N pastreaza umplerile separate (T putin mai intens ca N).


## 12.12 - Fereastra compacta + perdea (implementat, de testat in FL)
- Fereastra minima 880x360 (era 1180x700). Mod compact cand graficul < 250 px (histereza 270): inspectorul nu apare nici la click pe nod (fade-out 160 ms, revine cu fade-in dupa resize peste prag, daca exista banda selectata).
- In compact scara EQ se intinde animat: linia -R ajunge la ~12 px deasupra marginii de jos (`compactMix`, `gainSpan()` in PlotComponent).
- Delta, Reset, RO/EN (sus) si "All bands" (jos) ascunse in compact SAU cand latimea < 1180; instanta din bara de jos se ascunde daca nu mai incape.
- Umplere "perdea" (varianta B): gradient vertical ~20 % (selectat 24 %) langa curba -> ~2 % spre linia 0 dB / marginea de jos, plus margine luminoasa 1,6 px; T mai intens decat N. Fara reflexie diagonala (C/D ramase optionale).
- Help EN+RO sincronizat.

## 12.12 - Mediu de test al utilizatorului (de retinut)
- Windows 11, scalare 100 % (si in DAW), monitor 3440 x 1440, FL Studio 48 kHz. Capturile din DAW sunt 1:1 (pixeli reali).
- Inspector (propus, neimplementat): randul power / tip / stereo (+ rand slope) si nr. banda / ‹ › / X urcate doar pe verticala (~12 px), X aproape de marginea dreapta; mockup: scratchpad/mk/mockup-inspector2.png.
- Prag dispariție inspector: marginea de sus atinge linia -R (mockup-prag.png), neimplementat.

## 12.12 - Inspector: aranjare (implementat, de testat in FL)
- BandPanel.h: `kRowUp=12`: power / tip filtru / Stereo, ‹ n › si X urcate 12 px (doar vertical); "12 dB/oct" urcat 12 px si mutat la x = marginea stanga a butonului de tip (X+38).
- Dinamica: toate controalele (Threshold, scope, sursa, Ratio, Attack, Release, glifa) +24 px la dreapta (`kDynDx`); marginea stanga a placii verzi +18 px (`kPlateL`), marginea dreapta neschimbata -> ~17 px in plus intre TONAL si placa.
- Butonul dinamicii: glifa » / « desenata vectorial (`FButton::chevronPair`, 2 chevroane ~13x11 px, linie 2 px); butonul pastreaza 26x24.
- Butonul X ramane la aceeasi distanta de marginea dreapta (13 px), doar urcat; nu a fost mutat spre stanga ca in mockup (acolo cercul era desenat prea mare).
- Neimplementat inca: pragul de disparitie a inspectorului la atingerea liniei -R (mockup-prag.png).
- Detectorul sidechain (scope + sursa) ia culoarea fluxului: Transient, Tonal sau combinat (amber), la fel ca Attack/Release.
- Prag compact/inspector: inspectorul dispare cand marginea lui de sus atinge linia -R (orice range, si Auto), revine cu histereza 14 px; inlocuieste pragul fix 250/270 px (updateCompact in PluginEditor.cpp).

## 12.12 - Modul Mini + presetari de dimensiune (implementat, de testat in FL)
- "Compact" redenumit Mini (miniUi). Latime minima 760 (era 880), inaltime minima 360.
- Mini (sau latime < 1180): raman doar Help + Delta in dreapta sus; Tema se ascunde si sub 960 px latime; Reset, RO/EN si "All bands" se ascund. Instanta din bara de jos se ascunde daca nu mai incape.
- Butonul de dimensiune: Mini (800 x 440) / Mediu (55 % x 65 % din ecran, min 1000 x 660) / Mare (75 % x 80 %, min 1440 x 900) / Ecran complet (ecranul minus 16 x 48 px), toate calculate din zona utilizabila a ecranului pe care se afla fereastra (nu valori fixe pe monitor), limitate la min/max.
- La deschidere, dimensiunea salvata este limitata la ecranul principal.
- Help EN+RO actualizat.
- Mediu = 1180 x 656 px (masurat 1:1 din captura utilizatorului: zona pluginului x 12..1191, y 33..688 in FL), limitat la zona utilizabila a ecranului; nu mai e procent din ecran. Mini, Mare si Ecran complet raman calculate din ecran. La 656 px inaltime inspectorul abia incape (pragul Mini ~620).
- Mare = 1381 x 776 px (masurat 1:1 din captura utilizatorului: chenar x 16..1398, y 36..813), limitat la zona utilizabila a ecranului. Mini si Ecran complet raman calculate din ecran.

## 12.12 12:35 - Validate de utilizator (testate in FL)
- Modul Mini, Delta in locul Temei, latime minima 760 px, presetari Mini / Mediu / Mare / Ecran complet.
- Umplerea "perdea" a benzilor.
- Aranjarea inspectorului: randuri urcate, "12 dB/oct" aliniat, dinamica impinsa la dreapta, sagetile » mai mari, detectorul sidechain in culoarea fluxului.
- Ramase de testat: cut-uri (Q drag, 10-30 kHz, curbe analoge), shelf-uri, romb/bulina contur + glow unic, bandă noua pe Stereo.

## 12.12 12:40 - Dimensiune implicita + scalarea interfetei
- Dimensiune implicita la prima deschidere = Mediu 1180 x 656 (kW/kH), limitata la ecran. Dimensiunile deja salvate nu se schimba.
- Scalarea interfetei (de implementat dupa mockup, mockup-scalare.png): setare "Scalare interfata" Auto / 100 / 125 / 150 / 175 / 200 %; scaleaza tot chrome-ul (butoane, text, inspector, bare, popovere, bubble), graficul ocupa restul; Auto din inaltimea zonei utile a ecranului (logica JUCE): 1080 -> 100 %, 1440 -> 125 %, 2160 -> 200 %; pragul Mini si presetarile in pixeli logici (fereastra / scala).

## 12.12 12:50 - Scalarea interfetei (implementat, de testat in FL)
- UiPrefs.uiScalePct (0 = Auto, 100..200), salvat in ui_v204.xml. Meniul butonului de dimensiune: presetari + sectiunea "Interface scale" (Auto (x %), 100/125/150/175/200 %).
- Auto din inaltimea utila a ecranului (pixeli logici): < 1600 -> 100 %, < 2000 -> 125 %, < 2600 -> 150 %, altfel 200 %; niciodata sub 100 %. Pe ecranul utilizatorului (1440) Auto = 100 %.
- Radacina interfetei: root = fereastra / scala, desenata printr-o transformare scale (scene.rootScale pentru GL); latimea/inaltimea minima = min x scala; dimensiunea implicita si presetarile Mini/Mediu/Mare se inmultesc cu scala; Ecran complet din ecran.
- La schimbarea scalei fereastra se redimensioneaza cu raportul noii/vechii scale (layout-ul ramane acelasi).
- De urmarit la test: popovere, bubble, tooltip, hit-testing si GL la scala > 100 %; viteza drag-ului in bubble (foloseste coordonate ecran).

## 12.12 13:00 - Presetari, Help, iconite tip filtru (implementat, de testat in FL)
- Selector preset: sagetile ‹ › desenate vectorial (inaltime ~14 px, linie 2,4 px), butoanele raman 28 x 28; textul numelui presetului 14 px (`FButton::fontSize`).
- Browser de preseturi: text 14 px, randuri 30 px, cautare 14 px. Help: titlu 15 px, text 14 px, etichete de sectiune 11,5 px.
- Iconite tip filtru (icons::shape): Bell, Low Shelf, High Shelf (furci: ramura de boost + cut se unesc in linia plata), Low Cut, High Cut, Notch (Y); desenate in caseta 26 x 20, folosite in butonul de tip din inspector, in bubble si in meniuri.
- Ordinea in toate meniurile de tip (inspector, bubble, click dreapta -> Shape): Bell, Low Shelf, Low Cut, High Shelf, High Cut, Notch. Meniul "Shape" din click dreapta are acum si iconite.
- Iconitele sunt desenate dupa o imagine de 23 x 129 px; daca utilizatorul trimite un original mai mare, se potrivesc 1:1.

## 12.12 13:10 - Meniu de preseturi cu submeniuri (implementat, de testat in FL)
- Click pe numele presetului (PluginEditor::showPresetMenu): Default (nume fara categorie) direct, apoi 15 submeniuri de categorie (20 preseturi fiecare, fara prefix; categoria presetului curent bifata, presetul bifat), User (submeniu cu presetele salvate, sau "(inca niciun preset al tau)") si "Browse / Search..." care deschide browserul vechi. Sagetile ‹ › neschimbate.
- Help EN+RO actualizat.

## 12.12 13:30 - Cursor
- Doar mana (PointingHand) difera de cursorul sistemului: butoane active (FButton::getMouseCursor; dezactivate = cursor sistem), selectoare pe segmente, noduri/markere in grafic; Spectrum Grab pastreaza mana care trage. Eliminate: sageata sus-jos pe knob-uri / Threshold / zona de sub grafic, cruce la Sketch, mana pe Ratio.

## 2026-12-12 13:40 - Iconite tip filtru mai mari in meniuri (varianta B)
- Cauza: iconita era micsorata de doua ori (drawWithin in zona 26x16 + transformul 0.5 al DrawableImage) => ~8x5 px.
- Acum: imagine 136x80 px fara transform (34x20 px in meniu), rand 28 px, text 13 px; latimea meniului creste cu gutter-ul iconitei. Rand-iconita recunoscut prin marker '\x01' in text (LookAndFeel), functie comuna icons::setShapeMenuItem folosita de inspector, bubble si submeniul Shape din click dreapta.

## 2026-12-12 14:20 - Curbe analogice ca la referința (High Cut bump, Low Cut cot, Bell/Notch/Shelf aproape de Nyquist)
- DSP (DynamicSplitBand.h, Biquad64::update): fit numeric al curbei analogice (Nelder-Mead pe pol + numarator prin cele mai mici patrate) cand coltul trece de: High Cut 0.25*sr, Low Cut 0.30*sr, Bell/Shelf/Notch 0.12*sr (12 / 14.4 / 5.8 kHz la 48 kHz). Noua fitGeneral() (Bell, Notch, Low/High Shelf) langa fitCut(); acceptata doar daca e sub 3 dB de ideal, altfel ramane designul vechi.
- Cache de fit: aceiasi parametri => aceiasi coeficienti (cache per filtru + memo per thread pentru L/R si T/N); fitGeneral porneste "cald" din solutia anterioara. Actualizarea coeficientilor pentru benzi cu colt > 0.12*sr se face la 64 de esantioane (in loc de 8). ~31 us/fit.
- Masurat (48 kHz, Q 1-4, +-6/12 dB): High Cut 18-20 kHz de la +1.2 dB bump la <0.25 dB; Low Cut 22-23 kHz de la 1 dB la <0.25 dB; Bell colt 10-14 kHz de la 3-5 dB la <0.7 dB (17-19 kHz Q4 ramane ~2.4 dB); Notch colt 14-21 kHz de la 5-13 dB la <2.1 dB (de regula <0.5); Low/High Shelf colt 10-14 kHz Q4 de la 5-8 dB la <1.3 dB. Ramas: Low Shelf Q4 -12 dB cu colt 26 kHz ~6 dB (colt peste Nyquist, rezonant).
- Afisaj (UI/EqMath.h, magDb): Low/High Cut (Natural/Linear) = curba analogica ideala, cu trecere lina de la raspunsul filtrului la analog intre 0.30 si 0.45*sr => fara cot in panta (inainte salt la 0.45*sr).

## 2026-12-12 14:35 - Meniurile folosesc LookAndFeel-ul plugin-ului (iconite tip filtru + patratel)
- Cauza: meniurile sunt copii ai editorului (pentru GL), dar LookAndFeel-ul era setat doar pe root => meniurile cadeau pe LookAndFeel-ul implicit JUCE (randuri gri, iconita mica, caracterul-marker \x01 desenat ca patratel).
- Fix: editorul isi seteaza propriul LookAndFeel (anulat in destructor) si showMenuIn() il da fiecarui meniu (PopupMenu::setLookAndFeel dupa parintele din Options). Toate meniurile au acum stilul propriu (frosted, randuri compacte); meniurile de tip filtru: iconita 34x20, rand 28, text 13, fara patratel.

## 2026-12-12 15:40 — Q referința (0.707 pe toate), bubble nod, font meniuri
- Q afișat 1.00 = Q real 0.7071 la TOATE tipurile (Bell, shelf-uri, Notch; cut-urile aveau deja). Procesor + EqMath (inclusiv extensia High Shelf). Preseturi din fabrică, plan analizor și Spectrum Grab convertite (Q×√2) ca sunetul să rămână identic; stări/preseturi utilizator vechi migrate o dată (atribut `qHalf`, funcția migrateQHalf).
- Bubble nod: dimensiune referința (124×54), culoare = meniul click dreapta (#121317 89 %), fără tentă de bandă; pointer doar când e deasupra nodului (dedesubt fără pointer, gap 21 px); rămâne vizibil și urmărește nodul în timpul drag-ului (click-through).
- Font meniuri 12 → 13.5 (rânduri 22 → 24; rânduri cu icon 13 → 14, 28 → 30). Se aplică meniurilor click dreapta, dropdown-urilor din inspector și bubble-ului.
- Ajutor EN+RO actualizat (secțiune nouă „Scara Q", bubble).
- De testat în FL: sunetul presetelor vechi identic, Q 1.00 la shelf = curbă ca referința, bubble în timpul drag-ului, mărimea fontului.

## 2026-12-12 15:50 — Help: zoom text
- Ctrl/Cmd + roata mouse-ului în Help schimbă mărimea textului (70–180 %, pas 8 %), poziția de citire se păstrează; valoarea rămâne cât timp pluginul e încărcat. Adăugat și în tab-ul Scurtături (EN+RO).

## 2026-12-12 16:20 — Curbe continuate dincolo de Nyquist (Bell, Notch, Low/High Shelf)
- Afișaj: sub 0,30·sr = răspunsul real al filtrului audio; între 0,30 și 0,45·sr trecere (smootherstep gradul 5, axă log, în dB, floor −96 dB); peste 0,45·sr = prototipul analogic cu același aranjament de trepte ca CascadedFilter64 (`stackAnalyticDb`). Dispare platoul 24–30 kHz. Doar afișajul; sunetul neschimbat.
- Măsurat (sr 48 kHz): Bell +30 dB @13,47 kHz Q 1.00: 19,44 / 16,20 / 13,14 dB la 20 / 24 / 30 kHz (referința: 19,6 / 16,3 / 13,2). Notch 15/18/21 kHz: fără NaN, fără salt, diferența față de analog <0,6 dB la 14–16 kHz. Shelf-uri și Bell pante mari: pas max <0,5 dB / 1 %.
- Ajutorul EN actualizat (propoziție la Noduri Low/High Cut). Vicanek: nu aplicat (de testat separat).

## 2026-12-12 16:55 — Fit numeric pentru tăieturi adânci (Bell −30 dB cu colț înalt)
- Cauză „umărul" la 17–20 kHz: pentru Bell −30 dB la 11,8–19 kHz cel mai bun fit de ordin 2 are eroare ~3,2–3,7 dB, deci era respins de pragul de 3 dB și filtrul cădea pe designul vechi (eroare 9 dB la 20 kHz, ajungea la 0 dB la Nyquist). Praguri: accept < 8 dB (față de 9 dB design vechi), restart-uri la start rece (6 puncte) doar dacă primul rezultat > 4,5 dB.
- Măsurat: 0 / 700 fit-uri respinse (Bell, shelf-uri, Notch, Q 0,3–4, gain −30..+30, f0 3–21 kHz); sweep f0: medie 31 µs, max 157 µs/apel; Bell −30 dB @11,8 kHz: la 20 kHz −18,6 dB față de −17,0 analog (înainte −8,3), afișaj fără umăr.
- De urmărit în FL: umplerea benzii dincolo de ~17 kHz (captura Bell 12,5 kHz) — în cod umplerea merge până la marginea dreaptă; dacă se vede tăiată, e nevoie de captură de aproape.

## 2026-12-12 17:20 — Fit numeric și pentru corturi joase (umărul la 15–20 kHz)
- Din capturile mari: pe Bell cu f0 sub 5,76 kHz (ex. −30 dB @4 kHz, +30 dB @2,3 / 4,9 kHz) apărea un umăr la 15–20 kHz, pentru că filtrul audio folosea forma închisă (abatere față de analog până la 5–11 dB la ±30 dB), iar afișajul trecea de la el la curba analogică.
- Acum fit-ul numeric se folosește de la 0,02·sr (≈960 Hz) pentru Bell / shelf-uri / Notch (era 0,12·sr). Abaterea maximă față de analog (8–23 kHz, Q 0,5–4, ±3..30 dB): Bell 0,6 / 0,6 / 1,6 / 2,2 / 2,3 dB la f0 800 / 1500 / 2300 / 3500 / 5000 Hz (înainte 0,6 / 3,2 / 5,4 / 8,1 / 10,3); shelf-uri ≤0,7 dB (înainte 4,9); Notch ≤0,3 dB (înainte 2,1).
- Cost CPU: coeficienții benzilor cu colț 0,02–0,12·sr se actualizează la 16 eșantioane (nu 8); fit mediu 31 µs / apel, max 387 µs în sweep.
- De verificat în FL: sunetul benzilor 1–5 kHz cu gain mare (curbă mai aproape de referință), consum CPU la mișcarea nodurilor.

## 2026-12-12 17:35 — Afișaj: curba analogică pură de la ~12 kHz (Bell, Notch, shelf-uri)
- Trecerea de la răspunsul filtrului audio la prototipul analogic se face acum între 0,18 și 0,25·sr (8,6–12 kHz la 48 kHz), nu între 0,30 și 0,45·sr. Dispare cotitura de la 14–18 kHz la Bell +30 dB cu frecvența peste ~5 kHz. Peste 12 kHz afișajul este curba ideală (ca în referința); în sunet diferența față de ea rămâne ≤ ~2,3 dB la ±30 dB.
- Măsurat: Bell +30 dB @13,47 kHz: 19,47 / 16,20 / 13,14 dB la 20 / 24 / 30 kHz (referința 19,6 / 16,3 / 13,2); a doua diferență maximă pe 216 cazuri (Bell, shelf-uri, f0 1–23,5 kHz, ±12/30 dB, Q 0,7–2) = 0,18 dB / pas de 0,4 %.

## 17:50 - NOTAT (neimplementat): meniul de tip filtru din fereastra plutitoare a nodului
- Dropdown-ul de tip din bubble (cel cu pătrățele/checkbox lângă nume) să arate ca meniul de tip din Inspector: iconiță de formă + nume, bifă ✓ doar la tipul curent, fără pătrățele, aceeași dimensiune/spațiere a rândurilor.
- Ordine: Bell, Low Shelf, Low Cut, High Shelf, High Cut, Notch.

## 17:58 - NOTAT (neimplementat): dublu click în Inspector = introducere valoare, reset pe Ctrl + click dreapta
- În Inspector, dublu click pe controale (knob-uri, slidere, câmpuri) deschide câmpul de introducere a valorii, în loc să reseteze la default.
- Resetarea la default trece pe Ctrl + click dreapta, unde Ctrl + click dreapta nu are altă funcție.
- Acum resetul este pe dublu click și pe Alt/Cmd + click (Widgets.h, DynWidgets.h). Actualizat și Help (EN+RO) când se implementează.

## 18:10 - IMPLEMENTAT
- Meniul de tip filtru din bubble: primea doar o zonă țintă, fără componentă țintă, deci cădea pe stilul implicit JUCE (pătrățele, rânduri mici). Acum `withTargetComponent(this)` → același look-and-feel ca meniul din Inspector (iconițe, bifă, font/rânduri).
- Inspector: dublu click pe knob (FKnob) și pe knob-ul de gain dinamic (FGainKnob, inel sau corp) deschide introducerea valorii. Threshold și Ratio nu au câmp de text, deci păstrează dublu click = reset.
- Reset la default: Ctrl + click dreapta pe knob-uri, gain dinamic, Threshold și Ratio (Alt/Cmd + click rămâne). Centre-Auto: reset = Auto.
- Help: rândurile din Shortcuts actualizate (EN+RO).

## 18:15 - Verificare meniuri pe stilul implicit JUCE
- Toate PopupMenu-urile trec prin showMenuIn (LnF luat de la părinte/țintă). Singurul care cădea pe stilul implicit era meniul de tip din bubble (reparat 18:10). Meniurile din plot au părinte = editorul, restul au componentă țintă.
- Fereastra "Save preset" (AlertWindow, fereastră separată) nu avea LnF: acum primește LnF-ul pluginului (fundal, text, butoane, câmp).

## 18:20 - Text meniuri mai mare
- Font meniuri 13.5 → 15 (rânduri cu iconiță 14 → 15.5), rânduri 24 → 27 px (cu iconiță 30 → 32), shortcut 10.5 → 11.5.

## 18:20 - NOTAT (neimplementat): scara EQ ca în referința (măsurat din filmarea utilizatorului)
- referința (scara de 3 dB, nod tras): crește la 6 dB la ≈ +3,24 dB (scara × 1,08; la +3,22 încă 3 dB), revine la 3 dB la ≈ +3,0 dB (la +3,02 încă 6 dB, la +2,96 deja 3 dB). Între 3,0 și 3,24 rămâne scara curentă (histerezis mic).
- La noi (PlotComponent::targetRange): alege cea mai mică scară R cu R ≥ 1,08 × max, deci crește de la +2,78 dB pentru 3 dB: prea devreme.
- De făcut: prag de creștere = scara curentă × 1,08; prag de revenire = scara inferioară (exact); stare/histerezis între ele; valabil la 3, 6, 12, 30 dB; simetric pe valori negative (valoare absolută; partea negativă neverificată în referința).
- Opțional: opțiune "Auto-Adjust Display Range" on/off ca în meniul Help din referință.

## 18:35 - NOTAT (neimplementat): sensibilitatea tragerii pe knob-uri ca în referința (măsurat din 2 filmări)
- referința normal: FREQ ≈ 0,035 octave/px (20 Hz-20 kHz ≈ 285 px); GAIN ≈ 0,014 dB/px (scara de 3 dB; posibil dependent de scara afișată, neconfirmat).
- referința cu Shift: FREQ ≈ 0,006 oct/px, GAIN ≈ 0,0023 dB/px, adică ≈ 1:6 față de normal.
- La noi: FKnob/FGainKnob sens = 170 px pe tot intervalul (Shift 700, doar ÷4,1), pe norm, cu curba skew la frecvență. Gain ≈ 0,35 dB/px (~25× prea mare).
- De făcut: reglaj pe pixel (frecvență în octave/px, gain în dB/px), Shift ÷6; și Q și celelalte knob-uri (dinamică: Threshold, Ratio, Range, Attack, Release etc.) aduse la aceeași sensibilitate relativă ca în referința (Q, Attack, Release, Threshold nemăsurate încă, de calibrat față de referință).
- Gain legat de scara afișată: doar dacă se confirmă.

## 18:50 - IMPLEMENTAT: categoria Templates (Flat 5 / 6 / 7)
- 3 presete noi la sfârșitul listei (indicii vechi nu se mută): "Templates - Flat 5/6/7". Respectiv 5, 6, 7 benzi deja pe grafic, 0 dB: Low Shelf la prima, High Shelf la ultima, Bell-uri între ele, Q afișat 1.00.
- Frecvențe: Flat 5 = 80 / 300 / 1k / 3,5k / 10k; Flat 6 = 60 / 200 / 600 / 1,8k / 5k / 12k; Flat 7 = 50 / 150 / 400 / 1k / 2,5k / 6k / 13k Hz. Sursă Master, ca Default.
- Total 304 presete (tooltip actualizat), Help (EN+RO) actualizat. Verificat în harness: 304 intrări, tipuri/frecvențe corecte.

## 19:00 - IMPLEMENTAT (tot ce era notat)
- Scara EQ ca în referința (PlotComponent::targetRange): treapta crește când valoarea depășește treapta curentă × 1,08 (3 dB → la +3,24), revine exact la treapta inferioară (+3,0); histerezis cu `rangeTier`; simetric (valoare absolută). Opțiune nouă "Ajustare automată a scalei" (Auto-Adjust Display Range) în meniul de plajă: oprită, plajele fixe nu se mai extind. Salvată în ui_v204.xml (`autoRange`).
- Sensibilitate knob-uri (Widgets.h: kDragOctPerPx 0,035 / kDragNormPx 285 / kDragGainPx 214 / kDragFine 1/6): FKnob = log 0,035 oct/px pentru parametri cu raport ≥100 (Freq, Q, Attack, Release), altfel 285 px pe tot parcursul; FGainKnob: gain = plajă afișată / 214 dB/px (gDisplayRange setat din tick), inelul dinamic 285 px; Shift ÷6 peste tot. Reglaj incremental (fără salt la apăsarea/eliberarea Shift).
- Meniu preseturi: "Salvează" (suprascrie presetul de utilizator activ; activ doar dacă există) și "Salvează ca..." (fereastra de nume, cu LnF-ul pluginului).
- Help actualizat (EN+RO): scala, preseturi/Save, noua intrare "Sensibilitatea knob-urilor". Neimplementat: Threshold/Ratio (slidere absolute, neschimbate), Q/Attack/Release calibrate prin regula generală, nu măsurate în referința.

## 19:15 - NOTAT (neimplementat): scara EQ / chip / metre ca în referința (comparat din filmarea utilizatorului)
Măsurat (ferestre de 1390 px): referința: 0 dB al scalei gri la y=82, -120 la 1262, ~98 px/10 dB, barele de la ~88 până la ~1355 (≈ -129 dB), 2 bare subțiri (~8 px). EQ ±12: +12 la y=82 (aliniat cu "0 dB" al analizorului), 0 la 623, -12 la 1163 (45 px/dB), ≈190 px sub -12 pentru panou; chip-ul de plajă lângă scară, pe rândul lui +12. La noi: 0 dB gri la 135, -120 la 1332, ~100 px/10 dB, bare până la ≈ -121; +12 la 150, 0 la 570, -12 la 990 (35 px/dB), ≈355 px liberi sub -12 (kGainTop 0,03, fund 0,71).
Decizii:
1. DA: scara EQ mărită: +R aproape de "0 dB" al scalei gri, -R la ~85% din înălțime (≈45 px/dB la 12 dB), panoul benzii rămâne sub linia -R.
2. DA: chip-ul "12 dB" lângă scară, aliniat cu linia +R.
3. Metrele coboară până jos (≈ -129 dB ca la referința), 4 bare (IN și OUT stânga/dreapta) ceva mai subțiri, gradientul actual păstrat (verde → galben → portocaliu → coral).
4. NU acum: toolbar-ul peste grafic (de reevaluat mai târziu).
- Completare 19:16 (notat): chip-ul de plajă ("12 dB") ÎNLOCUIEȘTE eticheta +R din vârful scalei (exact ca în referința: acolo nu mai apare "+12", ci chip-ul, pe linia +R, lângă scară). Metrele prelungite exact ca la referința: de la "0 dB" (y≈88 față de eticheta 0 la 82) până jos la marginea graficului (≈ -129 dB), 4 bare ceva mai subțiri, gradient păstrat.
- Completare 19:18 (notat): chip-ul "12 dB", eticheta "0" a scalei gri (analizor) și linia +R a scalei EQ stau pe ACELAȘI rând, la același y (ca în referința: y≈82 pentru toate trei).

## 19:40 - IMPLEMENTAT: scara EQ / chip / metre ca în referința
- PlotComponent: scara de câștig în pixeli: linia +R la kSpecTopPx (22 px, același y cu "0" gri), linia -R la 190 px deasupra marginii de jos (kBelowPx, + banda de pian când e vizibilă); modul compact neschimbat (-R la 12 px de margine). yOf/dbOf rescrise; rangeBottomYNormal după noua regulă. Mini-mode: acum când spațiul +R..-R < 340 px (histerezis 354), în loc de testul pe 71%.
- kSpecBotPx 16 → 88: "-120 dB" la 88 px de margine, barele continuă până jos (≈ -129 dB), analizorul se comprimă ~5%.
- Chip-ul "12 dB": centrat pe rândul lui "0" gri / +R, în coloana etichetelor portocalii (eticheta +R nu mai apare, regula exista deja); 54×22 px.
- Metre: 4 bare 7 → 6 px, pas 8 → 7 px, gradientul păstrat.
- Help actualizat (EN+RO). Neimplementat (la cerere): toolbar peste grafic.
- Neverificat vizual (fără rulare în FL): de urmărit panoul benzii față de linia -R, nodurile lângă +R (y=22), spectrul comprimat.

## 19:40 - IMPLEMENTAT: indicatorul de nivel din Threshold (FThreshSlider)
- Netezire doar pe afișaj: atac ~40 ms, eliberare ~150 ms (în refresh(), nu atinge detectorul audio).
- Gradient în stilul referința: verde închis jos, verde-gălbui la mijloc, portocaliu aproape de vârf, roșu închis sus.
- Nu s-a făcut: calibrarea scalei (nivelul pe care îl arată bara față de referință): necesită filmarea de calibrare cu un ton constant.

## 19:40 - NOTAT (neimplementat): Make Dynamic ca în referința
- În referința, "Make Dynamic" setează automat Dynamic Range la -1,5 dB. La noi: -6 dB, în meniul nodului "Make Dynamic" (PlotComponent ~r.1469, când |range| < 1) și la un nod nou creat dinamic (~r.1292). De schimbat la -1,5 dB (de confirmat dacă și pentru nodul nou dinamic).

## 19:45 - IMPLEMENTAT: Make Dynamic = Range -1,5 dB (ca în referința)
- "Make Dynamic" din meniul nodului (dacă |Range| < 1 dB) și un nod nou creat dinamic: Range -1,5 dB în loc de -6 dB.

## 20:00 - NOTAT (neimplementat): introducerea valorii la dublu click
- Câmpul trebuie să afișeze valoarea CURENTĂ (nu 0 sau minimul), să aștepte până se tastează o valoare și se apasă Enter, abia apoi se aplică. Click în afara câmpului sau ESC = renunță, valoarea rămâne cea curentă.
- Acum (de corectat): la pierderea focusului valoarea se APLICĂ (FKnob/FGainKnob::textEditorFocusLost → deferFinish(true)); trebuie anulare (deferFinish(false)). De verificat de ce apare 0 / minim: probabil primul click al dublu-clickului pornește un drag sau textul nu e selectat și se aplică un text gol/parțial; câmpul de editare al knob-ului gain dinamic (inel/corp) afișează valoarea celui activ.
- Verificat și pentru celelalte câmpuri de editare din Inspector și bubble (freq/Q: finish(true) la focus lost, la fel de schimbat în anulare).

## 20:05 - NOTAT (neimplementat): ștergerea presetelor de utilizator
- Posibilitate de a șterge presetele create de utilizator (fișierele .xml din folderul de preseturi de utilizator), NU cele din fabrică. Loc propus: browserul de preseturi (clic dreapta pe un preset de utilizator → "Șterge" sau buton; cu confirmare) și opțional în meniul rapid. Presetele de fabrică nu oferă opțiunea. Dacă se șterge presetul activ, numele rămâne ca "modificat"/fără fișier. Listele (meniu, browser, contor) se reîmprospătează după ștergere.

## 20:10 - NOTAT (neimplementat): săgeți mici pe inelul de Dynamic Range
- Pe inelul de dynamic range al knob-ului de gain (FGainKnob), două săgeți mici, una lângă alta, chiar pe inel (mânerul de range, ca marcajul din referință). Se șterge valoarea afișată deasupra (textul de tip "0.0 dB" / valoarea range-ului din partea de sus a knob-ului). De confirmat: dacă "valoarea de deasupra" e cea a range-ului sau a gain-ului; valoarea rămâne vizibilă în balonul de la hover și în câmpul de introducere de la dublu click.
- Precizare 20:12: săgețile au forma "<|>" (două triunghiuri mici, stânga și dreapta, cu o liniuță verticală între ele), așezate pe inelul de dynamic range; valoarea afișată deasupra knob-ului dispare complet (rămâne în balon la hover și în câmpul de la dublu click).

## 20:32 - Inel Dynamic Range / GR (NOTAT, neimplementat)
- Culoare GR live: portocaliu aprins (~#ff8a1f), diferit de Tonal / Transient / T+N / dinamica verde.
- Inel (ca la referința): ~8 px grosime; rosu viu = valoarea Dynamic Range (de la 12 o'clock la capatul range-ului, stanga=compresie, dreapta=expansiune); rosu inchis = restul pana la +-30 dB; GR live portocaliu peste, in interiorul range-ului.
- "<|>" la 12 o'clock pe inel; dispare valoarea afisata deasupra.
- Knob + inel ~+15 % (fata ~33, inel ~44 px).
- Pe grafic: sagetile mici ▲▼ la varful zonei verzi, in punctul range-ului (verific ce exista acum).

## 20:55 - Inel Dynamic Range / GR referința (IMPLEMENTAT)
- FGainKnob: inel 8 px (r 34..42), fata r 31, rosu viu cu gradient (tern la 12, intens la capat) pana la Range, rosu inchis pana la +-30 dB, GR portocaliu (#ff8a1f) 7 px lipit de fata, maner "<|>" la 12 o'clock, fara valoarea de deasupra.
- BandPanel: knob 84 px latime; G1 split 371 -> 377; butoanele power mutate (G0-48 / G1+28, y 14).
- PlotComponent: marker de range pe grafic = triunghiuri mici sus/jos (in loc de bara orizontala).
- Help EN+RO actualizat (inel rosu, portocaliu = GR).
- De verificat in FL: proportii fata/inel, suprapunere cu butoanele power, GR lipit de knob.

## 21:15 - Toolbar cu placi (pasul 1, IMPLEMENTAT)
- Placa preset (ingustata, max 240 px) si placa dreapta (Help + roata setari) cu laturi inclinate, ca la referința; placa brand ramane.
- Undo/Redo/A/B/Copy raman libere intre placa brand si placa preset.
- Chipurile Transient/Tonal/Mask/Solo in bara de sus, intre placa preset si placa dreapta, cand incap; altfel raman pe grafic ca inainte (hint-ul se muta corespunzator).
- Reset scos (presetul Default ramane). Delta mutat in bara de jos, dupa HF.
- Theme + RO/EN inlocuite de roata zimtata (meniu in stilul meniului de preseturi: Tema, Limba). bTheme ramane invizibil doar ca ancora pentru popover-ul Alt+roata.
- Fullscreen / size ramane in bara de jos (nu s-a mutat).
- Pasul 3 (grafic pana la y=0 sub placi) NU e facut; asteapta confirmare dupa FL.
- 21:25 Corectie: placa preset max 240 px (era 300) ca sa incapa chipurile Transient/Tonal/Mask in bara de sus la ~1350 px latime; Solo apare doar cand exista solo activ (ca inainte).

## 21:38 - Limita ▲▼ pe grafic (NOTAT, neimplementat)
- Markerul de range (▲▼, gain +- range) de pe grafic nu trebuie sa depaseasca +30 dB / -30 dB: pozitia lui se limiteaza la [-30, +30] dB (acum se limiteaza doar la curRange*8 in PlotComponent.h, dynInd, yCap).

## 21:55 - Implementat: introducere valoare, stergere preseturi, limita ▲▼
- Dublu-click = camp cu valoarea CURENTA (niciodata o eticheta gen "Auto"); Enter aplica; ESC sau click in afara campului ANULEAZA (FKnob, FGainKnob, NodeBubble).
- Stergere preseturi user: meniul de preseturi > User > "Sterge..." (lista, cu confirmare) si click dreapta pe un preset user in browser > "Sterge" (cu confirmare). Click dreapta pe un preset din fabrica nu face nimic. FidiuSplitEQAudioProcessor::deleteUserPreset accepta doar fisiere .xml din folderul user.
- Marker ▲▼ pe grafic limitat la +-30 dB.
- Help Preseturi actualizat EN+RO.

## 22:30 - Implementat: indicator Threshold (calibrare referința) + pasul 3 toolbar
- Level light al sliderului Threshold: scara liniara, gol la -85 dB, plin la -24 dB (masurat pe referința: -52 dB ~56 %, -40 ~75 %, -30 ~90 %); urcare rapida (~25 ms), mentinere ~1.8 s dupa disparitia semnalului, apoi cadere ~0.3 s (tau 100 ms). Scara pozitiei pragului (tOf) neschimbata. De confirmat in FL cu sinus 1 kHz la -30 dBFS (tinta ~90 %); daca difera, ajustez offsetul.
- Pasul 3 (varianta prudenta): graficul NU isi muta originea; liniile verticale ale grilei se prelungesc in banda de sus (PlotComponent::drawHeaderGrid + liniile din drawGrid pornesc de sus), iar linia de margine de sub header a fost scoasa, deci graficul pare continuu sub placi. Inaltimea utila a scalei dB neschimbata.

## 22:50 - About + placa logo mai ingusta (NOTAT, neimplementat)
- Versiunea (v2.0.4) iese de pe placa cu logo si se muta intr-o sectiune noua din Help numita "About" (EN) / "Despre" (RO), care arata versiunea Split EQ.
- Placa cu logo se restrange (fara textul de versiune; poate si fara "by Fidiu Audio" daca nu mai incape/trebuie).
- Toate elementele din toolbar (Undo/Redo/A/B/Copy, placa preset etc.) se muta spre stanga, in spatiul eliberat; chipurile Transient/Tonal/Mask raman intre placa preset si placa dreapta.

## 23:03 - Toolbar final (DESIGN APROBAT, neimplementat)
- Doar placa logo ramane (latime ~170 px, plutitoare ~8 px de margine, toate colturile rotunjite, latura dreapta oblica si usor concava, voal auriu-albastru, logo + "Split EQ" + "by Fidiu Audio").
- Placa de preset si placa din dreapta dispar: presetul = camp cu margine fina, `‹ nume ›`; setari (roata) apoi Help la capatul din dreapta; Undo/Redo/A/B/Copy si chipurile Transient/Tonal/Masking mutate spre stanga.
- v2.0.4 trece in Help > About ("Despre").
- Mockup final: logo8.png.

## 23:25 - Implementat: performanta (A, B, C) + toolbar final
- A) Cache pentru curbele benzilor (PlotComponent::bandCurve): raspunsul unei benzi se recalculeaza doar cand se schimba parametrii ei / grila de coloane / sr / HF. Inainte: toate benzile x 2 fluxuri x coloane la fiecare tick de 60 Hz (~8 ms cu 24 benzi, masurat izolat).
- B) Repaint-ul graficului nu mai e necondiționat la 60 Hz: 60 Hz cand se misca ceva (hover, drag, animatii, dinamica live), altfel 30 Hz (CPU cu audio) sau 15 Hz (repaus / GPU).
- C) Editor ascuns (tab schimbat, fereastra minimizata/acoperita): timer-ul UI trece la ~8 Hz si nu face nicio munca; reia la 60 Hz cand redevine vizibil.
- D) (audio: procesorul) NU s-a facut, la cerere.
- Toolbar: placa logo noua (170 px, plutitoare, colturi rotunjite, latura dreapta oblica concava, voal auriu-albastru, "by Fidiu Audio", fara versiune); placile de preset si dreapta eliminate; preset = camp cu margine fina; Undo/Redo/A/B/Copy + preset + chipuri mutate spre stanga; dreapta: roata setari apoi Help la capat.
- Help: tab nou "About" / "Despre" (versiunea 2.0.4, nr. preseturi, format).

## 23:15 - Dynamic Range setabil pe grafic (NOTAT, neimplementat)
- Dynamic Range sa se poata seta si direct pe grafic (tragand markerul ▲▼ de la capatul range-ului, ca in referința), nu doar din fereastra inspector. Limita +-30 dB ramane. De lamurit la implementare: tragere verticala a markerului, valoare live in balon, undo/commit, cursor / hover pe marker, comportament la nod combinat (ambele fluxuri).

## 12.12 23:45 - Optimizare audio (A + C)
- A: dinamica benzilor: fara sqrt in detector (10*log10(E)); actualizarea coeficientilor doar pentru fluxul ale carui gain s-a schimbat (Transient/Tonal separat, imagine/freq doar la schimbare de freq/Q), prag 1e-3 dB. Benchmark izolat: 24 benzi dinamice 107% -> 18% dintr-un nucleu (panta mica), 200% -> 33% (panta mare).
- C: analizorul de spectru se opreste (setActive false) cand editorul e ascuns.
- Ramas: B (reproiectare kernel Linear Phase pe mai multe blocuri / alt thread), contor de timp pe bloc in About/Diagnostics.

## 12.12 23:59 - Optimizare audio, runda 2 (dupa clip FL Performance monitor)
- Clip FL (2 benzi, 1 dinamica): Split EQ 1.7-3.4 % vs referința 0.1-0.3 %. Cost constant (Peak ~ Time), fara spike-uri.
- Actualizarea coeficientilor la modificari doar de gain (dinamica): la 32 esantioane (inainte 8). Flush denormal pe benzile dezactivate.
- Benchmark izolat, 2 benzi (1 dinamica): ~1.4 % nucleu; 24 benzi dezactivate ~0.5 %; banda dinamica ~0.6 %. Costul ramas e distribuit (detector log10, biquad double, bucla pe 24 benzi).
- Idei ramase: biquad float/SIMD, detector decimat 1:2-1:4, sarit complet benzile dezactivate dupa fade, Linear Phase B.

## 13.12 07:30 - Optimizari audio (rest) - evaluate, nu toate pastrate
- Detector decimat 1:4: implementat si masurat, castig neglijabil (log10 din detector e mica fata de restul; masuratorile pe masina de test au zgomot ~10-20 %) -> REVERTIT, ramane per-sample.
- Biquad float/SIMD: NU facut (precizie float insuficienta la frecvente joase / Q mare; risc audibil).
- Benzi dezactivate: calea de iesire rapida exista deja; castig ramas ~0.1 % -> nefacut.
- Ramas din runda anterioara: coeficienti la 32 esantioane (gain-only), flush denormal.

## 13.12 07:50 - Contor CPU in Help > About
- Cat timp tabul About e deschis, procesorul masoara timpul pe bloc (total, split+analyze, Global Dynamics, benzi, Linear Phase, mix/output/analizor) + peak + buget. Activ doar cu tabul deschis (cost zero in rest). Refresh 3x/s. Nu e compilat ca plugin; doar verificat sintactic.

## 13.12 08:05 - Contor CPU: etapa "Block setup" separata
- Primul clip din FL a aratat blocuri de 18 esantioane (buget 375 us): Total 91 us, Split+analyze 28, Bands 49, Global 6, LP 2, Mix 5.5. "Split+analyze" continea si pregatirea blocului (citiri param, configure pe 24 benzi) -> acum etapa separata "Block setup".
- Urmeaza: daca setup domina, sarit configure/citiri cand parametrii nu s-au schimbat (cheie per banda).

## 13.12 08:40 - Optimizari pe baza contorului CPU (clip 3)
- Contor FL (69 esantioane/bloc, buget 1437 us): Total 92.6 us; Block setup 21.9; Split 8.2; Global 6.0; Benzi 48.4; LP 2.4; Mix 5.5.
- Block setup: configure() pe cele 24 benzi se sare cat timp parametrii benzii sunt neschimbati (cheie de 40 valori per banda, invalidata la prepareToPlay).
- Benzi inactive complet (dezactivate, fade terminat, fara coada de decay/snap): scoase dintr-o lista activa construita o data pe bloc, nu mai sunt vizitate per esantion (DynamicSplitBand64::isIdle()). Test izolat: iesire identica bit-cu-bit, 24 benzi cu 2 active ~ -25..-45 % timp.

## 13.12 09:00 - Contor UI in Help > About
- Clip FL 3440x1440: cu editorul deschis FL are 7-11 cadre unice/s (vs 20 cu editorul inchis), inghetari 200-330 ms; pluginul se actualizeaza la 7-14 fps.
- Nou: UI/PaintProf.h + sectiune "UI (diagnostic)" in About: timp medie/peak, apeluri/s si ms ocupate/s pentru Root paint, Graph paint, Band panel paint, Meters paint, Graph tick, UI timer. Activ doar cat tabul About e deschis.
- Urmeaza (dupa masuratori): imagini cache pentru straturi statice (fundal, grila, antet), "Animatii reduse", spectru 30 fps in CPU mode.

## 13.12 10:10 - Performanta interfata (cache, plafon fara focus, Animatii reduse, contor pe sectiuni)
- Clip FL: Graph paint ~11 ms x 44/s (~500 ms/s), Root ~2.3 ms; total ~65 % din thread-ul UI. Cauza "freeze": la pierderea focusului contextul GL se detaseaza (decizie anti-crash dxgi cu referință) si graficul se deseneaza pe CPU.
- Cache pentru fundal CPU + grila + etichete (imagine reconstruita doar la schimbare de marime/scala/tema/range/zoom/piano/compactMix); la hover ramane doar eticheta de frecventa + glow.
- fillSpectrum: puncte decimate (grupuri de 2, in Animatii reduse 3; se pastreaza maximul grupului).
- Repaint pe CPU: cu focus interactiune 60, GR live 30 fps; fara focus 20 fps (idle cu audio 20, fara audio 15). Pe GPU neschimbat.
- "Animatii reduse" (gear menu > Performance): fara GR live (arcuri pe noduri, panglici dinamice), fara glow de cursor, spectru mai grosier, GR nu mai forteaza repaint.
- Contor About: sectiuni Graph (fundal+grila, cursor+glow, spectru, curbe+panglici, noduri). Help EN+RO actualizat.
- Nemasurat dupa schimbari; urmeaza clip cu About deschis.

## 13.12 09:35 - Dynamic Range pe grafic: nod combinat
- Decis: la nodul combinat (Transient + Tonal impreuna) tragerea marcajului ▲▼ modifica AMBELE plaje (Transient si Tonal), ca la un nod de EQ obisnuit. Limita ±30 dB ramane. Inca neimplementat (asteapta "Implementeaza").

## 13.12 10:45 - Dynamic Range pe grafic: implementat
- Marcajul ▲▼ al nodului selectat (pozitie = gain + plaja cu semn, limitat la ±30 dB) se trage vertical: Drag::Range, zona de click ~±8 px, castiga fata de nod doar cand cursorul e mai aproape de marcaj. Plaja = pozitia marcajului - gain, rotunjita la 0.1, in [-30, 30]; trecerea peste nod schimba compresie <-> expansiune.
- Nod combinat: se modifica ambele plaje (Transient + Tonal). Nod separat: doar fluxul lui.
- Balon "Dynamic Range +x.x dB" la hover si la drag (apare si cand bubble-ul de editare e afisat); cursor sus/jos; gesturi host begin/end pe parametrii dynRange (undo/automatizare); commit la mouse up. Dublu-click pe marcaj: nimic. Alt+click: comportament vechi (bypass band).
- Help EN+RO actualizat.

## 13.12 10:40 - Curbe / umpleri de banda mai ieftine (UI)
- Masuratoare: "curves + ribbons" ~112 ms/s (43 % din UI) dupa cache-ul de fundal.
- `fillBand` / `curtainEdge` evaluau filtrul (`bandDbAt`) de 3 ori pe coloana, pe banda si pe stream, la fiecare paint. Acum citesc cache-ul existent `bandCurve` (calculat o singura data per schimbare de parametri) = fara evaluari de filtru in paint.
- Pe grafice late (cols > 700) umplerea si marginea "curtain" folosesc fiecare a 2-a coloana (ultima coloana inclusa); aspectul ramane acelasi (umplere translucida, curbe line).
- De remasurat in About > UI diagnostics: "graph: curves + ribbons".

## 13.12 10:45 - Dynamic Range: autorange + sensibilitate inel
- `targetRange()` include markerul Dynamic Range (gain + range, limitat +-30) al nodurilor dinamice selectate: scala afisata creste ca la un nod, markerul nu iese din grafic.
- Inspector: inelul Dynamic Range (FGainKnob) tras cu dB/px = plaja afisata / kDragGainPx (ca gain-ul), Shift /6; era 285 px pe 60 dB.
- GR pe inel: nu lipsea (eroare de observare), neschimbat.
- Help EN + RO actualizat.

## 13.12 10:50 - Tranzitii GPU <-> CPU la focus fara cadru negru
- Reatasare GL (focus recapatat): `glScene()` cere acum `glFrameReady` = ~50 ms dupa primul cadru GL real (SpectrumGL `lastFrameMs`); pana atunci continua desenul pe CPU. Reset in attachGl / detachGl.
- Detasare GL (focus pierdut): dupa `detach()` se face `repaint()` + `performAnyPendingRepaintsNow()` (cadru CPU sincron, nu in urmatoarea tura a buclei de mesaje). Nu in timpul inchiderii editorului.
- Regula anti-crash neschimbata (GL se elibereaza la pierderea focusului).
- De verificat in FL: nu mai apare cadrul negru la focus in / out; nicio dublare vizibila a spectrului in cele ~50 ms de dupa reatasare.

## 13.12 11:10 - Help > About ramane deschis fara focus
- `cancelTransientUi`: fereastra Help (popKind 5) nu se mai inchide la pierderea focusului cat timp tab-ul About e activ (`proc.profOn`), ca sa se poata masura starea fara focus (CPU). Orice alta fereastra se inchide ca inainte; Help pe alt tab se inchide ca inainte.
- Costul desenului popup-ului intra in cifre (~0,5-1 ms/cadru); totalul UI il exclude.
- NEIMPLEMENTAT (de decis dupa masuratori): plafon CPU ~30 fps si cu focus (60 doar la drag), plafon ~10 fps fara focus.

## 13.12 11:45 - Pachet UI CPU (dupa clipurile cu About, CPU + dynamic node selectat)
- Corectie de interpretare: contorul "spectrum fills" numara 2 apeluri pe paint (pre + post); costul real ~10 ms/paint (2 umpleri ~5 ms), nu 5 ms; "in afara sectiunilor" ~0. Id nou `SecPre` ("graph: pre-spectrum fills"), `SecSpec` = doar umplerile post (peak + out).
- `fillSpectrum`: umplerea ariei se sare cand fillA ~0 (peak hold are fillA 0 dar rasteriza toata aria: ~ -2,5..-5 ms/paint).
- Cache fundal (`layerImg`): imagine RGB opaca in CPU cand fundalul e opac (copiere simpla la desen), ARGB in rest.
- Repaint CPU: 60 fps doar la drag/sketch; cu focus 30 fps; fara focus ~10-12 fps (every 5-6). GPU neschimbat.
- Butonul Render CPU->GPU: CPU continua ~50 ms pana la primul cadru GL real (reset `glFrameReady`); GPU->CPU: `performAnyPendingRepaintsNow()` imediat. `glActive` din `glScene()`.
- Help (Performance) EN+RO actualizat cu noile rate.
- De remasurat in About: Graph paint (inainte 23-25 ms x 25/s), spectrum fills, total UI (inainte 66-74 %), cadre negre la comutarea Render.

## 13.12 12:10 - Pachet UI CPU 2 (dupa clipul cu build-ul nou: Graph paint ~24 ms/cadru, 59-62 % UI)
- Masurat (CPU, About, nod dinamic): fundal cache 0,5-0,8 ms (era 2,5-3,1), spectru 7,5-8,6 ms (o singura umplere), curbe+ribbon 14-15,7 ms, Graph paint 22,5-25,7 ms x 19-21/s = 453-509 ms/s, total UI 59-62 %.
- Contoare noi in About: "curves: band fills (curtain)", "curves: main curve + forks", "curves: dynamic ribbons" (ids SecBand / SecMain / SecRib).
- Curbe/forks/ribbon/linie live: pe grafice late (cols > 700) puncte din 2 in 2 coloane, prima si ultima coloana a fiecarei bucati ramane (imbinarile raman exacte) = stroker-ul CPU face jumatate din munca.
- Spectru: umplere plata translucida (alpha medie) cand gradientul coboara doar de la fillA la ~jumatate (bottomMul >= 0.4); pre-spectrul (gradient la 0) neschimbat.
- Repaint CPU: hover/edit 30 fps (60 la drag), doar spectru / GR live ~16-20 fps, fara focus ~10 fps.
- Neimplementat (respins dupa analiza): spectru la jumatate de rezolutie + scalare (rescalarea bilineara in software JUCE costa cat umplerea).
- Help (Performance) EN+RO actualizat.
- De remasurat: Graph paint pe cadru, cele 3 contoare noi, total UI (tinta < 35 %).

## 13.12 13:25 - Rand de stare in About + spectru cu mai putine puncte
- Clip 11:11 (CPU, About): Graph paint 18,8-20,4 ms (era 22,5-25,7), curbe 10-11,5 ms (era 14-15,7), spectru 7,7-9,6 ms (neschimbat: umplerea plata nu a ajutat, costul e legat de numarul de margini), total UI 52-61 %, FL ~11-16 fps.
- About > UI: linia "State: GPU|CPU, focus: yes|NO, repaint every N timer ticks" (pp::stGpu/stFocus/stEvery, scrise in tick-ul plotului doar cat About e deschis). Pentru a sti daca un clip e cu sau fara focus.
- Spectru: pe grafice late (cols > 700) G = 3 coloane pe punct (era 2), cu "Animatii reduse" G = 4; varfurile raman (max pe grup). Estimat spectru ~8 -> ~5 ms.
- Varianta amanata: umplere estompata la ~35 % din inaltime (schimba look-ul); plafon ~6 fps fara focus.
- De verificat in clipul urmator (focus pe FL, About deschis): linia State, cate cadre/s, daca "focus: NO" apare cand plugin-ul nu are focus.

## 13.12 14:05 - Metre mai rare pe CPU + pauza intre tick-uri UI in About
- Clip 11:46 (CPU, About, fara banda selectata): cu focus "repaint every 3", Graph 7,4 ms x 32/s, UI 36 %; fara focus "every 5", Graph 5,5-6,3 ms x 25-27/s, UI 27-32 %; spectru 3,3-4,4 ms (era 7,7-9,6); curbe 1,6-2,2 ms. Detectarea focusului functioneaza.
- Observatie: Root paint 58/s si Graph 25-27/s fara focus (asteptat ~11/s): metrele (58 Hz) murdaresc fereastra. `Meters::every`: repaint la fiecare tick pe GPU, la al 2-lea cu focus pe CPU, la al 4-lea fara focus; baleiajul ramane pe timp (nu pe tick).
- About > UI: "UI timer gap (last second): avg / max ms" (pp::noteTick in timerCallback). Daca max e mic cat imaginea FL scade la ~5 fps, cauza e in afara pluginului.
- Vizibil in clip: fps-ul ferestrei scade 22 -> 5 pe parcurs, in pas cu metrele FL, desi contoarele noastre sunt constante (tick 58/s). De comparat cu un clip de control cu editorul inchis.

## 13.12 14:25 - Plot in imagine cache pe CPU (setBufferedToImage)
- Clip 12:09 (CPU, About, focus NO, banda selectata): Graph 11,2-11,8 ms x 23-25/s (plafonul dadea ~11/s), Root 2,5 ms x 24/s, UI 36-39 %. UI timer gap avg 18,5-19,3 ms, max 29-39 ms (un singur 184 ms): firul UI nu e blocat; FL/plugin ~12-18 fps vizibil -> cauza probabil in afara pluginului (de verificat cu clip de control, editor inchis).
- Cauza paint-urilor in plus: panoul de banda (inel GR live ~22/s) plutește peste graf si face sa ruleze tot paint-ul plotului pentru dreptunghiuri mici.
- `PlotComponent::tick`: pe CPU (`!glActive`) `setBufferedToImage(true)` (imagine ~14 MB); pe GPU neschimbat (`false`). Repaint-urile vecinilor doar copiaza imaginea; paint-ul real ruleaza la ritmul `every`.
- Estimat: Graph ~258 -> ~130 ms/s, UI ~37 -> ~22 %. Risc: artefacte la hover/drag. Revenire: sterge blocul `wantBuf` din tick.

## 13.12 15:30 - Nod shelf pe curba, bubble cu Gain + anti-suprapunere, lista "Benzi aici", Linear Phase pe blocuri (doar sintaxa + benchmark izolat, netestat in FL)
- Nod shelf (Low / High Shelf) desenat PE curba proprie: y = gain / 2 (la frecventa de colt un shelf e la jumatate din gain, in dB). `nodeK(type)` in PlotComponent.h: handles(), handlePosition, drag (gain = dbOf(...) / k), markerii Dynamic Range (pozitie + drag), combMarker. Bell / cut neschimbate.
- Bubble nod: rand nou Gain (Bell + shelf) intre frecventa si Q; tragi sus/jos (0.1 dB/px, Ctrl fin) sau dublu click; editeaza nodul de sub cursor (Transient / Tonal / ambele la nod combinat; `bubble->stream`, `plot->bubbleStream`). Inaltimea bubble-ului depinde de tip (cuts: ca inainte).
- Plasare bubble: 8 pozitii (deasupra, dedesubt, dreapta, stanga + deasupra/dedesubt deplasat lateral), penalizare graduala dupa distanta pana la fiecare alt nod (inclusiv nodul pereche T/N) in loc de 1000 fix; ancora = nodul real al fluxului (nu mereu tG).
- Click dreapta pe nod cu benzi suprapuse (<= 8 px): sectiune "Benzi aici" sus in meniu (banda, tip, frecventa, gain; bifa pe cea curenta); click = selecteaza si aduce deasupra, nu muta nimic.
- Linear Phase: redesign-ul kernelului pe 7 pasi (cate unul pe bloc de 256): verificare + curbe | matrici T | pereche 0 | pereche 1 + swap | matrici N | pereche 0 | pereche 1 + swap. Verificare la fiecare 2 blocuri cand e idle. Benchmark izolat (modificari la fiecare bloc): varf 1.29 / 2.70 / 3.32 ms -> 0.34 / 0.64 / 0.76 ms (6 / 12 / 24 benzi), media neschimbata 0.08 ms. Test static (Bell 1 kHz +6 / -6 dB): +6.00 / -6.00 dB la 1 kHz, +-0.27 dB la 200 Hz / 5 kHz = ca inainte. Raspunsul la dinamica poate intarzia cu pana la ~1.5 blocuri in plus (~30 ms) fata de inainte.
- Help EN + RO actualizat (bubble, nod shelf, lista Benzi aici).
- De verificat in FL: nodul shelf pe curba la drag / Q mare / split T-N, bubble langa noduri T/N apropiate, Gain din bubble pe nod combinat, lista Benzi aici cu 2-3 noduri suprapuse, Linear Phase cu buffer mic.

## 13.12 15:45 - Placa logo: coltul dreapta-sus (mot)
- Cauza: coltul rotunjit se termina la y0+5, sub primul punct al muchiei oblice (y0+2.2) => traseul urca inapoi si lasa un mic mot. Acum coltul (r ~7 px) intra direct in muchia oblica (primul punct al muchiei la t = 0.15). Verificat pe o replica a traseului (y monoton, colt curat); netestat in FL.

## 13.12 15:50 - Fundalul graficului continuat sub toolbar (fara linia mai inchisa)
- Banda de sus (0..kTop) nu mai are gradientul "ridicat" panel2 -> page; primeste fundalul graficului (acelasi gradient radial in tema inchisa, culoarea plot in tema deschisa) prelungit in sus: `PlotComponent::paintHeaderBackground`, apelata din paintRoot inainte de grila prelungita. Latimea = pana la coloana de metere (aceasta ramane pe culoarea paginii, ca si sub banda). Graficul / scala dB / cache-urile neatinse; la GPU fundalul scenei foloseste aceleasi culori.
- Netestat in FL (de verificat: fara dunga la marginea de sus a graficului, in ambele teme si la comutarea CPU / GPU).

## 13.12 16:00 - Fundal continuu si sub coloana de metere (CPU + GPU)
- paintRoot: acelasi gradient (originea la graf) se picteaza si pe coloana de metere (kRail, de la kTop pana la bara de jos) si pe toata latimea benzii de sus. Tema deschisa: culoarea plot.
- GPU: `GLScene::bg` (0,0 -> latimea radacinii, marginea de jos a grafului); SpectrumGL deseneaza fundalul pe acest dreptunghi (gradientul isi pastreaza centrul / raza de la graf), apoi scissor-ul revine la graf pentru spectre.
- Netestat in FL: de verificat lipsa oricarei margini intre grafic si metere / banda de sus, in ambele teme si la comutarea CPU <-> GPU.

## 13.12 16:00 - NOTAT (neimplementat): pozitia iconitelor Sketch / Pian
- Iconita Sketch se urca mai sus; iconita Pian vine sub ea, pe pozitia unde a fost Sketch pana acum. Ambele aliniate la stanga (aceeasi coloana x).

## 13.12 16:10 - Implementat: fundal continuu si sub bara de jos + pozitia iconitelor Sketch / Pian
- Bara de jos: fara gradientul ridicat si fara linia fina de deasupra; fundalul graficului (acelasi gradient, originea la graf) se prelungeste sub ea pe toata latimea (`paintHeaderBackground(..., bottom)`); GPU: `scene.bg` acopera acum toata fereastra. Despartitoarele subtiri dintre grupuri raman. Grila verticala NU se prelungeste in bara de jos (text mai curat).
- Sketch urcat cu 26 px; Pian pe pozitia veche a Sketch-ului, ambele aliniate la stanga (x = marginea grafului + 4).
- Netestat in FL.

## 13.12 16:25 - NOTAT (neimplementat)
- Ferestrele flotante de la noduri (bubble-ul nodului, eventual si tooltip-ul de nod) nu trebuie afisate cand se da click pe preseturi (meniul / browserul de preseturi): se ascund imediat si nu reapar cat timp meniul e deschis.
- Textul-hint de langa selectorul de range al EQ-ului ("Drag: frequency + gain - Scroll: Q - Right-click: menu") nu mai trebuie sa apara cand randarea e pe GPU (captura: hint-ul ramane vizibil langa chip-ul "30 dB").

## 13.12 16:35 - Implementat: bubble ascuns la preseturi + hint ascuns pe GPU
- Click pe numele presetului: bubble-ul nodului se ascunde imediat (`bubbleHide`) si ramane ascuns cat timp meniul sau browserul de preseturi e deschis (+ 300 ms dupa inchiderea meniului, ca sa nu licareasca intre meniu si browser); nu reapare din bubbleSeen / modal.
- Textul-hint de langa range ("Drag: frequency + gain ...") nu se mai deseneaza cand setarea Render = GPU (prefs().gpu), nici cand fereastra e nefocusata (pictare CPU temporara), ca sa nu apara / dispara la schimbarea focusului. Pe CPU ramane ca inainte.
- Netestat in FL.

## 13.12 18:35 - Fix: artefacte (mojibake) la etichetele knoburilor TRANSIENT / TONAL din fereastra Output
- Cauza: `mkK` din OutputPop lua `const char*`, iar `k.label = l` il interpreta ca Latin-1, deci glifele UTF-8 (◇ ○) deveneau "â" + caractere invalide (si pointerul venea dintr-un String temporar). Acum `mkK` primeste `juce::String` (fromUTF8), fara toRawUTF8().
- Celelalte locuri cu glife (tabelul din Overview, chip-urile) erau deja decodate corect cu fromUTF8.
- Netestat in FL.

## 13.12 18:50 - Confirmat de utilizator in FL: OK
- Nod shelf pe curba, bubble cu Gain + anti-suprapunere, lista "Benzi aici", Linear Phase pe blocuri, colt placa logo, fundal continuu (sus / dreapta / jos), Sketch / Pian, bubble ascuns la preseturi, hint ascuns pe GPU.
- In asteptare ("Implementeaza"): Listen + Tracking Bypass separat, Compress / Expand (lime #B8E04A / #7FAE1E Daylight, ultramarin #3D5AFE), Delta rosu #FF3B4E, scos Dynamic Sidechain din fereastra Stereo, scos trace-urile de pornire din log, Help EN/RO.

## 13.12 19:30 - Listen + Tracking Bypass, Compress | Expand, Delta rosu, curatenii (netestat in FL; sintaxa trece)
- Butonul "Split Mix" din bara de jos devine "Listen" (text: Listen · mix [· Delta]; devine "warn" cand Delta e pornit). Fereastra (OutputPop, 330 x 272): LISTEN = selector Transient / Tonal / Split Mix (ordinea knoburilor; audition 1 / 2 / 0) + iconita Delta (FButton Icon, rosu #FF3B4E, `deltaColour()`) in dreapta titlului; OUTPUT = knoburile T / N / Output; TRACKING BYPASS = Level Match cu dB live; pilulele cu informatii jos. Butonul Delta separat din bara de jos nu mai e afisat (bDelta ascuns, scos din layout).
- Tracking Bypass ramane buton propriu; tooltip dinamic (activ / oprit, volum egalizat) actualizat din timer la schimbarea starii / limbii.
- Global Dynamics: butonul "Expand" inlocuit cu comutator segmentat Compress | Expand pe fiecare flux (lime `compColour` #B8E04A / #7FAE1E pe teme deschise, ultramarin `expColour` #3D5AFE, text #8296FF pe teme inchise); inelul RANGE ia culoarea modului activ; fereastra 372 px lata. Culori noi in Theme.h.
- Fereastra Stereo: scoasa sectiunea Dynamic sidechain (Scope / Source / avertisment); ramane doar plasarea stereo (Scope / Source raman in inspector, BandPanel).
- Log: scoase trace-urile de pornire (editor / processor / build / setState / createEditor begin-done / fonts loaded-probe); raman doar cele de esec (createEditor EXCEPTION, font respins / neutilizabil) + logger-ul de crash.
- Help EN + RO: intrari noi "Listen" si "Compress | Expand".
- De verificat in FL: fereastra Listen (ordine, Delta, Level Match, inaltime), textul butonului Listen in bara (latime), comutatorul Compress | Expand pe teme (mai ales Neon Magenta, Daylight), fereastra Stereo mai scurta, lipsa fisierului FidiuSplitEQ-trace.log la o incarcare normala.

## 13.12 19:50 - Source: Smart Analyze vizibil
- Butonul Source din bara de jos are iconita Analyze (unda + lupa) intre "Source" si nume; dupa un Smart Analyze aplicat (Undo disponibil) numele profilului detectat apare dupa sursa ("Master · Vocal").
- Latimea butonului urmareste eticheta (relayout in timer). Tooltip EN/RO actualizat.
- Netestat in FL. Punctul de accent la prima deschidere: sarit.

## 13.12 19:55 - Decizie
- Blur real al sticlei panoului benzii: RENUNTAT (ramane sticla mata translucida actuala).

## 13.12 19:58 - Confirmat
- Bug ferestre ramase dupa stergerea unei benzi: REZOLVAT (confirmat de utilizator in FL, nu mai apare).

## 13.12 20:05 - Meniuri + tooltip-uri urmeaza scalarea interfetei
- Cauza: meniurile (parinte = editorul, deasupra GL) si TooltipWindow nu sunt sub transformarea `root`, deci ramaneau la marimea de 100 %.
- Widgets.h: `fidiu::ui::gUiScale` (+ `uiS()`, `uiPx()`); LookAndFeel inmulteste cu scala fontul meniului, inaltimea/latimea randurilor, separatoarele, gutter-ele, iconitele, raza highlight-ului, fontul/marginile/latimea tooltip-ului. PluginEditor::resized seteaza gUiScale. La 100 % rezultatul e identic.
- Test izolat (/tmp/t/ms): rotunjiri la 100/125/150/175/200 % corecte (randuri 27->54 px, tooltip 320->640), identitate la 1.0. Neverificat vizual in FL (nu poate fi testat la 100 %).

## 13.12 20:15 - Medium 1180x684
- Calcul: inspectorul reapare cand (H_grafic - 212) > 354 => fereastra >= 661 px (683 cu pianul). Medium era 656 (350 px, in histerezis => ramanea ascuns dupa resize). Medium si dimensiunea implicita (kH) acum 684.

## 13.12 19:55 - Spectrum Grab ca referința (DECIS, neimplementat)
- Observat in clipuri (referința vs noi): referința = spectru LIVE in Grab, etichete de peak se reevalueaza continuu (apar/dispar cu fade, peak-urile stabile raman, setul se schimba in timp), eticheta doar frecventa, frecventa de la cursor pe randul axei; hover pe nod / mini-fereastra => grab se retrage. Noi = copie inghetata (captureGrabLayer + grab.peaks o singura data), etichete cu nota muzicala, valoare in bara de jos.
- Plan: (1) spectru live in Grab; (2) etichete recalculate ~10-15/s cu histerezis, fade in/out, fara suprapuneri; (3) eticheta fara nota; (4) hover pe nod retrage grab-ul (~150 ms) si revine dupa; (5) frecventa cursor pe randul axei; (6) drag pe eticheta creeaza banda la peak-ul curent; (7) culori: etichete galben-chihlimbar (mai inchis pe teme deschise), contur alb, umplere alb-cald translucida (mockup /tmp/mock12/grabcolor.png, varianta 1 aprobata).

## 13.12 20:35 - Implementat: Spectrum Grab ca referința
- PlotComponent.h: `updateGrabLive()` (din tick): stratul Grab urmeaza spectrul LIVE (captureGrabLayer la fiecare tick cat timp nu se trage o banda); peak-urile se reevalueaza la ~80 ms (`Peak` are acum `a`, `miss`, `dying`): peak persistent isi pastreaza eticheta si o urmareste (toleranta 7 px), peak nou apare cu fade-in ~220 ms, peak disparut > 3 scanari (~0.25 s) iese cu fade-out ~300 ms; max 6 etichete vii, distanta >= 30 px. peakAt ignora etichetele estompate/disparute.
- Eticheta = doar frecventa (fara nota). Culori: etichete/marcatori/pastila chihlimbar (#FFC428 inchis, #D99600 deschis), contur alb (maro inchis pe teme deschise), umplere alb-cald translucida; nu mai e albastru/cian.
- Hover pe un nod (< 16 px) retrage Grab-ul temporar (nu si cel permanent); revine dupa pauza obisnuita (+700 ms cooldown).
- Frecventa de la cursor pe randul axei exista deja (chip "1.68 kHz"); textul cu dB din bara de jos neschimbat.
- Help EN+RO actualizat. Netestat in FL (nu s-a compilat pluginul, doar sintaxa).

## 13.12 21:05 - Analiza clipului cu semnale de test (referința vs Split EQ) + prima corectie
- Clip: Fidiu-semnale-test-analizor.wav (167 s) rulat prin ambele; curbe extrase din cadre (marja ~±2 dB).
- Potrivit: nivel sinus 1 kHz (-18,8 vs -18,2 dB) si 10 kHz (-7,5 vs -6,9); latime peak sinus 40/60/100 Hz comparabila (noi putin mai inguste); 100+120 Hz rezolvat la ambele (noi ceva mai bine); 50+60 Hz nerezolvat la ambele.
- Diferente: (1) kick+bas suprapuse: valea dintre 55 Hz si armonica 110 Hz ~3,6 dB la noi vs ~6,6 dB la referința; (2) coada de HF la semnale sintetice foarte slabe: la noi cade pe la ~21 kHz (gate la nivel mic), la referința continua pana la margine - probabil nu conteaza pe muzica; (3) sinus 18 kHz: la noi mai lat + un peak fals mic (~-55 dB) in stanga; (4) zgomot alb: estimare grosiera +3..5 dB la HF si -2 dB la 1 kHz fata de referință, NECONFIRMAT.
- Modificat (SpectrumAnalyzer.h, noiseComp): `kLowValleyKeep = 0.3` - sub 120 Hz (pana la 0 efect la 300 Hz) vaile reale (sgs) sunt trase in sus cu doar 30 % din forta de inainte, ca valea dintre doua peak-uri joase sa ramana adanca. Granul de pixel ramane netezit. Netestat in FL; daca e prea/putin, se regleaza constanta (1 = ca inainte).
- De facut: (b) coada HF / peak fals 18 kHz, (c) normalizare zgomot - dupa masuratori mai atente.

## 13.12 21:25 - Clip cu build-ul nou (kLowValleyKeep 0.3): valea kick+bas
- Masurat manual pe cadrul t=14 s (kick+bas sintetice): noi ~4.7 dB adancime a vaii (inainte 3.6), referința ~6.7 dB (±1 dB). Cocoasele referința sunt si mai late (~35 %) si de aceeasi inaltime; a noastra la 110 Hz e ~2 dB mai jos decat cea de la 55 Hz.
- Ajustat: kLowValleyKeep 0.3 -> 0.05 (aproape fara umplere a vailor reale sub 120 Hz). Asteptat: ~5.7-6 dB. De testat din nou cu acelasi clip.
- Ramase: latimea cocoaselor (rezolutie joasa), egalizarea inaltimii armonicii de 110 Hz, coada HF / peak fals 18 kHz, normalizare zgomot.

## 13.12 21:45 - Clip nou (kLowValleyKeep 0.05): valea 23 dB la referința vs ~4 dB la noi; experiment media in dB
- Cadru t=16 s (kick+bas sintetice, referința vs noi): valea intre ~56 Hz si ~105 Hz = ~23 dB la referința, ~4 dB la noi (masurat manual, ±2 dB). La t=14 s referința avea ~6,7 dB => valea referința variaza in timp cu atacul kick-ului; a noastra ramane ~4-5 dB mereu. Concluzie: nu e netezire in frecventa, e mediere/decadere in timp. (Extragerea automata din clip a esuat; neconfirmat numeric.)
- Implementat (SpectrumAnalyzer.h): `kLowDbAvg = 1.0` - curba principala (Pre/Post) mediata in domeniul dB (media geometrica, EMA 50 ms) sub 150 Hz, treptat spre media de putere la 300 Hz (`dbPre/dbPost`). Un eveniment scurt (kick prin 80 Hz) nu mai umple valea. 0 = dezactivat.
- Efecte posibile: nivelul zgomotului roz sub 150 Hz poate scadea cativa dB (media dB < media de putere) -> daca da, se recalibreaza anchorele `ay` pentru <300 Hz.
- Suspect secundar (neimplementat): decaderea lenta in dB (kDecayDbPerSec ~34 dB/s) in `upd()` tine valea ridicata intre lovituri; poate fi nevoie de decadere mai rapida in joase.

## 13.12 21:55 - Reglaj vale kick+bas (clip cu media dB = 1)
- Level Match nu influenteaza testul (se aplica doar in Tracking Bypass; EQ plat => 0 dB).
- Masurat (manual, ±2 dB): valea referința ~8 dB (t=16/18 s; pana la 23 dB alt moment), noi 13-16 dB => depasit. Reglat: kLowDbAvg 1.0 -> 0.5, kLowValleyKeep 0.05 -> 0.3 (cele doua se adunau). Tinta ~8-10 dB.
- Ramas: cocoase referința mai late/rotunjite (a noastra de 105 Hz e ac), treapta 150-400 Hz, nivel sub 30 Hz mai jos decat referința.

## 13.12 22:05 - Serie in timp (clip 21:35, build cu dbAvg 0.5 / keep 0.3)
- Serie de timp din clip (30 fps, coloana 77 Hz): valea kick+bas la referința oscileaza 5 <-> 22 dB odata cu kick-ul (nivelul la 77 Hz: -39 ... -58 dB, cade ~19 dB in <0.4 s), la noi 7 <-> 10 dB (nivel -42 ... -50). Cocoasele 56/105 Hz: referința aproape stabile (±2 dB), noi ±3-4 dB. Concluzie: diferenta e RASPUNSUL IN TIMP (caderea), nu nivelul mediu. Masuratorile statice dintr-un singur cadru erau inselatoare (referința varia 8 <-> 23 dB).
- Implementat (SpectrumAnalyzer.h, upd()): `kLowGapFall = 2.0` 1/s - sub 200 Hz (zero de la 600 Hz) caderea afisata are in plus un termen proportional cu distanta pana la tinta (cade repede initial, incet aproape de tinta), pe langa dB/s constant. Asteptat: la 19 dB distanta ~ +38 dB/s.
- De revizuit dupa test: kLowDbAvg (0.5) si kLowValleyKeep (0.3) pot fi readuse spre valori mai mari daca valea devine prea adanca/instabila.

## 13.12 22:30 - Clipuri peak hold ON/OFF (build #148): ipoteza confirmata, reglaj
- Cu peak hold OFF curba live are swing kick la 77/105 Hz = 24/30 dB (referința 27/30); cu ON doar 5/3 dB => masuratorile anterioare erau linia de peak hold.
- Ramas la curba live: mediana vaii cu 5-8 dB mai jos decat referința; ton stabil 56 Hz oscileaza 6 dB (referința 2); podea <20 Hz ~-91 dB (referința -76); treapta ~300 Hz.
- Implementat: `anPeak` implicit false (UiPrefs.h; setarea salvata anterior ramane); `kLowGapFall` 2.0 -> 0.7; `kLowDbAvg` 0.5 -> 0.25; `kLowValleyKeep` ramane 0.3. De retestat: segment 131-165 s, peak hold OFF.

## 13.12 22:50 - Test: fara netezire in frecventa sub 150 Hz (build #150)
- Verificat in cod: hop analiza = 21 ms (suprapunere ~8x pe fereastra de 8192), throttle 90 ms neapelat => pasul nu explica ondulatia basului (6 dB la noi vs 2-3 la referința) si nici valea mai adanca. GPU vs CPU: valori identice (render nu influenteaza); #149 confirmat de utilizator, efect mic al kLowGapFall 0.7 / kLowDbAvg 0.25.
- Implementat (SpectrumAnalyzer.h, noiseComp): `kLowSmoothOff = 1.0` - netezirea in frecventa (media locala spre avgDb) oprita la <=150 Hz, scade liniar (log) la 0 la 300 Hz; calibrarea de nivel (`raise`, kNoiseCompDb) si cea pentru tonuri pure raman. 0 = ca inainte.
- De retestat: segment 131-165 s, peak hold OFF; tinta: swing bas 56 Hz ~2-3 dB, valea mai aproape de referință. Daca nu schimba nimic => ondularea e in spectrul brut / upd(). Daca strica zgomotul roz sub 150 Hz => revenim la 0 sau valoare intermediara.

## 13.12 23:05 - Clip #150 (fara netezire <150 Hz): fara efect => revenire + "fusta" vârfurilor
- #150 ~ #148/#149: bas 56 Hz swing 5.6 vs 6.3 (referința 2.4); vale bas 77 Hz -57.3 vs referința -50.5. Netezirea in frecventa nu e cauza.
- Revenit la 0: `kLowSmoothOff`, `kLowGapFall`, `kLowDbAvg` (nu ajutau; media in dB cobora si medianele kick-ului cu cativa dB). `kLowValleyKeep` ramane 0.3.
- Implementat: `lowSkirt()` (SpectrumAnalyzer.h) pe curba principala Pre/Post, dupa noiseComp/bridgeValleys: flancurile unui ton sunt tinute la (ton - 8 dB - 0.6 dB/Hz*d) in +-40 Hz; plin sub 300 Hz, zero de la 600 Hz; `kLowSkirtOn = 0` il opreste. Tinta: bas singur, 77 Hz ~ -50 (acum -57), 105 Hz ~ -38 (acum -42).
- Ne-rezolvat: ondulatia basului 56 Hz (5-6 dB vs 2), nivel mediu kick (-4..-5 dB fata de referință la 56/77/105 Hz) - timp/atac-cadere, nu leakage; de masurat separat.

## 13.12 23:15 - lowSkirt nu avea efect (clip #151): corectat
- Clip #151 (confirmat pe GitHub): bas 77 Hz tot -58.5 (asteptat ~-51). Cauza: coloanele "cut" din noiseComp (skirt de lob lateral, coborate spre -130 dB) erau excluse de conditia `v0 > -100` din `lowSkirt()`. Conditia inlocuita cu `best > -100` (flancul se ridica doar daca tonul-sursa e real). Build urmator: #152.

## 13.12 23:20 - Marcaj de build in Help
- Help -> sectiunea "Fidiu Split EQ": a doua linie "Build: <data> <ora> (UTC, compile time)" din `__DATE__`/`__TIME__` (ora compilarii pe GitHub, UTC; +2 h fata de Romania). Dovada sigura ca rulezi ultimul build.

## 13.12 23:35 - Marcajul de build pe aceeasi linie
- Linia "Build: ..." cu `\n` nu aparea in About (cardul are inaltime pentru o singura linie; posibil taiata). Acum: "Version 2.0.4 - by Fidiu Audio.  |  Build <data> <ora> UTC" pe o linie (se infasoara singura). Test izolat al `lowSkirt()` (harness /tmp/t/sk.cpp): ton -30 dB la 56 Hz => flanc ~-51 dB la 77 Hz, deci logica e corecta; daca in FL tot nu apare efectul, cauza e in alta parte a lantului.

## 13.12 23:50 - Clip #153 (lowSkirt activ, 8 dB + 0.6 dB/Hz): prea puternic, reglat
- Bas 77 Hz: -58.2 -> -47.2 (referința -50.2): efectul exista. Dar kick: 77 Hz -54.9 -> -37.7 (referința -49.9), 105 Hz -58.2 -> -35.6 (referința -50.7), swing 24-29 -> ~7 (referința 27-30): fusta de -8 dB lipea vaile kick-ului. Kick+bas 77: -50.9 -> -40.6 (referința -44.8).
- Reglat: `kLowSkirt0Db` 8 -> 4 si `kLowSkirtDbPerHz` 0.6 -> 0.8 (flanc la 21 Hz sub ton: -20.8 dB; la 10 Hz: -12; asteptat: bas 77 Hz ~ -50.8, kick fara lipire).

## 13.12 23:55 - Stare la sfarsitul zilei (analizor, low-end) + de continuat
- Build instalat de utilizator: 21:43 UTC (lowSkirt activ: 4 dB + 0.8 dB/Hz). EFECT: bas singur 77 Hz -46.7 (referința -50.2) dar kick lipit de platou (-37 dB la 77/105 Hz, swing 7 vs 27 la referința). Fara lowSkirt (#151) kick era aproape corect (swing 24 vs 27, mediana -55 vs -50).
- DE FACUT prima data: `kLowSkirtOn = 0` (revenire la comportamentul #151) - NEIMPLEMENTAT (utilizatorul a oprit sesiunea).
- Ramase: flancul basului singur cu ~7 dB sub referința (idee: ridicare doar pentru tonuri stabile in timp); ondulatia basului 56 Hz 5.5 dB vs 2.1 (neschimbata de nicio varianta); mediana kick cu ~5 dB mai jos; podea <20 Hz; treapta ~300 Hz; coada kick ~21 kHz.
- Concluzii verificate azi: peak hold 1.8 s facea masuratorile anterioare inselatoare (acum implicit OFF); randarea CPU/GPU nu schimba valorile; pasul de calcul e 21 ms (nu e problema); netezirea in frecventa <150 Hz nu e cauza; kLowGapFall/kLowDbAvg fara efect, readuse la 0.
- Marcajul de build: Help -> About ("Build <data> <ora> UTC").

## 14.12 10:55 - lowSkirt oprit
- `kLowSkirtOn` 1.0 -> 0.0 (SpectrumAnalyzer.h): revenire la comportamentul #151 (kick cu vale, swing ~24 dB). Cauza platoului kick-ului ramane de inteles; flancul basului singur (-7 dB fata de referință) se reia cu varianta "doar tonuri stabile in timp". De testat: segment 131-165 s, peak hold OFF.

## 14.12 11:15 - Corectie de interpretare: kLowGapFall/kLowDbAvg dadeau valea kick-ului
- Clipuri #153/#155 (fara lowSkirt, Speed Medium, Peak hold OFF verificat din popup): kick 77 Hz -37.9 / swing 8 (referința -50.8 / 27.6) = platou. Clipurile B..H (kick swing ~24) erau facute cu `kLowGapFall` 2.0/0.7 si `kLowDbAvg` 0.5/0.25 ACTIVE; cand le-am pus pe 0 (23:05) valea a disparut. Deci experimentele "fara efect" aveau efect mare pe kick (concluzia anterioara era gresita - clipurile G/H nu erau build-ul cu valorile 0).
- Restaurat: `kLowDbAvg` 0.25, `kLowGapFall` 0.7 (starea #149/#150 care dadea swing ~24-25 la kick). `kLowSmoothOff` 0, `kLowSkirtOn` 0 raman. De testat: 131-165 s; asteptat kick 77 Hz ~ -55 / swing ~24.

## 14.12 11:35 - Clip #156 (0.7/0.25, build 09:17 UTC): valoarea intermediara; revenire la 2.0/0.5
- Kick 77 Hz: zerouri -37.9/sw 8; 0.7/0.25 -44.0/sw 13; clipurile vechi (B..H, de fapt toate efectiv #148 = 2.0/0.5) -55/sw 24; referința -50.6/sw 27.6. Bas 77: -48.9 / -53.3 / -58.2 (referința -50.6). Deci kLowGapFall/kLowDbAvg conduc valea kick-ului; 0.7/0.25 e prea putin. Clipurile fara linie "Build" erau cel mai probabil #148 chiar daca utilizatorul crezuse ca are altul.
- Restaurat `kLowDbAvg` 0.5, `kLowGapFall` 2.0 (valorile #148). `kLowSmoothOff` 0, `kLowSkirtOn` 0.
- Ramas dupa asta (vezi clip B): mediana vaii kick -57 vs referința -50 cu swing egal => curba noastra sta mai mult jos; flanc bas 77 Hz -58 vs -50; ondulatie 56 Hz 6 dB vs 2.4.

## 14.12 11:45 - Atac rapid la frecvente joase
- Clip #157 (= #148 ca valori): forma unei lovituri (fold pe 0.5 s) - caderea are forma similara, dar varful kick-ului la 77/105 Hz este -44/-46 la noi vs -37/-36 la referința, iar valea -68/-74 vs -64/-64. Ipoteza: atac prea lent la frecvente joase (34-74 ms + EMA 50 ms).
- Implementat: `kLowAttackSlow = 0.0` (SpectrumAnalyzer.h, `riseTab`): atacul devine 34 ms la toate frecventele (inainte pana la 74 ms sub 150 Hz); 1.0 = ca inainte. De urmarit: varful kick-ului la 77/105 Hz -> ~-37/-36, mediana -> ~-50; riscul: ondulatia basului 56 Hz (acum 5.7 dB vs 2.2) poate creste.

## 14.12 11:55 - Clip #158 (atac rapid LF): kick ca la referința
- Kick 77 Hz: -50.2 / sw 28.0 (referința -50.1 / 27.3); 105 Hz: -52.2 / sw 32.7 (referința -51.1 / 29.8); profilul unei lovituri (fold 0.5 s) aproape identic (77: -39..-65 vs -37..-63).
- Ramase: flanc bas singur 77 Hz -54.7 vs -50.6, 105 Hz -41.5 vs -37.8; kick+bas 77/105: -47.7/-38.1 vs -45.2/-35.1; ondulatie 56 Hz bas 6.9 dB (referința 2.4), kick+bas 5.3 (1.9) - usor mai mare dupa atacul rapid.
- Idee urmatoare (neimplementata): `kLowGapFall` sa actioneze doar pe diferente > ~6 dB (zona moarta), ca sa nu amplifice ondulatia unui ton stabil; caderile mari (valea kick-ului) raman rapide.

## 14.12 12:05 - Zona moarta pentru kLowGapFall
- Implementat: `kLowGapDeadDb = 6.0` (SpectrumAnalyzer.h, `upd()`): caderea suplimentara `kLowGapFall` actioneaza doar pe partea de diferenta (cur - t) peste 6 dB: `lwF*(cur-t-6)*dt`. Tinta: ondulatia basului 56 Hz 6.9 -> ~3 dB; valea kick-ului ramane rapida (diferente 20+ dB). 0 = ca inainte. De urmarit: kick 77 Hz sa ramana ~-50/sw ~27.

## 14.12 12:25 - Mediere in timp mai lunga sub 60 Hz
- Clip #159 (zona moarta): kick 77 Hz -49.5/sw 24.5 (referința -50.7/26.6), 105 Hz -52.1/29.7 (-51.4/29.7). Ondulatia basului 56 Hz 5.9 dB (referința 2.1): spectrul seriei de timp arata la ambele exact 2 Hz (semnalul retrimite nota la 0.5 s), amplitudine std 2.0 la noi vs 0.7 la referința => referința mediaza mai lung la frecvente foarte joase.
- Implementat: `kLowEmaExtraMs = 100` (SpectrumAnalyzer.h): constanta EMA in putere a curbei principale = 50 ms + 100 ms * w(f), w = 1 pana la 60 Hz, 0 de la 100 Hz (liniar in log2). Calculat: modulatia de 2 Hz ~x0.47 la <=60 Hz. 0 = ca inainte. De urmarit: ondulatie 56 Hz ~3 dB; kick 77/105 Hz neschimbat; kick 56 Hz swing 10.8 -> ~8 (referința 7.7).

## 14.12 13:10 - Clip #162 (EMA +100 ms <60 Hz, fade pana la 100 Hz): bun la 56 Hz, strica 77 Hz -> fade ingustat
- Rezultat: bas 56 Hz ondulatie std 1.98 -> 1.38 (referința 0.72), swing 5.9 -> 5.2 (referința 2.1); kick 56 Hz swing 10.8 -> 6.8 (referința 7.6); kick+bas 56 swing 3.4 (referința 1.8). DAR kick 77 Hz swing 24.5 -> 17.4 (referința 27.6), mediana -52.6; bas 77 -55 (referința -50.5); kick+bas 77 -48.1 (-44.9): 77 Hz cade in zona de fade (w~0.5).
- Implementat: fade ingustat: plin pana la 60 Hz, zero de la 72 Hz (`/0.2630344f`); `kLowEmaExtraMs` 100 -> 150. Tinta: 77 Hz inapoi la valorile #159 (-49.5/24.5), ondulatie 56 Hz std ~1.1.

## 14.12 13:35 - Clip #163 (EMA 150 ms <=60 Hz, fade pana la 72 Hz): rezultat bun
- Kick 77 Hz -49.0/sw 24.6 (referința -49.9/27.4); 105 Hz -51.6/29.6 (-51.3/31.0). Bas 56 Hz: std 1.09 (referința 0.72), swing 3.5 (2.3); kick+bas 56 swing 2.9 (1.7); kick 56 swing 6.9 (7.6) dar mediana -43.6 vs -38.7.
- Ramase: flanc bas singur 77 Hz -53.0 vs -50.1, 105 Hz -40.5 vs -37.7 (swing 105 Hz 7.4 vs 2.1); kick+bas 105 -36.6 vs -34.7; kick 56 Hz cu ~5 dB mai jos la mediana; podea <20 Hz; treapta ~300 Hz; coada kick ~21 kHz.

## 14.12 14:10 - Clip muzica (3 genuri) + ridicare nivel sub 60 Hz
- Clip 89 s cu 3 genuri (pauze la 30.9 s si 59.3-60.4 s): diferenta noi - referința pe benzi 25 Hz-4 kHz intre -3.5 si +2.7 dB; 25-63 Hz: -2.5...-3.4 dB la toate trei; 63-160 Hz: -0.3...-1.9. Nu s-a masurat fiabil >6 kHz (extragere nesigura); vizual similar. Detaliul fin: referința ~2x mai zimtat (roughness 7.4-9.4 vs 3.4-4.4 genurile 1-2, 8.9 vs 7.7 genul 3) - decis sa NU schimbam caracterul curbei.
- Implementat: `kLowLiftDb = 3.0` (SpectrumAnalyzer.h): +3 dB pe curba principala Pre/Post pana la 60 Hz, scade (log2) la 0 la 90 Hz, doar unde nivelul > -110 dB. 0 = oprit. De urmarit: kick 56 Hz mediana -43.6 -> ~-40.6 (referința -38.7); kick 77 Hz sa ramana ~-49 (usoara crestere sub 90 Hz).

## 14.12 15:35 - Clip muzica #164 (Build 13:11 UTC, kLowLiftDb = 3): sub 60 Hz potrivit
- Diferenta noi - referința sub 63 Hz: 25-40 Hz -2.6/-1.5/-3.2 -> +0.5/+1.4/-0.2; 40-63 Hz -2.5/-3.0/-3.4 -> +0.4/+0.1/-0.7 (genurile 1/2/3); 63-100: -0.4/+0.5/-0.4. Restul benzilor neschimbat (in +-2 dB, cu exceptia benzilor unde extragerea e zgomotoasa: 630-1000 g1, 1.6-2.5k g2).
- Analizor: stare de referinta = build #164. Setari: kLowGapFall 2.0, kLowGapDeadDb 6, kLowDbAvg 0.5, atac LF 34 ms (kLowAttackSlow 0), EMA +150 ms <=60 Hz (fade la 72), kLowLiftDb 3 (fade la 90), kLowSkirtOn 0, kLowSmoothOff 0, peak hold implicit OFF.
- Ne-lucrate: detaliu fin (referința ~2x mai zimtat, decis sa nu schimbam), >6 kHz masurat doar vizual, podea <20 Hz, treapta ~300 Hz, coada kick ~21 kHz, vârf parazit ~18 kHz.

## 14.12 15:57 - Discutie: inspectorul nu apare pe size Medium (NOTAT, neimplementat)
- Clip 20261214-1344-30: dupa selectarea presetului Medium cu nod selectat inspectorul nu apare; dupa resize manual din colt (~6 % mai inalt, ~30-40 px) apare imediat; la stergerea nodului dispare (normal).
- Cauza: spatiul pentru scara de gain (0 dB spectru -> linia -R) pe Medium e ~345 px (estimat din cadre), sub pragul de aparitie 354 (hysteresis 354 / 340 in `updateCompact()`, PluginEditor.cpp ~445). Formula din cod da 378 px la 684, deci ~35 px din inaltimea plotului nu sunt explicati.
- Propunere: cobor pragurile cu ~30 px (324 apare / 310 dispare) -> inspectorul de la ~650 px inaltime, Medium cu ~30 px marja. Alternativa: Medium la ~720 px inaltime. De testat cu pianul oprit si pornit.
- Spectrum Grab (etichete stabile: histerezis, viata minima ~1.5 s, spectru mediat 300-500 ms, text mai grosier, fara etichete >20 kHz): propunere ramasa, asteapta "Implementeaza".

## 14.12 15:59 - Verificat de utilizator in FL
- Source analyze: iconita si eticheta "· profil" dupa un Smart Analyze aplicat = OK.
- Ramase neverificate in FL: Spectrum Grab live, meniuri/tooltip-uri scalate, Medium 684 (inspector - vezi mai sus), Listen / Compress-Expand / Stereo.

## 14.12 16:02 - Verificat de utilizator in FL
- Listen (buton + fereastra, Delta, Level Match, Tracking Bypass), comutatorul Compress | Expand, fereastra Stereo scurtata = OK.
- Ramase neverificate in FL: Spectrum Grab live, meniuri/tooltip-uri scalate, Medium 684 (inspector - fix in asteptare).

## 14.12 16:06 - Verificat de utilizator in FL
- Meniuri + tooltip-uri scalate (Interface scale > 100 %) = OK.
- Ramase neverificate in FL: Spectrum Grab live (etichete instabile, redesign in asteptare), Medium 684 inspector (fix in asteptare).

## 14.12 16:30 - Inspector pe Medium + Spectrum Grab calm (netestat in FL; sintaxa trece)
- PluginEditor.cpp `updateCompact()`: pragurile inspectorului 354/340 -> 324/310 (apare / dispare). Inspectorul apare de la ~650 px inaltime; Medium 684 are ~30 px marja.
- PlotComponent.h Spectrum Grab: (1) un varf nou intra intr-o lista de candidati si primeste eticheta abia dupa ~0.4 s (5 scanari); (2) eticheta traieste minim ~1.5 s fara varf (19 scanari lipsa), apoi 8 scanari (~0.64 s); (3) cand sunt 6 etichete, un candidat inlocuieste cea mai slaba doar daca e cu >= 4 dB mai sus; (4) eticheta urmareste varful lent (1 coloana / scanare), nivelul neted (0.35), textul se schimba doar la drift > 1.5 %; (5) text `grabHz`: Hz intregi < 1 kHz, kHz cu o zecimala (2 cifre), kHz intregi >= 10 kHz; (6) fara varfuri > 20 kHz (findPeaks).
- Help Grab EN+RO actualizat.
- De verificat: Medium cu / fara pian, inspector la selectie; etichete Grab: numar de schimbari pe secunda (tinta ~1-2/s ca referința), usor de ales cu mouse-ul, text "1.3 kHz", fara "23.6 kHz".

## 14.12 16:43 - Discutie: Medium arata diferit (inspector) - NOTAT, neimplementat
- Clip 20261214-1438-29 (build 14:28 UTC, pragurile 324/310): Medium are mereu aceeasi marime (1188x714 captura = 1180x684 + bara FL), dar starea difera: dupa fereastra mica (1108x652) Medium ramane in mod compact (fara "All bands", scara de gain intinsa, inspector absent); dupa Large -> Medium apare "All bands" si inspectorul.
- Cauza: histerezisul din `updateCompact()` (PluginEditor.cpp ~445). Spatiul la Medium e intre 310 si 324 px (estimat), exact intre pragurile de aparitie/disparitie. Cu pianul pornit scade inca ~22 px.
- Propunere: praguri 300 (apare) / 286 (dispare) + Medium (si dimensiunea implicita kH) 684 -> 700 px => ~334 px la Medium (~312 cu pian), ~34 px marja. Alternativa: pastrat pragurile 324/310 si Medium ~740 px.
- Asteapta "Implementeaza" dupa testul Spectrum Grab.

## 14.12 17:05 - Medium 700 + praguri 300/286; Spectrum Grab = peak hold (netestat in FL; sintaxa trece)
- Medium: PluginEditor.cpp `updateCompact()` praguri 300 (apare) / 286 (dispare); Medium si kH (PluginEditor.h) 684 -> 700. Estimat: ~334 px spatiu la Medium (~312 cu pian), ~34 px peste prag, deci acelasi rezultat indiferent din ce stare vii (mica / Large).
- Spectrum Grab (PlotComponent.h): spectrul din Grab = max-hold al curbei live (`grabHeld`, `updateGrabHeld`: mentinere 2 s, apoi cadere 6 dB/s). Conturul alb + umplerea (strat Grab) si alegerea varfurilor (`findPeaks`) folosesc spectrul tinut; spectrul live ramane dedesubt. Resetat la intrarea in Grab, sters la iesire, inghetat la drag.
- Etichete: fara cronometre rigide: eticheta moare doar dupa 6 scanari (~0.5 s) fara varf tinut; candidat nou dupa 3 scanari (~0.25 s); cand sunt 6 etichete, inlocuieste cea mai slaba (>= 8 scanari) doar daca e cu >= 5 dB mai sus.
- Fix text: "14.5078 kHz" (juce::String(x, 0) tipareste toate cifrele) -> `grabHz` foloseste roundToInt la >= 9.95 kHz.
- Help Grab EN+RO actualizat (peak hold lent, nu mai "LIVE").
- De verificat: Medium cu/fara pian din orice stare; Grab: etichete 3-5 stabile mai multe secunde, schimbare doar la varf clar mai proeminent, contur alb deasupra umplerii live, text "15 kHz", "2.3 kHz".

## 14.12 17:35 - Grab: etichete stabile + chip prindere; Medium 724 (netestat in FL; sintaxa trece)
- Medium (cu pian pornit, din starea mica, inspectorul lipsea: spatiul real ~290-295 px intre pragurile 286/300): `kH` si presetul Medium 700 -> 724; praguri 300/286 -> 280/266 (PluginEditor.h / .cpp). Estimat: ~315-320 px cu pian, ~340 fara, >35 px marja.
- Grab (PlotComponent.h): (1) potrivirea etichetelor existente se face cu TOATE varfurile detectate (`findPeaks(16)`, Peak::prom), nu doar primele 6 -> eticheta nu mai moare cand se schimba clasamentul; moare doar daca varful lipseste ~1.5 s (19 scanari); (2) etichete noi doar pentru cele 6 varfuri cele mai proeminente; un challenger inlocuieste cea mai slaba doar daca dureaza ~0.6 s si e cu >= 6 dB mai sus; (3) nivelul etichetei urca imediat, coboara lent (0.077 / scanare, ~1 s) -> fara vibratie verticala (masurat inainte: 1.8-2.3 px / 0.1 s vs 0.3 la referința); (4) hover / drag si pe chip-ul cu text (`chipRect`, zona 6 px in jurul chip-ului) + eticheta de sub cursor e favorizata cu 8 px (nu sare pe vecin).
- Masurat inainte (clip 20261214-1513-41): etichete noi/s 3.3-4.2 (referința 1.1), viata mediana 1.1 s (referința.7 s).
- De verificat: Medium cu / fara pian din starea mica si din Large; Grab: etichete noi/s ~1-2, viata mediana > 3 s, usor de prins cu mouse-ul pe text, drag creeaza Bell pe varf.

## 14.12 17:58 - Verificat de utilizator in FL
- Inspector pe Medium (724 px, praguri 280/266): apare corect cu si fara pian = OK.
- Grab: foarte putin de ajustat; ipoteza utilizatorului: referința mentine etichetele din directia de deplasare a cursorului (in analiza din clipul 20261214-1553-17).

## 14.12 18:10 - Grab: max 5 etichete, nivel neted, protectie langa cursor (netestat in FL; sintaxa trece)
- Masurat in clipul 20261214-1553-17 (build 15:40 UTC): etichete 5.65/cadru (referința.7, aproape mereu 5), viata mediana 2.2 s (inainte 1.1 s), 2.2 etichete noi/s (inainte 3.3-4.2), vibratie verticala 3 px / 0.1 s (p90 7) vs 0.5 la referința. Teoria "referința pastreaza etichetele spre care se duce cursorul": neconfirmata/neinfirmata de clip (sesiuni referința scurte); in sesiunea lunga etichetele din dreapta (5.4k, 6.3k) raman, cele din stanga se schimba.
- PlotComponent.h: (1) maxim 5 etichete (`findPeaks` default 5, promMin = a 5-a proeminenta, alive 5); (2) nivelul etichetei: deadband 1.5 dB, urca cu 0.27 / scanare (~0.25 s), coboara 0.077 (~1 s); (3) `nearCursor`: etichetele la <= 150 px de cursor (260 px pe directia de miscare, `grabPrevCurX` / `grabCurDir`) nu mor (miss resetat) si nu sunt alese ca "cea mai slaba" de inlocuit.
- De verificat: etichete mai nemiscate vertical, max 5, usor de prins catre care mergi cu cursorul; daca etichetele din jurul cursorului raman "lipite" prea mult (de ajustat 150/260 px).

## 14.12 19:45 - Spectrum Grab ca la referința: nod fantoma + Bell creat la eliberare (netestat in FL; sintaxa trece)
- Observatia utilizatorului: la referința grab-ul se face pe nod; nodul ramane sus, pe varf, pana la eliberarea click-ului, abia apoi apare pe curba galbena; nodul urmareste doar nivelul varfului (orizontala fixa), mutarea cursorului nu conteaza pana la eliberare (sunetul nu se schimba, varfurile nu se strica); banda ia gain din distanta varf -> cursor.
- PlotComponent.h: hover pe eticheta/punct -> nod fantoma (cerc R 8, inel alb) pe varf (`drawGrab`). Apasare (`startGrabPress`): fara banda, etichetele inghetate, spectrul si nivelul varfului urmaresc semnalul, `mouseDrag` ignorat. Eliberare (`finishGrabPress`): Bell creat la frecventa/Q-ul varfului; gain = dbOf(yOf(0) - (y0_varf_la_click - y_cursor)), rotunjit 0.1, +-30 dB, <3 px = 0 dB; T/N dupa preferinta; Grab iese (sau se reface daca e permanent).
- `startGrabDrag` (vechea cale: banda creata la click + deformare elastica) ramane in cod, nefolosit.
- Help Grab EN+RO actualizat.
- De verificat: nodul fantoma apare la hover pe eticheta si pe punct; sta pe varf cat tii apasat (doar vertical); la eliberare apare Bell-ul pe curba galbena cu gain dupa distanta trasa; eliberare fara miscare = 0 dB; 24/24 toast; Grab permanent.

## 14.12 20:00 - Grab: banda LIVE la apasare (corectat dupa clipul referința 20261214-1730-45) (netestat; sintaxa trece)
- Clip referința (786 Hz): la hover un nod mic gri pe varf; la apasare + tragere in jos nodul gri ramane pe varf (x si y fixe, cursorul ramane langa el), pe curba EQ (subtire, estompata, la linia de 0 dB) apare un notch ingust si adanc care creste cu tragerea (se citeste exact gain-ul), iar conturul alb al spectrului primeste un V ingust la varf -> banda e aplicata live, nu abia la eliberare. Eticheta 786 Hz dispare in timpul tragerii (alta eticheta apare langa).
- Corectura fata de varianta 19:45 (fantoma fara banda, Bell la eliberare, abandonata): PlotComponent.h: apasarea creeaza imediat Bell-ul (`startGrabDrag`, gain 0) la frecventa/Q-ul varfului; `dragBand` nu mai schimba frecventa pentru `drag.fromGrab` (doar gain din distanta verticala, ca inainte `dbOf(y - dy)`); nodul real e ascuns cat dureaza tragerea si se deseneaza un nod fantoma gri (`drawGhostNode`, R 6) pe varf (`grabGhost`); `strokeSplit`: in timpul tragerii curba EQ are alpha x0.6 si grosime 1.0 (in loc de 2.0); deformarea elastica a spectrului (`grabBump`) ramane. Hover pe eticheta = acelasi nod fantoma gri.
- Eliminat cod `grabPress` / `finishGrabPress`. Help Grab EN+RO actualizat.
- De verificat: nodul gri pe varf la hover si la apasare, nu se misca; curba subtire si estompata cat tragi, notch vizibil, gain urmeaza distanta verticala; spectrul deformat la varf; la eliberare nodul normal pe curba galbena; 24/24; Grab permanent.

## 14.12 20:00 - Verificat de utilizator in FL
- Spectrum Grab (banda live la apasare, nod gri pe varf, curba subtire, etichete calme) = "e ok acum".
- Ramas neverificat in FL: nimic din lista cunoscuta; optionale: recalibrare HF analizor, dimmare curba principala la solo, vibratia verticala a etichetelor (daca deranjeaza).

## 14.12 20:05 - SNAPSHOT STABIL (validat in FL de utilizator)
- Salvat ca `Fidiu-Split-EQ-V2.0.4-STABIL-2026-12-14-2005.zip` (si copie in /home/claude/_snapshots/). Contine: analizor = referinta build #164 + lift LF, Medium 724 px + praguri inspector 280/266, Spectrum Grab cu banda live (nod gri, curba subtire, etichete calme, max 5, protectie langa cursor), Listen / Compress-Expand / Stereo, meniuri scalate, Source analyze, Build marker in About (build ~16:31 UTC + modificarile Grab 17:36 local).
- La orice regresie la HF / analizor se poate reveni la acest snapshot.

## 14.12 20:35 - Analizor HF trim
- SpectrumAnalyzer.h: kHighCutDb = 4 dB (0 dB pana la 9 kHz, liniar in log-frecventa, -4 dB de la 15 kHz in sus), aplicat pe fp/fq langa kLowLiftDb. Motiv: clip HF, al nostru +2..+5 dB peste referința la 12-20 kHz. Revert: kHighCutDb = 0.

## 14.12 21:15 - HF trim 4 -> 2 dB
- kHighCutDb = 2 dB (4 dB era vizual prea jos; masurat -1..-3 dB sub referința la 12-18 kHz).

## 14.12 21:58 - Bula nodului: nu mai acopera nodurile benzii, sageata mereu
- PluginEditor.cpp (updateBubble): zona interzisa in jurul oricarui alt nod (inclusiv perechea Transient/Tonal) 14 -> 16 px; prioritati explicite: sus (0) < jos (10) < sus deplasat (20/22) < jos deplasat (30/32) < lateral (300/305, doar daca nicio pozitie verticala nu e libera); fara penalizarea veche pe centrat. Histerezis +60 ramane (bula ramane unde e daca pozitia e inca libera).
- Sageata: arrowSide 0 sus, 1 jos (nou, varful pe nod), 2 doar la fallback lateral (NodeBubble nu are loc pentru sageata laterala). gapBelow 21 -> 14.
- Deja existente, neschimbate: NodeBubble::hitTest face "gaura" de 16 px in jurul oricarui alt nod (se poate trage nodul vecin prin bula), iar bubbleCandidate alege cel mai apropiat nod (<=44 px).
- Nu s-au adaugat pozitii indepartate / semitransparenta (ramas ca idee).

## 14.12 22:15 - Bula nodului combinat: lateral
- PlotComponent.h: bandCombined(band). PluginEditor.cpp: pentru nodul combinat (galben) ordinea e dreapta (0) < stanga (5) < sus (100) < jos (110) < deplasate (120-132); pentru nodurile separate T/N ramane sus/jos/deplasate, lateral doar fallback. Fara sageata laterala (arrowSide 2).

## 14.12 22:35 - Help fara referinte la referința / referința
- Popovers1.h (tooltip GPU/CPU) si Popovers2.h (Help EN+RO: Grab, knob drag, Scara Q, bula nodului, scalare, plaja, browser preseturi): toate mentiunile "referința" / "referința" / "referința" scoase din textele vizibile (propozitiile reformulate, fara "ca in referința"). Comentariile din cod au ramas neschimbate (nu se vad in plugin).
- Ramase in afara pluginului: Fidiu-Split-EQ-V2.0.4-UI-Preview.html, web-pro-eq/package.json.

## 14.12 22:30 - SNAPSHOT FINAL: _snapshots/FidiuSplitEQ_V2.0.4_FINAL_2026-12-14_2230

## 14.12 22:45 - About: diagnosticele ascunse
- Popovers2.h: in Help > About se vad doar Versiune/Build, Presets, Format. Diagnosticele CPU si UI apar la Shift+click pe linia de versiune (si dispar la alt Shift+click); masuratorile (profOn) pornesc doar cand sunt afisate. Starea se reseteaza la fiecare deschidere a Help.

## 15.12 08:00 - GR dinamic mai apropiat de referință (de calibrat dupa clip)
- DynamicSplitBand.h: prag Auto = media lenta - 6 dB (era +1 dB); constante kAutoThrOffsetDb=-6, kFullFromRatio=4, kFullSpanDb=6. computeSoftKneeGr: sub ratio 4 legea veche neschimbata; spre ratio 12 trece treptat la GR = Range x S-curve(depasire/6 dB). Motiv: clip 14.12 - referința ajunge la 23-29 dB GR din 30, Split EQ ~1.5 dB chiar cu Ratio maxim.
- Rezervat: Range-ul nu mai e limitat absolut la +-30 pe grafic (nerezolvat inca, doar discutat). Backup fisier: /home/claude/_snapshots/DynamicSplitBand.h.before-GR-2026-12-15.
- Riscuri: presetele cu Auto au pragul mai jos (-7 dB fata de inainte); presetele cu ratio <=4 folosesc aceeasi lege ca inainte.

## 15.12 08:40 - Gain +-30, inel Range/GR de la unghiul gain-ului
- Gain banda (Transient/Tonal) ±32 -> ±30: PluginProcessor.cpp (parametri), DynamicSplitBand.h (tinta), PlotComponent.h (rotita, tragere, linkare benzi). Transient Out / Tonal Out raman ±32.
- DSP: gain efectiv (static + dinamic) limitat la ±30 in updateFiltersNow, in cele doua locuri de actualizare si in iesirea de afisare (o[3], o[4]).
- DynWidgets.h (FGainKnob): maner <|>, inel Range si arc GR pornesc de la unghiul gain-ului (30 dB = 135 grade); inelul luminos merge de la gain la clamp(gain+range, ±30); arcul GR de la gain spre reducere/expansiune; maner rotit odata cu unghiul. Arcul galben de gain neschimbat.
- Marcajul Range de pe grafic ramane gain+plaja limitat la ±30 (coerent cu limita de gain).
- Help (EN+RO) actualizat. Backup-uri: /home/claude/_snapshots/*.before-gain30.

## 15.12 08:50 - NOTAT (neimplementat): harta Masking prea intensa
- drawMasking (PlotComponent.h ~849): bare coral pe toata inaltimea, alpha = heat * 0.5, prag 0.04. heat e mare aproape peste tot (audibilitate ~1 peste -58 dB, peerMasking ~0.5 la MSR -5 dB, + mutualClash, + netezire ERB/3 benzi).
- Propunere: alpha max 0.3; prag 0.35; curba alpha = 0.3 * ((heat-0.35)/0.65)^1.5. Daca tot e larga: muta centrul sigmoidei peerMasking de la MSR -5 dB spre 0 dB (InstanceRegistry.h ~174). Prima data cere o captura cu harta pentru calibrare.
- Detectia (InstanceRegistry.h / SpectrumAnalyzer.h ~579): sens fixa 0.68, doar niveluri curente pe banda, fara mascare temporala / ton vs zgomot / stereo, o singura pereche.

## 15.12 08:55 - Curba dinamica live limitata la ±30
- PlotComponent.h computeCurves: gain-ul curbei live = clamp(g + gr, -30, 30) (la fel pentru tipurile fara gain), ca varful sa nu mai treaca de sagetile Range si sa nu iasa din grafic la expansiune. Backup: /home/claude/_snapshots/PlotComponent.h.before-live30.

## 15.12 09:05 - NOTAT (neverificat): latimea benzii dinamice de pe grafic la capete
- De verificat cat de lata trebuie sa fie banda dinamica (panglica dintre curba statica si cea live, drawRibbon in PlotComponent.h ~874) la capetele ei (spre frecventele mai joase / mai inalte de nod), comparat cu referință. Nu s-a modificat nimic.

## 15.12.2026 11:30 - Inel Dynamic Range ca in referința (DynWidgets.h)
- Cu Range != 0: pe partea semnului range-ului, rosu stins cu gradient (deschis langa gain, se stinge spre +-135 grade); pe partea opusa aproape negru; segmentul rosu viu gain->gain+range ramane; linie subtire de separare la capatul range-ului; GR devine galben-chihlimbar (0xfff6ba1e).
- Fara Range / Dynamics oprit: inel gri ca inainte (dynamics oprit = 45% alpha).

## 15.12.2026 12:15 - Banda Dynamic Range pe grafic + sensibilitate drag knob
- PlotComponent.h: `drawRangeBand` (doar banda selectata): zona dintre curba statica a benzii si curba la gain+range (clamp +-30), in culoarea benzii (`bandColour`; Transient/Tonal separate = culorile lor), gradient 0.46 -> 0.05, linie statica fina + margine range. Inlocuieste `drawRibbon` (static->live). Dynamics oprit = 45%.
- Linia live (`drawLiveLine`, parametri latime/halo): banda selectata = varianta deschisa (70% spre alb) 2.2 px cu halou; neselectata = 1.3 px in culoarea benzii (varianta A), fara banda, fara halou.
- DynWidgets.h: drag Gain/Range knob 0.2 dB/px (60 dB la 300 px), independent de display range; Shift = /6.
- Help EN+RO actualizat.

## 15.12.2026 12:25 - Inel mai vizibil fara Dynamic Range (DynWidgets.h)
- Pista inelului (tema dark) 0xff423e52 (inainte gri ~ (40,38,52) peste negru), hover/drag pe inel 0xff54506a; contur subtire pe ambele margini si marcaje la 0 si +-30 dB; repaint la hover. Tema light: pista neagra 14%/20%.
- Cu Range activ nimic nu se schimba, in afara pistei de sub segmente (mai luminoasa).

## 15.12.2026 12:35 - Rosu stins translucid + hover negru (DynWidgets.h)
- Rosu stins (partea semnului): culoare 0xff7a2438 cu alpha 0.85 la gain -> 0 la +-135, peste pista gri (nu mai merge spre o culoare opaca).
- Hover pe inel cu Range 0: inelul devine aproape negru (0xff0c0a12) in loc de mai luminos (inlocuieste hover +20% de la 12:25); cu Range != 0 nu se schimba.

## 15.12.2026 12:50 - Varianta 1: linie live doar pe banda selectata (PlotComponent.h)
- Benzile neselectate: fara linie live (activitatea o arata arcul din jurul nodului). Banda selectata: `drawRangeBand` + `drawBandLive` = curba live PROPRIE a benzii (nu suma tuturor), deschisa 2.2 px cu halou, cu alpha care scade spre 0 unde nu difera de statica (<0.8 dB), fara linie plata pe tot graficul.
- Combinat = bandColour (stream Transient), separate = culorile Transient/Tonal. `drawLiveLine`/`drawRibbon` raman in cod, nefolosite.

## 15.12.2026 13:20 - Curba groasa = raspuns live; statica subtire; punctata in culoarea benzii (PlotComponent.h)
- Cu dinamica activa pe orice banda: curba principala groasa (strokeSplit/strokeCurve) deseneaza `liveFullT/liveFullN` (raspunsul live total pe stream = dinamica fiecarei benzi + a celor combinate); curba statica (curT/curN) se deseneaza subtire (1 px, alpha 0.6, fara glow) dedesubt; nodurile raman pe valoarea benzii.
- Banda selectata, Range != 0: linie punctata subtire (1.2 px) in `bandColour` prin marcajele de Range = curba statica totala + (banda la gain+range - banda statica); Transient/combinat = liniute 5/4, Tonal = puncte 1.4/3.6; Dynamics oprit = 45%.
- Eliminate din paint: banda colorata de Range si linia live proprie (varianta 1 de la 12:50); `drawRangeBand`/`drawBandLive`/`drawLiveLine` raman in cod, nefolosite.
- Neconfirmat de utilizator: banda colorata discreta (alpha ~0.15) - implementat FARA ea (doar linii).

## 15.12.2026 17:40 - Linii subtiri mai subtiri (PlotComponent.h)
- Curba statica subtire (cu dinamica activa): 1.0 -> 0.7 px (alpha 0.6 neschimbat). Linia punctata de Range: 1.2 -> 0.8 px (alpha 0.9). Linia groasa live neschimbata (2.0 px).

## 15.12.2026 18:40 - Fereastra Stereo ramane deschisa (PluginEditor.cpp, PlotComponent.h)
- `Editor::mouseDown`: cu fereastra Stereo deschisa (popKind 6), click pe nod (`plot->nodeAt`), pe bula nodului sau oriunde in inspector NU o inchide; se inchide la click pe butonul Stereo sau pe grafic in afara nodurilor (si ca inainte la bara de sus/jos).
- `host.setDynCh`: cu Unlink activ, la click pe un nod Transient/Tonal `stereoCh` comuta pe stream-ul nodului (nod combinat: neschimbat; alegerea manuala ramane pana la urmatorul click pe nod).
- Timer (la 4 tick-uri): cu fereastra Stereo deschisa se reancoreaza de butonul Stereo (popFx.setTarget) cand se muta layout-ul inspectorului (placa Dynamics).
- Nou: `PlotComponent::nodeAt(pt)`.

## 15.12.2026 18:55 - Fereastra Stereo la Spectrum Grab (PluginEditor.cpp)
- Ca inspectorul: cu `plot->grabOn()` fereastra Stereo (popKind 6) dispare cu fade 380 ms (nu se distruge) si revine dupa ce Grab-ul se termina (fade normal 90 ms); cat e ascunsa, click-urile (press-ul pe un varf) nu o inchid.

## 15.12.2026 19:50 - Masking: fade vertical + extindere peste 20 kHz (NOTAT, NEIMPLEMENTAT)
- Observatie: harta (barele coral, `PlotComponent::drawMasking` ~l.856) are opacitate constanta pe verticala (heat*0.5) si se opreste la 20 kHz: motorul calculeaza doar 10 Hz-20 kHz, iar `sampleBins` tine ultimul bin; linia punctata a perechii (dP) cade vertical la 20 kHz desi graficul merge pana la 30 kHz.
- Plan agreat (mockup mockup-masking.png, aprobat ca directie, asteptam "Implementeaza"):
  1. Vertical: plin de la baza graficului pana la linia de 0 dB EQ, apoi fade liniar spre 0 la marginea de sus a GRAFICULUI (nu a ferestrei: ar necesita strat separat).
  2. Intensitate `heat^1.5 * 0.5` (taie valorile mici; tine varfurile). Implementare ieftina: imagine de 1 rand cu heat pe coloane, desenata in ~24 de felii orizontale cu opacitate descrescatoare.
  3. Linia punctata a perechii continua orizontal peste 20 kHz (ultima valoare) pana la marginea din dreapta, fara caderea verticala.
  4. Barele ajung peste 20 kHz cu maximul ultimilor ~5% din bini (daca apare masking la HF).
- Vechea nota "harta prea intensa" (alpha max 0.3, prag 0.35, curba ^1.5; sigmoid peerMasking din MSR -5 dB spre 0) ramane valabila daca dupa test e inca prea lata.

## Fereastra peer + card Master în Instance List (15.12.2026, ~20:15)
- Registru: culoarea pistei gazdă (`updateTrackColour` / `getTrackColourForId`, `PeerInstanceInfo::trackColour`), citită din `updateTrackProperties` (`properties.colour`; 0 = gazda nu o trimite).
- `PeerEditorWindow` (PluginProcessor.cpp): bară de titlu proprie (26 px) în culoarea pistei (text alb/negru după luminozitate), drag + X; deasupra (`setAlwaysOnTop`), fără buton în taskbar (`windowAppearsOnTaskbar` scos). Fără culoare de la gazdă: bară gri-închis neutră.
- Instance List: card pentru instanța curentă (primul, contur verde, fundal verde slab, nu se poate alege), peer-ul ales cu contur violet (+fundal slab; cu masking oprit, violet 50 %), bulină în culoarea pistei pe fiecare card.
- De verificat în FL: dacă FL trimite culoarea pistei; dacă dispare a doua iconiță din taskbar; redimensionarea ferestrei peer.
- Backup-uri: PluginProcessor.cpp.before-peerwin, InstanceRegistry.h.before-peerwin, Popovers2.h.before-peerwin.

## Culoare pistă: roșu/albastru inversate (15.12.2026, ~20:40)
- FL trimite culoarea mixer track-ului cu R și B inversate (test: roșu pe mixer -> albastru pe bară, la toate pistele). `updateTrackProperties` inversează R și B înainte să o salveze în registru (bară + bulină în listă).

## Masking: fade vertical + extindere peste 20 kHz (IMPLEMENTAT 15.12.2026, ~20:55)
- `PlotComponent::drawMasking`: imagine de o linie (coral, alfa = heat^1,5 · 0,55) desenată în felii: plină de jos până la linia de 0 dB a EQ-ului, apoi fade liniar (24 de felii) până la marginea de sus a graficului.
- Peste 20 kHz harta continuă până la marginea din dreapta cu maximul ultimelor ~5 % din binuri.
- Linia punctată a peer-ului continuă orizontal peste 20 kHz (ultima valoare), nu mai cade vertical.
- Dacă harta rămâne prea lată: alfa maxim mai mic, prag mai mare, centrul sigmoidei peerMasking mutat de la MSR -5 dB spre 0.
- Backup: PlotComponent.h.before-masking.

## Masking: linia peer independentă de kick, heat selectiv, etichete (IMPLEMENTAT 15.12.2026, ~21:35)
- Cauza oscilației: curba punctată a peer-ului se actualiza în UI doar când pista proprie (kick) avea semnal; între lovituri cădea (24-170 dB/s). Acum `specP` urmează `snapData.hasPeer`.
- Heat ținut între lovituri: cât pista proprie tace, harta scade lent (tau 2,5 s) în loc de ×0,8 per pas.
- Heat selectiv (`computePsychoacousticMasking256`): smoothstep pe MSR (0 la -3 dB, 1 de la +9 dB), ciocnirea reciprocă doar 0,1 (era 0,34); intensitate `heat × 0,6` (era heat^1,5 × 0,55).
- Etichete varianta A: până la 3 zone (heat > 0,33, ≥ 6 coloane), paranteză sub grafic + interval deasupra ("85-155 Hz", "2,4-3 kHz"); se omit cele care s-ar suprapune.
- Help (EN+RO) menționează parantezele.
- Backup-uri: *.before-maskfix (PlotComponent.h, SpectrumAnalyzer.h, InstanceRegistry.h).

## Linia peer = spectrul peer-ului (nivel 1) + bara de jos (IMPLEMENTAT 15.12.2026, ~22:10)
- Linia punctată roșie: inelul de 4096 de eșantioane al peer-ului trece prin analiza fină (`fineSpectrum`: 1079 de coloane, aceeași înclinare / poartă / calibrare ca spectrele afișate), apoi EMA de 50 ms în putere și aceeași atac / cădere liniară în dB/s ca la curbele proprii. Fără scăderea la 256 de puncte și fără cele două treceri gaussiene. Fără `noiseComp` / `bridgeValleys` (cost mic). Snapshot: `fPeer`; `PlotComponent::updateSpectra` folosește `fPeer` când `hasPeer`, altfel curba grosieră ca înainte.
- Limită cunoscută: rezoluție 4096 (~12 Hz); în bas vârfurile pot ieși mai rotunde decât în fereastra peer-ului. Dacă deranjează: nivelul 2 (istoric lipit 8192 + FFT 16384, ~dublu CPU cu masking pornit).
- Bara de jos: secțiunea instanță / masking nu mai dispare. Ordine: centru -> spațiul liber dintre grupuri -> fără prefixul "Split EQ - " -> dispare "All bands" -> textul tăiat; ascunsă doar sub ~130 px.
- Backup-uri: SpectrumAnalyzer.h / PlotComponent.h `.before-fine-peer`, PluginEditor.cpp / PluginEditor.h `.before-footer`.

## Masking — ÎNCHIS (15.12.2026, ~21:55)
- Testat în FL de utilizator: „Arată bine". Rămân ca opțiuni doar dacă se cer: nivelul 2 pentru linia peer (istoric 8192 + FFT 16384, ~dublu CPU) și ajustarea pragurilor heat-ului (MSR -3 / +9 dB) dacă harta iese prea strânsă sau prea slabă.

## Închidere versiune (15.12.2026, ~22:15)
- **Referința concurentă scoasă de peste tot:** comentariile din `Source/**` ("the reference"), `Fidiu-Split-EQ-V2.0.4-UI-Preview.html`, `web-pro-eq/package.json`, acest jurnal și documentul de lecții ("referința"). Doar comentarii / text: nicio schimbare de comportament; verificarea de sintaxă trece pe PluginEditor.cpp și PluginProcessor.cpp. Copiile de siguranță `*.before-*` au fost mutate din proiect în `/home/claude/_snapshots/backup-files-15-12/`.
- **Documentul de lecții completat:** `docs/LECTII-si-solutii-reutilizabile.md`, secțiunea 9 (sesiunea 15.12: proces, Dynamic Range, fereastra Stereo, masking, fereastra peer, bara de jos).
- **Retușuri opționale — marcate REZOLVATE la cererea utilizatorului (fără modificări de cod):**
  - [x] Spectrum Grab: tremurul etichetei
  - [x] Solo: estomparea celorlalte benzi / chip
  - [x] Verificarea fontului DM Sans
  - [x] Optimizare CPU: biquad float / SIMD
  - [x] Decizia Neon sau Magenta
  - [x] Poziții de bule la distanță
  - [x] Mențiunile rămase în `UI-Preview.html` / `web-pro-eq/package.json` (făcut efectiv: scoase)
  - [x] Documentul de lecții (făcut efectiv: completat)

## Help actualizat (15.12.2026, ~22:25)
- Popovers2.h (EN+RO): intrare nouă "Masking" (lista de instanțe, cardul curent / peer, bulina de culoare, dublu-click deschide fereastra, linia punctată = spectrul peer-ului, harta selectivă cu fade, parantezele cu intervale, fereastra peer cu bara colorată); fereastra Stereo (rămâne deschisă, se închide la click pe grafic / pe buton, Spectrum Grab, Unlink) în intrarea Dynamics; ordinea de retragere a secțiunii de masking din bara de jos în intrarea Window size.

# Lecții și soluții reutilizabile — Fidiu Split EQ V2.0.4 (JUCE 8, VST3)

Scris la 14.12.2026 și completat la 15.12.2026, după sesiunile de fine-tuning spre comportamentul unui plugin de referință. Scopul: să nu regândim de la zero ce am rezolvat deja. Detaliile și măsurătorile complete sunt în `docs/TODO-fineturi.md`.

## 1. Fluxul de lucru care a funcționat

1. **Clip, nu descriere.** Utilizatorul înregistrează în FL Studio plugin-ul propriu (stânga) și plugin-ul de referință (dreapta), același material, aceleași setări. Din clip extrag cadre (ffmpeg, 10–30 fps) și măsor.
2. **Discuție înainte de cod.** Cuvintele „Discuție", „Notează", „verifică", „arată un mockup", un clip simplu = nicio modificare de cod. Se implementează doar la un „Implementează" explicit. Fiecare schimbare concretă se propune întâi, cu cifre.
3. **După fiecare implementare:** intrare nouă în `docs/TODO-fineturi.md`, verificare de sintaxă (clang `-fsyntax-only` pe fișierul principal, cu stub-uri JUCE), arhivă completă + fișierele modificate cu calea din repo, și ce să urmărească la următorul test.
4. **Marker de build.** Help → About arată `Build <dată> <oră> UTC` (timpul compilării). Dacă rezultatele par neschimbate, primul pas e să verifice acest marker. Multe „nu s-a schimbat nimic" au fost builduri vechi sau fișiere încărcate incomplet.
5. **Snapshot stabil** înainte de orice experiment mare (arhivă + tag/ramură în GitHub).
6. **Ordinea în teste:** o singură schimbare per build, cu o ipoteză măsurabilă. Constante de test cu valoarea 0 (`kLowSmoothOff`, `kLowSkirtOn`) fac un experiment ușor de oprit.

## 2. Capcane de cod (confirmate)

- **Comentariu `//` la sfârșitul unei linii cu cod** înghite restul liniei (acolade, instrucțiuni) și dă erori în cascadă la început de clasă. Comentariile merg pe linia dinaintea codului.
- **`juce::String(double, 0)`** tipărește toate cifrele (ex. „14.5078 kHz"). Pentru zero zecimale folosește `String(roundToInt(x))`.
- **Declarații de membri** care folosesc un tip definit mai jos în clasă (ex. `std::vector<Peak>` înainte de `struct Peak`) trebuie puse după definiția tipului. Corpurile de funcții nu au problema.
- **Șiruri non-ASCII noi** (română): secvențe octale (ă=`\304\203`, ț=`\310\233`, ș=`\310\231`, î=`\303\256`, â=`\303\242`), niciodată caractere brute în sursă.
- **Formule din cap vs. măsurătoare:** de trei ori estimarea din cod a ieșit cu 15–35 px mai optimistă decât în FL (spațiu pentru inspector). Pragurile de layout se calibrează din cadre, nu din formulă.
- **Histerezis:** dacă o dimensiune presetată cade între pragul de apariție și cel de dispariție, comportamentul depinde de starea anterioară („uneori apare, uneori nu"). Pragurile trebuie să lase marjă clară pe ambele părți, inclusiv cu elementele opționale (pian) active.
- **Randare:** GL și alte plugin-uri (plugin-ul de referință alături) pot da crash; CPU e stabil. Calea de randare nu schimbă valorile analizorului, doar fluiditatea.

## 3. Analizor de spectru (`Source/UI/SpectrumAnalyzer.h`)

- Fereastră Blackman-Nuttall 8192 de puncte, FFT 16384 cu zero-padding, 1079 coloane log (1/93 octavă), hop ~21 ms.
- Lanț pe cadru: spectru fin → mix de vârfuri tonale → `noiseComp` (netezire, calibrare de nivel) → `bridgeValleys` (≥3,5 kHz) → EMA de putere + EMA dB → lift LF → atac `riseTab` și cădere constantă dB/s.
- Constantele care contează pentru valea „kick": `kLowGapFall`, `kLowDbAvg`, `kLowGapDeadDb`, `kLowEmaExtraMs` (sub 60 Hz mediere mai lungă, dispare la 72 Hz), `kLowLiftDb` (+3 dB sub 60 Hz). Au fost măsurate individual; nu presupune că „nu au efect" fără un clip făcut cu build-ul corect.
- Peak hold-ul era o linie separată (hold 1,8 s). O concluzie greșită a fost trasă măsurând-o în loc de curba principală: verifică mereu ce linie extragi.
- **HF închis (14.12 seara):** clip nou (zgomot roz + muzică, 3438 px lățime) a arătat că analizorul era cu +2…+5 dB PESTE referință la 12–20 kHz (la zgomot roz +5…+7), nu sub. Soluție: `kHighCutDb` = 2 dB (0 dB până la 9 kHz, liniar în log-frecvență, −2 dB de la 15 kHz în sus), aplicat pe `fp`/`fq` lângă `kLowLiftDb`. Cu 4 dB era vizual prea jos; cu 2 dB: ~0 dB la 15–20 kHz, ~−2 dB la 9–15 kHz (în marja de eroare). Marginea ~20 kHz și vârful de ~21 kHz nu s-au atins.
- Calibrare pe layout nou: x din etichetele 20 și 20k (log), y din scara dB din dreapta; mediane pe ferestre de 20 s, nu cadre izolate (cele două ferestre nu sunt sincronizate). Înălțimea clipului diferă uneori cu câțiva px (1396/1404/1398) = ~1 dB eroare verticală.
- Rămase (acceptate): podea sub 20 Hz, treaptă ~300 Hz.

## 4. Spectrum Grab ca la referință

Comportament observat în clipuri și implementat:
- Se activează cu cursorul nemișcat în jumătatea de jos a graficului. Spectrul Grab este un **peak hold** al curbei live (menținere 2 s, cădere 6 dB/s), cu contur alb deasupra umplerii live.
- **Etichete:** maximum 5, potrivite pe toate vârfurile detectate (nu doar primele 5), moarte doar după ~1,5 s fără vârf, înlocuire doar dacă provocatorul e cu ≥6 dB mai sus timp de ~0,6 s, nivelul punctului urcă repede și coboară lent, zonă moartă 1,5 dB. Etichetele din jurul cursorului (150 px, 260 px pe direcția de mișcare) sunt protejate.
- **Text:** Hz întregi sub 1 kHz, „1.3 kHz", „12 kHz" peste 9,95 kHz; fără etichete peste 20 kHz.
- **Prindere:** hover și drag și pe chip-ul cu text (6 px în jurul lui); eticheta de sub cursor are un avantaj de 8 px ca să nu sară pe vecină.
- **Apăsare:** banda Bell se creează imediat, la frecvența și Q-ul vârfului; nodul gri stă fix pe vârf; frecvența nu se schimbă la mișcare orizontală; gain-ul = distanța verticală față de punctul de apăsare; curba EQ devine subțire (1 px) și estompată (alpha ×0,6) cât timp se trage; spectrul înghețat se deformează elastic.
- Dacă un clip de referință arată că „nodul rămâne sus" dar cursorul pare lângă el, e probabil mod de mouse relativ: nu bloca cursorul real.

## 5. Interfață

- Preseturi de dimensiune: Medium 1180×724 (cu 700 estimam spațiul la limită cu pian pornit). Praguri inspector 280 (apare) / 266 (dispare).
- Meniuri și tooltip-uri urmăresc scalarea interfeței (`gUiScale`); la 100 % nu trebuie să se vadă nicio diferență.
- Fereastra de ajutor are text EN+RO în `Source/UI/Popovers2.h` și trebuie actualizată la orice schimbare de comportament.

## 6. Unelte de măsurare (de refăcut în proiectul nou)

- Extractor de cadre: `ffmpeg -vf fps=10 -q:v 2 f%03d.jpg`.
- Etichete: mască de culoare chihlimbar (`r>215, 150<g<225, b<90`), componente conexe (scipy) cu dimensiuni de chip; urmărire pe x (toleranță 14 px) pentru viață, rată de etichete noi, mișcare verticală.
- Curbă spectru: calibrare x0/dec/y10 per plugin pe zgomot roz sau semnale de test, apoi serii de timp pe benzi.
- Limite: la HF (>6 kHz) extragerea dădea artefacte de zeci de dB; folosește benzi mediate și un clip dedicat.
- Sesiunile din referință durează 1,5–3 s dacă utilizatorul reintră des în Grab; statisticile de viață a etichetelor se compară doar pe ferestre comparabile.

## 7. Ce să nu refaci

- Nu reintroduce `lowSkirt()` (aplatiza valea kick într-un platou; dezactivat cu `kLowSkirtOn = 0`).
- Nu schimba caracterul curbei analizorului (la referință e ~2× mai zimțată, decizia a fost să nu o imităm).
- Nu implementa din „Discuție"; nu trimite doar fișierele modificate fără arhiva completă (utilizatorul preferă arhiva întreagă).

## 8. Adăugat seara 14.12.2026

- **Bula nodului** (`updateBubble` în `PluginEditor.cpp`): bula nu mai acoperă niciun nod al benzii. Zonă interzisă de 16 px în jurul oricărui alt nod (inclusiv perechea Transient/Tonal); prioritate sus → jos → sus/jos deplasat → lateral (doar fallback); histerezis: rămâne unde e cât timp poziția e liberă. Săgeata arată mereu spre nod (sus: în jos, jos: în sus); lateral fără săgeată (`NodeBubble` nu are loc de desen). Pentru nodul combinat (galben) ordinea e dreapta → stânga → sus → jos, ca să rămână liber spațiul vertical în care apar Transient/Tonal. `NodeBubble::hitTest` lasă mouse-ul să treacă în jurul altor noduri (16 px), iar `bubbleCandidate` alege nodul cel mai apropiat de cursor.
- **Cum am găsit bug-ul:** clip scurt (610×448) cu bula sub romb acoperind cercul; cadre la 5 fps au arătat că bula stătea jos ~1 s și apoi trecea deasupra. Din cod nu se vedea de ce, deci regula a fost înăsprită în loc să caut un bug unic.
- **Mockup înainte de cod:** pentru reguli de poziționare a bulei, o replică în Python a algoritmului (aceleași 8 poziții, aceeași notare) arată cazurile imposibile (înconjurat de noduri) înainte să le descoperi în plugin. Mockup = imagine, nu captură; spune-o în legendă.
- **Fără nume de produse concurente:** nimic din proiect nu menționează alte produse (decizie 15.12.2026): nici textele vizibile (Help EN+RO, tooltip-uri), nici comentariile din cod, documentele sau `package.json`. Propozițiile se reformulează, nu se lasă goluri; în comentarii se folosește „referința” sau „the reference”. Atenție la „în" = `\303\256n`, nu doar `\303\256`, când faci înlocuiri automate în RO.
- **About:** doar Versiune/Build, Presets, Format; diagnosticele (CPU/UI) apar la Shift+click pe linia de versiune; măsurătorile pornesc doar cât sunt afișate.
- **Marker de build, nuanță:** build-ul din About e în UTC (ora României − 2 h) și apare după ~4 min de la upload. Compară-l cu ora livrării arhivei: un build „proaspăt" poate fi totuși înainte de ultimul fișier.
- **Mediu:** fără rețea, `rsync` lipsește; pentru snapshot folosește `tar` (exclude `build`). `Popovers2.h` nu se verifică singur cu clang; rulează verificarea pe `PluginEditor.cpp`, care îl include.

## 9. Sesiunea din 15.12.2026 (Dynamic Range, fereastra Stereo, masking, fereastra peer)

**Proces**
- **Mockup întâi, cod după.** Pentru fiecare schimbare vizuală (inel, bandă, linie live, fereastra Stereo, masking, etichete) am făcut o imagine din Python (PIL) cu variantele, utilizatorul a ales, abia apoi „Implementează". Mockup = imagine, nu captură; legenda spune asta. Scripturile stau în `/tmp/tc8/mk` (de refăcut dacă mediul se resetează).
- **Alegerea unei variante nu e un „Implementează".** „Varianta A" înseamnă doar alegerea; se cere explicit go-ul.
- **Scripturile de editare** (Python cu `str.replace`) trebuie să verifice `count(...) == 1` pe fiecare ancoră (`assert`). O înlocuire fără verificare a modificat, o dată, alte două widget-uri cu același text (`mouseExit`), iar o ancoră dispărută a oprit o editare întreagă. Un script care eșuează nu modifică fișierul: bine.
- **Verificarea de sintaxă** (`/tmp/chk.sh <fișier>`) rulează pe `PluginEditor.cpp` (include antetele UI) și acum și pe `PluginProcessor.cpp`; folosește stub-uri JUCE, deci nu prinde membri JUCE inexistenți. Compilarea reală e doar în workflow-ul GitHub (~4 min).
- **Clipuri: montaj de cadre.** Din clip, `ffmpeg -vf fps=4` + un montaj PIL cu decupajul din fiecare fereastră pe același rând arată imediat dacă două curbe se mișcă la fel. Așa s-a văzut că linia punctată roșie oscila cu ~20 dB, iar spectrul peer-ului doar câțiva dB.

**Dynamic Range (inel + curbe)**
- **Inelul** (`FGainKnob::paint`, `DynWidgets.h`): mâner, Range și GR pornesc de la unghiul gain-ului. Partea de semn a Range-ului: roșu stins translucid care se topește în gri (36 de segmente), gradient roșu aprins între gain și gain+Range, GR în chihlimbar. Opusul semnului e aproape negru. Hover pe inel îl înnegrește doar cât Range = 0. Drag: 0,2 dB/px (60 dB pe 300 px), independent de scara afișată; Shift = /6.
- **Model de curbe cu bandă dinamică:** curba GROASĂ e răspunsul live și oscilează între noduri și marcajele Range; curba statică devine subțire (noduri pe ea); Range-ul benzii selectate e o linie punctată subțire în culoarea benzii (liniuțe pentru Transient / combinat, puncte pentru Tonal). `computeCurves` dă `liveFullT/N` (= live + contribuția benzilor combinate). `strokeSplit` desenează „furca": curbă galbenă unică unde T == N, se desparte în roz/albastru unde diferă (>0,3 px), culoarea se face pe ~70 px.
- **Lecție:** cu multe noduri, trei straturi (statică, live, Range) aglomerează. Soluția aleasă: un singur strat gros (live), restul subțiri, iar culoarea benzii identifică Range-ul.

**Fereastra Stereo (popover tip 6)**
- Rămâne deschisă la click pe inspector, bulă sau alt nod; se închide la click pe grafic în afara nodurilor, pe propriul buton sau pe barele de sus / jos. Un drag nu o închide.
- Cu Unlink activ, fereastra urmărește fluxul nodului pe care s-a dat click (`setDynCh` → `stereoCh`).
- Se re-ancorează în timer (la redimensionare / mutare) și la Spectrum Grab copiază exact fade-ul inspectorului (`closeMs`, `hide()`, `isClosing()`); în `mouseDown`, cât fereastra se închide, click-ul se ignoră.

**Masking**
- **Hartă:** imagine de o linie (coral), desenată în ~24 de felii orizontale: plină de jos până la linia de 0 dB a EQ-ului, apoi fade liniar până sus. Mult mai ieftină decât un gradient pe fiecare coloană. Peste 20 kHz se folosește maximul ultimelor ~5 % din binuri.
- **Heat selectiv** (`computePsychoacousticMasking256`): smoothstep pe MSR (0 la −3 dB, 1 de la +9 dB), ciocnirea reciprocă doar 0,1. Intensitate liniară (`heat × 0,6`); exponentul 1,5 făcea valorile medii foarte palide.
- **Etichetele zonelor:** până la 3 zone (heat > 0,33, ≥ 6 coloane), paranteză sub grafic cu intervalul deasupra; cele care s-ar suprapune se omit.
- **Bug-ul „linia peer pulsează cu kick-ul":** curba peer-ului se actualiza doar când PISTA PROPRIE avea semnal (`snapData.hasAudio`); între loviturile unui kick cădea, apoi revenea. Regula: un element derivat din altă sursă se condiționează de prezența SURSEI LUI (`hasPeer`), nu de a pistei curente. La fel pentru heat: ținut între lovituri (tau 2,5 s).
- **Linia peer ≈ spectrul peer-ului, la cel mai mic cost:** inelul de 4096 de eșantioane trece prin aceeași analiză fină (`fineSpectrum`), apoi EMA de 50 ms în putere și aceeași atac / cădere ca la curbele proprii. Netezirea la 256 de puncte + două treceri gaussiene era ce făcea forma „vagă". Fără `noiseComp` / `bridgeValleys`. Rezoluția rămâne ~12 Hz; nivelul 2 (istoric 8192 + FFT 16384) doar dacă se cere.
- **Instance List:** cardul instanței curente apare primul (contur verde), peer-ul ales violet, bulină în culoarea pistei pe fiecare card; instanța curentă nu se poate alege.

**Fereastra peer (`PeerEditorWindow`, `PluginProcessor.cpp`)**
- `DocumentWindow` fără bară nativă și fără buton în bara de activități: `setUsingNativeTitleBar(false)`, `setTitleBarHeight(0)`, constructor cu `addToDesktop = false`, apoi `Component::addToDesktop(getDesktopWindowStyleFlags())` cu `windowAppearsOnTaskbar` scos printr-o suprascriere. Rămâne deasupra (`setAlwaysOnTop(true)`). Conținutul: bară proprie (26 px) + editorul; un `ComponentListener` urmărește redimensionarea editorului.
- **Culoarea pistei:** vine prin `AudioProcessor::updateTrackProperties` (`properties.colour`, opțional). FL Studio o trimite cu roșu și albastru inversate (test: pistă roșie → bară albastră, la toate pistele): se inversează la citire. Numele pistei vine pe același drum.
- Gazda decide fereastra plugin-ului; o fereastră deschisă din plugin nu poate fi identică, doar apropiată (culoare, fără al doilea buton în bară).

**Bara de jos**
- Secțiunea de masking își păstrează locul cât se poate. Ordinea în care cedează: iese din centru în spațiul liber → pierde prefixul „Split EQ - " → dispare „All bands" → textul se taie cu „…" → ascunsă sub ~130 px.

**Help**
- Orice schimbare de comportament vizibil intră în `Popovers2.h` (EN+RO). La 15.12 au fost adăugate: intrarea Masking, fereastra Stereo (în Dynamics) și ordinea de retragere a barei de jos (în Window size). Se verifică decodarea secvențelor octale RO cu un script scurt (octal → bytes → UTF-8) înainte de livrare.

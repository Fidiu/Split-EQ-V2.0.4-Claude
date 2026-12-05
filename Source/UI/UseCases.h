#pragma once
// Generated from usecases.json - concrete mix & mastering cases shown in Help > "Mix & Mastering".
#include <vector>

namespace fidiu::ui {

struct UseCase { const char* group; const char* titleEn; const char* titleRo; const char* descEn; const char* descRo; };

inline const std::vector<UseCase>& useCases() {
    static const std::vector<UseCase> v = {
        { R"FX(mix)FX", R"FX(Kick: punch without boxiness)FX", R"FX(Kick: pumn fără „cutie”)FX",
          R"FX(Source Tuning: Kick. Band at 3.5 kHz: Transient +3 dB (beater click). Band at 250 Hz: Tonal −3 dB (box). Band at 55 Hz: Tonal +2 dB (body). The click and the body now have separate gain, so lowering the box does not soften the attack.)FX",
          R"FX(Source Tuning: Kick. Bandă la 3,5 kHz: Transient +3 dB (clicul beater-ului). Bandă la 250 Hz: Tonal −3 dB (cutia). Bandă la 55 Hz: Tonal +2 dB (corpul). Clicul și corpul au câștig separat, deci reducerea „cutiei” nu înmoaie atacul.)FX" },
        { R"FX(mix)FX", R"FX(Snare: more crack, less ring)FX", R"FX(Snare: mai mult „crack”, mai puțin ringing)FX",
          R"FX(Band at 5 kHz: Transient +3 dB. Band at 900 Hz–1.2 kHz: Tonal −3 dB with a narrow Q to tame the ring. Band at 200 Hz: Tonal +2 dB for body. Use Audition: Transient to hear only the crack.)FX",
          R"FX(Bandă la 5 kHz: Transient +3 dB. Bandă la 900 Hz–1,2 kHz: Tonal −3 dB cu Q îngust pentru ringing. Bandă la 200 Hz: Tonal +2 dB pentru corp. Folosește Audition: Transient ca să auzi doar crack-ul.)FX" },
        { R"FX(mix)FX", R"FX(Drum bus: shorter room, same attack)FX", R"FX(Bus tobe: cameră mai scurtă, același atac)FX",
          R"FX(Source Tuning: Drums. Lower Transient Decay to ~30 ms and raise Separation to 60%. Band at 2 kHz: Tonal −3 dB with Tonal dynamics (Compress) so the room is reduced only when it swells. Transient stays untouched.)FX",
          R"FX(Source Tuning: Drums. Coboară Transient Decay la ~30 ms și ridică Separation la 60%. Bandă la 2 kHz: Tonal −3 dB cu dinamică Tonal (Compress), astfel camera scade doar când crește. Transientul rămâne neatins.)FX" },
        { R"FX(mix)FX", R"FX(Bass vs kick: share the low end)FX", R"FX(Bas vs kick: împarte registrul grav)FX",
          R"FX(Open one Split EQ on each track and turn Masking on. On the bass: Band at 60 Hz, Transient −3 dB, Tonal +1 dB, Tonal dynamics with SC Source External fed by the kick (Broadband scope off, In-Band on). The bass ducks only at the kick's body. Or run Smart Analyze in All Tracks mode.)FX",
          R"FX(Deschide câte un Split EQ pe fiecare pistă și pornește Masking. Pe bas: bandă la 60 Hz, Transient −3 dB, Tonal +1 dB, dinamică Tonal cu SC Source External alimentat de kick (scope In-Band). Basul cedează doar la corpul kick-ului. Sau rulează Smart Analyze în modul All Tracks.)FX" },
        { R"FX(mix)FX", R"FX(Vocal: sibilance and harshness)FX", R"FX(Voce: sibilante și asprime)FX",
          R"FX(Sibilance is mostly transient. Band at 6.5 kHz: Transient dynamics (Compress, Auto Attack/Release, range 4–6 dB). Band at 3 kHz: Tonal dynamics −3 dB for loud phrases only. Static EQ would dull the whole vocal; this acts only when the problem appears.)FX",
          R"FX(Sibilantele sunt în principal transiente. Bandă la 6,5 kHz: dinamică Transient (Compress, Auto Attack/Release, plajă 4–6 dB). Bandă la 3 kHz: dinamică Tonal −3 dB doar la frazele tari. Un EQ static ar întuneca toată vocea; aici acționează doar când apare problema.)FX" },
        { R"FX(mix)FX", R"FX(Vocal: presence and air)FX", R"FX(Voce: prezență și aer)FX",
          R"FX(Source Tuning: Vocals. Band at 3.5 kHz: Tonal +2 dB (sustained vowels carry presence). Band at 12 kHz High Shelf: Transient +1.5 dB for breath and consonant detail. Check with Delta to hear exactly what you added.)FX",
          R"FX(Source Tuning: Vocals. Bandă la 3,5 kHz: Tonal +2 dB (vocalele susținute dau prezența). Bandă la 12 kHz High Shelf: Transient +1,5 dB pentru respirație și detaliu de consoane. Verifică cu Delta ce ai adăugat.)FX" },
        { R"FX(mix)FX", R"FX(Acoustic guitar: less pick, more body)FX", R"FX(Chitară acustică: mai puțin pick, mai mult corp)FX",
          R"FX(Band at 4 kHz: Transient −2 dB. Band at 120 Hz: Tonal −3 dB (mud). Band at 8 kHz High Shelf: Tonal +1.5 dB for shimmer. The strum rhythm stays clear because the transient is shaped separately.)FX",
          R"FX(Bandă la 4 kHz: Transient −2 dB. Bandă la 120 Hz: Tonal −3 dB (noroi). Bandă la 8 kHz High Shelf: Tonal +1,5 dB pentru strălucire. Ritmul rămâne clar pentru că transientul e modelat separat.)FX" },
        { R"FX(mix)FX", R"FX(Pads and keys: clear space for the vocal)FX", R"FX(Pad-uri și clape: loc pentru voce)FX",
          R"FX(On the pad: Band at 300 Hz Tonal −3 dB with dynamics. Band at 2.5 kHz: Tonal −2 dB with SC Source External from the vocal. Widen with a Tonal Stereo Width of 140% on a band at 6 kHz. The pad breathes around the vocal instead of fighting it.)FX",
          R"FX(Pe pad: bandă la 300 Hz Tonal −3 dB cu dinamică. Bandă la 2,5 kHz: Tonal −2 dB cu SC Source External de la voce. Lărgește cu Tonal Stereo Width 140% pe o bandă la 6 kHz. Pad-ul respiră în jurul vocii.)FX" },
        { R"FX(mix)FX", R"FX(Hi-hats too sharp)FX", R"FX(Hi-hat-uri prea ascuțite)FX",
          R"FX(Band at 9 kHz: Transient dynamics, Compress, range 5 dB, Auto Release. Hats that hit hard are reduced, soft ones pass unchanged. Pair with a Low Cut at 300 Hz if the loop carries rumble.)FX",
          R"FX(Bandă la 9 kHz: dinamică Transient, Compress, plajă 5 dB, Auto Release. Hi-hat-urile puternice sunt reduse, cele line trec nemodificate. Adaugă un Low Cut la 300 Hz dacă bucla are rumble.)FX" },
        { R"FX(mix)FX", R"FX(Distorted guitar: tight without losing weight)FX", R"FX(Chitară distorsionată: strânsă fără să piardă greutatea)FX",
          R"FX(Source Tuning: Distorted Guitar. Band at 100 Hz: Transient −3 dB (tighter palm-mutes). Band at 3.5 kHz: Tonal −2 dB with dynamics (fizz only when it builds up). Low Cut at 80 Hz, 24 dB/oct.)FX",
          R"FX(Source Tuning: Distorted Guitar. Bandă la 100 Hz: Transient −3 dB (palm-mute mai strâns). Bandă la 3,5 kHz: Tonal −2 dB cu dinamică (fâșâit doar când crește). Low Cut la 80 Hz, 24 dB/oct.)FX" },
        { R"FX(master)FX", R"FX(Gentle master glue)FX", R"FX(Lipire fină pe master)FX",
          R"FX(Source Tuning: Master. Global Dynamics, Post position: Transient Compress with a 3 dB range and ratio 2; Tonal Compress with 2 dB range. Turn Tracking Bypass with Level Match on and compare at equal loudness before you accept the change.)FX",
          R"FX(Source Tuning: Master. Global Dynamics, poziția Post: Transient Compress plajă 3 dB, raport 2; Tonal Compress plajă 2 dB. Pornește Tracking Bypass cu Level Match și compară la volum egal înainte să accepți schimbarea.)FX" },
        { R"FX(master)FX", R"FX(Harsh top end at high level)FX", R"FX(Înalte aspre la volum mare)FX",
          R"FX(Band at 3.2 kHz: Tonal dynamics −2.5 dB, Q 1.4, stereo Mid. Band at 8 kHz: Transient dynamics −2 dB. The sustained harshness is reduced while the hit of the drums stays intact. Verify with Delta.)FX",
          R"FX(Bandă la 3,2 kHz: dinamică Tonal −2,5 dB, Q 1,4, stereo Mid. Bandă la 8 kHz: dinamică Transient −2 dB. Asprimea susținută scade, iar lovitura tobelor rămâne intactă. Verifică cu Delta.)FX" },
        { R"FX(master)FX", R"FX(Mono-compatible low end)FX", R"FX(Registru grav compatibil mono)FX",
          R"FX(Band 1: Low Cut at 25 Hz, 24 dB/oct. Band 2: Low Cut at 120 Hz, 12 dB/oct, Stereo mode Side, so only the side signal loses its lows. The bass is centred and stable on small speakers and club systems.)FX",
          R"FX(Banda 1: Low Cut la 25 Hz, 24 dB/oct. Banda 2: Low Cut la 120 Hz, 12 dB/oct, mod Stereo Side, astfel doar semnalul lateral pierde graveele. Basul rămâne centrat și stabil pe boxe mici și în club.)FX" },
        { R"FX(master)FX", R"FX(More punch on a flat master)FX", R"FX(Mai mult punch pe un master plat)FX",
          R"FX(Band at 3 kHz Bell: Transient +1.5 dB, Tonal 0 dB. Band at 60 Hz Bell: Transient +1 dB. Raise Separation to 60% if the split feels soft. Use Audition: Transient to confirm only the hits changed.)FX",
          R"FX(Bandă la 3 kHz Bell: Transient +1,5 dB, Tonal 0 dB. Bandă la 60 Hz Bell: Transient +1 dB. Ridică Separation la 60% dacă separarea e moale. Folosește Audition: Transient ca să confirmi că s-au schimbat doar loviturile.)FX" },
        { R"FX(master)FX", R"FX(Smart Analyze as a starting point)FX", R"FX(Smart Analyze ca punct de plecare)FX",
          R"FX(Choose the Full Mix / Master profile and start Analyze while the loudest section plays. Apply at 40–60% strength, then refine by ear. Undo restores the previous state. Treat the result as a first draft, not a verdict.)FX",
          R"FX(Alege profilul Full Mix / Master și pornește Analyze în timp ce rulează secțiunea cea mai tare. Aplică la 40–60% intensitate, apoi rafinează după ureche. Undo readuce starea anterioară. Rezultatul e o primă schiță, nu o sentință.)FX" },
        { R"FX(master)FX", R"FX(Stem mastering: drums vs music)FX", R"FX(Stem mastering: tobe vs muzică)FX",
          R"FX(Put one Split EQ on the drum stem and one on the music stem with Masking on. Drum stem: Transient +1 dB at 4 kHz. Music stem: Tonal −2 dB at the 2 kHz overlap with dynamics. Switch Masking to see where the stems still collide.)FX",
          R"FX(Pune un Split EQ pe stem-ul de tobe și unul pe cel de muzică, cu Masking pornit. Tobe: Transient +1 dB la 4 kHz. Muzică: Tonal −2 dB la suprapunerea de 2 kHz, cu dinamică. Comută Masking ca să vezi unde se mai ciocnesc stem-urile.)FX" },
    };
    return v;
}

} // namespace fidiu::ui

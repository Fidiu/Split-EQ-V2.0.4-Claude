#include <cstdio>
#include <vector>
#include <chrono>
#include "LinearPhaseEngine.h"
using namespace fidiu;
int main(){
  const double sr=48000; static std::array<DynamicSplitBand64,8> bands; for(auto&b:bands){b.prepare(sr); b.setLinearPhase(true);}
  BandSpec s; s.enabled=true; s.type=FilterType::Bell; s.freqHz=1000; s.q=2; s.slopeIndex=1; s.transientGainDb=6; s.tonalGainDb=-6; s.stereoMode=StereoMode::Stereo; s.tonalStereoMode=StereoMode::Stereo;
  BandDynParams d; 
  static LinearPhaseEngine eng; eng.prepare(sr,&bands);
  auto cfg=[&](bool on){ BandSpec t=s; t.enabled=on; bands[0].configure(t,true,d,d,SidechainScope::Broadband,SidechainSource::All);
     BandSpec u; u.enabled=false; for(int i=1;i<8;++i) bands[i].configure(u,true,d,d,SidechainScope::Broadband,SidechainSource::All);};
  cfg(true);
  const int N=16384; std::vector<double> yT(N), yN(N);
  for(int n=0;n<N;++n){ double tL=n==0?1:0,tR=tL,nL=tL,nR=tL; bands[0].processStereo(tL,tR,nL,nR,0,0); for(int i=1;i<8;++i) bands[i].processStereo(tL,tR,nL,nR,0,0);
     eng.process(tL,tR,nL,nR); yT[n]=tL; yN[n]=nL; }
  int pk=0; for(int n=0;n<N;++n) if(std::abs(yT[n])>std::abs(yT[pk])) pk=n;
  printf("latency const %d, transient peak at %d\n", LinearPhaseEngine::kLatency, pk);
  // symmetry around pk
  double asym=0,en=0; for(int k=1;k<1500;++k){ asym=std::max(asym,std::abs(yT[pk+k]-yT[pk-k])); }
  printf("max asymmetry %.3e\n",asym);
  // magnitude via DFT at a few freqs
  auto mag=[&](std::vector<double>&y,double f){ std::complex<double> a=0; for(int n=0;n<N;++n) a+=y[n]*std::polar(1.0,-2*3.14159265358979*f*n/sr); return 20*log10(std::abs(a)); };
  for(double f:{100.,500.,1000.,2000.,8000.}) printf("f=%6.0f  T %.2f dB (ideal %.2f)  N %.2f dB\n",f,mag(yT,f),bands[0].linearMagDb(false,f),mag(yN,f));
  // timing
  auto t0=std::chrono::steady_clock::now(); double acc=0;
  for(int n=0;n<48000*5;++n){ double a=std::sin(n*0.01),b=a,c=a*0.5,e=c; for(int i=0;i<8;++i) bands[i].processStereo(a,b,c,e,0,0); eng.process(a,b,c,e); acc+=a; }
  double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count(); printf("5 s of audio in %.3f s (%.1f%% of 1 core) %f\n",sec,sec/5*100,acc);
}

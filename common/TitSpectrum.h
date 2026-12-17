// TIT Audio - motor de espectro calibrado (AGPLv3). Es el mismo que usa TIT METER (calibrado contra un medidor profesional con musica):
// barras de 1/6 de octava, tonos puros exactos, correcciones de tilt solo en lo no tonal. NO cambiar la calibracion aqui sin cambiarla en TIT METER.
#pragma once
#include <vector>
#include <cmath>
#include <complex>
#include <algorithm>
#include <atomic>
#include <cstring>

#ifndef SMOOTHA
#define SMOOTHA 0.17
#endif
#ifndef BLENDF
#define BLENDF 0.65
#endif
#ifndef HFFALL
#define HFFALL 1.0
#endif
// Picos de 7 a 10 kHz: el medidor de referencia marca mas los golpes muy cortos (clics de kick) y menos las eses y el ruido sostenido.
// Se mide lo "puntiagudo" de la banda (pico de 1 ms frente a la media de 21 ms) y se corrige solo el pico, solo en lo no tonal.
#ifndef HFLO
#define HFLO 7000.0
#define HFHI 10000.0
#endif
#ifndef HFCREST0
#define HFCREST0 6.5   // dB de cresta o menos: sostenido (eses, ruido)
#define HFCREST1 10.5  // dB o mas: golpe corto (clic)
#endif
#ifndef HFG0A
#define HFG0A -2.0   // ganancia (dB) en sostenido, banda 7-8 kHz / 8-9 kHz / 9-10 kHz
#define HFG0B -1.5
#define HFG0C -1.5
#define HFG1A 2.0    // ganancia (dB) en golpe corto
#define HFG1B 3.0
#define HFG1C 3.5
#endif
// Ataque de nota (piano): al arrancar una nota de golpe, el salpicado del ataque baja el "aislamiento" y la subida de musica (w) se dispara ~100 ms (+3 dB de mas).
// Si la banda sube mas de ONS0 dB frente a hace ~0,17 s Y destaca sobre sus dos vecinas (nota, no golpe de bateria), w se anula en ese instante: lectura de tono, exacta.
#ifndef ONSLO
#define ONSLO 350.0
#define ONSHI 1000.0
#define ONSRISE0 8.0      // dB de subida: sin efecto por debajo
#define ONSRISE1 14.0     // dB de subida: efecto completo
#define ONSPEAK0 5.0      // dB sobre la mejor vecina: sin efecto por debajo
#define ONSPEAK1 9.0      // dB sobre la mejor vecina: efecto completo
#define ONSAGE 0.17       // s
#endif
namespace titspec {

constexpr double kPi = 3.14159265358979323846;

// Espectro en barras: FFT de 16384 con ventana Hann; cada barra = potencia de su banda (1/6 de octava entre fmin y fmax), en dBFS
class Spectrum {
public:
    static constexpr int kFft=16384; static constexpr int kN[4]={1024,4096,8192,16384};
    void prepare(double sr,double fmin=5.0,double fmax=30000.0,double bandsPerOct=6.0){
        fs=sr; hop=std::max(64,(int)(sr/200.0)); sinceFast=0; havePc=false; accMax.clear(); fmaxEff=std::min(fmax,0.5*sr*0.999); int nb=(int)std::ceil(std::log2(fmaxEff/fmin)*bandsPerOct);
        edges.resize(nb+1); for(int i=0;i<=nb;++i) edges[i]=fmin*std::pow(2.0,(double)i/bandsPerOct); edges.back()=std::min(edges.back(),fmaxEff);
        for(int t=0;t<4;++t){ int N=kN[t]; wins[t].resize(N); double ws=0; for(int i=0;i<N;++i){ wins[t][i]=0.5-0.5*std::cos(2*kPi*i/N); ws+=wins[t][i]; } norms[t]=2.0/ws; }
        // cada banda usa la FFT mas corta que aun le da >=10 bins de ancho (ajustado con musica contra la referencia): agudos rapidos (como el medidor de referencia), graves con resolucion
        // dos repartos de ventanas: el rapido (graves con FFT 8192) y el de antes (16384); las barras graves usan la media de los dos (en dB)
        auto mk=[&](const double* need,std::vector<int>& bt){ bt.assign(nb,3); for(int b=0;b<nb;++b){ double bw=edges[b+1]-edges[b]; for(int t=0;t<4;++t){ if(bw*kN[t]/sr>=need[t]){ bt[b]=t; break; } } } };
        static const double needFast[4]={10.0,5.0,1.0,0.0}, needOld[4]={10.0,5.0,5.0,0.0}; mk(needFast,bandTier); mk(needOld,bandTierOld);
        buf.assign(kFft,0.f); pos=0; bars.assign(nb,-120.f); smooth.assign(nb,-120.f); }
    void push(float x){ buf[pos]=x; pos=(pos+1)%kFft; hfTrack(x); ++nsamp; if(++sinceFast>=hop){ sinceFast=0; fastStep(); } }
    // cresta de la banda 7-10 kHz: pico de 1 ms / media de 21 ms (dB). Filtro paso banda (RBJ, ~7-10 kHz) y dos medias de potencia.
    void hfTrack(float x){
        if(bpInit!=fs){ bpInit=fs; const double f0=std::sqrt(HFLO*HFHI), Q=f0/(HFHI-HFLO), w0=2*kPi*f0/fs, al=std::sin(w0)/(2*Q), a0=1+al;
            bb0=al/a0; bb2=-al/a0; ba1=-2*std::cos(w0)/a0; ba2=(1-al)/a0; bz1=bz2=0; nwin=std::max(8,(int)std::lround(0.021*fs)); pring.assign((size_t)nwin,0.0); ppos=0; psum=0; e1=0;
            a1k=1.0-std::exp(-1.0/(0.0005*fs)); msN=std::max(1,(int)std::lround(0.001*fs)); msC=0; for(int i=0;i<kR1;++i) r1[i]=0; r1p=0; }
        const double y=bb0*x+bz1; bz1=-ba1*y+bz2; bz2=bb2*x-ba2*y; const double p=y*y;
        psum+=p-pring[(size_t)ppos]; pring[(size_t)ppos]=p; if(++ppos>=nwin) ppos=0;
        e1+=a1k*(p-e1); if(++msC>=msN){ msC=0; r1[r1p]=e1; r1p=(r1p+1)%kR1; } }
    double hfFactor(int b,double crest,double w) const { const double fc=std::sqrt(edges[b]*edges[b+1]); if(fc<HFLO||fc>HFHI) return 1.0;
        const double t=std::max(0.0,std::min(1.0,(crest-HFCREST0)/(HFCREST1-HFCREST0)));
        const double g0=fc<8000.0?HFG0A:(fc<9000.0?HFG0B:HFG0C), g1=fc<8000.0?HFG1A:(fc<9000.0?HFG1B:HFG1C), gdb=g0+(g1-g0)*t;
        return 1.0+(std::pow(10.0,gdb/20.0)-1.0)*w; }
    double hfCrestDb() const { double mx=0; for(int i=0;i<kR1;++i) mx=std::max(mx,r1[i]); const double mean=std::max(psum,0.0)/(double)nwin; return 10.0*std::log10((mx+1e-20)/(mean+1e-20)); }
    int numBars() const { return (int)bars.size(); }
    // calcula las barras (dBFS de pico de sinusoide equivalente) con caida suave
    // Calcula la amplitud lineal por barra (calibrada: un seno de amplitud A marca A).
    // Barra = max( potencia sumada en la banda / ENBW de Hann , pico local de 3 bins ) -> ruido = potencia de banda, tonos exactos.
    void computeAmp(){
        for(int t=0;t<4;++t) phave[t]=false;
        blendAmp(amp); havePc=true;
        { const double crest=hfCrestDb(); if((int)wlast.size()==(int)amp.size()) for(size_t b=0;b<amp.size();++b) amp[b]*=hfFactor((int)b,crest,wlast[b]); }
        // los agudos (ventana corta de 21 ms) se miran cada ~5 ms entre cuadros: el golpe de un hi-hat no se pierde entre dos lecturas
        const int nb=(int)bars.size(); if((int)accMax.size()!=nb) accMax.assign(nb,0.0);
        for(int b=0;b<nb;++b){ if(bandTier[b]==0 && accMax[b]>amp[b]) amp[b]=accMax[b]; accMax[b]=0.0; }
        onsPush();
    }
    // historial de potencia por banda (de las dos tablas de ventanas) para detectar el arranque de una nota
    void onsPush(){ if(psOld.empty()||psFast.empty()) return; hist.push_back({nsamp,psOld,psFast});
        while(hist.size()>2 && (double)(nsamp-hist[1].n)/fs>ONSAGE+0.1) hist.erase(hist.begin()); }
    double onsFactor(const std::vector<double>& ps,bool isOld,int b) const {
        const int nb=(int)ps.size(); const double fc=std::sqrt(edges[b]*edges[b+1]); if(fc<ONSLO||fc>ONSHI||hist.empty()) return 1.0;
        const Hist* h=nullptr; for(size_t i=0;i<hist.size();++i){ if((double)(nsamp-hist[i].n)/fs<=ONSAGE+0.1) { h=&hist[i]; break; } } if(!h) h=&hist.back();
        const std::vector<double>& pv=isOld?h->o:h->f; if((int)pv.size()!=nb) return 1.0;
        const double rise=10.0*std::log10((ps[b]+1e-30)/(pv[b]+1e-30));
        const double nbm=std::max(ps[std::max(0,b-1)],ps[std::min(nb-1,b+1)]); const double pk=10.0*std::log10((ps[b]+1e-30)/(nbm+1e-30));
        const double a=std::max(0.0,std::min(1.0,(rise-ONSRISE0)/(ONSRISE1-ONSRISE0))), c=std::max(0.0,std::min(1.0,(pk-ONSPEAK0)/(ONSPEAK1-ONSPEAK0)));
        return 1.0-a*c; }
    void blendAmp(std::vector<double>& outAmp){
        const int nb=(int)bars.size(); std::vector<double> aOld, aFast;
        computeAmpFor(bandTierOld,aOld); computeAmpFor(bandTier,aFast);
        outAmp.assign(nb,0.0);
        for(int b=0;b<nb;++b) outAmp[b]=(bandTier[b]==bandTierOld[b])?aFast[b]:std::pow(std::max(aFast[b],1e-30),BLENDF)*std::pow(std::max(aOld[b],1e-30),1.0-BLENDF);
    }
    // lectura rapida: solo se recalcula la FFT corta (agudos); las ventanas largas se reutilizan de la ultima lectura completa
    void fastStep(){
        if(!havePc||bars.empty()) return;
        const int nb=(int)bars.size(); if((int)accMax.size()!=nb) accMax.assign(nb,0.0);
        phave[0]=false; std::vector<double> a; std::vector<double> keepW=wlast; blendAmp(a); std::vector<double> wn=wlast; wlast=keepW; const double crest=hfCrestDb();
        for(int b=0;b<nb;++b) if(bandTier[b]==0){
            double v=a[b];
            // picos rapidos de agudos (eses de la voz): -1,2 dB a partir de ~8,5 kHz, solo en lo no tonal (los tonos siguen exactos)
            if((int)wn.size()==nb){ const double fc=std::sqrt(edges[b]*edges[b+1]); const double sp=std::max(0.0,std::min(1.0,std::log2(fc/8500.0)/0.25));
                v*=1.0+(std::pow(10.0,-1.2*sp/20.0)-1.0)*wn[b]; }
            // 7-10 kHz: golpes muy cortos (clics) un poco mas altos y sonido sostenido (eses) un poco mas bajo; solo en lo no tonal (w)
            if((int)wn.size()==nb) v*=hfFactor(b,crest,wn[b]);
            if(v>accMax[b]) accMax[b]=v; }
    }
    void computeAmpFor(const std::vector<int>& bt,std::vector<double>& out){
        const int nb=(int)bars.size(); out.assign(nb,0.0);
        std::vector<double> psv(nb,0.0), pk3v(nb,0.0), gv(nb,1.0), wv(nb,1.0); std::vector<int> nbin(nb,1);
        for(int t=0;t<4;++t){
            bool used=false; for(int b=0;b<nb;++b) if(bt[b]==t){ used=true; break; } if(!used) continue;
            const int N=kN[t];
            if(!phave[t]){ std::vector<std::complex<double>> a(N); const int start=pos-N;
                for(int i=0;i<N;++i) a[i]={buf[(size_t)(((start+i)%kFft+kFft)%kFft)]*wins[t][i],0.0}; fft(a);
                pc[t].assign(N/2+1,0.0); for(int k=0;k<=N/2;++k){ double m=std::abs(a[k])*norms[t]; pc[t][k]=m*m; } phave[t]=true; }
            const std::vector<double>& p=pc[t];
            for(int b=0;b<nb;++b){ if(bt[b]!=t) continue;
                int k0=(int)std::ceil(edges[b]*N/fs), k1=(int)std::ceil(edges[b+1]*N/fs)-1; if(k0<1) k0=1;
                double sum=0, pk3=0;
                if(k1<k0){ int kn=std::max(1,(int)std::lround(0.5*(edges[b]+edges[b+1])*N/fs)); k0=k1=kn; }
                for(int k=k0;k<=k1&&k<N/2;++k){ sum+=p[k]; double tt=(p[k-1]+p[k]+p[k+1])/1.5; if(tt>pk3) pk3=tt; }
                psv[b]=sum/1.5; pk3v[b]=pk3; nbin[b]=std::max(1,k1-k0+1); } }
        for(int b=0;b<nb;++b){
            // ruido (energia repartida en muchos bins Y en muchas bandas) sube unos 6 dB sobre la potencia como el medidor de referencia;
            // tonos y barridos (energia concentrada en pocas bandas) quedan exactos
            double ps=psv[b], pk3=pk3v[b], conc=ps>1e-30?std::min(1.0,pk3/ps):1.0;
            double far=0; int nf=0; for(int d=3;d<=5;++d){ if(b-d>=0){ far+=psv[b-d]; ++nf; } if(b+d<nb){ far+=psv[b+d]; ++nf; } }
            far=nf>0?far/nf:0.0; double isoDb=10.0*std::log10((ps+1e-30)/(far+1e-30));
            double w=std::max(0.0,std::min(1.0,(55.0-isoDb)/20.0)); w*=onsFactor(psv,&bt==&bandTierOld,b);   // musica y ruido: subida completa; tono/barrido casi puros (>55 dB sobre el resto): nada
            const double M=(double)nbin[b], c0=std::min(1.0,3.0/M), cn=M>3.0?std::max(0.0,(conc-c0)/(1.0-c0)):1.0;   // concentracion normalizada: ruido 0, tono 1
            const double rel=std::max(0.0,std::min(1.0,(M-3.0)/5.0));                                          // pocas bins: no fiable -> solo aislamiento
            double g=1.0+1.07*w*((1.0-rel)+rel*(1.0-cn));
            const double fc=std::sqrt(edges[b]*edges[b+1]), tr=std::max(0.0,std::min(1.0,std::log2(fc/500.0)/3.3));   // +5,3 dB a partir de 5 kHz en lo no tonal (medido contra la referencia con musica)
            const double lo=std::max(0.0,std::min(1.0,std::log2(150.0/fc)/1.0));                                   // y -4,5 dB en graves (<100 Hz)
            const double hf=std::max(0.0,std::min(1.0,std::log2(fc/8500.0)/0.246));                                // -2,4 dB: empieza en 8,5 kHz y llega completo en 10 kHz
            // correccion en dB entre 0,7 y 5 kHz en lo no tonal (medida contra la referencia con musica; interpolada en log-frecuencia)
            static const double mf[]={350,400,900,1000,1260,1600,2500,2830,3560,4000,4490,4950};
            static const double md[]={0.0,1.2,1.2,0.8,1.0,0.8,1.0,0.8,0.9,1.7,-0.7,0.0};
            static const int nm=(int)(sizeof(mf)/sizeof(mf[0]));
            double midDb=0.0;
            if(fc>mf[0]&&fc<mf[nm-1]){ int i=0; while(i<nm-2&&fc>mf[i+1]) ++i;
                const double t=std::log2(fc/mf[i])/std::log2(mf[i+1]/mf[i]); midDb=md[i]+(md[i+1]-md[i])*t; }
            // muy agudos: -1,5 dB extra de 12 kHz hacia arriba (medido en dos canciones: ahi la referencia marca menos)
            const double top=std::max(0.0,std::min(1.0,std::log2(fc/12000.0)/0.4));
            const double up5=std::max(0.0,std::min(1.0,std::log2(fc/3900.0)/0.25))*std::max(0.0,std::min(1.0,1.0-std::log2(fc/8000.0)/0.17));   // -2,0 dB entre 4,5 y 8 kHz
            // kick (barras de ~42 y ~48 Hz): -2,6 dB como maximo y solo en lo no tonal (la referencia marca ~1,8 dB menos en los golpes)
            const double kk=std::max(0.0,1.0-std::fabs(std::log2(fc/45.0))/0.3);
            const double tl=1.0+(std::pow(10.0,(4.6*tr-6.5*lo-1.6*hf-1.5*top-2.5*kk+midDb-2.0*up5)/20.0)-1.0)*w;
            gv[b]=g*tl; wv[b]=w; }
        // la subida se suaviza entre bandas vecinas: sin saltos de barra a barra (que "se descontrole")
        wlast=wv; if(&bt==&bandTierOld) psOld=psv; else psFast=psv;
        for(int b=0;b<nb;++b){ const double gl=gv[std::max(0,b-1)], gr=gv[std::min(nb-1,b+1)], gs0=0.25*gl+0.5*gv[b]+0.25*gr, gs=gv[b]+(gs0-gv[b])*wv[b];
            // energia de la banda repartida con las vecinas (barras menos nerviosas, como la referencia); los tonos puros siguen exactos por pk3
            const double pl=psv[std::max(0,b-1)], pr=psv[std::min(nb-1,b+1)], pm0=SMOOTHA*pl+(1.0-2.0*SMOOTHA)*psv[b]+SMOOTHA*pr, pm=psv[b]+(pm0-psv[b])*wv[b];   // tonos y barridos (w=0): sin repartir, miden lo que son
            // el kick (barras de ~42 y ~48 Hz) tambien se lee por el pico de 3 bins: ahi tambien baja, solo en lo no tonal (w) y los tonos puros siguen exactos
            const double fcb=std::sqrt(edges[b]*edges[b+1]), kkb=std::max(0.0,1.0-std::fabs(std::log2(fcb/45.0))/0.3);
            const double kp=1.0+(std::pow(10.0,-2.5*kkb/20.0)-1.0)*wv[b];
            out[b]=std::max(std::sqrt(pm)*gs, std::sqrt(pk3v[b])*kp); }
    }
    void setFromAmps(const std::vector<double>& m,float fallDb=1.5f){
        // Ensanchamiento medido en el vecindario: cada barra aporta a sus vecinas (+1: -15,5 dB, -1: -21 dB, +2: -35 dB, -2: -40 dB)
        static const int   ks[4]={1,-1,2,-2}; static const double kd[4]={15.5,21.0,35.0,40.0};
        const int n=(int)std::min(bars.size(),m.size());
        for(int b=0;b<n;++b){ double v=m[b];
            for(int q=0;q<4;++q){ int j=b-ks[q]; if(j>=0&&j<n) v=std::max(v,m[j]*std::pow(10.0,-kd[q]/20.0)); }
            float db=v>1e-9?(float)(20.0*std::log10(v)):-120.f; bars[b]=db;
            // los agudos caen mas rapido que los graves (reaccionan antes): x1 hasta 500 Hz, x HFFALL a partir de 2 kHz
            const double fc=std::sqrt(edges[b]*edges[b+1]), rr=std::max(0.0,std::min(1.0,std::log2(fc/500.0)/2.0));
                        const float fb=fallDb;   // misma caida para tonos y musica: Release 1000 ms = 17 dB/s (medido en la referencia)
            smooth[b]=std::max(db,smooth[b]-fb*(float)(1.0+(HFFALL-1.0)*rr)); } }
    static constexpr int kR1=21; double bpInit=0, bb0=0, bb2=0, ba1=0, ba2=0, bz1=0, bz2=0, psum=0, e1=0, a1k=0, r1[kR1]={}; int nwin=1008, ppos=0, msN=48, msC=0, r1p=0; std::vector<double> pring;
    struct Hist{ long long n; std::vector<double> o,f; }; std::vector<Hist> hist; std::vector<double> psOld, psFast; long long nsamp=0;
    std::vector<double> wlast; std::vector<double> pc[4]; bool phave[4]={false,false,false,false}; bool havePc=false; std::vector<double> accMax; int sinceFast=0, hop=240;
    void compute(float fallDb=1.5f){ computeAmp(); setFromAmps(amp,fallDb); }
    std::vector<double> amp;
    std::vector<float> bars, smooth; std::vector<double> edges;
private:
    static void fft(std::vector<std::complex<double>>& a){ int n=(int)a.size(); for(int i=1,j=0;i<n;++i){ int bit=n>>1; for(;j&bit;bit>>=1) j^=bit; j^=bit; if(i<j) std::swap(a[i],a[j]); }
        for(int len=2;len<=n;len<<=1){ double ang=-2*kPi/len; std::complex<double> wl(std::cos(ang),std::sin(ang)); for(int i=0;i<n;i+=len){ std::complex<double> w(1); for(int j=0;j<len/2;++j){ auto u=a[i+j], v=a[i+j+len/2]*w; a[i+j]=u+v; a[i+j+len/2]=u-v; w*=wl; } } } }
    double fs=48000, fmaxEff=30000; double norms[4]={1,1,1,1}; std::vector<double> wins[4]; std::vector<int> bandTierOld, bandTier; std::vector<float> buf; int pos=0;
};

// Correlacion de fase, pan y RMS (ventana ~300 ms)

// Cola sin bloqueos (hilo de audio -> interfaz) con los canales L y R
class StereoFeed {
public:
    static constexpr int kSize = 1 << 16;
    StereoFeed(): l(kSize,0.f), r(kSize,0.f) {}
    void push(const float* L,const float* R,int n) noexcept {
        int w=wr.load(std::memory_order_relaxed);
        for(int i=0;i<n;++i){ l[(size_t)w]=L[i]; r[(size_t)w]=R?R[i]:L[i]; w=(w+1)&(kSize-1); }
        wr.store(w,std::memory_order_release); }
    // interfaz: todo lo pendiente (si el hilo de audio adelanta mas de kSize, se descarta lo viejo)
    // maxKeep: si el host va mas rapido que el tiempo real (p. ej. PluginDoctor) y se acumula atraso, solo se procesa lo ultimo
    template<class F> void drain(F&& f,int maxKeep=kSize){
        int w=wr.load(std::memory_order_acquire); int n=(w-rd+kSize)&(kSize-1); if(n>maxKeep){ rd=(w-maxKeep+kSize)&(kSize-1); n=maxKeep; }
        for(int i=0;i<n;++i){ int k=(rd+i)&(kSize-1); f(l[(size_t)k],r[(size_t)k]); }
        rd=w; }
private:
    std::vector<float> l,r; std::atomic<int> wr{0}; int rd=0;
};

// Dos motores (L y R); la barra es la media de las amplitudes, como en TIT METER
class StereoSpectrum {
public:
    void prepare(double sr){ fs=sr; a.prepare(sr,20.0,20000.0,6.0); b.prepare(sr,20.0,20000.0,6.0); }
    double sampleRate() const { return fs; }
    void push(float L,float R){ a.push(L); b.push(R); }
    void feed(StereoFeed& q){ q.drain([this](float L,float R){ push(L,R); }, fs>0 ? std::max(1024,(int)(fs/10.0)) : StereoFeed::kSize); }
    void update(float fallDb){
        a.computeAmp(); b.computeAmp(); std::vector<double> m(a.amp.size());
        for(size_t i=0;i<m.size();++i) m[i]=0.5*(a.amp[i]+b.amp[i]);
        a.setFromAmps(m,fallDb); }
    int numBars() const { return a.numBars(); }
    const std::vector<double>& edges() const { return a.edges; }
    const std::vector<float>& smooth() const { return a.smooth; }   // dBFS por barra, con caida
private:
    Spectrum a,b; double fs=0;
};

// Solo dibujo: ante un tono puro aislado las barras vecinas se muestran con la caida de la referencia
// (+1: -13 dB, -1: -18, +2: -31, -2: -36, +-3: -41). La medicion no se toca; con musica no actua.
inline void toneSkirt(std::vector<float>& dv){
    const int nb=(int)dv.size(); if(nb<8) return;
    int bi=0; for(int i=1;i<nb;++i) if(dv[(size_t)i]>dv[(size_t)bi]) bi=i;
    const float P=dv[(size_t)bi]; if(P<=-45.f) return;
    for(int i=0;i<nb;++i) if(std::abs(i-bi)>3 && dv[(size_t)i]>P-25.f) return;
    static const float kc[7]={41.f,36.f,18.f,0.f,13.f,31.f,41.f};
    for(int d=-3;d<=3;++d){ const int j=bi+d; if(d!=0&&j>=0&&j<nb) dv[(size_t)j]=std::min(dv[(size_t)j],P-kc[d+3]); } }

} // namespace titspec

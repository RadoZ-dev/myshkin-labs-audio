#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <functional>
#define private public
#include "FreezeEngine.h"
#undef private
using namespace juce; using namespace frz;
static int failures = 0;
#define CHECK(c, m) do { if (c) std::cout << "  ok   " << m << "\n"; else { std::cout << "  FAIL " << m << "\n"; ++failures; } } while (0)
constexpr double SR = 48000; constexpr int BS = 256;
struct Rig {
  Engine e; Settings s; std::function<float(int64)> in = [](int64){return 0.0f;};
  std::vector<float> L, R;
  Rig() { e.prepare (SR, BS); s.dry = 0; s.drift = 0; s.width = 0; s.texture = 0; s.speed = 0.01f; }
  void run (double secs) {
    L.clear(); R.clear(); AudioBuffer<float> b (2, BS);
    for (int64 d = 0; d < (int64)(secs*SR); d += BS) {
      for (int i = 0; i < BS; ++i) { float v = in (e.now + i); b.setSample (0, i, v); b.setSample (1, i, v); }
      e.process (b, 2, s);
      for (int i = 0; i < BS; ++i) { L.push_back (b.getSample (0, i)); R.push_back (b.getSample (1, i)); }
    }
  }
  double rms (size_t from = 0) { double a = 0; for (size_t i = from; i < L.size(); ++i) a += L[i]*L[i]; return std::sqrt (a / (L.size() - from)); }
  // amplitude of a frequency component (Goertzel-ish via correlation)
  double amp (double f, size_t from, size_t len) { double c=0, s2=0; for (size_t i=0;i<len;++i){ double ph=2*M_PI*f*i/SR; c+=L[from+i]*std::cos(ph); s2+=L[from+i]*std::sin(ph);} return 2*std::sqrt(c*c+s2*s2)/len; }
  double freq (size_t from, size_t len) { int zc=0; double first=-1,last=0; for (size_t i=from+1;i<from+len;++i) if (L[i-1]<0 && L[i]>=0){ double t=i-1+L[i-1]/(L[i-1]-L[i]); if(first<0) first=t; last=t; ++zc;} return zc>1 ? (zc-1)*SR/(last-first) : 0; }
};
static std::function<float(int64)> sine (double f, float a) { return [f,a](int64 t){ return a*(float)std::sin(2*M_PI*f*t/SR); }; }
int main() {
  std::cout << "Latch freeze of a 440 Hz sine\n";
  { Rig r; r.in = sine (440, 0.5f); r.run (0.5);
    r.e.post (cmdFreeze); r.run (0.3); r.in = [](int64){return 0.0f;};
    r.run (3.0);
    CHECK (r.e.frozen.load(), "frozen");
    double a = r.amp (440, 48000, 48000), f = r.freq (48000, 96000);
    std::cout << "     amp " << a << " freq " << f << " rms " << r.rms (48000) << "\n";
    CHECK (std::abs (a - 0.5) < 0.06, "same level as the input (" + std::to_string (a) + ")");
    CHECK (std::abs (f - 440) < 0.5, "same pitch");
    // stability: rms first vs last second
    double r1=0,r2=0; for (int i=0;i<48000;++i){ r1+=r.L[i]*r.L[i]; r2+=r.L[r.L.size()-48000+i]*r.L[r.L.size()-48000+i]; }
    CHECK (std::abs (std::sqrt(r1/r2) - 1.0) < 0.02, "holds steady (no decay)");
    // smoothness: max sample-to-sample jump small relative to sine slope
    double mj=0; for (size_t i=1;i<r.L.size();++i) mj = std::max (mj, (double) std::abs (r.L[i]-r.L[i-1]));
    CHECK (mj < 0.5*2*M_PI*440/SR*1.3, "no clicks (max step " + std::to_string (mj) + ")");
    r.e.post (cmdRelease); r.run (0.5);
    CHECK (r.rms (12000) < 1e-4, "RELEASE fades it out");
  }
  std::cout << "Gliss 440 -> 660\n";
  { Rig r; r.s.gliss = 1.0f; r.in = sine (440, 0.4f); r.run (0.4); r.e.post (cmdFreeze); r.run (0.3);
    r.in = sine (660, 0.4f); r.run (0.4); r.e.post (cmdFreeze); r.run (0.1);
    r.in = [](int64){return 0.0f;};
    r.run (1.6);
    // capture done ~50ms after press; glide 1s
    double fm = r.freq ((size_t)(0.45*SR), 2400), fe = r.freq ((size_t)(1.2*SR), 9600);
    std::cout << "     mid " << fm << " end " << fe << "\n";
    CHECK (fm > 470 && fm < 630, "glides through the middle");
    CHECK (std::abs (fe - 660) < 1, "lands on 660");
    CHECK (r.amp (440, (size_t)(1.2*SR), 9600) < 0.01, "no 440 left (it moved, not crossfaded)");
  }
  std::cout << "Layers\n";
  { Rig r; r.s.layers = 2;
    for (double f : { 440.0, 550.0 }) { r.in = sine (f, 0.3f); r.run (0.3); r.e.post (cmdFreeze); r.run (0.3); }
    r.in = [](int64){return 0.0f;}; r.run (1.0);
    CHECK (r.amp (440, 24000, 24000) > 0.2 && r.amp (550, 24000, 24000) > 0.2, "two layers sound together");
    CHECK (r.e.layersActive.load() == 2, "2 layers active");
    r.in = sine (660, 0.3f); r.run (0.3); r.e.post (cmdFreeze); r.run (0.3); r.in = [](int64){return 0.0f;}; r.run (1.0);
    CHECK (r.amp (440, 24000, 24000) < 0.01 && r.amp (550, 24000, 24000) > 0.2 && r.amp (660, 24000, 24000) > 0.2, "third freeze pushes out the oldest");
  }
  std::cout << "Pitch, octaves, tap-to-release\n";
  { Rig r; r.s.latchTap = tapRelease; r.in = sine (330, 0.4f); r.run (0.3); r.e.post (cmdFreeze); r.run (0.3); r.in = [](int64){return 0.0f;};
    r.s.pitch = 12; r.run (1.0);
    CHECK (std::abs (r.freq (24000, 9600) - 660) < 1, "pitch +12 = one octave up");
    r.s.pitch = 0; r.s.octDown = 1; r.s.octUp = 0.5f; r.run (1.0);
    CHECK (r.amp (165, 24000, 24000) > 0.3 && r.amp (660, 24000, 24000) > 0.15, "octave down and up added");
    r.e.post (cmdFreeze); r.run (0.5);
    CHECK (! r.e.frozen.load() && r.rms (12000) < 1e-4, "tap again releases (tap = release setting)");
  }
  std::cout << "Momentary\n";
  { Rig r; r.s.mode = modeMomentary; r.in = sine (440, 0.4f); r.run (0.3); r.e.post (cmdHoldOn); r.run (0.3);
    r.in = [](int64){return 0.0f;}; r.run (0.5); CHECK (r.e.frozen.load() && r.rms() > 0.2, "held: frozen");
    r.e.post (cmdHoldOff); r.run (0.5); CHECK (! r.e.frozen.load() && r.rms (12000) < 1e-4, "let go: gone"); }
  std::cout << "Auto\n";
  { Rig r; r.s.mode = modeAuto; r.s.gliss = 0.2f; r.s.speed = 0.05f;
    auto pluck = [](double f, int64 start) { return [f,start](int64 t){ double x = (t-start)/SR; return x < 0 ? 0.0f : (float)(0.5*std::exp(-x*1.5)*std::sin(2*M_PI*f*x)); }; };
    r.run (0.3); r.in = pluck (220, r.e.now); r.run (1.5);
    CHECK (r.e.frozen.load(), "a note gets frozen by itself");
    double a220 = r.amp (220, (size_t)(1.0*SR), 12000);
    r.in = pluck (330, r.e.now); r.run (1.5);
    double f2 = r.freq ((size_t)(1.0*SR), 9600);
    std::cout << "     220 amp " << a220 << ", after 2nd note freq " << f2 << "\n";
    CHECK (std::abs (f2 - 330) < 2, "the next note replaces it");
    r.e.post (cmdFreeze); r.run (0.5); CHECK (! r.e.autoEngaged.load() && ! r.e.frozen.load(), "footswitch turns Auto off");
  }
  std::cout << "Noise and silence\n";
  { Rig r; r.s.texture = 1; Random rnd (1); struct P { Rig& r; ~P(){ std::cout << "     noise capture partials: " << r.e.newCount << "\n"; } }; r.in = [&rnd](int64){ return (rnd.nextFloat()*2-1) * 0.17f; }; // rms ~0.1
    r.run (0.5); r.e.post (cmdFreeze); r.run (0.3); r.in = [](int64){return 0.0f;}; r.run (1.0);
    std::cout << "     noise rms " << r.rms (12000) << " (input 0.098)\n";
    CHECK (r.rms (12000) > 0.06 && r.rms (12000) < 0.16, "frozen noise at about the same level");
  }
  { Rig r; r.run (0.3); r.e.post (cmdFreeze); r.run (0.5); CHECK (! r.e.frozen.load(), "freezing silence does nothing"); }
  std::cout << "Chord (E major) + CPU\n";
  { Rig r; r.s.drift = 0.3f; r.s.width = 0.7f; r.s.texture = 0.6f; r.s.octDown = 0.5f; r.s.octUp = 0.5f; r.s.layers = 4;
    r.in = [](int64 t){ double x=t/SR, v=0; for (double f : {82.4,123.5,164.8,207.7,246.9,329.6}) for (int h=1;h<=8;++h) v += 0.05/h*std::sin(2*M_PI*f*h*x+h); return (float) v; };
    r.run (0.4); for (int i=0;i<4;++i){ r.e.post (cmdFreeze); r.run (0.3); std::cout << "     capture partials: " << r.e.newCount << "\n"; }
    auto t0 = Time::getMillisecondCounterHiRes(); r.run (10.0); auto ms = Time::getMillisecondCounterHiRes() - t0;
    std::cout << "     partials in snapshot: " << r.e.snap.numPartials << ", 10 s of audio took " << ms << " ms\n";
    CHECK (ms < 1000, "4 layers + octaves: < 10% of one core");
    double mx=0; for (auto v : r.L) mx = std::max (mx, (double) std::abs (v)); CHECK (mx < 4.0, "no blow-up (peak " + std::to_string (mx) + ")");
  }
  std::cout << (failures ? "FAILURES " + std::to_string (failures) : std::string ("ALL PASSED")) << "\n";
  return failures;
}

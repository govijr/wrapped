// Display type (SF Pro Display when installed), palettes and the story artwork.
#include <cmath>
#include <cstdio>
#include <map>

#include "app.hpp"

namespace mw {
using namespace axtui;

Face& face(float px, W w) {
  static std::map<std::pair<int, int>, std::unique_ptr<Face>> cache;
  const int size = std::max(6, static_cast<int>(std::lround(px)));
  auto& slot = cache[{size, static_cast<int>(w)}];
  if (!slot) {
    static const std::vector<std::string> names[] = {
        {"SFProDisplay-Black", "AvenirNext-Heavy", "HelveticaNeue-Bold"},
        {"SFProDisplay-Heavy", "AvenirNext-Heavy", "HelveticaNeue-Bold"},
        {"SFProDisplay-Bold", "AvenirNext-Bold", "HelveticaNeue-Bold"},
        {"SFProDisplay-Semibold", "AvenirNext-DemiBold", "HelveticaNeue-Medium"},
        {"SFProDisplay-Medium", "AvenirNext-Medium", "HelveticaNeue-Medium"},
        {"SFProDisplay-Regular", "AvenirNext-Regular", "HelveticaNeue"},
    };
    slot = std::make_unique<Face>(names[static_cast<int>(w)], static_cast<float>(size));
  }
  return *slot;
}

float measure(const std::string& s, float px, W w) { return face(px, w).measure(s); }

float draw(Canvas& c, const std::string& s, float x, float baseline, float px, W w, Color col, int align) {
  Face& f = face(px, w);
  const float width = f.measure(s);
  if (align == 1) x -= width / 2;
  if (align == 2) x -= width;
  f.draw(c, s, x, baseline, col);
  return width;
}

float fit(const std::string& s, float px, W w, float width) {
  float p = px;
  for (int i = 0; i < 40 && p > 8 && measure(s, p, w) > width; ++i) p *= 0.92f;
  return p;
}

std::string fmt_int(double n) {
  long long v = std::llround(n);
  std::string s = std::to_string(v < 0 ? -v : v), out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (i && (s.size() - i) % 3 == 0) out += ',';
    out += s[i];
  }
  return (v < 0 ? "-" : "") + out;
}

std::string fmt_short(double n) {
  char b[32];
  if (n >= 1e9) std::snprintf(b, sizeof b, "%.1fB", n / 1e9);
  else if (n >= 1e6) std::snprintf(b, sizeof b, "%.1fM", n / 1e6);
  else if (n >= 1e4) std::snprintf(b, sizeof b, "%.0fK", n / 1e3);
  else return fmt_int(n);
  return b;
}

std::string month_day(const std::string& d) {
  static const char* m[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (d.size() < 10) return d;
  const int mo = std::atoi(d.substr(5, 2).c_str()), day = std::atoi(d.substr(8, 2).c_str());
  return std::string(m[std::clamp(mo - 1, 0, 11)]) + " " + std::to_string(day);
}

std::string hour_label(int h) {
  const int hh = h % 12 == 0 ? 12 : h % 12;
  return std::to_string(hh) + (h < 12 ? " AM" : " PM");
}

const Palette kPalettes[] = {
    {rgb(0xff85a9), rgb(0x946bff), kLime},
    {rgb(0x80ffca), rgb(0x8067fe), rgb(0xbdb1ff)},
    {rgb(0xff668a), rgb(0xffad65), kLime},
    {rgb(0x9a80ff), rgb(0x50c3fc), rgb(0x94ffd8)},
    {rgb(0xff7591), rgb(0x846eff), rgb(0xffb4d0)},
    {rgb(0x9be7ff), rgb(0x886df8), kLime},
};
const int kPaletteCount = std::size(kPalettes);

namespace {
template<size_t N>
Color ramp(const Color (&colors)[N], float u) {
  float f = std::clamp(u, 0.f, 1.f) * (N - 1);
  int i = std::min(int(f), int(N) - 2);
  return mix(colors[i], colors[i+1], f-i);
}

void pixel(Bitmap& b, int x, int y, Color col) {
  auto* p = &b.rgba[(y*b.w+x)*4];
  p[0] = col.r; p[1] = col.g; p[2] = col.b; p[3] = 255;
}

// Distance to the four loops and crossing strokes of a Command key, or a sparkle.
float shape(float x, float y, bool command) {
  x = std::abs(x); y = std::abs(y);
  if (!command) {
    if (std::max(x,y) > 0.82f) return std::hypot(std::max(x,y)-0.82f,std::min(x,y))-0.04f;
    return 0.78f - std::hypot(0.82f-x, 0.82f-y);
  }
  float loop = std::abs(std::hypot(x-0.48f, y-0.48f) - 0.2f);
  float bar = std::hypot(std::max(x-0.48f, 0.f), y-0.28f);
  return std::min({loop, bar, std::hypot(std::max(y-0.48f, 0.f), x-0.28f)}) - 0.096f;
}

// Bake the bevel, reflections and extrusion once at full resolution.
Bitmap sculpture(bool command) {
  constexpr int n = 512;
  Bitmap b{n, n, std::vector<uint8_t>(n*n*4)};
  const Color metal[] = {rgb(0x160c28), rgb(0xff4867), rgb(0xffca70), rgb(0x38ecac),
                         rgb(0x121024), rgb(0x513dee), rgb(0xc3faff), rgb(0xff72a7), rgb(0x160c28)};
  const Color enamel[] = {rgb(0xff5250), rgb(0xff80b0), rgb(0xffb5ca), rgb(0xb393ff), rgb(0x77e7ff)};
  for (int j=0; j<n; ++j) for (int i=0; i<n; ++i) {
    float u = (i+0.5f)*2.3f/n-1.15f, v = (j+0.5f)*2.3f/n-1.04f;
    float x = u*0.91f-v*0.41f, y = (u*0.41f+v*0.91f)*1.15f;
    float d = shape(x,y,command);
    if (d > 0.24f) continue;
    float z = 0;
    while (d > 0 && z < 0.19f) {
      float step = std::max(0.002f, d*0.8f);
      z += step; x += step*0.41f; y -= step*1.05f;
      d = shape(x,y,command);
    }
    if (z >= 0.19f) continue;
    float nx = shape(x+0.002f,y,command)-d, ny = shape(x,y+0.002f,command)-d;
    float angle = std::atan2(ny,nx);
    float phase = 1.5f + angle/3.141593f + u*0.32f + z*0.6f;
    Color edge = ramp(metal, phase-std::floor(phase));
    Color face = ramp(enamel, 0.46f + v*0.6f + u*0.22f);
    Color col = mix(edge, face, std::clamp(-d*22.f, 0.f, 1.f));
    if (z > 0) col = mix(edge, rgb(0x100615), 0.24f+z*1.6f);
    if (std::abs(d+0.022f)<0.006f || std::abs(z-0.16f)<0.004f)
      col = mix(col, kText, 0.65f);
    pixel(b,i,j,col);
  }
  return b;
}
}  // namespace

void ornament(Canvas& c, float x, float y, float size, bool command) {
  static const Bitmap key = sculpture(true), spark = sculpture(false);
  c.image(command ? key : spark, {x-size/2,y-size/2,size,size});
}

void paint_art(Canvas& c, Rect r, Art art, float t, float strength) {
  // Sample soft spectral bands at low resolution. Keep the type and data area dark.
  static Bitmap b;
  int w = std::clamp(int(r.w/6), 64, 480), h = std::clamp(int(r.h/6), 48, 300);
  if (b.w != w || b.h != h) b = Bitmap{w,h,std::vector<uint8_t>(w*h*4)};
  const Color spectrum[] = {kBg, rgb(0x242628), rgb(0x4a731d), rgb(0xef474a), rgb(0xab83ff),
                            rgb(0xaaffff), rgb(0x887efa), rgb(0xff5158), rgb(0x386327), kBg};
  const float pulse = std::sin(t*1.35f);
  for (int j=0; j<h; ++j) {
    float y = (j+0.5f)*2/h-1;
    for (int i=0; i<w; ++i) {
      float x = (i+0.5f)*2/w-1;
      float a = std::abs(x), v = std::abs(y);
      Color col;
      if (art == Art::Halo) {
        float d = std::hypot(std::max(0.f,a-0.39f)*1.78f,y*1.27f);
        float width = 0.16f + 0.07f*std::sin(5*x+3*y+t) + 0.05f*pulse;
        col = ramp(spectrum, (d-0.91f+0.025f*pulse)/width);
      } else if (art == Art::Waves) {
        float wave = 0.06f*std::sin(y*10+t) + 0.038f*std::sin(y*19-t*1.4f);
        col = ramp(spectrum, (a+0.23f*x*y+wave-0.84f)/0.37f);
      } else {
        float d = std::hypot((a-1.05f)*2.8f, y-x*0.45f-0.35f*pulse);
        const Color bloom[] = {rgb(0x82deff),rgb(0xb578ff),rgb(0x553ada),rgb(0x332861),kBg};
        col = ramp(bloom,d);
      }
      float mask = std::clamp((0.91f-v)*9.f,0.f,1.f);
      pixel(b,i,j,mix(kBg,col,strength*mask));
    }
  }
  c.image(b,r);
}

}  // namespace mw

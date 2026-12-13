// SPDX-License-Identifier: MIT
// S541 round U: host renderer for the boot splash BACKGROUND ONLY.
//
// This is the reference renderer Filip asked for: the deep-space animation without the text
// plate, without "OM Lite", without "DON'T PANIC" and without the version line. The firmware
// sources are not copied: this file includes the REAL src/ui/splash_logic.h (starfield, nodes,
// shooting-star scheduler, ring rule, twinkle, fixed seed) and the REAL kSplash* colours from
// src/ui/theme.h, then mirrors src/ui/boot_splash.cpp's drawFrame/drawStars/drawShot/drawRings
// call for call, minus drawText and minus the plate dimming (so every star twinkles at full
// brightness, including those that would sit under the plate).
//
// The 320x240 RGB565 frame buffer is emulated with a tiny software rasterizer. Its circle,
// filled-circle and line geometry is transcribed from LovyanGFX 1.x LGFXBase.cpp (BSD licence),
// the library the device draws with, so those pixels match the panel's frame buffer rather than
// being an eyeballed approximation. Pixels are then expanded 565 -> 888 and written as binary
// PPM (P6); the shell script turns the frames into GIF/MP4/PNG with ffmpeg.
//
// Frame clock: begin()/reset() at t=0 draws frame 0, then every tick advances the logic with the
// splash's own 33 ms frame clock (`kFrameMs`) and draws one frame: now = frame * 33 ms. 360
// frames = 12.0 s at 30 fps. The shooting-star RNG seed is fixed so a re-render is identical;
// the star layout already uses kStarfieldSeed and is the same on every boot.
//
// Build (the script does this):
//   g++ -std=c++17 -O2 -I src tools/splash_render/splash_bg_render.cpp -o /tmp/splash_bg_render
// Run:
//   /tmp/splash_bg_render <frames-dir> [seed]

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "ui/splash_logic.h"
#include "ui/theme.h"

namespace {

using om::ui::splash::Node;
using om::ui::splash::Ring;
using om::ui::splash::Shot;
using om::ui::splash::Star;
using om::ui::splash::State;

constexpr int kW = om::ui::splash::kScreenW;   // 320
constexpr int kH = om::ui::splash::kScreenH;   // 240

// --------------------------------------------------------------------------------------------- canvas
// A 320x240 native-RGB565 frame buffer. The primitive geometry below mirrors LovyanGFX's
// LGFXBase.cpp (BSD) so the device and this renderer put ink on the same pixels.
class Canvas {
 public:
  Canvas() : px_(static_cast<size_t>(kW) * kH, 0) {}

  void fillScreen(uint16_t c) { std::fill(px_.begin(), px_.end(), c); }

  void drawPixel(int32_t x, int32_t y, uint16_t c) {
    if (x >= 0 && x < kW && y >= 0 && y < kH) px_[static_cast<size_t>(y) * kW + x] = c;
  }

  // LovyanGFX writeFastHLine: clip, then one pre-clipped span.
  void writeFastHLine(int32_t x, int32_t y, int32_t w, uint16_t c) {
    if (y < 0 || y >= kH) return;
    if (x < 0) {
      w += x;
      x = 0;
    }
    const int32_t cr = kW - x;
    if (w > cr) w = cr;
    if (w < 1) return;
    writeFillRectPreclipped(x, y, w, 1, c);
  }

  // LovyanGFX writeFastVLine.
  void writeFastVLine(int32_t x, int32_t y, int32_t h, uint16_t c) {
    if (x < 0 || x >= kW) return;
    if (y < 0) {
      h += y;
      y = 0;
    }
    const int32_t cb = kH - y;
    if (h > cb) h = cb;
    if (h < 1) return;
    writeFillRectPreclipped(x, y, 1, h, c);
  }

  void writeFillRectPreclipped(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) {
    int32_t x0 = x < 0 ? 0 : x;
    int32_t y0 = y < 0 ? 0 : y;
    int32_t x1 = x + w > kW ? kW : x + w;
    int32_t y1 = y + h > kH ? kH : y + h;
    for (int32_t yy = y0; yy < y1; ++yy) {
      uint16_t* row = px_.data() + static_cast<size_t>(yy) * kW;
      for (int32_t xx = x0; xx < x1; ++xx) row[xx] = c;
    }
  }

  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) {
    if (w < 0) {
      x += w;
      w = -w;
    }
    if (h < 0) {
      y += h;
      h = -h;
    }
    writeFillRectPreclipped(x, y, w, h, c);
  }

  // LovyanGFX LGFXBase::drawCircle (exact geometry).
  void drawCircle(int32_t x, int32_t y, int32_t r, uint16_t c) {
    if (r <= 0) {
      drawPixel(x, y, c);
      return;
    }
    int32_t f = 1 - r;
    int32_t ddF_y = -(r << 1);
    int32_t ddF_x = 1;
    int32_t i = 0;
    int32_t j = -1;
    do {
      while (f < 0) {
        ++i;
        f += (ddF_x += 2);
      }
      f += (ddF_y += 2);

      writeFastHLine(x - i, y + r, i - j, c);
      writeFastHLine(x - i, y - r, i - j, c);
      writeFastHLine(x + j + 1, y - r, i - j, c);
      writeFastHLine(x + j + 1, y + r, i - j, c);

      writeFastVLine(x + r, y + j + 1, i - j, c);
      writeFastVLine(x + r, y - i, i - j, c);
      writeFastVLine(x - r, y - i, i - j, c);
      writeFastVLine(x - r, y + j + 1, i - j, c);
      j = i;
    } while (i < --r);
  }

  // LovyanGFX LGFXBase::fillCircle.
  void fillCircle(int32_t x, int32_t y, int32_t r, uint16_t c) {
    writeFastHLine(x - r, y, (r << 1) + 1, c);
    fillCircleHelper(x, y, r, 3, 0, c);
  }

  // LovyanGFX LGFXBase::fillCircleHelper.
  void fillCircleHelper(int32_t x, int32_t y, int32_t r, uint_fast8_t corners, int32_t delta,
                        uint16_t c) {
    if (r <= 0) return;
    ++delta;
    int32_t f = 1 - r;
    int32_t ddF_y = -(r << 1);
    int32_t ddF_x = 1;
    int32_t i = 0;
    do {
      int32_t len = 0;
      while (f < 0) {
        f += (ddF_x += 2);
        ++len;
      }
      i += len;
      f += (ddF_y += 2);

      if (corners & 0x1) {
        if (len) writeFillRectPreclipped(x - r, y + i - len + 1, (r << 1) + delta, len, c);
        writeFastHLine(x - i, y + r, (i << 1) + delta, c);
      }
      if (corners & 0x2) {
        writeFastHLine(x - i, y - r, (i << 1) + delta, c);
        if (len) writeFillRectPreclipped(x - r, y - i, (r << 1) + delta, len, c);
      }
    } while (i < --r);
  }

  // LovyanGFX LGFXBase::drawLine (exact geometry, including the run-length spans).
  void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) {
    bool steep = std::abs(y1 - y0) > std::abs(x1 - x0);

    int32_t xstart = 0;
    int32_t ystart = 0;
    int32_t xend = kW - 1;
    int32_t yend = kH - 1;

    if (steep) {
      std::swap(xstart, ystart);
      std::swap(xend, yend);
      std::swap(x0, y0);
      std::swap(x1, y1);
    }
    if (x0 > x1) {
      std::swap(x0, x1);
      std::swap(y0, y1);
    }
    if (x0 > xend || x1 < xstart) return;
    xend = std::min(x1, xend);

    int32_t dy = std::abs(y1 - y0);
    int32_t ystep = (y1 > y0) ? 1 : -1;
    int32_t dx = x1 - x0;
    int32_t err = dx >> 1;

    while (x0 < xstart || y0 < ystart || y0 > yend) {
      err -= dy;
      if (err < 0) {
        err += dx;
        y0 += ystep;
      }
      if (++x0 > xend) return;
    }
    int32_t xs = x0;
    int32_t dlen = 0;
    if (ystep < 0) std::swap(ystart, yend);
    yend += ystep;

    if (steep) {
      do {
        ++dlen;
        if ((err -= dy) < 0) {
          writeFillRectPreclipped(y0, xs, 1, dlen, c);
          err += dx;
          xs = x0 + 1;
          dlen = 0;
          y0 += ystep;
          if (y0 == yend) break;
        }
      } while (++x0 <= xend);
      if (dlen) writeFillRectPreclipped(y0, xs, 1, dlen, c);
    } else {
      do {
        ++dlen;
        if ((err -= dy) < 0) {
          writeFillRectPreclipped(xs, y0, dlen, 1, c);
          err += dx;
          xs = x0 + 1;
          dlen = 0;
          y0 += ystep;
          if (y0 == yend) break;
        }
      } while (++x0 <= xend);
      if (dlen) writeFillRectPreclipped(xs, y0, dlen, 1, c);
    }
  }

  uint16_t at(int x, int y) const { return px_[static_cast<size_t>(y) * kW + x]; }

 private:
  std::vector<uint16_t> px_;
};

// --------------------------------------------------------------------------------------------- drawing
int16_t iabs16(int16_t v) { return v < 0 ? static_cast<int16_t>(-v) : v; }

// boot_splash.cpp drawFrame: fillScreen + drawStars + shots + rings. The text plate and drawText
// are deliberately absent, and no star is ever "under the plate", so brightness is the raw
// twinkle everywhere and bg is always kSplashSky.
void drawBackground(Canvas& d, const State& s, uint32_t now) {
  d.fillScreen(om::ui::kSplashSky);

  for (int i = 0; i < om::ui::splash::kStarCount; ++i) {
    const Star& st = s.sky.stars[i];
    const uint8_t bright = om::ui::splash::starBrightness(st, now);
    const uint16_t ink = om::ui::splash::blend565(om::ui::kSplashSky, om::ui::kSplashStar, bright);
    if (st.bright >= 2) {
      d.fillRect(st.x, st.y, 2, 2, ink);
    } else {
      d.drawPixel(st.x, st.y, ink);
    }
    // The nine nodes get one faint cyan halo; the mesh is in the sky, not drawn over it.
    if (st.node < om::ui::splash::kNodeCount) {
      const uint16_t halo =
          om::ui::splash::blend565(om::ui::kSplashSky, om::ui::kSplashTrail, 38);
      d.drawCircle(st.x, st.y, 3, halo);
    }
  }

  // drawShot, call for call.
  for (int i = 0; i < om::ui::splash::kMaxShots; ++i) {
    const Shot& t = s.shots[i];
    if (!t.active) continue;
    if (static_cast<int32_t>(now - t.startMs) < 0) continue;

    // Boundary points of the eight tail segments: p[0] is the oldest/faintest, p[8] the head.
    Node p[om::ui::splash::kTrailSegs + 1];
    for (int k = 0; k <= om::ui::splash::kTrailSegs; ++k) {
      const uint32_t behind = static_cast<uint32_t>(om::ui::splash::kTrailLenPx) *
                              static_cast<uint32_t>(om::ui::splash::kTrailSegs - k) /
                              om::ui::splash::kTrailSegs;
      const uint32_t at = now - behind * 1000u / om::ui::splash::kShotSpeedPxS;
      p[k] = om::ui::splash::shotPoint(t, at);
    }

    for (int seg = 0; seg < om::ui::splash::kTrailSegs; ++seg) {
      // Before the launch has travelled a segment's distance its two ends are still the from
      // node; drawing those zero-length segments would stack eight colours into one bright blob.
      if (p[seg].x == p[seg + 1].x && p[seg].y == p[seg + 1].y) continue;
      const uint16_t col = om::ui::splash::blend565(
          om::ui::kSplashSky, om::ui::kSplashTrail, om::ui::splash::trailAlpha(seg));
      const int16_t dx = static_cast<int16_t>(p[seg + 1].x - p[seg].x);
      const int16_t dy = static_cast<int16_t>(p[seg + 1].y - p[seg].y);
      d.drawLine(p[seg].x, p[seg].y, p[seg + 1].x, p[seg + 1].y, col);
      // Thicker toward the head: extra parallel 1 px lines, exactly as boot_splash.cpp.
      const int ex = iabs16(dx) >= iabs16(dy) ? 0 : 1;
      const int ey = ex == 0 ? 1 : 0;
      const uint8_t extra = om::ui::splash::trailExtraLines(seg);
      for (uint8_t e = 1; e <= extra; ++e) {
        d.drawLine(static_cast<int16_t>(p[seg].x + ex * e),
                   static_cast<int16_t>(p[seg].y + ey * e),
                   static_cast<int16_t>(p[seg + 1].x + ex * e),
                   static_cast<int16_t>(p[seg + 1].y + ey * e), col);
      }
    }

    const Node head = om::ui::splash::shotPoint(t, now);
    d.fillCircle(head.x, head.y, om::ui::splash::kHeadGlowR, om::ui::kSplashTrail);
    d.fillCircle(head.x, head.y, om::ui::splash::kHeadCoreR, om::ui::kSplashStar);
  }

  // drawRings, call for call.
  for (int i = 0; i < om::ui::splash::kMaxRings; ++i) {
    const Ring& r = s.rings[i];
    if (!om::ui::splash::ringActive(r, now)) continue;
    const uint8_t a = om::ui::splash::ringOpacity(r, now);
    const uint16_t ink = om::ui::splash::blend565(om::ui::kSplashSky, om::ui::kSplashRing, a);
    const int16_t radius = om::ui::splash::ringRadius(r, now);
    const Node& n = om::ui::splash::kNodes[r.node];
    d.drawCircle(n.x, n.y, radius, ink);
    if (radius > 4) d.drawCircle(n.x, n.y, static_cast<int16_t>(radius - 1), ink);  // ~2 px ring
  }
}

// --------------------------------------------------------------------------------------------- output
// Standard RGB565 -> RGB888 bit replication (5 -> 8 and 6 -> 8 bits).
inline uint8_t expand5(uint16_t v) { return static_cast<uint8_t>((v << 3) | (v >> 2)); }
inline uint8_t expand6(uint16_t v) { return static_cast<uint8_t>((v << 2) | (v >> 4)); }

void writePpm(const Canvas& c, const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (f == nullptr) {
    std::fprintf(stderr, "cannot write %s\n", path.c_str());
    std::exit(2);
  }
  std::fprintf(f, "P6\n%d %d\n255\n", kW, kH);
  std::vector<uint8_t> row(static_cast<size_t>(kW) * 3);
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      const uint16_t v = c.at(x, y);
      row[static_cast<size_t>(x) * 3 + 0] = expand5(static_cast<uint16_t>((v >> 11) & 0x1F));
      row[static_cast<size_t>(x) * 3 + 1] = expand6(static_cast<uint16_t>((v >> 5) & 0x3F));
      row[static_cast<size_t>(x) * 3 + 2] = expand5(static_cast<uint16_t>(v & 0x1F));
    }
    if (std::fwrite(row.data(), 1, row.size(), f) != row.size()) {
      std::fprintf(stderr, "short write %s\n", path.c_str());
      std::fclose(f);
      std::exit(2);
    }
  }
  if (std::fclose(f) != 0) {
    std::fprintf(stderr, "close failed %s\n", path.c_str());
    std::exit(2);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const std::string outDir = argc > 1 ? argv[1] : ".";
  // A fixed seed makes the reference reproducible. The star layout never uses it (kStarfieldSeed
  // does), so only the shooting-star directions/timings depend on it.
  const uint32_t seed = argc > 2 ? static_cast<uint32_t>(std::strtoul(argv[2], nullptr, 0))
                                 : om::ui::splash::kStarfieldSeed;

  std::error_code ec;
  std::filesystem::create_directories(outDir, ec);
  if (ec) {
    std::fprintf(stderr, "cannot create %s: %s\n", outDir.c_str(), ec.message().c_str());
    return 2;
  }

  // begin(): reset() at t=0, then the first frame immediately.
  State s;
  om::ui::splash::reset(s, seed, 0);

  constexpr int kFrames = 360;  // 12 s at the splash's 33 ms frame clock (~30 fps)
  char name[4096];
  for (int frame = 0; frame < kFrames; ++frame) {
    const uint32_t now = static_cast<uint32_t>(frame) * om::ui::splash::kFrameMs;
    if (frame != 0) om::ui::splash::advance(s, now);  // tick() before drawFrame()
    Canvas canvas;
    drawBackground(canvas, s, now);
    std::snprintf(name, sizeof(name), "%s/frame_%04d.ppm", outDir.c_str(), frame);
    writePpm(canvas, name);
  }

  std::printf("rendered %d frames (320x240 RGB565 -> RGB888 PPM), seed=0x%08X, arrivals=%u\n",
              kFrames, static_cast<unsigned>(seed), static_cast<unsigned>(s.arrivals));
  return 0;
}

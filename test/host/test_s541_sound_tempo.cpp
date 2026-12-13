// S541 (Filip, 2026-12-13): the melodies were "squished"; he listened to 1.0 / 1.4 / 1.7 and picked
// 1.7 "for now", and "they start too early, like there would need to be a short silence before the
// sound starts". Every sound is rendered here exactly as the player renders it:
//  - the first leadInMs() are exact silence (sample value 0), then the sound starts;
//  - Duo/Trio/Multi last round(design * melodyTempo()) + lead-in (1.4 since Filip's second pick), notes spread by the same factor;
//  - Solo and the battery Alert keep their design timing, only the lead-in is added;
//  - EVERY played sound fits the player's buffer (kMaxMs): renderPlayed() returns 0 for a longer
//    phrase, i.e. silence, which would hit the battery warning first (1350 ms designed).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sound_synth.h"

using namespace om::sound;

static int g_fail = 0;
#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);            \
      ++g_fail;                                                              \
    }                                                                        \
  } while (0)

static int samples(int ms) { return (int)(((uint64_t)kRate * (uint64_t)ms) / 1000u); }

int main() {
  CHECK(leadInMs() > 0 && leadInMs() <= 120);
  CHECK(std::fabs(melodyTempo() - 1.4f) < 1e-6f);   // Filip: 1.7 on the L2, then 1.4
  const double tempo = melodyTempo();
  std::vector<int16_t> buf((size_t)kMaxSamples);
  int checked = 0;
  for (int i = 0; i < soundCount(); ++i) {
    const uint8_t id = (uint8_t)i;
    if (!soundIsCurrent(id)) continue;
    ++checked;
    const Shape shape = soundShape(id);
    const bool melody = shape == Shape::Duo || shape == Shape::Trio || shape == Shape::Multi;
    const int design = soundMs(id);
    const int played = playedMs(id);
    const int want = (melody ? (int)std::lround(design * tempo) : design) + leadInMs();
    if (played != want) std::printf("  sound %d (%s): played %d ms, want %d\n", i, soundName(id), played, want);
    CHECK(played == want);
    CHECK(played <= kMaxMs);
    // Every note: start = design start * tempo + lead-in, so the first one is the lead-in itself.
    for (int n = 0; n < soundNoteCount(id); ++n) {
      NoteInfo note{};
      CHECK(soundNote(id, n, &note));
      const int start = playedNoteStartMs(id, n);
      CHECK(start == (melody ? (int)std::lround(note.atMs * tempo) : (int)note.atMs) + leadInMs());
    }
    CHECK(playedNoteStartMs(id, soundNoteCount(id)) == -1);
    // The render: full length, silent lead-in, sound after it.
    RenderInfo info{};
    const int got = renderPlayed(id, buf.data(), kMaxSamples, &info);
    if (got != samples(played)) std::printf("  sound %d (%s): rendered %d samples, want %d\n", i, soundName(id), got, samples(played));
    CHECK(got == samples(played));
    bool silent = true;
    for (int s = 0; s < samples(leadInMs()) && s < got; ++s) {
      if (buf[(size_t)s] != 0) silent = false;
    }
    if (!silent) std::printf("  sound %d (%s): the lead-in is not silent\n", i, soundName(id));
    CHECK(silent);
    int loud = 0;
    for (int s = samples(leadInMs()); s < got; ++s) {
      const int v = buf[(size_t)s] < 0 ? -buf[(size_t)s] : buf[(size_t)s];
      if (v > loud) loud = v;
    }
    CHECK(loud > 1000);   // something audible follows the silence
  }
  CHECK(checked == 41);
  // The player calls renderPlayed (never the designed renderSound).
  {
    FILE* f = std::fopen("../../src/audio.cpp", "r");
    CHECK(f != nullptr);
    std::string src;
    if (f) { char b[4096]; size_t k; while ((k = std::fread(b, 1, sizeof b, f)) > 0) src.append(b, k); std::fclose(f); }
    CHECK(src.find("sound::renderPlayed(req.sound") != std::string::npos);
    CHECK(src.find("sound::renderSound(") == std::string::npos);
  }
  CHECK(playedMs(250) == 0);
  CHECK(playedNoteStartMs(250, 0) == -1);
  if (g_fail) {
    std::printf("s541 sound tempo: %d check(s) failed\n", g_fail);
    return 1;
  }
  std::printf("S541 sound tempo + lead-in: all checks passed (%d sounds)\n", checked);
  return 0;
}

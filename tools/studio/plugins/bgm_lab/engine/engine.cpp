// The Sonus score player as a plain WebAssembly module for the BGM lab page (page/app.js).
#include <cstdlib>
#include <cstring>

#include "snd/id.h"
#include "snd/music/score.h"

#define EXPORT(name) extern "C" __attribute__((export_name(#name)))

namespace {
constexpr unsigned kSongs = 24;
const snd_score* gSongs[kSongs];
void* gSongMemory[kSongs];
void* gPlayerMemory;
snd_score_player* gPlayer;
snd_score_instrument gInstruments[SND_SCORE_MAX_INSTRUMENTS];
unsigned gInstrumentCount;
snd_score_slot gAudition;
float gOut[2][4096];

int IndexOf(const snd_score* s) {
  for (unsigned i = 0; i < kSongs; ++i) {
    if (gSongs[i] == s && s != nullptr) return static_cast<int>(i);
  }
  return -1;
}
}  // namespace

EXPORT(mem) void* mem(unsigned n) { return std::malloc(n); }
EXPORT(release) void release(void* p) { std::free(p); }

EXPORT(instruments) int instruments(const void* data, unsigned bytes) {
  if (bytes % sizeof(snd_score_instrument) != 0u || bytes > sizeof gInstruments) return 1;
  std::memcpy(gInstruments, data, bytes);
  gInstrumentCount = bytes / static_cast<unsigned>(sizeof(snd_score_instrument));
  return 0;
}
EXPORT(song) int song(unsigned i, const void* data, unsigned n) {
  if (i >= kSongs) return 1;
  const size_t bytes = snd_score_bytes(data, n), scratch = snd_score_scratch_bytes();
  gSongMemory[i] = std::malloc(bytes + 1u);
  void* s = std::malloc(scratch);
  const int r = snd_score_load(data, n, gSongMemory[i], bytes, s, scratch, &gSongs[i]);
  std::free(s);
  return r;
}
// Starts song i with the parts of `mask`.
EXPORT(start) int start(unsigned i, unsigned mask, unsigned rate) {
  std::free(gPlayerMemory);
  gPlayer = nullptr;
  gAudition = 0;
  snd_score_player_desc d{};
  d.sample_rate = rate;
  d.max_voices = 64;
  d.max_slots = 32;
  d.instrument_count = gInstrumentCount;
  d.instruments = gInstruments;
  const size_t n = snd_score_player_bytes(&d);
  gPlayerMemory = std::malloc(n);
  if (const int r = snd_score_player_init(gPlayerMemory, n, &d, gSongs[i], &gPlayer)) return r;
  snd_score_part_info p;
  for (unsigned k = 0; snd_score_get_part(gSongs[i], k, &p) == SND_OK; ++k) {
    if ((mask >> k & 1u) == 0u) snd_score_player_remove_part(gPlayer, snd_score_player_find_part(gPlayer, p.id), SND_SCORE_NOW, 1, 0.0f);
  }
  return 0;
}
EXPORT(change) int change(unsigned to, int bridge, unsigned timing, unsigned entry, unsigned follow, float fade) {
  snd_score_transition t{};
  t.bridge = bridge < 0 ? nullptr : gSongs[bridge];
  t.timing = timing;
  t.count = 1;
  t.fade_out_beats = fade;
  t.follow_tempo = follow;
  t.entry_tick = entry;
  t.change_room = 1;
  return snd_score_player_change_song(gPlayer, gSongs[to], &t);
}
EXPORT(now) int now() { return IndexOf(snd_score_player_get_song(gPlayer)); }

// Parts of the running song, by index.
EXPORT(playing) unsigned playing(unsigned song, unsigned part) {
  snd_score_part_info p;
  if (snd_score_get_part(gSongs[song], part, &p) != SND_OK) return 0;
  return snd_score_player_get_slot_state(gPlayer, snd_score_player_find_part(gPlayer, p.id)) == SND_SCORE_SLOT_PLAYING;
}
EXPORT(part) int part(unsigned song, unsigned index, int on, unsigned timing) {
  if (on != 0) return snd_score_player_add_part(gPlayer, gSongs[song], index, 1.0f, timing, 1, 0.0f, nullptr);
  snd_score_part_info p;
  if (snd_score_get_part(gSongs[song], index, &p) != SND_OK) return 1;
  return snd_score_player_remove_part(gPlayer, snd_score_player_find_part(gPlayer, p.id), timing, 1, 0.0f);
}
// `tone`: the 18 numbers of snd_score_tone; name: UTF-8 with its zero.
EXPORT(tone) int tone(const char* name, const snd_score_tone* t) {
  static_assert(sizeof(snd_score_tone) == 18u * sizeof(float));
  return snd_score_player_set_tone(gPlayer, snd_hash_id(name), t);
}
// A phrase over whatever plays, to try a sound out.
EXPORT(audition) int audition(int song) {
  if (gAudition != 0u) snd_score_player_remove_part(gPlayer, gAudition, SND_SCORE_NOW, 1, 0.0f);
  gAudition = 0;
  return song < 0 ? 0 : snd_score_player_add_part(gPlayer, gSongs[song], 0, 1.0f, SND_SCORE_BEAT, 1, 0.0f, &gAudition);
}
EXPORT(room) int room(unsigned r) {
  snd_score_acoustics a;
  snd_score_room_preset(r, &a);
  return snd_score_player_set_acoustics(gPlayer, &a);
}
EXPORT(speed) int speed(float s) { return snd_score_player_set_tempo_scale(gPlayer, s); }
EXPORT(render) float* render(unsigned n) {
  snd_score_player_render(gPlayer, gOut[0], gOut[1], n);
  return gOut[0];
}
EXPORT(tick) unsigned tick() {
  snd_score_position p{};
  snd_score_player_get_position(gPlayer, &p);
  return p.song_tick;
}

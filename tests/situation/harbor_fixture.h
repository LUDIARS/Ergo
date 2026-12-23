#pragma once

// A small fictional situation set ("the harbor") shared by the ergo_situation tests.
//   layers  place < weather < event
//   place   harbor-day (5 <= hour < 19), harbor-night (else)      both priority 10
//   weather rain (priority 5), fog (priority 3)
//   event   ferry-arrival (enter hold 2)

#include "ergo/situation/load.h"

#include <string>
#include <vector>

namespace harbor {

inline const char* set_json() {
    return R"JSON({
      "schema": "ergo-situation-set-v1", "unit": "tick",
      "layers": [{"id": "place", "title": "Place"}, {"id": "weather", "title": "Weather"},
                 {"id": "event", "title": "Event"}],
      "enter_hold": 0, "exit_hold": 1,
      "transition": {"in_ms": 400, "out_ms": 400}
    })JSON";
}

inline const char* keys_json() {
    return R"JSON({
      "schema": "ergo-situation-keys-v1",
      "keys": [
        {"key": "look.exposure", "channel": "look", "type": "number", "min": -4, "max": 4,
         "default": 0, "blend": "linear", "apply": "frame", "title": "Exposure"},
        {"key": "look.lut", "channel": "look", "type": "string", "default": "",
         "blend": "step", "apply": "swap", "title": "LUT"},
        {"key": "sound.bus.ambience.gain_db", "channel": "sound", "type": "number", "min": -60, "max": 6,
         "default": 0, "blend": "linear", "apply": "frame", "title": "Ambience gain"},
        {"key": "fx.rain", "channel": "look", "type": "bool", "default": false,
         "blend": "step", "apply": "frame", "title": "Rain"}
      ]
    })JSON";
}

inline const char* facts_json() {
    return R"JSON({
      "schema": "ergo-situation-facts-v1",
      "facts": [
        {"fact": "area.name", "type": "string", "title": "Area", "source": "host"},
        {"fact": "clock.hour", "type": "number", "title": "Hour", "source": "blackboard", "ref": "clock.hour"},
        {"fact": "weather.kind", "type": "string", "title": "Weather", "source": "host"},
        {"fact": "event.ferry", "type": "bool", "title": "Ferry is arriving", "source": "host"}
      ]
    })JSON";
}

inline const char* day_json() {
    return R"JSON({
      "schema": "ergo-situation-v1", "id": "harbor-day", "title": "Harbor by day",
      "layer": "place", "priority": 10,
      "when": {"all": [{"fact": "area.name", "op": "eq", "value": "harbor"},
                       {"fact": "clock.hour", "op": "in", "value": {"from": 5, "to": 19}}]},
      "channels": {"look": {"values": {"look.exposure": 0.2, "look.lut": "day_warm"}}}
    })JSON";
}

inline const char* night_json() {
    return R"JSON({
      "schema": "ergo-situation-v1", "id": "harbor-night", "title": "Harbor at night",
      "layer": "place", "priority": 10,
      "describe": {"summary": "Night at the harbor, one person, quiet", "tags": ["outdoor", "harbor", "night"]},
      "when": {"all": [{"fact": "area.name", "op": "eq", "value": "harbor"},
                       {"any": [{"fact": "clock.hour", "op": "ge", "value": 19},
                                {"fact": "clock.hour", "op": "lt", "value": 5}]}]},
      "enter": {"hold": 0}, "exit": {"hold": 1},
      "transition": {"in_ms": 800, "out_ms": 600},
      "needs": [{"id": "amb", "asset": "asset:harbor-night/ambience", "kind": "sound.ambience"}],
      "channels": {
        "look":  {"values": {"look.exposure": -0.6, "look.lut": "night_teal"}},
        "sound": {"values": {"sound.bus.ambience.gain_db": -3}}
      },
      "x_note": "kept verbatim"
    })JSON";
}

inline const char* rain_json() {
    return R"JSON({
      "schema": "ergo-situation-v1", "id": "rain", "title": "Rain", "layer": "weather", "priority": 5,
      "when": {"fact": "weather.kind", "op": "eq", "value": "rain"},
      "channels": {"look": {"values": {"look.exposure": -0.2, "fx.rain": true}}}
    })JSON";
}

inline const char* fog_json() {
    return R"JSON({
      "schema": "ergo-situation-v1", "id": "fog", "title": "Fog", "layer": "weather", "priority": 3,
      "when": {"fact": "weather.kind", "op": "eq", "value": "fog"},
      "channels": {"look": {"values": {"look.exposure": -0.1}}}
    })JSON";
}

inline const char* ferry_json() {
    return R"JSON({
      "schema": "ergo-situation-v1", "id": "ferry-arrival", "title": "The ferry arrives",
      "layer": "event", "priority": 1,
      "when": {"fact": "event.ferry", "op": "eq", "value": true},
      "enter": {"hold": 2},
      "channels": {"sound": {"values": {"sound.bus.ambience.gain_db": 2}}}
    })JSON";
}

inline const char* lock_json() {
    return R"JSON({
      "schema": "ergo-situation-assets-lock-v1",
      "entries": [
        {"asset": "asset:harbor-night/ambience", "kind": "sound.ambience", "state": "resolved",
         "file": "audio/harbor_night_loop.bin", "tags": ["harbor", "night"], "by": "human"},
        {"asset": "asset:harbor-night/music", "kind": "sound.music", "state": "resolved",
         "name": "state:harbor_calm", "by": "human"},
        {"asset": "asset:harbor-night/look", "kind": "look.preset", "state": "missing"}
      ]
    })JSON";
}

inline std::vector<ergo::situation::MemoryFile> files() {
    return {
        {"set.json", set_json()},
        {"keys.json", keys_json()},
        {"facts.json", facts_json()},
        {"assets.lock.json", lock_json()},
        {"situations/harbor-day.situation.json", day_json()},
        {"situations/harbor-night.situation.json", night_json()},
        {"situations/rain.situation.json", rain_json()},
        {"situations/fog.situation.json", fog_json()},
        {"situations/ferry-arrival.situation.json", ferry_json()},
    };
}

inline ergo::situation::LoadResult load() { return ergo::situation::load_set_from_memory(files()); }

/// Replace (or add) one file of a file list.
inline void put(std::vector<ergo::situation::MemoryFile>& list, const std::string& path, const std::string& text) {
    for (ergo::situation::MemoryFile& file : list) {
        if (file.path == path) {
            file.text = text;
            return;
        }
    }
    list.push_back({path, text});
}

/// The facts of "at the harbor, at `hour`".
inline ergo::situation::Facts facts_at(double hour) {
    ergo::situation::Facts facts;
    facts.set("area.name", ergo::situation::Value::text("harbor"));
    facts.set("clock.hour", ergo::situation::Value::number(hour));
    return facts;
}

/// True when the findings hold `code` (optionally for one situation).
inline bool has_code(const std::vector<ergo::situation::Finding>& findings, const std::string& code,
                     const std::string& situation = std::string()) {
    for (const ergo::situation::Finding& finding : findings) {
        if (finding.code == code && (situation.empty() || finding.situation == situation)) return true;
    }
    return false;
}

} // namespace harbor

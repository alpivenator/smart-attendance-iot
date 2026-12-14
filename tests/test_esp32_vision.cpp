#include <cassert>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "vision_core.h"

using vision::Config;
using vision::Core;
using vision::Orientation;

struct Scene {
  uint8_t image[vision::kPixels] = {};
  uint32_t now = 0;

  void empty(Core &core, uint8_t level = 20) {
    std::memset(image, level, sizeof(image));
    now += 100;
    core.process(image, now);
  }

  void object(Core &core, int x, int y, int width = 8, int height = 10) {
    std::memset(image, 20, sizeof(image));
    for (int row = y; row < y + height; ++row)
      for (int col = x; col < x + width; ++col)
        image[row * vision::kWidth + col] = 180;
    now += 100;
    core.process(image, now);
  }

  void two(Core &core, int x, int y1, int y2) {
    std::memset(image, 20, sizeof(image));
    for (int y : {y1, y2})
      for (int row = y; row < y + 8; ++row)
        for (int col = x; col < x + 8; ++col)
          image[row * vision::kWidth + col] = 180;
    now += 100;
    core.process(image, now);
  }
};

void calibrate(Core &core, Scene &scene) {
  for (int i = 0; i < core.config().calibration_frames; ++i) scene.empty(core);
  assert(core.calibrated());
  assert(core.entries() == 0 && core.exits() == 0);
}

int main() {
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int i = 0; i < 5; ++i) scene.empty(core);
    assert(core.active_tracks() == 0 && core.foreground_pixels() == 0);
    for (int x : {10, 18, 26, 34, 42, 50, 58}) scene.object(core, x, 20);
    assert(core.entries() == 1 && core.exits() == 0 && core.occupancy() == 1);
    for (int i = 0; i < 6; ++i) scene.object(core, 58, 20);
    assert(core.entries() == 1);
    for (int x : {50, 42, 34, 26, 18, 10}) scene.object(core, x, 20);
    assert(core.entries() == 1 && core.exits() == 1 && core.occupancy() == 0);
    assert(core.event_count() == 2);
    assert(core.events()[core.event_start()].id != core.events()[(core.event_start() + 1) % vision::kMaxEvents].id);
    assert(core.apply_verification(1, vision::VerificationStatus::Person, 0.8f));
    assert(!core.apply_verification(1, vision::VerificationStatus::Person, 0.8f));
    assert(core.apply_verification(2, vision::VerificationStatus::NonPerson, 0.2f));
    assert(core.confirmed_person_entries() == 1 && core.confirmed_person_exits() == 0);
    assert(core.rejected_crossings() == 1 && core.verified_occupancy() == 1);
    core.reset_counts();
    assert(core.entries() == 0 && core.exits() == 0 && core.event_count() == 0);
    assert(core.confirmed_person_entries() == 0 && core.rejected_crossings() == 0);
    assert(core.next_event_id() == 3);
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int x : {10, 18, 26, 33, 26, 18, 10}) scene.object(core, x, 20);
    assert(core.entries() == 0 && core.exits() == 0);
    for (int i = 0; i < 12; ++i) scene.empty(core);
    assert(core.active_tracks() == 0);
    scene.object(core, 36, 20);
    scene.object(core, 50, 20);
    assert(core.entries() == 0);  // A new track in the transition area has no origin.
  }
  {
    Core core;
    Scene scene;
    Config config = core.config();
    config.orientation = Orientation::RightToLeft;
    assert(core.set_config(config));
    calibrate(core, scene);
    for (int x : {60, 52, 44, 36, 28, 20, 12}) scene.object(core, x, 20);
    assert(core.entries() == 1);
  }
  {
    Core core;
    Scene scene;
    Config config = core.config();
    config.orientation = Orientation::TopToBottom;
    assert(core.set_config(config));
    calibrate(core, scene);
    for (int y : {5, 11, 17, 23, 29, 35, 41}) scene.object(core, 20, y);
    assert(core.entries() == 1);
  }
  {
    Core core;
    Scene scene;
    Config config = core.config();
    config.orientation = Orientation::BottomToTop;
    assert(core.set_config(config));
    calibrate(core, scene);
    for (int y : {45, 39, 33, 27, 21, 15, 9}) scene.object(core, 20, y);
    assert(core.entries() == 1);
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int x : {10, 18, 26}) scene.object(core, x, 20);
    scene.empty(core);
    scene.empty(core);
    for (int x : {34, 42, 50, 58}) scene.object(core, x, 20);
    assert(core.entries() == 1);
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int x : {10, 18, 26, 34, 42, 50, 58}) scene.two(core, x, 8, 35);
    assert(core.entries() == 2);
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int i = 0; i < 5; ++i) scene.empty(core, 105);
    assert(core.entries() == 0 && core.illumination_changes() > 0);
    core.calibrate();
    assert(!core.calibrated());
    calibrate(core, scene);
  }
  {
    Core core;
    Config invalid = core.config();
    invalid.boundary_inside = invalid.boundary_outside;
    assert(!core.set_config(invalid));
    assert(core.config().boundary_inside == 0.6f);
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int i = 0; i < 18; ++i) {
      for (int x : {10, 18, 26, 34, 42, 50, 58}) scene.object(core, x, 20);
      for (int x : {50, 42, 34, 26, 18, 10}) scene.object(core, x, 20);
    }
    assert(core.entries() == 18 && core.exits() == 18);
    assert(core.event_count() == vision::kMaxEvents);
    assert(core.events()[core.event_start()].id == 5);
    assert(core.next_event_id() == 37);
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    scene.object(core, 60, 20);
    for (int x : {52, 44, 36, 28, 20, 12}) scene.object(core, x, 20);
    assert(core.exits() == 1 && core.occupancy() == -1 && !core.consistent());
  }
  {
    Core core;
    Scene scene;
    calibrate(core, scene);
    for (int i = 0; i < 30; ++i) scene.object(core, 12, 20);
    assert(core.foreground_pixels() > 0);
    for (int i = 0; i < 150; ++i) scene.object(core, 12, 20);
    assert(core.foreground_pixels() == 0);
    assert(core.entries() == 0 && core.exits() == 0);
  }
  {
    // Pending verification lifecycle, track classification, and temporal multi-vote confirmation.
    Core core;
    Config cfg = core.config();
    cfg.min_positive_votes = 2;
    cfg.pending_timeout_ms = 500;
    assert(core.set_config(cfg));

    // Invalid threshold ordering rejected.
    Config bad = cfg;
    bad.non_person_threshold = 0.70f;
    bad.person_threshold = 0.65f;
    assert(!core.set_config(bad));

    Scene scene;
    calibrate(core, scene);
    scene.object(core, 10, 20);
    scene.object(core, 22, 20);
    scene.object(core, 36, 20);  // Entering
    uint32_t tid = 0;
    for (int i = 0; i < vision::kMaxTracks; ++i)
      if (core.tracks()[i].active) tid = core.tracks()[i].id;
    assert(tid > 0);

    // First positive pre-check vote -> PERSON_CANDIDATE (needs 2 votes).
    assert(core.apply_track_classification(tid, 0.80f, 0.20f, scene.now));
    assert(!core.apply_track_classification(tid + 999, 0.90f, 0.10f, scene.now));  // Stale/unknown track rejected.
    for (int i = 0; i < vision::kMaxTracks; ++i)
      if (core.tracks()[i].active && core.tracks()[i].id == tid)
        assert(core.tracks()[i].classification == vision::ClassificationState::PersonCandidate);

    // Complete crossing -> raw entry emitted, marked pending.
    scene.object(core, 52, 20);
    assert(core.entries() == 1);
    assert(core.confirmed_person_entries() == 0);
    assert(core.mark_event_pending(1, scene.now));
    assert(core.pending_verifications() == 1);

    // Second positive crossing vote confirms PERSON_VERIFIED.
    assert(core.apply_track_classification(tid, 0.76f, 0.24f, scene.now + 100));
    float combined = -1.0f;
    auto decision = core.decide_crossing_verification(tid, 0.76f, scene.now + 100, &combined);
    assert(decision == vision::VerificationStatus::Person);
    assert(combined > 0.75f && combined < 0.81f);
    assert(core.apply_verification(1, decision, combined));
    assert(core.pending_verifications() == 0);
    assert(core.confirmed_person_entries() == 1);
    assert(core.verified_occupancy() == 1);
    // Double verification must be rejected so counter modifies exactly once.
    assert(!core.apply_verification(1, vision::VerificationStatus::Person, 0.90f));
    assert(core.confirmed_person_entries() == 1);

    // Trigger an exit, mark pending, and let it expire without inference arriving.
    scene.object(core, 36, 20);
    scene.object(core, 22, 20);
    assert(core.exits() == 1);
    assert(core.mark_event_pending(2, scene.now));
    assert(core.pending_verifications() == 1);
    for (int i = 0; i < 8; ++i) scene.empty(core);  // +800 ms > 500 ms pending_timeout_ms
    assert(core.pending_verifications() == 0);
    assert(core.expired_verifications() == 1);
    assert(core.confirmed_person_exits() == 0);
    assert(core.verified_occupancy() == 1);
    // Late result after expiration must be ignored.
    assert(!core.apply_verification(2, vision::VerificationStatus::Person, 0.95f));
    assert(core.confirmed_person_exits() == 0);
  }
}

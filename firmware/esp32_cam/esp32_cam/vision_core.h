#pragma once

#include <cstddef>
#include <cstdint>

namespace vision {

constexpr int kWidth = 80;
constexpr int kHeight = 60;
constexpr int kPixels = kWidth * kHeight;
constexpr int kMaxBlobs = 12;
constexpr int kMaxTracks = 12;
constexpr int kMaxEvents = 32;

enum class Orientation : uint8_t { LeftToRight, RightToLeft, TopToBottom, BottomToTop };
enum class TrackState : uint8_t { Unknown, Outside, Entering, Inside, Exiting };
enum class EventType : uint8_t { Entry, Exit };
enum class ClassificationState : uint8_t {
  Unverified,
  PersonCandidate,
  PersonVerified,
  NonPerson,
  Uncertain
};
enum class VerificationStatus : uint8_t {
  Unverified,
  PendingVerification,
  Person,
  NonPerson,
  Uncertain,
  VerificationExpired
};

struct Config {
  Orientation orientation = Orientation::LeftToRight;
  float boundary_outside = 0.40f;
  float boundary_inside = 0.60f;
  float roi_left = 0.0f;
  float roi_top = 0.0f;
  float roi_right = 1.0f;
  float roi_bottom = 1.0f;
  uint8_t pixel_threshold = 28;
  uint16_t min_blob_area = 12;
  uint8_t calibration_frames = 20;
  uint16_t max_track_distance_px = 22;
  uint32_t track_timeout_ms = 900;
  int32_t initial_occupancy = 0;
  bool verification_enabled = true;
  float person_threshold = 0.65f;
  float non_person_threshold = 0.45f;
  uint32_t inference_interval_ms = 900;
  uint32_t verification_validity_ms = 3500;
  uint32_t pending_timeout_ms = 4000;
  uint8_t min_positive_votes = 1;
  float roi_padding = 1.35f;
};

struct Blob {
  uint16_t x = 0, y = 0, width = 0, height = 0;
  uint16_t area = 0;
  float cx = 0, cy = 0;
};

struct Track {
  uint32_t id = 0;
  Blob box;
  float previous_x = 0, previous_y = 0;
  float velocity_x = 0, velocity_y = 0;  // Normalized image units per second.
  uint32_t first_seen_ms = 0, last_seen_ms = 0;
  TrackState state = TrackState::Unknown;
  ClassificationState classification = ClassificationState::Unverified;
  float person_score = -1.0f;
  float non_person_score = -1.0f;
  float score_sum = 0.0f;
  uint32_t last_inference_ms = 0;
  uint32_t last_enqueued_ms = 0;
  uint16_t inference_attempts = 0;
  uint16_t positive_votes = 0;
  uint16_t negative_votes = 0;
  bool matched = false;
  bool active = false;
};

struct Event {
  uint32_t id = 0, track_id = 0, frame_id = 0, timestamp_ms = 0;
  EventType type = EventType::Entry;
  Orientation direction = Orientation::LeftToRight;
  VerificationStatus verification = VerificationStatus::Unverified;
  float person_score = -1.0f;
  uint32_t pending_since_ms = 0;
};

class Core {
 public:
  Core();
  void process(const uint8_t *gray, uint32_t timestamp_ms);
  void calibrate();
  void reset_counts();
  bool set_config(const Config &candidate);
  const Config &config() const { return config_; }
  const uint8_t *mask() const { return mask_; }
  const Track *tracks() const { return tracks_; }
  const Event *events() const { return events_; }
  uint8_t event_start() const { return event_start_; }
  uint8_t event_count() const { return event_count_; }
  uint8_t calibration_count() const { return calibration_count_; }
  bool calibrated() const { return calibration_count_ >= config_.calibration_frames; }
  uint32_t frame_id() const { return frame_id_; }
  uint32_t next_event_id() const { return next_event_id_; }
  uint32_t entries() const { return entries_; }
  uint32_t exits() const { return exits_; }
  uint32_t confirmed_person_entries() const { return confirmed_person_entries_; }
  uint32_t confirmed_person_exits() const { return confirmed_person_exits_; }
  uint32_t rejected_crossings() const { return rejected_crossings_; }
  uint32_t uncertain_crossings() const { return uncertain_crossings_; }
  uint32_t pending_verifications() const { return pending_verifications_; }
  uint32_t expired_verifications() const { return expired_verifications_; }
  int32_t verified_occupancy() const { return config_.initial_occupancy + static_cast<int32_t>(confirmed_person_entries_) - static_cast<int32_t>(confirmed_person_exits_); }
  bool mark_event_pending(uint32_t event_id, uint32_t timestamp_ms);
  bool apply_track_classification(uint32_t track_id, float person_score, float non_person_score, uint32_t timestamp_ms);
  void mark_track_enqueued(uint32_t track_id, uint32_t timestamp_ms);
  VerificationStatus classify_score(float person_score) const;
  VerificationStatus decide_crossing_verification(uint32_t track_id, float crossing_score, uint32_t timestamp_ms, float *combined_score) const;
  bool apply_verification(uint32_t event_id, VerificationStatus status, float person_score);
  void expire_pending_verifications(uint32_t timestamp_ms);
  int32_t occupancy() const { return config_.initial_occupancy + static_cast<int32_t>(entries_) - static_cast<int32_t>(exits_); }
  bool consistent() const { return occupancy() >= 0; }
  uint8_t active_tracks() const;
  uint8_t blob_count() const { return blob_count_; }
  uint16_t foreground_pixels() const { return foreground_pixels_; }
  uint32_t illumination_changes() const { return illumination_changes_; }
  uint8_t candidate_entries() const;
  uint8_t candidate_exits() const;

 private:
  void segment(const uint8_t *gray);
  void find_blobs();
  void update_tracks(uint32_t timestamp_ms);
  void update_state(Track &track, uint32_t timestamp_ms);
  void emit(EventType type, const Track &track, uint32_t timestamp_ms);
  float position(const Blob &box) const;
  TrackState initial_state(const Blob &box) const;
  void clear_tracks();

  Config config_;
  uint16_t background_[kPixels] = {};
  uint8_t foreground_age_[kPixels] = {};
  uint8_t raw_mask_[kPixels] = {};
  uint8_t mask_[kPixels] = {};
  uint8_t work_[kPixels] = {};
  uint16_t queue_[kPixels] = {};
  Blob blobs_[kMaxBlobs] = {};
  Track tracks_[kMaxTracks] = {};
  Event events_[kMaxEvents] = {};
  uint8_t blob_count_ = 0, event_start_ = 0, event_count_ = 0, calibration_count_ = 0;
  uint16_t foreground_pixels_ = 0;
  uint32_t frame_id_ = 0, next_track_id_ = 1, next_event_id_ = 1;
  uint32_t entries_ = 0, exits_ = 0;
  uint32_t confirmed_person_entries_ = 0, confirmed_person_exits_ = 0;
  uint32_t rejected_crossings_ = 0, uncertain_crossings_ = 0;
  uint32_t pending_verifications_ = 0, expired_verifications_ = 0;
  uint32_t illumination_changes_ = 0;
};

const char *orientation_name(Orientation value);
const char *state_name(TrackState value);
const char *classification_state_name(ClassificationState value);
const char *verification_status_name(VerificationStatus value);

}  // namespace vision

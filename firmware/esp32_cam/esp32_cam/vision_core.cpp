#include "vision_core.h"

#include <cmath>
#include <cstring>

namespace vision {

Core::Core() = default;

bool Core::set_config(const Config &candidate) {
  if (!(candidate.boundary_outside >= 0.05f && candidate.boundary_inside <= 0.95f &&
        candidate.boundary_inside - candidate.boundary_outside >= 0.05f &&
        candidate.roi_left >= 0 && candidate.roi_top >= 0 &&
        candidate.roi_right <= 1 && candidate.roi_bottom <= 1 &&
        candidate.roi_right - candidate.roi_left >= 0.1f &&
        candidate.roi_bottom - candidate.roi_top >= 0.1f &&
        candidate.pixel_threshold >= 2 && candidate.min_blob_area >= 2 &&
        candidate.calibration_frames >= 2 && candidate.calibration_frames <= 100 &&
        candidate.max_track_distance_px >= 2 && candidate.max_track_distance_px <= 80 &&
        candidate.track_timeout_ms >= 100 && candidate.track_timeout_ms <= 10000 &&
        candidate.initial_occupancy >= 0 &&
        candidate.person_threshold > 0.05f && candidate.person_threshold <= 0.99f &&
        candidate.non_person_threshold >= 0.0f && candidate.non_person_threshold < candidate.person_threshold &&
        candidate.inference_interval_ms >= 100 && candidate.inference_interval_ms <= 10000 &&
        candidate.verification_validity_ms >= 500 && candidate.verification_validity_ms <= 30000 &&
        candidate.pending_timeout_ms >= 500 && candidate.pending_timeout_ms <= 15000 &&
        candidate.min_positive_votes >= 1 && candidate.min_positive_votes <= 5 &&
        candidate.roi_padding >= 1.0f && candidate.roi_padding <= 2.5f)) return false;
  bool recalibrate = candidate.roi_left != config_.roi_left || candidate.roi_top != config_.roi_top ||
                     candidate.roi_right != config_.roi_right || candidate.roi_bottom != config_.roi_bottom ||
                     candidate.calibration_frames != config_.calibration_frames;
  bool tracking_changed = recalibrate ||
                          candidate.orientation != config_.orientation ||
                          candidate.boundary_outside != config_.boundary_outside ||
                          candidate.boundary_inside != config_.boundary_inside ||
                          candidate.pixel_threshold != config_.pixel_threshold ||
                          candidate.min_blob_area != config_.min_blob_area ||
                          candidate.max_track_distance_px != config_.max_track_distance_px ||
                          candidate.track_timeout_ms != config_.track_timeout_ms;
  config_ = candidate;
  if (tracking_changed) clear_tracks();
  if (recalibrate) calibrate();
  return true;
}

void Core::clear_tracks() {
  for (auto &track : tracks_) track = Track{};
}

void Core::calibrate() {
  calibration_count_ = 0;
  clear_tracks();
  std::memset(mask_, 0, sizeof(mask_));
  std::memset(foreground_age_, 0, sizeof(foreground_age_));
}

void Core::reset_counts() {
  entries_ = exits_ = 0;
  confirmed_person_entries_ = confirmed_person_exits_ = 0;
  rejected_crossings_ = uncertain_crossings_ = 0;
  pending_verifications_ = expired_verifications_ = 0;
  event_start_ = event_count_ = 0;
  clear_tracks();
}

void Core::process(const uint8_t *gray, uint32_t timestamp_ms) {
  if (!gray) return;
  ++frame_id_;
  expire_pending_verifications(timestamp_ms);
  if (!calibrated()) {
    if (calibration_count_ == 0) {
      for (int i = 0; i < kPixels; ++i) background_[i] = static_cast<uint16_t>(gray[i]) << 8;
    } else {
      const int n = calibration_count_ + 1;
      for (int i = 0; i < kPixels; ++i) {
        int32_t target = static_cast<int32_t>(gray[i]) << 8;
        background_[i] += (target - background_[i]) / n;
      }
    }
    ++calibration_count_;
    std::memset(mask_, 0, sizeof(mask_));
    blob_count_ = foreground_pixels_ = 0;
    return;
  }
  segment(gray);
  find_blobs();
  update_tracks(timestamp_ms);
}

void Core::segment(const uint8_t *gray) {
  int left = static_cast<int>(config_.roi_left * kWidth);
  int right = static_cast<int>(config_.roi_right * kWidth);
  int top = static_cast<int>(config_.roi_top * kHeight);
  int bottom = static_cast<int>(config_.roi_bottom * kHeight);
  std::memset(raw_mask_, 0, sizeof(raw_mask_));
  int changed = 0, signed_sum = 0, considered = 0;
  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      int i = y * kWidth + x;
      int diff = static_cast<int>(gray[i]) - (background_[i] >> 8);
      if (std::abs(diff) >= config_.pixel_threshold) {
        raw_mask_[i] = 1;
        ++changed;
        signed_sum += diff;
        if (foreground_age_[i] < 255) ++foreground_age_[i];
        if (foreground_age_[i] > 50) {
          int32_t target = static_cast<int32_t>(gray[i]) << 8;
          background_[i] += (target - background_[i]) / 32;
        }
      } else {
        foreground_age_[i] = 0;
        int32_t target = static_cast<int32_t>(gray[i]) << 8;
        background_[i] += (target - background_[i]) / 64;
      }
      ++considered;
    }
  }
  if (considered && changed * 10 >= considered * 7 &&
      std::abs(signed_sum) > changed * config_.pixel_threshold) {
    for (int y = top; y < bottom; ++y) {
      for (int x = left; x < right; ++x) {
        int i = y * kWidth + x;
        int32_t target = static_cast<int32_t>(gray[i]) << 8;
        background_[i] += (target - background_[i]) / 4;
      }
    }
    ++illumination_changes_;
    std::memset(foreground_age_, 0, sizeof(foreground_age_));
    std::memset(mask_, 0, sizeof(mask_));
    foreground_pixels_ = 0;
    return;
  }
  std::memset(mask_, 0, sizeof(mask_));
  foreground_pixels_ = 0;
  for (int y = top + 1; y < bottom - 1; ++y) {
    for (int x = left + 1; x < right - 1; ++x) {
      int i = y * kWidth + x;
      if (!raw_mask_[i]) continue;
      int neighbors = 0;
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
          neighbors += raw_mask_[i + dy * kWidth + dx];
      if (neighbors >= 4) {
        mask_[i] = 255;
        ++foreground_pixels_;
      }
    }
  }
}

void Core::find_blobs() {
  blob_count_ = 0;
  std::memcpy(work_, mask_, sizeof(work_));
  for (int start = 0; start < kPixels; ++start) {
    if (!work_[start]) continue;
    uint16_t head = 0, tail = 0;
    queue_[tail++] = start;
    work_[start] = 0;
    uint32_t sum_x = 0, sum_y = 0;
    int min_x = kWidth, min_y = kHeight, max_x = 0, max_y = 0;
    while (head < tail) {
      int index = queue_[head++];
      int x = index % kWidth, y = index / kWidth;
      sum_x += x;
      sum_y += y;
      if (x < min_x) min_x = x;
      if (x > max_x) max_x = x;
      if (y < min_y) min_y = y;
      if (y > max_y) max_y = y;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          int nx = x + dx, ny = y + dy;
          if (nx < 0 || nx >= kWidth || ny < 0 || ny >= kHeight) continue;
          int next = ny * kWidth + nx;
          if (work_[next]) {
            work_[next] = 0;
            queue_[tail++] = next;
          }
        }
      }
    }
    if (tail < config_.min_blob_area) continue;
    Blob blob;
    blob.x = min_x; blob.y = min_y;
    blob.width = max_x - min_x + 1; blob.height = max_y - min_y + 1;
    blob.area = tail;
    blob.cx = static_cast<float>(sum_x) / tail;
    blob.cy = static_cast<float>(sum_y) / tail;
    if (blob_count_ < kMaxBlobs) {
      blobs_[blob_count_++] = blob;
    } else {
      int smallest = 0;
      for (int i = 1; i < kMaxBlobs; ++i)
        if (blobs_[i].area < blobs_[smallest].area) smallest = i;
      if (blob.area > blobs_[smallest].area) blobs_[smallest] = blob;
    }
  }
}

float Core::position(const Blob &box) const {
  switch (config_.orientation) {
    case Orientation::LeftToRight: return box.cx / kWidth;
    case Orientation::RightToLeft: return 1.0f - box.cx / kWidth;
    case Orientation::TopToBottom: return box.cy / kHeight;
    case Orientation::BottomToTop: return 1.0f - box.cy / kHeight;
  }
  return 0;
}

TrackState Core::initial_state(const Blob &box) const {
  float p = position(box);
  if (p <= config_.boundary_outside) return TrackState::Outside;
  if (p >= config_.boundary_inside) return TrackState::Inside;
  return TrackState::Unknown;
}

void Core::update_tracks(uint32_t timestamp_ms) {
  for (auto &track : tracks_) {
    track.matched = false;
    if (track.active && timestamp_ms - track.last_seen_ms > config_.track_timeout_ms)
      track.active = false;
  }
  for (int i = 0; i < blob_count_; ++i) {
    const Blob &blob = blobs_[i];
    int best = -1;
    float best_distance = static_cast<float>(config_.max_track_distance_px) * config_.max_track_distance_px;
    for (int j = 0; j < kMaxTracks; ++j) {
      const Track &track = tracks_[j];
      if (!track.active || track.matched) continue;
      float dx = blob.cx - track.box.cx, dy = blob.cy - track.box.cy;
      float distance = dx * dx + dy * dy;
      if (distance <= best_distance) {
        best = j;
        best_distance = distance;
      }
    }
    if (best < 0) {
      for (int j = 0; j < kMaxTracks; ++j)
        if (!tracks_[j].active) { best = j; break; }
      if (best < 0) continue;
      Track &track = tracks_[best];
      track = Track{};
      track.id = next_track_id_++;
      track.box = blob;
      track.previous_x = blob.cx;
      track.previous_y = blob.cy;
      track.first_seen_ms = timestamp_ms;
      track.last_seen_ms = timestamp_ms;
      track.state = initial_state(blob);
      track.active = track.matched = true;
      continue;
    }
    Track &track = tracks_[best];
    uint32_t dt = timestamp_ms - track.last_seen_ms;
    track.previous_x = track.box.cx;
    track.previous_y = track.box.cy;
    track.velocity_x = dt ? (blob.cx - track.previous_x) * 1000.0f / (dt * kWidth) : 0;
    track.velocity_y = dt ? (blob.cy - track.previous_y) * 1000.0f / (dt * kHeight) : 0;
    track.box = blob;
    track.last_seen_ms = timestamp_ms;
    track.matched = true;
    update_state(track, timestamp_ms);
  }
}

void Core::update_state(Track &track, uint32_t timestamp_ms) {
  float p = position(track.box);
  bool outside = p <= config_.boundary_outside;
  bool inside = p >= config_.boundary_inside;
  switch (track.state) {
    case TrackState::Unknown:
      if (outside) track.state = TrackState::Outside;
      else if (inside) track.state = TrackState::Inside;
      break;
    case TrackState::Outside:
      if (!outside) track.state = TrackState::Entering;
      if (inside) { track.state = TrackState::Inside; emit(EventType::Entry, track, timestamp_ms); }
      break;
    case TrackState::Entering:
      if (outside) track.state = TrackState::Outside;
      else if (inside) { track.state = TrackState::Inside; emit(EventType::Entry, track, timestamp_ms); }
      break;
    case TrackState::Inside:
      if (!inside) track.state = TrackState::Exiting;
      if (outside) { track.state = TrackState::Outside; emit(EventType::Exit, track, timestamp_ms); }
      break;
    case TrackState::Exiting:
      if (inside) track.state = TrackState::Inside;
      else if (outside) { track.state = TrackState::Outside; emit(EventType::Exit, track, timestamp_ms); }
      break;
  }
}

void Core::emit(EventType type, const Track &track, uint32_t timestamp_ms) {
  if (type == EventType::Entry) ++entries_;
  else ++exits_;
  int slot = (event_start_ + event_count_) % kMaxEvents;
  if (event_count_ == kMaxEvents) {
    slot = event_start_;
    if (events_[slot].verification == VerificationStatus::PendingVerification && pending_verifications_ > 0)
      --pending_verifications_;
    event_start_ = (event_start_ + 1) % kMaxEvents;
  } else {
    ++event_count_;
  }
  events_[slot] = {next_event_id_++, track.id, frame_id_, timestamp_ms, type, config_.orientation,
                   VerificationStatus::Unverified, -1.0f, 0};
}

bool Core::mark_event_pending(uint32_t event_id, uint32_t timestamp_ms) {
  for (uint8_t i = 0; i < event_count_; ++i) {
    Event &event = events_[(event_start_ + i) % kMaxEvents];
    if (event.id != event_id) continue;
    if (event.verification != VerificationStatus::Unverified) return false;
    event.verification = VerificationStatus::PendingVerification;
    event.pending_since_ms = timestamp_ms;
    ++pending_verifications_;
    return true;
  }
  return false;
}

void Core::mark_track_enqueued(uint32_t track_id, uint32_t timestamp_ms) {
  for (auto &track : tracks_) {
    if (track.active && track.id == track_id) {
      track.last_enqueued_ms = timestamp_ms;
      return;
    }
  }
}

VerificationStatus Core::classify_score(float person_score) const {
  if (person_score < 0.0f) return VerificationStatus::Uncertain;
  if (person_score >= config_.person_threshold) return VerificationStatus::Person;
  if (person_score <= config_.non_person_threshold) return VerificationStatus::NonPerson;
  return VerificationStatus::Uncertain;
}

bool Core::apply_track_classification(uint32_t track_id, float person_score,
                                      float non_person_score, uint32_t timestamp_ms) {
  for (auto &track : tracks_) {
    if (!track.active || track.id != track_id) continue;
    track.last_inference_ms = timestamp_ms;
    ++track.inference_attempts;
    if (person_score < 0.0f) {
      if (track.classification == ClassificationState::Unverified)
        track.classification = ClassificationState::Uncertain;
      return true;
    }
    track.person_score = person_score;
    track.non_person_score = non_person_score;
    track.score_sum += person_score;
    if (person_score >= config_.person_threshold) ++track.positive_votes;
    else if (person_score <= config_.non_person_threshold) ++track.negative_votes;
    const float avg_score = track.score_sum / static_cast<float>(track.inference_attempts);
    if (track.positive_votes >= config_.min_positive_votes &&
        (person_score >= config_.person_threshold || avg_score >= config_.person_threshold)) {
      track.classification = ClassificationState::PersonVerified;
    } else if (track.positive_votes > 0) {
      track.classification = ClassificationState::PersonCandidate;
    } else if (track.negative_votes > 0 && person_score <= config_.non_person_threshold) {
      track.classification = ClassificationState::NonPerson;
    } else {
      track.classification = ClassificationState::Uncertain;
    }
    return true;
  }
  return false;
}

VerificationStatus Core::decide_crossing_verification(uint32_t track_id, float crossing_score,
                                                      uint32_t timestamp_ms,
                                                      float *combined_score) const {
  if (combined_score) *combined_score = crossing_score;
  if (crossing_score < 0.0f) return VerificationStatus::Uncertain;
  for (const auto &track : tracks_) {
    if (!track.active || track.id != track_id) continue;
    const bool fresh = track.inference_attempts > 0 &&
                       static_cast<uint32_t>(timestamp_ms - track.last_inference_ms) <= config_.verification_validity_ms;
    if (!fresh) break;
    const float avg_score = track.score_sum / static_cast<float>(track.inference_attempts);
    if (combined_score) *combined_score = avg_score;
    if (track.positive_votes >= config_.min_positive_votes &&
        (crossing_score >= config_.person_threshold || avg_score >= config_.person_threshold))
      return VerificationStatus::Person;
    if (crossing_score <= config_.non_person_threshold && track.positive_votes == 0)
      return VerificationStatus::NonPerson;
    if (track.negative_votes > track.positive_votes && avg_score <= config_.non_person_threshold)
      return VerificationStatus::NonPerson;
    return VerificationStatus::Uncertain;
  }
  if (config_.min_positive_votes <= 1) return classify_score(crossing_score);
  if (crossing_score <= config_.non_person_threshold) return VerificationStatus::NonPerson;
  return VerificationStatus::Uncertain;
}

bool Core::apply_verification(uint32_t event_id, VerificationStatus status, float person_score) {
  for (uint8_t i = 0; i < event_count_; ++i) {
    Event &event = events_[(event_start_ + i) % kMaxEvents];
    if (event.id != event_id) continue;
    if (event.verification != VerificationStatus::Unverified &&
        event.verification != VerificationStatus::PendingVerification)
      return false;
    if (event.verification == VerificationStatus::PendingVerification && pending_verifications_ > 0)
      --pending_verifications_;
    event.verification = status;
    event.person_score = person_score;
    if (status == VerificationStatus::Person) {
      if (event.type == EventType::Entry) ++confirmed_person_entries_;
      else ++confirmed_person_exits_;
    } else if (status == VerificationStatus::NonPerson) {
      ++rejected_crossings_;
    } else if (status == VerificationStatus::VerificationExpired) {
      ++expired_verifications_;
      ++uncertain_crossings_;
    } else {
      ++uncertain_crossings_;
    }
    return true;
  }
  return false;
}

void Core::expire_pending_verifications(uint32_t timestamp_ms) {
  if (!pending_verifications_) return;
  for (uint8_t i = 0; i < event_count_; ++i) {
    Event &event = events_[(event_start_ + i) % kMaxEvents];
    if (event.verification != VerificationStatus::PendingVerification) continue;
    if (static_cast<uint32_t>(timestamp_ms - event.pending_since_ms) > config_.pending_timeout_ms) {
      event.verification = VerificationStatus::VerificationExpired;
      if (pending_verifications_ > 0) --pending_verifications_;
      ++expired_verifications_;
      ++uncertain_crossings_;
    }
  }
}

uint8_t Core::active_tracks() const {
  uint8_t count = 0;
  for (const auto &track : tracks_) if (track.active) ++count;
  return count;
}

uint8_t Core::candidate_entries() const {
  uint8_t count = 0;
  for (const auto &track : tracks_)
    if (track.active && track.state == TrackState::Entering) ++count;
  return count;
}

uint8_t Core::candidate_exits() const {
  uint8_t count = 0;
  for (const auto &track : tracks_)
    if (track.active && track.state == TrackState::Exiting) ++count;
  return count;
}

const char *orientation_name(Orientation value) {
  switch (value) {
    case Orientation::LeftToRight: return "LEFT_TO_RIGHT";
    case Orientation::RightToLeft: return "RIGHT_TO_LEFT";
    case Orientation::TopToBottom: return "TOP_TO_BOTTOM";
    case Orientation::BottomToTop: return "BOTTOM_TO_TOP";
  }
  return "UNKNOWN";
}

const char *state_name(TrackState value) {
  switch (value) {
    case TrackState::Unknown: return "UNKNOWN";
    case TrackState::Outside: return "OUTSIDE";
    case TrackState::Entering: return "ENTERING";
    case TrackState::Inside: return "INSIDE";
    case TrackState::Exiting: return "EXITING";
  }
  return "UNKNOWN";
}

const char *classification_state_name(ClassificationState value) {
  switch (value) {
    case ClassificationState::Unverified: return "UNVERIFIED";
    case ClassificationState::PersonCandidate: return "PERSON_CANDIDATE";
    case ClassificationState::PersonVerified: return "PERSON_VERIFIED";
    case ClassificationState::NonPerson: return "NON_PERSON";
    case ClassificationState::Uncertain: return "UNCERTAIN";
  }
  return "UNVERIFIED";
}

const char *verification_status_name(VerificationStatus value) {
  switch (value) {
    case VerificationStatus::Unverified: return "unverified";
    case VerificationStatus::PendingVerification: return "pending_verification";
    case VerificationStatus::Person: return "model_person";
    case VerificationStatus::NonPerson: return "model_non_person";
    case VerificationStatus::Uncertain: return "uncertain";
    case VerificationStatus::VerificationExpired: return "verification_expired";
  }
  return "unverified";
}

}  // namespace vision

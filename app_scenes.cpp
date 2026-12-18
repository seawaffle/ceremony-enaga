// ceremony: scenes (the STEP keys) and DRIFT through them.
#include "app.hpp"

void Ceremony::apply_snapshot(const Snapshot &s) { apply_snapshot(s, sample_.data ? sample_.frames : 0); }

// `frames`: the sample it is for (its segments are kept inside it; 0: none loaded).
void Ceremony::apply_snapshot(const Snapshot &s, uint32_t frames) {
    for (int t = 0; t < kTracks; t++) {
        TrackSnapshot ts = s.tracks[t];
        ts.clamp(frames);
        engine_.load_track(t, ts);
        set_segment(t, ts.segment_start, ts.segment_end);
        engine_.track[t].reset_serial = engine_.track[t].reset_serial + 1;
    }
}

// The tracks given, to `s`, each from its start as a scene's: what the others play goes on.
void Ceremony::restart_tracks(const Snapshot &s, uint32_t tracks) {
    const uint32_t frames = sample_.data ? sample_.frames : 0;
    for (int t = 0; t < kTracks; t++) {
        if (!(tracks >> t & 1)) continue;
        TrackSnapshot ts = s.tracks[t];
        ts.clamp(frames);
        engine_.load_track(t, ts);
        set_segment(t, ts.segment_start, ts.segment_end);
        engine_.track[t].reset_serial = engine_.track[t].reset_serial + 1;
    }
}

// F1 + STEP. What the cell held is kept, for CLR: the last thing undone, a store or a roll (one level).
void Ceremony::store_scene(int n) {
    if (n == cue_scene_) drop_cue();   // what waits is no longer what is stored
    drop_seeps();
    drift_.settle(n);                  // kept, so tracks held by hand may move on
    before_store_ = scenes_[n];
    stored_scene_ = n;
    active_before_store_ = active_scene_;
    roll_count_ = 0;
    roll_all_tracks_ = 0;
    segment_tracks_ = 0;
    scenes_[n].capture(engine_);
    active_scene_ = n;
    notice_.show(Line("STORED ").number(n + 1).add("  CLR: UNDO"));
}

void Ceremony::undo_store() {
    const int n = stored_scene_;
    stored_scene_ = -1;
    if (n == cue_scene_) drop_cue();   // it would bring in what is being taken back
    scenes_[n] = before_store_;
    if (active_scene_ == n) active_scene_ = active_before_store_;
    notice_.show(Line("SCENE ").number(n + 1).add(before_store_.used ? " PUT BACK" : " EMPTY AGAIN"));
}

void Ceremony::recall_scene(int n) {
    if (!scenes_[n].used) {
        notice_.show(Line("SCENE ").number(n + 1).add(" IS EMPTY"));
        return;
    }
    drop_seeps();
    const bool again = n == cue_scene_, called_off = drop_cue();
    if (again) {   // the one waiting: called off (or it has just come in)
        if (called_off) notice_.show(Line("SCENE ").number(n + 1).add(" CANCELLED"));
        return;
    }
    const int quantize = engine_.global[kSceneQuantize];
    if (quantize && enaga::clock::running()) { cue_scene(n, quantize); return; }
    apply_snapshot(scenes_[n]);
    scene_recalled(n);
}

void Ceremony::scene_recalled(int n) {
    active_scene_ = n;
    roll_all_tracks_ = 0;                // CLR would take the scene away again
    segment_tracks_ = 0;
    drift_.settle(n);
    scene_ms_ = now_ ? now_ : 1;
    refresh_page();
    notice_.show(Line("SCENE ").number(n + 1));
}

// A recall that waits (the project's SCENES setting): its tracks copied and clamped here, the noise grids its
// SCALEs need made, then handed to the engine, which changes over on the tick (Engine::cue).
void Ceremony::cue_scene(int n, int quantize) {
    for (int t = 0; t < kTracks; t++) {
        cue_tracks_[t] = scenes_[n].tracks[t];
        cue_tracks_[t].clamp(sample_.data ? sample_.frames : 0);
        cue_grids_[t] = nullptr;
    }
    cue_scene_ = n;
    cue_quantize_ = quantize;
    cue_armed_ = false;
    notice_.show(Line("SCENE ").number(n + 1).add(" AT NEXT ").add(kQuantizeNames[quantize]));
    service_cue();
}

void Ceremony::service_cue() {
    if (cue_scene_ < 0) return;
    if (cue_armed_) {
        if (engine_.cues_taken() != cue_taken_) cue_taken();
        return;
    }
    for (int t = 0; t < kTracks; t++) {
        const int scale = cue_tracks_[t].values[kScale];
        if (scale == grid_scale_[t] || cue_grids_[t]) continue;
        const TrackShared &sh = engine_.track[t];
        if (sh.grid_seen != sh.grid_serial) return;   // the spare is still being let go of: the next update
        PerlinGrid *spare = sh.grid == grids_[t][0] ? grids_[t][1] : grids_[t][0];
        spare->generate(track_noise_seed(t), float(scale) * 0.01f);
        cue_grids_[t] = spare;
    }
    cue_taken_ = engine_.cues_taken();
    cue_armed_ = true;
    engine_.cue(cue_tracks_, cue_grids_, uint32_t(kQuantizeTicks[cue_quantize_]));
}

// The engine has changed over to the waiting scene: the rest of the recall.
void Ceremony::cue_taken() {
    for (int t = 0; t < kTracks; t++)
        if (cue_grids_[t]) grid_scale_[t] = cue_tracks_[t].values[kScale];
    const int n = cue_scene_;
    cue_scene_ = -1;
    scene_recalled(n);
}

// Nothing waits any more: called off (true), or, if its tick came just before, finished.
bool Ceremony::drop_cue() {
    if (cue_scene_ < 0) return false;
    engine_.uncue();
    if (cue_armed_ && engine_.cues_taken() != cue_taken_) { cue_taken(); return false; }
    cue_scene_ = -1;
    return true;
}

void Ceremony::service_drift() {
    for (int t = 0; t < kTracks; t++) {
        if (drift_.going(t) < 0) continue;
        Seep &p = seeps_[t];
        if (!p.armed) arm_seep(t);
        else if (engine_.seeps_taken(t) != p.taken) seep_taken(t);
    }
    // Only tracks that are heard move: one muted is as it was when it comes back.
    bool any_solo = false;
    uint32_t can = 0;
    for (int t = 0; t < kTracks; t++) any_solo = any_solo || engine_.track[t].solo;
    for (int t = 0; t < kTracks; t++)
        if ((any_solo ? engine_.track[t].solo : !engine_.track[t].mute) && !(locks() >> t & 1)) can |= 1u << t;
        else if (drift_.going(t) >= 0) drop_seep(t);
    const int drift = engine_.global[kSceneDrift];
    if (!drift) drop_seeps();
    if (!sample_.data || !enaga::clock::running() || cue_scene_ >= 0 || pending_project_ || bench_step_ != BenchStep::off) can = 0;
    int t;
    if (!drift_.step(now_, drift, engine_.global[kSceneStray], can, t)) return;

    Seep &p = seeps_[t];
    const int to = drift_.going(t);
    if (scenes_[to].used) {
        p.track = scenes_[to].tracks[t];
    } else {                             // an empty cell: OK pressed on the track
        Snapshot &now = project_->current;   // (its own place for a whole one: no room on the stack)
        now.capture(engine_);
        p.track = now.tracks[t];
        const Roll r = roll();
        p.track.values[kMode] = r.mode;
        p.track.values[kDivision] = r.division;
        p.track.segment_start = r.start;
        p.track.segment_end = r.end;
    }
    p.track.clamp(sample_.frames);
    p.armed = false;
    arm_seep(t);
}

void Ceremony::arm_seep(int t) {
    Seep &p = seeps_[t];
    const TrackShared &sh = engine_.track[t];
    p.grid = nullptr;
    p.scale = p.track.values[kScale];
    if (p.scale != grid_scale_[t]) {
        if (sh.grid_seen != sh.grid_serial) return;   // the spare is still being let go of: the next update
        p.grid = sh.grid == grids_[t][0] ? grids_[t][1] : grids_[t][0];
        p.grid->generate(track_noise_seed(t), float(p.scale) * 0.01f);
    }
    p.taken = engine_.seeps_taken(t);
    p.armed = true;
    engine_.seep(t, &p.track, p.grid);
}

// Track t has crossed.
void Ceremony::seep_taken(int t) {
    if (seeps_[t].grid) grid_scale_[t] = seeps_[t].scale;
    drift_.arrived(t);
    const int cell = drift_.together();
    active_scene_ = cell >= 0 && scenes_[cell].used ? cell : -1;
    for (int k = 0; k < roll_count_; k++)   // CLR would put the old track's values on the new one
        if (roll_[k].kind != RollKind::global && roll_[k].track == t) { roll_count_ = 0; break; }
    roll_all_tracks_ &= ~(1u << t);
    segment_tracks_ &= ~(1u << t);
    if (t == track_ || page_ == kMixer) refresh_page();
}

// Track t stays where it is (or, if its loop has just come round, has crossed).
void Ceremony::drop_seep(int t) {
    if (drift_.going(t) < 0) return;
    engine_.unseep(t);
    if (seeps_[t].armed && engine_.seeps_taken(t) != seeps_[t].taken) seep_taken(t);
    drift_.stay(t);
}

void Ceremony::drop_seeps() { for (int t = 0; t < kTracks; t++) drop_seep(t); }

// Track t was worked on by hand: it stays put for a while.
void Ceremony::touch(int t) {
    drop_seep(t);
    drift_.touch(t, now_);
}

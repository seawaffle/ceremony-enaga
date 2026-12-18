// ceremony: rolling what is on screen (F1 + CLR), all tracks at once, segments (OK), and CLR's undo.
#include "app.hpp"

void Ceremony::roll_page() {
    ParamPage *page = current_page();
    if (!page) return;
    if (page == &knobs_ || page == &mod_page_) touch(track_);
    roll_count_ = 0;
    roll_all_tracks_ = 0;
    segment_tracks_ = 0;
    stored_scene_ = -1;
    const int first = page->group() * 4, count = page_param_count(*page);
    for (int i = first; i < first + 4 && i < count; i++) {
        const enaga::ui::Param &p = page_param(*page, i);
        RollEntry e{};
        e.track = int8_t(track_);
        e.mod = int8_t(mod_);
        if (!roll_target(i, e) || p.max <= p.min) continue;
        const int step = p.step > 0 ? p.step : 1, steps = (p.max - p.min) / step;
        int v = p.min + int(random_.next() % uint32_t(steps + 1)) * step;
        if (e.kind == RollKind::route && (random_.next() & 1)) v = 0;
        roll_[roll_count_++] = e;
        if (page->set_value(i, v)) page_changed(i);
    }
    refresh_page();
    notice_.show(roll_count_ ? "RANDOMIZED  CLR: UNDO" : "NOTHING TO RANDOMIZE");
}

// What knob i of the page shown drives, with its value now, in `e`; false if it isn't rolled.
bool Ceremony::roll_target(int i, RollEntry &e) {
    const TrackShared &sh = engine_.track[track_];
    ParamPage *page = current_page();
    int g = -1;
    if (page == &knobs_) {
        const int p = knob_map_[i];
        if (p < 0 || p == kLevel) return false;
        e.kind = RollKind::value; e.index = int16_t(p); e.old = sh.values[p];
        return true;
    }
    if (page == &global_page_) g = global_map_[i];
    else if (page == &mixer_page_) {
        if (i < kTracks || i >= 2 * kTracks) return false;   // the levels, MASTER and the returns
        e.kind = RollKind::value; e.track = int8_t(i - kTracks); e.index = kPan;
        e.old = engine_.track[i - kTracks].values[kPan];
        return true;
    } else if (page == &mod_page_) {
        const int index = mod_map_[i];
        if (index < 0 || index == kModType || index == kModSync) return false;
        if (index == 100 + kCreep) return false;   // CREEP is the big roll's only
        if (index >= 100) {
            e.kind = RollKind::route; e.index = int16_t(index - 100);
            e.old = sh.route[index - 100]; e.old_depth = sh.depth[index - 100];
        } else {
            e.kind = RollKind::mod; e.index = int16_t(index); e.old = sh.mods[mod_][index];
        }
        return true;
    }
    if (g >= kTrackSlot) return false;          // CREEP, on SLICE: the big roll's only
    if (g < 0 || g == kBpm || g == kMaster || g == kTune || g == kDelayReturn || g == kReverbReturn) return false;
    if (g == kGlitch || g == kFlash || g == kAutoplay || g == kSceneQuantize || g == kTakePast || g == kMutate) return false;
    if (g == kLocks) return false;
    if (g == kSceneDrift || g == kSceneStray) return false;
    e.kind = RollKind::global; e.index = int16_t(g); e.old = engine_.global[g];
    return true;
}

void Ceremony::undo_roll() {
    if (stored_scene_ >= 0) { undo_store(); return; }
    if (roll_all_tracks_) { undo_roll_all(); return; }
    if (segment_tracks_) { undo_segments(); return; }
    for (int k = 0; k < roll_count_; k++) if (roll_[k].kind != RollKind::global) touch(roll_[k].track);
    if (!roll_count_) { notice_.show("NOTHING TO UNDO"); return; }
    for (int k = roll_count_ - 1; k >= 0; k--) {
        const RollEntry &e = roll_[k];
        TrackShared &sh = engine_.track[e.track];
        switch (e.kind) {
        case RollKind::global: engine_.global[e.index] = e.old; break;
        case RollKind::value: sh.values[e.index] = e.old; break;
        case RollKind::mod: sh.mods[e.mod][e.index] = e.old; break;
        case RollKind::route: sh.route[e.index] = int8_t(e.old); sh.depth[e.index] = int8_t(e.old_depth); break;
        }
    }
    roll_count_ = 0;
    refresh_page();
    notice_.show("UNDONE");
}

// F1 + CLR on OVERVIEW: all of every track (dice.hpp) but its LEVEL, mute and solo, all at once as a scene comes in.
// What was is kept whole, for CLR.
void Ceremony::roll_all() {
    if (!sample_.data) { notice_.show("NO SAMPLE LOADED"); return; }
    if (pending_project_) return;        // a project is coming in, about to replace it all
    const int strength = engine_.global[kMutate];
    if (strength == 0) { notice_.show("MUTATE IS AT 0%"); return; }   // nothing moves, and the undo stays
    if (!unlocked()) { notice_.show("EVERY TRACK LOCKED"); return; }
    if (strength < 100) { mutate_all(float(strength) * 0.01f); return; }
    mutated_ = false;
    drop_cue();
    drop_seeps();
    drift_.release();
    roll_count_ = 0;
    segment_tracks_ = 0;
    stored_scene_ = -1;
    before_roll_.capture(engine_);
    const uint32_t rolled = unlocked();
    roll_all_tracks_ = rolled;
    Snapshot &next = project_->current;  // (no room for one on the stack)
    next = before_roll_;
    uint32_t sequences = 0;   // every track's MODE first, so a modulator can be rolled to follow another's triggers
    for (int t = 0; t < kTracks; t++) {
        TrackSnapshot &s = next.tracks[t];
        if (rolled >> t & 1) {
            const Roll r = roll();
            s.values[kMode] = r.mode;
            s.values[kDivision] = r.division;
            s.segment_start = r.start;
            s.segment_end = r.end;
        }
        if (s.values[kMode] && !s.mute) sequences |= 1u << t;   // a muted one fires nothing
    }
    for (int t = 0; t < kTracks; t++)
        if (rolled >> t & 1) roll_track(next.tracks[t], t, random_, roll_grid_, sequences);
    restart_tracks(next, rolled);
    refresh_page();
    notice_.show(locks() ? "ROLLED  CLR: UNDO" : "ALL ROLLED  CLR: UNDO");
}

// Back to what was, but for the tracks that have drifted elsewhere since, and the levels, mutes and solos: the roll
// left those alone, so any change to them is the player's.
void Ceremony::undo_roll_all() {
    if (pending_project_) return;
    drop_cue();
    drop_seeps();
    if (!roll_all_tracks_) { notice_.show("NOTHING TO UNDO"); return; }   // (a scene, or the last track, came in just now)
    drift_.release();
    Snapshot &next = project_->current;
    next.capture(engine_);
    for (int t = 0; t < kTracks; t++) {
        if (!(roll_all_tracks_ >> t & 1)) continue;
        const TrackSnapshot now = next.tracks[t];
        next.tracks[t] = before_roll_.tracks[t];
        next.tracks[t].values[kLevel] = now.values[kLevel];
        next.tracks[t].mute = now.mute;
        next.tracks[t].solo = now.solo;
    }
    const uint32_t back = roll_all_tracks_;
    roll_all_tracks_ = 0;
    if (mutated_) apply_in_place(next, back);
    else restart_tracks(next, back);
    mutated_ = false;
    refresh_page();
    notice_.show("UNDONE");
}

// F1 + CLR on OVERVIEW with MUTATE under 100 %: each track moved from where it is (dice.hpp), each with odds that
// grow with the strength (at least one), changed in place so what didn't move plays on. What was is kept, for CLR.
void Ceremony::mutate_all(float strength) {
    drop_cue();
    drop_seeps();
    drift_.release();
    roll_count_ = 0;
    segment_tracks_ = 0;
    stored_scene_ = -1;
    before_roll_.capture(engine_);
    Snapshot &next = project_->current;
    next = before_roll_;
    const float odds = strength * 2.0f + 0.05f;   // a track's: two of eight at 10 %, all from 50 %
    uint32_t changed = 0;
    for (int tries = 0; tries < 8 && !changed; tries++)
        for (int t = 0; t < kTracks; t++) {
            if ((changed | locks()) >> t & 1) continue;
            if (float(random_.next() >> 8) * (1.0f / 16777216.0f) >= odds) continue;
            if (mutate_track(next.tracks[t], t, strength, sample_.frames, random_, roll_grid_)) changed |= 1u << t;
        }
    if (!changed) { notice_.show("NOTHING MUTATED"); return; }
    roll_all_tracks_ = changed;
    mutated_ = true;
    apply_in_place(next, changed);
    refresh_page();
    notice_.show(Line().number(int(strength * 100.0f + 0.5f)).add("% MUTATED CLR: UNDO"));
}

// The tracks given, to what `next` says, as they play: their values at once, a segment that moved from its next
// start, and a fresh start (as a scene's) only where MODE changed.
void Ceremony::apply_in_place(const Snapshot &next, uint32_t tracks) {
    for (int t = 0; t < kTracks; t++) {
        if (!(tracks >> t & 1)) continue;
        TrackSnapshot ts = next.tracks[t];
        ts.clamp(sample_.data ? sample_.frames : 0);
        TrackShared &sh = engine_.track[t];
        const bool moved = ts.segment_start != sh.segment_start || ts.segment_end != sh.segment_end;
        const bool mode = ts.values[kMode] != sh.values[kMode];
        engine_.load_track(t, ts);
        if (moved) set_segment(t, ts.segment_start, ts.segment_end);
        if (mode) sh.reset_serial = sh.reset_serial + 1;
    }
}

// OK: the selected track's segment, MODE and DIVISION rolled (it stays put for a while, as when worked on by hand);
// F1 + OK: every track's, and DRIFT lets go of them all. What they were is kept for CLR.
void Ceremony::roll_segments(bool all) {
    if (!sample_.data) { notice_.show("NO SAMPLE LOADED"); return; }
    if (all && !unlocked()) { notice_.show("EVERY TRACK LOCKED"); return; }
    if (all) {
        drop_seeps();
        drift_.release();   // all of it new: nothing of anyone's to keep
    } else {
        touch(track_);
    }
    roll_count_ = 0;
    roll_all_tracks_ = 0;
    stored_scene_ = -1;
    segment_tracks_ = all ? unlocked() : 1u << track_;
    segments_all_ = all;
    for (int t = 0; t < kTracks; t++) {
        if (!(segment_tracks_ >> t & 1)) continue;
        const TrackShared &sh = engine_.track[t];
        segment_before_[t] = SegmentBefore{sh.values[kMode], sh.values[kDivision], sh.segment_start, sh.segment_end};
        randomize(t);
    }
    refresh_page();
    notice_.show(!all ? "REROLLED  CLR: UNDO" : locks() ? "ROLLED  CLR: UNDO" : "8 REROLLED  CLR: UNDO");
}

// The segments, MODEs and DIVISIONs back, but for tracks that have drifted elsewhere since; everything else, turned
// since or not, stays as it is.
void Ceremony::undo_segments() {
    if (segments_all_) {   // F1 + OK's
        drop_seeps();
        drift_.release();
    } else {
        for (int t = 0; t < kTracks; t++) if (segment_tracks_ >> t & 1) touch(t);
    }
    for (int t = 0; t < kTracks; t++) {
        if (!(segment_tracks_ >> t & 1)) continue;
        const SegmentBefore &b = segment_before_[t];
        TrackShared &sh = engine_.track[t];
        sh.values[kMode] = b.mode;
        sh.values[kDivision] = b.division;
        set_segment(t, b.start, b.end);
    }
    segment_tracks_ = 0;
    refresh_page();
    notice_.show("UNDONE");
}

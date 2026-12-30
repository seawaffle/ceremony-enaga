// ceremony: samples and projects on the card: the browser, its preview, loading and saving.
#include "app.hpp"

const char *Ceremony::autosave_path() {
    // The data folder is longer than a Line holds: build the path in place.
    copy_text(autosave_, enaga::files::data_folder(), sizeof autosave_);
    copy_text(autosave_ + strlen(autosave_), "/AUTOSAVE.CMY", sizeof autosave_ - strlen(autosave_));
    return autosave_;
}

void Ceremony::open_file_menu() {
    page_ = kMenu;
    list_.set_title("");
    list_.set_items(kFileMenuItems, 5);
    list_.select(0);
}

void Ceremony::menu_chosen() {
    switch (list_.cursor()) {
    case 0: open_sample_browser(); break;
    case 1:
        browse_project_ = true;
        browser_.open(enaga::files::data_folder(), ".CMY");
        page_ = kBrowser;
        break;
    case 2:
        open_page(kProject);
        if (project_name_[0]) save_as(project_name_);
        else text_.open("PROJECT NAME", "PROJECT1", 8);
        break;
    case 3:
        open_page(kProject);
        text_.open("PROJECT NAME", project_name_[0] ? project_name_ : "PROJECT1", 8);
        break;
    case 4: bench_start(); break;
    }
}

// Main context: follows the browser's cursor. A .WAV rested on for kPreviewDelayMs plays once from the top;
// moving off it, or leaving the browser, stops it.
void Ceremony::service_preview(uint32_t ms) {
    char want[enaga::ui::FileBrowser::path_bytes] = "";
    if (page_ == kBrowser && !browse_project_ && preview_ring_ && !browser_.loading() && browser_.count() > 0
        && !browser_.is_folder(browser_.cursor())) {
        const char *folder = browser_.folder(), *name = browser_.name(browser_.cursor());
        const size_t n = strlen(folder), slash = n && folder[n - 1] == '/' ? 0 : 1;
        if (n + slash + strlen(name) < sizeof want) {
            copy_text(want, folder, sizeof want);
            if (slash) want[n] = '/';
            copy_text(want + n + slash, name, sizeof want - n - slash);
        }
    }
    if (strcmp(want, preview_path_) != 0) {
        preview_.close();
        preview_opened_ = false;
        copy_text(preview_path_, want, sizeof preview_path_);
        preview_since_ = ms;
    }
    if (preview_path_[0] && !preview_opened_ && ms - preview_since_ >= kPreviewDelayMs) {
        // Once a landing, even if it fails (not a WAV it can play); busy (the last one still letting go): again.
        preview_opened_ = preview_.open(preview_path_, preview_ring_, kPreviewRing) != ENAGA_FILE_BUSY;
    }
    const int32_t state = preview_opened_ ? preview_.state() : 0;
    preview_on_ = state == enaga::wav::StreamPlayer::opening || state == enaga::wav::StreamPlayer::filling
                  || state == enaga::wav::StreamPlayer::playing;
}

void Ceremony::open_sample_browser() {
    browse_project_ = false;
    browser_.open("/SAMPLES", ".WAV");
    page_ = kBrowser;
}

// A sample or a project replaces what is playing: with a sample loaded, asked first.
void Ceremony::file_chosen() {
    copy_text(pending_path_, browser_.path(), sizeof pending_path_);
    asking_ = browse_project_ ? Ask::load_project : Ask::load_sample;
    if (sample_.data) {
        dialog_.open(browse_project_ ? "LOAD THIS PROJECT?\nUNSAVED CHANGES\nWILL BE LOST"
                                     : "LOAD THIS SAMPLE?\nUNSAVED CHANGES\nWILL BE LOST", "LOAD", "KEEP");
    } else if (browse_project_) {
        open_page(kProject);
        load_project(pending_path_, true);
    } else {
        load_sample(pending_path_);
        open_page(kSample);
    }
}

void Ceremony::load_sample(const char *path) {
    pending_project_ = false;
    // A file too long to hold whole: a window from anywhere in it, another every load (the moment of the press
    // stirred in, or the first load after switching on would always find the same one).
    if (!loader_.start_anywhere(path, random_.next() ^ now_ * 2654435761u)) { notice_.show(loader_.error_text()); return; }
    copy_text(loading_path_, path, sizeof loading_path_);   // the project's own once it has loaded
    notice_.show("LOADING...", 60000);
}

// Reads a project into incoming_; its sample loads in the background, and only once it has do the project's
// state, sample path and name replace what is playing (sample_loaded). Until then the old project stays whole,
// so a save meanwhile saves it as it is.
bool Ceremony::load_project(const char *path, bool report) {
    int32_t n = enaga::files::read_all(path, io_, Project::kMaxBytes);
    if (n <= 0 || !incoming_->read(io_, uint32_t(n))) {
        if (report) notice_.show("NOT A PROJECT");
        return false;
    }
    if (!loader_.start(incoming_->sample_path, incoming_->sample_first)) {   // the window its segments are of
        if (report) notice_.show("SAMPLE MISSING");
        return false;
    }
    copy_text(loading_path_, incoming_->sample_path, sizeof loading_path_);
    // The project's own name, unless it is the autosave (which keeps the name it was saved under).
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    incoming_autosave_ = strcmp(base, "AUTOSAVE.CMY") == 0;
    if (!incoming_autosave_) {
        copy_text(incoming_name_, base, sizeof incoming_name_);
        if (char *dot = strchr(incoming_name_, '.')) *dot = 0;
    } else {
        copy_text(incoming_name_, settings_.text("NAME"), sizeof incoming_name_);
    }
    pending_project_ = true;
    notice_.show("LOADING...", 60000);
    return true;
}

// A length as m:ss ("7:16"), rounded down to the second.
Line Ceremony::mm_ss(uint32_t frames, uint32_t rate) {
    const uint32_t s = rate ? frames / rate : 0;
    return Line().number(int(s / 60u)).add(':').number(int(s % 60u), 2, '0');
}

// The loader found no room for the new sample beside the one playing: that one goes (silence until the new one
// is in), and once the engine has let go of it and it is freed, the loader tries again.
void Ceremony::make_room() {
    if (old_sample_) return;   // one let go of before is still waiting to be freed (update frees it)
    if (sample_.data) {
        enaga::log("NO ROOM: SAMPLE FREED");
        old_sample_ = sample_.data;
        sample_ = Sample{};
        engine_.set_sample(nullptr);
        waveform_serial_++;
        return;
    }
    loader_.retry();           // nothing more to free: it fits now or fails (update shows NOT ENOUGH MEMORY)
}

void Ceremony::sample_loaded() {
    drop_cue();                           // a scene of the old sample's
    drop_seeps();
    roll_all_tracks_ = 0;
    segment_tracks_ = 0;
    roll_count_ = 0;                      // a page's roll undone now would put the old values on the new
    sample_first_ = loader_.first_frame();
    Sample s = loader_.take();
    old_sample_ = sample_.data;           // freed once the engine has let go of it
    sample_ = s;
    engine_.set_sample(&sample_);
    copy_text(sample_path_, loading_path_, sizeof sample_path_);
    waveform_serial_++;                   // every cached waveform is of the old sample
    stored_scene_ = -1;                   // the scenes are all replaced
    if (pending_project_) {
        pending_project_ = false;
        for (int g = 0; g < kGlobalParamCount; g++) {
            const enaga::ui::Param &d = kGlobalParams[g];
            int v = incoming_->global[g];
            engine_.global[g] = int16_t(v < d.min ? d.min : v > d.max ? d.max : v);
        }
        apply_snapshot(incoming_->current);
        for (int i = 0; i < kScenes; i++) scenes_[i] = incoming_->scenes[i];
        active_scene_ = incoming_->active_scene;
        copy_text(project_name_, incoming_name_, sizeof project_name_);
        settings_.set("NAME", project_name_);
        drift_.settle(active_scene_);
        notice_.show("PROJECT LOADED");
    } else {
        // A new sample: every track gets a random segment, as ceremony does.
        for (int t = 0; t < kTracks; t++) randomize(t);
        for (Snapshot &sc : scenes_) sc.defaults();
        active_scene_ = -1;
        drift_.settle(-1);
        project_name_[0] = 0;
        settings_.set("NAME", "");
        if (loader_.truncated()) {   // only a window of it was kept: say where it starts, of how long
            notice_.show(Line().add("FROM ").add(mm_ss(sample_first_, sample_.rate).text()).add(" OF ")
                             .add(mm_ss(loader_.file_frames(), sample_.rate).text()), 4000);
        } else {
            notice_.show("SAMPLE LOADED");
        }
    }
    // What came in is what there is to lose from here; the autosave brings back whether the last session had saved.
    unsaved_kept_ = incoming_autosave_ && !strcmp(settings_.text("UNSAVED"), "1");
    incoming_autosave_ = false;
    saved_digest_ = project_digest();
    unsaved_ = unsaved_kept_;
    if (engine_.global[kAutoplay]) enaga::clock::start();   // off: the transport stays as it was
    open_page(page_ == kBrowser || page_ == kMenu ? kOverview : page_);
}

bool Ceremony::save_project(const char *path) {
    if (!sample_.data) return false;
    const uint32_t n = write_project();
    return n && enaga::files::save(path, io_, n) == ENAGA_FILE_OK;
}

uint32_t Ceremony::write_project() {
    copy_text(project_->sample_path, sample_path_, sizeof project_->sample_path);
    project_->sample_first = sample_first_;
    for (int g = 0; g < kGlobalParamCount; g++) project_->global[g] = engine_.global[g];
    project_->current.capture(engine_);
    for (int i = 0; i < kScenes; i++) project_->scenes[i] = scenes_[i];
    project_->active_scene = active_scene_;
    return project_->write(io_, Project::kMaxBytes);
}

uint32_t Ceremony::project_digest() {   // FNV-1a
    const uint32_t n = write_project();
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++) h = (h ^ io_[i]) * 16777619u;
    return h;
}

// While a project or sample is coming in, what there is is about to go: nothing to say.
void Ceremony::check_unsaved() {
    if (!sample_.data || pending_project_ || loader_.busy()) return;
    unsaved_ = unsaved_kept_ || project_digest() != saved_digest_;
}

// A project's file in the data folder: <folder>/<name>.CMY.
void Ceremony::project_path(char *path, size_t size, const char *name) {
    copy_text(path, enaga::files::data_folder(), size);
    size_t n = strlen(path);
    copy_text(path + n, "/", size - n);
    copy_text(path + n + 1, name, size - n - 1);
    n = strlen(path);
    copy_text(path + n, ".CMY", size - n);
}

// SAVE PROJECT AS: over another project already on the card only once asked (this one's own name saves at once).
void Ceremony::save_as_asking(const char *name) {
    if (!sample_.data) { notice_.show("NOTHING TO SAVE"); return; }
    if (!name[0]) return;
    char path[ENAGA_FILE_PATH_MAX + 1];
    project_path(path, sizeof path, name);
    enaga::files::Info info;
    if (strcmp(name, project_name_) != 0 && enaga::files::info(path, info) == ENAGA_FILE_OK) {
        copy_text(pending_path_, name, sizeof pending_path_);
        asking_ = Ask::save_over;
        char message[48];                  // (more than a Line holds; the dialog copies it)
        copy_text(message, name, sizeof message);
        copy_text(message + strlen(message), " IS THERE\nSAVE OVER IT?", sizeof message - strlen(message));
        dialog_.open(message, "SAVE", "KEEP");
        return;
    }
    save_as(name);
}

void Ceremony::save_as(const char *name) {
    if (!sample_.data) { notice_.show("NOTHING TO SAVE"); return; }
    if (!name[0]) return;
    char path[ENAGA_FILE_PATH_MAX + 1];
    project_path(path, sizeof path, name);
    if (save_project(path)) {
        copy_text(project_name_, name, sizeof project_name_);
        settings_.set("NAME", project_name_);
        saved_digest_ = project_digest();
        unsaved_ = unsaved_kept_ = false;
        notice_.show("SAVED");
    } else {
        notice_.show("SAVE FAILED");
    }
}

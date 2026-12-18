// ceremony: BENCH, the load test on the file menu.
#include "app.hpp"

void Ceremony::bench_start() {
    open_page(kBench);
    bench_note_ = nullptr;
    if (take_.state() != Take::kIdle) { bench_note_ = "A TAKE IS RECORDING"; return; }
    if (loader_.busy() || pending_project_) { bench_note_ = "A SAMPLE IS LOADING"; return; }
    if (enaga::clock::source() != ENAGA_CLOCK_INTERNAL) { bench_note_ = "EXTERNAL CLOCK: CAN'T"; return; }
    if (!bench_meter_) bench_meter_ = new (std::nothrow) BenchMeter;
    if (!bench_saved_) bench_saved_ = new (std::nothrow) Project;
    if (!bench_project_) bench_project_ = new (std::nothrow) Project;
    if (!bench_data_ && engine_.sample_released()) {   // (not while a freed one is still being let go of)
        bench_data_ = new (std::nothrow) int16_t[2 * kBenchFrames];
        if (bench_data_) bench_fill(bench_data_, kBenchFrames);
    }
    if (!bench_meter_ || !bench_saved_ || !bench_project_ || !bench_data_) { bench_note_ = "NOT ENOUGH MEMORY"; return; }
    drop_cue();
    drop_seeps();
    if (enaga::clock::running()) enaga::clock::stop();
    for (int g = 0; g < kGlobalParamCount; g++) bench_saved_->global[g] = engine_.global[g];
    bench_saved_->current.capture(engine_);
    bench_feed_ = engine_.perform_feed;
    for (BenchResult &r : bench_results_) r = BenchResult{};
    bench_sample_.data = bench_data_;
    bench_sample_.frames = kBenchFrames;
    bench_sample_.channels = 2;
    bench_sample_.rate = 48000;
    engine_.set_sample(&bench_sample_);
    bench_case_ = 0;
    bench_step_ = BenchStep::apply;
}

void Ceremony::service_bench() {
    if (bench_free_ && engine_.sample_released()) { delete[] bench_data_; bench_data_ = nullptr; bench_free_ = false; }
    switch (bench_step_) {
    case BenchStep::off: return;
    case BenchStep::apply: {
        bench_project(bench_case_, *bench_project_, kBenchFrames);
        for (int g = 0; g < kGlobalParamCount; g++) engine_.global[g] = bench_project_->global[g];
        apply_snapshot(bench_project_->current, kBenchFrames);
        tempo_set_ = kBenchTempo;
        enaga::clock::set_tempo(float(kBenchTempo));
        perform_release_all();
        if (bench_case_ == kBenchMax) {
            for (int e = 0; e < kPerformEffects; e++) engine_.perform_pressure[e] = 127;
            engine_.perform_feed = 0;     // every track
            engine_.perform_reader = (kBenchHeld >> kBenchReader) & 1u ? kBenchReader : -1;
            engine_.perform_held = kBenchHeld;
        }
        enaga::clock::locate(0);
        enaga::clock::start();
        bench_step_ = BenchStep::settle;
        return;
    }
    case BenchStep::settle:
        if (enaga::clock::position() < kBenchBarTicks) return;
        bench_meter_->reset();
        bench_arm_ = 1;
        bench_step_ = BenchStep::measure;
        return;
    case BenchStep::measure:
        if (enaga::clock::position() < uint32_t(1 + kBenchBars) * kBenchBarTicks) return;
        bench_arm_ = 2;
        bench_step_ = BenchStep::closing;
        return;
    case BenchStep::closing:
        if (bench_arm_ != 3) return;
        bench_results_[bench_case_] = BenchResult::from(*bench_meter_);
        bench_arm_ = 0;
        enaga::clock::stop();
        if (++bench_case_ < kBenchCases) { bench_step_ = BenchStep::apply; return; }
        bench_finish();
        return;
    }
}

// CLR while it runs: the cases done are written, the rest SKIPPED.
void Ceremony::bench_stop() {
    bench_arm_ = 0;
    if (enaga::clock::running()) enaga::clock::stop();
    bench_finish();
}

void Ceremony::bench_finish() {
    char path[ENAGA_FILE_PATH_MAX + 1];
    copy_text(path, enaga::files::data_folder(), sizeof path);
    copy_text(path + strlen(path), "/BENCH.TXT", sizeof path - strlen(path));
    static char text[600];
    const int n = bench_report(text, int(sizeof text), bench_results_, kBenchBars, kBenchTempo);
    bench_note_ = enaga::files::save(path, text, uint32_t(n)) == ENAGA_FILE_OK ? "WRITTEN TO BENCH.TXT"
                                                                              : "NOT WRITTEN: NO CARD?";
    enaga::log(text);
    bench_restore();
}

// The user's sample and project back, as they were (the transport stopped).
void Ceremony::bench_restore() {
    bench_arm_ = 0;
    bench_step_ = BenchStep::off;
    perform_release_all();
    engine_.perform_feed = bench_feed_;
    engine_.set_sample(sample_.data ? &sample_ : nullptr);
    bench_free_ = true;   // the bench's sample, once the engine has let go of it
    for (int g = 0; g < kGlobalParamCount; g++) engine_.global[g] = bench_saved_->global[g];
    apply_snapshot(bench_saved_->current);
}

void Ceremony::draw_bench(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    const int top = kStageTop + 2;
    gfx::tiny(canvas, 0, top, "CASE", 5);
    gfx::tiny(canvas, 40, top, "PEAK", 5);
    gfx::tiny(canvas, 68, top, "MEAN", 5);
    gfx::tiny(canvas, 96, top, "P99", 5);
    const bool running = bench_step_ != BenchStep::off;
    const uint32_t pos = running ? enaga::clock::position() : 0;
    for (int c = 0; c < kBenchCases; c++) {
        const int y = top + 10 + c * 12;
        const BenchResult &r = bench_results_[c];
        const bool now = running && c == bench_case_;
        canvas.text(0, y, kBenchCaseNames[c], now || r.done ? 15 : 6);
        if (r.done) {
            const uint32_t v[3] = {r.peak, r.mean, r.p99};
            for (int k = 0; k < 3; k++)
                canvas.text(40 + 28 * k, y, Line().fixed(int(v[k]), 1), k == 0 ? 15 : 11);
        } else if (now) {   // the bars so far: the first, not measured, dim
            const int total = (1 + kBenchBars) * int(kBenchBarTicks);
            const int done = int(pos) < total ? int(pos) : total;
            gfx::dots(canvas, 40, y + 3, 84, 2, 3);
            for (int x = 0; x < done * 84 / total; x += 2)
                gfx::vline(canvas, 40 + x, y + 1, 5, x < 84 / (1 + kBenchBars) ? 7 : 13);
        } else {
            gfx::tiny(canvas, 40, y + 1, running ? "WAITING" : "-", 4);
        }
    }
    if (bench_note_) gfx::tiny(canvas, 0, top + 12 + kBenchCases * 12, bench_note_, 10);
    enaga::ui::hint_line(canvas, running ? "CLR: STOP" : "ANY KEY: BACK");
}

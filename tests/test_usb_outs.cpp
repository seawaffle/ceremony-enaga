// Out 1-8 to the computer: each track after its level and pan, with the transport fade, only while a computer
// records them. The stand-in host plays the computer (set_usb_outputs, usb_sent).
#include <enaga/testing.hpp>

#include <cmath>
#include <vector>

#include "../engine.hpp"
#include "../loops.h"

using namespace enaga::testing;
using namespace ceremony;

namespace {

// Main out for `frames` frames, a block at a time, each block ended for the USB Outs as Enaga does.
Buffer run(Engine &engine, size_t frames) {
    Buffer out(2 * frames);
    for (size_t at = 0; at < frames; at += ENAGA_BLOCK_FRAMES) {
        uint32_t n = uint32_t(frames - at < ENAGA_BLOCK_FRAMES ? frames - at : ENAGA_BLOCK_FRAMES);
        engine.render(nullptr, out.data() + 2 * at, n);
        end_usb_block(n);
    }
    return out;
}

double rms_of(const std::vector<float> &v, int channel) {
    double sum = 0;
    size_t count = 0;
    for (size_t i = size_t(channel); i < v.size(); i += 2, count++) sum += double(v[i]) * v[i];
    return count ? std::sqrt(sum / double(count)) : 0.0;
}

}  // namespace

int main() {
    Checks t;

    // One second of a stereo sine at 440 Hz, quiet enough that the master's soft clip stays linear.
    const uint32_t length = 48000;
    std::vector<int16_t> data(2 * length);
    for (uint32_t i = 0; i < length; i++)
        data[2 * i] = data[2 * i + 1] = int16_t(3000.0 * std::sin(2.0 * M_PI * 440.0 * i / 48000.0));
    Sample sample;
    sample.data = data.data();
    sample.frames = length;
    sample.channels = 2;
    sample.rate = 48000;

    static Engine engine;
    engine.init();
    engine.set_sample(&sample);
    for (int k = 0; k < kTracks; k++) {   // every track drones the whole sample, no sends
        engine.track[k].segment_start = 0;
        engine.track[k].segment_end = length;
        engine.track[k].segment_serial = engine.track[k].segment_serial + 1;
        engine.track[k].values[kDelaySend] = 0;
        engine.track[k].values[kReverbSend] = 0;
    }
    run_clock(120.0f);

    // No computer recording: nothing reaches the Outs.
    run(engine, frames(0.1));
    size_t sent = 0;
    for (int out = 1; out <= kTracks; out++) sent += usb_sent(out).size();
    t.check("nothing sent while no computer records", sent == 0);

    // A computer records all 18 channels: every track on its own Out.
    set_usb_outputs(ENAGA_USB_OUTPUTS);
    clear_host();
    const size_t n = frames(0.5);
    Buffer main = run(engine, n);
    std::vector<float> outs[kTracks + 1];
    for (int out = 1; out <= kTracks; out++) {
        outs[out] = usb_sent(out);
        t.check("each Out has every frame", outs[out].size() == 2 * n);
        t.above("each Out carries its track", rms_of(outs[out], 0), 0.01);
    }

    // The Outs sum to the main mix once through the master's DC blocker and soft clip (no sends, master 100 %).
    {
        std::vector<float> sum(2 * n, 0.0f);
        for (int out = 1; out <= kTracks; out++)
            for (size_t i = 0; i < 2 * n; i++) sum[i] += outs[out][i];
        for (int c = 0; c < 2; c++) {
            std::vector<float> ch(n);
            for (size_t i = 0; i < n; i++) ch[i] = sum[2 * i + size_t(c)];
            float state[2] = {};
            for (size_t at = 0; at < n; at += ENAGA_BLOCK_FRAMES)
                cer_dc_block(ch.data() + at, int(n - at < ENAGA_BLOCK_FRAMES ? n - at : ENAGA_BLOCK_FRAMES), state);
            for (size_t i = 0; i < n; i++) sum[2 * i + size_t(c)] = enaga::dsp::soft_clip(ch[i]);
        }
        double diff = 0, ref = 0;
        for (size_t i = 2 * frames(0.1); i < 2 * n; i++) {   // past the smoothers' start
            diff += double(sum[i] - main[i]) * (sum[i] - main[i]);
            ref += double(main[i]) * main[i];
        }
        t.below("the Outs add up to the main mix", std::sqrt(diff / ref), 1e-4);
    }

    // Post-fader: track 1 panned hard left leaves Out 1's right silent; track 2 at level 0 is silent; a muted
    // track 3 sends nothing, so its Out is silent.
    engine.track[0].values[kPan] = -100;
    engine.track[1].values[kLevel] = 0;
    engine.track[2].mute = true;
    run(engine, frames(0.2));   // the 20 ms smoothers settle
    clear_host();
    run(engine, frames(0.2));
    t.above("Out 1 left carries track 1", rms_of(usb_sent(1), 0), 0.01);
    t.below("Out 1 right is silent with track 1 panned left", rms_of(usb_sent(1), 1), 1e-4);
    t.below("Out 2 is silent with track 2 at level 0", rms_of(usb_sent(2), 0), 1e-4);
    t.below("a muted track's Out is silent", peak(usb_sent(3)), 1e-9);
    t.above("an untouched track still sends", rms_of(usb_sent(4), 0), 0.01);

    // Transport stopped: once the 5 ms fade is done, the Outs are silent (drones keep running, unheard).
    stop_clock();
    run(engine, frames(0.05));
    clear_host();
    Buffer stopped = run(engine, frames(0.1));
    double loudest = 0;
    for (int out = 1; out <= kTracks; out++) loudest = std::fmax(loudest, peak(usb_sent(out)));
    t.below("the Outs are silent while stopped", loudest, 1e-9);
    t.below("main is silent while stopped", peak(stopped), 1e-6);

    return t.finish();
}

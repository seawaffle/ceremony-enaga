#include "drift.hpp"

namespace ceremony {

float drift_seconds(int drift) { return 480.0f * enaga::dsp::exp2(float(drift - 1) * (-6.9f / 99.0f)); }

void Drift::settle(int cell) {
    place_ = cell >= 0 && cell < kCells ? cell : int(random_.next() >> 28);
    for (int t = 0; t < kWalkers; t++) { at_[t] = place_; going_[t] = -1; }
    release();
    left_ = wait();
}

int Drift::together() const {
    for (int t = 1; t < kWalkers; t++) if (at_[t] != at_[0]) return -1;
    return at_[0];
}

// A wait as chance spaces them (exponential, 1 on average).
float Drift::wait() {
    const float u = random_.unipolar();
    return -0.6931f * enaga::dsp::log2(u < 0.001f ? 0.001f : u);
}

int Drift::beside(int cell) {
    const int x = cell % kWide, y = cell / kWide;
    int next[4], n = 0;
    if (x > 0) next[n++] = cell - 1;
    if (x < kWide - 1) next[n++] = cell + 1;
    if (y > 0) next[n++] = cell - kWide;
    if (y < kCells / kWide - 1) next[n++] = cell + kWide;
    return next[random_.next() % uint32_t(n)];
}

bool Drift::step(uint32_t now, int drift, int stray, uint32_t can, int &track) {
    uint32_t gone = now - last_;
    last_ = now;
    if (gone > 250) gone = 250;   // the app was busy (a file), or this is the first
    int free[kWalkers], count = 0;
    for (int t = 0; t < kWalkers; t++)
        if (((can >> t) & 1u) && going_[t] < 0 && !held(t, now)) free[count++] = t;
    if (drift <= 0 || !count) return false;
    left_ -= float(gone) * 0.001f * float(count) / drift_seconds(drift);
    if (left_ > 0.0f) return false;
    left_ = wait();

    if (random_.unipolar() * 100.0f < float(stray)) {          // its own way
        track = free[random_.next() % uint32_t(count)];
        going_[track] = beside(at_[track]);
        return true;
    }
    int behind[kWalkers], n = 0;
    for (int k = 0; k < count; k++) if (at_[free[k]] != place_) behind[n++] = free[k];
    if (!n) {                                        // all here: on to the next place, once nobody is still coming
        for (int t = 0; t < kWalkers; t++) if (((can >> t) & 1u) && going_[t] == place_) return false;
        place_ = beside(place_);
        for (int k = 0; k < count; k++) if (at_[free[k]] != place_) behind[n++] = free[k];
        if (!n) return false;
    }
    track = behind[random_.next() % uint32_t(n)];
    going_[track] = place_;
    return true;
}

}  // namespace ceremony

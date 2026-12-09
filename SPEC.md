# ceremony behaviour (extracted from ~/workspace/ceremony/src, 2026-11-22)

Signal chain per track: sample read (linear interp) -> SRR -> bitcrush -> overdrive(+tone tilt) -> 4-pole filter
-> [FX slots: deferred; v1 uses shared delay/reverb sends] -> level x equal-power pan -> sum -> master -> clip -> transport fade.
Inaudible tracks (muted / not soloed while any solo) are skipped entirely (playhead + mods don't advance).
Only level/pan smoothed (20 ms one-pole).

## Track params (range, default)
Level 0-1 (0.5); Pan -1..1 (0); Speed -2..2 (1); Decimation 100-48000 Hz log (48000 = bypass);
Bits 1-16 (16 = bypass, input still clamped +-1); Overdrive 0-1 (0); Tone 0-1 (0.5);
Cutoff 50-15000 Hz log (15000); Resonance 0-1 (0); Filter LP/HP/BP; Mode Drone/Sequence (Drone);
Division (index: 0 Q,1 8th,2 16th,3 whole,4 half,5 Q.,6 8th.,7 8T,8 16T; default 8th; display order
1/1,1/2,1/4,1/4D,1/8,1/8D,1/8T,1/16,1/16T); Perlin X,Y 0-1 (window = round(x*60)); Threshold 0-1 (0.5);
Scale 0.01-0.5 (0.1), grid seed 42+track, value=(perlin(x*s,y*s)+1)/2 on 64x64.

## Filter
RBJ biquad x2 cascade (24 dB), s = 1+3*res, Q1 = 0.54 s, Q2 = 1.31 s.

## Overdrive (a = drive, d = 1+9a)
x1 = x*d + 0.15a; x2 = x1 + a*((x1 - x1^3/3) - x1); y = tanh(0.75 x2) if x2>0 else tanh(1.25 x2);
y *= 1/(1+0.1(d-1)); tilt: c = exp(-2pi*800/sr); lp = c lp + (1-c) y; hp = y-lp; out = lp*2(1-tone) + hp*2 tone.
Never bypassed.

## Bitcrusher (b bits)
clamp +-1; L=2^b; c=((16-b)/15)^2*0.4; mu=255c; v=sgn ln(1+mu|x|)/ln(1+mu); q=floor((v+1)/2*L)/L*2-1;
out=sgn((1+mu)^|q|-1)/mu clamped.

## SRR
target=clamp(rate,100,sr), bypass >= sr; hold=sr/target; j=(1-target/sr)^2*0.3; counter+=1; if counter >= hold +
j*heldL*hold: sample, counter-=hold. Smooth: lp += k(held-lp), k=clamp(3 target/sr, .5, 1).

## Modulators (4/track, targets only own track)
Types Wave, Turing, EnvFollow. Params: Shape (Sine,Tri,Saw,Square,ExpDecay,Drift) | Sync Off/Tempo/Trig |
Rate 0.01-20 Hz (1) | Division 1/32,1/16,1/8,1/4,1/2,1,2,4 bars (default 1/2) | Fold 0-1 (0) | Warp 0-1 (0.5) |
Probability (1) | Smooth (0) | Length 2-16 (8) | Scale Off,Chrom,Maj,Min,PentMaj,PentMin | Range bi/uni | Source track.
Wave: phase += rate/sr; warp p' = p<w ? p/w*.5 : .5+(p-w)/(1-w)*.5 (w clamp .01-.99); shapes sin, tri(4p fold),
saw 2p-1, square, 2exp(-4p)-1, drift = Catmull-Rom over random points (new point each wrap);
fold: x*(1+4a) reflected at +-1; unipolar (x+1)/2.
Turing: one step per cycle; step=(step+1)%len; with prob p replace value by random -1..1 (scale-quantized:
s=(v+1)/2*12 snap to scale degree, v'=deg/12*2-1); smooth: linear glide over smooth*(sr/rate) samples;
register u16 seed -> 16 values via xorshift32 (0 -> 0xACE1), v = x/u32max*2-1.
EnvFollow: RMS of source track post-gain (prev block); attack 20 ms, release 150 ms; out = env*2-1.
Tempo sync: rate = bpm/(60*qn), free-running phase. Trig: Wave one-shot reset on each fired trigger (hold at p=1);
Turing steps per fired trigger.
Assignment: each target holds at most one mod + depth -1..1. Applied additively in native units:
offset = raw*depth*(max-min)/2 (log targets in log space), clamped.
Modulatable: level, pan, speed, decimation, bits, drive, tone, cutoff, reso, X, Y, threshold (not scale).

## Randomize (per track; on sample load all)
Relative: min=frames/min_div, max=frames/max_div; size uniform, start uniform in [0, frames-size].
mode 50/50; division uniform over 9; step reset. Segment steps relative [1/256,1/128,1/64,1/32,1/16]
(min idx 1, max idx 3) or absolute [10,25,50,100,250,500,1000,2000] ms.

## Sequencing / swing
Step advance THEN evaluate (first tick after reset evaluates step 1). Trigger restarts segment at start (end if
speed<0), DSP reset (not reverb), trig-synced mods fire. Phase wraps per bar (4 qn), so dotted divisions restart
each bar. Swing 50-80: offbeats (odd subdivision index from bar start) late by (s-50)/50 * period/2; only
half/quarter/8th/16th.

## Project
BPM 20-300 (120); swing 50-80 (50); master 0-1 (1, not saved). Transport: 5 ms fade, clock/mods keep running.

## Scenes
12 slots; snapshot of all track params, mute/solo, segment bounds, mods + routing. Recall = instant snap:
segment reset, sequence tracks idle, DSP reset incl reverb, smoothers snapped, LFO phases kept.

## Mixer
equal-power pan angle=(pan+1)pi/4. Solo overrides mute.

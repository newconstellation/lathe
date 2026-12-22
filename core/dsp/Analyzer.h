// Programme analyser: one pass over the master produces
//  - a loudness map (momentary and short-term LUFS every 100 ms, peak, RMS and correlation per
//    100 ms, peak-to-loudness over time) and a spectrogram (third-octave bands every 0.5 s),
//  - per-track statistics (integrated LUFS, LRA, true peak, sample peak, peak-to-loudness, DC,
//    correlation, low-end correlation, balance, head and tail silence, gap noise, tonal balance),
//  - a problem list: clipping runs, true-peak overs, DC offset, phase (anti-correlation), dropouts
//    (digital silence inside a track), heavy limiting, a pinned limiter, low end out of phase,
//    left / right imbalance, abrupt starts and ends, and noise in the gaps.
// addAlbumNotes() then compares the tracks with each other (and with reference tracks).
#pragma once

#include "Meters.h"
#include "Scope.h"

#include <cmath>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lathe::dsp {

struct LoudnessMap {
    double hopSec = 0.1;
    // One value per hop; -inf as -200. plr: the loudest peak of the last 3 s against the
    // short-term loudness (how hard the peaks are held down, moment by moment).
    std::vector<float> momentary, shortTerm, peakDb, rmsDb, correlation, plr;
    double valueAt(const std::vector<float>& v, double sec) const;
    // Spectrogram: `specBands` levels (dB, mid channel) per frame of `specHopSec`.
    double specHopSec = 0.5;
    int specBands = 0;
    std::vector<float> spec;
    std::vector<double> specCentres;   // Hz
};

struct Problem {
    enum Kind { Clip, TruePeak, DcOffset, Phase, Dropout, Dense, Pinned, LowPhase, Imbalance, AbruptStart, AbruptEnd, GapNoise,
                Repeat, Click, Source, Outlier };
    Kind kind;
    double start = 0, end = 0;   // seconds
    int track = 0;               // 1-based, 0 = outside tracks
    double value = 0;            // kind-specific (samples clipped, dBTP, DC %, correlation, ms, dB)
    bool severe = false;         // error vs warning
    std::string text;            // when set, the description (findings made outside this analyser)
    std::string describe() const;
    // Stays the same when the same finding is found again, so a dismissal sticks.
    std::string key() const;
};

struct TrackStats {
    double start = 0, end = 0;
    double lufs = -INFINITY, lra = 0, truePeakDb = -INFINITY, samplePeakDb = -INFINITY;
    double dcPercent = 0, minCorrelation = 1, avgCorrelation = 1;
    int64_t clippedSamples = 0;
    double plrDb = 0;                 // true peak minus integrated loudness
    double pinnedSec = 0;             // time spent within 0.3 dB of the track's own peak ceiling
    double lowCorrelation = 1;        // below 150 Hz, average over the loud passages
    double balanceDb = 0;             // left minus right, RMS
    double headSilence = 0, tailSilence = 0;   // seconds quieter than -45 dBFS at each end
    double gapNoiseDb = -INFINITY;    // level of the quiet ends that aren't digital silence
    std::vector<float> bandsDb;       // octave-band tonal balance (mid channel, average power)
};

struct AnalysisResult {
    double rate = 44100, length = 0;
    double offset = 0;                // where the analysed stretch starts on the timeline (s)
    double lufs = -INFINITY, lra = 0, truePeakDb = -INFINITY, samplePeakDb = -INFINITY, maxShortTerm = -INFINITY;
    LoudnessMap map;
    std::vector<TrackStats> tracks;
    std::vector<double> bandCentres;  // Hz, for TrackStats::bandsDb and bandsDb
    std::vector<float> bandsDb;       // the whole programme's tonal balance
    std::vector<Problem> problems;
    std::string summary() const;
    // Moves every time by `sec` (an In-Out analysis is made from 0 and then placed).
    void shift(double sec);
};

// Tonal balance in three numbers, against the mids (250 Hz - 2 kHz): low end (below 150 Hz)
// and top end (4 kHz and up), dB. NaN when there is nothing to measure.
struct Tilt { double low = NAN, top = NAN; };
Tilt tiltOf(const std::vector<float>& bandsDb, const std::vector<double>& centres);

// What a reference track measured, for the album comparison.
struct ReferenceProfile {
    std::string name;
    double lufs = -INFINITY, plrDb = 0;
    std::vector<float> bandsDb;
};

// Compares each track with the rest of the album (and with the references' average, if any):
// loudness, density and tonal balance well away from the others become Outlier findings.
void addAlbumNotes(AnalysisResult& r, const std::vector<ReferenceProfile>& refs = {});

struct AnalyzerSettings {
    double truePeakWarnDb = -1.0;    // above this: warning
    double truePeakErrorDb = 0.0;    // above this: error
    int clipRun = 3;                 // consecutive full-scale samples counted as a clip
    double dcWarnPercent = 0.1;      // |mean| as % of full scale
    double phaseWarn = -0.2;         // 400 ms correlation below this (on non-quiet audio)
    double dropoutMs = 10.0;         // exact digital silence inside a track
    double trackEdgeIgnoreSec = 0.5; // silence near track edges isn't a dropout
    double denseWarnPlr = 6.0;       // peak-to-loudness below this: heavily limited
    double denseErrorPlr = 4.0;
    double pinnedRunSec = 3.0;       // held at the ceiling this long without a break
    double lowPhaseWarn = 0.0;       // low-end (below 150 Hz) correlation below this, on loud passages
    double imbalanceWarnDb = 1.5;    // left / right RMS difference
    double abruptLevel = 0.01;       // a jump between digital silence and this level (-40 dBFS)
    double gapNoiseWarnDb = -60.0;   // noise in a quiet track end louder than this
};

class ProgramAnalyzer {
public:
    // trackRanges: [start, end) seconds per CD track.
    void prepare(double rate, const std::vector<std::pair<double, double>>& trackRanges, AnalyzerSettings s = {});
    void process(const double* l, const double* r, int n);
    AnalysisResult finish();

private:
    void endHop();
    void flushPhaseWindow();
    void flushChunk();
    int trackAt(double sec) const;
    void addProblem(Problem p);
    void flushLowWindow();
    void finishTracks();

    AnalyzerSettings s_;
    double rate_ = 44100;
    int64_t pos_ = 0;
    int hopLen_ = 4410, inHop_ = 0;
    LoudnessMeter whole_;
    std::vector<std::unique_ptr<LoudnessMeter>> perTrack_;
    std::vector<TrackStats> stats_;
    std::vector<double> dcSum_;
    std::vector<int64_t> trackSamples_;
    std::vector<double> corrSum_;
    std::vector<int> corrCount_;
    std::vector<float> hopBufL_, hopBufR_;
    TruePeak tpL_, tpR_;
    float hopPeak_ = 0;
    // clip run tracking per channel
    int run_[2] = {0, 0};
    int64_t runStart_[2] = {0, 0};
    // dropout tracking
    int64_t zeroRun_ = 0, zeroStart_ = 0;
    // phase window (400 ms)
    double pLL_ = 0, pRR_ = 0, pLR_ = 0;
    int pN_ = 0, pLen_ = 17640;
    // low end (150 Hz low-pass) correlation, 400 ms windows
    struct Lp { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {0, 0}, z2[2] = {0, 0}; } lp_;
    double lLL_ = 0, lRR_ = 0, lLR_ = 0;
    int lN_ = 0;
    std::vector<double> lowCorrSum_;
    std::vector<int> lowCorrCount_;
    std::vector<double> sqL_, sqR_;   // per track, for balance
    // abrupt edges
    double lastAmp_ = 0, ampBeforeZeros_ = 0;
    bool abruptEndPending_ = false;
    // hop RMS / correlation
    double hLL_ = 0, hRR_ = 0, hLR_ = 0, hPeak_ = 0;
    std::vector<float> hopSamplePeakDb_;   // per hop, for a pinned limiter
    // spectra
    SpectrumAnalyzer whole3_;                                  // third-octave, for the spectrogram
    std::vector<std::unique_ptr<SpectrumAnalyzer>> trackSpec_;   // octave, per track
    SpectrumAnalyzer wholeOct_;
    int hopsSinceSpec_ = 0;
    std::vector<std::pair<double, double>> ranges_;
    size_t curTrack_ = 0;
    int chunkTrack_ = -1;
    std::vector<float> chunkL_, chunkR_;
    AnalysisResult res_;
};

}  // namespace lathe::dsp

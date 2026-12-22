#include "Analyzer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lathe::dsp {

namespace {
constexpr float kFullScale = 0.99997f;   // within 1 LSB of 16-bit full scale
inline float toDb(double lin) { return lin > 0 ? float(20.0 * std::log10(lin)) : -200.0f; }
inline float lufsOrFloor(double v) { return std::isfinite(v) ? float(v) : -200.0f; }

std::string timeStr(double sec) {
    char b[32];
    int m = int(sec / 60);
    std::snprintf(b, sizeof b, "%02d:%05.2f", m, sec - m * 60);
    return b;
}
}  // namespace

double LoudnessMap::valueAt(const std::vector<float>& v, double sec) const {
    if (v.empty()) return -200;
    auto i = size_t(std::clamp(sec / hopSec, 0.0, double(v.size() - 1)));
    return v[i];
}

std::string Problem::describe() const {
    if (!text.empty()) return text;
    char b[200];
    switch (kind) {
        case Clip: std::snprintf(b, sizeof b, "Clipping: %d consecutive full-scale samples", int(value)); break;
        case TruePeak: std::snprintf(b, sizeof b, "True peak %+.2f dBTP", value); break;
        case DcOffset: std::snprintf(b, sizeof b, "DC offset %.2f %% of full scale", value); break;
        case Phase: std::snprintf(b, sizeof b, "Out of phase: L/R correlation %.2f", value); break;
        case Dropout: std::snprintf(b, sizeof b, "Dropout: %.0f ms of digital silence inside the track", value); break;
        case Dense: std::snprintf(b, sizeof b, "Heavily limited: peak-to-loudness only %.1f dB", value); break;
        case Pinned: std::snprintf(b, sizeof b, "Limiter held at the ceiling for %.1f s without a break", value); break;
        case LowPhase: std::snprintf(b, sizeof b, "Low end out of phase (below 150 Hz): correlation %.2f, thins out in mono and on vinyl", value); break;
        case Imbalance: std::snprintf(b, sizeof b, "Left / right imbalance: %s side %.1f dB louder", value > 0 ? "left" : "right", std::abs(value)); break;
        case AbruptStart: std::snprintf(b, sizeof b, "Abrupt start: jumps from silence to %.0f dBFS with no fade (may click)", value); break;
        case AbruptEnd: std::snprintf(b, sizeof b, "Abrupt end: cuts from %.0f dBFS to silence with no fade (may click)", value); break;
        case GapNoise: std::snprintf(b, sizeof b, "Noise in the quiet end of the track: %.0f dBFS", value); break;
        case Repeat: std::snprintf(b, sizeof b, "Repeated audio (a recording fault)"); break;
        case Click: std::snprintf(b, sizeof b, "Click"); break;
        case Source: std::snprintf(b, sizeof b, "Source file"); break;
        case Outlier: std::snprintf(b, sizeof b, "Unlike the rest of the album"); break;
    }
    return b;
}

std::string Problem::key() const {
    char b[96];
    std::snprintf(b, sizeof b, "%d:%d:%lld%s", int(kind), track, (long long) std::llround(start * 10.0), kind == Outlier ? (value > 1.5 ? "r" : "a") : "");
    return b;
}

void AnalysisResult::shift(double sec) {
    offset += sec;
    for (auto& t : tracks) { t.start += sec; t.end += sec; }
    for (auto& p : problems) { p.start += sec; p.end += sec; }
}

Tilt tiltOf(const std::vector<float>& db, const std::vector<double>& c) {
    Tilt t;
    auto mean = [&](double lo, double hi) {
        double sum = 0;
        int n = 0;
        for (size_t i = 0; i < db.size() && i < c.size(); ++i)
            if (c[i] >= lo && c[i] < hi && db[i] > -150) { sum += std::pow(10.0, db[i] / 10.0); ++n; }
        return n ? 10.0 * std::log10(sum / n) : NAN;
    };
    const double mid = mean(250, 2100), low = mean(20, 150), top = mean(3900, 20000);
    if (std::isfinite(mid)) {
        if (std::isfinite(low)) t.low = low - mid;
        if (std::isfinite(top)) t.top = top - mid;
    }
    return t;
}

namespace {
double median(std::vector<double> v) {
    v.erase(std::remove_if(v.begin(), v.end(), [](double x) { return !std::isfinite(x); }), v.end());
    if (v.empty()) return NAN;
    std::sort(v.begin(), v.end());
    return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
}  // namespace

void addAlbumNotes(AnalysisResult& r, const std::vector<ReferenceProfile>& refs) {
    std::vector<double> lufs, plr, low, top;
    for (auto& t : r.tracks) {
        if (t.end - t.start < 20.0 || !std::isfinite(t.lufs) || t.lufs < -60) continue;   // short or silent tracks don't set the norm
        auto tt = tiltOf(t.bandsDb, r.bandCentres);
        lufs.push_back(t.lufs);
        plr.push_back(t.plrDb);
        low.push_back(tt.low);
        top.push_back(tt.top);
    }
    const bool album = lufs.size() >= 3;
    const double mL = median(lufs), mP = median(plr), mLow = median(low), mTop = median(top);
    // The references' average, if any were measured.
    double rL = NAN, rP = NAN, rLow = NAN, rTop = NAN;
    {
        std::vector<double> a, b, c, d;
        for (auto& f : refs) {
            if (!std::isfinite(f.lufs)) continue;
            auto tt = tiltOf(f.bandsDb, r.bandCentres);
            a.push_back(f.lufs);
            b.push_back(f.plrDb);
            c.push_back(tt.low);
            d.push_back(tt.top);
        }
        rL = median(a); rP = median(b); rLow = median(c); rTop = median(d);
    }
    char buf[400];
    for (size_t i = 0; i < r.tracks.size(); ++i) {
        auto& t = r.tracks[i];
        if (t.end - t.start < 20.0 || !std::isfinite(t.lufs) || t.lufs < -60) continue;
        auto tt = tiltOf(t.bandsDb, r.bandCentres);
        std::string album_, ref_;
        auto add = [](std::string& s, const char* part) { if (!s.empty()) s += ", "; s += part; };
        if (album) {
            if (std::abs(t.lufs - mL) >= 2.0) { std::snprintf(buf, sizeof buf, "%.1f LU %s", std::abs(t.lufs - mL), t.lufs > mL ? "louder" : "quieter"); add(album_, buf); }
            if (std::abs(t.plrDb - mP) >= 3.0) { std::snprintf(buf, sizeof buf, "%s (peak-to-loudness %.1f dB against %.1f)", t.plrDb < mP ? "denser" : "more open", t.plrDb, mP); add(album_, buf); }
            if (std::isfinite(tt.low) && std::isfinite(mLow) && std::abs(tt.low - mLow) >= 2.5) { std::snprintf(buf, sizeof buf, "%.1f dB %s low end", std::abs(tt.low - mLow), tt.low > mLow ? "more" : "less"); add(album_, buf); }
            if (std::isfinite(tt.top) && std::isfinite(mTop) && std::abs(tt.top - mTop) >= 2.5) { std::snprintf(buf, sizeof buf, "%.1f dB %s", std::abs(tt.top - mTop), tt.top > mTop ? "brighter" : "darker"); add(album_, buf); }
        }
        if (std::isfinite(rL)) {
            if (std::abs(t.lufs - rL) >= 2.0) { std::snprintf(buf, sizeof buf, "%.1f LU %s", std::abs(t.lufs - rL), t.lufs > rL ? "louder" : "quieter"); add(ref_, buf); }
            if (std::isfinite(rP) && std::abs(t.plrDb - rP) >= 3.0) { std::snprintf(buf, sizeof buf, "%s", t.plrDb < rP ? "denser" : "more open"); add(ref_, buf); }
            if (std::isfinite(tt.low) && std::isfinite(rLow) && std::abs(tt.low - rLow) >= 2.5) { std::snprintf(buf, sizeof buf, "%.1f dB %s low end", std::abs(tt.low - rLow), tt.low > rLow ? "more" : "less"); add(ref_, buf); }
            if (std::isfinite(tt.top) && std::isfinite(rTop) && std::abs(tt.top - rTop) >= 2.5) { std::snprintf(buf, sizeof buf, "%.1f dB %s", std::abs(tt.top - rTop), tt.top > rTop ? "brighter" : "darker"); add(ref_, buf); }
        }
        if (!album_.empty()) {
            Problem p{Problem::Outlier, t.start, t.start, int(i) + 1, 0, false};
            p.text = "Unlike the rest of the album: " + album_;
            p.value = 1;
            r.problems.push_back(p);
        }
        if (!ref_.empty()) {
            Problem p{Problem::Outlier, t.start, t.start, int(i) + 1, 0, false};
            p.text = "Against the reference" + std::string(refs.size() > 1 ? "s" : "") + ": " + ref_;
            p.value = 2;
            p.end = t.start + 0.01;   // (keeps its key apart from the album note)
            r.problems.push_back(p);
        }
    }
    std::stable_sort(r.problems.begin(), r.problems.end(), [](const Problem& a, const Problem& b) { return a.start < b.start; });
}

void ProgramAnalyzer::prepare(double rate, const std::vector<std::pair<double, double>>& ranges, AnalyzerSettings s) {
    s_ = s;
    rate_ = rate;
    ranges_ = ranges;
    pos_ = 0;
    hopLen_ = std::max(1, int(std::lround(rate * 0.1)));
    pLen_ = std::max(1, int(std::lround(rate * 0.4)));
    inHop_ = 0;
    whole_.prepare(rate, 2);
    perTrack_.clear();
    stats_.assign(ranges.size(), {});
    for (size_t i = 0; i < ranges.size(); ++i) {
        perTrack_.push_back(std::make_unique<LoudnessMeter>());
        perTrack_.back()->prepare(rate, 2);
        stats_[i].start = ranges[i].first;
        stats_[i].end = ranges[i].second;
    }
    dcSum_.assign(ranges.size() * 2, 0.0);
    trackSamples_.assign(ranges.size(), 0);
    corrSum_.assign(ranges.size(), 0.0);
    corrCount_.assign(ranges.size(), 0);
    hopBufL_.assign(size_t(hopLen_), 0.f);
    hopBufR_.assign(size_t(hopLen_), 0.f);
    tpL_.prepare(rate);
    tpR_.prepare(rate);
    {   // 150 Hz Butterworth low-pass
        const double w0 = 2.0 * 3.14159265358979323846 * 150.0 / rate, cw = std::cos(w0), al = std::sin(w0) / (2.0 * 0.7071067811865476);
        const double a0 = 1 + al;
        lp_ = {};
        lp_.b0 = (1 - cw) / 2 / a0; lp_.b1 = (1 - cw) / a0; lp_.b2 = (1 - cw) / 2 / a0;
        lp_.a1 = -2 * cw / a0; lp_.a2 = (1 - al) / a0;
    }
    lLL_ = lRR_ = lLR_ = 0;
    lN_ = 0;
    lowCorrSum_.assign(ranges.size(), 0.0);
    lowCorrCount_.assign(ranges.size(), 0);
    sqL_.assign(ranges.size(), 0.0);
    sqR_.assign(ranges.size(), 0.0);
    lastAmp_ = ampBeforeZeros_ = 0;
    abruptEndPending_ = false;
    hLL_ = hRR_ = hLR_ = hPeak_ = 0;
    hopSamplePeakDb_.clear();
    whole3_.prepare(rate, rate > 60000 ? 13 : 12, 3);
    wholeOct_.prepare(rate, rate > 60000 ? 14 : 13, 1);
    trackSpec_.clear();
    for (size_t i = 0; i < ranges.size(); ++i) {
        trackSpec_.push_back(std::make_unique<SpectrumAnalyzer>());
        trackSpec_.back()->prepare(rate, rate > 60000 ? 14 : 13, 1);
    }
    hopsSinceSpec_ = 0;
    run_[0] = run_[1] = 0;
    zeroRun_ = 0;
    pLL_ = pRR_ = pLR_ = 0;
    pN_ = 0;
    res_ = {};
    res_.rate = rate;
    res_.map.hopSec = double(hopLen_) / rate;
    res_.map.specHopSec = res_.map.hopSec * 5;
    res_.map.specCentres = whole3_.bands().centre;
    res_.map.specBands = whole3_.bands().size();
    res_.bandCentres = wholeOct_.bands().centre;
    curTrack_ = 0;
    chunkTrack_ = -1;
    chunkL_.clear();
    chunkR_.clear();
    chunkL_.reserve(4096);
    chunkR_.reserve(4096);
}

int ProgramAnalyzer::trackAt(double sec) const {
    for (size_t i = 0; i < ranges_.size(); ++i)
        if (sec >= ranges_[i].first && sec < ranges_[i].second) return int(i) + 1;
    return 0;
}

void ProgramAnalyzer::addProblem(Problem p) {
    p.track = trackAt(p.start);
    // Merge with the previous problem of the same kind if they touch.
    if (!res_.problems.empty()) {
        auto& last = res_.problems.back();
        if (p.kind == Problem::Clip && last.kind == Problem::Clip && std::abs(p.start - last.start) < 0.01) {
            last.value = std::max(last.value, p.value);   // same clip on both channels: one entry
            last.end = std::max(last.end, p.end);
            last.severe = last.severe || p.severe;
            return;
        }
        if (last.kind == p.kind && p.start - last.end < 0.5 && (p.kind == Problem::TruePeak || p.kind == Problem::Phase || p.kind == Problem::LowPhase)) {
            last.end = p.end;
            last.value = p.kind == Problem::TruePeak ? std::max(last.value, p.value) : std::min(last.value, p.value);
            last.severe = last.severe || p.severe;
            return;
        }
    }
    res_.problems.push_back(p);
}

void ProgramAnalyzer::flushChunk() {
    if (chunkTrack_ >= 0 && !chunkL_.empty()) {
        const float* ch[2] = {chunkL_.data(), chunkR_.data()};
        perTrack_[size_t(chunkTrack_)]->process(ch, int(chunkL_.size()));
        trackSpec_[size_t(chunkTrack_)]->process(chunkL_.data(), chunkR_.data(), int(chunkL_.size()));
    }
    chunkL_.clear();
    chunkR_.clear();
}

void ProgramAnalyzer::endHop() {
    const float* ch[2] = {hopBufL_.data(), hopBufR_.data()};
    whole_.process(ch, inHop_);
    float tp = std::max(tpL_.process(hopBufL_.data(), inHop_), tpR_.process(hopBufR_.data(), inHop_));
    float tpDb = toDb(tp);
    res_.map.momentary.push_back(lufsOrFloor(whole_.momentaryLufs()));
    res_.map.shortTerm.push_back(lufsOrFloor(whole_.shortTermLufs()));
    res_.map.peakDb.push_back(tpDb);
    {
        const double ms = (hLL_ + hRR_) / (2.0 * std::max(1, inHop_));
        res_.map.rmsDb.push_back(ms > 0 ? float(10.0 * std::log10(ms)) : -200.0f);
        res_.map.correlation.push_back(hLL_ > 1e-9 && hRR_ > 1e-9 ? float(hLR_ / std::sqrt(hLL_ * hRR_)) : 1.0f);
        hopSamplePeakDb_.push_back(toDb(hPeak_));
        hLL_ = hRR_ = hLR_ = hPeak_ = 0;
    }
    whole3_.process(hopBufL_.data(), hopBufR_.data(), inHop_);
    wholeOct_.process(hopBufL_.data(), hopBufR_.data(), inHop_);
    if (++hopsSinceSpec_ >= 5) {
        hopsSinceSpec_ = 0;
        for (double v : whole3_.fastDb(0)) res_.map.spec.push_back(float(std::max(-150.0, v)));
    }
    double hopEnd = double(pos_) / rate_, hopStart = hopEnd - double(inHop_) / rate_;
    if (tpDb > s_.truePeakWarnDb) addProblem({Problem::TruePeak, hopStart, hopEnd, 0, double(tpDb), tpDb > s_.truePeakErrorDb});
    inHop_ = 0;
}

void ProgramAnalyzer::flushPhaseWindow() {
    if (pN_ == 0) return;
    double ms = (pLL_ + pRR_) / (2.0 * pN_);
    if (ms > 1e-4 && pLL_ > 0 && pRR_ > 0) {   // only judge phase on audio above about -40 dBFS RMS
        double corr = pLR_ / std::sqrt(pLL_ * pRR_);
        double end = double(pos_) / rate_, start = end - double(pN_) / rate_;
        int t = trackAt(start);
        if (t > 0) {
            corrSum_[size_t(t - 1)] += corr;
            corrCount_[size_t(t - 1)]++;
            auto& st = stats_[size_t(t - 1)];
            st.minCorrelation = std::min(st.minCorrelation, corr);
        }
        if (corr < s_.phaseWarn) addProblem({Problem::Phase, start, end, 0, corr, corr < -0.5});
    }
    pLL_ = pRR_ = pLR_ = 0;
    pN_ = 0;
}

void ProgramAnalyzer::flushLowWindow() {
    if (lN_ == 0) return;
    const double ms = (lLL_ + lRR_) / (2.0 * lN_);
    if (ms > 1e-4 && lLL_ > 0 && lRR_ > 0) {   // low end above about -40 dBFS RMS
        const double corr = lLR_ / std::sqrt(lLL_ * lRR_);
        const double end = double(pos_) / rate_, start = end - double(lN_) / rate_;
        const int t = trackAt(start);
        if (t > 0) {
            lowCorrSum_[size_t(t - 1)] += corr;
            lowCorrCount_[size_t(t - 1)]++;
        }
        if (corr < s_.lowPhaseWarn) addProblem({Problem::LowPhase, start, end, 0, corr, corr < -0.3});
    }
    lLL_ = lRR_ = lLR_ = 0;
    lN_ = 0;
}

void ProgramAnalyzer::process(const double* l, const double* r, int n) {
    const int64_t minZeros = int64_t(s_.dropoutMs * rate_ / 1000.0);
    for (int i = 0; i < n; ++i) {
        const double x[2] = {l[i], r[i]};
        const double sec = double(pos_) / rate_;
        while (curTrack_ < ranges_.size() && sec >= ranges_[curTrack_].second) ++curTrack_;
        const int tIdx = (curTrack_ < ranges_.size() && sec >= ranges_[curTrack_].first) ? int(curTrack_) : -1;

        // Clipping runs.
        for (int c = 0; c < 2; ++c) {
            if (std::abs(x[c]) >= kFullScale) {
                if (run_[c]++ == 0) runStart_[c] = pos_;
            } else {
                if (run_[c] >= s_.clipRun)
                    addProblem({Problem::Clip, double(runStart_[c]) / rate_, sec, 0, double(run_[c]), run_[c] >= 8});
                run_[c] = 0;
            }
        }
        // Abrupt edges: a jump between digital silence (1 ms or more) and an audible level.
        const double amp = std::max(std::abs(x[0]), std::abs(x[1]));
        const int64_t minQuiet = std::max<int64_t>(1, int64_t(rate_ / 1000.0));
        if (amp >= s_.abruptLevel && (pos_ == 0 || zeroRun_ >= minQuiet))
            addProblem({Problem::AbruptStart, sec, sec, 0, double(toDb(amp)), amp >= 0.1});
        if (abruptEndPending_ && x[0] == 0.0 && x[1] == 0.0 && zeroRun_ + 1 >= minQuiet) {
            addProblem({Problem::AbruptEnd, double(zeroStart_) / rate_, double(zeroStart_) / rate_, 0, double(toDb(ampBeforeZeros_)), ampBeforeZeros_ >= 0.1});
            abruptEndPending_ = false;
        }
        // Dropouts: exact digital silence on both channels, away from track edges.
        if (x[0] == 0.0 && x[1] == 0.0) {
            if (zeroRun_++ == 0) {
                zeroStart_ = pos_;
                ampBeforeZeros_ = lastAmp_;
                abruptEndPending_ = lastAmp_ >= s_.abruptLevel;
            }
        } else {
            abruptEndPending_ = false;
            if (zeroRun_ >= minZeros) {
                double a = double(zeroStart_) / rate_, b = sec;
                for (auto& rg : ranges_)
                    if (a > rg.first + s_.trackEdgeIgnoreSec && b < rg.second - s_.trackEdgeIgnoreSec) {
                        addProblem({Problem::Dropout, a, b, 0, (b - a) * 1000.0, (b - a) > 0.1});
                        break;
                    }
            }
            zeroRun_ = 0;
        }
        lastAmp_ = amp;
        // Per-track accumulators.
        if (tIdx >= 0) {
            auto& st = stats_[size_t(tIdx)];
            dcSum_[size_t(tIdx) * 2] += x[0];
            dcSum_[size_t(tIdx) * 2 + 1] += x[1];
            trackSamples_[size_t(tIdx)]++;
            double pk = std::max(std::abs(x[0]), std::abs(x[1]));
            st.samplePeakDb = std::max(st.samplePeakDb, double(toDb(pk)));
            if (std::abs(x[0]) >= kFullScale || std::abs(x[1]) >= kFullScale) st.clippedSamples++;
            sqL_[size_t(tIdx)] += x[0] * x[0];
            sqR_[size_t(tIdx)] += x[1] * x[1];
            if (tIdx != chunkTrack_ || chunkL_.size() >= 4096) {
                flushChunk();
                chunkTrack_ = tIdx;
            }
            chunkL_.push_back(float(x[0]));
            chunkR_.push_back(float(x[1]));
        } else if (chunkTrack_ >= 0) {
            flushChunk();
            chunkTrack_ = -1;
        }
        res_.samplePeakDb = std::max(res_.samplePeakDb, double(toDb(std::max(std::abs(x[0]), std::abs(x[1])))));

        // Low end (below 150 Hz) correlation window.
        {
            double y[2];
            for (int c = 0; c < 2; ++c) {
                const double v = lp_.b0 * x[c] + lp_.z1[c];
                lp_.z1[c] = lp_.b1 * x[c] - lp_.a1 * v + lp_.z2[c];
                lp_.z2[c] = lp_.b2 * x[c] - lp_.a2 * v;
                y[c] = v;
            }
            lLL_ += y[0] * y[0];
            lRR_ += y[1] * y[1];
            lLR_ += y[0] * y[1];
            if (++lN_ == pLen_) flushLowWindow();
        }
        hLL_ += x[0] * x[0];
        hRR_ += x[1] * x[1];
        hPeak_ = std::max(hPeak_, amp);
        hLR_ += x[0] * x[1];
        // Phase window.
        pLL_ += x[0] * x[0];
        pRR_ += x[1] * x[1];
        pLR_ += x[0] * x[1];
        ++pN_;
        ++pos_;
        if (pN_ == pLen_) flushPhaseWindow();

        hopBufL_[size_t(inHop_)] = float(x[0]);
        hopBufR_[size_t(inHop_)] = float(x[1]);
        if (++inHop_ == hopLen_) endHop();
    }
}

AnalysisResult ProgramAnalyzer::finish() {
    if (inHop_ > 0) endHop();
    flushPhaseWindow();
    flushLowWindow();
    flushChunk();
    const double end = double(pos_) / rate_;
    if (lastAmp_ >= s_.abruptLevel) addProblem({Problem::AbruptEnd, end, end, 0, double(toDb(lastAmp_)), lastAmp_ >= 0.1});
    for (int c = 0; c < 2; ++c)
        if (run_[c] >= s_.clipRun) addProblem({Problem::Clip, double(runStart_[c]) / rate_, end, 0, double(run_[c]), run_[c] >= 8});
    res_.length = end;
    res_.lufs = whole_.integratedLufs();
    res_.lra = whole_.loudnessRange();
    res_.truePeakDb = whole_.truePeakDb();
    for (float v : res_.map.shortTerm) res_.maxShortTerm = std::max(res_.maxShortTerm, double(v));
    for (size_t i = 0; i < stats_.size(); ++i) {
        auto& st = stats_[i];
        st.lufs = perTrack_[i]->integratedLufs();
        st.lra = perTrack_[i]->loudnessRange();
        st.truePeakDb = perTrack_[i]->truePeakDb();
        if (trackSamples_[i] > 0) {
            double dl = dcSum_[i * 2] / double(trackSamples_[i]), dr = dcSum_[i * 2 + 1] / double(trackSamples_[i]);
            st.dcPercent = 100.0 * std::max(std::abs(dl), std::abs(dr));
            if (st.dcPercent > s_.dcWarnPercent)
                res_.problems.push_back({Problem::DcOffset, st.start, st.end, int(i) + 1, st.dcPercent, st.dcPercent > 1.0});
        }
        st.avgCorrelation = corrCount_[i] ? corrSum_[i] / corrCount_[i] : 1.0;
    }
    finishTracks();
    std::stable_sort(res_.problems.begin(), res_.problems.end(), [](const Problem& a, const Problem& b) { return a.start < b.start; });
    res_.tracks = stats_;
    return res_;
}

void ProgramAnalyzer::finishTracks() {
    auto& m = res_.map;
    const double hop = m.hopSec;
    // Peak-to-loudness over time: the loudest peak of the last 3 s against the short-term loudness.
    m.plr.assign(m.shortTerm.size(), 0.0f);
    {
        const size_t w = size_t(std::lround(3.0 / hop));
        std::vector<size_t> dq;   // indexes of a falling run of peaks (sliding maximum)
        for (size_t i = 0; i < m.peakDb.size(); ++i) {
            while (!dq.empty() && m.peakDb[dq.back()] <= m.peakDb[i]) dq.pop_back();
            dq.push_back(i);
            while (dq.front() + w <= i) dq.erase(dq.begin());
            const float st = m.shortTerm[i];
            m.plr[i] = st > -70 ? m.peakDb[dq.front()] - st : 0.0f;
        }
    }
    for (auto v : wholeOct_.averageDb(0)) res_.bandsDb.push_back(float(std::max(-150.0, v)));
    for (size_t i = 0; i < stats_.size(); ++i) {
        auto& st = stats_[i];
        const int t = int(i) + 1;
        st.plrDb = std::isfinite(st.truePeakDb) && std::isfinite(st.lufs) ? st.truePeakDb - st.lufs : 0.0;
        st.lowCorrelation = lowCorrCount_[i] ? lowCorrSum_[i] / lowCorrCount_[i] : 1.0;
        for (auto v : trackSpec_[i]->averageDb(0)) st.bandsDb.push_back(float(std::max(-150.0, v)));
        const size_t h0 = size_t(std::max(0.0, std::floor(st.start / hop))), h1 = std::min(m.peakDb.size(), size_t(std::ceil(st.end / hop)));
        if (h1 <= h0) continue;
        // Heavy limiting (only judged on tracks long and loud enough to mean it).
        if (st.end - st.start >= 20.0 && std::isfinite(st.lufs) && st.lufs > -30 && st.plrDb < s_.denseWarnPlr)
            res_.problems.push_back({Problem::Dense, st.start, st.end, t, st.plrDb, st.plrDb < s_.denseErrorPlr});
        // A limiter pinned at the ceiling: hops whose sample peak is within 0.3 dB of the track's
        // loudest (true peaks wander around a limiter's ceiling; the samples don't).
        const auto& hp = hopSamplePeakDb_;
        float ceiling = -200;
        for (size_t h = h0; h < h1 && h < hp.size(); ++h) ceiling = std::max(ceiling, hp[h]);
        if (ceiling > -3.0f) {
            size_t runStart = h0, runLen = 0, pinned = 0;
            for (size_t h = h0; h <= h1; ++h) {
                const bool at = h < h1 && h < hp.size() && hp[h] >= ceiling - 0.3f;
                if (at) {
                    if (runLen++ == 0) runStart = h;
                    ++pinned;
                } else {
                    if (double(runLen) * hop >= s_.pinnedRunSec)
                        res_.problems.push_back({Problem::Pinned, double(runStart) * hop, double(runStart + runLen) * hop, t, double(runLen) * hop,
                                                 double(runLen) * hop >= 3 * s_.pinnedRunSec});
                    runLen = 0;
                }
            }
            st.pinnedSec = double(pinned) * hop;
        }
        // Balance.
        if (sqL_[i] > 0 && sqR_[i] > 0) {
            st.balanceDb = 10.0 * std::log10(sqL_[i] / sqR_[i]);
            if (std::abs(st.balanceDb) >= s_.imbalanceWarnDb && st.lufs > -50)
                res_.problems.push_back({Problem::Imbalance, st.start, st.end, t, st.balanceDb, std::abs(st.balanceDb) >= 3.0});
        }
        // Quiet ends: how long, and whether they hold noise rather than digital silence.
        const float quiet = -45.0f;
        size_t a = h0, b = h1;
        while (a < h1 && m.rmsDb[a] < quiet) ++a;
        while (b > a && m.rmsDb[b - 1] < quiet) --b;
        st.headSilence = double(a - h0) * hop;
        st.tailSilence = double(h1 - b) * hop;
        double noisePow = 0;
        int noiseN = 0;
        auto noiseIn = [&](size_t from, size_t to) {
            for (size_t h = from; h < to; ++h)
                if (m.rmsDb[h] > -150 && m.rmsDb[h] < -55) { noisePow += std::pow(10.0, m.rmsDb[h] / 10.0); ++noiseN; }
        };
        noiseIn(h0, a);
        noiseIn(b, h1);
        if (noiseN > 0) {
            st.gapNoiseDb = 10.0 * std::log10(noisePow / noiseN);
            if (double(noiseN) * hop >= 1.0 && st.gapNoiseDb > s_.gapNoiseWarnDb)
                res_.problems.push_back({Problem::GapNoise, st.tailSilence >= st.headSilence ? double(b) * hop : st.start,
                                         st.tailSilence >= st.headSilence ? st.end : double(a) * hop, t, st.gapNoiseDb, false});
        }
    }
}

std::string AnalysisResult::summary() const {
    std::string s;
    char b[256];
    auto f = [](double v, const char* unit) {
        char t[32];
        if (std::isfinite(v) && v > -199) std::snprintf(t, sizeof t, "%.1f %s", v, unit);
        else std::snprintf(t, sizeof t, "--");
        return std::string(t);
    };
    s += "PROGRAMME\n";
    s += "  Integrated " + f(lufs, "LUFS") + "   LRA " + f(lra, "LU") + "   Max short-term " + f(maxShortTerm, "LUFS") + "\n";
    s += "  True peak " + f(truePeakDb, "dBTP") + "   Sample peak " + f(samplePeakDb, "dBFS");
    if (std::isfinite(truePeakDb) && std::isfinite(lufs)) { std::snprintf(b, sizeof b, "   PLR %.1f dB", truePeakDb - lufs); s += b; }
    s += "\n\nTRACKS\n";
    s += "  #   Start     LUFS     LRA   TruePk  SmplPk   DC%    MinCorr\n";
    for (size_t i = 0; i < tracks.size(); ++i) {
        auto& t = tracks[i];
        auto num = [](double v, int dp) {
            char t[16];
            if (std::isfinite(v) && v > -199) std::snprintf(t, sizeof t, "%.*f", dp, v);
            else std::snprintf(t, sizeof t, "--");
            return std::string(t);
        };
        std::snprintf(b, sizeof b, "  %-2d  %s  %7s  %5s  %7s  %7s  %5.2f  %6.2f\n", int(i + 1), timeStr(t.start).c_str(),
                      num(t.lufs, 1).c_str(), num(t.lra, 1).c_str(), num(t.truePeakDb, 2).c_str(), num(t.samplePeakDb, 2).c_str(),
                      t.dcPercent, t.minCorrelation);
        s += b;
    }
    int errors = 0;
    for (auto& p : problems) errors += p.severe;
    std::snprintf(b, sizeof b, "\nPROBLEMS: %d (%d serious)\n", int(problems.size()), errors);
    s += b;
    for (auto& p : problems) {
        std::snprintf(b, sizeof b, "  %s %s  track %d  %s\n", p.severe ? "!!" : " -", timeStr(p.start).c_str(), p.track, p.describe().c_str());
        s += b;
    }
    return s;
}

}  // namespace lathe::dsp

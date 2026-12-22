#include "AnalysisExtras.h"

#include "../../core/dsp/Restoration.h"

#include <cmath>
#include <complex>
#include <set>

namespace lathe {

namespace {

int trackAtTime(const Session& s, double t) {
    const auto ranges = s.trackRanges();
    for (int i = 0; i < ranges.size(); ++i)
        if (t >= ranges[i].getStart() && t < ranges[i].getEnd()) return i + 1;
    return 0;
}

double bandPower(const std::vector<double>& pow, double binHz, double lo, double hi) {
    double e = 0;
    const size_t a = size_t(std::max(1.0, std::ceil(lo / binHz))), b = std::min(pow.size(), size_t(std::floor(hi / binHz)));
    for (size_t i = a; i < b; ++i) e += pow[i];
    return e;
}

}  // namespace

SourceVerdict checkSourceFile(juce::AudioFormatManager& fm, const juce::File& f) {
    SourceVerdict v;
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    if (!r || r->lengthInSamples < 4096) return v;
    const double rate = r->sampleRate;
    const bool wide = r->bitsPerSample > 16 || r->usesFloatingPointData;
    const int N = 8192, blocks = int(juce::jlimit<juce::int64>(1, 80, r->lengthInSamples / N));
    const int chans = juce::jmin(2, int(r->numChannels));
    juce::AudioBuffer<float> buf(juce::jmax(1, chans), N);
    std::vector<double> pow(static_cast<size_t>(N / 2), 0.0), win(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * i / (N - 1));
    std::vector<std::complex<double>> a(static_cast<size_t>(N));
    juce::int64 nonZero = 0, offGrid = 0;
    for (int k = 0; k < blocks; ++k) {
        const juce::int64 at = blocks == 1 ? 0 : (r->lengthInSamples - N) * k / (blocks - 1);
        buf.clear();
        r->read(&buf, 0, N, at, true, chans > 1);
        for (int i = 0; i < N; ++i) {
            double m = 0;
            for (int c = 0; c < chans; ++c) {
                const float x = buf.getSample(c, i);
                m += x;
                if (wide && x != 0.0f) {
                    ++nonZero;
                    const double g = double(x) * 32768.0;
                    if (std::abs(g - std::round(g)) > 1e-4) ++offGrid;
                }
            }
            a[size_t(i)] = {m / chans * win[size_t(i)], 0.0};
        }
        dsp::fft(a, false);
        for (size_t i = 0; i < pow.size(); ++i) pow[i] += std::norm(a[i]);
    }
    const double binHz = rate / N;
    const double total = bandPower(pow, binHz, 20, rate / 2);
    if (wide && nonZero > 20000 && offGrid == 0) {
        v.sixteenBitInBigger = true;
        v.notes.add(juce::String(r->usesFloatingPointData ? "a 32-bit float" : juce::String(int(r->bitsPerSample)) + "-bit") +
                    " file that only holds 16-bit audio (padded, so no more resolution than a CD)");
    }
    if (total > 1e-6) {
        if (rate >= 88000) {
            const double above = bandPower(pow, binHz, 20500, rate / 2 * 0.95);
            if (above / total < 1e-9) {
                v.emptyAboveTwenty = true;
                v.notes.add("a " + juce::String(rate / 1000.0, 1) + " kHz file with nothing above 20 kHz (likely converted up from 44.1 or 48 kHz)");
            }
        }
        const double upper = bandPower(pow, binHz, 16700, 19500), presence = bandPower(pow, binHz, 11000, 15500);
        if (rate >= 44000 && presence / total > 1e-5 && upper / presence < 1e-5) {
            v.lossyCutoff = true;
            v.notes.add("nothing above about 16 kHz, the mark of audio that has been through MP3 or AAC");
        }
    }
    return v;
}

std::vector<dsp::Problem> scanSources(juce::AudioFormatManager& fm, const Session& s, juce::Range<double> range,
                                      const std::function<bool(double)>& keep) {
    std::vector<dsp::Problem> out;
    if (range.isEmpty()) range = {0.0, s.end()};
    juce::Array<const Region*> regs;
    for (auto& r : s.regions)
        if (s.laneAudible(r.lane) && r.start < range.getEnd() && r.end() > range.getStart() && r.file.existsAsFile()) regs.add(&r);
    const int steps = juce::jmax(1, regs.size() * 2);
    int step = 0;
    auto progress = [&](double p) { return !keep || keep((step + juce::jlimit(0.0, 1.0, p)) / steps); };
    // The files' formats, once per file.
    std::set<juce::String> seen;
    for (auto* r : regs) {
        if (seen.insert(r->file.getFullPathName()).second) {
            const auto verdict = checkSourceFile(fm, r->file);
            const double t = juce::jmax(r->start, range.getStart());
            for (auto& n : verdict.notes) {
                dsp::Problem p{dsp::Problem::Source, t, t, trackAtTime(s, t), 0, false};
                p.text = (r->file.getFileName() + ": " + n).toStdString();
                p.value = double(verdict.notes.indexOf(n));
                out.push_back(p);
            }
        }
        if (!progress(1.0)) return out;
        ++step;
    }
    // Recording faults and clicks in what is heard of each region.
    for (auto* r : regs) {
        const double from = juce::jmax(r->start, range.getStart()), to = juce::jmin(r->end(), range.getEnd());
        const auto a = r->srcIn + juce::int64((from - r->start) * r->fileRate), b = r->srcIn + juce::int64(std::ceil((to - r->start) * r->fileRate));
        auto repaired = [r](const RepairSpot& sp) {
            for (auto& pt : r->patches)
                if (sp.pos < pt.pos + pt.length && sp.pos + sp.length > pt.pos) return true;
            return false;
        };
        auto timeOf = [r](juce::int64 pos) { return r->start + double(pos - r->srcIn) / r->fileRate; };
        for (auto& sp : scanTake(fm, *r, a, b, [&](double p) { return progress(p * 0.4); })) {
            if (!sp.certain || repaired(sp)) continue;
            const double t = timeOf(sp.pos);
            dsp::Problem p{dsp::Problem::Repeat, t, t + double(sp.length) / r->fileRate, trackAtTime(s, t), double(sp.length), true};
            p.text = ("Recording fault: " + sp.kind + ", " + juce::String(sp.length) + " samples in " + r->name).toStdString();
            out.push_back(p);
        }
        auto clicks = findClicks(fm, *r, a, b, 0.35, 1.0, [&](double p) { return progress(0.4 + p * 0.6); });
        int listed = 0, total = 0;
        for (auto& sp : clicks) {
            if (repaired(sp)) continue;
            ++total;
            if (listed >= 40) continue;
            ++listed;
            const double t = timeOf(sp.pos);
            dsp::Problem p{dsp::Problem::Click, t, t + double(sp.length) / r->fileRate, trackAtTime(s, t), double(sp.length), false};
            p.text = ("Click in " + r->name + " (" + juce::String(sp.length) + " samples)").toStdString();
            out.push_back(p);
        }
        if (total > listed) {
            dsp::Problem p{dsp::Problem::Click, from, from, trackAtTime(s, from), double(total), false};
            p.text = (juce::String(total) + " clicks in " + r->name + ", only the first 40 listed: a crackly source is better treated whole with Restore Region > De-crackle").toStdString();
            p.value = -double(total);
            out.push_back(p);
        }
        if (!progress(1.0)) return out;
        ++step;
    }
    return out;
}

bool profileReference(juce::AudioFormatManager& fm, const juce::File& f, dsp::ReferenceProfile& out) {
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    if (!r || r->lengthInSamples <= 0) return false;
    const double rate = r->sampleRate, len = double(r->lengthInSamples) / rate;
    dsp::ProgramAnalyzer an;
    an.prepare(rate, {{0.0, len}});
    const int N = 16384;
    juce::AudioBuffer<float> buf(2, N);
    std::vector<double> l(static_cast<size_t>(N)), rr(static_cast<size_t>(N));
    for (juce::int64 pos = 0; pos < r->lengthInSamples; pos += N) {
        const int n = int(juce::jmin<juce::int64>(N, r->lengthInSamples - pos));
        buf.clear();
        r->read(&buf, 0, n, pos, true, true);
        const int rc = r->numChannels > 1 ? 1 : 0;
        for (int i = 0; i < n; ++i) { l[size_t(i)] = buf.getSample(0, i); rr[size_t(i)] = buf.getSample(rc, i); }
        an.process(l.data(), rr.data(), n);
    }
    const auto res = an.finish();
    if (res.tracks.empty()) return false;
    out.name = f.getFileNameWithoutExtension().toStdString();
    out.lufs = res.tracks[0].lufs;
    out.plrDb = res.tracks[0].plrDb;
    out.bandsDb = res.tracks[0].bandsDb;
    return std::isfinite(out.lufs);
}

}  // namespace lathe

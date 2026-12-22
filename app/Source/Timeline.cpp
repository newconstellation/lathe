#include "Timeline.h"

#include "Products.h"

namespace lathe {

juce::AudioThumbnail* ThumbPool::get(const juce::File& f, juce::ChangeListener* l) {
    auto key = f.getFullPathName();
    auto it = thumbs_.find(key);
    if (it == thumbs_.end()) {
        auto t = std::make_unique<juce::AudioThumbnail>(256, fm_, cache_);
        t->setSource(new juce::FileInputSource(f));
        it = thumbs_.emplace(key, std::move(t)).first;
    }
    if (l) it->second->addChangeListener(l);
    return it->second.get();
}

Timeline::Timeline(Session& s, ThumbPool& pool, Role role) : s_(s), pool_(pool), role_(role) {
    addAndMakeVisible(hscroll_);
    hscroll_.addListener(this);
    hscroll_.setAutoHide(false);
    addChildComponent(vscroll_);
    vscroll_.addListener(this);
    vscroll_.setAutoHide(false);
    setWantsKeyboardFocus(false);
}

Timeline::~Timeline() { hscroll_.removeListener(this); vscroll_.removeListener(this); }

int Timeline::laneHeight() const {
    int avail = getHeight() - top() - kScroll;
    return juce::jmax(40, avail / juce::jmax(1, s_.lanes));
}

int Timeline::laneHeightOf(int lane) const {
    return juce::jmax(26, int(std::lround(laneHeight() * s_.laneZoom * s_.laneScaleOf(lane))));
}

int Timeline::lanesTotalHeight() const {
    int h = 0;
    for (int l = 0; l < s_.lanes; ++l) h += laneHeightOf(l);
    return h;
}

juce::Rectangle<int> Timeline::laneBounds(int lane) const {
    int y = top() - vOffset_;
    for (int l = 0; l < lane && l < s_.lanes; ++l) y += laneHeightOf(l);
    return {0, y, getWidth(), laneHeightOf(lane)};
}

int Timeline::laneAt(int y) const {
    int edge = top() - vOffset_;
    for (int l = 0; l < s_.lanes; ++l) {
        edge += laneHeightOf(l);
        if (y < edge) return l;
    }
    return juce::jmax(0, s_.lanes - 1);
}

// The grab strip for sizing one lane: its bottom edge, in the header at the left (clear of the badge
// and the M / S / G buttons, which sit just above it).
int Timeline::laneEdgeAt(juce::Point<int> p) const {
    if (p.x > 220 || p.y < top() + 8 || p.y > getHeight() - kScroll) return -1;
    for (int l = 0; l < s_.lanes; ++l)
        if (std::abs(p.y - laneBounds(l).getBottom()) <= 3) return l;
    return -1;
}

void Timeline::clampVScroll() {
    const int total = lanesTotalHeight(), area = juce::jmax(1, lanesAreaHeight());
    vOffset_ = juce::jlimit(0, juce::jmax(0, total - area), vOffset_);
    vscroll_.setBounds(getWidth() - 10, top(), 10, juce::jmax(0, lanesAreaHeight()));
    vscroll_.setVisible(total > area + 1);
    vscroll_.setRangeLimits(0.0, double(juce::jmax(total, area)), juce::dontSendNotification);
    vscroll_.setCurrentRange(double(vOffset_), double(area), juce::dontSendNotification);
}

void Timeline::zoomLanes(double factor) {
    s_.laneZoom = juce::jlimit(0.3, 6.0, s_.laneZoom * factor);
    clampVScroll();
    repaint();
}

void Timeline::resetLaneHeights() {
    s_.laneZoom = 1.0;
    s_.laneScale.clear();
    vOffset_ = 0;
    clampVScroll();
    repaint();
}

double Timeline::maxPps() const { return juce::jmax(20000.0, s_.effectiveRate()); }

int Timeline::regionAt(juce::Point<int> p) const {
    if (p.y < top()) return 0;
    int lane = laneAt(p.y);
    double t = xToTime(float(p.x));
    // Topmost = latest in the list (drawn last).
    for (int i = s_.regions.size(); --i >= 0;) {
        auto& r = s_.regions.getReference(i);
        if (r.lane == lane && t >= r.start && t < r.end()) return r.id;
    }
    return 0;
}

int Timeline::markerAt(juce::Point<int> p) const {
    if (p.y < kRuler || p.y >= kRuler + kMarkerStrip) return 0;
    int best = 0;
    float bestD = 7.0f;
    for (auto& m : s_.markers) {
        float d = std::abs(timeToX(m.t) - float(p.x));
        if (d < bestD) { bestD = d; best = m.id; }
    }
    return best;
}

float Timeline::envY(const Region& r, double db) const {
    auto b = laneBounds(r.lane).reduced(0, 4);
    // 0 dB sits a quarter down; +12 at top, -36 at bottom.
    double norm = juce::jlimit(0.0, 1.0, (12.0 - db) / 48.0);
    return float(b.getY() + norm * b.getHeight());
}

int Timeline::envPointAt(const Region& r, juce::Point<int> p) const {
    for (int i = 0; i < r.envelope.size(); ++i) {
        auto& g = r.envelope.getReference(i);
        if (std::abs(timeToX(r.start + g.t) - float(p.x)) < 6 && std::abs(envY(r, g.db) - float(p.y)) < 6) return i;
    }
    return -1;
}

double Timeline::snapTime(double t, int ignore) const {
    if (!snap_) return t;
    double best = t, bestPx = 8.0;
    auto consider = [&](double c) {
        double px = std::abs((c - t) * pps_);
        if (px < bestPx) { bestPx = px; best = c; }
    };
    consider(playhead_);
    consider(edit_);
    if (in_ >= 0) consider(in_);
    if (out_ >= 0) consider(out_);
    for (auto& p : s_.srps) consider(p.t);
    consider(0.0);
    for (auto& r : s_.regions)
        if (r.id != ignore) { consider(r.start); consider(r.end()); }
    for (auto& m : s_.markers) consider(m.t);
    return best;
}

void Timeline::setEditPoint(double t, bool rev) {
    edit_ = juce::jmax(0.0, t);
    if (rev) reveal(edit_);
    repaint();
}

void Timeline::reveal(double t) {
    const double w = getWidth() / pps_;
    if (t < view0_ || t > view0_ + w * 0.95) { view0_ = juce::jmax(0.0, t - w * 0.25); updateScrollbar(); repaint(); }
}

juce::Rectangle<int> Timeline::badgeBounds(int lane) const {
    auto b = laneBounds(lane);
    return {b.getX() + 3, b.getBottom() - 19, s_.laneFormat(lane) == 2 ? 24 : 44, 15};
}

juce::Rectangle<int> Timeline::laneButton(int lane, int which) const {
    auto b = badgeBounds(lane);
    return {b.getRight() + 4 + which * 18, b.getY(), 16, 15};
}

int Timeline::srpAt(juce::Point<int> p) const {
    if (p.y < kRuler + kMarkerStrip - 11 || p.y >= kRuler + kMarkerStrip) return 0;
    int best = 0;
    float bestD = 6.0f;
    for (auto& m : s_.srps) {
        float d = std::abs(timeToX(m.t) - float(p.x));
        if (d < bestD) { bestD = d; best = m.id; }
    }
    return best;
}

void Timeline::setPlayhead(double sec, bool follow) {
    if (std::abs(sec - playhead_) * pps_ < 0.5) return;
    playhead_ = sec;
    if (follow && drag_ == Drag::None) {
        double w = getWidth() / pps_;
        if (sec > view0_ + w * 0.95 || sec < view0_) { view0_ = juce::jmax(0.0, sec - w * 0.1); updateScrollbar(); }
    }
    repaint();
}

void Timeline::setAnalysis(std::shared_ptr<const dsp::AnalysisResult> processed, std::shared_ptr<const dsp::AnalysisResult> raw) {
    an_ = std::move(processed);
    raw_ = std::move(raw);
    stale_ = false;
    repaint();
}

int Timeline::problemAt(juce::Point<int> p) const {
    if (!an_ || p.y >= kRuler) return -1;
    for (size_t i = 0; i < an_->problems.size(); ++i)
        if (!s_.dismissedFindings.contains(juce::String(an_->problems[i].key())) && std::abs(timeToX(an_->problems[i].start) - float(p.x)) < 6)
            return int(i);
    return -1;
}

void Timeline::paintLoudness(juce::Graphics& g) {
    if (!an_ || !showLoudness_) return;
    auto area = juce::Rectangle<float>(0, float(top()), float(getWidth()), float(getHeight() - top() - kScroll));
    const float lo = -36.0f, hi = 0.0f;
    auto yOf = [&](float lufs) { return area.getBottom() - (juce::jlimit(lo, hi, lufs) - lo) / (hi - lo) * area.getHeight(); };
    const float alpha = stale_ ? 0.35f : 1.0f;

    // Target line.
    float ty = yOf(float(s_.loudnessTarget));
    g.setColour(colours::ok.withAlpha(0.45f * alpha));
    g.drawHorizontalLine(int(ty), 0, float(getWidth()));
    g.setFont(10.0f);
    g.drawText(juce::String(s_.loudnessTarget, 0) + " LUFS target", getWidth() - 120, int(ty) - 13, 116, 12, juce::Justification::right);

    auto curve = [&](const dsp::AnalysisResult& res, juce::Colour c, float width, bool dashed) {
        const auto& m = res.map;
        if (m.shortTerm.empty()) return;
        juce::Path p;
        bool started = false;
        // Sample the map per pixel column so long programmes stay cheap to draw.
        for (int x = 0; x < getWidth(); x += 2) {
            double t = xToTime(float(x)) - res.offset;   // (an In-Out analysis starts part-way)
            if (t < 0 || t > double(m.shortTerm.size()) * m.hopSec) { started = false; continue; }
            float v = float(m.valueAt(m.shortTerm, t));
            if (v < lo - 10) { started = false; continue; }
            float y = yOf(v);
            if (!started) { p.startNewSubPath(float(x), y); started = true; }
            else p.lineTo(float(x), y);
        }
        g.setColour(c);
        if (dashed) {
            juce::Path d;
            const float dashes[] = {4.0f, 4.0f};
            juce::PathStrokeType(width).createDashedStroke(d, p, dashes, 2);
            g.fillPath(d);
        } else {
            g.strokePath(p, juce::PathStrokeType(width));
        }
    };
    if (raw_) curve(*raw_, colours::text.withAlpha(0.35f * alpha), 1.0f, true);
    curve(*an_, colours::envelope.withAlpha(0.9f * alpha), 1.6f, false);

    // Per-track integrated loudness and true peak.
    g.setFont(11.0f);
    for (size_t i = 0; i < an_->tracks.size(); ++i) {
        auto& t = an_->tracks[i];
        float x = timeToX(t.start);
        if (t.end - t.start < 0.5 || x > getWidth() || timeToX(t.end) < 0) continue;
        juce::String txt = std::isfinite(t.lufs) ? juce::String(t.lufs, 1) + " LUFS" : juce::String("--");
        if (std::isfinite(t.truePeakDb)) txt << "  " << juce::String(t.truePeakDb, 1) << " dBTP";
        g.setColour(colours::bg.withAlpha(0.7f));
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmax(2.0f, x + 4), area.getY() + 3, 150, 15), 3.0f);
        g.setColour((t.truePeakDb > -1.0 ? colours::error : colours::envelope).withAlpha(alpha));
        g.drawText(txt, juce::Rectangle<int>(int(juce::jmax(2.0f, x + 8)), int(area.getY() + 3), 146, 15), juce::Justification::left);
    }
    if (stale_) {
        g.setColour(colours::accent);
        g.drawText("Loudness overlay is out of date - Analyse again", int(area.getX()) + 8, int(area.getBottom()) - 18, 320, 14,
                   juce::Justification::left);
    }
}

void Timeline::zoomToFit() {
    double len = juce::jmax(10.0, s_.end() + 2.0);
    pps_ = juce::jmax(kMinPps, double(getWidth()) / len);
    view0_ = 0;
    updateScrollbar();
    repaint();
}

void Timeline::zoomToRange(juce::Range<double> r) {
    if (r.getLength() <= 0) return;
    pps_ = juce::jlimit(kMinPps, maxPps(), double(getWidth()) / (r.getLength() * 1.1));
    view0_ = juce::jmax(0.0, r.getStart() - r.getLength() * 0.05);
    updateScrollbar();
    repaint();
}

void Timeline::scrollBy(double f) {
    view0_ = juce::jmax(0.0, view0_ + f * getWidth() / pps_);
    updateScrollbar();
    repaint();
}

void Timeline::zoomBy(double f, double around) {
    double x = (around - view0_) * pps_;
    pps_ = juce::jlimit(kMinPps, maxPps(), pps_ * f);
    view0_ = juce::jmax(0.0, around - x / pps_);
    updateScrollbar();
    repaint();
}

void Timeline::sessionUpdated() {
    if (s_.regions.isEmpty()) selRegion_ = 0;
    else if (!s_.findRegion(selRegion_)) selRegion_ = 0;
    updateScrollbar();
    repaint();
}

void Timeline::updateScrollbar() {
    double total = juce::jmax(s_.end() + 30.0, view0_ + getWidth() / pps_);
    hscroll_.setRangeLimits(0.0, total, juce::dontSendNotification);
    hscroll_.setCurrentRange(view0_, getWidth() / pps_, juce::dontSendNotification);
    clampVScroll();
}

void Timeline::scrollBarMoved(juce::ScrollBar* bar, double start) {
    if (bar == &vscroll_) vOffset_ = int(std::lround(start));
    else view0_ = start;
    repaint();
}

void Timeline::resized() {
    hscroll_.setBounds(getLocalBounds().removeFromBottom(kScroll));
    vscroll_.setBounds(getWidth() - 10, top(), 10, juce::jmax(0, lanesAreaHeight()));
    updateScrollbar();
}

std::pair<int, int> Timeline::crossfadeNear(double t) const {
    std::pair<int, int> best{0, 0};
    double bestD = 1e9;
    for (auto& a : s_.regions)
        for (auto& b : s_.regions) {
            if (a.id == b.id || a.lane != b.lane || !(b.start > a.start && b.start < a.end() + 1e-4) || b.end() <= a.end()) continue;
            double mid = 0.5 * (b.start + juce::jmin(a.end(), b.end()));
            if (std::abs(mid - t) < bestD) { bestD = std::abs(mid - t); best = {a.id, b.id}; }
        }
    return best;
}

std::pair<int, int> Timeline::fadeNear(double t, int region) const {
    std::pair<int, int> best{0, 0};
    double bestD = 1e9;
    auto consider = [&](std::pair<int, int> p, double at) {
        if (region != 0 && p.first != region && p.second != region) return;
        if (std::abs(at - t) < bestD - 1e-9) { bestD = std::abs(at - t); best = p; }
    };
    // Edits first, so an edit wins a tie with a region edge.
    for (auto& a : s_.regions)
        for (auto& b : s_.regions) {
            if (a.id == b.id || a.lane != b.lane || !(b.start > a.start && b.start < a.end() + 1e-4) || b.end() <= a.end()) continue;
            consider({a.id, b.id}, 0.5 * (b.start + juce::jmin(a.end(), b.end())));
        }
    for (auto& r : s_.regions) {
        bool joinedIn = false, joinedOut = false;
        for (auto& o : s_.regions) {
            if (o.id == r.id || o.lane != r.lane) continue;
            if (o.start < r.start && r.start < o.end() + 1e-4 && r.end() > o.end()) joinedIn = true;
            if (o.start > r.start && o.start < r.end() + 1e-4 && o.end() > r.end()) joinedOut = true;
        }
        if (!joinedIn) consider({0, r.id}, r.start);
        if (!joinedOut) consider({r.id, 0}, r.end());
    }
    return best;
}

// ---------------------------------------------------------------- painting

void Timeline::paintLiveTake(juce::Graphics& g) {
    if (!live_.active || live_.lane >= s_.lanes) return;
    auto lb = laneBounds(live_.lane).reduced(0, 2);
    bool lowerHalf = live_.underLane;
    if (!lowerHalf)   // the lane already has audio here: keep it visible above
        for (auto& r : s_.regions)
            if (r.lane == live_.lane && r.end() > live_.start && r.start < live_.end) { lowerHalf = true; break; }
    if (lowerHalf) lb = lb.withTop(lb.getCentreY());
    const juce::Colour rec(0xffe0504a);
    const float x0 = juce::jmax(0.0f, timeToX(live_.start)), x1 = juce::jmin(float(getWidth()), timeToX(juce::jmax(live_.start, live_.end)));
    if (x1 > x0) {
        auto box = juce::Rectangle<float>(x0, float(lb.getY()), juce::jmax(2.0f, x1 - x0), float(lb.getHeight()));
        g.setColour(rec.withAlpha(0.18f));
        g.fillRect(box);
        // The level as it is written: one line per pixel column, the loudest peak in it.
        const int count = live_.peakCount ? live_.peakCount() : 0;
        if (count > 0 && live_.peak && live_.peakDt > 0) {
            g.setColour(rec.brighter(0.3f).withAlpha(0.9f));
            const float mid = box.getCentreY(), half = box.getHeight() * 0.45f;
            for (int x = int(x0); x < int(x1); ++x) {
                const double ta = xToTime(float(x)), tb = xToTime(float(x + 1));
                int ka = int(std::floor((ta - live_.peaksT0) / live_.peakDt)), kb = int(std::ceil((tb - live_.peaksT0) / live_.peakDt));
                ka = juce::jlimit(0, count, ka);
                kb = juce::jlimit(ka, count, juce::jmax(ka + 1, kb));
                float v = 0.0f;
                for (int k = ka; k < kb && k < count; ++k) v = juce::jmax(v, live_.peak(k));
                if (v > 0.0f) g.drawVerticalLine(x, mid - v * half, mid + v * half + 1.0f);
            }
        }
        g.setColour(rec);
        g.drawRect(box, 1.0f);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        const auto label = juce::String::charToString(0x25cf) + " REC  " + live_.name + "  " + msfString(juce::jmax(0.0, live_.end - live_.start));
        auto tag = box.reduced(2).withHeight(15.0f).withWidth(juce::jmin(box.getWidth() - 4.0f, 8.0f + 6.6f * float(label.length())));
        g.setColour(colours::bg.withAlpha(0.85f));
        g.fillRect(tag);
        g.setColour(rec.brighter(0.4f));
        g.drawText(label, tag.reduced(3, 0).toNearestInt(), juce::Justification::centredLeft, true);
    }
    // Markers dropped while recording: dashed until the take is placed.
    for (auto& m : live_.marks) {
        const float x = timeToX(m.t);
        if (x < 0 || x > getWidth()) continue;
        const juce::Colour c = m.type == Marker::TrackStart ? colours::marker
                             : m.type == Marker::Index      ? colours::index
                             : m.type == Marker::PauseStart ? colours::pause.brighter(0.4f)
                                                            : colours::end;
        g.setColour(c);
        const float dash[] = {5.0f, 4.0f};
        g.drawDashedLine(juce::Line<float>(x, float(kRuler), x, float(getHeight() - kScroll)), dash, 2, 1.5f);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(m.type == Marker::TrackStart ? "T" : m.type == Marker::Index ? "I" : m.type == Marker::PauseStart ? "P" : "E",
                   juce::Rectangle<float>(x + 2, float(kRuler) + 2, 14, 13), juce::Justification::left);
    }
}

void Timeline::paintRuler(juce::Graphics& g) {
    auto r = getLocalBounds().removeFromTop(kRuler);
    g.setColour(colours::bg);
    g.fillRect(r);
    // Pick a tick spacing that keeps labels ~90 px apart.
    const double steps[] = {1.0 / 75, 0.1, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600};
    double step = 600;
    for (double st : steps)
        if (st * pps_ >= 90) { step = st; break; }
    g.setFont(11.0f);
    double t0 = std::floor(view0_ / step) * step;
    for (double t = t0; timeToX(t) < getWidth(); t += step) {
        float x = timeToX(t);
        g.setColour(colours::line);
        g.drawVerticalLine(int(x), float(r.getBottom() - 6), float(r.getBottom()));
        g.setColour(colours::dim);
        g.drawText(msfString(t), int(x) + 3, 2, 80, kRuler - 6, juce::Justification::left);
    }
}

void Timeline::paintMarkers(juce::Graphics& g) {
    auto strip = juce::Rectangle<int>(0, kRuler, getWidth(), kMarkerStrip);
    g.setColour(colours::panel2);
    g.fillRect(strip);
    int track = 0;
    g.setFont(11.0f);
    for (auto& m : s_.markers) {
        float x = timeToX(m.t);
        if (m.type == Marker::TrackStart) ++track;
        if (x < -40 || x > getWidth() + 40) continue;
        juce::Colour c = m.type == Marker::TrackStart ? colours::marker
                       : m.type == Marker::Index      ? colours::index
                       : m.type == Marker::PauseStart ? colours::pause.brighter(0.4f)
                                                      : colours::end;
        bool sel = m.id == selMarker_;
        juce::Path flag;
        float top = float(strip.getY() + 2), bot = float(strip.getBottom());
        flag.addTriangle(x, top, x, top + 10, x + 8, top + 5);
        if (sel) {
            // Selected: a clear box behind the flag and its label, and a solid line down the lanes.
            g.setColour(juce::Colours::white.withAlpha(0.22f));
            g.fillRoundedRectangle(juce::Rectangle<float>(x - 3, top - 1, 64, bot - top), 2.0f);
            g.setColour(juce::Colours::white);
            g.fillRect(juce::Rectangle<float>(x - 1.0f, bot, 2.0f, float(getHeight() - kScroll) - bot));
        }
        g.setColour(sel ? juce::Colours::white : c);
        g.fillPath(flag);
        g.drawLine(x, top, x, bot, sel ? 2.5f : 1.0f);
        juce::String label = m.type == Marker::TrackStart ? juce::String(track)
                           : m.type == Marker::Index      ? juce::String("idx")
                           : m.type == Marker::PauseStart ? juce::String("pause")
                                                          : juce::String("END");
        if (m.type == Marker::TrackStart && !m.text.title.empty())
            label << " " << juce::String::fromUTF8(m.text.title.c_str());
        g.drawText(label, int(x) + 10, strip.getY() + 1, 160, 13, juce::Justification::left);
        // Thin guide through the lanes.
        g.setColour(c.withAlpha(m.type == Marker::TrackStart ? 0.5f : 0.25f));
        g.drawVerticalLine(int(x), bot, float(getHeight() - kScroll));
    }
}

void Timeline::paintRegion(juce::Graphics& g, int i) {
    const Region& r = s_.regions.getReference(i);
    float x0 = timeToX(r.start), x1 = timeToX(r.end());
    if (x1 < 0 || x0 > getWidth()) return;
    auto lane = laneBounds(r.lane).reduced(0, 3);
    auto box = juce::Rectangle<float>(x0, float(lane.getY()), x1 - x0, float(lane.getHeight()));
    bool sel = r.id == selRegion_;
    g.setColour((sel ? colours::panel2.brighter(0.15f) : colours::panel2).withAlpha(r.mute ? 0.4f : 0.95f));
    g.fillRoundedRectangle(box, 3.0f);

    // Waveform, clipped to the visible part.
    auto vis = box.getIntersection(getLocalBounds().toFloat());
    if (auto* th = pool_.get(r.file, this)) {
        double tA = xToTime(vis.getX()), tB = xToTime(vis.getRight());
        double s0 = double(r.srcIn) / r.fileRate + (tA - r.start), s1 = double(r.srcIn) / r.fileRate + (tB - r.start);
        g.setColour((sel ? colours::waveSel : colours::wave).withAlpha(r.mute ? 0.3f : 0.85f));
        auto wb = vis.reduced(0, 14).withTrimmedBottom(-10).toNearestInt();
        if (wb.getWidth() > 0 && s1 > s0)
            th->drawChannels(g, wb, s0, s1, float(juce::Decibels::decibelsToGain(r.gainDb)));
    }

    // Fades (including automatic crossfades).
    auto fades = s_.fadesFor(i);
    g.setColour(colours::text.withAlpha(0.6f));
    auto drawFade = [&](double a, double b) {   // region-relative span [a, b]
        if (b <= a) return;
        juce::Path p;
        for (int k = 0; k <= 32; ++k) {
            const double t = a + (b - a) * k / 32.0;
            const double gain = fades.gainAt(t, r.length());
            float x = timeToX(r.start + t);
            float y = box.getBottom() - float(gain) * box.getHeight();
            if (k == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        g.strokePath(p, juce::PathStrokeType(1.2f));
    };
    drawFade(0.0, fades.inOffset + fades.in);
    drawFade(r.length() - fades.outOffset - fades.out, r.length());
    // Fade handles.
    g.setColour(colours::text);
    g.fillRect(juce::Rectangle<float>(timeToX(r.start + r.fadeIn) - 3, box.getY(), 6, 6));
    g.fillRect(juce::Rectangle<float>(timeToX(r.end() - r.fadeOut) - 3, box.getY(), 6, 6));

    // Gain envelope.
    const bool envShown = envOn(r.lane);
    if (envShown || !r.envelope.isEmpty()) {
        g.setColour(colours::envelope.withAlpha(s_.lanesGainOff.contains(r.lane) ? 0.25f : envShown ? 1.0f : 0.5f));
        juce::Path p;
        p.startNewSubPath(x0, envY(r, r.envelopeDb(0)));
        for (auto& pt : r.envelope) p.lineTo(timeToX(r.start + pt.t), envY(r, pt.db));
        p.lineTo(x1, envY(r, r.envelopeDb(r.length())));
        g.strokePath(p, juce::PathStrokeType(1.5f));
        if (envShown)
            for (auto& pt : r.envelope) g.fillEllipse(timeToX(r.start + pt.t) - 3.5f, envY(r, pt.db) - 3.5f, 7, 7);
    }

    // Sync point: a small diamond on the spot Align lines up.
    if (r.syncPoint >= r.srcIn && r.syncPoint < r.srcOut) {
        const float sx = timeToX(r.start + double(r.syncPoint - r.srcIn) / r.fileRate);
        if (sx > -8 && sx < float(getWidth()) + 8) {
            juce::Path d;
            d.addQuadrilateral(sx, box.getY() + 3, sx + 5, box.getY() + 9, sx, box.getY() + 15, sx - 5, box.getY() + 9);
            g.setColour(juce::Colour(0xff39c2c9));
            g.fillPath(d);
            g.setColour(juce::Colour(0xff39c2c9).withAlpha(0.6f));
            g.drawVerticalLine(int(sx), box.getY() + 15, box.getBottom() - 2);
        }
    }

    // Repairs: a small tick under each repaired spot.
    if (!r.patches.isEmpty()) {
        g.setColour(juce::Colour(0xff5fd17a));
        float lastX = -10.0f;
        for (auto& pt : r.patches) {
            if (pt.pos + pt.length <= r.srcIn || pt.pos >= r.srcOut) continue;
            const float px = timeToX(r.start + double(pt.pos - r.srcIn) / r.fileRate);
            if (px < x0 - 1 || px > x1 + 1 || px < 0 || px > float(getWidth()) || std::abs(px - lastX) < 2.0f) continue;
            lastX = px;
            g.fillRect(juce::Rectangle<float>(px - 1.0f, box.getBottom() - 7.0f, juce::jmax(2.0f, float(pt.length / r.fileRate * pps_)), 5.0f));
        }
    }

    g.setColour(sel ? colours::accent : colours::line.brighter(0.3f));
    g.drawRoundedRectangle(box, 3.0f, sel ? 2.0f : 1.0f);
    g.setColour(colours::text);
    g.setFont(12.0f);
    juce::String label = r.name;
    if (std::abs(r.gainDb) > 0.05) label << "  " << (r.gainDb > 0 ? "+" : "") << juce::String(r.gainDb, 1) << " dB";
    if (r.mute) label << "  (muted)";
    if (r.invert) label << "  (polarity inverted)";
    if (r.fxState.isNotEmpty()) {
        // FX badge: this region has its own effects chain.
        auto badge = juce::Rectangle<float>(box.getRight() - 30, box.getY() + 3, 26, 14);
        if (badge.getX() > box.getX() + 40) {
            g.setColour(colours::accent);
            g.fillRoundedRectangle(badge, 3.0f);
            g.setColour(colours::bg);
            g.setFont(10.0f);
            g.drawText("FX", badge.toNearestInt(), juce::Justification::centred);
        }
    }
    g.drawText(label, box.reduced(6, 2).removeFromTop(14).toNearestInt(), juce::Justification::left);
}

void Timeline::paint(juce::Graphics& g) {
    g.fillAll(colours::panel);
    g.saveState();   // lanes can be scrolled: nothing of them is drawn over the strips above
    g.reduceClipRegion(0, top(), getWidth(), juce::jmax(0, lanesAreaHeight()));
    for (int l = 0; l < s_.lanes; ++l) {
        auto b = laneBounds(l);
        g.setColour(l % 2 ? colours::panel : colours::panel.brighter(0.02f));
        g.fillRect(b);
        if (l == selLane_) { g.setColour(colours::accent.withAlpha(0.06f)); g.fillRect(b); }
        g.setColour(colours::line);
        g.drawHorizontalLine(b.getBottom() - 1, 0, float(getWidth()));
    }
    for (int i = 0; i < s_.regions.size(); ++i) paintRegion(g, i);

    // Crossfade marks on overlaps.
    for (auto& a : s_.regions)
        for (auto& b : s_.regions)
            if (a.id != b.id && a.lane == b.lane && b.start > a.start && b.start < a.end()) {
                auto lb = laneBounds(a.lane).reduced(0, 3).toFloat();
                float xa = timeToX(b.start), xb = timeToX(juce::jmin(a.end(), b.end()));
                g.setColour(colours::accent.withAlpha(0.18f));
                g.fillRect(juce::Rectangle<float>(xa, lb.getY(), xb - xa, lb.getHeight()));
                g.setColour(colours::accent.withAlpha(0.8f));
                g.drawLine(xa, lb.getY(), xb, lb.getBottom(), 1.0f);
                g.drawLine(xa, lb.getBottom(), xb, lb.getY(), 1.0f);
            }

    paintLiveTake(g);
    g.restoreState();
    if (!selection().isEmpty()) {
        float a = timeToX(in_), b = timeToX(out_);
        g.setColour(colours::selection);
        g.fillRect(juce::Rectangle<float>(a, float(kRuler), b - a, float(getHeight() - kRuler - kScroll)));
    }
    if (role_ == Role::Destination) paintLoudness(g);
    paintRuler(g);
    paintMarkers(g);
    paintSrps(g);
    if (role_ == Role::Destination) { paintProducts(g); paintTrackBar(g); }
    paintGain(g);
    paintPoints(g);
    if (drag_ == Drag::Move && dropMode_ != Session::DropMode::Overlay && changed_)
        if (auto* r = s_.findRegion(dragId_)) {
            auto lb = laneBounds(r->lane);
            g.setColour(colours::accent);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText(dropMode_ == Session::DropMode::Insert ? "INSERT (later material moves right)" : "REPLACE (covers what is under it)",
                       int(timeToX(r->start)) + 4, lb.getBottom() - 30, 260, 12, juce::Justification::left);
        }
    // Problem ticks on the ruler (red = serious, amber = warning); click to jump.
    if (an_ && showLoudness_)
        for (auto& p : an_->problems) {
            float x = timeToX(p.start);
            if (x < -6 || x > getWidth() + 6 || s_.dismissedFindings.contains(juce::String(p.key()))) continue;
            juce::Path tri;
            tri.addTriangle(x - 5, 2, x + 5, 2, x, 11);
            g.setColour((p.severe ? colours::error : colours::accent).withAlpha(stale_ ? 0.4f : 1.0f));
            g.fillPath(tri);
        }

    g.setColour(colours::text);
    float px = timeToX(playhead_);
    g.drawLine(px, 0, px, float(getHeight() - kScroll), 1.5f);

    if (s_.regions.isEmpty()) {
        g.setColour(colours::dim);
        g.drawText(role_ == Role::Source ? "Source: open or drop takes and mixes here, mark In / Out, then Insert or Replace into the destination below"
                                         : "Drag audio files here, open them in the Source window, or use Import",
                   getLocalBounds().withTrimmedTop(top()), juce::Justification::centred);
    }
    if (active_) {
        g.setColour(colours::accent);
        g.fillRect(0, 0, getWidth(), 2);
    }
}

float Timeline::gainY(double db) const {
    const float y0 = float(top()) + 4, y1 = float(getHeight() - kScroll) - 4;
    const double norm = juce::jlimit(0.0, 1.0, (12.0 - db) / 48.0);   // +12 at the top, -36 at the bottom
    return y0 + float(norm) * (y1 - y0);
}

double Timeline::gainDbAtY(float y) const {
    const float y0 = float(top()) + 4, y1 = float(getHeight() - kScroll) - 4;
    return 12.0 - double((y - y0) / juce::jmax(1.0f, y1 - y0)) * 48.0;
}

int Timeline::gainNodeAt(juce::Point<int> p) const {
    for (auto& n : s_.gainNodes)
        if (std::abs(timeToX(n.t) - float(p.x)) < 6 && std::abs(gainY(n.db) - float(p.y)) < 6) return n.id;
    return 0;
}

void Timeline::paintGain(juce::Graphics& g) {
    if (s_.gainNodes.isEmpty() && !gainMode_) return;
    const juce::Colour c(0xffd8a0ff);
    const float alpha = gainMode_ ? 1.0f : 0.45f;
    // 0 dB reference while editing.
    if (gainMode_) {
        g.setColour(c.withAlpha(0.18f));
        g.drawHorizontalLine(int(gainY(0.0)), 0.0f, float(getWidth()));
    }
    juce::Path p;
    if (s_.gainNodes.isEmpty()) {
        p.startNewSubPath(0, gainY(0));
        p.lineTo(float(getWidth()), gainY(0));
    } else {
        p.startNewSubPath(0, gainY(s_.gainNodes.getFirst().db));
        for (auto& n : s_.gainNodes) p.lineTo(timeToX(n.t), gainY(n.db));
        p.lineTo(float(getWidth()), gainY(s_.gainNodes.getLast().db));
    }
    g.setColour(c.withAlpha(alpha * (s_.gainBypass ? 0.4f : 1.0f)));
    if (s_.gainBypass) {
        juce::Path d;
        const float dashes[] = {5.0f, 4.0f};
        juce::PathStrokeType(1.5f).createDashedStroke(d, p, dashes, 2);
        g.fillPath(d);
    } else {
        g.strokePath(p, juce::PathStrokeType(1.6f));
    }
    for (auto& n : s_.gainNodes) {
        const float x = timeToX(n.t), y = gainY(n.db);
        if (x < -10 || x > getWidth() + 10) continue;
        const bool sel = selGain_.contains(n.id);
        auto box = juce::Rectangle<float>(x - 4, y - 4, 8, 8);
        g.setColour(sel ? colours::accent : c.withAlpha(alpha));
        if (s_.gainLocked(n)) g.drawRect(box, 1.5f);
        else g.fillEllipse(box);
        if (gainMode_) {
            g.setFont(10.0f);
            juce::String lbl = (n.db > 0.005 ? "+" : "") + juce::String(n.db, std::abs(n.db * 10 - std::round(n.db * 10)) < 1e-6 && std::abs(n.db - std::round(n.db)) > 1e-6 ? 1 : 0) + " dB";
            if (n.group) lbl << "  G" << n.group;
            g.drawText(lbl, int(x) + 6, int(y) - 14, 80, 12, juce::Justification::left);
        }
    }
    if (gainMode_) {
        g.setColour(c);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(s_.gainBypass ? "TIMELINE GAIN (BYPASSED)" : "TIMELINE GAIN", 8, top() + 2, 200, 12, juce::Justification::left);
    }
}

bool Timeline::gainMouseDown(const juce::MouseEvent& e) {
    if (!gainMode_ || e.y < top()) return false;
    const auto p = e.getPosition();
    const int id = gainNodeAt(p);
    if (id) {
        auto* n = s_.findGainNode(id);
        if (e.mods.isPopupMenu()) {
            if (!selGain_.contains(id)) selGain_ = {id};
            juce::PopupMenu menu;
            menu.addItem(1, n->locked ? "Unlock" : "Lock", !s_.lockGain);
            menu.addItem(2, "Group selected nodes", selGain_.size() > 1 && !s_.lockGain);
            menu.addItem(3, "Ungroup", n->group != 0 && !s_.lockGain);
            menu.addItem(4, "Delete", !s_.gainLocked(*n));
            menu.showMenuAsync({}, [this, id](int r) {
                auto* q = s_.findGainNode(id);
                if (!q || r == 0) return;
                if (r == 1) for (int sid : selGain_) if (auto* x = s_.findGainNode(sid)) x->locked = !q->locked;
                if (r == 2) {
                    int g = 1;
                    for (auto& x : s_.gainNodes) g = juce::jmax(g, x.group + 1);
                    for (int sid : selGain_) if (auto* x = s_.findGainNode(sid)) x->group = g;
                }
                if (r == 3) { const int g = q->group; for (auto& x : s_.gainNodes) if (x.group == g) x.group = 0; }
                if (r == 4) { s_.removeGainNode(id); selGain_.removeAllInstancesOf(id); }
                if (onEdit) onEdit();
                repaint();
            });
            return true;
        }
        if (e.mods.isAltDown()) {
            if (!s_.gainLocked(*n)) { s_.removeGainNode(id); selGain_.removeAllInstancesOf(id); changed_ = true; }
            repaint();
            return true;
        }
        if (e.mods.isShiftDown()) {
            if (selGain_.contains(id)) selGain_.removeAllInstancesOf(id); else selGain_.add(id);
            repaint();
            return true;
        }
        if (!selGain_.contains(id)) selGain_ = {id};
    } else {
        if (e.mods.isPopupMenu() || s_.lockGain) return true;
        // A new node on the click, rounded to 1 dB (0.1 dB with Option).
        const double step = e.mods.isAltDown() ? 0.1 : 1.0;
        const double db = std::round(gainDbAtY(float(e.y)) / step) * step;
        const int nid = s_.addGainNode(juce::jmax(0.0, xToTime(float(e.x))), db);
        selGain_ = {nid};
        changed_ = true;
    }
    // Drag the selection and every node grouped with it.
    juce::Array<int> moving = selGain_;
    for (int sid : selGain_)
        if (auto* x = s_.findGainNode(sid); x && x->group)
            for (auto& o : s_.gainNodes) if (o.group == x->group) moving.addIfNotAlreadyThere(o.id);
    gainDrag_.clear();
    for (int mid : moving)
        if (auto* x = s_.findGainNode(mid); x && !s_.gainLocked(*x)) gainDrag_.add({mid, {x->t, x->db}});
    drag_ = Drag::GainNode;
    dragY0_ = float(e.y);
    repaint();
    return true;
}

void Timeline::paintPoints(juce::Graphics& g) {
    const float bottom = float(getHeight() - kScroll);
    // In and Out: bracket flags in the ruler and a line through the lanes.
    auto point = [&](double t, bool isIn) {
        if (t < 0) return;
        const float x = timeToX(t);
        if (x < -10 || x > getWidth() + 10) return;
        g.setColour(colours::wave);
        g.drawLine(x, float(kRuler - 12), x, bottom, 1.2f);
        juce::Path br;
        const float d = isIn ? 1.0f : -1.0f;
        br.addRectangle(isIn ? x : x - 7, float(kRuler - 12), 7, 3);
        br.addRectangle(isIn ? x : x - 2, float(kRuler - 12), 2, 12);
        g.fillPath(br);
        g.setFont(9.0f);
        g.drawText(isIn ? "IN" : "OUT", int(x + d * 3) - (isIn ? 0 : 24), kRuler - 22, 24, 10,
                   isIn ? juce::Justification::left : juce::Justification::right);
    };
    point(in_, true);
    point(out_, false);
    // Edit Point: a yellow triangle in the ruler and a dashed line.
    const float ex = timeToX(edit_);
    if (ex >= -8 && ex <= getWidth() + 8) {
        const juce::Colour y(0xffe8c547);
        juce::Path tri;
        tri.addTriangle(ex - 6, float(kRuler - 10), ex + 6, float(kRuler - 10), ex, float(kRuler));
        g.setColour(y);
        g.fillPath(tri);
        juce::Path line, dashed;
        line.startNewSubPath(ex, float(kRuler));
        line.lineTo(ex, bottom);
        const float dashes[] = {3.0f, 3.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, line, dashes, 2);
        g.setColour(y.withAlpha(0.8f));
        g.fillPath(dashed);
    }
    // Lane targets: D / S when edits use the lane, N when they leave it alone.
    for (int l = 0; l < s_.lanes; ++l) {
        if (badgeBounds(l).getY() < top() || badgeBounds(l).getBottom() > getHeight() - kScroll) continue;
        auto b = badgeBounds(l).toFloat();
        const bool on = s_.laneTargeted(l);
        g.setColour(on ? colours::accent : colours::panel2);
        g.fillRoundedRectangle(b, 3.0f);
        g.setColour(on ? colours::bg : colours::dim);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        const int fmt = s_.laneFormat(l);
        g.drawText(juce::String(on ? (role_ == Role::Source ? "S" : "D") : "N") + juce::String(l + 1) + (fmt == 1 ? " MONO" : fmt == 6 ? " 5.1" : ""),
                   b.toNearestInt(), juce::Justification::centred);
    }
    // Lane buttons: Mute, Solo, Gain line.
    if (role_ == Role::Destination)
        for (int l = 0; l < s_.lanes; ++l) {
            if (badgeBounds(l).getY() < top() || badgeBounds(l).getBottom() > getHeight() - kScroll) continue;
            const bool muted = s_.lanesMuted.contains(l), solo = s_.lanesSolo.contains(l), gOff = s_.lanesGainOff.contains(l), gShown = s_.lanesGainShown.contains(l);
            struct B { const char* text; bool on; juce::Colour c; };
            const B buttons[3] = {{"M", muted, juce::Colour(0xffe0605a)},
                                  {"S", solo, juce::Colour(0xfff0c43a)},
                                  {"G", gOff || gShown, gOff ? juce::Colour(0xffb06ae0) : colours::envelope}};
            for (int k = 0; k < 3; ++k) {
                auto b = laneButton(l, k).toFloat();
                g.setColour(buttons[k].on ? buttons[k].c : colours::panel2);
                g.fillRoundedRectangle(b, 3.0f);
                g.setColour(buttons[k].on ? colours::bg : colours::dim);
                g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                g.drawText(buttons[k].text, b.toNearestInt(), juce::Justification::centred);
            }
            if (!s_.laneAudible(l)) {   // not heard, so not exported: dim the lane
                g.setColour(colours::bg.withAlpha(0.55f));
                g.fillRect(laneBounds(l).reduced(0, 1).getIntersection({0, top(), getWidth(), juce::jmax(0, lanesAreaHeight())}));
                g.setColour(colours::dim);
                g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText(muted && s_.lanesSolo.isEmpty() ? "MUTED" : "NOT SOLOED", laneButton(l, 2).translated(24, 0).withWidth(90), juce::Justification::centredLeft);
            } else if (gOff) {
                g.setColour(juce::Colour(0xffb06ae0));
                g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText("GAIN OFF", laneButton(l, 2).translated(24, 0).withWidth(90), juce::Justification::centredLeft);
            }
        }
    // Spots found by a scan.
    for (auto& sp : spots_) {
        const float x = timeToX(sp.t);
        if (x < 0 || x > getWidth() || sp.lane >= s_.lanes) continue;
        auto lb = laneBounds(sp.lane);
        if (lb.getY() < top()) continue;
        juce::Path tri;
        tri.addTriangle(x - 5, float(lb.getY() + 2), x + 5, float(lb.getY() + 2), x, float(lb.getY() + 11));
        const auto spotColour = sp.certain ? juce::Colour(0xffe0504a) : juce::Colour(0xfff0c43a);
        g.setColour(spotColour);
        g.fillPath(tri);
        g.setColour(spotColour.withAlpha(0.5f));
        g.drawVerticalLine(int(x), float(lb.getY() + 11), float(lb.getBottom() - 2));
    }
    // Role label.
    {
        const juce::String name = role_ == Role::Source ? "SOURCE" : "DESTINATION";
        auto pill = juce::Rectangle<float>(float(getWidth() - 92), float(kRuler + 3), 86, 14);
        g.setColour(active_ ? colours::accent : colours::panel);
        g.fillRoundedRectangle(pill, 3.0f);
        g.setColour(active_ ? colours::bg : colours::dim);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(name, pill.toNearestInt(), juce::Justification::centred);
    }
}

int Timeline::trackAtX(float x) const {
    const double t = xToTime(x);
    auto ranges = s_.trackRanges();
    for (int i = 0; i < ranges.size(); ++i)
        if (t >= ranges[i].getStart() && t < ranges[i].getEnd()) return i;
    if (!ranges.isEmpty() && t >= ranges.getLast().getEnd()) return ranges.size() - 1;
    if (!ranges.isEmpty() && t < ranges[0].getStart()) return 0;
    return -1;
}

void Timeline::paintTrackBar(juce::Graphics& g) {
    auto strip = juce::Rectangle<int>(0, trackBarY(), getWidth(), kTrackBar);
    g.setColour(colours::bg);
    g.fillRect(strip);
    auto ranges = s_.trackRanges();
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    for (int i = 0; i < ranges.size(); ++i) {
        float x0 = timeToX(ranges[i].getStart()), x1 = timeToX(ranges[i].getEnd());
        if (x1 < 0 || x0 > getWidth()) continue;
        auto box = juce::Rectangle<float>(x0 + 1, float(strip.getY() + 1), juce::jmax(2.0f, x1 - x0 - 2), float(kTrackBar - 2));
        const bool dragging = drag_ == Drag::TrackBar && trackMoved_ && i == trackFrom_;
        const bool selected = selTracks_.contains(i);
        g.setColour((dragging ? colours::accent : selected ? colours::marker : (i % 2 ? colours::panel2 : colours::panel2.brighter(0.08f))));
        g.fillRoundedRectangle(box, 2.0f);
        g.setColour(dragging || selected ? colours::bg : colours::dim);
        if (box.getWidth() > 14) g.drawText(juce::String(i + 1), box.toNearestInt(), juce::Justification::centred);
    }
    if (drag_ == Drag::TrackBar && trackMoved_ && trackTo_ >= 0 && trackTo_ < ranges.size() && trackTo_ != trackFrom_) {
        const float x = timeToX(trackTo_ > trackFrom_ ? ranges[trackTo_].getEnd() : ranges[trackTo_].getStart());
        g.setColour(colours::accent);
        g.fillRect(x - 1.5f, float(strip.getY()), 3.0f, float(getHeight() - strip.getY() - kScroll));
    }
}

void Timeline::paintSrps(juce::Graphics& g) {
    const juce::Colour c(0xff5fc7d6);
    g.setFont(10.0f);
    const float y = float(kRuler + kMarkerStrip - 6);
    for (auto& p : s_.srps) {
        const float x = timeToX(p.t);
        if (x < -100 || x > getWidth() + 10) continue;
        const bool sel = p.id == selSrp_;
        juce::Path d;
        d.addTriangle(x - 4, y, x, y - 4, x + 4, y);
        d.addTriangle(x - 4, y, x, y + 4, x + 4, y);
        g.setColour(sel ? c.brighter(0.5f) : c);
        if (p.locked) g.strokePath(d, juce::PathStrokeType(1.4f)); else g.fillPath(d);
        g.drawText(p.text.isNotEmpty() ? p.text : juce::String("SRP"), int(x) + 6, int(y) - 6, 140, 11, juce::Justification::left);
        g.setColour(c.withAlpha(0.25f));
        g.drawVerticalLine(int(x), y + 5, float(getHeight() - kScroll));
    }
}

// ---------------------------------------------------------------- mouse

void Timeline::mouseMove(const juce::MouseEvent& e) {
    auto cursor = juce::MouseCursor::NormalCursor;
    int ui = -1;
    bool ue = false;
    if (markerAt(e.getPosition())) cursor = juce::MouseCursor::LeftRightResizeCursor;
    else if (role_ == Role::Destination && laneEdgeAt(e.getPosition()) >= 0) cursor = juce::MouseCursor::UpDownResizeCursor;
    else if (unitEdgeAt(e.getPosition(), ui, ue)) cursor = juce::MouseCursor::LeftRightResizeCursor;
    else if (int id = regionAt(e.getPosition())) {
        auto* r = s_.findRegion(id);
        float xa = timeToX(r->start), xb = timeToX(r->end());
        auto lb = laneBounds(r->lane);
        if (envOn(r->lane)) cursor = juce::MouseCursor::CrosshairCursor;
        else if (e.y < lb.getY() + 10 && (std::abs(e.x - timeToX(r->start + r->fadeIn)) < 6 || std::abs(e.x - timeToX(r->end() - r->fadeOut)) < 6))
            cursor = juce::MouseCursor::PointingHandCursor;
        else if (std::abs(e.x - xa) < 6 || std::abs(e.x - xb) < 6) cursor = juce::MouseCursor::LeftRightResizeCursor;
        else cursor = juce::MouseCursor::DraggingHandCursor;
    }
    setMouseCursor(cursor);
}

void Timeline::mouseDown(const juce::MouseEvent& e) {
    drag_ = Drag::None;
    changed_ = false;
    dragT0_ = xToTime(float(e.x));
    auto p = e.getPosition();
    if (onFocus) onFocus();

    // Drag a lane's bottom edge (in its header) to make that lane taller or shorter.
    if (role_ == Role::Destination && !e.mods.isPopupMenu())
        if (int l = laneEdgeAt(p); l >= 0 && !markerAt(p)) {
            drag_ = Drag::LaneSize;
            sizeLane_ = l;
            sizeY0_ = e.y;
            sizeScale0_ = s_.laneScaleOf(l);
            return;
        }
    if (role_ == Role::Destination)
        for (int l = 0; l < s_.lanes; ++l)
            for (int k = 0; k < 3; ++k) {
                if (!laneButton(l, k).contains(p) || p.y < top()) continue;
                auto toggle = [l](juce::Array<int>& list) { if (list.contains(l)) list.removeAllInstancesOf(l); else list.add(l); };
                if (k == 2) {
                    if (e.mods.isAltDown()) toggle(s_.lanesGainOff);   // Option-click: the lane's gain changes off / on
                    else toggle(s_.lanesGainShown);
                } else if (e.mods.isAltDown()) {                       // Option-click M or S: clear every mute and solo
                    s_.lanesMuted.clear();
                    s_.lanesSolo.clear();
                } else if (k == 0) {
                    toggle(s_.lanesMuted);
                } else if (e.mods.isCommandDown()) {                   // Cmd-click S: this lane only
                    const bool only = s_.lanesSolo.size() == 1 && s_.lanesSolo.contains(l);
                    s_.lanesSolo.clear();
                    if (!only) s_.lanesSolo.add(l);
                } else {
                    toggle(s_.lanesSolo);
                }
                if (onEdit) onEdit();
                repaint();
                return;
            }
    for (int l = 0; l < s_.lanes; ++l)
        if (badgeBounds(l).contains(p) && p.y >= top()) {
            if (e.mods.isPopupMenu()) { if (onLaneMenu) onLaneMenu(l); return; }
            if (s_.laneTargeted(l)) s_.lanesOff.addIfNotAlreadyThere(l); else s_.lanesOff.removeAllInstancesOf(l);
            if (onEdit) onEdit();
            repaint();
            return;
        }
    if (int sp = srpAt(p)) {
        selSrp_ = sp;
        if (e.mods.isPopupMenu()) {
            auto* srp = s_.findSrp(sp);
            juce::PopupMenu menu;
            menu.addItem(1, "Edit Text...");
            menu.addItem(2, "Locked (stays put when material ripples)", true, srp && srp->locked);
            menu.addItem(3, "Delete SRP");
            menu.showMenuAsync({}, [this, sp](int r) {
                auto* q = s_.findSrp(sp);
                if (!q || r == 0) return;
                if (r == 1) { if (onSrpEdit) onSrpEdit(sp); return; }
                if (r == 2) q->locked = !q->locked;
                if (r == 3) s_.removeSrp(sp);
                if (onEdit) onEdit();
            });
            repaint();
            return;
        }
        auto* srp = s_.findSrp(sp);
        if (srp && !srp->locked) { drag_ = Drag::SrpMove; dragId_ = sp; }
        setEditPoint(srp ? srp->t : edit_);
        if (onEditPointMoved) onEditPointMoved();
        repaint();
        return;
    }

    if (int pi = problemAt(p); pi >= 0) {
        if (onProblemClicked) onProblemClicked(an_->problems[size_t(pi)].start);
        return;
    }
    if (e.y < kRuler) {
        drag_ = Drag::Locate;
        setEditPoint(juce::jmax(0.0, dragT0_));
        if (onEditPointMoved) onEditPointMoved();
        if (onSeek) onSeek(juce::jmax(0.0, dragT0_));
        return;
    }
    if (int m = markerAt(p)) {
        selMarker_ = m;
        markerMoved_ = false;
        if (e.mods.isPopupMenu()) {
            if (onMarkerSelected) onMarkerSelected(m);
            repaint();
            if (onMarkerMenu) { onMarkerMenu(m); return; }
            juce::PopupMenu menu;
            menu.addItem(1, "Delete marker");
            menu.showMenuAsync({}, [this, m](int r) {
                if (r == 1) { s_.removeMarker(m); if (onEdit) onEdit(); }
            });
            return;
        }
        drag_ = Drag::Marker;
        dragId_ = m;
        if (onMarkerSelected) onMarkerSelected(m);
        repaint();
        return;
    }
    if (productH() > 0 && e.y >= kRuler + kMarkerStrip && e.y < kRuler + kMarkerStrip + productH()) {
        Product* prod = s_.findProduct(productView());
        if (prod && e.mods.isPopupMenu()) {
            if (onProductMenu) onProductMenu(prod->id, juce::jmax(0.0, dragT0_), breakAt(p));
            return;
        }
        int ui = -1;
        bool isEnd = false;
        if (prod && unitEdgeAt(p, ui, isEnd)) {
            unitDrag_ = {};
            unitDrag_.unit = ui;
            unitDrag_.isEnd = isEnd;
            const auto& u = prod->units.getReference(ui);
            unitDrag_.orig = isEnd ? u.end : u.start;
            // A butt break moves both sides together.
            const int nb = isEnd ? ui + 1 : ui - 1;
            if (nb >= 0 && nb < prod->units.size()) {
                const auto& v = prod->units.getReference(nb);
                if (std::abs((isEnd ? v.start : v.end) - unitDrag_.orig) < 1e-6) { unitDrag_.linked = nb; unitDrag_.linkedIsEnd = !isEnd; }
            }
            drag_ = Drag::UnitEdge;
            return;
        }
    }
    if (trackBarH() > 0 && e.y >= trackBarY() && e.y < top()) {
        trackFrom_ = trackTo_ = trackAtX(float(e.x));
        trackDownX_ = e.x;
        trackMoved_ = false;
        if (trackFrom_ >= 0 && e.mods.isPopupMenu()) {
            const int t = trackFrom_;
            trackFrom_ = trackTo_ = -1;
            if (onTrackMenu) onTrackMenu(t);
            return;
        }
        if (trackFrom_ >= 0) { drag_ = Drag::TrackBar; repaint(); return; }
    }
    if (e.y < top()) {
        drag_ = Drag::Locate;
        setEditPoint(juce::jmax(0.0, dragT0_));
        if (onEditPointMoved) onEditPointMoved();
        if (onSeek) onSeek(juce::jmax(0.0, dragT0_));
        return;
    }

    if (gainMouseDown(e)) return;
    selLane_ = laneAt(e.y);
    int id = regionAt(p);
    if (!id) {
        selRegion_ = 0;
        drag_ = Drag::Select;
        const double t = snapTime(juce::jmax(0.0, dragT0_), 0);
        setEditPoint(t);
        if (onEditPointMoved) onEditPointMoved();
        if (onSeek) onSeek(t);
        repaint();
        return;
    }
    selRegion_ = id;
    auto* r = s_.findRegion(id);
    dragId_ = id;
    dragOrigStart_ = r->start;
    dragOrigEnd_ = r->end();
    dragOrigLane_ = r->lane;

    if (e.mods.isPopupMenu()) {
        juce::PopupMenu menu;
        menu.addItem(1, "Split at playhead", playhead_ > r->start && playhead_ < r->end());
        menu.addItem(2, r->mute ? "Unmute" : "Mute");
        menu.addItem(3, "Delete (close gap)");
        menu.addItem(4, "Delete (leave gap)");
        menu.addItem(5, "Clear gain envelope", !r->envelope.isEmpty());
        menu.addItem(6, "Select region range");
        menu.addItem(10, "Segment gain / polarity...");
        {
            const auto f = fadeNear(xToTime(float(p.x)), id);
            menu.addItem(11, f.first && f.second ? "Edit Fade (this edit)..." : f.second ? "Edit Fade (fade-in)..." : "Edit Fade (fade-out)...");
        }
        menu.addSeparator();
        menu.addItem(7, r->fxState.isNotEmpty() ? "Region effects... (active)" : "Region effects...");
        menu.addItem(8, "Restore (declick, denoise, hum)...");
        menu.addItem(9, "Spectral editor...");
        const double clickT = xToTime(float(p.x));
        menu.showMenuAsync({}, [this, id, clickT](int c) {
            auto* rr = s_.findRegion(id);
            if (!rr || c == 0) return;
            if (c == 11) {
                const auto f = fadeNear(clickT, id);
                if ((f.first || f.second) && onCrossfade) onCrossfade(f.first, f.second);
                return;
            }
            if (c == 7) { if (onRegionFx) onRegionFx(id); return; }
            if (c == 8) { selRegion_ = id; if (onRegionRestore) onRegionRestore(id); return; }
            if (c == 9) { selRegion_ = id; if (onRegionSpectral) onRegionSpectral(id); return; }
            if (c == 10) { selRegion_ = id; if (onSegmentGain) onSegmentGain(id); return; }
            if (c == 1) s_.split(id, playhead_);
            if (c == 2) rr->mute = !rr->mute;
            if (c == 3) s_.deleteRegion(id, true);
            if (c == 4) s_.deleteRegion(id, false);
            if (c == 5) rr->envelope.clear();
            if (c == 6) { setSelection({rr->start, rr->end()}); return; }
            if (onEdit) onEdit();
        });
        repaint();
        return;
    }

    auto lb = laneBounds(r->lane);
    if (envOn(r->lane)) {
        int pt = envPointAt(*r, p);
        if (pt >= 0 && e.mods.isAltDown()) { r->envelope.remove(pt); changed_ = true; repaint(); return; }
        if (pt < 0) {
            // Add a point on the line.
            double t = dragT0_ - r->start;
            double db = juce::jlimit(-36.0, 12.0, 12.0 - (double(e.y - (lb.getY() + 4)) / (lb.getHeight() - 8)) * 48.0);
            if (r->envelope.isEmpty()) { r->envelope.add({0.0, 0.0}); r->envelope.add({r->length(), 0.0}); }
            int at = 0;
            while (at < r->envelope.size() && r->envelope[at].t < t) ++at;
            r->envelope.insert(at, {t, db});
            pt = at;
            changed_ = true;
        }
        drag_ = Drag::EnvPoint;
        dragPoint_ = pt;
        repaint();
        return;
    }
    float xa = timeToX(r->start), xb = timeToX(r->end());
    if (e.y < lb.getY() + 10 && std::abs(e.x - timeToX(r->start + r->fadeIn)) < 6) drag_ = Drag::FadeIn;
    else if (e.y < lb.getY() + 10 && std::abs(e.x - timeToX(r->end() - r->fadeOut)) < 6) drag_ = Drag::FadeOut;
    else if (std::abs(e.x - xa) < 6) drag_ = Drag::TrimStart;
    else if (std::abs(e.x - xb) < 6) drag_ = Drag::TrimEnd;
    else {
        drag_ = Drag::Move;
        dropMode_ = e.mods.isShiftDown() ? Session::DropMode::Insert : e.mods.isCommandDown() ? Session::DropMode::Replace : Session::DropMode::Overlay;
        laneLock_ = e.mods.isAltDown();
    }
    repaint();
}

void Timeline::mouseDrag(const juce::MouseEvent& e) {
    double t = xToTime(float(e.x));
    switch (drag_) {
        case Drag::LaneSize: {
            const double base = juce::jmax(1.0, laneHeight() * s_.laneZoom);
            s_.setLaneScale(sizeLane_, sizeScale0_ + double(e.y - sizeY0_) / base);
            clampVScroll();
            repaint();
            return;
        }
        case Drag::Locate:
            setEditPoint(juce::jmax(0.0, t));
            if (onSeek) onSeek(juce::jmax(0.0, t));
            break;
        case Drag::Select: {
            if (std::abs(t - dragT0_) * pps_ < 3) break;   // a click, not a drag: keep In / Out
            double a = snapTime(juce::jmax(0.0, juce::jmin(dragT0_, t)), 0), b = snapTime(juce::jmax(dragT0_, t), 0);
            in_ = a;
            out_ = b;
            break;
        }
        case Drag::TrackBar:
            if (std::abs(e.x - trackDownX_) > 6) trackMoved_ = true;   // a click never reorders
            if (trackMoved_) trackTo_ = trackAtX(float(e.x));
            break;
        case Drag::UnitEdge: {
            Product* prod = s_.findProduct(productView());
            if (!prod || unitDrag_.unit < 0 || unitDrag_.unit >= prod->units.size()) break;
            auto& u = prod->units.getReference(unitDrag_.unit);
            double nt = snapTime(juce::jmax(0.0, unitDrag_.orig + (t - dragT0_)), 0);
            // Keep every unit at least a second long, its fades inside it, and within the programme.
            const double T = juce::jmax(u.end, s_.end());
            if (unitDrag_.isEnd) nt = juce::jlimit(u.start + juce::jmax(1.0, u.fadeIn + u.fadeOut), T, nt);
            else nt = juce::jlimit(0.0, u.end - juce::jmax(1.0, u.fadeIn + u.fadeOut), nt);
            if (unitDrag_.linked >= 0 && unitDrag_.linked < prod->units.size()) {
                auto& v = prod->units.getReference(unitDrag_.linked);
                if (unitDrag_.linkedIsEnd) nt = juce::jmax(nt, v.start + juce::jmax(1.0, v.fadeIn + v.fadeOut));
                else nt = juce::jmin(nt, v.end - juce::jmax(1.0, v.fadeIn + v.fadeOut));
                (unitDrag_.linkedIsEnd ? v.end : v.start) = nt;
            }
            (unitDrag_.isEnd ? u.end : u.start) = nt;
            edit_ = nt;
            changed_ = true;
            break;
        }
        case Drag::GainNode: {
            // Vertical: 1 dB steps (0.1 dB with Option). Horizontal: a single ungrouped node only.
            const double step = e.mods.isAltDown() ? 0.1 : 1.0;
            const double ddb = std::round((gainDbAtY(float(e.y)) - gainDbAtY(dragY0_)) / step) * step;
            const double dt = t - dragT0_;
            for (auto& [mid, orig] : gainDrag_)
                if (auto* x = s_.findGainNode(mid)) {
                    x->db = juce::jlimit(-60.0, 24.0, std::round((orig.second + ddb) / step) * step);
                    if (gainDrag_.size() == 1 && x->group == 0) x->t = juce::jmax(0.0, snapTime(orig.first + dt, 0));
                }
            changed_ = true;
            break;
        }
        case Drag::SrpMove:
            if (auto* q = s_.findSrp(dragId_)) { q->t = snapTime(juce::jmax(0.0, t), 0); edit_ = q->t; changed_ = true; }
            break;
        case Drag::Marker:
            if (auto* mk = s_.findMarker(dragId_); mk && !s_.markLocked(*mk)) {
                s_.moveMarker(dragId_, snapTime(t, 0));
                changed_ = true;
            }
            break;
        case Drag::Move: {
            auto* r = s_.findRegion(dragId_);
            if (!r) break;
            double ns = dragOrigStart_ + (t - dragT0_);
            // Snap either edge.
            double sStart = snapTime(ns, dragId_), sEnd = snapTime(ns + r->length(), dragId_) - r->length();
            if (std::abs(sStart - ns) > 1e-9) ns = sStart;
            else if (std::abs(sEnd - ns) > 1e-9) ns = sEnd;
            // Snap to gap: the start lands one track gap after the end of another region.
            if (snap_)
                for (auto& o : s_.regions)
                    if (o.id != dragId_ && std::abs((o.end() + s_.autoSpaceGap - ns) * pps_) < 8) { ns = o.end() + s_.autoSpaceGap; break; }
            int lane = laneLock_ ? dragOrigLane_ : laneAt(e.y);
            s_.moveRegion(dragId_, ns, lane);
            selLane_ = lane;
            changed_ = true;
            break;
        }
        case Drag::TrimStart: s_.trimRegionStart(dragId_, snapTime(t, dragId_)); changed_ = true; break;
        case Drag::TrimEnd: s_.trimRegionEnd(dragId_, snapTime(t, dragId_)); changed_ = true; break;
        case Drag::FadeIn:
            if (auto* r = s_.findRegion(dragId_)) { r->fadeIn = juce::jlimit(0.0, r->length() - r->fadeOut, t - r->start); changed_ = true; }
            break;
        case Drag::FadeOut:
            if (auto* r = s_.findRegion(dragId_)) { r->fadeOut = juce::jlimit(0.0, r->length() - r->fadeIn, r->end() - t); changed_ = true; }
            break;
        case Drag::EnvPoint:
            if (auto* r = s_.findRegion(dragId_); r && juce::isPositiveAndBelow(dragPoint_, r->envelope.size())) {
                auto lb = laneBounds(r->lane);
                auto& pt = r->envelope.getReference(dragPoint_);
                double lo = dragPoint_ > 0 ? r->envelope[dragPoint_ - 1].t : 0.0;
                double hi = dragPoint_ + 1 < r->envelope.size() ? r->envelope[dragPoint_ + 1].t : r->length();
                pt.t = juce::jlimit(lo, hi, t - r->start);
                pt.db = juce::jlimit(-36.0, 12.0, 12.0 - (double(e.y - (lb.getY() + 4)) / (lb.getHeight() - 8)) * 48.0);
                changed_ = true;
            }
            break;
        case Drag::None: break;
    }
    if (e.x > getWidth() - 10) { view0_ += 8 / pps_; updateScrollbar(); }
    if (e.x < 10 && view0_ > 0) { view0_ = juce::jmax(0.0, view0_ - 8 / pps_); updateScrollbar(); }
    repaint();
}

void Timeline::mouseUp(const juce::MouseEvent&) {
    if (drag_ == Drag::SrpMove) s_.sortSrps();
    if (drag_ == Drag::GainNode) s_.sortGainNodes();
    if (drag_ == Drag::TrackBar) {
        if (!trackMoved_) {
            if (trackFrom_ >= 0 && onTrackClicked) onTrackClicked(trackFrom_, juce::ModifierKeys::currentModifiers);
        } else if (trackFrom_ >= 0 && trackTo_ >= 0 && trackFrom_ != trackTo_ && s_.moveTrack(trackFrom_, trackTo_)) {
            changed_ = true;
            selTracks_.clear();
        }
        trackFrom_ = trackTo_ = -1;
    }
    if (drag_ == Drag::Marker && !changed_ && !markerMoved_ && onMarkerClicked) onMarkerClicked(dragId_);
    if (drag_ == Drag::Move && changed_ && dropMode_ != Session::DropMode::Overlay)
        if (auto* r = s_.findRegion(dragId_)) s_.dropRegion(dragId_, r->start, r->lane, dropMode_);
    const bool unitEdited = drag_ == Drag::UnitEdge && changed_;
    if (changed_ && onEdit) onEdit();
    if (unitEdited && onProductsEdited) onProductsEdited();
    drag_ = Drag::None;
    changed_ = false;
    repaint();
}

void Timeline::mouseDoubleClick(const juce::MouseEvent& e) {
    if (role_ == Role::Destination)
        if (int l = laneEdgeAt(e.getPosition()); l >= 0 && !markerAt(e.getPosition())) {   // back to its natural height
            s_.setLaneScale(l, 1.0);
            clampVScroll();
            repaint();
            return;
        }
    if (int sp = srpAt(e.getPosition())) { if (onSrpEdit) onSrpEdit(sp); return; }
    if (int m = markerAt(e.getPosition())) { if (onMarkerDoubleClicked) onMarkerDoubleClicked(m); return; }
    if (trackBarH() > 0 && e.y >= trackBarY() && e.y < top()) {
        if (int t = trackAtX(float(e.x)); t >= 0 && onTrackDoubleClicked) onTrackDoubleClicked(t);
        return;
    }
    if (int k = breakAt(e.getPosition()); k >= 0) { if (onBreakEdit) onBreakEdit(productView(), k); return; }
    double t = xToTime(float(e.x));
    int lane = laneAt(e.y);
    for (auto& a : s_.regions)
        for (auto& b : s_.regions)
            if (a.id != b.id && a.lane == lane && b.lane == lane && b.start > a.start && b.start < a.end() &&
                t >= b.start - 4 / pps_ && t <= juce::jmin(a.end(), b.end()) + 4 / pps_) {
                if (onCrossfade) onCrossfade(a.id, b.id);
                return;
            }
    // Double-click a butt edit (adjacent regions) also opens the editor.
    for (auto& a : s_.regions)
        for (auto& b : s_.regions)
            if (a.id != b.id && a.lane == lane && b.lane == lane && std::abs(a.end() - b.start) * pps_ < 6 &&
                std::abs(t - b.start) * pps_ < 6) {
                if (onCrossfade) onCrossfade(a.id, b.id);
                return;
            }
    if (int id = regionAt(e.getPosition())) {
        auto* r = s_.findRegion(id);
        // Double-click a region's own fade (or right at its start or end): Edit Fade for that fade.
        const auto f = s_.fadesFor(s_.indexOfRegion(id));
        const double grab = 8.0 / pps_;
        if (t <= r->start + juce::jmax(grab, f.inOffset + f.in) || t >= r->end() - juce::jmax(grab, f.outOffset + f.out)) {
            const auto p = fadeNear(t, id);
            if ((p.first || p.second) && onCrossfade) { onCrossfade(p.first, p.second); return; }
        }
        setSelection({r->start, r->end()});
    }
}

void Timeline::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {
        zoomBy(w.deltaY > 0 ? 1.15 : 1 / 1.15, xToTime(float(e.x)));
        return;
    }
    // Lanes taller than the window: an up-down wheel scrolls the lanes, a sideways one (or Shift) scrolls time.
    if (vscroll_.isVisible() && std::abs(w.deltaY) > std::abs(w.deltaX) && !e.mods.isShiftDown() && e.y >= top()) {
        vOffset_ -= int(std::lround(w.deltaY * 240.0));
        clampVScroll();
        repaint();
        return;
    }
    double dx = (std::abs(w.deltaX) > std::abs(w.deltaY) ? -w.deltaX : -w.deltaY) * 300.0 / pps_;
    view0_ = juce::jmax(0.0, view0_ + dx);
    updateScrollbar();
    repaint();
}

void Timeline::mouseMagnify(const juce::MouseEvent& e, float scale) { zoomBy(scale, xToTime(float(e.x))); }

int Timeline::productView() const {
    for (auto& p : s_.products)
        if (p.id == productView_) return p.id;
    return s_.products.isEmpty() ? 0 : s_.products.getFirst().id;
}

int Timeline::breakAt(juce::Point<int> p) const {
    int pid = productView();
    if (!pid || p.y < kRuler + kMarkerStrip || p.y >= top()) return -1;
    const Product* prod = nullptr;
    for (auto& x : s_.products) if (x.id == pid) prod = &x;
    if (!prod) return -1;
    int best = -1;
    float bestD = 12.0f;
    for (int k = 0; k + 1 < prod->units.size(); ++k) {
        double mid = (prod->units[k].end + prod->units[k + 1].start) * 0.5;
        float d = std::abs(timeToX(mid) - float(p.x));
        float span = std::abs(timeToX(prod->units[k].end) - timeToX(prod->units[k + 1].start)) * 0.5f + 12.0f;
        if (d < juce::jmax(bestD, span) && (best < 0 || d < bestD)) { best = k; bestD = d; }
    }
    return best;
}

bool Timeline::unitEdgeAt(juce::Point<int> p, int& unit, bool& isEnd) const {
    if (!productH() || p.y < kRuler + kMarkerStrip || p.y >= kRuler + kMarkerStrip + productH()) return false;
    const Product* prod = nullptr;
    for (auto& x : s_.products) if (x.id == productView()) prod = &x;
    if (!prod) return false;
    float best = 6.0f;
    for (int i = 0; i < prod->units.size(); ++i) {
        // Units alternate between two rows; prefer the row under the pointer.
        const int rowY = kRuler + kMarkerStrip + 2 + (i % 2) * 9;
        const float rowPenalty = (p.y >= rowY - 1 && p.y < rowY + 10) ? 0.0f : 2.5f;
        const auto& u = prod->units.getReference(i);
        for (int k = 0; k < 2; ++k) {
            const float d = std::abs(timeToX(k ? u.end : u.start) - float(p.x)) + rowPenalty;
            if (d < best) { best = d; unit = i; isEnd = k == 1; }
        }
    }
    return best < 6.0f;
}

void Timeline::paintProducts(juce::Graphics& g) {
    int pid = productView();
    if (!pid) return;
    const Product* prod = nullptr;
    for (auto& x : s_.products) if (x.id == pid) prod = &x;
    if (!prod) return;
    const auto& spec = productSpec(prod->kind);
    auto strip = juce::Rectangle<int>(0, kRuler + kMarkerStrip, getWidth(), kProductStrip);
    g.setColour(colours::panel);
    g.fillRect(strip);
    g.setColour(colours::line);
    g.drawHorizontalLine(strip.getBottom() - 1, 0.0f, float(getWidth()));
    g.setFont(10.0f);
    for (int i = 0; i < prod->units.size(); ++i) {
        const auto& u = prod->units.getReference(i);
        float x0 = timeToX(u.start), x1 = timeToX(u.end);
        if (x1 < 0 || x0 > getWidth()) continue;
        // Alternate rows so overlapping units stay visible.
        auto row = juce::Rectangle<float>(x0, float(strip.getY() + 2 + (i % 2) * 9), x1 - x0, 9.0f);
        auto c = u.length() > spec.hardMax ? colours::error : u.length() > prod->limit() ? colours::accent : colours::ok;
        juce::ColourGradient grad(c.withAlpha(0.15f), x0, 0, c.withAlpha(0.65f), x0 + float(u.fadeIn * pps_), 0, false);
        if (u.fadeIn > 0) {
            g.setGradientFill(grad);
            g.fillRect(row.withWidth(float(juce::jmin(u.fadeIn * pps_, double(row.getWidth())))));
        }
        auto body = row.withTrimmedLeft(float(u.fadeIn * pps_)).withTrimmedRight(float(u.fadeOut * pps_));
        g.setColour(c.withAlpha(0.65f));
        g.fillRect(body);
        if (u.fadeOut > 0) {
            juce::ColourGradient go(c.withAlpha(0.65f), x1 - float(u.fadeOut * pps_), 0, c.withAlpha(0.15f), x1, 0, false);
            g.setGradientFill(go);
            g.fillRect(row.withTrimmedLeft(juce::jmax(0.0f, row.getWidth() - float(u.fadeOut * pps_))));
        }
        g.setColour(colours::bg);
        auto label = prod->name + " " + unitLabel(*prod, i) + "  " + msfString(u.length()).substring(0, 5);
        if (body.getWidth() > 40) g.drawText(label, body.reduced(3, 0).toNearestInt(), juce::Justification::centredLeft, true);
    }
}

}  // namespace lathe

#include "AnalysisPanel.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace lathe {

namespace {
const juce::Colour kWarn{0xfff0c43a};

juce::Font uiFont(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}
juce::Font monoFont(float size, bool bold = false) {
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain));
}
bool usable(double v) { return std::isfinite(v) && v > -199.0; }
juce::String num(double v, int places = 1) { return usable(v) ? juce::String(v, places) : juce::String("--"); }
juce::String signedNum(double v, int places = 1) {
    if (!std::isfinite(v)) return "--";
    return (v >= 0.05 ? "+" : "") + juce::String(std::abs(v) < 0.05 ? 0.0 : v, places);
}
juce::String trackTitle(const AnalysisModel& m, int index) {
    auto name = index >= 0 && index < m.trackNames.size() ? m.trackNames[index] : juce::String();
    return name.isNotEmpty() ? name : "Track " + juce::String(index + 1);
}
void setupList(juce::ListBox& list, int rowHeight) {
    list.setRowHeight(rowHeight);
    list.setColour(juce::ListBox::backgroundColourId, colours::panel);
    list.setColour(juce::ListBox::outlineColourId, colours::line);
    list.setOutlineThickness(1);
}
void heading(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area) {
    g.setColour(colours::dim);
    g.setFont(uiFont(11.0f, true));
    g.drawText(text.toUpperCase(), area, juce::Justification::centredLeft, true);
}
void centredMessage(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area) {
    g.setColour(colours::dim);
    g.setFont(uiFont(13.0f));
    g.drawFittedText(text, area.reduced(12), juce::Justification::centred, 3);
}
}  // namespace

// ------------------------------------------------------------------------------------ findings

struct AnalysisPanel::FindingsPage : public juce::Component, private juce::ListBoxModel {
    struct Item {
        dsp::Problem problem;
        juce::String key, description;
        bool dismissed;
    };
    struct Buttons { juce::Rectangle<int> fix, dismiss; };

    explicit FindingsPage(AnalysisPanel& o) : owner(o) {
        setupList(list, 28);
        for (auto* b : {&all, &serious}) {
            styleButton(*b);
            b->setClickingTogglesState(true);
            b->setRadioGroupId(9101);
            b->onClick = [this] { rebuild(); };
            addAndMakeVisible(*b);
        }
        all.setToggleState(true, juce::dontSendNotification);
        showDismissed.setColour(juce::ToggleButton::textColourId, colours::text);
        showDismissed.setColour(juce::ToggleButton::tickColourId, colours::accent);
        showDismissed.onClick = [this] { rebuild(); };
        addAndMakeVisible(showDismissed);
        addAndMakeVisible(list);
    }
    ~FindingsPage() override { closeList(list); }

    void rebuild() {
        const auto selected = list.getSelectedRow();
        const auto selectedKey = selected >= 0 && selected < int(items.size()) ? items[size_t(selected)].key : juce::String();
        const auto pos = list.getVerticalPosition();
        items.clear();
        total = severe = dismissedCount = 0;
        int newSelection = -1;
        if (auto r = owner.model_.processed) {
            for (const auto& p : r->problems) {
                const juce::String key(p.key());
                const bool gone = owner.model_.dismissed.contains(key);
                if (gone) ++dismissedCount;
                else { ++total; if (p.severe) ++severe; }
                if ((gone && !showDismissed.getToggleState()) || (serious.getToggleState() && !p.severe)) continue;
                if (key == selectedKey) newSelection = int(items.size());
                items.push_back({p, key, juce::String::fromUTF8(p.describe().c_str()), gone});
            }
        }
        list.updateContent();
        if (newSelection >= 0) list.selectRow(newSelection, true, true);
        else list.deselectAllRows();
        list.setVerticalPosition(pos);
        list.repaint();
        repaint();
    }

    void resized() override {
        auto r = getLocalBounds();
        auto top = r.removeFromTop(26);
        all.setBounds(top.removeFromLeft(60));
        top.removeFromLeft(4);
        serious.setBounds(top.removeFromLeft(80));
        top.removeFromLeft(12);
        showDismissed.setBounds(top.removeFromLeft(140));
        top.removeFromLeft(12);
        countArea = top;
        r.removeFromTop(8);
        list.setBounds(r);
    }

    void paint(juce::Graphics& g) override {
        g.setColour(colours::dim);
        g.setFont(uiFont(13.0f));
        g.drawText(juce::String(total) + (total == 1 ? " finding (" : " findings (") + juce::String(severe) + " serious), " +
                       juce::String(dismissedCount) + " dismissed",
                   countArea, juce::Justification::centredRight, true);
    }
    void paintOverChildren(juce::Graphics& g) override {
        if (!items.empty()) return;
        juce::String text = "Nothing found. The master is clean.";
        if (owner.model_.processed == nullptr) text = "Nothing analysed yet.";
        else if (total == 0 && dismissedCount > 0) text = "Everything found has been dismissed.";
        else if (total > 0) text = "Nothing serious. Press All to see the rest.";
        centredMessage(g, text, list.getBounds());
    }

    int getNumRows() override { return int(items.size()); }

    // Used by both painting and clicking, so the hit areas always match what is drawn.
    Buttons buttonsFor(const Item& item, int w, int h) const {
        Buttons b;
        b.dismiss = {w - 92, (h - 20) / 2, 84, 20};
        const auto label = fixText(item);
        if (label.isNotEmpty()) {
            const int fw = juce::jlimit(50, 190, int(std::ceil(juce::GlyphArrangement::getStringWidth(uiFont(12.0f), label))) + 18);
            b.fix = {b.dismiss.getX() - 6 - fw, b.dismiss.getY(), fw, 20};
        }
        return b;
    }
    juce::String fixText(const Item& item) const {
        return !item.dismissed && owner.fixLabel ? owner.fixLabel(item.problem) : juce::String();
    }

    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override {
        if (row < 0 || row >= int(items.size())) return;
        const auto& item = items[size_t(row)];
        const auto& p = item.problem;
        g.fillAll(row % 2 ? colours::panel2 : colours::panel);
        if (selected) g.fillAll(colours::accent.withAlpha(0.22f));
        const float a = item.dismissed ? 0.45f : 1.0f;

        const auto dot = p.kind == dsp::Problem::Outlier ? colours::accent : p.severe ? colours::error : kWarn;
        g.setColour(dot.withMultipliedAlpha(a));
        g.fillEllipse(8.0f, float(h) * 0.5f - 4.0f, 8.0f, 8.0f);

        g.setColour(colours::text.withMultipliedAlpha(a));
        g.setFont(monoFont(12.5f));
        g.drawText(msfString(p.start), 24, 0, 74, h, juce::Justification::centredLeft, false);
        g.setFont(uiFont(13.0f));
        g.drawText(p.track > 0 ? "Track " + juce::String(p.track) : juce::String("-"), 104, 0, 62, h, juce::Justification::centredLeft, true);

        const auto b = buttonsFor(item, w, h);
        const int right = (b.fix.isEmpty() ? b.dismiss.getX() : b.fix.getX()) - 8;
        g.drawText(item.description, 172, 0, juce::jmax(0, right - 172), h, juce::Justification::centredLeft, true);

        auto button = [&](juce::Rectangle<int> area, const juce::String& text, juce::Colour fill) {
            if (area.isEmpty()) return;
            g.setColour(fill);
            g.fillRoundedRectangle(area.toFloat(), 4.0f);
            g.setColour(colours::dim.withAlpha(0.5f));
            g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 4.0f, 1.0f);
            g.setColour(colours::text);
            g.setFont(uiFont(12.0f));
            g.drawText(text, area.reduced(4, 0), juce::Justification::centred, true);
        };
        button(b.fix, fixText(item), colours::accent.darker(0.4f));
        button(b.dismiss, item.dismissed ? "Bring Back" : "Dismiss", colours::bg);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent& e) override {
        if (row < 0 || row >= int(items.size()) || e.mods.isPopupMenu() || e.getNumberOfClicks() > 1 || e.eventComponent == nullptr) return;
        const Item item = items[size_t(row)];   // a copy: the hooks may replace the model
        const auto b = buttonsFor(item, e.eventComponent->getWidth(), e.eventComponent->getHeight());
        if (b.fix.contains(e.getPosition())) {
            if (owner.onFix) owner.onFix(item.problem);
        } else if (b.dismiss.contains(e.getPosition())) {
            if (owner.onDismiss) owner.onDismiss(item.problem, !item.dismissed);
        }
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) override {
        if (row < 0 || row >= int(items.size()) || e.eventComponent == nullptr) return;
        const auto b = buttonsFor(items[size_t(row)], e.eventComponent->getWidth(), e.eventComponent->getHeight());
        if (!b.fix.contains(e.getPosition()) && !b.dismiss.contains(e.getPosition())) owner.locate(items[size_t(row)].problem.start);
    }
    juce::String getTooltipForRow(int row) override {
        return row >= 0 && row < int(items.size()) ? items[size_t(row)].description : juce::String();
    }

    AnalysisPanel& owner;
    std::vector<Item> items;
    int total = 0, severe = 0, dismissedCount = 0;
    juce::TextButton all{"All"}, serious{"Serious"};
    juce::ToggleButton showDismissed{"Show dismissed"};
    juce::Rectangle<int> countArea;
    juce::ListBox list{"Findings", this};
};

// ------------------------------------------------------------------------------------ tracks

struct AnalysisPanel::TracksPage : public juce::Component, private juce::TableListBoxModel {
    enum Column { cNumber = 1, cTitle, cLength, cLufs, cLra, cTruePeak, cPlr, cLow, cTop, cBalance, cLowCorr, cHead, cTail, cGap, cEnd };
    struct Row {
        juce::String title, text[cEnd];
        double value[cEnd] = {};
        bool outlier[cEnd] = {};
        double start = 0;
    };

    explicit TracksPage(AnalysisPanel& o) : owner(o) {
        const char* names[] = {"#", "Title", "Length", "LUFS", "LRA", "True Pk", "PLR", "Low end", "Top end", "Balance", "Low corr", "Head", "Tail", "Gap noise"};
        const int widths[] = {32, 150, 70, 52, 44, 56, 44, 60, 60, 56, 62, 46, 46, 68};
        auto& header = table.getHeader();
        for (int c = cNumber; c < cEnd; ++c)
            header.addColumn(names[c - 1], c, widths[c - 1], 30, -1,
                             juce::TableHeaderComponent::visible | juce::TableHeaderComponent::resizable | juce::TableHeaderComponent::sortable);
        header.setColour(juce::TableHeaderComponent::backgroundColourId, colours::panel2);
        header.setColour(juce::TableHeaderComponent::textColourId, colours::text);
        header.setColour(juce::TableHeaderComponent::outlineColourId, colours::line);
        header.setSortColumnId(cNumber, true);
        table.setHeaderHeight(24);
        setupList(table, 24);
        table.setModel(this);
        addAndMakeVisible(table);
    }
    ~TracksPage() override { closeList(table); }

    static double median(std::vector<double> v) {
        v.erase(std::remove_if(v.begin(), v.end(), [](double x) { return !std::isfinite(x); }), v.end());
        if (v.empty()) return NAN;
        std::sort(v.begin(), v.end());
        return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
    }

    void rebuild() {
        const auto position = table.getViewport() != nullptr ? table.getViewport()->getViewPosition() : juce::Point<int>();
        const auto selected = table.getSelectedRow();
        const auto selectedNumber = selected >= 0 && selected < int(rows.size()) ? rows[size_t(selected)].value[cNumber] : -1.0;
        rows.clear();
        if (auto r = owner.model_.processed) {
            std::vector<double> lufs, plr, low, top;
            std::vector<bool> counts;
            for (size_t i = 0; i < r->tracks.size(); ++i) {
                const auto& t = r->tracks[i];
                if (t.end <= t.start) continue;
                const auto tilt = dsp::tiltOf(t.bandsDb, r->bandCentres);
                const int index = int(i);
                Row row;
                row.start = t.start;
                row.title = trackTitle(owner.model_, index);
                auto set = [&row](int c, double v, const juce::String& s) { row.value[c] = v; row.text[c] = s; };
                set(cNumber, index + 1, juce::String(index + 1));
                set(cTitle, 0, row.title);
                set(cLength, t.end - t.start, msfString(t.end - t.start));
                set(cLufs, t.lufs, num(t.lufs));
                set(cLra, t.lra, num(t.lra));
                set(cTruePeak, t.truePeakDb, num(t.truePeakDb));
                set(cPlr, usable(t.lufs) && usable(t.truePeakDb) ? t.plrDb : double(NAN), usable(t.lufs) && usable(t.truePeakDb) ? num(t.plrDb) : "--");
                set(cLow, tilt.low, signedNum(tilt.low));
                set(cTop, tilt.top, signedNum(tilt.top));
                set(cBalance, t.balanceDb, std::abs(t.balanceDb) < 0.05 ? juce::String("0.0")
                                                                       : (t.balanceDb > 0 ? "L " : "R ") + juce::String(std::abs(t.balanceDb), 1));
                set(cLowCorr, t.lowCorrelation, num(t.lowCorrelation, 2));
                set(cHead, t.headSilence, juce::String(t.headSilence, 1) + " s");
                set(cTail, t.tailSilence, juce::String(t.tailSilence, 1) + " s");
                set(cGap, t.gapNoiseDb, usable(t.gapNoiseDb) ? juce::String(t.gapNoiseDb, 0) + " dB" : juce::String("--"));
                // The same tracks set the norm as in the album findings.
                const bool full = t.end - t.start >= 20.0 && std::isfinite(t.lufs) && t.lufs >= -60.0;
                counts.push_back(full);
                if (full) {
                    lufs.push_back(t.lufs);
                    plr.push_back(t.plrDb);
                    low.push_back(tilt.low);
                    top.push_back(tilt.top);
                }
                rows.push_back(row);
            }
            if (lufs.size() >= 3) {
                const double mLufs = median(lufs), mPlr = median(plr), mLow = median(low), mTop = median(top);
                for (size_t i = 0; i < rows.size(); ++i) {
                    if (!counts[i]) continue;
                    auto& row = rows[i];
                    auto mark = [&row](int c, double mid, double limit) { row.outlier[c] = std::abs(row.value[c] - mid) >= limit; };
                    mark(cLufs, mLufs, 2.0);
                    mark(cPlr, mPlr, 3.0);
                    mark(cLow, mLow, 2.5);
                    mark(cTop, mTop, 2.5);
                }
            }
        }
        sortRows();
        table.updateContent();
        table.deselectAllRows();
        for (size_t i = 0; i < rows.size(); ++i)
            if (std::abs(rows[i].value[cNumber] - selectedNumber) < 0.5) table.selectRow(int(i), true);
        if (table.getViewport() != nullptr) table.getViewport()->setViewPosition(position);
        table.repaint();
        repaint();
    }

    void sortRows() {
        const int c = sortColumn;
        const bool up = forwards;
        if (c < cNumber || c >= cEnd) return;
        std::stable_sort(rows.begin(), rows.end(), [c, up](const Row& a, const Row& b) {
            if (c == cTitle) {
                const int d = a.title.compareNatural(b.title);
                return up ? d < 0 : d > 0;
            }
            const double x = a.value[c], y = b.value[c];
            const bool fx = std::isfinite(x), fy = std::isfinite(y);
            if (!fx || !fy) return fx && !fy;   // blanks always last
            return up ? x < y : x > y;
        });
    }

    void resized() override {
        auto r = getLocalBounds();
        legendArea = r.removeFromBottom(34);
        table.setBounds(r);
        auto& header = table.getHeader();
        const int others = header.getTotalWidth() - header.getColumnWidth(cTitle);
        header.setColumnWidth(cTitle, juce::jlimit(150, 420, r.getWidth() - others - 12));
    }
    void paint(juce::Graphics& g) override {
        g.setColour(colours::dim);
        g.setFont(uiFont(11.0f));
        g.drawFittedText("Low end and top end are against the mids (250 Hz to 2 kHz). Yellow: well away from the rest of the album.",
                         legendArea, juce::Justification::centredLeft, 2);
    }
    void paintOverChildren(juce::Graphics& g) override {
        if (rows.empty()) centredMessage(g, "No CD tracks in the analysed stretch.", table.getBounds());
    }

    int getNumRows() override { return int(rows.size()); }
    void paintRowBackground(juce::Graphics& g, int row, int, int, bool selected) override {
        g.fillAll(row % 2 ? colours::panel2 : colours::panel);
        if (selected) g.fillAll(colours::accent.withAlpha(0.22f));
    }
    void paintCell(juce::Graphics& g, int row, int column, int w, int h, bool) override {
        if (row < 0 || row >= int(rows.size()) || column < cNumber || column >= cEnd) return;
        const auto& r = rows[size_t(row)];
        g.setColour(r.outlier[column] ? kWarn : colours::text);
        g.setFont(column == cTitle ? uiFont(13.0f) : monoFont(12.0f));
        g.drawText(r.text[column], 5, 0, w - 8, h, column == cTitle ? juce::Justification::centredLeft : juce::Justification::centredRight, true);
    }
    void sortOrderChanged(int column, bool isForwards) override {
        sortColumn = column;
        forwards = isForwards;
        table.deselectAllRows();
        sortRows();
        table.updateContent();
        table.repaint();
    }
    void cellDoubleClicked(int row, int, const juce::MouseEvent&) override {
        if (row >= 0 && row < int(rows.size())) owner.locate(rows[size_t(row)].start);
    }

    AnalysisPanel& owner;
    std::vector<Row> rows;
    int sortColumn = cNumber;
    bool forwards = true;
    juce::Rectangle<int> legendArea;
    juce::TableListBox table{"Tracks", nullptr};
};

// ------------------------------------------------------------------------------------ graphs

struct AnalysisPanel::GraphsPage : public juce::Component {
    static constexpr int kLeft = 44, kRight = 10, kTop = 24, kAxis = 16, kTitle = 16;

    explicit GraphsPage(AnalysisPanel& o) : owner(o) {}

    const dsp::AnalysisResult* result() const { return owner.model_.processed.get(); }
    double startTime() const { return result() != nullptr ? result()->offset : 0.0; }
    double span() const {
        auto* r = result();
        if (r == nullptr) return 0.0;
        return r->length > 0 ? r->length : double(r->map.shortTerm.size()) * r->map.hopSec;
    }
    float xAt(double t) const { return float(plot.getX() + (t - startTime()) / span() * plot.getWidth()); }
    double timeAt(float x) const { return startTime() + juce::jlimit(0.0, 1.0, double(x - float(plot.getX())) / juce::jmax(1, plot.getWidth())) * span(); }

    void rebuild() {
        spectrogram = {};
        auto* r = result();
        if (r != nullptr && r->map.specBands > 0) {
            const auto& m = r->map;
            const int bands = m.specBands, frames = int(m.spec.size()) / bands;
            if (frames > 0) {
                const int width = juce::jmin(frames, 3000);
                spectrogram = juce::Image(juce::Image::RGB, width, bands, true);
                juce::Image::BitmapData pixels(spectrogram, juce::Image::BitmapData::writeOnly);
                for (int x = 0; x < width; ++x) {
                    const int f0 = int(juce::int64(x) * frames / width), f1 = juce::jmax(f0 + 1, int(juce::int64(x + 1) * frames / width));
                    for (int b = 0; b < bands; ++b) {
                        float level = -150.0f;
                        for (int f = f0; f < f1; ++f) level = juce::jmax(level, m.spec[size_t(f) * size_t(bands) + size_t(b)]);
                        pixels.setPixelColour(x, bands - 1 - b, heat(level));
                    }
                }
            }
        }
        repaint();
    }

    static juce::Colour heat(float db) {
        const float t = juce::jlimit(0.0f, 1.0f, (db + 90.0f) / 80.0f);
        const juce::Colour stops[] = {juce::Colour(0xff0a0f2c), juce::Colour(0xff1b9e9a), juce::Colour(0xffe8d44d), juce::Colour(0xffffffff)};
        const float s = t * 3.0f;
        const int i = juce::jmin(2, int(s));
        return stops[i].interpolatedWith(stops[i + 1], s - float(i));
    }

    void resized() override {
        plot = getLocalBounds().withTrimmedLeft(kLeft).withTrimmedRight(kRight).withTrimmedTop(kTop).withTrimmedBottom(kAxis);
        auto r = plot;
        const int h = juce::jmax(0, r.getHeight() - 4 * kTitle);
        const int heights[] = {h * 36 / 100, h * 18 / 100, h * 16 / 100};
        for (int i = 0; i < 4; ++i) {
            titles[i] = r.removeFromTop(kTitle);
            lanes[i] = i < 3 ? r.removeFromTop(heights[i]) : r;
        }
    }

    // One point per pixel column: the mean of the values above `floor`; gaps break the line.
    void drawSeries(juce::Graphics& g, const std::vector<float>& v, double offset, double hop, juce::Rectangle<int> lane,
                    float lo, float hi, float floor, juce::Colour colour, juce::Path* area = nullptr) const {
        if (v.empty() || hop <= 0 || lane.isEmpty()) return;
        juce::Path path;
        bool open = false;
        float lastX = 0;
        const float zeroY = juce::jmap(0.0f, lo, hi, float(lane.getBottom()), float(lane.getY()));
        auto closeArea = [&] {
            if (area != nullptr && open) { area->lineTo(lastX, zeroY); area->closeSubPath(); }
        };
        for (int px = 0; px < plot.getWidth(); ++px) {
            const float x = float(plot.getX() + px);
            const auto i0 = juce::int64(std::floor((timeAt(x) - offset) / hop));
            const auto i1 = juce::jmax(i0 + 1, juce::int64(std::floor((timeAt(x + 1.0f) - offset) / hop)));
            double sum = 0;
            int n = 0;
            for (auto i = juce::jmax(juce::int64(0), i0); i < juce::jmin(juce::int64(v.size()), i1); ++i)
                if (v[size_t(i)] > floor) { sum += v[size_t(i)]; ++n; }
            if (n == 0) { closeArea(); open = false; continue; }
            const float y = juce::jmap(juce::jlimit(lo, hi, float(sum / n)), lo, hi, float(lane.getBottom()), float(lane.getY()));
            if (area != nullptr) {
                const float below = juce::jmax(y, zeroY);
                if (!open) area->startNewSubPath(x, zeroY);
                area->lineTo(x, below);
            }
            if (!open) path.startNewSubPath(x, y);
            else path.lineTo(x, y);
            open = true;
            lastX = x;
        }
        closeArea();
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(1.3f));
    }

    void gridLine(juce::Graphics& g, juce::Rectangle<int> lane, float y, const juce::String& label, juce::Colour colour) const {
        g.setColour(colour);
        g.fillRect(float(lane.getX()), y, float(lane.getWidth()), 1.0f);
        g.setColour(colours::dim);
        g.setFont(uiFont(11.0f));
        g.drawText(label, 0, juce::roundToInt(y) - 7, kLeft - 6, 14, juce::Justification::centredRight, false);
    }

    void paint(juce::Graphics& g) override {
        auto* r = result();
        if (r == nullptr || span() <= 0 || plot.getWidth() < 20 || plot.getHeight() < 100) {
            centredMessage(g, "Nothing to draw yet.", getLocalBounds());
            return;
        }
        const auto& m = r->map;
        const auto* raw = owner.model_.raw.get();
        for (auto& lane : lanes) { g.setColour(colours::panel); g.fillRect(lane); }

        heading(g, "Short-term loudness (LUFS)", titles[0]);
        heading(g, "Peak-to-loudness (dB)", titles[1]);
        heading(g, "Correlation", titles[2]);
        heading(g, "Spectrum over time", titles[3]);
        if (raw != nullptr) {
            g.setFont(uiFont(11.0f));
            g.setColour(colours::accent);
            g.drawText("Master", titles[0].withTrimmedRight(100), juce::Justification::centredRight, false);
            g.setColour(colours::dim);
            g.drawText("Unprocessed mix", titles[0], juce::Justification::centredRight, false);
        }

        const auto& a = lanes[0];
        for (int v = 0; v >= -36; v -= 6)
            gridLine(g, a, juce::jmap(float(v), -40.0f, 0.0f, float(a.getBottom()), float(a.getY())), juce::String(v), colours::line);
        if (raw != nullptr)
            drawSeries(g, raw->map.shortTerm, raw->offset, raw->map.hopSec, a, -40.0f, 0.0f, -100.0f, colours::dim.withAlpha(0.7f));
        drawSeries(g, m.shortTerm, r->offset, m.hopSec, a, -40.0f, 0.0f, -100.0f, colours::accent);

        const auto& b = lanes[1];
        for (int v : {0, 10, 20})
            gridLine(g, b, juce::jmap(float(v), 0.0f, 20.0f, float(b.getBottom() - 1), float(b.getY())), juce::String(v), colours::line);
        const float denseY = juce::jmap(6.0f, 0.0f, 20.0f, float(b.getBottom()), float(b.getY()));
        const float dashes[] = {5.0f, 4.0f};
        g.setColour(kWarn.withAlpha(0.7f));
        g.drawDashedLine({float(b.getX()), denseY, float(b.getRight()), denseY}, dashes, 2);
        g.setFont(uiFont(11.0f));
        g.drawText("dense", b.getRight() - 50, int(denseY) - 14, 46, 13, juce::Justification::centredRight, false);
        drawSeries(g, m.plr, r->offset, m.hopSec, b, 0.0f, 20.0f, 0.001f, colours::wave);

        const auto& c = lanes[2];
        for (int v : {1, 0, -1})
            gridLine(g, c, juce::jmap(float(v), -1.0f, 1.0f, float(c.getBottom() - 1), float(c.getY())),
                     v > 0 ? juce::String("+1") : juce::String(v), v == 0 ? colours::dim.withAlpha(0.6f) : colours::line);
        {
            juce::Path below;
            drawSeries(g, m.correlation, r->offset, m.hopSec, c, -1.0f, 1.0f, -2.0f, colours::ok, &below);
            g.setColour(colours::error.withAlpha(0.45f));
            g.fillPath(below);
        }

        paintSpectrum(g, *r);
        paintMarks(g, *r);
        paintHover(g, *r);
    }

    void paintSpectrum(juce::Graphics& g, const dsp::AnalysisResult& r) const {
        const auto& lane = lanes[3];
        const auto& m = r.map;
        if (!spectrogram.isValid() || lane.isEmpty()) return;
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(lane);
            const double frames = double(int(m.spec.size()) / m.specBands);
            const float x0 = float(lane.getX());
            const float x1 = xAt(r.offset + frames * m.specHopSec);
            g.drawImage(spectrogram, juce::Rectangle<float>(x0, float(lane.getY()), x1 - x0, float(lane.getHeight())),
                        juce::RectanglePlacement::stretchToFit);
        }
        if (m.specCentres.size() < 2) return;
        // Bands are evenly spaced on a log scale, each one row of the image.
        const double first = std::log(m.specCentres.front()), step = (std::log(m.specCentres.back()) - first) / double(m.specCentres.size() - 1);
        g.setFont(uiFont(11.0f));
        g.setColour(colours::dim);
        for (auto [hz, label] : {std::pair<double, const char*>{100.0, "100"}, {1000.0, "1k"}, {10000.0, "10k"}}) {
            const double row = (std::log(hz) - first) / step + 0.5;
            const auto y = float(lane.getBottom() - row / double(m.specCentres.size()) * lane.getHeight());
            if (y > float(lane.getY()) && y < float(lane.getBottom()))
                g.drawText(label, 0, int(y) - 7, kLeft - 6, 14, juce::Justification::centredRight, false);
        }
    }

    void paintMarks(juce::Graphics& g, const dsp::AnalysisResult& r) const {
        const double from = startTime(), to = from + span();
        g.setFont(uiFont(11.0f));
        float lastLabel = -100.0f;
        for (size_t i = 0; i < r.tracks.size(); ++i) {
            const auto& t = r.tracks[i];
            if (t.end <= t.start || t.end <= from || t.start >= to) continue;
            const float x = xAt(juce::jmax(from, t.start));
            g.setColour(colours::text.withAlpha(0.25f));
            g.fillRect(x, float(plot.getY()), 1.0f, float(plot.getHeight()));
            if (x - lastLabel >= 18.0f) {
                g.setColour(colours::dim);
                g.drawText(juce::String(int(i) + 1), int(x) + 2, 1, 22, 13, juce::Justification::centredLeft, false);
                lastLabel = x;
            }
        }
        for (const auto& p : r.problems) {
            if (p.start < from || p.start > to || owner.model_.dismissed.contains(juce::String(p.key()))) continue;
            const float x = xAt(p.start), y = float(plot.getY());
            juce::Path mark;
            mark.addTriangle(x - 4.0f, y - 8.0f, x + 4.0f, y - 8.0f, x, y);
            g.setColour(p.kind == dsp::Problem::Outlier ? colours::accent : p.severe ? colours::error : kWarn);
            g.fillPath(mark);
        }
        g.setColour(colours::dim);
        const int ticks = juce::jmax(2, plot.getWidth() / 130);
        for (int i = 0; i <= ticks; ++i) {
            const double t = from + span() * i / ticks;
            const int x = juce::jlimit(plot.getX(), plot.getRight() - 64, int(xAt(t)) - 32);
            g.drawText(msfString(t), x, plot.getBottom() + 2, 64, 13, juce::Justification::centred, false);
        }
    }

    void paintHover(juce::Graphics& g, const dsp::AnalysisResult& r) const {
        if (hoverX < 0) return;
        const double t = timeAt(float(hoverX));
        g.setColour(colours::text.withAlpha(0.7f));
        g.fillRect(float(hoverX), float(plot.getY()), 1.0f, float(plot.getHeight()));
        const auto& m = r.map;
        const double at = t - r.offset;
        const double st = m.valueAt(m.shortTerm, at), plr = m.valueAt(m.plr, at), corr = m.valueAt(m.correlation, at);
        const juce::String lines[] = {msfString(t), "Short-term  " + (st > -100 ? juce::String(st, 1) + " LUFS" : juce::String("--")),
                                      "PLR         " + (plr > 0.001 ? juce::String(plr, 1) + " dB" : juce::String("--")),
                                      "Correlation " + (m.correlation.empty() ? juce::String("--") : juce::String(corr, 2))};
        juce::Rectangle<int> box(hoverX + 10, plot.getY() + 6, 168, 68);
        if (box.getRight() > plot.getRight()) box.setX(hoverX - 10 - box.getWidth());
        g.setColour(colours::panel2.withAlpha(0.95f));
        g.fillRoundedRectangle(box.toFloat(), 4.0f);
        g.setColour(colours::line.brighter(0.4f));
        g.drawRoundedRectangle(box.toFloat(), 4.0f, 1.0f);
        g.setColour(colours::text);
        g.setFont(monoFont(11.5f));
        auto inner = box.reduced(7, 4);
        for (auto& line : lines) g.drawText(line, inner.removeFromTop(15), juce::Justification::centredLeft, false);
    }

    bool inPlot(juce::Point<int> p) const { return result() != nullptr && span() > 0 && p.x >= plot.getX() && p.x < plot.getRight(); }
    void mouseMove(const juce::MouseEvent& e) override {
        const int x = inPlot(e.getPosition()) ? e.x : -1;
        if (x != hoverX) { hoverX = x; repaint(); }
    }
    void mouseExit(const juce::MouseEvent&) override { hoverX = -1; repaint(); }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu() && !e.mouseWasDraggedSinceMouseDown() && inPlot(e.getPosition())) owner.locate(timeAt(float(e.x)));
    }

    AnalysisPanel& owner;
    juce::Image spectrogram;
    juce::Rectangle<int> plot, titles[4], lanes[4];
    int hoverX = -1;
};

// ------------------------------------------------------------------------------------ what the mastering did

struct AnalysisPanel::ChangesPage : public juce::Component, private juce::ListBoxModel {
    struct Row { juce::String cells[5]; double start = 0; };

    explicit ChangesPage(AnalysisPanel& o) : owner(o) {
        setupList(list, 22);
        addChildComponent(list);
    }
    ~ChangesPage() override { closeList(list); }

    bool available() const { return owner.model_.processed != nullptr && owner.model_.raw != nullptr; }

    void rebuild() {
        const auto pos = list.getVerticalPosition();
        rows.clear();
        curve.clear();
        if (available()) {
            const auto& after = *owner.model_.processed;
            const auto& before = *owner.model_.raw;
            const auto arrow = juce::String::fromUTF8(" \xe2\x86\x92 ");
            auto delta = [](double x, double y, const char* unit) {
                return usable(x) && usable(y) ? signedNum(x - y) + unit : juce::String("--");
            };
            for (size_t i = 0; i < after.tracks.size() && i < before.tracks.size(); ++i) {
                const auto& p = after.tracks[i];
                const auto& q = before.tracks[i];
                if (p.end <= p.start) continue;
                const bool both = usable(p.lufs) && usable(q.lufs);
                const bool peaks = both && usable(p.truePeakDb) && usable(q.truePeakDb);
                Row row;
                row.start = p.start;
                row.cells[0] = juce::String(int(i) + 1) + "  " + trackTitle(owner.model_, int(i));
                row.cells[1] = delta(p.lufs, q.lufs, " LU");
                row.cells[2] = both ? delta(p.lra, q.lra, " LU") : juce::String("--");
                row.cells[3] = peaks ? delta(p.plrDb, q.plrDb, " dB") : juce::String("--");
                row.cells[4] = num(q.truePeakDb) + arrow + num(p.truePeakDb);
                rows.push_back(row);
            }
            const auto& centres = after.bandCentres;
            const size_t n = std::min({centres.size(), after.bandsDb.size(), before.bandsDb.size()});
            double sum = 0;
            int count = 0;
            for (size_t i = 0; i < n; ++i) {
                if (after.bandsDb[i] <= -149.0f || before.bandsDb[i] <= -149.0f) continue;
                const double d = after.bandsDb[i] - before.bandsDb[i];
                curve.push_back({float(centres[i]), float(d)});
                if (centres[i] >= 250 && centres[i] < 2100) { sum += d; ++count; }
            }
            if (count == 0) curve.clear();
            for (auto& point : curve) point.y -= float(sum / juce::jmax(1, count));
        }
        list.setVisible(available());
        list.updateContent();
        list.setVerticalPosition(pos);
        list.repaint();
        repaint();
    }

    juce::Rectangle<int> column(juce::Rectangle<int> row, int index) const {
        const int widths[] = {104, 84, 130, 130};   // the last four columns
        auto r = row.reduced(8, 0);
        juce::Rectangle<int> cells[4];
        for (int i = 3; i >= 0; --i) cells[i] = r.removeFromRight(widths[i]);
        return index == 0 ? r : cells[index - 1];
    }

    void resized() override {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop(20);
        list.setBounds(r.removeFromTop(juce::jmax(50, r.getHeight() / 2 - 10)));
        r.removeFromTop(12);
        curveTitle = r.removeFromTop(16);
        r.removeFromTop(6);
        curveArea = r.withTrimmedLeft(36).withTrimmedRight(12).withTrimmedBottom(18);
    }

    void paint(juce::Graphics& g) override {
        if (!available()) {
            centredMessage(g, "Analyse again to compare with the unprocessed mix.", getLocalBounds());
            return;
        }
        const char* names[] = {"Track", "Loudness", "LRA", "Peak-to-loudness", "True peak (dBTP)"};
        const auto header = headerArea.withWidth(list.getVisibleRowWidth() > 0 ? list.getVisibleRowWidth() : headerArea.getWidth());
        for (int i = 0; i < 5; ++i)
            heading(g, names[i], column(header, i));

        heading(g, "Average tonal change made by the chain (loudness change removed)", curveTitle);
        const auto area = curveArea.toFloat();
        if (area.getHeight() < 40) return;
        g.setColour(colours::panel);
        g.fillRect(area);
        auto xOf = [&](double hz) { return area.getX() + float(std::log(hz / 22.0) / std::log(1000.0)) * area.getWidth(); };
        auto yOf = [&](float db) { return area.getCentreY() - juce::jlimit(-12.0f, 12.0f, db) / 24.0f * area.getHeight(); };
        g.setFont(uiFont(11.0f));
        for (int db = -12; db <= 12; db += 3) {
            const float y = yOf(float(db));
            g.setColour(db == 0 ? colours::dim : colours::line);
            g.fillRect(area.getX(), y, area.getWidth(), 1.0f);
            if (area.getHeight() >= 120 || db % 6 == 0) {
                g.setColour(colours::dim);
                g.drawText((db > 0 ? "+" : "") + juce::String(db), curveArea.getX() - 36, int(y) - 7, 30, 14, juce::Justification::centredRight, false);
            }
        }
        const std::pair<double, const char*> marks[] = {{31.25, "31"}, {62.5, "63"}, {125, "125"}, {250, "250"}, {500, "500"},
                                                        {1000, "1k"}, {2000, "2k"}, {4000, "4k"}, {8000, "8k"}, {16000, "16k"}};
        for (auto& [hz, label] : marks) {
            const float x = xOf(hz);
            g.setColour(colours::line);
            g.fillRect(x, area.getY(), 1.0f, area.getHeight());
            g.setColour(colours::dim);
            g.drawText(label, int(x) - 20, curveArea.getBottom() + 3, 40, 13, juce::Justification::centred, false);
        }
        std::vector<juce::Point<float>> pts;
        for (auto& c : curve)
            if (c.x >= 22.0f && c.x <= 22000.0f) pts.push_back({xOf(c.x), yOf(c.y)});
        if (pts.size() < 2) return;
        juce::Path path;
        path.startNewSubPath(pts[0]);
        for (size_t i = 0; i + 1 < pts.size(); ++i) {   // Catmull-Rom through the band values
            const auto p0 = pts[i > 0 ? i - 1 : 0], p1 = pts[i], p2 = pts[i + 1], p3 = pts[std::min(i + 2, pts.size() - 1)];
            path.cubicTo(p1 + (p2 - p0) / 6.0f, p2 - (p3 - p1) / 6.0f, p2);
        }
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(curveArea);
        g.setColour(colours::accent);
        g.strokePath(path, juce::PathStrokeType(2.0f));
    }

    int getNumRows() override { return int(rows.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override {
        if (row < 0 || row >= int(rows.size())) return;
        g.fillAll(row % 2 ? colours::panel2 : colours::panel);
        if (selected) g.fillAll(colours::accent.withAlpha(0.22f));
        g.setColour(colours::text);
        for (int i = 0; i < 5; ++i) {
            g.setFont(i == 0 ? uiFont(13.0f) : monoFont(12.0f));
            g.drawText(rows[size_t(row)].cells[i], column({0, 0, w, h}, i), juce::Justification::centredLeft, true);
        }
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override {
        if (row >= 0 && row < int(rows.size())) owner.locate(rows[size_t(row)].start);
    }

    AnalysisPanel& owner;
    std::vector<Row> rows;
    std::vector<juce::Point<float>> curve;   // x = Hz, y = dB
    juce::Rectangle<int> headerArea, curveTitle, curveArea;
    juce::ListBox list{"Changes", this};
};

// ------------------------------------------------------------------------------------ the panel

AnalysisPanel::AnalysisPanel()
    : findings_(std::make_unique<FindingsPage>(*this)), tracks_(std::make_unique<TracksPage>(*this)),
      graphs_(std::make_unique<GraphsPage>(*this)), changes_(std::make_unique<ChangesPage>(*this)) {
    keepFresh_.setColour(juce::ToggleButton::textColourId, colours::text);
    keepFresh_.setColour(juce::ToggleButton::tickColourId, colours::accent);
    keepFresh_.setToggleState(model_.keepFresh, juce::dontSendNotification);
    keepFresh_.onClick = [this] {
        model_.keepFresh = keepFresh_.getToggleState();
        if (onKeepFresh) onKeepFresh(model_.keepFresh);
    };
    styleButton(analyseInOut_);
    styleButton(analyse_, true);
    styleButton(resetTrim_);
    analyseInOut_.onClick = [this] { if (onAnalyse) onAnalyse(true); };
    analyse_.onClick = [this] { if (onAnalyse) onAnalyse(false); };
    resetTrim_.onClick = [this] { if (onResetTrim) onResetTrim(); };
    for (auto* c : std::initializer_list<juce::Component*>{&keepFresh_, &analyseInOut_, &analyse_}) addAndMakeVisible(*c);
    addChildComponent(resetTrim_);
    for (int i = 0; i < 4; ++i) {
        styleButton(tabs_[i]);
        tabs_[i].setClickingTogglesState(true);
        tabs_[i].setRadioGroupId(9100);
        tabs_[i].onClick = [this, i] { showTab(i); };
        addAndMakeVisible(tabs_[i]);
    }
    for (auto* page : std::initializer_list<juce::Component*>{findings_.get(), tracks_.get(), graphs_.get(), changes_.get()})
        addChildComponent(*page);
    tabs_[0].setToggleState(true, juce::dontSendNotification);
    showTab(0);
    setSize(980, 680);
}

AnalysisPanel::~AnalysisPanel() = default;   // each page closes its own list

const AnalysisModel& AnalysisPanel::model() const { return model_; }

void AnalysisPanel::setModel(const AnalysisModel& m) {
    const bool hadTrim = std::abs(model_.masterTrimDb) > 0.001;
    model_ = m;
    keepFresh_.setToggleState(model_.keepFresh, juce::dontSendNotification);
    const bool hasTrim = std::abs(model_.masterTrimDb) > 0.001;
    resetTrim_.setVisible(hasTrim);
    tabs_[3].setAlpha(model_.raw != nullptr ? 1.0f : 0.5f);
    findings_->rebuild();
    tracks_->rebuild();
    graphs_->rebuild();
    changes_->rebuild();
    if (hasTrim != hadTrim) resized();
    repaint();
}

void AnalysisPanel::showTab(int tab) {
    tab_ = tab;
    tabs_[tab].setToggleState(true, juce::dontSendNotification);   // (also when switched from code)
    findings_->setVisible(tab == 0);
    tracks_->setVisible(tab == 1);
    graphs_->setVisible(tab == 2);
    changes_->setVisible(tab == 3);
}

void AnalysisPanel::resized() {
    auto r = getLocalBounds().reduced(12);
    auto top = r.removeFromTop(38);
    auto buttons = top.withSizeKeepingCentre(top.getWidth(), 28);
    analyse_.setBounds(buttons.removeFromRight(120));
    buttons.removeFromRight(6);
    analyseInOut_.setBounds(buttons.removeFromRight(120));
    buttons.removeFromRight(10);
    keepFresh_.setBounds(buttons.removeFromRight(140));
    top.setRight(keepFresh_.getX() - 10);
    scopeArea_ = top.removeFromTop(20);
    statusArea_ = top;

    trimArea_ = {};
    if (std::abs(model_.masterTrimDb) > 0.001) {
        r.removeFromTop(4);
        trimArea_ = r.removeFromTop(22);
        const juce::String longest = "Master trim: -00.0 dB (lowers everything after the plugins, in playback and exports)";
        const int textWidth = int(std::ceil(juce::GlyphArrangement::getStringWidth(uiFont(13.0f), longest)));
        resetTrim_.setBounds(juce::jmin(trimArea_.getX() + textWidth, trimArea_.getRight() - 64), trimArea_.getY(), 64, 22);
        trimArea_.setRight(resetTrim_.getX() - 6);
    }
    r.removeFromTop(8);
    metersArea_ = r.removeFromTop(58);
    r.removeFromTop(10);

    auto tabRow = r.removeFromTop(28);
    const int widths[] = {100, 90, 90, 180};
    for (int i = 0; i < 4; ++i) {
        tabs_[i].setBounds(tabRow.removeFromLeft(widths[i]));
        tabRow.removeFromLeft(4);
    }
    r.removeFromTop(10);
    findings_->setBounds(r);
    tracks_->setBounds(r);
    graphs_->setBounds(r);
    changes_->setBounds(r);
}

void AnalysisPanel::paint(juce::Graphics& g) {
    g.fillAll(colours::bg);

    g.setColour(colours::text);
    g.setFont(uiFont(15.0f, true));
    g.drawText(model_.scope, scopeArea_, juce::Justification::centredLeft, true);
    const bool warning = model_.status.startsWithChar('!');
    juce::String status = warning ? model_.status.substring(1).trimStart() : model_.status;
    if (model_.references > 0)
        status << (status.isEmpty() ? "" : "   |   ") << "Compared with " << model_.references
               << (model_.references == 1 ? " reference" : " references");
    g.setColour(warning ? kWarn : colours::dim);
    g.setFont(uiFont(13.0f));
    g.drawText(status, statusArea_, juce::Justification::centredLeft, true);

    if (!trimArea_.isEmpty()) {
        const double trim = model_.masterTrimDb;
        g.setColour(colours::text);
        g.drawFittedText("Master trim: " + juce::String(trim, 1) + " dB (" + (trim < 0 ? "lowers" : "raises") +
                             " everything after the plugins, in playback and exports)",
                         trimArea_, juce::Justification::centredLeft, 1);
    }

    const auto* r = model_.processed.get();
    const double none = -INFINITY;
    const bool plr = r != nullptr && usable(r->truePeakDb) && usable(r->lufs);
    const std::pair<const char*, juce::String> meters[] = {
        {"Integrated LUFS", num(r != nullptr ? r->lufs : none)},
        {"LRA (LU)", num(r != nullptr && usable(r->lufs) ? r->lra : none)},
        {"True peak dBTP", num(r != nullptr ? r->truePeakDb : none)},
        {"Peak-to-loudness (dB)", num(plr ? r->truePeakDb - r->lufs : none)},
        {"Max short-term LUFS", num(r != nullptr ? r->maxShortTerm : none)}};
    g.setColour(colours::panel);
    g.fillRoundedRectangle(metersArea_.toFloat(), 5.0f);
    auto area = metersArea_;
    const int w = area.getWidth() / 5;
    for (int i = 0; i < 5; ++i) {
        auto cell = area.removeFromLeft(w);
        if (i > 0) {
            g.setColour(colours::line);
            g.fillRect(cell.getX(), cell.getY() + 8, 1, cell.getHeight() - 16);
        }
        cell.reduce(4, 6);
        g.setColour(colours::text);
        g.setFont(monoFont(24.0f, true));
        g.drawText(meters[i].second, cell.removeFromTop(30), juce::Justification::centred, false);
        g.setColour(colours::dim);
        g.setFont(uiFont(11.0f));
        g.drawText(meters[i].first, cell, juce::Justification::centred, true);
    }
}

}  // namespace lathe

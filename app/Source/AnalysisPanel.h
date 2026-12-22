// Analysis panel: shows what the analyser measured (findings, per-track numbers, graphs over
// time, and what the chain changed against the unprocessed mix). It holds no analysis logic;
// the owner hands it a model and wires the hooks.
#pragma once

#include "Theme.h"
#include "../../core/dsp/Analyzer.h"
#include <functional>
#include <memory>

namespace lathe {

struct AnalysisModel {
    std::shared_ptr<const dsp::AnalysisResult> processed;   // the master (never null when shown)
    std::shared_ptr<const dsp::AnalysisResult> raw;         // the unprocessed mix, same stretch (may be null)
    juce::StringArray dismissed;                            // Problem::key() values the user has dismissed
    juce::StringArray trackNames;                           // CD track titles, index 0 = track 1 (may be shorter than tracks; fall back to "Track N")
    juce::String scope;                                     // e.g. "Whole programme" or "In-Out 02:10:00 to 05:31:12"
    juce::String status;                                    // e.g. "Up to date", "Updating... 40%"; a leading '!' = warning colour
    double masterTrimDb = 0;                                // shown with a Reset button when non-zero
    bool keepFresh = true;                                  // the "Keep up to date" tick box
    int references = 0;                                     // how many reference tracks were compared
};

class AnalysisPanel : public juce::Component {
public:
    AnalysisPanel();
    ~AnalysisPanel() override;
    void setModel(const AnalysisModel& m);          // replaces everything shown; keeps the current tab, scroll positions and sort where possible
    const AnalysisModel& model() const;

    std::function<void(double seconds)> onLocate;                 // go to this timeline time
    std::function<juce::String(const dsp::Problem&)> fixLabel;    // label for the fix button of a finding, empty = no fix offered
    std::function<void(const dsp::Problem&)> onFix;
    std::function<void(const dsp::Problem&, bool dismiss)> onDismiss;   // dismiss (true) or bring back (false)
    std::function<void(bool inOutOnly)> onAnalyse;                // "Analyse Again" / "Analyse In-Out"
    std::function<void(bool)> onKeepFresh;                        // tick box changed
    std::function<void()> onResetTrim;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct FindingsPage;
    struct TracksPage;
    struct GraphsPage;
    struct ChangesPage;

    void showTab(int tab);
    void locate(double seconds) { if (onLocate) onLocate(seconds); }

    AnalysisModel model_;
    juce::ToggleButton keepFresh_{"Keep up to date"};
    juce::TextButton analyseInOut_{"Analyse In-Out"}, analyse_{"Analyse Again"}, resetTrim_{"Reset"};
    juce::TextButton tabs_[4]{juce::TextButton("Findings"), juce::TextButton("Tracks"), juce::TextButton("Graphs"),
                              juce::TextButton("What the mastering did")};
    std::unique_ptr<FindingsPage> findings_;
    std::unique_ptr<TracksPage> tracks_;
    std::unique_ptr<GraphsPage> graphs_;
    std::unique_ptr<ChangesPage> changes_;
    juce::Rectangle<int> scopeArea_, statusArea_, trimArea_, metersArea_;
    int tab_ = 0;
};

}  // namespace lathe

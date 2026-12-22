// What Analyse checks beyond the rendered master:
//  - the source files themselves (bit depth really used, nothing above 20 kHz in a hi-res file,
//    the high-frequency cutoff of something made from an MP3 or AAC), and recording faults and
//    clicks in the regions, at timeline times;
//  - reference tracks, measured the same way as the master, for the album comparison.
#pragma once

#include "Repair.h"
#include "Session.h"
#include "../../core/dsp/Analyzer.h"

#include <functional>

namespace lathe {

// Findings in the sources heard in [range] (the whole programme when empty), at timeline times.
// `trackAt` gives the 1-based CD track at a time (0 outside tracks).
std::vector<dsp::Problem> scanSources(juce::AudioFormatManager& fm, const Session& s, juce::Range<double> range,
                                      const std::function<bool(double)>& keep);

// One source file's format checks (exposed for tests). Empty text = nothing to report.
struct SourceVerdict {
    juce::StringArray notes;     // plain-English findings
    bool sixteenBitInBigger = false, emptyAboveTwenty = false, lossyCutoff = false;
};
SourceVerdict checkSourceFile(juce::AudioFormatManager& fm, const juce::File& f);

// A reference track measured like the master (loudness, peak-to-loudness, tonal balance).
bool profileReference(juce::AudioFormatManager& fm, const juce::File& f, dsp::ReferenceProfile& out);

}  // namespace lathe

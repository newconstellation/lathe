// The editable project, modelled as an EDL:
//  - Regions: a span of a source file (source in/out) placed on a lane at a destination time.
//    Overlapping regions on one lane crossfade automatically.
//  - Markers: PQ markers (track start, index, pause start, end of disc) on the timeline,
//    independent of the audio but optionally attached to a region so they move with it.
//  - Disc metadata and the plugin chain state.
// Pure data + layout maths; no audio I/O here.
#pragma once

#include "../../core/cd/Disc.h"

#include <juce_core/juce_core.h>

namespace lathe {

enum class FadeShape { Linear = 0, EqualPower, SCurve, Exponential, Logarithmic, Custom };
constexpr int kNumFadeShapes = 6;
juce::String fadeShapeName(FadeShape s);
// Gain (0..1) of a fade-in at position x in [0,1]. Fade-outs use 1-x.
// Custom: the gain halfway through is `dbDown` below unity (3 dB = equal power, 6 dB = linear
// amplitude), and `alpha` (0..1) bends the curve towards an S shape around that point.
double fadeGain(FadeShape s, double x, double dbDown = 3.0, double alpha = 0.0);

struct GainPoint {
    double t = 0;    // seconds from region start
    double db = 0;
};

// A repair: `length` samples of the region's source file from `pos` are replaced, as it plays, by
// the audio at `offset` in a small patch file (stereo, 32-bit float). The source is never changed.
struct Patch {
    juce::int64 pos = 0;
    int length = 0;
    juce::String file;        // full path of the patch file
    juce::int64 offset = 0;   // first sample of this patch in it
    bool operator==(const Patch& o) const { return pos == o.pos && length == o.length && file == o.file && offset == o.offset; }
};

struct Region {
    int id = 0;
    juce::File file;
    juce::String name;
    double fileRate = 44100;
    juce::int64 fileLength = 0;
    juce::int64 srcIn = 0, srcOut = 0;   // source samples [in, out)
    int lane = 0;
    double start = 0;                    // destination time, seconds
    double gainDb = 0;
    bool mute = false;
    bool invert = false;                 // polarity
    double fadeIn = 0, fadeOut = 0;      // seconds (overlaps on the same lane extend these automatically)
    FadeShape fadeInShape = FadeShape::EqualPower, fadeOutShape = FadeShape::EqualPower;
    // Edit Fade detail. Offsets move a fade inside the region (the fade-in starts this long after
    // the region start, silent before; the fade-out ends this long before the region end). With
    // "manual", the fade keeps its own length instead of stretching to cover the overlap.
    double fadeInOffset = 0, fadeOutOffset = 0;
    double fadeInDb = 3.0, fadeOutDb = 3.0, fadeInAlpha = 0, fadeOutAlpha = 0;   // Custom shape
    bool fadeInManual = false, fadeOutManual = false;
    juce::Array<GainPoint> envelope;     // empty = flat
    juce::String fxState;                // region effects chain (base64), empty = none
    // A print made through an External Gear insert: it already holds the master plugins up to and
    // including that insert, so it joins the master chain after it. 0 = ordinary material.
    int afterGear = 0;
    juce::Array<int> printOf;            // the regions muted in its favour (to switch back to the live gear)
    juce::Array<Patch> patches;          // repairs, in source-file positions (later ones win where they overlap)
    juce::int64 syncPoint = -1;          // a spot to line up with other regions (source-file sample; -1 = none)

    double length() const { return double(srcOut - srcIn) / fileRate; }
    double end() const { return start + length(); }
    double envelopeDb(double t) const;   // linear interpolation between points
};

struct Marker {
    enum Type { TrackStart = 0, Index, PauseStart, EndOfDisc };
    int id = 0;
    Type type = TrackStart;
    double t = 0;                // seconds on the timeline
    int attachedRegion = 0;      // region id, 0 = free; attached markers move with their region
    // Track metadata (TrackStart only)
    std::string isrc;
    bool copyPermitted = false, preEmphasis = false, scms = false;
    cd::CdText text;
    // Label-copy credits (paperwork and tags only, not written to the disc)
    std::string publisher, pro;
    bool explicitContent = false;
    // PQ offset for this track start (frames earlier), used when offsetDefault is off.
    int offsetFrames = 0;
    bool offsetDefault = true;
    bool locked = false;   // stays at its time: not moved by ripples, region moves or drags
};

// ---- Products: the same programme cut into physical units (CDs, LP sides, tape sides) ----
enum class ProductKind { CD = 0, LP12_33, LP12_45, LP10_33, Single7_45, Cassette, kCount };

struct ProductSpec {
    const char* name;        // "CD", "12\" LP (33 1/3)"
    const char* unitNoun;    // "Disc", "Side"
    double target;           // recommended maximum per unit, seconds
    double hardMax;          // beyond this the unit can't be made
    bool sides;              // units come in pairs (A/B) on one physical item
    bool cdFormat;           // 44.1 kHz / 16-bit DDP per unit; otherwise hi-res side files
};
const ProductSpec& productSpec(ProductKind k);

// One unit is a window on the timeline with its own fades. Fades belong to the unit only:
// the full programme (digital delivery) is untouched. Neighbouring units may overlap, so
// music can fade out at the end of side A and fade back in at the top of side B.
struct Unit {
    double start = 0, end = 0;          // timeline seconds, [start, end)
    double fadeIn = 0, fadeOut = 0;     // seconds, inside the window
    FadeShape inShape = FadeShape::EqualPower, outShape = FadeShape::EqualPower;
    double length() const { return end - start; }
};

struct Product {
    int id = 0;
    ProductKind kind = ProductKind::CD;
    juce::String name;          // e.g. "CD", "LP"; shown on paperwork
    juce::String catalogue, upc;   // per product (the CD and the LP usually have different numbers)
    double maxUnit = 0;         // per-unit limit used by auto-split (0 = the spec's target)
    double flipGap = 2.0;       // break audition: silence between units (0 = no gap)
    bool evenUnits = true;      // vinyl/cassette: always an even number of sides
    int splitMode = 0;          // auto-split: 0 balanced, 1 fill each unit up to a track marker
    juce::Array<Unit> units;
    double limit() const { return maxUnit > 0 ? maxUnit : productSpec(kind).target; }
};

// Session reference point: a named locator that isn't a PQ mark (a note, an edit to check,
// "client comment at 2:31"). Locked points stay at their time when material ripples.
struct Srp {
    int id = 0;
    double t = 0;
    juce::String text;
    bool locked = false;
};

// Timeline gain: nodes on the whole programme (after the lanes are mixed, before the master
// chain), joined by straight lines in dB. Nodes in one group move together; locked ones stay.
struct GainNode {
    int id = 0;
    double t = 0, db = 0;
    int group = 0;   // 0 = none
    bool locked = false;
};

// A piece of a timeline copied for pasting (also how source material reaches the destination).
// Region starts are relative to the clip start; lanes are relative to the first copied lane.
struct Clip {
    juce::Array<Region> regions;
    double length = 0;
    int laneCount = 1;
    bool isEmpty() const { return length <= 0; }
};

// Insert: later material moves right. Replace: overwrite from the point for the clip length.
// ReplaceLeft: overwrite so the clip ends at the point (back-timed). Constrained: overwrite the
// destination In-Out only (the clip is cut to fit). Overlay: lay over the top (overlaps crossfade).
enum class PasteMode { Insert = 0, Replace, ReplaceLeft, Constrained, Overlay };
juce::String pasteModeName(PasteMode m);

// Effective fade lengths after automatic crossfades, per region index.
struct EffectiveFades {
    double in = 0, out = 0;
    FadeShape inShape = FadeShape::EqualPower, outShape = FadeShape::EqualPower;
    double inOffset = 0, outOffset = 0;
    double inDb = 3.0, outDb = 3.0, inAlpha = 0, outAlpha = 0;
    // Fade gain at t seconds into a region of `length` seconds.
    double gainAt(double t, double length) const;
};

// A commercial or client reference for A/B comparison. Not part of the master.
struct Reference {
    juce::File file;
    juce::String name;
    double lufs = -1000;      // integrated loudness; -1000 = not measured yet
    double trimDb = 0;        // manual trim on top of the level match
};

class Session {
public:
    juce::Array<Reference> references;
    int activeReference = -1;
    bool levelMatchReference = true;
    double loudnessTarget = -14.0;   // drawn on the loudness overlay
    bool autoSplitNew = true;        // a new product is split straight away (else one unit for everything)
    juce::Array<Region> regions;
    juce::Array<Marker> markers;
    int lanes = 2;
    juce::String discTitle, discPerformer, upcEan, masterId, client, engineer;
    // Release metadata for paperwork, CD-Text and tags
    juce::String label, catalogue, releaseDate, pLine, cLine, genreText, notes, cdTextDiscId;
    int cdTextGenre = 0;          // CD-Text genre code (0 = none)
    // PQ offsets (CD frames), applied on delivery only: track starts move earlier by
    // pqOffsetFrames (pqTrack1Frames for track 1, pqSpliceFrames for a start that sits on an
    // edit), track ends (pause starts) move later by pqEndFrames; index marks closer than
    // pqMinIndexFrames to the previous index are left out.
    int pqOffsetFrames = 0;
    int pqTrack1Frames = -1, pqSpliceFrames = -1;   // -1 = same as pqOffsetFrames
    int pqEndFrames = 0, pqMinIndexFrames = 0;
    bool pqOffsetsOn = true;
    bool lockMarks = false;       // global: every mark stays put (ripples and region moves leave them)
    double autoSpaceGap = 2.0;    // seconds between tracks for AutoSpace and imports
    bool htoa = false;            // hidden track one audio: audio before track 1 index 01 is intended
    juce::Array<Product> products;
    juce::Array<Srp> srps;
    juce::Array<GainNode> gainNodes;
    bool gainBypass = false;
    // Gain after the master plugins (playback and every export): Analyse's "lower the master" fix.
    double masterTrimDb = 0;
    // Analyse findings the user has dismissed (dsp::Problem::key()).
    juce::StringArray dismissedFindings;
    bool lockGain = false;        // global: every gain node stays put and can't be changed
    juce::Array<int> lanesOff;    // lanes set to None: edits, pastes and ripples leave them alone
    // What is heard, and so what is exported: muted lanes are silent; when any lane is soloed only
    // soloed lanes play; a lane with its gain off plays flat (no gain line, no segment gain).
    juce::Array<int> lanesMuted, lanesSolo, lanesGainOff;
    juce::Array<int> lanesGainShown;   // lanes showing their gain line for editing (the G button)
    // How tall lanes are drawn: one factor for all of them, and one per lane (missing = 1).
    double laneZoom = 1.0;
    juce::Array<double> laneScale;
    double laneScaleOf(int lane) const { return juce::isPositiveAndBelow(lane, laneScale.size()) ? laneScale[lane] : 1.0; }
    void setLaneScale(int lane, double f) {
        if (lane < 0) return;
        while (laneScale.size() <= lane) laneScale.add(1.0);
        laneScale.set(lane, juce::jlimit(0.3, 6.0, f));
    }
    bool laneAudible(int lane) const { return lanesSolo.isEmpty() ? !lanesMuted.contains(lane) : lanesSolo.contains(lane); }
    // Something is muted, soloed or flat: one line saying what (for export warnings), or empty.
    juce::String laneStateWarning() const;
    // Removes an empty lane (false when it has audio or is the only one); lanes below move up.
    bool deleteLane(int lane);
    // Repairs: 0 = play them, 1 = play the original, 2 = play only what the repairs removed.
    // For checking a repair by ear; never saved.
    int patchMode = 0;
    // Lane formats: 1 = mono, 2 = stereo, 6 = 5.1 (L R C LFE Ls Rs). Missing entries are stereo.
    juce::Array<int> laneFormats;
    int laneFormat(int lane) const { return juce::isPositiveAndBelow(lane, laneFormats.size()) ? laneFormats[lane] : 2; }
    void setLaneFormat(int lane, int channels);
    // Makes room for a new, empty stereo lane at `at`: that lane and the ones below move down.
    void insertLane(int at);
    // The programme's channel count: 6 when a 5.1 lane has audio, otherwise 2.
    int programmeChannels() const;
    // The External Gear inserts that unmuted prints enter the master chain after (at most three;
    // none for a 5.1 programme, which doesn't use the master chain).
    juce::Array<int> printAnchors() const;
    // Switches every print made through that insert on (its sources muted) or off (the sources
    // back, the print muted). Returns how many prints there are.
    int usePrints(int gear, bool usePrint);
    // The source timeline (the material edits are taken from) is a session of its own, saved
    // inside this one. `source` points at the live one; `sourceDoc` is what was last read from file.
    Session* source = nullptr;
    juce::var sourceDoc;
    double projectRate = 0;                 // 0 = follow the first region's rate
    juce::MemoryBlock pluginChainState;
    juce::File file;
    int nextId = 1;

    double effectiveRate() const;
    double end() const;                     // end of the last region (or EndOfDisc marker)
    Region* findRegion(int id);
    const Region* findRegion(int id) const;
    int indexOfRegion(int id) const;
    Marker* findMarker(int id);
    void sortMarkers();
    EffectiveFades fadesFor(int regionIndex) const;

    // ---- Editing operations (each keeps attached markers in step) -----------------
    Region makeRegion(const juce::File& f, double rate, juce::int64 length);
    // Places a region at the end of lane 0 after `gap` seconds and adds track markers.
    int append(Region r, double gap, bool addTrackMarker = true);
    void moveRegion(int id, double newStart, int newLane);
    void trimRegionStart(int id, double newStart);   // moves the left edge, keeps audio in place
    void trimRegionEnd(int id, double newEnd);
    void deleteRegion(int id, bool ripple);
    // Cuts the region at time t into two regions (no audio change).
    int split(int id, double t);
    // Shifts everything (regions + markers + unlocked SRPs) at or after t by dt seconds.
    // With `onLanes`, only regions on those lanes move (markers always move).
    void ripple(double t, double dt, int exceptRegion = 0, const juce::Array<int>* onLanes = nullptr);

    // ---- Lane targets, clipboard edits ----
    bool laneTargeted(int lane) const { return !lanesOff.contains(lane); }
    juce::Array<int> targetLanes() const;   // targeted lanes in order (all lanes if none are)
    // Copies [a, b) on `lanes` (cutting regions at the edges).
    Clip copyRange(double a, double b, const juce::Array<int>& lanes) const;
    // Removes the audio in [a, b) on `lanes`. With ripple, later material on those lanes moves up
    // and PQ marks / unlocked SRPs inside the range go.
    void clearRange(double a, double b, const juce::Array<int>& lanes, bool ripple);
    // Pastes a clip: clip lane k goes to lanes[k] (lanes are added if needed). `destOut` is the
    // destination Out point (ReplaceLeft ends there; Constrained fills `at`..destOut). Returns
    // the new region ids.
    juce::Array<int> paste(const Clip& c, const juce::Array<int>& lanes, double at, PasteMode mode, double destOut = -1);

    // ---- Timeline gain ----
    double timelineGainDb(double t) const;   // 0 with no nodes or when bypassed
    bool gainActive() const { return !gainNodes.isEmpty() && !gainBypass; }
    bool gainLocked(const GainNode& n) const { return lockGain || n.locked; }
    int addGainNode(double t, double db);
    GainNode* findGainNode(int id);
    void removeGainNode(int id);
    void sortGainNodes();

    // ---- SRPs ----
    int addSrp(double t, const juce::String& text = {});
    Srp* findSrp(int id);
    void removeSrp(int id);
    void sortSrps();
    // 4-point edit: replace destination [dIn, dOut) on lane with source [sIn, sOut).
    // If dOut < 0 it's a 3-point edit (insert at dIn). Overwrite keeps the timeline length.
    enum class EditMode { Insert, Overwrite, Replace };
    int sourceEdit(const juce::File& f, double fileRate, juce::int64 fileLength, juce::int64 sIn, juce::int64 sOut,
                   int lane, double dIn, double dOut, EditMode mode);
    // Moves the later region of an overlap so the crossfade is `len` seconds.
    // With rippleAfter, everything after the incoming region keeps its spacing to it.
    enum class Ripple { None, All, UntilBlack };
    void setCrossfadeLength(int outgoing, int incoming, double len, bool rippleAfter = false) {
        setCrossfadeLength(outgoing, incoming, len, rippleAfter ? Ripple::All : Ripple::None);
    }
    // UntilBlack: only the material joined to the incoming region moves; the shift is absorbed
    // by the first gap (silence) after it.
    void setCrossfadeLength(int outgoing, int incoming, double len, Ripple mode);
    // Lock Sound: makes the crossfade `len` long, centred on the edit, by trimming both sides
    // into their handles. Nothing moves in time. Works on a butt splice too.
    void crossfadeCentred(int outgoing, int incoming, double len);
    // Pairs (outgoing, incoming) of regions that butt or overlap at the edges of `ids`.
    juce::Array<std::pair<int, int>> splicesAround(const juce::Array<int>& ids) const;
    // Moves the region and, with UntilBlack / All, what follows it (markers attached ride along).
    void shiftWithRipple(int id, double dt, Ripple mode);
    // Slips a region's audio under its fixed boundaries by dt seconds of source.
    void slip(int id, double dt);

    int addMarker(Marker::Type type, double t, int attachTo = -1);   // attachTo -1 = auto (region under t)
    void removeMarker(int id);
    void moveMarker(int id, double t);

    // Converts markers to a Red Book disc (index positions rounded to CD frames, PQ offset
    // applied to track starts).
    cd::Disc toDisc(juce::StringArray* adjustments = nullptr) const;
    // The disc for one CD unit: markers inside the unit's window, re-timed to the unit, with
    // a pregap added in front and a "(cont.)" track when the unit starts mid-track (it reuses
    // the track's ISRC). `leadSeconds` is the silence added before the window's audio.
    cd::Disc toDiscForUnit(const Unit& u, int unitNumber, int unitCount, double& leadSeconds, juce::StringArray* notes = nullptr) const;
    Product* findProduct(int id);

    // ---- Missing audio (moved folders, another computer) ----
    // Distinct audio files used by regions or references that don't exist on this machine.
    juce::Array<juce::File> missingAudio() const;
    // Points every region / reference using `from` at `to`. Returns how many were changed.
    int relinkAudio(const juce::File& from, const juce::File& to);
    // Looks for each missing file by name in `folders` and relinks the ones it finds.
    // Returns how many files were found.
    int findMissingAudioIn(const juce::Array<juce::File>& folders);
    // ---- PQ helpers ----
    bool markLocked(const Marker& m) const { return lockMarks || m.locked; }
    // The offset a track start gets on delivery (frames), from its own setting or the defaults.
    int effectiveStartOffset(const Marker& m, bool isTrack1) const;
    bool onSplice(double t) const;   // a region starts within a CD frame of t
    // ---- Assembly ----
    enum class DropMode { Overlay, Insert, Replace };
    // Drops region `id` (already removed from its old place or not) at `start` on `lane`:
    // Overlay lays it on top, Insert makes room (later material on that lane moves right),
    // Replace removes what it covers on that lane.
    void dropRegion(int id, double start, int lane, DropMode mode);

    // Auto marks. Each returns how many marks were added.
    int segmentsToStartMarks(int lane = 0);
    int editedBlackToMarks(double minGap = 0.5);
    // Joins regions that were cut but still sit exactly as they did before the cut (same file,
    // same lane and settings, the audio continuing sample for sample with no fade at the joint),
    // so an operation that had to cut everything leaves no needless splices. Returns joins made.
    int healSplices();
    // Moves track `from` (0-based, with its audio, pause and marks) to position `to`.
    bool moveTrack(int from, int to);
    // Sets the gap between tracks (groups of joined regions on lane 0) to `gap` seconds.
    void autoSpace(double gap);
    // Fills ISRCs from `first` upwards (the designation code counts up). Returns tracks set.
    int autoIsrc(const juce::String& first);
    // Audio that plays before track 1 starts (not intended unless HTOA): seconds of it, 0 = none.
    double audioBeforeFirstTrack() const;

    // Each CD track's [start, end) in seconds (index 01 to next track's index 01 / end).
    juce::Array<juce::Range<double>> trackRanges() const;

    juce::var toVar() const;
    bool fromVar(const juce::var& v, juce::String& error);
    bool save(const juce::File& f, juce::String& error);
    bool load(const juce::File& f, juce::String& error);

private:
    void regionMoved(int id, double dt);
    bool moveTrackUnlocked(int from, int to);
};

}  // namespace lathe

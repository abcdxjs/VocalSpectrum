#pragma once

#include "SpectrumProcessor.h"

namespace vs
{

/** Columns of dB row values, oldest-first. Used both for a pre-computed whole-file
    spectrogram and for the scrolling live view, where it behaves as a ring buffer. */
class SpectrogramData
{
public:
    void prepare (const RowMap& map, int maxColumns);

    /** Grows the buffer without touching the columns already in it. append() overwrites the oldest
        column once the buffer is full, so a take that outgrows the buffer it was handed goes black
        at the head while its audio is still there. */
    void reserve (int maxColumns);

    /** pitchHz is the tracked f0 for this column; 0 means unvoiced. It is stored alongside
        the rows so the contour stays aligned with the image while the ring wraps. */
    void append (const float* rows, double timeSeconds, float pitchHz);
    void clear();

    /** Drops the columns that lie after a time, so a re-recorded stretch of the timeline cannot
        leave the previous take's picture behind them. */
    void truncateAfter (double seconds);

    /** Keeps the shape the columns were cut to and forgets the columns: used when a finished pass is
        handed to the cache, so the buffer is not cut twice around a picture that is only on its way
        back in. */
    void releaseColumns()     { count = 0; head = 0; ++version; }

    int getNumRows() const    { return numRows; }
    int getNumColumns() const { return count; }
    int getCapacity() const   { return capacity; }

    double getStartTime() const { return count > 0 ? times[slotOf (0)] : 0.0; }
    double getEndTime() const   { return count > 0 ? times[slotOf (count - 1)] : 0.0; }

    /** Rows of the column addressed relative to the oldest stored column. */
    const float* getRows (int relativeIndex) const;

    /** Timestamp of a column, relative to the oldest stored one; 0 when out of range. */
    double getTimeOfColumn (int relativeIndex) const;

    /** Tracked f0 for a column; 0 when unvoiced or out of range. */
    float getPitch (int relativeIndex) const;

    /** Replaces a column's f0, for the octave pass that runs over a finished contour. */
    void setPitch (int relativeIndex, float newPitchHz);

    /** Relative index of the column closest to a time; -1 when empty. */
    int indexOfTime (double seconds) const;

    /** Bumped on every mutation so views can skip re-rendering unchanged data. */
    juce::uint64 getVersion() const { return version; }

    const RowMap& getRowMap() const { return rowMap; }

private:
    int slotOf (int relativeIndex) const;

    RowMap rowMap;
    int numRows = 0;
    int capacity = 0;
    int count = 0;
    int head = 0;
    juce::uint64 version = 0;

    std::vector<float> columns;   // capacity * numRows, one column per slot
    std::vector<double> times;
    std::vector<float> pitchHz;
};

} // namespace vs

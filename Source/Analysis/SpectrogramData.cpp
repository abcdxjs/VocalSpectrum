#include "SpectrogramData.h"

namespace vs
{

void SpectrogramData::prepare (const RowMap& map, int maxColumns)
{
    rowMap = map;
    numRows = jmax (1, map.numRows);
    capacity = jmax (1, maxColumns);
    count = 0;
    head = 0;

    columns.resize (static_cast<size_t> (capacity) * static_cast<size_t> (numRows), 0.0f);
    times.resize (static_cast<size_t> (capacity), 0.0);
    pitchHz.resize (static_cast<size_t> (capacity), 0.0f);

    ++version;
}

void SpectrogramData::reserve (int maxColumns)
{
    if (maxColumns <= capacity || numRows <= 0)
        return;

    std::vector<float> grownColumns (static_cast<size_t> (maxColumns) * static_cast<size_t> (numRows), 0.0f);
    std::vector<double> grownTimes (static_cast<size_t> (maxColumns), 0.0);
    std::vector<float> grownPitch (static_cast<size_t> (maxColumns), 0.0f);

    /*  The columns are laid down oldest first, so the ring has to be walked in order rather than
        copied: the oldest one is not necessarily in slot zero. */
    for (int i = 0; i < count; ++i)
    {
        const auto slot = static_cast<size_t> (slotOf (i));

        std::memcpy (grownColumns.data() + static_cast<size_t> (i) * static_cast<size_t> (numRows),
                     columns.data() + slot * static_cast<size_t> (numRows),
                     sizeof (float) * static_cast<size_t> (numRows));

        grownTimes[static_cast<size_t> (i)] = times[slot];
        grownPitch[static_cast<size_t> (i)] = pitchHz[slot];
    }

    columns.swap (grownColumns);
    times.swap (grownTimes);
    pitchHz.swap (grownPitch);

    capacity = maxColumns;
    head = count % capacity;

    ++version;
}

int SpectrogramData::slotOf (int relativeIndex) const
{
    if (capacity <= 0)
        return 0;

    auto slot = (head - count + relativeIndex) % capacity;
    return slot < 0 ? slot + capacity : slot;
}

const float* SpectrogramData::getRows (int relativeIndex) const
{
    if (relativeIndex < 0 || relativeIndex >= count)
        return nullptr;

    return columns.data() + slotOf (relativeIndex) * numRows;
}

void SpectrogramData::append (const float* rows, double timeSeconds, float pitch)
{
    if (capacity <= 0 || numRows <= 0)
        return;

    std::memcpy (columns.data() + head * numRows, rows, sizeof (float) * static_cast<size_t> (numRows));
    times[static_cast<size_t> (head)] = timeSeconds;
    pitchHz[static_cast<size_t> (head)] = pitch;

    head = (head + 1) % capacity;

    if (count < capacity)
        ++count;

    ++version;
}

float SpectrogramData::getPitch (int relativeIndex) const
{
    if (relativeIndex < 0 || relativeIndex >= count)
        return 0.0f;

    return pitchHz[slotOf (relativeIndex)];
}

double SpectrogramData::getTimeOfColumn (int relativeIndex) const
{
    if (relativeIndex < 0 || relativeIndex >= count)
        return 0.0;

    return times[slotOf (relativeIndex)];
}

void SpectrogramData::setPitch (int relativeIndex, float newPitchHz)
{
    if (relativeIndex < 0 || relativeIndex >= count)
        return;

    /*  Deliberately leaves the version alone: the trace is drawn straight from these values on
        every repaint, while the cached picture underneath only changes when a column is appended.
        Bumping it here would re-render the whole slice of colour to move one line. */
    pitchHz[static_cast<size_t> (slotOf (relativeIndex))] = newPitchHz;
}

void SpectrogramData::clear()
{
    count = 0;
    head = 0;
    ++version;
}

void SpectrogramData::truncateAfter (double seconds)
{
    if (capacity <= 0)
        return;

    auto dropped = 0;

    while (count > 0 && times[slotOf (count - 1)] > seconds)
    {
        --count;
        head = (head + capacity - 1) % capacity;
        ++dropped;
    }

    if (dropped > 0)
        ++version;
}

int SpectrogramData::indexOfTime (double seconds) const
{
    if (count <= 0)
        return -1;

    auto lo = 0, hi = count - 1;

    while (lo < hi)
    {
        auto mid = (lo + hi) / 2;

        if (times[slotOf (mid)] < seconds)
            lo = mid + 1;
        else
            hi = mid;
    }

    // Whichever neighbour is physically closer wins; the binary search only finds the first >= value.
    if (lo > 0 && std::abs (times[slotOf (lo - 1)] - seconds) < std::abs (times[slotOf (lo)] - seconds))
        return lo - 1;

    return lo;
}

} // namespace vs

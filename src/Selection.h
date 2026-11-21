#pragma once

#include <algorithm>
#include <set>
#include <vector>

namespace shooter
{

/** Identifies one sample inside one playlist. */
struct EntryRef
{
    int playlist = -1;
    int row = -1;

    bool isValid() const noexcept { return playlist >= 0 && row >= 0; }

    bool operator< (const EntryRef& other) const noexcept
    {
        return playlist != other.playlist ? playlist < other.playlist : row < other.row;
    }

    bool operator== (const EntryRef& other) const noexcept
    {
        return playlist == other.playlist && row == other.row;
    }

    bool operator!= (const EntryRef& other) const noexcept { return ! (*this == other); }
};

/** The single parameter a batch edit is allowed to touch. */
enum class EditField
{
    TrimStart,
    TrimEnd,
    Tune,
    Pan,
    Level,
    Reverse,
    Invert,
    Swap
};

/** Multi-entry selection used by the lane views and the sample editor.

    Plain click selects one entry, Ctrl toggles one entry, Shift replaces the
    selection with the flattened range from the anchor to the clicked entry.
    The flattened order walks lanes left to right and rows top to bottom, so a
    shift range can span lanes (which the UI supports). No GUI dependencies,
    which keeps the interaction rules unit-testable.
*/
class SelectionModel
{
public:
    void setLaneRowCounts (std::vector<int> counts)
    {
        laneCounts = std::move (counts);

        for (auto it = selected.begin(); it != selected.end();)
            if (! isValid (*it))
                it = selected.erase (it);
            else
                ++it;

        if (hasAnchor && ! isValid (anchor))
            hasAnchor = false;
    }

    void clear()
    {
        selected.clear();
        hasAnchor = false;
    }

    void click (EntryRef ref, bool ctrl, bool shift)
    {
        if (! isValid (ref))
        {
            clear();
            return;
        }

        if (shift && hasAnchor && isValid (anchor))
        {
            selected.clear();

            const auto first = flattenedIndex (anchor);
            const auto last = flattenedIndex (ref);
            const auto low = std::min (first, last);
            const auto high = std::max (first, last);

            for (int p = 0; p < (int) laneCounts.size(); ++p)
                for (int r = 0; r < laneCounts[(size_t) p]; ++r)
                {
                    const auto index = flattenedIndex ({ p, r });
                    if (index >= low && index <= high)
                        selected.insert ({ p, r });
                }

            return;
        }

        if (ctrl)
        {
            if (selected.count (ref) > 0)
                selected.erase (ref);
            else
                selected.insert (ref);

            anchor = ref;
            hasAnchor = true;
            return;
        }

        selected.clear();
        selected.insert (ref);
        anchor = ref;
        hasAnchor = true;
    }

    void selectOnly (EntryRef ref)
    {
        click (ref, false, false);
    }

    void setSelection (const std::vector<EntryRef>& refs)
    {
        selected.clear();

        for (const auto& ref : refs)
            if (isValid (ref))
                selected.insert (ref);

        hasAnchor = ! selected.empty();
        anchor = hasAnchor ? *selected.begin() : EntryRef {};
    }

    bool contains (EntryRef ref) const { return selected.count (ref) > 0; }

    int getCount() const noexcept { return (int) selected.size(); }
    bool isEmpty() const noexcept { return selected.empty(); }

    std::vector<EntryRef> getSelected() const
    {
        return std::vector<EntryRef> (selected.begin(), selected.end());
    }

    EntryRef getAnchor() const noexcept { return anchor; }
    bool hasAnchorEntry() const noexcept { return hasAnchor; }

private:
    bool isValid (EntryRef ref) const noexcept
    {
        return ref.playlist >= 0
               && ref.playlist < (int) laneCounts.size()
               && ref.row >= 0
               && ref.row < laneCounts[(size_t) ref.playlist];
    }

    int flattenedIndex (EntryRef ref) const noexcept
    {
        int index = ref.row;

        for (int p = 0; p < ref.playlist && p < (int) laneCounts.size(); ++p)
            index += laneCounts[(size_t) p];

        return index;
    }

    std::set<EntryRef> selected;
    std::vector<int> laneCounts;
    EntryRef anchor;
    bool hasAnchor = false;
};

/** Aggregate of one parameter across a selection, for "Mixed" display. */
template <typename T>
struct AggregateValue
{
    bool hasValue = false;
    bool mixed = false;
    T value {};
    int count = 0;
};

template <typename T, typename Getter>
AggregateValue<T> aggregateValue (const std::vector<EntryRef>& refs, Getter getter)
{
    AggregateValue<T> result;

    for (const auto& ref : refs)
    {
        const auto value = getter (ref);
        ++result.count;

        if (! result.hasValue)
        {
            result.value = value;
            result.hasValue = true;
        }
        else if (! (value == result.value))
        {
            result.mixed = true;
        }
    }

    if (result.mixed)
        result.hasValue = false;

    return result;
}

} // namespace shooter

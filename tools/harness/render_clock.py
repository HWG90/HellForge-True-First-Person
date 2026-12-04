"""Match primary render stamps to the submitted poses in a palette trace."""

from collections import Counter, defaultdict


def primary_stamps(lines):
    """Read the stable render stamp for each sampled skin counter."""
    by_frame = defaultdict(Counter)
    for line in lines:
        if line.startswith("render-clock "):
            _, _, frame, stamp = line.split()
            by_frame[int(frame)][int(stamp)] += 1

    stamps = {}
    for frame, counts in by_frame.items():
        stamp, votes = counts.most_common(1)[0]
        if stamp > 0 and 2 * votes > counts.total():
            stamps[frame] = stamp
    return stamps


def submitted_interval(stamps, first, second, frequency):
    """Return seconds between consecutive submitted palettes, if both stamps exist.

    The observer samples the live primary-entry stamp with the skin counter.
    The completed pose labelled F was prepared and drawn under counter F-1.
    """
    if second != first + 1:
        return None
    prior, current = stamps.get(first - 1), stamps.get(second - 1)
    if prior is None or current is None or current <= prior:
        return None
    return (current - prior) / frequency

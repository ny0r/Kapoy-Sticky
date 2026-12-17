//! Reminder timing for Kapoy Sticky. Timestamps are Unix seconds.
#![no_std]

const UNCHANGED: i64 = -1;
const CLEAR_SNOOZE: i64 = -2;

/// The host filters archived and trashed notes and owns all JSON mutations.
/// Return -1 for no change, -2 for a fired snooze, or the next due time
/// (zero for a completed one-shot). Never pass note text over this boundary.
#[no_mangle]
pub extern "C" fn kapoy_advance(now: i64, due: i64, snooze: i64, minutes: i64) -> i64 {
    if snooze > 0 && snooze <= now {
        return CLEAR_SNOOZE;
    }
    if due <= 0 || due > now {
        return UNCHANGED;
    }
    if !(1..=10080).contains(&minutes) {
        return 0;
    }

    // Skip missed occurrences without drifting from the original schedule.
    // If no future timestamp is representable, deliver once and stop.
    let period = minutes * 60;
    let remaining = period - (now - due) % period;
    now.checked_add(remaining).unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn one_shot() {
        assert_eq!(kapoy_advance(1899, 1900, 0, 0), UNCHANGED);
        assert_eq!(kapoy_advance(1900, 1900, 0, 0), 0);
        assert_eq!(kapoy_advance(1900, 0, 0, 0), UNCHANGED);
    }

    #[test]
    fn snooze_has_priority_only_when_due() {
        assert_eq!(kapoy_advance(10, 10, 10, 1), CLEAR_SNOOZE);
        assert_eq!(kapoy_advance(10, 10, 11, 1), 70);
        assert_eq!(kapoy_advance(10, 0, 9, 1), CLEAR_SNOOZE);
    }

    #[test]
    fn late_and_exact_repeats() {
        assert_eq!(kapoy_advance(199, 10, 0, 1), 250);
        assert_eq!(kapoy_advance(250, 10, 0, 1), 310);
        assert_eq!(kapoy_advance(10, 10, 0, 10080), 604810);
        assert_eq!(kapoy_advance(10, 10, 0, 10081), 0);
    }

    #[test]
    fn extreme_timestamps() {
        assert_eq!(kapoy_advance(i64::MAX, 1, 0, 1), 0);
        assert_eq!(kapoy_advance(i64::MIN, 1, 0, 1), UNCHANGED);
        assert_eq!(kapoy_advance(i64::MAX - 60, i64::MAX - 60, 0, 1), i64::MAX);
    }
}

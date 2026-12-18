//! The host owns JSON objects and file handles. No allocation or file I/O here.
use core::ffi::c_void;

#[no_mangle]
pub extern "C" fn kapoy_valid_note(object: bool, string_id: bool, id_bytes: usize) -> bool {
    object && string_id && id_bytes > 0
}

// Append a delimiter and, for each opening bracket or comma, the indexed
// object. The sink returns the total bytes so far or u64::MAX on failure.
fn serialize(count: usize, mut emit: impl FnMut(u8, usize) -> u64) -> bool {
    if emit(b'[', 0) >= u32::MAX as u64 {
        return false;
    }
    for index in 1..count {
        if emit(b',', index) >= u32::MAX as u64 {
            return false;
        }
    }
    emit(b']', count) <= u32::MAX as u64
}

#[no_mangle]
pub extern "C" fn kapoy_serialize(
    count: usize,
    context: *mut c_void,
    sink: extern "C" fn(*mut c_void, u8, usize) -> u64,
) -> bool {
    serialize(count, |delimiter, index| sink(context, delimiter, index))
}

/// A known good primary wins ties and unknown timestamps.
#[no_mangle]
pub extern "C" fn kapoy_try_pending(primary_valid: bool, readable_times: bool, newer: bool) -> bool {
    !primary_valid || (readable_times && newer)
}

/// Keep the file used for recovery intact until a new save has committed.
#[no_mangle]
pub extern "C" fn kapoy_use_alternate(recovered: bool, source_is_temp: bool) -> bool {
    recovered && source_is_temp
}

#[no_mangle]
pub extern "C" fn kapoy_daily_date(year: u32, month: u32, day: u32) -> bool {
    let leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    let limit = match month {
        2 if leap => 29,
        2 => 28,
        4 | 6 | 9 | 11 => 30,
        1 | 3 | 5 | 7 | 8 | 10 | 12 => 31,
        _ => return false,
    };
    (1..=9999).contains(&year) && day > 0 && day <= limit
}

/// Only today's snapshot and older dates count toward retention.
#[no_mangle]
pub extern "C" fn kapoy_expired(count: usize, retention: i32) -> usize {
    count.saturating_sub(retention.clamp(7, 90) as usize)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn identifiers() {
        assert!(kapoy_valid_note(true, true, 1));
        assert!(!kapoy_valid_note(false, true, 1));
        assert!(!kapoy_valid_note(true, false, 1));
        assert!(!kapoy_valid_note(true, true, 0));
    }

    #[test]
    fn array_framing() {
        for count in 0..=10 {
            let mut calls = 0;
            assert!(serialize(count, |byte, i| {
                if count != 0 { assert_eq!(calls, i); }
                assert_eq!(byte, if calls == 0 { b'[' } else if i == count { b']' } else { b',' });
                calls += 1;
                calls as u64
            }));
            assert_eq!(calls, count.max(1) + 1);
        }
    }

    #[test]
    fn stop_on_failure_or_size_limit() {
        assert!(!serialize(2, |_, i| if i == 1 { u64::MAX } else { 1 }));
        assert!(!serialize(1, |_, _| u32::MAX as u64));
        assert!(serialize(1, |b, _| if b == b']' { u32::MAX as u64 } else { 1 }));
    }

    #[test]
    fn recovery() {
        for valid in [false, true] {
            for known in [false, true] {
                for newer in [false, true] {
                    assert_eq!(kapoy_try_pending(valid, known, newer), !valid || known && newer);
                }
            }
        }
        assert!(kapoy_use_alternate(true, true));
        assert!(!kapoy_use_alternate(true, false));
        assert!(!kapoy_use_alternate(false, true));
    }

    #[test]
    fn calendar() {
        assert!(kapoy_daily_date(2000, 2, 29));
        assert!(!kapoy_daily_date(1900, 2, 29));
        assert!(!kapoy_daily_date(2026, 4, 31));
        assert!(!kapoy_daily_date(2026, 13, 1));
        assert!(!kapoy_daily_date(2026, 1, 0));
        assert!(!kapoy_daily_date(0, 1, 1));
    }

    #[test]
    fn retention_bounds() {
        assert_eq!(kapoy_expired(6, -1), 0);
        assert_eq!(kapoy_expired(8, 0), 1);
        assert_eq!(kapoy_expired(18, 14), 4);
        assert_eq!(kapoy_expired(91, 100), 1);
    }
}

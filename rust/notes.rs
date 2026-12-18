//! Decisions only. The host retains note content, workspace names and ordering.
const TRASHED: u32 = 1;
const ARCHIVED: u32 = 2;
const FAVORITE: u32 = 4;
const HIDDEN: u32 = 8;
const OUTSIDE_WORKSPACE: u32 = 16;

fn active(flags: u32) -> bool {
    flags & (TRASHED | ARCHIVED) == 0
}

/// The filter indices match the Windows dashboard combo box.
#[no_mangle]
pub extern "C" fn kapoy_in_view(flags: u32, filter: i32) -> bool {
    if flags & OUTSIDE_WORKSPACE != 0 {
        return false;
    }
    match filter {
        0 => active(flags),
        1 => active(flags) && flags & FAVORITE != 0,
        2 => flags & (ARCHIVED | TRASHED) == ARCHIVED,
        3 => flags & TRASHED != 0,
        _ => true, // Preserve the unselected combo box behavior.
    }
}

/// 0 skips, 1 restores in order, 2 updates the fallback for an all-hidden list.
/// A later note wins equal timestamps, including missing timestamps (zero).
#[no_mangle]
pub extern "C" fn kapoy_startup(flags: u32, opened: i64, newest: i64) -> u32 {
    if flags & OUTSIDE_WORKSPACE != 0 || !active(flags) {
        0
    } else if flags & HIDDEN == 0 {
        1
    } else if opened >= newest {
        2
    } else {
        0
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn trash_takes_precedence() {
        let flags = ARCHIVED | TRASHED | FAVORITE;
        for filter in 0..3 {
            assert!(!kapoy_in_view(flags, filter));
        }
        assert!(kapoy_in_view(flags, 3));
    }

    #[test]
    fn hidden_favorites_are_searchable() {
        assert!(kapoy_in_view(HIDDEN | FAVORITE, 1));
        assert!(!kapoy_in_view(HIDDEN, 1));
    }

    #[test]
    fn workspaces_are_isolated() {
        for flags in 0..16 {
            for view in -1..=3 {
                assert!(!kapoy_in_view(flags | OUTSIDE_WORKSPACE, view));
            }
            assert_eq!(kapoy_startup(flags | OUTSIDE_WORKSPACE, 9, 1), 0);
        }
    }

    #[test]
    fn startup_fallback_and_ties() {
        assert_eq!(kapoy_startup(0, -5, 10), 1);
        assert_eq!(kapoy_startup(HIDDEN, 4, 5), 0);
        assert_eq!(kapoy_startup(HIDDEN, 5, 5), 2);
        assert_eq!(kapoy_startup(HIDDEN | ARCHIVED, 9, 5), 0);
    }
}

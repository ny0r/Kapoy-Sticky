//! Dashboard operations on synchronous, read-only buffers owned by Windows.
use core::cmp::Ordering;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Wide {
    data: *const u16,
    len: usize,
}

impl Wide {
    // Safety: caller supplies an aligned, initialized, immutable UTF-16 range
    // for the duration of the call. Neither the range nor its address escapes.
    unsafe fn units(&self) -> &[u16] {
        if self.len == 0 { return &[]; }
        unsafe { core::slice::from_raw_parts(self.data, self.len) }
    }
}

fn contains(mut text: &[u16], needle: &[u16]) -> bool {
    let Some((&first, rest)) = needle.split_first() else { return true; };
    while text.len() >= needle.len() {
        match text.split_first() {
            Some((&unit, tail)) => {
                if unit == first && tail.starts_with(rest) { return true; }
                text = tail;
            }
            None => break,
        }
    }
    false
}

/// Safety: both buffers obey the Wide contract. Windows folds case before calling.
#[no_mangle]
pub unsafe extern "C" fn kapoy_contains(text: Wide, needle: Wide) -> bool {
    unsafe { contains(text.units(), needle.units()) }
}

#[repr(C)]
pub struct Row {
    category: Wide,
    title: Wide,
    edited: i64,
    favorite: u32,
}

/// Safety: both rows and their buffers remain live during the comparison.
/// Unused keys are empty or zero. Equal rows retain reverse insertion order.
#[no_mangle]
pub unsafe extern "C" fn kapoy_before(a: &Row, b: &Row) -> bool {
    b.favorite.cmp(&a.favorite)
        .then_with(|| b.edited.cmp(&a.edited))
        .then_with(|| unsafe { a.category.units().cmp(b.category.units()) })
        .then_with(|| unsafe { a.title.units().cmp(b.title.units()) }) == Ordering::Less
}

/// Safety: data spans len bytes of a canonical JSON signature. A matching
/// fingerprint only selects a bucket. The host checks the complete bytes.
#[no_mangle]
pub unsafe extern "C" fn kapoy_fingerprint(data: *const u8, len: usize) -> u64 {
    let bytes = if len == 0 { &[] } else { unsafe { core::slice::from_raw_parts(data, len) } };
    bytes.iter().fold(0xcbf29ce484222325, |hash, &byte| {
        (hash ^ u64::from(byte)).wrapping_mul(0x100000001b3)
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn wide(s: &[u16]) -> Wide { Wide { data: s.as_ptr(), len: s.len() } }

    #[test]
    fn utf16_substrings() {
        let text = [0, 0xd83d, 0xde00, 42];
        assert!(contains(&text, &text[1..3]));
        assert!(contains(&text, &[42]));
        assert!(!contains(&text, &[42, 0]));
        assert!(contains(&[], &[]));
    }

    #[test]
    fn stable_favorites() {
        let row = |favorite, edited| Row { category: wide(&[]), title: wide(&[]), edited, favorite };
        unsafe {
            assert!(kapoy_before(&row(1, 0), &row(0, 1)));
            assert!(kapoy_before(&row(1, 2), &row(1, 1)));
            assert!(!kapoy_before(&row(0, 1), &row(0, 1)));
        }
    }

    #[test]
    fn signatures_include_embedded_zero() {
        let s = b"a\0b";
        unsafe {
            assert_ne!(kapoy_fingerprint(s.as_ptr(), 1), kapoy_fingerprint(s.as_ptr(), 3));
        }
    }
}

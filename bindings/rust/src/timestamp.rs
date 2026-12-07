//! RFC 3339 date-time validation for `timestamp` fields.
//!
//! Accepts `YYYY-MM-DDTHH:MM:SS[.frac][Z|±HH:MM]` (the `T`/`Z` may be
//! lowercase). Non-strings fail with `type_mismatch`; bad shapes fail with
//! `invalid_timestamp`.

fn read_pair(text: &[u8], pos: usize) -> Option<(u32, usize)> {
    if pos + 2 > text.len() {
        return None;
    }
    if !text[pos].is_ascii_digit() || !text[pos + 1].is_ascii_digit() {
        return None;
    }
    Some((
        ((text[pos] - b'0') as u32) * 10 + ((text[pos + 1] - b'0') as u32),
        pos + 2,
    ))
}

fn is_leap_year(year: u32) -> bool {
    (year.is_multiple_of(4) && !year.is_multiple_of(100)) || year.is_multiple_of(400)
}

fn month_length(year: u32, month: u32) -> u32 {
    match month {
        2 => {
            if is_leap_year(year) {
                29
            } else {
                28
            }
        }
        4 | 6 | 9 | 11 => 30,
        _ => 31,
    }
}

/// Returns true when `text` is a valid RFC 3339 date-time.
pub fn is_valid_timestamp(text: &str) -> bool {
    let b = text.as_bytes();
    if b.len() < 20 {
        return false;
    }
    for &c in &b[0..4] {
        if !c.is_ascii_digit() {
            return false;
        }
    }
    let year = (b[0] - b'0') as u32 * 1000
        + (b[1] - b'0') as u32 * 100
        + (b[2] - b'0') as u32 * 10
        + (b[3] - b'0') as u32;
    if b[4] != b'-' {
        return false;
    }
    let (month, _) = match read_pair(b, 5) {
        Some((m, p)) if (1..=12).contains(&m) => (m, p),
        _ => return false,
    };
    if b[7] != b'-' {
        return false;
    }
    let (day, _) = match read_pair(b, 8) {
        Some((d, _)) if d >= 1 && d <= month_length(year, month) => (d, ()),
        _ => return false,
    };
    let _ = day;
    if b[10] != b'T' && b[10] != b't' {
        return false;
    }
    let (hour, _) = match read_pair(b, 11) {
        Some((h, _)) if h <= 23 => (h, ()),
        _ => return false,
    };
    let _ = hour;
    if b[13] != b':' {
        return false;
    }
    let (minute, _) = match read_pair(b, 14) {
        Some((m, _)) if m <= 59 => (m, ()),
        _ => return false,
    };
    let _ = minute;
    if b[16] != b':' {
        return false;
    }
    let (second, _) = match read_pair(b, 17) {
        Some((s, _)) if s <= 59 => (s, ()),
        _ => return false,
    };
    let _ = second;
    let mut pos = 19;
    if pos < b.len() && b[pos] == b'.' {
        pos += 1;
        let begin = pos;
        while pos < b.len() && b[pos].is_ascii_digit() {
            pos += 1;
        }
        if pos == begin {
            return false;
        }
    }
    if pos >= b.len() {
        return false;
    }
    let zone = b[pos];
    if zone == b'Z' || zone == b'z' {
        return pos + 1 == b.len();
    }
    if zone != b'+' && zone != b'-' {
        return false;
    }
    let (oh, _) = match read_pair(b, pos + 1) {
        Some((h, p)) if h <= 23 => (h, p),
        _ => return false,
    };
    let _ = oh;
    if pos + 3 >= b.len() || b[pos + 3] != b':' {
        return false;
    }
    let (om, _) = match read_pair(b, pos + 4) {
        Some((m, p)) if m <= 59 => (m, p),
        _ => return false,
    };
    let _ = om;
    pos + 6 == b.len()
}

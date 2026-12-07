//! Byte offsets into one source file.
//!
//! A [`SourceSpan`] is a half-open byte range `[begin, end)` inside the file
//! identified by [`FileId`]. Spans point into the text owned by a
//! [`SourceMap`](crate::SourceMap); the map must outlive every value or
//! diagnostic that refers to it.
//!
//! ```
//! use dotorchard::{SourceMap, lex, parse_document};
//!
//! let mut map = SourceMap::new();
//! let id = map.add("doc.orchard".to_string(), "a = 1;\n".to_string()).unwrap();
//! let text = map.get(id).unwrap().text().to_string();
//! let tokens = lex(&text, id).unwrap();
//! let doc = parse_document(&tokens).unwrap();
//! let span = doc.root.span();
//! assert!(span.has_file());
//! let file = map.get(span.file).unwrap();
//! assert_eq!(file.slice_span(span), "a = 1;\n");
//! ```

/// Opaque index of a file inside a [`SourceMap`](crate::SourceMap).
pub type FileId = u32;

/// Sentinel file id meaning "no file".
///
/// Spans without a file (synthesized values, I/O failures) use this id.
/// Rendering omits the `file:line:column` prefix for such spans.
pub const NO_FILE: FileId = u32::MAX;

/// Half-open byte range `[begin, end)` within one source file.
///
/// Offsets are byte indices into the file text. An empty range
/// (`begin == end`) points at a single position, for example where a token
/// was expected.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct SourceSpan {
    /// Owning file, or [`NO_FILE`] when the span is synthetic.
    pub file: FileId,
    /// Byte offset of the first covered byte.
    pub begin: u32,
    /// One past the last covered byte.
    pub end: u32,
}

impl Default for SourceSpan {
    fn default() -> Self {
        NO_SPAN
    }
}

impl SourceSpan {
    /// Creates a span over `[begin, end)` in `file`.
    pub fn new(file: FileId, begin: u32, end: u32) -> Self {
        Self { file, begin, end }
    }

    /// Returns true when the span refers to a real file in a source map.
    pub fn has_file(self) -> bool {
        self.file != NO_FILE
    }

    /// Returns the covered length in bytes (`end - begin`, saturating).
    pub fn size(self) -> u32 {
        self.end.saturating_sub(self.begin)
    }

    /// Joins two spans from the same file into one covering both.
    pub fn join(self, other: SourceSpan) -> SourceSpan {
        SourceSpan {
            file: self.file,
            begin: self.begin.min(other.begin),
            end: self.end.max(other.end),
        }
    }
}

/// Empty span with no file; the default for synthesized values.
pub const NO_SPAN: SourceSpan = SourceSpan {
    file: NO_FILE,
    begin: 0,
    end: 0,
};

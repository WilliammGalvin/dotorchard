//! Owned source text plus the [`SourceMap`] that hands out [`FileId`]s.
//!
//! A [`SourceFile`] owns one file's name and text and answers line/column
//! and slicing queries. A [`SourceMap`] owns all loaded sources; spans are
//! byte offsets into the map's text, so the map must outlive any value or
//! diagnostic that refers to it.
//!
//! ```
//! use dotorchard::SourceMap;
//!
//! let mut map = SourceMap::new();
//! let id = map.add("doc.orchard".to_string(), "a = 1;\n".to_string()).unwrap();
//! let file = map.get(id).unwrap();
//! assert_eq!(file.name(), "doc.orchard");
//! let lc = file.locate(0);
//! assert_eq!((lc.line, lc.column), (1, 1));
//! ```

use crate::{FileId, SourceSpan, NO_FILE};
use std::path::Path;

/// 1-based line/column position within a source file.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct LineCol {
    /// 1-based line number.
    pub line: u32,
    /// 1-based column number (byte offset within the line + 1).
    pub column: u32,
}

/// One named, owned source text with line-index support.
#[derive(Debug)]
pub struct SourceFile {
    name: String,
    text: String,
    line_starts: Vec<u32>,
}

/// Errors that can occur while reading a file or storing a source.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum IoError {
    /// The file does not exist.
    NotFound,
    /// The file could not be opened (permissions, not a regular file, ...).
    FailedToOpen,
    /// A read failed partway through.
    FailedToRead,
    /// The text exceeds 4 GiB or the id space is exhausted.
    TooLarge,
    /// The path does not end in exactly `.orchard`.
    NotOrchardFile,
}

impl IoError {
    /// Stable description of the error.
    pub fn as_str(&self) -> &'static str {
        match self {
            IoError::NotFound => "file not found",
            IoError::FailedToOpen => "failed to open file",
            IoError::FailedToRead => "failed to read file",
            IoError::TooLarge => "file is too large",
            IoError::NotOrchardFile => "not an Orchard file",
        }
    }
}

impl std::fmt::Display for IoError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(self.as_str())
    }
}

impl std::error::Error for IoError {}

impl SourceFile {
    pub(crate) fn new(name: String, text: String) -> Self {
        let mut line_starts = vec![0u32];
        for (i, b) in text.bytes().enumerate() {
            if b == b'\n' {
                line_starts.push((i + 1) as u32);
            }
        }
        Self {
            name,
            text,
            line_starts,
        }
    }

    /// Display name given at construction (usually the file path).
    pub fn name(&self) -> &str {
        &self.name
    }

    /// Full owned file text.
    pub fn text(&self) -> &str {
        &self.text
    }

    /// Text length in bytes.
    pub fn len(&self) -> usize {
        self.text.len()
    }

    /// True when the file text is empty.
    pub fn is_empty(&self) -> bool {
        self.text.is_empty()
    }

    /// Number of lines (at least 1, even for empty text).
    pub fn line_count(&self) -> usize {
        self.line_starts.len()
    }

    /// Converts a byte offset to a 1-based line/column.
    ///
    /// Offsets past the end are clamped to the end of the file.
    pub fn locate(&self, offset: u32) -> LineCol {
        let offset = (offset as usize).min(self.text.len()) as u32;
        // Upper bound of offset in line_starts, minus one.
        let mut lo = 0usize;
        let mut hi = self.line_starts.len();
        while lo < hi {
            let mid = (lo + hi) / 2;
            if self.line_starts[mid] <= offset {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        let idx = lo - 1;
        LineCol {
            line: (idx + 1) as u32,
            column: offset - self.line_starts[idx] + 1,
        }
    }

    /// Returns the text of one 1-based line without its terminator.
    ///
    /// A trailing `\r` (CRLF files) is stripped. Returns empty when `line`
    /// is 0 or past the end.
    pub fn line_text(&self, line: u32) -> &str {
        if line == 0 || (line as usize) > self.line_starts.len() {
            return "";
        }
        let begin = self.line_starts[(line - 1) as usize] as usize;
        let mut end = if (line as usize) < self.line_starts.len() {
            self.line_starts[line as usize] as usize - 1
        } else {
            self.text.len()
        };
        if end > begin && self.text.as_bytes()[end - 1] == b'\r' {
            end -= 1;
        }
        &self.text[begin..end]
    }

    /// Returns the half-open byte range `[begin, end)`, clamped to the file.
    pub fn slice(&self, begin: u32, end: u32) -> &str {
        let n = self.text.len() as u32;
        let begin = begin.min(n);
        let end = end.clamp(begin, n);
        &self.text[begin as usize..end as usize]
    }

    /// Returns the bytes covered by `span`, clamped to the file.
    pub fn slice_span(&self, span: SourceSpan) -> &str {
        self.slice(span.begin, span.end)
    }
}

/// Owner of all loaded sources; hands out stable [`FileId`]s.
///
/// Ids are dense indices (`0, 1, ...`) matching the order files were added.
#[derive(Debug, Default)]
pub struct SourceMap {
    files: Vec<SourceFile>,
}

impl SourceMap {
    /// Creates an empty source map.
    pub fn new() -> Self {
        Self { files: Vec::new() }
    }

    /// Stores in-memory text under `name` and returns its new id.
    pub fn add(&mut self, name: String, text: String) -> Result<FileId, IoError> {
        if text.len() > u32::MAX as usize || self.files.len() as u64 >= NO_FILE as u64 {
            return Err(IoError::TooLarge);
        }
        self.files.push(SourceFile::new(name, text));
        Ok((self.files.len() - 1) as FileId)
    }

    /// Reads `path` from disk, strips a leading UTF-8 BOM, stores it, and
    /// returns its new id. The stored display name is `path` as a string.
    pub fn add_file(&mut self, path: &Path) -> Result<FileId, IoError> {
        let text = read_text_file(path)?;
        let text = text.strip_prefix("\u{FEFF}").unwrap_or(&text).to_string();
        self.add(path.to_string_lossy().into_owned(), text)
    }

    /// Returns the file previously stored under `id`, or `None`.
    pub fn get(&self, id: FileId) -> Option<&SourceFile> {
        self.files.get(id as usize)
    }

    /// Returns the number of files stored in the map.
    pub fn len(&self) -> usize {
        self.files.len()
    }

    /// True when no files have been stored.
    pub fn is_empty(&self) -> bool {
        self.files.is_empty()
    }
}

pub(crate) fn read_text_file(path: &Path) -> Result<String, IoError> {
    use std::io::Read;
    let meta = std::fs::metadata(path).map_err(|e| {
        if e.kind() == std::io::ErrorKind::NotFound {
            IoError::NotFound
        } else {
            IoError::FailedToOpen
        }
    })?;
    if !meta.is_file() {
        return Err(IoError::FailedToOpen);
    }
    if meta.len() > u32::MAX as u64 {
        return Err(IoError::TooLarge);
    }
    let mut file = std::fs::File::open(path).map_err(|_| IoError::FailedToOpen)?;
    let mut text = String::new();
    file.read_to_string(&mut text)
        .map_err(|_| IoError::FailedToRead)?;
    Ok(text)
}

/// True when the path's extension is exactly `.orchard`.
pub fn is_orchard_path(path: &Path) -> bool {
    path.extension().map(|e| e == "orchard").unwrap_or(false)
}

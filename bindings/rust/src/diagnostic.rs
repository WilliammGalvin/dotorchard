//! Error model: severities, codes, diagnostics, and rendering.
//!
//! Every failure in the library is a [`Diagnostic`] (single lexer/parser
//! error) or a `Vec<Diagnostic>` (schema and validation failures, which
//! aggregate). Diagnostics carry a [`SourceSpan`](crate::SourceSpan) back
//! into the [`SourceMap`](crate::SourceMap) so [`render`] can print
//! `file:line:column`, the message, the `[code]`, and a source snippet.
//!
//! ```
//! use dotorchard::{SourceMap, parse_string, render};
//!
//! let mut map = SourceMap::new();
//! let err = parse_string(&mut map, "bad.orchard", "a = ;\n".to_string()).unwrap_err();
//! let text = render(&err, &map);
//! assert!(text.contains("bad.orchard:1:5"));
//! assert!(text.contains("[expected_value]"));
//! ```

use crate::{SourceMap, SourceSpan};

/// Severity of a single diagnostic.
///
/// Most diagnostics are [`Severity::Error`]. [`Severity::Warning`] never
/// fails an operation; [`has_errors`] ignores warnings.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Severity {
    /// A fatal problem; the operation failed.
    Error,
    /// A non-fatal concern; the operation may still succeed.
    Warning,
    /// Additional context attached to another diagnostic.
    Note,
}

/// Machine-readable category of a diagnostic.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum DiagCode {
    /// File-system failure.
    IoFailure,
    /// An unexpected character in the input.
    UnexpectedCharacter,
    /// A string literal was never closed.
    UnterminatedString,
    /// A raw newline appeared inside a string literal.
    NewlineInString,
    /// An unknown `\`-escape in a string literal.
    InvalidEscape,
    /// A number literal is malformed.
    MalformedNumber,
    /// A token appeared where the grammar forbids it.
    UnexpectedToken,
    /// A `key = value` entry is missing its `;`.
    ExpectedSemicolon,
    /// A value was expected but something else was found.
    ExpectedValue,
    /// The same key appeared twice in one table.
    DuplicateKey,
    /// An integer literal does not fit in 64-bit signed range.
    IntegerOverflow,
    /// A float literal is out of `double` range.
    FloatOutOfRange,
    /// Nesting exceeded [`MAX_NESTING_DEPTH`](crate::MAX_NESTING_DEPTH).
    NestingTooDeep,
    /// A value's type does not match the schema.
    TypeMismatch,
    /// A required key is absent.
    MissingKey,
    /// A key is not declared by the schema (and `allow_unknown` is off).
    UnknownKey,
    /// A numeric/string/list value violates a min/max/size constraint.
    OutOfRange,
    /// A value is not among the schema's `one_of` alternatives.
    NotOneOf,
    /// A list with `unique = true` contains a duplicate item.
    DuplicateItem,
    /// A schema file itself is malformed or inconsistent.
    InvalidSchema,
    /// A key is not a valid identifier and cannot be written.
    InvalidKey,
    /// A NaN or infinite float cannot be represented in the format.
    NonFiniteFloat,
    /// The document root is not a table; only tables can be written.
    RootNotTable,
    /// No schema could be resolved for a document (fail-closed).
    MissingSchema,
    /// `@schema` points at the sibling schema the loader would find
    /// without a directive. Always a warning; the load still succeeds.
    RedundantDirective,
    /// A custom directive tag had no host resolver, or the resolver
    /// declined it.
    UnresolvedDirective,
    /// A schema file carries a document directive. Schema files never
    /// take directives; directives are document-only.
    DirectiveInSchema,
    /// Schema `@import` statements form a cycle.
    ImportCycle,
    /// A string value is not a valid RFC 3339 timestamp.
    InvalidTimestamp,
}

impl DiagCode {
    /// Stable snake_case name of the code (used in rendering).
    pub fn name(self) -> &'static str {
        match self {
            DiagCode::IoFailure => "io_failure",
            DiagCode::UnexpectedCharacter => "unexpected_character",
            DiagCode::UnterminatedString => "unterminated_string",
            DiagCode::NewlineInString => "newline_in_string",
            DiagCode::InvalidEscape => "invalid_escape",
            DiagCode::MalformedNumber => "malformed_number",
            DiagCode::UnexpectedToken => "unexpected_token",
            DiagCode::ExpectedSemicolon => "expected_semicolon",
            DiagCode::ExpectedValue => "expected_value",
            DiagCode::DuplicateKey => "duplicate_key",
            DiagCode::IntegerOverflow => "integer_overflow",
            DiagCode::FloatOutOfRange => "float_out_of_range",
            DiagCode::NestingTooDeep => "nesting_too_deep",
            DiagCode::TypeMismatch => "type_mismatch",
            DiagCode::MissingKey => "missing_key",
            DiagCode::UnknownKey => "unknown_key",
            DiagCode::OutOfRange => "out_of_range",
            DiagCode::NotOneOf => "not_one_of",
            DiagCode::DuplicateItem => "duplicate_item",
            DiagCode::InvalidSchema => "invalid_schema",
            DiagCode::InvalidKey => "invalid_key",
            DiagCode::NonFiniteFloat => "non_finite_float",
            DiagCode::RootNotTable => "root_not_table",
            DiagCode::MissingSchema => "missing_schema",
            DiagCode::RedundantDirective => "redundant_directive",
            DiagCode::UnresolvedDirective => "unresolved_directive",
            DiagCode::DirectiveInSchema => "directive_in_schema",
            DiagCode::ImportCycle => "import_cycle",
            DiagCode::InvalidTimestamp => "invalid_timestamp",
        }
    }

    /// Generic message for the code.
    pub fn default_message(self) -> &'static str {
        match self {
            DiagCode::IoFailure => "I/O error",
            DiagCode::UnexpectedCharacter => "unexpected character",
            DiagCode::UnterminatedString => "unterminated string literal",
            DiagCode::NewlineInString => "newline in string literal",
            DiagCode::InvalidEscape => "invalid escape sequence",
            DiagCode::MalformedNumber => "malformed number",
            DiagCode::UnexpectedToken => "unexpected token",
            DiagCode::ExpectedSemicolon => "expected ';'",
            DiagCode::ExpectedValue => "expected a value",
            DiagCode::DuplicateKey => "duplicate key",
            DiagCode::IntegerOverflow => "integer literal out of range",
            DiagCode::FloatOutOfRange => "floating point literal out of range",
            DiagCode::NestingTooDeep => "nesting too deep",
            DiagCode::TypeMismatch => "value has the wrong type",
            DiagCode::MissingKey => "missing required key",
            DiagCode::UnknownKey => "unknown key",
            DiagCode::OutOfRange => "value out of range",
            DiagCode::NotOneOf => "value is not one of the allowed values",
            DiagCode::DuplicateItem => "list contains duplicate items",
            DiagCode::InvalidSchema => "invalid schema",
            DiagCode::InvalidKey => "key cannot be written as an identifier",
            DiagCode::NonFiniteFloat => "nan and inf cannot be written",
            DiagCode::RootNotTable => "document root must be a table",
            DiagCode::MissingSchema => "no schema found for document",
            DiagCode::RedundantDirective => "redundant schema directive",
            DiagCode::UnresolvedDirective => "custom directive was not resolved by the host",
            DiagCode::DirectiveInSchema => "schema files never take directives",
            DiagCode::ImportCycle => "cyclic schema import",
            DiagCode::InvalidTimestamp => "invalid timestamp",
        }
    }
}

/// Follow-up context attached to a [`Diagnostic`].
///
/// Rendered after the main diagnostic as `note:` lines, each with its own
/// span and snippet (for example "first defined here" for duplicates).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DiagnosticNote {
    /// Location the note refers to.
    pub span: SourceSpan,
    /// Human-readable explanation.
    pub message: String,
}

/// A single error (or warning) with location, code, and context.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Diagnostic {
    /// How serious this diagnostic is (usually [`Severity::Error`]).
    pub severity: Severity,
    /// Machine-readable category.
    pub code: DiagCode,
    /// Location, or [`NO_SPAN`](crate::NO_SPAN) when synthetic.
    pub span: SourceSpan,
    /// Human-readable message.
    pub message: String,
    /// Extra context notes rendered after the main message.
    pub notes: Vec<DiagnosticNote>,
}

impl Diagnostic {
    /// Appends a note and returns the diagnostic (builder-style chaining).
    pub fn with_note(mut self, span: SourceSpan, message: impl Into<String>) -> Self {
        self.notes.push(DiagnosticNote {
            span,
            message: message.into(),
        });
        self
    }

    /// True when this diagnostic is an error (not a warning or note).
    pub fn is_error(&self) -> bool {
        self.severity == Severity::Error
    }
}

/// Builds a diagnostic with the code's default message.
pub fn make_error(code: DiagCode, span: SourceSpan) -> Diagnostic {
    make_error_msg(code, span, code.default_message().to_string())
}

/// Builds a diagnostic with an explicit message.
pub fn make_error_msg(code: DiagCode, span: SourceSpan, message: impl Into<String>) -> Diagnostic {
    Diagnostic {
        severity: Severity::Error,
        code,
        span,
        message: message.into(),
        notes: Vec::new(),
    }
}

/// Builds a non-fatal `warning` diagnostic with an explicit message.
pub fn make_warning(code: DiagCode, span: SourceSpan, message: impl Into<String>) -> Diagnostic {
    Diagnostic {
        severity: Severity::Warning,
        code,
        span,
        message: message.into(),
        notes: Vec::new(),
    }
}

/// Returns true when at least one entry in `list` is an error.
///
/// Warnings alone do not count.
pub fn has_errors(list: &[Diagnostic]) -> bool {
    list.iter().any(|d| d.severity == Severity::Error)
}

fn severity_name(s: Severity) -> &'static str {
    match s {
        Severity::Error => "error",
        Severity::Warning => "warning",
        Severity::Note => "note",
    }
}

fn append_header(
    out: &mut String,
    sev: Severity,
    message: &str,
    span: SourceSpan,
    map: &SourceMap,
    code: Option<DiagCode>,
) {
    if span.has_file() {
        if let Some(file) = map.get(span.file) {
            let lc = file.locate(span.begin);
            out.push_str(file.name());
            out.push(':');
            out.push_str(&lc.line.to_string());
            out.push(':');
            out.push_str(&lc.column.to_string());
            out.push_str(": ");
        }
    }
    out.push_str(severity_name(sev));
    out.push_str(": ");
    out.push_str(message);
    if let Some(c) = code {
        out.push_str(" [");
        out.push_str(c.name());
        out.push(']');
    }
    out.push('\n');
}

fn append_snippet(out: &mut String, span: SourceSpan, map: &SourceMap) {
    if !span.has_file() {
        return;
    }
    const MAX_WIDTH: usize = 100;
    const LEAD: usize = 20;
    let Some(file) = map.get(span.file) else {
        return;
    };
    let lc = file.locate(span.begin);
    let line = file.line_text(lc.line);
    let number = lc.line.to_string();
    let col0 = ((lc.column - 1) as usize).min(line.len());
    let mut len = (span.size().max(1)) as usize;
    let mut start = 0usize;
    if col0 + len > MAX_WIDTH {
        start = col0.saturating_sub(LEAD);
    }
    let stop = line.len().min(start + MAX_WIDTH);
    if col0 < stop {
        len = len.min(stop - col0);
    } else {
        len = 1;
    }
    let cut_left = start > 0;
    let cut_right = stop < line.len();

    out.push(' ');
    out.push_str(&number);
    out.push_str(" | ");
    if cut_left {
        out.push_str("...");
    }
    out.push_str(&line[start..stop]);
    if cut_right {
        out.push_str("...");
    }
    out.push('\n');
    out.push_str(&" ".repeat(number.len() + 1));
    out.push_str(" | ");
    if cut_left {
        out.push_str("   ");
    }
    for ch in line[start..col0].chars() {
        out.push(if ch == '\t' { '\t' } else { ' ' });
    }
    // Careful: col0 is a byte offset; underline by display width of the
    // covered text is approximated with byte length here (matches C++).
    out.push_str(&"^".repeat(len.max(1)));
    out.push('\n');
}

/// Renders one diagnostic with `file:line:column`, snippet, and notes.
///
/// The output ends with a newline.
///
/// ```
/// use dotorchard::{SourceMap, parse_string, render};
///
/// let mut map = SourceMap::new();
/// let err = parse_string(&mut map, "bad.orchard", "a = ;\n".to_string()).unwrap_err();
/// let text = render(&err, &map);
/// assert!(text.starts_with("bad.orchard:1:5: error:"));
/// ```
pub fn render(d: &Diagnostic, map: &SourceMap) -> String {
    let mut out = String::new();
    append_header(&mut out, d.severity, &d.message, d.span, map, Some(d.code));
    append_snippet(&mut out, d.span, map);
    for note in &d.notes {
        append_header(
            &mut out,
            Severity::Note,
            &note.message,
            note.span,
            map,
            None,
        );
        append_snippet(&mut out, note.span, map);
    }
    out
}

/// Renders a list of diagnostics, separated by blank lines.
pub fn render_all(list: &[Diagnostic], map: &SourceMap) -> String {
    let mut out = String::new();
    for d in list {
        if !out.is_empty() {
            out.push('\n');
        }
        out.push_str(&render(d, map));
    }
    out
}

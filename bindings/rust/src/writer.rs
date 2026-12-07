//! Serializer: [`Value`] document → canonical `.orchard` text.
//!
//! [`write`] renders a table-rooted document back to source text, emitting
//! `key = value;` entries and the `key { ... }` shorthand for nested
//! tables. Scalar-only lists that fit are kept inline; everything else is
//! expanded one item per line.
//!
//! ```
//! use dotorchard::{Table, Value, write};
//!
//! let mut t = Table::new();
//! t.set("name".to_string(), Value::string("cherry"));
//! t.set("opt_level".to_string(), Value::int(2));
//! let text = write(&Value::Table(t, dotorchard::NO_SPAN), &Default::default()).unwrap();
//! assert_eq!(text, "name = \"cherry\";\nopt_level = 2;\n");
//! ```

use crate::parser::MAX_NESTING_DEPTH;
use crate::{
    make_error_msg, DiagCode, Diagnostic, SchemaDirective, SourceSpan, Table, Value, ValueType,
};

/// Formatting knobs for [`write`].
///
/// Only layout is affected; the output always parses back to an equal value.
#[derive(Debug, Clone)]
pub struct WriteOptions {
    /// Spaces per nesting level.
    pub indent: usize,
    /// Max width (including indentation) for keeping a scalar list inline.
    pub max_inline_width: usize,
}

impl Default for WriteOptions {
    fn default() -> Self {
        Self {
            indent: 2,
            max_inline_width: 80,
        }
    }
}

fn is_identifier(s: &str) -> bool {
    let mut chars = s.chars();
    match chars.next() {
        Some(c) if c.is_ascii_alphabetic() || c == '_' => {}
        _ => return false,
    }
    s.chars().all(|c| c.is_ascii_alphanumeric() || c == '_')
}

fn is_scalar(v: &Value) -> bool {
    !matches!(v.kind(), ValueType::List | ValueType::Table)
}

fn format_double(v: f64) -> String {
    // Shortest round-trip representation, matching the C++ to_chars output.
    let s = format!("{v:?}");
    s
}

fn append_string(out: &mut String, s: &str) {
    out.push('"');
    for c in s.chars() {
        match c {
            '\n' => out.push_str("\\n"),
            '\t' => out.push_str("\\t"),
            '\r' => out.push_str("\\r"),
            '\0' => out.push_str("\\0"),
            '\\' => out.push_str("\\\\"),
            '"' => out.push_str("\\\""),
            _ => out.push(c),
        }
    }
    out.push('"');
}

fn append_scalar(out: &mut String, v: &Value) -> Result<(), Diagnostic> {
    match v {
        Value::Bool(b, _) => {
            out.push_str(if *b { "true" } else { "false" });
            Ok(())
        }
        Value::Int(i, _) => {
            out.push_str(&i.to_string());
            Ok(())
        }
        Value::Float(f, span) => {
            if !f.is_finite() {
                return Err(make_error_msg(
                    DiagCode::NonFiniteFloat,
                    *span,
                    DiagCode::NonFiniteFloat.default_message().to_string(),
                ));
            }
            let s = format_double(*f);
            out.push_str(&s);
            if !s.contains(['.', 'e', 'E']) {
                out.push_str(".0");
            }
            Ok(())
        }
        Value::Str(s, _) => {
            append_string(out, s);
            Ok(())
        }
        _ => Ok(()),
    }
}

struct Writer<'a> {
    opts: &'a WriteOptions,
    out: String,
}

impl<'a> Writer<'a> {
    fn too_deep(v: &Value) -> Diagnostic {
        make_error_msg(
            DiagCode::NestingTooDeep,
            v.span(),
            format!("nesting deeper than {MAX_NESTING_DEPTH}"),
        )
    }

    fn pad(&mut self, level: usize) {
        for _ in 0..level * self.opts.indent {
            self.out.push(' ');
        }
    }

    fn column(&self, level: usize) -> usize {
        level * self.opts.indent
    }

    fn value_text(&mut self, v: &Value, level: i32, prefix: usize) -> Result<(), Diagnostic> {
        if level > MAX_NESTING_DEPTH {
            return Err(Self::too_deep(v));
        }
        match v {
            Value::List(items, _) => self.list_text(items, v, level, prefix),
            Value::Table(t, _) => {
                if t.is_empty() {
                    self.out.push_str("{ }");
                    return Ok(());
                }
                self.out.push_str("{\n");
                self.items(t, (level + 1) as usize)?;
                self.pad(level as usize);
                self.out.push('}');
                Ok(())
            }
            _ => append_scalar(&mut self.out, v),
        }
    }

    fn list_text(
        &mut self,
        items: &[Value],
        ls: &Value,
        level: i32,
        prefix: usize,
    ) -> Result<(), Diagnostic> {
        if items.is_empty() {
            self.out.push_str("[]");
            return Ok(());
        }
        if items.iter().all(is_scalar) {
            let mut line = String::from("[");
            for (i, item) in items.iter().enumerate() {
                if i > 0 {
                    line.push_str(", ");
                }
                append_scalar(&mut line, item)?;
            }
            line.push(']');
            // Keep the C++ boundary exactly: inline when the closing bracket
            // plus one fits within the width.
            #[allow(clippy::int_plus_one)]
            if prefix + line.len() + 1 <= self.opts.max_inline_width {
                self.out.push_str(&line);
                return Ok(());
            }
        }
        if level + 1 > MAX_NESTING_DEPTH {
            return Err(Self::too_deep(ls));
        }
        self.out.push_str("[\n");
        for item in items {
            self.pad((level + 1) as usize);
            self.value_text(item, level + 1, self.column((level + 1) as usize))?;
            self.out.push_str(",\n");
        }
        self.pad(level as usize);
        self.out.push(']');
        Ok(())
    }

    fn items(&mut self, tbl: &Table, level: usize) -> Result<(), Diagnostic> {
        for entry in tbl {
            if !is_identifier(&entry.key) {
                let span = if entry.key_span.has_file() {
                    entry.key_span
                } else {
                    entry.val.span()
                };
                return Err(make_error_msg(
                    DiagCode::InvalidKey,
                    span,
                    format!("key '{}' is not a valid indentifier", entry.key),
                ));
            }
            self.pad(level);
            self.out.push_str(&entry.key);
            if entry.val.kind() == ValueType::Table {
                self.out.push(' ');
                self.value_text(&entry.val, level as i32, 0)?;
                self.out.push('\n');
            } else {
                self.out.push_str(" = ");
                let prefix = self.column(level) + entry.key.len() + 3;
                self.value_text(&entry.val, level as i32, prefix)?;
                self.out.push_str(";\n");
            }
        }
        Ok(())
    }

    fn run(mut self, root: &Value) -> Result<String, Diagnostic> {
        let tbl = root.as_table().ok_or_else(|| {
            make_error_msg(
                DiagCode::RootNotTable,
                root.span(),
                DiagCode::RootNotTable.default_message().to_string(),
            )
        })?;
        self.items(tbl, 0)?;
        Ok(self.out)
    }
}

/// Serializes a document to `.orchard` source text.
///
/// Requirements: `root` must be a table, keys must be valid identifiers,
/// floats must be finite, and nesting must stay within bounds.
/// The returned text ends with a newline after every entry.
pub fn write(root: &Value, opts: &WriteOptions) -> Result<String, Diagnostic> {
    Writer {
        opts,
        out: String::new(),
    }
    .run(root)
}

fn append_quoted(out: &mut String, path: &str) {
    out.push('"');
    for c in path.chars() {
        if c == '"' || c == '\\' {
            out.push('\\');
        }
        out.push(c);
    }
    out.push('"');
}

fn directive_prefix(directive: &SchemaDirective) -> String {
    use crate::parser::DirectiveKind;
    match directive.kind {
        DirectiveKind::None => String::new(),
        DirectiveKind::SchemaPath => {
            let mut out = String::from("@schema ");
            append_quoted(&mut out, &directive.path);
            out
        }
        DirectiveKind::NoSchema => "@no-schema".to_string(),
        DirectiveKind::Custom => format!("@{}", directive.tag),
    }
}

/// Serializes a document with its directive preamble.
///
/// Same as [`write`], but emits the document's directive first so the
/// result reloads through [`load`](crate::load) without a sibling schema.
pub fn write_document(
    directive: &SchemaDirective,
    root: &Value,
    opts: &WriteOptions,
) -> Result<String, Diagnostic> {
    let body = write(root, opts)?;
    let prefix = directive_prefix(directive);
    if prefix.is_empty() {
        return Ok(body);
    }
    Ok(format!("{prefix}\n\n{body}"))
}

/// Serializes a parsed [`Document`](crate::Document) with its directive.
pub fn write_parsed_document(
    doc: &crate::Document,
    opts: &WriteOptions,
) -> Result<String, Diagnostic> {
    write_document(&doc.directive, &doc.root, opts)
}

/// Location span helper kept for parity with the C++ writer fallback.
#[allow(dead_code)]
fn _key_span(_s: SourceSpan) -> SourceSpan {
    _s
}

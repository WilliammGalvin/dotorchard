//! Verified loading: directive → schema → checked [`Value`].
//!
//! The schema is always resolved from the document itself: the top-of-file
//! directive (`@schema`, `@no-schema`, or a host-defined `@tag`) or, when
//! absent, the sibling `<stem>.schema.orchard` convention. Custom tags are
//! deferred to a [`CustomResolver`]; without one the load fails closed with
//! `unresolved_directive`. Documents are never silently left unvalidated.
//!
//! ```
//! use dotorchard::{SourceMap, load_string};
//!
//! let mut map = SourceMap::new();
//! let doc = load_string(&mut map, "doc.orchard", "@no-schema\na = 1;\n").unwrap();
//! assert_eq!(doc.root().get("a").unwrap().as_int(), Some(1));
//! ```

use crate::{
    is_orchard_path, lex, load_schema, make_error_msg, make_warning,
    parser::{parse_document, DirectiveKind},
    validator::{apply_defaults, validate},
    DiagCode, Diagnostic, Schema, SchemaDirective, SourceMap, SourceSpan, Value, NO_SPAN,
};
use std::path::{Path, PathBuf};

/// Sorted-key view over a document root.
///
/// Keyed access is order-independent; [`iter_sorted`](Contents::iter_sorted)
/// visits entries in byte order by key. The raw root stays available as
/// [`root`](Contents::root) for [`write`](crate::write).
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Contents {
    root: Value,
}

impl Contents {
    /// Takes ownership of `root`.
    pub fn new(root: Value) -> Self {
        Self { root }
    }

    /// Returns the value stored under `key`, or `None` when absent.
    ///
    /// Returns `None` when the root is not a table.
    pub fn get(&self, key: &str) -> Option<&Value> {
        self.root.get(key)
    }

    /// Returns the value stored under `key` mutably, or `None`.
    pub fn get_mut(&mut self, key: &str) -> Option<&mut Value> {
        self.root.get_mut(key)
    }

    /// True when `key` is present in the table.
    pub fn contains(&self, key: &str) -> bool {
        self.get(key).is_some()
    }

    /// Number of top-level fields (0 for non-tables).
    pub fn len(&self) -> usize {
        self.root.as_table().map(|t| t.len()).unwrap_or(0)
    }

    /// True when there are no top-level fields.
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// Iterates over entries in sorted-key (byte) order.
    pub fn iter_sorted(&self) -> Vec<&crate::Entry> {
        let mut entries: Vec<&crate::Entry> = match self.root.as_table() {
            Some(t) => t.iter().collect(),
            None => Vec::new(),
        };
        entries.sort_by(|a, b| a.key.as_bytes().cmp(b.key.as_bytes()));
        entries
    }

    /// Inserts or overwrites `key`.
    pub fn set(&mut self, key: String, val: Value) {
        match self.root.as_table_mut() {
            Some(t) => {
                t.set(key, val);
            }
            None => {
                let mut t = crate::Table::new();
                t.set(key, val);
                self.root = Value::Table(t, self.root.span());
            }
        }
    }

    /// Removes `key`. Returns true when an entry was removed.
    pub fn erase(&mut self, key: &str) -> bool {
        match self.root.as_table_mut() {
            Some(t) => t.erase(key),
            None => false,
        }
    }

    /// Returns the owned document root.
    pub fn root(&self) -> &Value {
        &self.root
    }

    /// Returns the owned document root mutably.
    pub fn root_mut(&mut self) -> &mut Value {
        &mut self.root
    }
}

impl AsRef<Value> for Contents {
    fn as_ref(&self) -> &Value {
        &self.root
    }
}

impl From<Contents> for Value {
    fn from(c: Contents) -> Value {
        c.root
    }
}

/// A successfully loaded document plus non-fatal warnings.
#[derive(Debug, Clone, PartialEq)]
pub struct LoadedDocument {
    /// The verified (or explicitly unvalidated) document contents.
    pub contents: Contents,
    /// Non-fatal warnings; empty when clean.
    pub warnings: Vec<Diagnostic>,
    /// The directive the document carried (`none` when absent).
    pub directive: SchemaDirective,
}

impl LoadedDocument {
    /// Document root value.
    pub fn root(&self) -> &Value {
        self.contents.root()
    }
}

/// Resolves a host-defined directive tag to a schema.
///
/// Called with the tag (without `@`) and the document path (empty for
/// string loads). Returning `None` fails with `unresolved_directive`;
/// returning `Err` propagates the host's own diagnostics instead.
pub type CustomResolver = dyn Fn(&str, &Path) -> Result<Option<Schema>, Vec<Diagnostic>>;

fn single(d: Diagnostic) -> Vec<Diagnostic> {
    vec![d]
}

fn apply_and_validate(mut doc: Value, s: &Schema) -> Result<Value, Vec<Diagnostic>> {
    apply_defaults(&mut doc, s);
    let errors = validate(&doc, s);
    if crate::has_errors(&errors) {
        return Err(errors);
    }
    Ok(doc)
}

fn sibling_schema_path(document: &Path) -> PathBuf {
    let stem = document
        .file_stem()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_default();
    let name = format!("{stem}.schema.orchard");
    match document.parent() {
        Some(p) if !p.as_os_str().is_empty() => p.join(name),
        _ => PathBuf::from(name),
    }
}

fn resolve_schema_path(base: &Path, raw: &str) -> PathBuf {
    let rel = PathBuf::from(raw);
    if rel.is_absolute() || base.as_os_str().is_empty() {
        rel
    } else {
        base.join(rel)
    }
}

fn file_exists(path: &Path) -> bool {
    std::fs::metadata(path)
        .map(|m| m.is_file())
        .unwrap_or(false)
}

fn lexical_normal(p: &Path) -> PathBuf {
    let mut out = PathBuf::new();
    let mut has_root = false;
    for comp in p.components() {
        use std::path::Component::*;
        match comp {
            Prefix(p) => out.push(p.as_os_str()),
            RootDir => {
                out.push("/");
                has_root = true;
            }
            CurDir => {}
            ParentDir => {
                if !out.pop() {
                    out.push("..");
                }
            }
            Normal(c) => out.push(c),
        }
    }
    if out.as_os_str().is_empty() {
        if has_root {
            PathBuf::from("/")
        } else {
            PathBuf::from(".")
        }
    } else {
        out
    }
}

#[allow(clippy::too_many_arguments)]
fn resolve(
    map: &mut SourceMap,
    tokens: Vec<crate::Token>,
    base: &Path,
    document: &Path,
    sibling: Option<PathBuf>,
    display: &str,
    resolve_custom: Option<&CustomResolver>,
) -> Result<LoadedDocument, Vec<Diagnostic>> {
    let doc = parse_document(&tokens).map_err(single)?;
    match doc.directive.kind {
        DirectiveKind::NoSchema => Ok(LoadedDocument {
            contents: Contents::new(doc.root),
            warnings: Vec::new(),
            directive: doc.directive,
        }),
        DirectiveKind::SchemaPath => {
            let directive = doc.directive;
            let schema_path = resolve_schema_path(base, &directive.path);
            let loaded = load_schema(map, &schema_path)?;
            let validated = apply_and_validate(doc.root, &loaded)?;
            let mut warnings = Vec::new();
            if let Some(sib) = sibling {
                if lexical_normal(&schema_path) == lexical_normal(&sib) {
                    warnings.push(make_warning(
                        DiagCode::RedundantDirective,
                        directive.span,
                        format!(
                            "@schema points at '{}', which is the sibling schema the loader would find without a directive; remove the directive",
                            schema_path.display()
                        ),
                    ));
                }
            }
            Ok(LoadedDocument {
                contents: Contents::new(validated),
                warnings,
                directive,
            })
        }
        DirectiveKind::Custom => {
            let directive = doc.directive;
            if directive.tag == "contained" {
                return Err(single(make_error_msg(
                    DiagCode::UnresolvedDirective,
                    directive.span,
                    "@contained was removed in 2.0.0; move the embedded schema to a .schema.orchard file",
                )));
            }
            let Some(resolver) = resolve_custom else {
                return Err(single(make_error_msg(
                    DiagCode::UnresolvedDirective,
                    directive.span,
                    format!(
                        "custom directive '@{}' requires a host resolver; use the load() overload that accepts a custom resolver",
                        directive.tag
                    ),
                )));
            };
            let resolved = resolver(&directive.tag, document)?;
            let Some(schema) = resolved else {
                return Err(single(make_error_msg(
                    DiagCode::UnresolvedDirective,
                    directive.span,
                    format!(
                        "host resolver did not resolve custom directive '@{}'",
                        directive.tag
                    ),
                )));
            };
            let validated = apply_and_validate(doc.root, &schema)?;
            Ok(LoadedDocument {
                contents: Contents::new(validated),
                warnings: Vec::new(),
                directive,
            })
        }
        DirectiveKind::None => {
            let Some(sib) = sibling else {
                return Err(single(make_error_msg(
                    DiagCode::MissingSchema,
                    NO_SPAN,
                    format!(
                        "no schema found for document '{display}': string loads have no sibling default, so a directive ('@schema', '@no-schema', or a host-defined '@tag') is required"
                    ),
                )));
            };
            if !file_exists(&sib) {
                return Err(single(make_error_msg(
                    DiagCode::MissingSchema,
                    NO_SPAN,
                    format!(
                        "no schema found for document '{display}': sibling '{}' does not exist",
                        sib.display()
                    ),
                )));
            }
            let loaded = load_schema(map, &sib)?;
            let validated = apply_and_validate(doc.root, &loaded)?;
            Ok(LoadedDocument {
                contents: Contents::new(validated),
                warnings: Vec::new(),
                directive: doc.directive,
            })
        }
    }
}

fn load_file_impl(
    map: &mut SourceMap,
    document: &Path,
    resolve_custom: Option<&CustomResolver>,
) -> Result<LoadedDocument, Vec<Diagnostic>> {
    if !is_orchard_path(document) {
        return Err(single(make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!(
                "{}: {}",
                document.display(),
                crate::source::IoError::NotOrchardFile
            ),
        )));
    }
    let id = map.add_file(document).map_err(|e| {
        single(make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!("{}: {e}", document.display()),
        ))
    })?;
    let text = map
        .get(id)
        .map(|f| f.text().to_string())
        .unwrap_or_default();
    let tokens = lex(&text, id).map_err(single)?;
    let base: PathBuf = document
        .parent()
        .map(|p| p.to_path_buf())
        .unwrap_or_default();
    let display = document.to_string_lossy().into_owned();
    resolve(
        map,
        tokens,
        &base,
        document,
        Some(sibling_schema_path(document)),
        &display,
        resolve_custom,
    )
}

fn load_string_impl(
    map: &mut SourceMap,
    name: String,
    text: String,
    resolve_custom: Option<&CustomResolver>,
) -> Result<LoadedDocument, Vec<Diagnostic>> {
    let display = name.clone();
    let id = map.add(name, text).map_err(|e| {
        single(make_error_msg(
            DiagCode::IoFailure,
            SourceSpan::new(crate::NO_FILE, 0, 0),
            format!("{display}: {e}"),
        ))
    })?;
    let text = map
        .get(id)
        .map(|f| f.text().to_string())
        .unwrap_or_default();
    let tokens = lex(&text, id).map_err(single)?;
    resolve(
        map,
        tokens,
        Path::new(""),
        Path::new(""),
        None,
        &display,
        resolve_custom,
    )
}

/// Loads a document, resolving its schema from its directive/sibling.
///
/// - `@schema "path"`: loads that schema, resolved relative to the
///   document file's directory (redundant when it names the sibling);
/// - `@no-schema`: no validation; the parsed value is returned as-is;
/// - `@tag` (host-defined): fails with `unresolved_directive` unless the
///   [`load_with_resolver`] overload is used;
/// - no directive: the sibling `<stem>.schema.orchard` next to the
///   document, otherwise a `missing_schema` diagnostic.
///
/// ```
/// use dotorchard::{SourceMap, load};
/// use std::path::Path;
///
/// let mut map = SourceMap::new();
/// let doc = load(&mut map, Path::new("../../examples/cherry.orchard")).unwrap();
/// assert_eq!(doc.contents.get("name").unwrap().as_string().unwrap(), "cherry");
/// ```
pub fn load(map: &mut SourceMap, document: &Path) -> Result<LoadedDocument, Vec<Diagnostic>> {
    load_file_impl(map, document, None)
}

/// Loads a document, deferring custom directive tags to `resolve_custom`.
///
/// Behaves like [`load`] for primitive directives, and calls
/// `resolve_custom(tag, document)` for a custom directive such as
/// `@cherry`.
pub fn load_with_resolver(
    map: &mut SourceMap,
    document: &Path,
    resolve_custom: &CustomResolver,
) -> Result<LoadedDocument, Vec<Diagnostic>> {
    load_file_impl(map, document, Some(resolve_custom))
}

/// String overload of [`load`] for in-memory documents.
///
/// `@schema` paths resolve against the current working directory and the
/// sibling default is unavailable, so a document without a directive fails
/// with `missing_schema`. Custom tags fail with `unresolved_directive`
/// unless the resolver overload is used.
pub fn load_string(
    map: &mut SourceMap,
    name: &str,
    text: &str,
) -> Result<LoadedDocument, Vec<Diagnostic>> {
    load_string_impl(map, name.to_string(), text.to_string(), None)
}

/// String overload of [`load`] that defers custom tags to `resolve_custom`.
pub fn load_string_with_resolver(
    map: &mut SourceMap,
    name: &str,
    text: &str,
    resolve_custom: &CustomResolver,
) -> Result<LoadedDocument, Vec<Diagnostic>> {
    load_string_impl(
        map,
        name.to_string(),
        text.to_string(),
        Some(resolve_custom),
    )
}

/// Parses an already-stored source file (no validation, no directives).
pub fn parse_source(map: &SourceMap, id: crate::FileId) -> Result<Value, Diagnostic> {
    let file = map
        .get(id)
        .ok_or_else(|| make_error_msg(DiagCode::IoFailure, NO_SPAN, "unknown file id"))?;
    let tokens = lex(file.text(), id)?;
    crate::parse(&tokens)
}

/// Stores `text` under `name` in `map`, then parses it (no validation).
pub fn parse_string(
    map: &mut SourceMap,
    name: &str,
    text: String,
) -> Result<ParsedString, Diagnostic> {
    let id = map
        .add(name.to_string(), text)
        .map_err(|e| make_error_msg(DiagCode::IoFailure, NO_SPAN, format!("{name}: {e}")))?;
    Ok(ParsedString {
        root: parse_source(map, id)?,
        file: id,
    })
}

/// Parsed string document with its file id.
#[derive(Debug)]
pub struct ParsedString {
    /// Table root value.
    pub root: Value,
    /// File id of the stored text in the map.
    pub file: crate::FileId,
}

/// Reads and parses the `.orchard` file at `path` (no validation).
///
/// The extension must be exactly `.orchard`.
pub fn load_path(map: &mut SourceMap, path: &Path) -> Result<Value, Diagnostic> {
    if !is_orchard_path(path) {
        return Err(make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!(
                "{}: {}",
                path.display(),
                crate::source::IoError::NotOrchardFile
            ),
        ));
    }
    let id = map.add_file(path).map_err(|e| {
        make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!("{}: {e}", path.display()),
        )
    })?;
    parse_source(map, id)
}

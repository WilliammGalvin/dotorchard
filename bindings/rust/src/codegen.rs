//! Rust source generation from a [`Schema`].
//!
//! [`generate_rust`] emits dependency-free Rust source (only the standard
//! library plus this crate): one `pub struct` per table, with [`FromValue`]
//! implementations built on [`TableReader`] that mirror the C++
//! `dotorchard gen` output struct-for-struct.
//!
//! ```
//! use dotorchard::{generate_rust, parse_schema, CodegenOptions, SourceMap};
//!
//! let mut map = SourceMap::new();
//! let schema = parse_schema(
//!     &mut map,
//!     "cherry.schema.orchard",
//!     "version: int;\nopt_level: int?;\n".to_string(),
//! )
//! .unwrap();
//! let src = generate_rust(&schema, &CodegenOptions::new("cherry"));
//! assert!(src.contains("pub struct Cherry"));
//! assert!(src.contains("pub opt_level: Option<i64>"));
//! ```

use crate::{FieldSchema, Schema, SchemaType};

/// Options controlling [`generate_rust`] output.
///
/// ```
/// use dotorchard::CodegenOptions;
///
/// let opts = CodegenOptions::new("cherry").with_module("model");
/// assert_eq!(opts.root_name, "cherry");
/// assert_eq!(opts.module_name.as_deref(), Some("model"));
/// ```
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CodegenOptions {
    /// Name of the top-level struct (converted to `PascalCase`).
    pub root_name: String,
    /// Optional `pub mod` wrapper (should be `snake_case`); [`None`] emits
    /// items at the top level.
    pub module_name: Option<String>,
}

impl CodegenOptions {
    /// Creates options with `root_name` and no module wrapper.
    ///
    /// ```
    /// use dotorchard::CodegenOptions;
    ///
    /// let opts = CodegenOptions::new("cherry");
    /// assert_eq!(opts.root_name, "cherry");
    /// assert_eq!(opts.module_name, None);
    /// ```
    pub fn new(root_name: impl Into<String>) -> Self {
        Self {
            root_name: root_name.into(),
            module_name: None,
        }
    }

    /// Wraps the generated items in `pub mod <module>`.
    ///
    /// ```
    /// use dotorchard::CodegenOptions;
    ///
    /// let opts = CodegenOptions::new("cherry").with_module("model");
    /// assert_eq!(opts.module_name.as_deref(), Some("model"));
    /// ```
    pub fn with_module(mut self, module: impl Into<String>) -> Self {
        self.module_name = Some(module.into());
        self
    }
}

/// Derives a `PascalCase` struct name from a schema file stem.
///
/// Strips a trailing `.schema` suffix, splits on non-alphanumeric
/// separators, and capitalizes each part (`"my-app"` → `"MyApp"`). An empty
/// result falls back to `"GeneratedRoot"`.
///
/// The C++ `default_root_name` instead sanitizes to the file-stem spelling
/// (lowercase for typical stems); Rust struct names are `PascalCase` by
/// convention, hence this intentional divergence.
///
/// ```
/// use dotorchard::default_root_name;
///
/// assert_eq!(default_root_name("cherry"), "Cherry");
/// assert_eq!(default_root_name("my-app"), "MyApp");
/// assert_eq!(default_root_name("my_app.schema"), "MyApp");
/// assert_eq!(default_root_name("v2_config"), "V2Config");
/// ```
pub fn default_root_name(stem: &str) -> String {
    let base = stem.strip_suffix(".schema").unwrap_or(stem);
    to_pascal(base)
}

fn to_pascal(s: &str) -> String {
    let mut out = String::new();
    for part in s.split(|c: char| !c.is_alphanumeric()) {
        if part.is_empty() {
            continue;
        }
        let mut chars = part.chars();
        if let Some(first) = chars.next() {
            out.extend(first.to_uppercase());
            out.push_str(chars.as_str());
        }
    }
    if out.is_empty() {
        out.push_str("GeneratedRoot");
    }
    out
}

fn to_snake(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for c in s.chars() {
        if c.is_alphanumeric() {
            for l in c.to_lowercase() {
                out.push(l);
            }
        } else {
            out.push('_');
        }
    }
    if out.is_empty() {
        out.push_str("value");
    }
    if out.starts_with(|c: char| c.is_ascii_digit()) {
        out.insert(0, '_');
    }
    if is_rust_keyword(&out) {
        out.push('_');
    }
    out
}

fn is_rust_keyword(name: &str) -> bool {
    matches!(
        name,
        "as" | "break"
            | "const"
            | "continue"
            | "crate"
            | "else"
            | "enum"
            | "extern"
            | "false"
            | "fn"
            | "for"
            | "if"
            | "impl"
            | "in"
            | "let"
            | "loop"
            | "match"
            | "mod"
            | "move"
            | "mut"
            | "pub"
            | "ref"
            | "return"
            | "self"
            | "Self"
            | "static"
            | "struct"
            | "super"
            | "trait"
            | "true"
            | "type"
            | "unsafe"
            | "use"
            | "where"
            | "while"
            | "async"
            | "await"
            | "dyn"
            | "abstract"
            | "become"
            | "box"
            | "do"
            | "final"
            | "macro"
            | "override"
            | "priv"
            | "typeof"
            | "unsized"
            | "virtual"
            | "yield"
            | "try"
    )
}

fn scalar_rust(ty: SchemaType) -> &'static str {
    match ty {
        SchemaType::Str | SchemaType::Timestamp => "String",
        SchemaType::Integer => "i64",
        SchemaType::Floating | SchemaType::Number => "f64",
        SchemaType::Boolean => "bool",
        SchemaType::List | SchemaType::Table => "Value",
    }
}

fn is_table_field(field: &FieldSchema) -> bool {
    field.ty == SchemaType::Table
        || (field.ty == SchemaType::List && field.element_type == Some(SchemaType::Table))
}

fn rust_type(field: &FieldSchema, child: &str) -> String {
    if field.ty == SchemaType::Table {
        return child.to_string();
    }
    if field.ty != SchemaType::List {
        return scalar_rust(field.ty).to_string();
    }
    match field.element_type {
        None => "Vec<Value>".to_string(),
        Some(SchemaType::Table) => format!("Vec<{child}>"),
        Some(SchemaType::List) => "Vec<Vec<Value>>".to_string(),
        Some(t) => format!("Vec<{}>", scalar_rust(t)),
    }
}

fn unique_member_names(fields: &[FieldSchema]) -> Vec<String> {
    let mut names = Vec::with_capacity(fields.len());
    for field in fields {
        let base = to_snake(&field.name);
        let mut name = base.clone();
        let mut suffix = 2;
        while names.iter().any(|n| n == &name) {
            name = format!("{base}_{suffix}");
            suffix += 1;
        }
        names.push(name);
    }
    names
}

fn unique_child_names(fields: &[FieldSchema], struct_name: &str) -> Vec<String> {
    let mut names = vec![String::new(); fields.len()];
    let mut used = Vec::new();
    for (i, field) in fields.iter().enumerate() {
        if !is_table_field(field) {
            continue;
        }
        let base = format!("{struct_name}{}", to_pascal(&field.name));
        let mut name = base.clone();
        let mut suffix = 2;
        while used.iter().any(|n| n == &name) {
            name = format!("{base}_{suffix}");
            suffix += 1;
        }
        used.push(name.clone());
        names[i] = name;
    }
    names
}

fn emit_table(out: &mut String, fields: &[FieldSchema], struct_name: &str, allow_unknown: bool) {
    let children = unique_child_names(fields, struct_name);
    for (i, field) in fields.iter().enumerate() {
        if !children[i].is_empty() {
            emit_table(out, &field.fields, &children[i], field.allow_unknown);
        }
    }

    let members = unique_member_names(fields);

    out.push_str("#[derive(Debug, Clone, Default, PartialEq)]\n");
    out.push_str(&format!("pub struct {struct_name} {{\n"));
    for (i, field) in fields.iter().enumerate() {
        let mut ty = rust_type(field, &children[i]);
        if !field.required {
            ty = format!("Option<{ty}>");
        }
        if field.ty == SchemaType::Timestamp {
            out.push_str("    /// Timestamp (RFC 3339) stored as a string.\n");
        }
        out.push_str(&format!("    pub {}: {ty},\n", members[i]));
    }
    out.push_str("}\n\n");

    let mut body = String::new();
    body.push_str("        let mut reader = TableReader::new(v);\n");
    body.push_str("        let mut out = Self::default();\n");
    if allow_unknown {
        body.push_str("        reader.allow_unknown();\n");
    }
    for (i, field) in fields.iter().enumerate() {
        // Generated optional fields are always `Option<T>`, so they read
        // through `optional_opt` (see `TableReader`).
        let method = if field.required {
            "required"
        } else {
            "optional_opt"
        };
        body.push_str(&format!(
            "        reader.{}(\"{}\", &mut out.{});\n",
            method, field.name, members[i]
        ));
    }

    out.push_str(&format!("impl FromValue for {struct_name} {{\n"));
    out.push_str("    fn from_value(v: &Value) -> Result<Self, Diagnostic> {\n");
    out.push_str(&body);
    out.push_str("        reader.finish(out)\n");
    out.push_str("    }\n");
    out.push_str("    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {\n");
    out.push_str(&body);
    out.push_str("        reader.finish_all(out)\n");
    out.push_str("    }\n");
    out.push_str("}\n\n");
}

/// Generates dependency-free Rust source for `schema`.
///
/// The output declares one `pub struct` per table (nested tables become
/// nested structs; lists of tables become `Vec<Nested>`), with required
/// fields as plain values and optional (`?`) fields as `Option<T>`. Field
/// types map to `String` (plus `timestamp`, documented as an RFC 3339
/// string), `bool`, `i64`, `f64`, `Vec<T>`, or nested structs; untyped
/// lists fall back to `Vec<Value>`. Each struct gets a [`FromValue`]
/// implementation reading through [`TableReader`] (first error via
/// `finish`, all errors via `finish_all`), with `allow_unknown()` wherever
/// the schema sets it.
///
/// String enums (`@enum` / `one_of`) stay `String`: validation already
/// enforces the alternatives. Imports leave no trace in the output because
/// they are resolved before generation.
///
/// The only dependencies of the generated file are the standard library
/// and this crate (`use dotorchard::{...};`), so it compiles standalone
/// with `rustc --extern dotorchard=<rlib>` or as a module of any crate
/// that depends on `dotorchard`.
///
/// ```
/// use dotorchard::{generate_rust, parse_schema, CodegenOptions, SourceMap};
///
/// let mut map = SourceMap::new();
/// let schema = parse_schema(
///     &mut map,
///     "app.schema.orchard",
///     "title: string;\ncount: int?;\n".to_string(),
/// )
/// .unwrap();
/// let src = generate_rust(&schema, &CodegenOptions::new("app"));
/// assert!(src.contains("pub struct App"));
/// assert!(src.contains("pub title: String"));
/// assert!(src.contains("pub count: Option<i64>"));
/// assert!(src.contains("impl FromValue for App"));
/// ```
pub fn generate_rust(schema: &Schema, opts: &CodegenOptions) -> String {
    let root = to_pascal(if opts.root_name.is_empty() {
        "generated_root"
    } else {
        &opts.root_name
    });
    let mut body = String::new();
    emit_table(&mut body, schema.fields(), &root, schema.allow_unknown());

    let mut out = String::new();
    out.push_str("// Generated by dotorchard gen. Do not edit.\n");
    match &opts.module_name {
        None => {
            out.push_str("use dotorchard::{Diagnostic, FromValue, TableReader, Value};\n\n");
            out.push_str(&body);
        }
        Some(module) => {
            let name = to_snake(module);
            out.push_str(&format!("pub mod {name} {{\n"));
            out.push_str("use dotorchard::{Diagnostic, FromValue, TableReader, Value};\n\n");
            out.push_str(&body);
            out.push_str(&format!("}} // mod {name}\n"));
        }
    }
    out
}

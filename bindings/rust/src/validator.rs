//! Schema application: [`apply_defaults`] and [`validate`].
//!
//! These are the two lower-level steps behind [`load`](crate::load).
//! First [`apply_defaults`] inserts schema `default` values for missing
//! fields (recursively through tables and lists of tables); then
//! [`validate`] checks the resulting document and returns every violation
//! found.
//!
//! ```
//! use dotorchard::{SourceMap, parse_schema, parse_string, apply_defaults, validate, has_errors};
//!
//! let mut map = SourceMap::new();
//! let schema =
//!     parse_schema(&mut map, "s.schema.orchard", "a: int? { default = 1; }\n".to_string()).unwrap();
//! let mut doc = parse_string(&mut map, "d.orchard", "@no-schema\n".to_string()).unwrap().root;
//! apply_defaults(&mut doc, &schema);
//! assert!(!has_errors(&validate(&doc, &schema)));
//! assert_eq!(doc.get("a").unwrap().as_int(), Some(1));
//! ```

use crate::schema::find_field;
use crate::{make_error_msg, DiagCode, Diagnostic, FieldSchema, Schema, SchemaType, Table, Value};

fn path_join(prefix: &str, name: &str) -> String {
    if prefix.is_empty() {
        name.to_string()
    } else {
        format!("{prefix}.{name}")
    }
}

fn display_path(path: &str) -> String {
    if path.is_empty() {
        "document".to_string()
    } else {
        format!("'{path}'")
    }
}

fn has_duplicates(items: &[Value]) -> bool {
    for i in 0..items.len() {
        for j in (i + 1)..items.len() {
            if items[i] == items[j] {
                return true;
            }
        }
    }
    false
}

fn validate_number_range(v: &Value, field: &FieldSchema, path: &str, out: &mut Vec<Diagnostic>) {
    match v {
        Value::Int(n, span) => {
            if let Some(min) = field.min.as_ref() {
                match min {
                    Value::Int(m, _) if *n < *m => out.push(make_error_msg(
                        DiagCode::OutOfRange,
                        *span,
                        format!("{} is below minimum {m}", display_path(path)),
                    )),
                    Value::Float(m, _) if (*n as f64) < *m => out.push(make_error_msg(
                        DiagCode::OutOfRange,
                        *span,
                        format!("{} is below minimum {m}", display_path(path)),
                    )),
                    _ => {}
                }
            }
            if let Some(max) = field.max.as_ref() {
                match max {
                    Value::Int(m, _) if *n > *m => out.push(make_error_msg(
                        DiagCode::OutOfRange,
                        *span,
                        format!("{} is above maximum {m}", display_path(path)),
                    )),
                    Value::Float(m, _) if (*n as f64) > *m => out.push(make_error_msg(
                        DiagCode::OutOfRange,
                        *span,
                        format!("{} is above maximum {m}", display_path(path)),
                    )),
                    _ => {}
                }
            }
        }
        Value::Float(n, span) => {
            let mut has_min = false;
            let mut has_max = false;
            let mut min = 0.0f64;
            let mut max = 0.0f64;
            if let Some(m) = field.min.as_ref() {
                if let Some(i) = m.as_int() {
                    min = i as f64;
                    has_min = true;
                } else if let Some(f) = m.as_float() {
                    min = f;
                    has_min = true;
                }
            }
            if let Some(m) = field.max.as_ref() {
                if let Some(i) = m.as_int() {
                    max = i as f64;
                    has_max = true;
                } else if let Some(f) = m.as_float() {
                    max = f;
                    has_max = true;
                }
            }
            if has_min && *n < min {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    *span,
                    format!("{} is below minimum {min}", display_path(path)),
                ));
            }
            if has_max && *n > max {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    *span,
                    format!("{} is above maximum {max}", display_path(path)),
                ));
            }
        }
        _ => {}
    }
}

fn add_type_mismatch(out: &mut Vec<Diagnostic>, v: &Value, expected: SchemaType, path: &str) {
    out.push(make_error_msg(
        DiagCode::TypeMismatch,
        v.span(),
        format!(
            "{}: expected {}, found {}",
            display_path(path),
            crate::schema_type_name(expected),
            crate::type_name(v.kind())
        ),
    ));
}

fn validate_fields(
    tbl: &Table,
    fields: &[FieldSchema],
    allow_unknown: bool,
    table_span: crate::SourceSpan,
    prefix: &str,
    out: &mut Vec<Diagnostic>,
) {
    for field in fields {
        let path = path_join(prefix, &field.name);
        let Some(found) = tbl.get(&field.name) else {
            if field.required && field.default_value.is_none() {
                out.push(make_error_msg(
                    DiagCode::MissingKey,
                    table_span,
                    format!("missing required key '{path}'"),
                ));
            }
            continue;
        };
        validate_value(found, field, &path, out);
    }
    if !allow_unknown {
        for entry in tbl.iter() {
            if find_field(fields, &entry.key).is_some() {
                continue;
            }
            let span = if entry.key_span.has_file() {
                entry.key_span
            } else {
                table_span
            };
            let path = path_join(prefix, &entry.key);
            out.push(make_error_msg(
                DiagCode::UnknownKey,
                span,
                format!("unknown key '{path}'"),
            ));
        }
    }
}

fn validate_scalar(v: &Value, field: &FieldSchema, path: &str, out: &mut Vec<Diagnostic>) {
    if !field.one_of.is_empty() && !field.one_of.iter().any(|a| a == v) {
        out.push(make_error_msg(
            DiagCode::NotOneOf,
            v.span(),
            format!("{} is not one of the allowed values", display_path(path)),
        ));
    }
    if field.ty == SchemaType::Number {
        validate_number_range(v, field, path, out);
        return;
    }
    if field.ty == SchemaType::Str {
        let length = v.as_string().unwrap().len() as i64;
        if let Some(min) = field.min_length {
            if length < min {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!(
                        "{} is shorter than minimum length {min}",
                        display_path(path)
                    ),
                ));
            }
        }
        if let Some(max) = field.max_length {
            if length > max {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} is longer than maximum length {max}", display_path(path)),
                ));
            }
        }
    }
    if field.ty == SchemaType::Timestamp {
        let length = v.as_string().unwrap().len() as i64;
        if let Some(min) = field.min_length {
            if length < min {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!(
                        "{} is shorter than minimum length {min}",
                        display_path(path)
                    ),
                ));
            }
        }
        if let Some(max) = field.max_length {
            if length > max {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} is longer than maximum length {max}", display_path(path)),
                ));
            }
        }
        if !crate::timestamp::is_valid_timestamp(v.as_string().unwrap()) {
            out.push(make_error_msg(
                DiagCode::InvalidTimestamp,
                v.span(),
                format!("{} is not a valid RFC 3339 timestamp", display_path(path)),
            ));
        }
    }
    if field.ty == SchemaType::Integer {
        let number = v.as_int().unwrap();
        if let Some(min) = field.min.as_ref().and_then(|m| m.as_int()) {
            if number < min {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} is below minimum {min}", display_path(path)),
                ));
            }
        }
        if let Some(max) = field.max.as_ref().and_then(|m| m.as_int()) {
            if number > max {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} is above maximum {max}", display_path(path)),
                ));
            }
        }
    }
    if field.ty == SchemaType::Floating {
        let number = v.as_float().unwrap();
        let bound_of =
            |m: &Value| -> Option<f64> { m.as_float().or_else(|| m.as_int().map(|i| i as f64)) };
        if let Some(min) = field.min.as_ref().and_then(bound_of) {
            if number < min {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} is below minimum {min}", display_path(path)),
                ));
            }
        }
        if let Some(max) = field.max.as_ref().and_then(bound_of) {
            if number > max {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} is above maximum {max}", display_path(path)),
                ));
            }
        }
    }
}

fn validate_value(v: &Value, field: &FieldSchema, path: &str, out: &mut Vec<Diagnostic>) {
    if !crate::matches_type(field.ty, v.kind()) {
        add_type_mismatch(out, v, field.ty, path);
        return;
    }
    if field.ty == SchemaType::List {
        let items = v.as_list().unwrap();
        let count = items.len() as i64;
        if let Some(min) = field.min_items {
            if count < min {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} has fewer than minimum items {min}", display_path(path)),
                ));
            }
        }
        if let Some(max) = field.max_items {
            if count > max {
                out.push(make_error_msg(
                    DiagCode::OutOfRange,
                    v.span(),
                    format!("{} has more than maximum items {max}", display_path(path)),
                ));
            }
        }
        if field.unique && has_duplicates(items) {
            out.push(make_error_msg(
                DiagCode::DuplicateItem,
                v.span(),
                format!("{} contains duplicate items", display_path(path)),
            ));
        }
        if let Some(el) = field.element_type {
            for (i, item) in items.iter().enumerate() {
                let item_path = format!("{path}[{i}]");
                if !crate::matches_type(el, item.kind()) {
                    add_type_mismatch(out, item, el, &item_path);
                    continue;
                }
                if el == SchemaType::Timestamp {
                    if let Some(text) = item.as_string() {
                        if !crate::timestamp::is_valid_timestamp(text) {
                            out.push(make_error_msg(
                                DiagCode::InvalidTimestamp,
                                item.span(),
                                format!(
                                    "{} is not a valid RFC 3339 timestamp",
                                    display_path(&item_path)
                                ),
                            ));
                        }
                    }
                }
                if el == SchemaType::Table {
                    validate_fields(
                        item.as_table().unwrap(),
                        &field.fields,
                        field.allow_unknown,
                        item.span(),
                        &item_path,
                        out,
                    );
                }
            }
        }
        return;
    }
    if field.ty == SchemaType::Table {
        validate_fields(
            v.as_table().unwrap(),
            &field.fields,
            field.allow_unknown,
            v.span(),
            path,
            out,
        );
        return;
    }
    validate_scalar(v, field, path, out);
}

/// Inserts schema defaults for missing fields, recursively.
///
/// Walks `doc` alongside `s`: whenever a field with a `default_value` is
/// absent, the default is inserted. Recursion descends into present tables
/// and into each item of lists whose element type is `table` with nested
/// fields. Existing values are never overwritten, and unknown keys are
/// left untouched.
pub fn apply_defaults(doc: &mut Value, s: &Schema) {
    if let Some(tbl) = doc.as_table_mut() {
        apply_fields(tbl, s.fields());
    }
}

fn apply_nested(v: &mut Value, field: &FieldSchema) {
    if field.ty == SchemaType::Table {
        if let Some(tbl) = v.as_table_mut() {
            apply_fields(tbl, &field.fields);
        }
        return;
    }
    if field.ty == SchemaType::List && field.element_type == Some(SchemaType::Table) {
        if let Some(items) = v.as_list_mut() {
            for item in items.iter_mut() {
                if let Some(tbl) = item.as_table_mut() {
                    apply_fields(tbl, &field.fields);
                }
            }
        }
    }
}

fn apply_fields(tbl: &mut Table, fields: &[FieldSchema]) {
    for field in fields {
        if let Some(existing) = tbl.find_mut(&field.name) {
            apply_nested(&mut existing.val, field);
            continue;
        }
        if field.default_value.is_none() {
            continue;
        }
        let default = field.default_value.clone().unwrap();
        let (idx, inserted) = tbl.insert(crate::Entry {
            key: field.name.clone(),
            val: default,
            key_span: field.span,
        });
        if inserted {
            let val = &mut tbl.iter_mut().nth(idx).unwrap().val;
            apply_nested(val, field);
        }
    }
}

/// Validates a document against a schema, returning all violations.
///
/// Checks types (`type_mismatch`), required keys (`missing_key`), unknown
/// keys (`unknown_key` unless `allow_unknown`), ranges, lengths, sizes,
/// uniqueness, `one_of`, and nested tables/lists-of-tables.
///
/// ```
/// use dotorchard::{SourceMap, parse_schema, parse_string, validate};
///
/// let mut map = SourceMap::new();
/// let schema = parse_schema(&mut map, "s.schema.orchard", "a: int;\n".to_string()).unwrap();
/// let doc = parse_string(&mut map, "d.orchard", "@no-schema\na = 1;\n".to_string()).unwrap().root;
/// assert!(validate(&doc, &schema).is_empty());
/// ```
pub fn validate(doc: &Value, s: &Schema) -> Vec<Diagnostic> {
    let mut out = Vec::new();
    match doc.as_table() {
        Some(tbl) => validate_fields(tbl, s.fields(), s.allow_unknown(), doc.span(), "", &mut out),
        None => add_type_mismatch(&mut out, doc, SchemaType::Table, ""),
    }
    out
}

//! The data model: [`Value`], [`Table`], [`Entry`], and [`ValueType`].
//!
//! Parsing produces a [`Value`] tree; validation reads from one; the writer
//! consumes one. Tables preserve insertion order for serialization, while
//! [`Contents`](crate::Contents) provides a sorted view for traversal.
//!
//! ```
//! use dotorchard::{Table, Value};
//!
//! let mut t = Table::new();
//! t.set("name".to_string(), Value::string("cherry"));
//! t.set("opt_level".to_string(), Value::int(2));
//! let v = Value::table(t);
//! assert_eq!(v.get("name").unwrap().as_string(), Some(&"cherry".to_string()));
//! ```

use crate::{SourceSpan, NO_SPAN};

/// Ordered list of values; the payload of a list [`Value`].
pub type ValueList = Vec<Value>;

/// The dynamic type of a [`Value`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ValueType {
    /// `true` / `false`.
    Boolean,
    /// 64-bit signed integer.
    Integer,
    /// 64-bit floating point.
    Floating,
    /// UTF-8 string.
    String,
    /// Ordered list of values.
    List,
    /// Ordered map of string keys to values.
    Table,
}

/// Printable name of a type (`"boolean"`, `"integer"`, `"float"`, ...).
pub fn type_name(ty: ValueType) -> &'static str {
    match ty {
        ValueType::Boolean => "boolean",
        ValueType::Integer => "integer",
        ValueType::Floating => "float",
        ValueType::String => "string",
        ValueType::List => "list",
        ValueType::Table => "table",
    }
}

/// One named member of a [`Table`]: key, value, and key location.
///
/// The parser records `key_span` for precise "duplicate key" diagnostics.
#[derive(Debug, Clone)]
pub struct Entry {
    /// Member name.
    pub key: String,
    /// Member value.
    pub val: Value,
    /// Location of the key in source, or [`NO_SPAN`] when synthesized.
    pub key_span: SourceSpan,
}

impl PartialEq for Entry {
    /// Equality of entries: same key and equal values (spans ignored).
    fn eq(&self, other: &Self) -> bool {
        self.key == other.key && self.val == other.val
    }
}

/// Insertion-ordered string-to-value map; the document/table payload.
///
/// `insert` fails on duplicates (the parser reports `duplicate_key`);
/// [`Table::set`] inserts or overwrites.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Table {
    entries: Vec<Entry>,
}

impl Table {
    /// Creates an empty table.
    pub fn new() -> Self {
        Self {
            entries: Vec::new(),
        }
    }

    /// Inserts an entry, preserving order; fails on duplicate keys.
    ///
    /// Returns the index of the entry and whether it was newly inserted.
    pub fn insert(&mut self, entry: Entry) -> (usize, bool) {
        if let Some(i) = self.entries.iter().position(|e| e.key == entry.key) {
            return (i, false);
        }
        self.entries.push(entry);
        (self.entries.len() - 1, true)
    }

    /// Inserts or overwrites `key`, returning `&mut self` for chaining.
    pub fn set(&mut self, key: String, val: Value) -> &mut Self {
        self.set_with_span(key, val, NO_SPAN);
        self
    }

    /// Inserts or overwrites `key` with an explicit key span.
    pub fn set_with_span(&mut self, key: String, val: Value, key_span: SourceSpan) -> &mut Self {
        if let Some(e) = self.entries.iter_mut().find(|e| e.key == key) {
            e.val = val;
            e.key_span = key_span;
        } else {
            self.entries.push(Entry { key, val, key_span });
        }
        self
    }

    /// Finds the entry for `key`, or `None` when absent.
    pub fn find(&self, key: &str) -> Option<&Entry> {
        self.entries.iter().find(|e| e.key == key)
    }

    /// Finds the entry for `key` mutably, or `None` when absent.
    pub fn find_mut(&mut self, key: &str) -> Option<&mut Entry> {
        self.entries.iter_mut().find(|e| e.key == key)
    }

    /// Returns the value stored under `key`, or `None` when absent.
    pub fn get(&self, key: &str) -> Option<&Value> {
        self.find(key).map(|e| &e.val)
    }

    /// Returns the value stored under `key` mutably, or `None`.
    pub fn get_mut(&mut self, key: &str) -> Option<&mut Value> {
        self.find_mut(key).map(|e| &mut e.val)
    }

    /// True when `key` is present in the table.
    pub fn contains(&self, key: &str) -> bool {
        self.find(key).is_some()
    }

    /// Removes `key` from the table. Returns true when an entry was removed.
    pub fn erase(&mut self, key: &str) -> bool {
        if let Some(i) = self.entries.iter().position(|e| e.key == key) {
            self.entries.remove(i);
            true
        } else {
            false
        }
    }

    /// Number of entries.
    pub fn len(&self) -> usize {
        self.entries.len()
    }

    /// True when there are no entries.
    pub fn is_empty(&self) -> bool {
        self.entries.is_empty()
    }

    /// Iteration over entries in insertion order.
    pub fn iter(&self) -> std::slice::Iter<'_, Entry> {
        self.entries.iter()
    }

    /// Mutable iteration over entries in insertion order.
    pub fn iter_mut(&mut self) -> std::slice::IterMut<'_, Entry> {
        self.entries.iter_mut()
    }

    /// Removes all entries.
    pub fn clear(&mut self) {
        self.entries.clear();
    }
}

impl<'a> IntoIterator for &'a Table {
    type Item = &'a Entry;
    type IntoIter = std::slice::Iter<'a, Entry>;
    fn into_iter(self) -> Self::IntoIter {
        self.iter()
    }
}

impl<'a> IntoIterator for &'a mut Table {
    type Item = &'a mut Entry;
    type IntoIter = std::slice::IterMut<'a, Entry>;
    fn into_iter(self) -> Self::IntoIter {
        self.iter_mut()
    }
}

/// A dynamically typed Orchard value with its source location.
#[derive(Debug, Clone)]
pub enum Value {
    /// `true` / `false`.
    Bool(bool, SourceSpan),
    /// 64-bit signed integer.
    Int(i64, SourceSpan),
    /// 64-bit floating point.
    Float(f64, SourceSpan),
    /// UTF-8 string.
    Str(String, SourceSpan),
    /// Ordered list of values.
    List(ValueList, SourceSpan),
    /// Ordered map of string keys to values.
    Table(Table, SourceSpan),
}

impl PartialEq for Value {
    /// Deep equality of the payload (spans are ignored).
    fn eq(&self, other: &Self) -> bool {
        match (self, other) {
            (Value::Bool(a, _), Value::Bool(b, _)) => a == b,
            (Value::Int(a, _), Value::Int(b, _)) => a == b,
            (Value::Float(a, _), Value::Float(b, _)) => a == b,
            (Value::Str(a, _), Value::Str(b, _)) => a == b,
            (Value::List(a, _), Value::List(b, _)) => a == b,
            (Value::Table(a, _), Value::Table(b, _)) => a == b,
            _ => false,
        }
    }
}

impl Default for Value {
    /// Default value is an empty table.
    fn default() -> Self {
        Value::Table(Table::new(), NO_SPAN)
    }
}

impl Value {
    /// Empty table with no span.
    pub fn empty_table() -> Self {
        Value::Table(Table::new(), NO_SPAN)
    }

    /// Stores a boolean.
    pub fn bool(v: bool) -> Self {
        Value::Bool(v, NO_SPAN)
    }

    /// Stores a 64-bit integer.
    pub fn int(v: i64) -> Self {
        Value::Int(v, NO_SPAN)
    }

    /// Stores a float.
    pub fn float(v: f64) -> Self {
        Value::Float(v, NO_SPAN)
    }

    /// Stores a string.
    pub fn string(s: impl Into<String>) -> Self {
        Value::Str(s.into(), NO_SPAN)
    }

    /// Stores a list.
    pub fn list(items: ValueList) -> Self {
        Value::List(items, NO_SPAN)
    }

    /// Stores a table.
    pub fn table(t: Table) -> Self {
        Value::Table(t, NO_SPAN)
    }

    /// Returns a copy with `span` attached (builder-style chaining).
    pub fn with_span(mut self, span: SourceSpan) -> Self {
        self.set_span(span);
        self
    }

    /// Overwrites the stored source location.
    pub fn set_span(&mut self, span: SourceSpan) {
        match self {
            Value::Bool(_, s)
            | Value::Int(_, s)
            | Value::Float(_, s)
            | Value::Str(_, s)
            | Value::List(_, s)
            | Value::Table(_, s) => *s = span,
        }
    }

    /// Returns the stored source location.
    pub fn span(&self) -> SourceSpan {
        match self {
            Value::Bool(_, s)
            | Value::Int(_, s)
            | Value::Float(_, s)
            | Value::Str(_, s)
            | Value::List(_, s)
            | Value::Table(_, s) => *s,
        }
    }

    /// Returns the dynamic type of the value.
    pub fn kind(&self) -> ValueType {
        match self {
            Value::Bool(..) => ValueType::Boolean,
            Value::Int(..) => ValueType::Integer,
            Value::Float(..) => ValueType::Floating,
            Value::Str(..) => ValueType::String,
            Value::List(..) => ValueType::List,
            Value::Table(..) => ValueType::Table,
        }
    }

    /// Returns the bool payload, or `None`.
    pub fn as_bool(&self) -> Option<bool> {
        match self {
            Value::Bool(b, _) => Some(*b),
            _ => None,
        }
    }

    /// Returns the integer payload, or `None`.
    pub fn as_int(&self) -> Option<i64> {
        match self {
            Value::Int(i, _) => Some(*i),
            _ => None,
        }
    }

    /// Returns the float payload, or `None`.
    pub fn as_float(&self) -> Option<f64> {
        match self {
            Value::Float(f, _) => Some(*f),
            _ => None,
        }
    }

    /// Returns the string payload, or `None`.
    pub fn as_string(&self) -> Option<&String> {
        match self {
            Value::Str(s, _) => Some(s),
            _ => None,
        }
    }

    /// Returns the string payload mutably, or `None`.
    pub fn as_string_mut(&mut self) -> Option<&mut String> {
        match self {
            Value::Str(s, _) => Some(s),
            _ => None,
        }
    }

    /// Returns the list payload, or `None`.
    pub fn as_list(&self) -> Option<&ValueList> {
        match self {
            Value::List(l, _) => Some(l),
            _ => None,
        }
    }

    /// Returns the list payload mutably, or `None`.
    pub fn as_list_mut(&mut self) -> Option<&mut ValueList> {
        match self {
            Value::List(l, _) => Some(l),
            _ => None,
        }
    }

    /// Returns the table payload, or `None`.
    pub fn as_table(&self) -> Option<&Table> {
        match self {
            Value::Table(t, _) => Some(t),
            _ => None,
        }
    }

    /// Returns the table payload mutably, or `None`.
    pub fn as_table_mut(&mut self) -> Option<&mut Table> {
        match self {
            Value::Table(t, _) => Some(t),
            _ => None,
        }
    }

    /// Returns the value stored under `key` when this is a table.
    pub fn get(&self, key: &str) -> Option<&Value> {
        self.as_table()?.get(key)
    }

    /// Returns the value stored under `key` mutably when this is a table.
    pub fn get_mut(&mut self, key: &str) -> Option<&mut Value> {
        self.as_table_mut()?.get_mut(key)
    }
}

impl From<bool> for Value {
    fn from(v: bool) -> Self {
        Value::bool(v)
    }
}

impl From<i64> for Value {
    fn from(v: i64) -> Self {
        Value::int(v)
    }
}

impl From<i32> for Value {
    fn from(v: i32) -> Self {
        Value::int(v as i64)
    }
}

impl From<f64> for Value {
    fn from(v: f64) -> Self {
        Value::float(v)
    }
}

impl From<String> for Value {
    fn from(v: String) -> Self {
        Value::string(v)
    }
}

impl From<&str> for Value {
    fn from(v: &str) -> Self {
        Value::string(v)
    }
}

impl From<Table> for Value {
    fn from(t: Table) -> Self {
        Value::table(t)
    }
}

impl From<ValueList> for Value {
    fn from(l: ValueList) -> Self {
        Value::list(l)
    }
}

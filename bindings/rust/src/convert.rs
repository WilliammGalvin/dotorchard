//! Typed conversion between [`Value`] and Rust types, plus typed loading.
//!
//! The central entry points are [`FromValue::from_value`] (first error
//! only) and [`FromValue::from_value_all`] (all errors aggregated into a
//! `Vec<Diagnostic>`). Built-in implementations cover [`Value`], `bool`,
//! [`String`], bounded integers, floating point (ints promote),
//! `Vec<T>`, `Option<T>`, and `BTreeMap<String, T>`.
//!
//! Custom structs add an implementation usually written with
//! [`TableReader`]:
//!
//! ```
//! use dotorchard::{Diagnostic, FromValue, TableReader, Value};
//!
//! #[derive(Debug, Default)]
//! struct Target {
//!     cpu: String,
//!     flags: Vec<String>,
//! }
//!
//! impl FromValue for Target {
//!     fn from_value(v: &Value) -> Result<Self, Diagnostic> {
//!         let mut reader = TableReader::new(v);
//!         let mut out = Self::default();
//!         reader.required("cpu", &mut out.cpu);
//!         reader.optional("flags", &mut out.flags);
//!         reader.finish(out)
//!     }
//! }
//!
//! let v = Value::table({
//!     let mut t = dotorchard::Table::new();
//!     t.set("cpu".to_string(), Value::string("x1"));
//!     t
//! });
//! let cfg = Target::from_value(&v).unwrap();
//! assert_eq!(cfg.cpu, "x1");
//! ```
//!
//! Use [`TableReader::finish_all`] / [`FromValue::from_value_all`] to
//! collect every error instead of stopping at the first. [`ToValue`] /
//! [`TableBuilder`] convert back from Rust types to [`Value`] for writing.
//!
//! [`load_model`] and its siblings verify and convert in one step; see
//! [`LoadedModel`].

use crate::{
    load, load_string, load_string_with_resolver, load_with_resolver, make_error_msg,
    CustomResolver, DiagCode, Diagnostic, LoadedDocument, SchemaDirective, SourceMap, SourceSpan,
    Table, Value, ValueType,
};
use std::collections::BTreeMap;
use std::path::Path;

/// Builds a `type_mismatch` error for `got` ("expected X, found Y").
///
/// ```
/// use dotorchard::{mismatch_error, Value, ValueType};
///
/// let v = Value::int(1);
/// let err = mismatch_error(ValueType::String, &v);
/// assert_eq!(err.code, dotorchard::DiagCode::TypeMismatch);
/// assert_eq!(err.message, "expected string, found integer");
/// ```
pub fn mismatch_error(expected: ValueType, got: &Value) -> Diagnostic {
    make_error_msg(
        DiagCode::TypeMismatch,
        got.span(),
        format!(
            "expected {}, found {}",
            crate::type_name(expected),
            crate::type_name(got.kind())
        ),
    )
}

/// Converts a [`Value`] into `Self`.
///
/// The single-error method [`from_value`](FromValue::from_value) stops at
/// the first problem; the aggregating [`from_value_all`](FromValue::from_value_all)
/// collects every error. The default `from_value_all` wraps the one error
/// from `from_value`; container implementations (`Vec<T>`,
/// `BTreeMap<String, T>`) and [`TableReader`]-based models override it to
/// aggregate.
///
/// This mirrors the C++ `from_value<T>(v)` / `from_value_all<T>(v)` free
/// functions (plus the `tag<T>` overloads); Rust generics express the same
/// dispatch through this trait instead of argument-dependent lookup.
///
/// ```
/// use dotorchard::{FromValue, Value};
///
/// assert_eq!(i32::from_value(&Value::int(7)).unwrap(), 7);
/// assert!(bool::from_value(&Value::int(7)).is_err());
/// ```
pub trait FromValue: Sized {
    /// Converts `v` to `Self`, stopping at the first error.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(String::from_value(&Value::string("hi")).unwrap(), "hi");
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic>;

    /// Converts `v` to `Self`, aggregating all errors.
    ///
    /// The default implementation wraps the single [`from_value`](FromValue::from_value)
    /// error in a one-element vector.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// let errs = i8::from_value_all(&Value::string("x")).unwrap_err();
    /// assert_eq!(errs.len(), 1);
    /// ```
    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        Self::from_value(v).map_err(|e| vec![e])
    }
}

/// Converts `Self` into a [`Value`] for writing.
///
/// This mirrors the C++ `to_value()` overload set. Integers widen to the
/// 64-bit document integer and floats to `f64`, exactly as the document
/// model stores them.
///
/// ```
/// use dotorchard::{ToValue, Value};
///
/// assert_eq!(42i32.to_value(), Value::int(42));
/// assert_eq!("hi".to_value(), Value::string("hi"));
/// ```
pub trait ToValue {
    /// Converts `self` into a [`Value`].
    ///
    /// ```
    /// use dotorchard::ToValue;
    ///
    /// assert_eq!(true.to_value().as_bool(), Some(true));
    /// ```
    fn to_value(self) -> Value;
}

impl FromValue for Value {
    /// Identity conversion: returns a copy of `v`, span included.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// let v = Value::int(1);
    /// assert_eq!(Value::from_value(&v).unwrap(), v);
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        Ok(v.clone())
    }

    /// Identity conversion, aggregating (a single error at most).
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// let v = Value::bool(true);
    /// assert_eq!(Value::from_value_all(&v).unwrap(), v);
    /// ```
    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        Ok(v.clone())
    }
}

impl FromValue for bool {
    /// Converts a boolean value; anything else is a `type_mismatch`.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(bool::from_value(&Value::bool(true)).unwrap(), true);
    /// assert!(bool::from_value(&Value::int(1)).is_err());
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        match v {
            Value::Bool(b, _) => Ok(*b),
            _ => Err(mismatch_error(ValueType::Boolean, v)),
        }
    }
}

impl FromValue for String {
    /// Converts a string value; anything else is a `type_mismatch`.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(String::from_value(&Value::string("hi")).unwrap(), "hi");
    /// assert!(String::from_value(&Value::int(1)).is_err());
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        match v {
            Value::Str(s, _) => Ok(s.clone()),
            _ => Err(mismatch_error(ValueType::String, v)),
        }
    }
}

macro_rules! impl_from_value_int {
    ($($t:ty),*) => {$(
        impl FromValue for $t {
            /// Converts an integer value with range checking.
            ///
            /// The source must be an integer (`float` never converts to
            /// int). When the stored `i64` does not fit, fails with
            /// `out_of_range` naming the destination range.
            fn from_value(v: &Value) -> Result<Self, Diagnostic> {
                match v {
                    Value::Int(n, span) => {
                        let n128 = *n as i128;
                        if n128 < <$t>::MIN as i128 || n128 > <$t>::MAX as i128 {
                            return Err(make_error_msg(
                                DiagCode::OutOfRange,
                                *span,
                                format!(
                                    "integer {n} is outside {}..{}",
                                    <$t>::MIN,
                                    <$t>::MAX
                                ),
                            ));
                        }
                        Ok(*n as $t)
                    }
                    _ => Err(mismatch_error(ValueType::Integer, v)),
                }
            }
        }
    )*};
}

// All signed widths plus the unsigned widths that always fit in the
// document `i64`. There is deliberately no implementation for
// `u64`/`u128`/`usize`: those may exceed `i64`, so callers cast
// explicitly — mirroring the C++ `static_assert` on `to_value()`.
impl_from_value_int!(i8, i16, i32, i64, i128, isize, u8, u16, u32);

impl FromValue for f32 {
    /// Converts a float value; integers promote with `as`.
    ///
    /// Anything else (including `bool`) is a `type_mismatch` for `float`.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(f32::from_value(&Value::int(2)).unwrap(), 2.0);
    /// assert!(f32::from_value(&Value::bool(true)).is_err());
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        match v {
            Value::Float(f, _) => Ok(*f as f32),
            Value::Int(n, _) => Ok(*n as f32),
            _ => Err(mismatch_error(ValueType::Floating, v)),
        }
    }
}

impl FromValue for f64 {
    /// Converts a float value; integers promote with `as`.
    ///
    /// Anything else (including `bool`) is a `type_mismatch` for `float`.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(f64::from_value(&Value::float(1.5)).unwrap(), 1.5);
    /// assert_eq!(f64::from_value(&Value::int(2)).unwrap(), 2.0);
    /// assert!(f64::from_value(&Value::bool(true)).is_err());
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        match v {
            Value::Float(f, _) => Ok(*f),
            Value::Int(n, _) => Ok(*n as f64),
            _ => Err(mismatch_error(ValueType::Floating, v)),
        }
    }
}

impl<T: FromValue> FromValue for Vec<T> {
    /// Converts a list element-wise, stopping at the first bad item.
    ///
    /// A non-list is a `type_mismatch` for `list`.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// let v = Value::list(vec![Value::int(1), Value::int(2)]);
    /// assert_eq!(Vec::<i64>::from_value(&v).unwrap(), vec![1, 2]);
    /// assert!(Vec::<i64>::from_value(&Value::int(1)).is_err());
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        match v {
            Value::List(items, _) => {
                let mut out = Vec::with_capacity(items.len());
                for item in items {
                    out.push(T::from_value(item)?);
                }
                Ok(out)
            }
            _ => Err(mismatch_error(ValueType::List, v)),
        }
    }

    /// Converts a list element-wise, aggregating every element error.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// let v = Value::list(vec![Value::string("a"), Value::string("b")]);
    /// let errs = Vec::<i64>::from_value_all(&v).unwrap_err();
    /// assert_eq!(errs.len(), 2);
    /// ```
    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        match v {
            Value::List(items, _) => {
                let mut out = Vec::with_capacity(items.len());
                let mut errors = Vec::new();
                for item in items {
                    match T::from_value_all(item) {
                        Ok(x) => out.push(x),
                        Err(mut e) => errors.append(&mut e),
                    }
                }
                if errors.is_empty() {
                    Ok(out)
                } else {
                    Err(errors)
                }
            }
            _ => Err(vec![mismatch_error(ValueType::List, v)]),
        }
    }
}

impl<T: FromValue> FromValue for Option<T> {
    /// Converts the value itself into `Some`; mirrors the C++ helper used
    /// for `table_reader::optional(key, T&)` semantics.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(Option::<i64>::from_value(&Value::int(1)).unwrap(), Some(1));
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        Ok(Some(T::from_value(v)?))
    }

    /// Aggregating form of [`from_value`](FromValue::from_value).
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    ///
    /// assert_eq!(
    ///     Option::<i64>::from_value_all(&Value::int(1)).unwrap(),
    ///     Some(1)
    /// );
    /// ```
    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        T::from_value_all(v).map(Some)
    }
}

impl<T: FromValue> FromValue for BTreeMap<String, T> {
    /// Converts a table into a map, stopping at the first bad member.
    ///
    /// Keys are preserved verbatim; iteration order is sorted by key,
    /// mirroring `std::map`.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    /// use std::collections::BTreeMap;
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("b".to_string(), Value::int(2));
    /// let m = BTreeMap::<String, i64>::from_value(&Value::table(t)).unwrap();
    /// assert_eq!(m["b"], 2);
    /// ```
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        match v {
            Value::Table(t, _) => {
                let mut out = BTreeMap::new();
                for entry in t.iter() {
                    out.insert(entry.key.clone(), T::from_value(&entry.val)?);
                }
                Ok(out)
            }
            _ => Err(mismatch_error(ValueType::Table, v)),
        }
    }

    /// Converts a table into a map, aggregating every member error.
    ///
    /// ```
    /// use dotorchard::{FromValue, Value};
    /// use std::collections::BTreeMap;
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("a".to_string(), Value::string("x"));
    /// t.set("b".to_string(), Value::string("y"));
    /// let v = Value::table(t);
    /// let errs = BTreeMap::<String, i64>::from_value_all(&v).unwrap_err();
    /// assert_eq!(errs.len(), 2);
    /// ```
    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        match v {
            Value::Table(t, _) => {
                let mut out = BTreeMap::new();
                let mut errors = Vec::new();
                for entry in t.iter() {
                    match T::from_value_all(&entry.val) {
                        Ok(x) => {
                            out.insert(entry.key.clone(), x);
                        }
                        Err(mut e) => errors.append(&mut e),
                    }
                }
                if errors.is_empty() {
                    Ok(out)
                } else {
                    Err(errors)
                }
            }
            _ => Err(vec![mismatch_error(ValueType::Table, v)]),
        }
    }
}

impl ToValue for bool {
    /// Stores a bool as a boolean [`Value`].
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// assert_eq!(true.to_value(), Value::bool(true));
    /// ```
    fn to_value(self) -> Value {
        Value::bool(self)
    }
}

macro_rules! impl_to_value_int {
    ($($t:ty),*) => {$(
        impl ToValue for $t {
            /// Stores an integer as an integer [`Value`] (64-bit).
            fn to_value(self) -> Value {
                Value::int(self as i64)
            }
        }
    )*};
}

// Mirrors `FromValue`: no `u64`/`u128`/`usize`, which may not fit in `i64`
// (the C++ `to_value` rejects 64-bit unsigned with `static_assert`).
impl_to_value_int!(i8, i16, i32, i64, i128, isize, u8, u16, u32);

macro_rules! impl_to_value_float {
    ($($t:ty),*) => {$(
        impl ToValue for $t {
            /// Stores a float as a floating [`Value`] (`f64`).
            fn to_value(self) -> Value {
                Value::float(self as f64)
            }
        }
    )*};
}

impl_to_value_float!(f32, f64);

impl ToValue for String {
    /// Copies a string into a string [`Value`].
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// assert_eq!("hi".to_string().to_value(), Value::string("hi"));
    /// ```
    fn to_value(self) -> Value {
        Value::string(self)
    }
}

impl ToValue for &str {
    /// Copies a string slice into a string [`Value`].
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// let s: &str = "hi";
    /// assert_eq!(s.to_value(), Value::string("hi"));
    /// ```
    fn to_value(self) -> Value {
        Value::string(self)
    }
}

impl ToValue for &String {
    /// Copies a borrowed string into a string [`Value`].
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// let s = "hi".to_string();
    /// assert_eq!((&s).to_value(), Value::string("hi"));
    /// ```
    fn to_value(self) -> Value {
        Value::string(self.clone())
    }
}

impl<T: ToValue> ToValue for Vec<T> {
    /// Converts each item and stores the results as a list [`Value`].
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// assert_eq!(vec![1i64, 2].to_value(), Value::list(vec![Value::int(1), Value::int(2)]));
    /// ```
    fn to_value(self) -> Value {
        Value::list(self.into_iter().map(ToValue::to_value).collect())
    }
}

impl<T: ToValue> ToValue for BTreeMap<String, T> {
    /// Converts each mapped value into a table [`Value`].
    ///
    /// Insertion order follows the (sorted) map order, mirroring C++.
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    /// use std::collections::BTreeMap;
    ///
    /// let mut m = BTreeMap::new();
    /// m.insert("a".to_string(), 1i64);
    /// let v = m.to_value();
    /// assert_eq!(v.get("a").unwrap().as_int(), Some(1));
    /// ```
    fn to_value(self) -> Value {
        let mut table = Table::new();
        for (k, v) in self {
            table.set(k, v.to_value());
        }
        Value::table(table)
    }
}

impl ToValue for Table {
    /// Copies a table into a table [`Value`].
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("a".to_string(), Value::int(1));
    /// assert_eq!(t.to_value().get("a").unwrap().as_int(), Some(1));
    /// ```
    fn to_value(self) -> Value {
        Value::table(self)
    }
}

impl ToValue for Value {
    /// Identity conversion: returns `self` unchanged.
    ///
    /// ```
    /// use dotorchard::{ToValue, Value};
    ///
    /// let v = Value::int(1);
    /// assert_eq!(v.clone().to_value(), v);
    /// ```
    fn to_value(self) -> Value {
        self
    }
}

/// Helper for writing [`FromValue`] implementations for struct-like tables.
///
/// A reader is constructed from the table value, fields are pulled with
/// [`required`](TableReader::required) / [`optional`](TableReader::optional),
/// then [`finish`](TableReader::finish) (first error) or
/// [`finish_all`](TableReader::finish_all) (every error) produces the final
/// result. Unknown keys are rejected unless
/// [`allow_unknown`](TableReader::allow_unknown) was called — mirroring
/// schema validation.
///
/// ```
/// use dotorchard::{Diagnostic, FromValue, TableReader, Value};
///
/// #[derive(Default)]
/// struct Cfg {
///     name: String,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, Diagnostic> {
///         let mut reader = TableReader::new(v);
///         let mut out = Self::default();
///         reader.required("name", &mut out.name);
///         reader.finish(out)
///     }
/// }
/// ```
pub struct TableReader<'a> {
    span: SourceSpan,
    table: Option<&'a Table>,
    errors: Vec<Diagnostic>,
    seen: Vec<String>,
    allow_unknown: bool,
}

impl<'a> TableReader<'a> {
    /// Starts reading `v`, which should be a table.
    ///
    /// When `v` is not a table a `type_mismatch` error is recorded up front
    /// and every [`required`](TableReader::required) /
    /// [`optional`](TableReader::optional) becomes a no-op.
    ///
    /// ```
    /// use dotorchard::{TableReader, Value};
    ///
    /// let v = Value::table(dotorchard::Table::new());
    /// let mut reader = TableReader::new(&v);
    /// let mut name = String::new();
    /// reader.required("name", &mut name);
    /// assert!(reader.finish(name).is_err());
    /// ```
    pub fn new(v: &'a Value) -> Self {
        match v.as_table() {
            Some(t) => Self {
                span: v.span(),
                table: Some(t),
                errors: Vec::new(),
                seen: Vec::new(),
                allow_unknown: false,
            },
            None => Self {
                span: v.span(),
                table: None,
                errors: vec![mismatch_error(ValueType::Table, v)],
                seen: Vec::new(),
                allow_unknown: false,
            },
        }
    }

    /// Accepts undeclared keys instead of reporting `unknown_key`.
    ///
    /// Mirrors the schema `allow_unknown` flag for hand-written models.
    ///
    /// ```
    /// use dotorchard::{FromValue, TableReader, Value};
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("extra".to_string(), Value::int(1));
    /// let v = Value::table(t);
    /// let mut reader = TableReader::new(&v);
    /// reader.allow_unknown();
    /// assert!(reader.finish(()).is_ok());
    /// ```
    pub fn allow_unknown(&mut self) -> &mut Self {
        self.allow_unknown = true;
        self
    }

    /// Reads a key that must be present and convertible to `T`.
    ///
    /// Records `missing_key` when absent, or the conversion error when the
    /// stored value does not convert. `out` is left untouched on failure.
    ///
    /// ```
    /// use dotorchard::{TableReader, Value};
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("n".to_string(), Value::int(4));
    /// let v = Value::table(t);
    /// let mut reader = TableReader::new(&v);
    /// let mut n = 0i64;
    /// reader.required("n", &mut n);
    /// assert_eq!(reader.finish(n).unwrap(), 4);
    /// ```
    pub fn required<T: FromValue>(&mut self, key: &str, out: &mut T) -> &mut Self {
        self.seen.push(key.to_string());
        let Some(table) = self.table else {
            return self;
        };
        let Some(v) = table.get(key) else {
            self.errors.push(make_error_msg(
                DiagCode::MissingKey,
                self.span,
                format!("missing required key '{key}'"),
            ));
            return self;
        };
        match T::from_value(v) {
            Ok(x) => *out = x,
            Err(e) => self.errors.push(e),
        }
        self
    }

    /// Reads an optional key into a plain (non-optional) destination.
    ///
    /// When the key is absent nothing happens and `out` keeps its default;
    /// when present the value must convert to `T`. For `Option<T>`
    /// destinations use [`optional_opt`](TableReader::optional_opt).
    ///
    /// The split into two methods mirrors the two C++ `optional()`
    /// overloads (plain destination vs `std::optional<T>` destination),
    /// which Rust cannot overload by argument type.
    ///
    /// ```
    /// use dotorchard::{TableReader, Value};
    ///
    /// let v = Value::table(dotorchard::Table::new());
    /// let mut reader = TableReader::new(&v);
    /// let mut level = 2i64;
    /// reader.optional("level", &mut level);
    /// assert_eq!(level, 2);
    /// ```
    pub fn optional<T: FromValue>(&mut self, key: &str, out: &mut T) -> &mut Self {
        self.seen.push(key.to_string());
        let Some(table) = self.table else {
            return self;
        };
        let Some(v) = table.get(key) else {
            return self;
        };
        match T::from_value(v) {
            Ok(x) => *out = x,
            Err(e) => self.errors.push(e),
        }
        self
    }

    /// Reads an optional key into an `Option<T>` destination.
    ///
    /// An absent key resets `out` to [`None`]; a present key must convert
    /// to `T`. For plain destinations use
    /// [`optional`](TableReader::optional).
    ///
    /// ```
    /// use dotorchard::{TableReader, Value};
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("name".to_string(), Value::string("x"));
    /// let v = Value::table(t);
    /// let mut reader = TableReader::new(&v);
    /// let mut name: Option<String> = None;
    /// let mut missing: Option<String> = Some("old".to_string());
    /// reader.optional_opt("name", &mut name);
    /// reader.optional_opt("missing", &mut missing);
    /// assert_eq!(name.as_deref(), Some("x"));
    /// assert_eq!(missing, None);
    /// ```
    pub fn optional_opt<T: FromValue>(&mut self, key: &str, out: &mut Option<T>) -> &mut Self {
        self.seen.push(key.to_string());
        let Some(table) = self.table else {
            return self;
        };
        let Some(v) = table.get(key) else {
            *out = None;
            return self;
        };
        match T::from_value(v) {
            Ok(x) => *out = Some(x),
            Err(e) => self.errors.push(e),
        }
        self
    }

    /// Completes the conversion, returning the first error if any.
    ///
    /// Unknown (never requested) keys produce `unknown_key` unless
    /// [`allow_unknown`](TableReader::allow_unknown) was called.
    ///
    /// ```
    /// use dotorchard::{TableReader, Value};
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("a".to_string(), Value::int(1));
    /// t.set("b".to_string(), Value::int(2));
    /// let v = Value::table(t);
    /// let mut reader = TableReader::new(&v);
    /// let mut a = 0i64;
    /// reader.required("a", &mut a).required("oops", &mut a);
    /// let err = reader.finish(a).unwrap_err();
    /// assert_eq!(err.code, dotorchard::DiagCode::MissingKey);
    /// ```
    pub fn finish<T>(&mut self, out: T) -> Result<T, Diagnostic> {
        if !self.errors.is_empty() {
            return Err(self.errors[0].clone());
        }
        let mut unknown = Vec::new();
        self.collect_unknown(&mut unknown);
        if !unknown.is_empty() {
            return Err(unknown.remove(0));
        }
        Ok(out)
    }

    /// Completes the conversion, returning every error if any.
    ///
    /// Unlike [`finish`](TableReader::finish), field errors and all
    /// `unknown_key` errors are aggregated into one vector, suitable for
    /// [`from_value_all`](FromValue::from_value_all).
    ///
    /// ```
    /// use dotorchard::{TableReader, Value};
    ///
    /// let mut t = dotorchard::Table::new();
    /// t.set("extra".to_string(), Value::int(9));
    /// let v = Value::table(t);
    /// let mut reader = TableReader::new(&v);
    /// let mut a = 0i64;
    /// let mut b = 0i64;
    /// reader.required("a", &mut a).required("b", &mut b);
    /// let errs = reader.finish_all((a, b)).unwrap_err();
    /// assert_eq!(errs.len(), 3);
    /// ```
    pub fn finish_all<T>(&mut self, out: T) -> Result<T, Vec<Diagnostic>> {
        let mut all = self.errors.clone();
        self.collect_unknown(&mut all);
        if all.is_empty() {
            Ok(out)
        } else {
            Err(all)
        }
    }

    fn collect_unknown(&self, out: &mut Vec<Diagnostic>) {
        let Some(table) = self.table else {
            return;
        };
        if self.allow_unknown {
            return;
        }
        for entry in table.iter() {
            if !self.seen.iter().any(|s| s == &entry.key) {
                let span = if entry.key_span.has_file() {
                    entry.key_span
                } else {
                    self.span
                };
                out.push(make_error_msg(
                    DiagCode::UnknownKey,
                    span,
                    format!("unknown key '{}'", entry.key),
                ));
            }
        }
    }
}

/// Helper for building table [`Value`]s from Rust data.
///
/// Each [`set`](TableBuilder::set) converts its argument with [`ToValue`]
/// and stores it; [`set_opt`](TableBuilder::set_opt) members are skipped
/// when [`None`]. [`build`](TableBuilder::build) produces the final
/// [`Value`] holding the table.
///
/// ```
/// use dotorchard::{TableBuilder, Value};
///
/// let mut b = TableBuilder::new();
/// b.set("name", "cherry").set("version", 1i64);
/// let v = b.build();
/// assert_eq!(v.get("name").unwrap().as_string().unwrap(), "cherry");
/// ```
pub struct TableBuilder {
    table: Table,
}

impl TableBuilder {
    /// Creates an empty builder.
    ///
    /// ```
    /// use dotorchard::TableBuilder;
    ///
    /// let v = TableBuilder::new().build();
    /// assert!(v.as_table().unwrap().is_empty());
    /// ```
    pub fn new() -> Self {
        Self {
            table: Table::new(),
        }
    }

    /// Stores `value.to_value()` under `key` (insert or overwrite).
    ///
    /// ```
    /// use dotorchard::TableBuilder;
    ///
    /// let mut b = TableBuilder::new();
    /// b.set("n", 1i64);
    /// let v = b.build();
    /// assert_eq!(v.get("n").unwrap().as_int(), Some(1));
    /// ```
    pub fn set(&mut self, key: impl Into<String>, value: impl ToValue) -> &mut Self {
        self.table.set(key.into(), value.to_value());
        self
    }

    /// Stores `value.to_value()` under `key`, or nothing when [`None`].
    ///
    /// ```
    /// use dotorchard::TableBuilder;
    ///
    /// let mut b = TableBuilder::new();
    /// b.set_opt("a", Some(1i64)).set_opt::<i64>("b", None);
    /// let v = b.build();
    /// assert!(v.get("a").is_some());
    /// assert!(v.get("b").is_none());
    /// ```
    pub fn set_opt<T: ToValue>(&mut self, key: impl Into<String>, value: Option<T>) -> &mut Self {
        if let Some(x) = value {
            self.set(key, x);
        }
        self
    }

    /// Produces the built table as a [`Value`].
    ///
    /// ```
    /// use dotorchard::TableBuilder;
    ///
    /// let mut b = TableBuilder::new();
    /// b.set("a", true);
    /// let v = b.build();
    /// assert!(v.as_table().is_some());
    /// ```
    pub fn build(self) -> Value {
        Value::table(self.table)
    }
}

impl Default for TableBuilder {
    /// Creates an empty builder.
    ///
    /// ```
    /// use dotorchard::TableBuilder;
    ///
    /// let v = TableBuilder::default().build();
    /// assert!(v.as_table().unwrap().is_empty());
    /// ```
    fn default() -> Self {
        Self::new()
    }
}

/// A successfully loaded model plus non-fatal warnings.
///
/// See [`LoadedDocument`]; `model` is the converted `T` and `warnings` the
/// same warnings [`load`] would have reported. `directive` is the
/// document's directive, kept for re-emitting.
///
/// ```
/// use dotorchard::{load_model_string, FromValue, SourceMap, Value};
///
/// #[derive(Debug, PartialEq)]
/// struct Cfg {
///     version: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Ok(Cfg { version: i64::from_value(v.get("version").unwrap())? })
///     }
/// }
///
/// let mut map = SourceMap::new();
/// let loaded =
///     load_model_string::<Cfg>(&mut map, "doc.orchard", "@no-schema\nversion = 1;\n").unwrap();
/// assert_eq!(loaded.model.version, 1);
/// assert!(loaded.warnings.is_empty());
/// ```
#[derive(Debug, Clone)]
pub struct LoadedModel<T> {
    /// The converted model.
    pub model: T,
    /// Non-fatal warnings; empty when clean.
    pub warnings: Vec<Diagnostic>,
    /// The directive the document carried.
    pub directive: SchemaDirective,
}

fn convert_single<T: FromValue>(doc: LoadedDocument) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    match T::from_value(doc.contents.root()) {
        Ok(model) => Ok(LoadedModel {
            model,
            warnings: doc.warnings,
            directive: doc.directive,
        }),
        Err(e) => Err(vec![e]),
    }
}

fn convert_all<T: FromValue>(doc: LoadedDocument) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    match T::from_value_all(doc.contents.root()) {
        Ok(model) => Ok(LoadedModel {
            model,
            warnings: doc.warnings,
            directive: doc.directive,
        }),
        Err(e) => Err(e),
    }
}

/// Verifies and converts to `T` in one step.
///
/// Equivalent to [`load`] followed by [`FromValue::from_value`], with the
/// single conversion error appended as a one-element vector. Use
/// [`load_model_all`] to aggregate conversion errors instead.
///
/// ```
/// use dotorchard::{load_model, FromValue, SourceMap, Value};
///
/// #[derive(Debug)]
/// struct Cfg {
///     version: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Ok(Cfg { version: i64::from_value(v.get("version").unwrap())? })
///     }
/// }
///
/// let mut map = SourceMap::new();
/// let loaded = load_model::<Cfg>(
///     &mut map,
///     std::path::Path::new("../../examples/cherry.orchard"),
/// )
/// .unwrap();
/// assert!(loaded.model.version >= 1);
/// ```
pub fn load_model<T: FromValue>(
    map: &mut SourceMap,
    document: &Path,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_single(load(map, document)?)
}

/// [`load_model`] with a custom-directive resolver.
///
/// Equivalent to the resolver [`load_with_resolver`] overload followed by
/// [`FromValue::from_value`].
///
/// ```
/// use dotorchard::{load_model_with_resolver, parse_schema, FromValue, SourceMap, Value};
///
/// #[derive(Debug)]
/// struct Cfg {
///     a: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Ok(Cfg { a: i64::from_value(v.get("a").unwrap())? })
///     }
/// }
///
/// let dir = std::env::temp_dir().join(format!("dotorchard-mwr-{}", std::process::id()));
/// std::fs::create_dir_all(&dir).unwrap();
/// std::fs::write(dir.join("doc.orchard"), "@site\na = 1;").unwrap();
/// let mut map = SourceMap::new();
/// let schema = parse_schema(&mut map, "s.schema.orchard", "a: int;\n".to_string()).unwrap();
/// let loaded = load_model_with_resolver::<Cfg>(
///     &mut map,
///     &dir.join("doc.orchard"),
///     &move |_, _| Ok(Some(schema.clone())),
/// )
/// .unwrap();
/// assert_eq!(loaded.model.a, 1);
/// ```
pub fn load_model_with_resolver<T: FromValue>(
    map: &mut SourceMap,
    document: &Path,
    resolve_custom: &CustomResolver,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_single(load_with_resolver(map, document, resolve_custom)?)
}

/// String overload of [`load_model`] for in-memory documents.
///
/// ```
/// use dotorchard::{load_model_string, FromValue, SourceMap, Value};
///
/// #[derive(Debug)]
/// struct Cfg {
///     version: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Ok(Cfg { version: i64::from_value(v.get("version").unwrap())? })
///     }
/// }
///
/// let mut map = SourceMap::new();
/// let loaded =
///     load_model_string::<Cfg>(&mut map, "doc.orchard", "@no-schema\nversion = 2;\n").unwrap();
/// assert_eq!(loaded.model.version, 2);
/// ```
pub fn load_model_string<T: FromValue>(
    map: &mut SourceMap,
    name: &str,
    text: &str,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_single(load_string(map, name, text)?)
}

/// String overload of [`load_model`] with a resolver.
///
/// ```
/// use dotorchard::{load_model_string_with_resolver, parse_schema, FromValue, SourceMap, Value};
///
/// #[derive(Debug)]
/// struct Cfg {
///     a: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Ok(Cfg { a: i64::from_value(v.get("a").unwrap())? })
///     }
/// }
///
/// let mut map = SourceMap::new();
/// let schema = parse_schema(&mut map, "s.schema.orchard", "a: int;\n".to_string()).unwrap();
/// let loaded = load_model_string_with_resolver::<Cfg>(
///     &mut map,
///     "doc.orchard",
///     "@site\na = 1;",
///     &move |_, _| Ok(Some(schema.clone())),
/// )
/// .unwrap();
/// assert_eq!(loaded.model.a, 1);
/// ```
pub fn load_model_string_with_resolver<T: FromValue>(
    map: &mut SourceMap,
    name: &str,
    text: &str,
    resolve_custom: &CustomResolver,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_single(load_string_with_resolver(map, name, text, resolve_custom)?)
}

/// Verifies and converts with full error aggregation.
///
/// Same as [`load_model`], but the final step uses
/// [`FromValue::from_value_all`] so multiple conversion errors are all
/// reported.
///
/// ```
/// use dotorchard::{load_model_all, FromValue, SourceMap, TableReader, Value};
///
/// #[derive(Debug, Default)]
/// struct Cfg {
///     a: i64,
///     b: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Self::from_value_all(v).map_err(|mut e| e.remove(0))
///     }
///     fn from_value_all(v: &Value) -> Result<Self, Vec<dotorchard::Diagnostic>> {
///         let mut reader = TableReader::new(v);
///         let mut out = Self::default();
///         reader.required("a", &mut out.a);
///         reader.required("b", &mut out.b);
///         reader.finish_all(out)
///     }
/// }
///
/// let dir = std::env::temp_dir().join(format!("dotorchard-lma-{}", std::process::id()));
/// std::fs::create_dir_all(&dir).unwrap();
/// std::fs::write(dir.join("doc.orchard"), "@no-schema\na = \"x\";\nb = \"y\";\n").unwrap();
/// let mut map = SourceMap::new();
/// let errs = load_model_all::<Cfg>(&mut map, &dir.join("doc.orchard")).unwrap_err();
/// assert_eq!(errs.len(), 2);
/// ```
pub fn load_model_all<T: FromValue>(
    map: &mut SourceMap,
    document: &Path,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_all(load(map, document)?)
}

/// String overload of [`load_model_all`] for in-memory documents.
///
/// ```
/// use dotorchard::{load_model_all_string, FromValue, SourceMap, TableReader, Value};
///
/// #[derive(Debug, Default)]
/// struct Cfg {
///     a: i64,
///     b: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Self::from_value_all(v).map_err(|mut e| e.remove(0))
///     }
///     fn from_value_all(v: &Value) -> Result<Self, Vec<dotorchard::Diagnostic>> {
///         let mut reader = TableReader::new(v);
///         let mut out = Self::default();
///         reader.required("a", &mut out.a);
///         reader.required("b", &mut out.b);
///         reader.finish_all(out)
///     }
/// }
///
/// let mut map = SourceMap::new();
/// let errs = load_model_all_string::<Cfg>(
///     &mut map,
///     "doc.orchard",
///     "@no-schema\na = \"x\";\nb = \"y\";",
/// )
/// .unwrap_err();
/// assert_eq!(errs.len(), 2);
/// ```
pub fn load_model_all_string<T: FromValue>(
    map: &mut SourceMap,
    name: &str,
    text: &str,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_all(load_string(map, name, text)?)
}

/// [`load_model_all`] with a custom-directive resolver.
///
/// ```
/// use dotorchard::{load_model_all_with_resolver, parse_schema, FromValue, SourceMap, Value};
///
/// #[derive(Debug)]
/// struct Cfg {
///     a: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Ok(Cfg { a: i64::from_value(v.get("a").unwrap())? })
///     }
/// }
///
/// let dir = std::env::temp_dir().join(format!("dotorchard-mawr-{}", std::process::id()));
/// std::fs::create_dir_all(&dir).unwrap();
/// std::fs::write(dir.join("doc.orchard"), "@site\na = 1;").unwrap();
/// let mut map = SourceMap::new();
/// let schema = parse_schema(&mut map, "s.schema.orchard", "a: int;\n".to_string()).unwrap();
/// let loaded = load_model_all_with_resolver::<Cfg>(
///     &mut map,
///     &dir.join("doc.orchard"),
///     &move |_, _| Ok(Some(schema.clone())),
/// )
/// .unwrap();
/// assert_eq!(loaded.model.a, 1);
/// ```
pub fn load_model_all_with_resolver<T: FromValue>(
    map: &mut SourceMap,
    document: &Path,
    resolve_custom: &CustomResolver,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_all(load_with_resolver(map, document, resolve_custom)?)
}

/// String overload of [`load_model_all`] with a resolver.
///
/// ```
/// use dotorchard::{load_model_all_string_with_resolver, parse_schema, FromValue, SourceMap, TableReader, Value};
///
/// #[derive(Debug, Default)]
/// struct Cfg {
///     a: i64,
///     b: i64,
/// }
///
/// impl FromValue for Cfg {
///     fn from_value(v: &Value) -> Result<Self, dotorchard::Diagnostic> {
///         Self::from_value_all(v).map_err(|mut e| e.remove(0))
///     }
///     fn from_value_all(v: &Value) -> Result<Self, Vec<dotorchard::Diagnostic>> {
///         let mut reader = TableReader::new(v);
///         let mut out = Self::default();
///         reader.required("a", &mut out.a);
///         reader.required("b", &mut out.b);
///         reader.finish_all(out)
///     }
/// }
///
/// let mut map = SourceMap::new();
/// let schema = parse_schema(&mut map, "s.schema.orchard", "a: int;\nb: int;\n".to_string())
///     .unwrap();
/// let errs = load_model_all_string_with_resolver::<Cfg>(
///     &mut map,
///     "doc.orchard",
///     "@site\na = \"x\";\nb = \"y\";",
///     &move |_, _| Ok(Some(schema.clone())),
/// )
/// .unwrap_err();
/// assert_eq!(errs.len(), 2);
/// ```
pub fn load_model_all_string_with_resolver<T: FromValue>(
    map: &mut SourceMap,
    name: &str,
    text: &str,
    resolve_custom: &CustomResolver,
) -> Result<LoadedModel<T>, Vec<Diagnostic>> {
    convert_all(load_string_with_resolver(map, name, text, resolve_custom)?)
}

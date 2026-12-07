//! `dotorchard`: parser, writer, and schema validator for the `.orchard`
//! config format.
//!
//! The loader requires a schema unless the document explicitly opts out. It
//! fills in defaults and reports validation errors together, with source
//! locations.
//!
//! # Quick start
//!
//! ```
//! use dotorchard::{SourceMap, load_string, render_all};
//!
//! let mut map = SourceMap::new();
//! let text = "@no-schema\nname = \"cherry\";\nversion = 1;\n";
//! let doc = load_string(&mut map, "cherry.orchard", text).unwrap();
//! assert_eq!(doc.contents.get("name").unwrap().as_string().unwrap(), "cherry");
//! assert!(render_all(&doc.warnings, &map).is_empty());
//! ```
//!
//! # Loading with a schema
//!
//! Put `cherry.schema.orchard` next to `cherry.orchard` and the loader
//! finds it by filename:
//!
//! ```no_run
//! use dotorchard::{SourceMap, load, render_all};
//! use std::path::Path;
//!
//! let mut map = SourceMap::new();
//! match load(&mut map, Path::new("examples/cherry.orchard")) {
//!     Ok(doc) => println!("version loaded"),
//!     Err(errors) => eprintln!("{}", render_all(&errors, &map)),
//! }
//! ```

mod codegen;
mod convert;
mod diagnostic;
mod lexer;
mod parser;
mod pipeline;
mod schema;
mod source;
mod span;
mod timestamp;
mod token;
mod validator;
mod value;
mod writer;

pub use codegen::{default_root_name, generate_rust, CodegenOptions};
pub use convert::{
    load_model, load_model_all, load_model_all_string, load_model_all_string_with_resolver,
    load_model_all_with_resolver, load_model_string, load_model_string_with_resolver,
    load_model_with_resolver, mismatch_error, FromValue, LoadedModel, TableBuilder, TableReader,
    ToValue,
};
pub use diagnostic::{
    has_errors, make_error, make_error_msg, make_warning, render, render_all, DiagCode, Diagnostic,
    DiagnosticNote, Severity,
};
pub use lexer::lex;
pub use parser::{
    decode_string_body, decode_string_literal, parse, parse_document, DirectiveKind, Document,
    SchemaDirective, MAX_NESTING_DEPTH,
};
pub use pipeline::{
    load, load_path, load_string, load_string_with_resolver, load_with_resolver, parse_source,
    parse_string, Contents, CustomResolver, LoadedDocument, ParsedString,
};
pub use schema::{
    find_field, load_schema, matches_type, parse_schema, parse_schema_type, schema_type_name,
    FieldSchema, Schema, SchemaType,
};
pub use source::{is_orchard_path, IoError, LineCol, SourceFile, SourceMap};
pub use span::{FileId, SourceSpan, NO_FILE, NO_SPAN};
pub use timestamp::is_valid_timestamp;
pub use token::{Token, TokenType};
pub use validator::{apply_defaults, validate};
pub use value::{type_name, Entry, Table, Value, ValueList, ValueType};
pub use writer::{write, write_document, write_parsed_document, WriteOptions};

/// Crate version, matching the C++ library version in `CMakeLists.txt`.
pub const VERSION: &str = env!("CARGO_PKG_VERSION");

//! Schema model (`Schema`, `FieldSchema`) and schema loading.
//!
//! Schemas are ordinary `.orchard` files declaring fields flat at the top
//! level: `name: type;` for a required field, `name: type?;` for an
//! optional one, or a constraint block after the type. Supported types are
//! `string`, `int`, `float`, `number`, `bool`, `list`, `table`, and
//! `timestamp`.
//!
//! Top-level `@type NAME BASE [constraints]` declares a reusable alias and
//! `@enum NAME { ... }` declares a string enum. Prefix either with `pub`
//! to make it importable. Schemas compose with `@import`.
//!
//! ```
//! use dotorchard::{SourceMap, parse_schema};
//!
//! let mut map = SourceMap::new();
//! let schema =
//!     parse_schema(&mut map, "cherry.schema.orchard", "version: int;\n".to_string()).unwrap();
//! assert_eq!(schema.fields().len(), 1);
//! assert!(schema.find("version").unwrap().required);
//! ```

use crate::parser::{decode_string_literal, MAX_NESTING_DEPTH};
use crate::{
    is_orchard_path, lex, make_error_msg, source::read_text_file, DiagCode, Diagnostic, Entry,
    SourceMap, SourceSpan, Table, Token, TokenType, Value, NO_SPAN,
};
use std::path::{Path, PathBuf};

/// Internal marker key for an `@type` alias declaration.
const SCHEMA_ALIAS_MARKER: &str = "$alias";
/// Internal marker key for an `@enum` declaration.
const SCHEMA_ENUM_MARKER: &str = "$enum";

const MAX_SCHEMA_DEPTH: i32 = 64;

/// Declared type of one schema field.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SchemaType {
    /// UTF-8 string.
    Str,
    /// 64-bit signed integer only.
    Integer,
    /// Floating point only (ints do not count).
    Floating,
    /// Either an integer or a float.
    Number,
    /// `true` / `false`.
    Boolean,
    /// List; element type optionally constrained with `of`.
    List,
    /// Table; members constrained with nested `fields`.
    Table,
    /// RFC 3339 date-time, stored as a string.
    Timestamp,
}

/// Schema-language name of a type (`"string"`, `"int"`, ...).
pub fn schema_type_name(ty: SchemaType) -> &'static str {
    match ty {
        SchemaType::Str => "string",
        SchemaType::Integer => "int",
        SchemaType::Floating => "float",
        SchemaType::Number => "number",
        SchemaType::Boolean => "bool",
        SchemaType::List => "list",
        SchemaType::Table => "table",
        SchemaType::Timestamp => "timestamp",
    }
}

/// Parses a schema-language type name.
pub fn parse_schema_type(name: &str) -> Option<SchemaType> {
    match name {
        "string" => Some(SchemaType::Str),
        "int" | "integer" => Some(SchemaType::Integer),
        "float" => Some(SchemaType::Floating),
        "number" => Some(SchemaType::Number),
        "bool" | "boolean" => Some(SchemaType::Boolean),
        "list" => Some(SchemaType::List),
        "table" => Some(SchemaType::Table),
        "timestamp" => Some(SchemaType::Timestamp),
        _ => None,
    }
}

/// True when a document value of type `value` satisfies schema type `schema`.
pub fn matches_type(schema: SchemaType, value: crate::ValueType) -> bool {
    use crate::ValueType as V;
    match schema {
        SchemaType::Str => value == V::String,
        SchemaType::Integer => value == V::Integer,
        SchemaType::Floating => value == V::Floating,
        SchemaType::Number => value == V::Integer || value == V::Floating,
        SchemaType::Boolean => value == V::Boolean,
        SchemaType::List => value == V::List,
        SchemaType::Table => value == V::Table,
        SchemaType::Timestamp => value == V::String,
    }
}

/// Constraints for one declared field (or one list element shape).
#[derive(Debug, Clone, PartialEq)]
pub struct FieldSchema {
    /// Field name as declared (empty for synthetic element shapes).
    pub name: String,
    /// Declared type of the field.
    pub ty: SchemaType,
    /// True for `name: type` (must be present); false for `name: type?`.
    pub required: bool,
    /// True when undeclared sibling keys are accepted in this scope.
    pub allow_unknown: bool,
    /// Value inserted by `apply_defaults` when the key is missing.
    pub default_value: Option<Value>,
    /// Inclusive lower bound for numeric fields.
    pub min: Option<Value>,
    /// Inclusive upper bound for numeric fields.
    pub max: Option<Value>,
    /// Minimum string length in bytes (timestamps included).
    pub min_length: Option<i64>,
    /// Maximum string length in bytes (timestamps included).
    pub max_length: Option<i64>,
    /// Minimum list size.
    pub min_items: Option<i64>,
    /// Maximum list size.
    pub max_items: Option<i64>,
    /// When true, list items must all be distinct.
    pub unique: bool,
    /// Element type for `list` fields (`of = "table"` etc.).
    pub element_type: Option<SchemaType>,
    /// Allowed exact values; a non-empty list restricts the field to these.
    pub one_of: Vec<Value>,
    /// Nested declarations for `table` fields and lists of tables.
    pub fields: Vec<FieldSchema>,
    /// Location of the declaration, for error reporting.
    pub span: SourceSpan,
}

impl FieldSchema {
    fn named(name: String, ty: SchemaType) -> Self {
        Self {
            name,
            ty,
            required: false,
            allow_unknown: false,
            default_value: None,
            min: None,
            max: None,
            min_length: None,
            max_length: None,
            min_items: None,
            max_items: None,
            unique: false,
            element_type: None,
            one_of: Vec::new(),
            fields: Vec::new(),
            span: NO_SPAN,
        }
    }
}

/// Finds a named field in a field list, or `None` when absent.
pub fn find_field<'a>(fields: &'a [FieldSchema], name: &str) -> Option<&'a FieldSchema> {
    fields.iter().find(|f| f.name == name)
}

/// A validated, ready-to-use schema: top-level fields plus options.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Schema {
    fields: Vec<FieldSchema>,
    allow_unknown: bool,
    span: SourceSpan,
}

impl Schema {
    /// Creates an empty schema (no fields; everything unknown).
    pub fn new() -> Self {
        Self::default()
    }

    /// Creates a schema from already-parsed fields.
    pub fn from_fields(fields: Vec<FieldSchema>, allow_unknown: bool, span: SourceSpan) -> Self {
        Self {
            fields,
            allow_unknown,
            span,
        }
    }

    /// Top-level field declarations in source order.
    pub fn fields(&self) -> &[FieldSchema] {
        &self.fields
    }

    /// Finds a top-level field by name, or `None` when undeclared.
    pub fn find(&self, name: &str) -> Option<&FieldSchema> {
        find_field(&self.fields, name)
    }

    /// True when undeclared top-level keys are accepted.
    pub fn allow_unknown(&self) -> bool {
        self.allow_unknown
    }

    /// Location of the schema root.
    pub fn span(&self) -> SourceSpan {
        self.span
    }
}

// ---------------------------------------------------------------------------
// Raw schema-file parsing (tokens -> table + imports)
// ---------------------------------------------------------------------------

/// One `@import` statement in a schema file.
#[derive(Debug, Clone)]
struct SchemaImport {
    /// Decoded schema path (resolved relative to the importing file).
    path: String,
    /// Requested field names; empty for a full import.
    names: Vec<String>,
    /// Span of each requested name, parallel to `names`.
    name_spans: Vec<SourceSpan>,
    /// Whole-statement span, for diagnostics.
    span: SourceSpan,
    /// Imported-path span, for diagnostics.
    path_span: SourceSpan,
}

/// A parsed schema file: raw top-level members plus its imports.
struct ParsedSchema {
    root: Value,
    imports: Vec<SchemaImport>,
}

struct MemberBlock {
    nested: Table,
    constraints: Table,
    span: SourceSpan,
}

struct SchemaParser<'a> {
    tokens: &'a [Token],
    pos: usize,
    depth: i32,
}

impl<'a> SchemaParser<'a> {
    fn new(tokens: &'a [Token]) -> Self {
        Self {
            tokens,
            pos: 0,
            depth: 0,
        }
    }

    fn curr(&self) -> &Token {
        &self.tokens[self.pos]
    }

    fn prev(&self) -> &Token {
        &self.tokens[self.pos - 1]
    }

    fn at(&self, ty: TokenType) -> bool {
        self.curr().ty == ty
    }

    fn take(&mut self) -> Token {
        let tok = self.tokens[self.pos].clone();
        if tok.ty != TokenType::Eof {
            self.pos += 1;
        }
        tok
    }

    fn describe(tok: &Token) -> String {
        if tok.ty == TokenType::Eof {
            "end of file".to_string()
        } else {
            format!("'{}'", tok.content)
        }
    }

    fn fail_here(&self, code: DiagCode, expected: &str) -> Diagnostic {
        make_error_msg(
            code,
            self.curr().span,
            format!("expected {expected}, found {}", Self::describe(self.curr())),
        )
    }

    fn fail_after_prev(&self, code: DiagCode, msg: &str) -> Diagnostic {
        let end = self.prev().span.end;
        make_error_msg(
            code,
            SourceSpan::new(self.prev().span.file, end, end),
            msg.to_string(),
        )
    }

    fn check_depth(&self) -> Result<(), Diagnostic> {
        if self.depth > MAX_NESTING_DEPTH {
            return Err(make_error_msg(
                DiagCode::NestingTooDeep,
                self.curr().span,
                format!("nesting deeper than {MAX_NESTING_DEPTH}"),
            ));
        }
        Ok(())
    }

    fn insert_entry(
        &self,
        out: &mut Table,
        key: String,
        val: Value,
        key_span: SourceSpan,
    ) -> Result<(), Diagnostic> {
        let label = key.clone();
        let (idx, inserted) = out.insert(Entry { key, val, key_span });
        if !inserted {
            let first = out.iter().nth(idx).unwrap().key_span;
            return Err(make_error_msg(
                DiagCode::DuplicateKey,
                key_span,
                format!("duplicate key '{label}'"),
            )
            .with_note(first, "first defined here"));
        }
        Ok(())
    }

    fn insert_declaration(
        &self,
        out: &mut Table,
        key: String,
        val: Value,
        key_span: SourceSpan,
    ) -> Result<(), Diagnostic> {
        let label = key.clone();
        let (idx, inserted) = out.insert(Entry { key, val, key_span });
        if !inserted {
            let first = out.iter().nth(idx).unwrap().key_span;
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                key_span,
                format!("'{label}' is already declared in this schema"),
            )
            .with_note(first, "already declared here"));
        }
        Ok(())
    }

    // -- document value parsing (for constraint values) ---------------------

    fn parse_value(&mut self) -> Result<Value, Diagnostic> {
        if self.curr().ty.is_directive() {
            return Err(make_error_msg(
                DiagCode::UnexpectedToken,
                self.curr().span,
                format!(
                    "directive '{}' must appear at the top of the file before any content",
                    self.curr().content
                ),
            ));
        }
        match self.curr().ty {
            TokenType::StringLiteral => {
                let tok = self.take();
                Ok(Value::Str(decode_string_literal(&tok.content), tok.span))
            }
            TokenType::IntegerLiteral => {
                let tok = self.take();
                let mut text = tok.content.as_str();
                if let Some(rest) = text.strip_prefix('+') {
                    text = rest;
                }
                match text.parse::<i64>() {
                    Ok(v) => Ok(Value::Int(v, tok.span)),
                    Err(e)
                        if *e.kind() == std::num::IntErrorKind::PosOverflow
                            || *e.kind() == std::num::IntErrorKind::NegOverflow =>
                    {
                        Err(make_error_msg(
                            DiagCode::IntegerOverflow,
                            tok.span,
                            DiagCode::IntegerOverflow.default_message().to_string(),
                        ))
                    }
                    Err(_) => Err(make_error_msg(
                        DiagCode::MalformedNumber,
                        tok.span,
                        DiagCode::MalformedNumber.default_message().to_string(),
                    )),
                }
            }
            TokenType::FloatLiteral => {
                let tok = self.take();
                let mut text = tok.content.as_str();
                if let Some(rest) = text.strip_prefix('+') {
                    text = rest;
                }
                match text.parse::<f64>() {
                    Ok(v) if v.is_finite() => Ok(Value::Float(v, tok.span)),
                    Ok(_) => Err(make_error_msg(
                        DiagCode::FloatOutOfRange,
                        tok.span,
                        DiagCode::FloatOutOfRange.default_message().to_string(),
                    )),
                    Err(_) => Err(make_error_msg(
                        DiagCode::MalformedNumber,
                        tok.span,
                        DiagCode::MalformedNumber.default_message().to_string(),
                    )),
                }
            }
            TokenType::LeftBracket => self.parse_list(),
            TokenType::LeftBrace => self.parse_inline_table(),
            TokenType::Identifier => {
                let tok = self.curr().clone();
                if tok.content == "true" || tok.content == "false" {
                    self.take();
                    return Ok(Value::Bool(tok.content == "true", tok.span));
                }
                Err(self.fail_here(DiagCode::ExpectedValue, "a value"))
            }
            _ => Err(self.fail_here(DiagCode::ExpectedValue, "a value")),
        }
    }

    fn parse_inline_table(&mut self) -> Result<Value, Diagnostic> {
        let open = self.take();
        self.depth += 1;
        let result = (|| {
            self.check_depth()?;
            let mut t = Table::new();
            loop {
                if self.at(TokenType::RightBrace) {
                    break;
                }
                if self.at(TokenType::Eof) {
                    return Err(make_error_msg(
                        DiagCode::UnexpectedToken,
                        self.curr().span,
                        "expected '}', found end of file".to_string(),
                    )
                    .with_note(open.span, "unclosed '{' opened here"));
                }
                if self.curr().ty.is_directive() {
                    return Err(make_error_msg(
                        DiagCode::UnexpectedToken,
                        self.curr().span,
                        format!(
                            "directive '{}' must appear at the top of the file before any content",
                            self.curr().content
                        ),
                    ));
                }
                if !self.at(TokenType::Identifier) {
                    return Err(self.fail_here(DiagCode::UnexpectedToken, "a key"));
                }
                let key_token = self.take();
                let key = key_token.content.clone();
                let val = if self.at(TokenType::Equals) {
                    self.take();
                    let v = self.parse_value()?;
                    if !self.at(TokenType::SemiColon) {
                        return Err(self.fail_after_prev(
                            DiagCode::ExpectedSemicolon,
                            "expected ';' after value",
                        ));
                    }
                    self.take();
                    v
                } else if self.at(TokenType::LeftBrace) {
                    self.parse_inline_table()?
                } else {
                    return Err(self.fail_here(DiagCode::UnexpectedToken, "'=' or '{' after key"));
                };
                let ks = key_token.span;
                self.insert_entry(&mut t, key, val, ks)?;
            }
            let close = self.take();
            Ok(Value::Table(
                t,
                SourceSpan::new(open.span.file, open.span.begin, close.span.end),
            ))
        })();
        self.depth -= 1;
        result
    }

    fn parse_list(&mut self) -> Result<Value, Diagnostic> {
        let open = self.take();
        self.depth += 1;
        let result = (|| {
            self.check_depth()?;
            let mut items = Vec::new();
            while !self.at(TokenType::RightBracket) {
                if self.at(TokenType::Eof) {
                    return Err(make_error_msg(
                        DiagCode::UnexpectedToken,
                        self.curr().span,
                        "expected ']', found end of file".to_string(),
                    )
                    .with_note(open.span, "unclosed '[' opened here"));
                }
                let v = self.parse_value()?;
                items.push(v);
                if self.at(TokenType::Comma) {
                    self.take();
                    continue;
                }
                if !self.at(TokenType::RightBracket) {
                    return Err(self.fail_here(DiagCode::UnexpectedToken, "',' or ']'"));
                }
            }
            let close = self.take();
            Ok(Value::List(
                items,
                SourceSpan::new(open.span.file, open.span.begin, close.span.end),
            ))
        })();
        self.depth -= 1;
        result
    }

    // -- schema member parsing ---------------------------------------------

    fn is_decl_directive(&self, word: &str) -> bool {
        self.curr().ty == TokenType::DirectiveCustom && self.curr().content == word
    }

    fn parse_file(&mut self) -> Result<ParsedSchema, Diagnostic> {
        let mut top = MemberBlock {
            nested: Table::new(),
            constraints: Table::new(),
            span: NO_SPAN,
        };
        let mut imports = Vec::new();
        self.parse_top(&mut top, &mut imports)?;
        let mut root = std::mem::replace(&mut top.nested, Table::new());
        for entry in std::mem::replace(&mut top.constraints, Table::new()).iter() {
            self.insert_entry(
                &mut root,
                entry.key.clone(),
                entry.val.clone(),
                entry.key_span,
            )?;
        }
        let span = SourceSpan::new(
            self.tokens
                .first()
                .map(|t| t.span.file)
                .unwrap_or(crate::NO_FILE),
            self.tokens.first().map(|t| t.span.begin).unwrap_or(0),
            self.tokens.last().map(|t| t.span.end).unwrap_or(0),
        );
        Ok(ParsedSchema {
            root: Value::Table(root, span),
            imports,
        })
    }

    fn parse_top(
        &mut self,
        top: &mut MemberBlock,
        imports: &mut Vec<SchemaImport>,
    ) -> Result<(), Diagnostic> {
        while !self.at(TokenType::Eof) {
            if self.curr().ty.is_directive() {
                if self.curr().ty == TokenType::DirectiveCustom && self.curr().content == "@import"
                {
                    self.parse_import(imports)?;
                    continue;
                }
                if self.is_decl_directive("@type") {
                    self.parse_alias(&mut top.nested, false, NO_SPAN)?;
                    continue;
                }
                if self.is_decl_directive("@enum") {
                    self.parse_enum(&mut top.nested, false, NO_SPAN)?;
                    continue;
                }
                return Err(make_error_msg(
                    DiagCode::DirectiveInSchema,
                    self.curr().span,
                    format!(
                        "schema files never take directives; '{}' is document-only (did you mean '@import'?)",
                        self.curr().content
                    ),
                ));
            }
            if !self.at(TokenType::Identifier) {
                return Err(self.fail_here(
                    DiagCode::UnexpectedToken,
                    "'@import', '@type', '@enum', 'pub', or a field declaration",
                ));
            }
            let key_token = self.take();
            if key_token.content == "fields" && self.at(TokenType::LeftBrace) {
                return Err(make_error_msg(
                    DiagCode::InvalidSchema,
                    key_token.span,
                    "the 'fields' wrapper was removed in 2.0.0; declare fields at the top level of the schema file",
                ));
            }
            if key_token.content == "pub" {
                if self.at(TokenType::Identifier) {
                    let name_token = self.take();
                    if !self.at(TokenType::Colon) {
                        return Err(make_error_msg(
                            DiagCode::InvalidSchema,
                            self.curr().span,
                            format!(
                                "expected ':' after field name, found {}",
                                Self::describe(self.curr())
                            ),
                        ));
                    }
                    self.parse_decl(&mut top.nested, &name_token, true)?;
                    let pub_span = key_token.span;
                    if let Some(defined) = top.nested.get_mut(&name_token.content) {
                        if let Some(def) = defined.as_table_mut() {
                            def.set_with_span(
                                "pub".to_string(),
                                Value::Bool(true, pub_span),
                                pub_span,
                            );
                        }
                    }
                    continue;
                }
                if self.curr().ty.is_directive() {
                    if self.curr().content == "@import" {
                        return Err(make_error_msg(
                            DiagCode::InvalidSchema,
                            self.curr().span,
                            "'pub @import' is not allowed; imports are always file-local",
                        ));
                    }
                    if self.is_decl_directive("@type") {
                        let ps = key_token.span;
                        self.parse_alias(&mut top.nested, true, ps)?;
                        continue;
                    }
                    if self.is_decl_directive("@enum") {
                        let ps = key_token.span;
                        self.parse_enum(&mut top.nested, true, ps)?;
                        continue;
                    }
                }
            }
            if self.at(TokenType::Colon) {
                self.parse_decl(&mut top.nested, &key_token, true)?;
                continue;
            }
            if self.at(TokenType::Equals) {
                self.take();
                if key_token.content == "type" || key_token.content == "required" {
                    return Err(make_error_msg(
                        DiagCode::InvalidSchema,
                        key_token.span,
                        format!(
                            "'{}' is declared with 'name: type', not as a key",
                            key_token.content
                        ),
                    ));
                }
                let v = self.parse_value()?;
                if !self.at(TokenType::SemiColon) {
                    return Err(self
                        .fail_after_prev(DiagCode::ExpectedSemicolon, "expected ';' after value"));
                }
                self.take();
                let key = key_token.content.clone();
                let ks = key_token.span;
                self.insert_entry(&mut top.constraints, key, v, ks)?;
                continue;
            }
            return Err(self.fail_here(DiagCode::UnexpectedToken, "':' or '=' after field name"));
        }
        Ok(())
    }

    fn mark_pub(nested: &mut Table, name: &str, pub_span: SourceSpan) {
        if let Some(defined) = nested.get_mut(name) {
            if let Some(def) = defined.as_table_mut() {
                def.set_with_span("pub".to_string(), Value::Bool(true, pub_span), pub_span);
            }
        }
    }

    fn parse_alias(
        &mut self,
        nested: &mut Table,
        public_decl: bool,
        pub_span: SourceSpan,
    ) -> Result<(), Diagnostic> {
        let at = self.take(); // @type
        if !self.at(TokenType::Identifier) {
            return Err(self.fail_here(DiagCode::InvalidSchema, "an alias name after '@type'"));
        }
        let name_token = self.take();
        if parse_schema_type(&name_token.content).is_some() {
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                name_token.span,
                format!(
                    "'{}' is a builtin type name and cannot be declared as an alias",
                    name_token.content
                ),
            ));
        }
        if self.at(TokenType::Question) {
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                self.curr().span,
                "'@type' declarations are not optional; mark the field optional at the use site ('name: type?')",
            ));
        }
        if !self.at(TokenType::Identifier) {
            return Err(self.fail_here(DiagCode::InvalidSchema, "a base type after the alias name"));
        }
        let base_token = self.take();
        if self.at(TokenType::Question) {
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                self.curr().span,
                "'@type' declarations are not optional; mark the field optional at the use site ('name: type?')",
            ));
        }
        let mut definition = Table::new();
        let bs = base_token.span;
        definition.set_with_span(
            "type".to_string(),
            Value::Str(base_token.content.clone(), bs),
            bs,
        );
        let mut braced = false;
        if self.at(TokenType::SemiColon) {
            self.take();
        } else if self.at(TokenType::LeftBrace) {
            braced = true;
            let open = self.take();
            let mut block = self.parse_member_block(&open)?;
            for entry in std::mem::replace(&mut block.constraints, Table::new()).iter() {
                self.insert_entry(
                    &mut definition,
                    entry.key.clone(),
                    entry.val.clone(),
                    entry.key_span,
                )?;
            }
            if !block.nested.is_empty() {
                let span = block.span;
                let nested_val =
                    Value::Table(std::mem::replace(&mut block.nested, Table::new()), span);
                let os = open.span;
                self.insert_entry(&mut definition, "fields".to_string(), nested_val, os)?;
            }
        } else {
            return Err(self.fail_here(
                DiagCode::InvalidSchema,
                "';' or '{' after the alias base type",
            ));
        }
        if braced && self.at(TokenType::SemiColon) {
            self.take();
        }
        let ats = at.span;
        definition.set_with_span(SCHEMA_ALIAS_MARKER.to_string(), Value::Bool(true, ats), ats);
        let end = self.prev().span.end;
        let def_val = Value::Table(
            definition,
            SourceSpan::new(at.span.file, at.span.begin, end),
        );
        let name = name_token.content.clone();
        let ns = name_token.span;
        self.insert_declaration(nested, name.clone(), def_val, ns)?;
        if public_decl {
            Self::mark_pub(nested, &name, pub_span);
        }
        Ok(())
    }

    fn parse_enum(
        &mut self,
        nested: &mut Table,
        public_decl: bool,
        pub_span: SourceSpan,
    ) -> Result<(), Diagnostic> {
        let at = self.take(); // @enum
        if !self.at(TokenType::Identifier) {
            return Err(self.fail_here(DiagCode::InvalidSchema, "an enum name after '@enum'"));
        }
        let name_token = self.take();
        if parse_schema_type(&name_token.content).is_some() {
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                name_token.span,
                format!(
                    "'{}' is a builtin type name and cannot be declared as an enum",
                    name_token.content
                ),
            ));
        }
        if !self.at(TokenType::LeftBrace) {
            return Err(self.fail_here(DiagCode::InvalidSchema, "'{' after the enum name"));
        }
        let open = self.take();
        let mut members: Vec<Value> = Vec::new();
        loop {
            if self.at(TokenType::RightBrace) {
                break;
            }
            if self.at(TokenType::Eof) {
                return Err(make_error_msg(
                    DiagCode::UnexpectedToken,
                    self.curr().span,
                    "expected '}', found end of file".to_string(),
                )
                .with_note(open.span, "unclosed '{' opened here"));
            }
            if !self.at(TokenType::Identifier) {
                return Err(self.fail_here(DiagCode::InvalidSchema, "an enum member (identifier)"));
            }
            let member = self.take();
            if member.content == "true" || member.content == "false" {
                return Err(make_error_msg(
                    DiagCode::InvalidSchema,
                    member.span,
                    format!(
                        "enum member '{}' is a keyword and has no string spelling; use a 'one_of' constraint for values like that",
                        member.content
                    ),
                ));
            }
            let ms = member.span;
            members.push(Value::Str(member.content.clone(), ms));
            if self.at(TokenType::Comma) {
                self.take();
                continue;
            }
            if self.at(TokenType::RightBrace) {
                break;
            }
            return Err(self.fail_here(
                DiagCode::InvalidSchema,
                "',' or '}' in the enum member list",
            ));
        }
        let close = self.take();
        if self.at(TokenType::SemiColon) {
            self.take();
        }
        if members.is_empty() {
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                SourceSpan::new(open.span.file, open.span.begin, close.span.end),
                format!(
                    "enum '{}' must declare at least one member",
                    name_token.content
                ),
            ));
        }
        let mut definition = Table::new();
        definition.set_with_span(
            "type".to_string(),
            Value::Str("string".to_string(), at.span),
            at.span,
        );
        let list_span = SourceSpan::new(open.span.file, open.span.begin, close.span.end);
        definition.set_with_span(
            "one_of".to_string(),
            Value::List(members, list_span),
            open.span,
        );
        definition.set_with_span(
            SCHEMA_ENUM_MARKER.to_string(),
            Value::Bool(true, at.span),
            at.span,
        );
        let def_span = SourceSpan::new(at.span.file, at.span.begin, close.span.end);
        let def_val = Value::Table(definition, def_span);
        let name = name_token.content.clone();
        let ns = name_token.span;
        self.insert_declaration(nested, name.clone(), def_val, ns)?;
        if public_decl {
            Self::mark_pub(nested, &name, pub_span);
        }
        Ok(())
    }

    fn parse_import(&mut self, imports: &mut Vec<SchemaImport>) -> Result<(), Diagnostic> {
        let at = self.take(); // @import
        let mut import = SchemaImport {
            path: String::new(),
            names: Vec::new(),
            name_spans: Vec::new(),
            span: NO_SPAN,
            path_span: NO_SPAN,
        };
        if self.at(TokenType::StringLiteral) {
            let path_token = self.take();
            import.path = decode_string_literal(&path_token.content);
            import.path_span = path_token.span;
            if !self.at(TokenType::SemiColon) {
                return Err(self.fail_after_prev(
                    DiagCode::ExpectedSemicolon,
                    "expected ';' after import path",
                ));
            }
            self.take();
        } else if self.at(TokenType::LeftBrace) {
            self.take();
            loop {
                if !self.at(TokenType::Identifier) {
                    return Err(self.fail_here(
                        DiagCode::InvalidSchema,
                        "a field, alias, or enum name in the import list",
                    ));
                }
                let name_token = self.take();
                import.names.push(name_token.content.clone());
                import.name_spans.push(name_token.span);
                if self.at(TokenType::Comma) {
                    self.take();
                    continue;
                }
                if self.at(TokenType::RightBrace) {
                    break;
                }
                return Err(
                    self.fail_here(DiagCode::InvalidSchema, "',' or '}' in the import list")
                );
            }
            self.take(); // '}'
            if import.names.is_empty() {
                return Err(make_error_msg(
                    DiagCode::InvalidSchema,
                    at.span,
                    "'@import {}' names no declarations; list at least one field, alias, or enum or drop the braces for a full import",
                ));
            }
            if !self.at(TokenType::Identifier) || self.curr().content != "from" {
                return Err(self.fail_here(DiagCode::InvalidSchema, "'from' after the import list"));
            }
            self.take(); // from
            if !self.at(TokenType::StringLiteral) {
                return Err(self.fail_here(DiagCode::InvalidSchema, "a schema path after 'from'"));
            }
            let path_token = self.take();
            import.path = decode_string_literal(&path_token.content);
            import.path_span = path_token.span;
            if !self.at(TokenType::SemiColon) {
                return Err(self.fail_after_prev(
                    DiagCode::ExpectedSemicolon,
                    "expected ';' after import path",
                ));
            }
            self.take();
        } else {
            return Err(self.fail_here(
                DiagCode::InvalidSchema,
                "a schema path or '{ ... } from' after '@import'",
            ));
        }
        import.span = SourceSpan::new(at.span.file, at.span.begin, self.prev().span.end);
        imports.push(import);
        Ok(())
    }

    fn parse_member_block(&mut self, open: &Token) -> Result<MemberBlock, Diagnostic> {
        self.depth += 1;
        let result = (|| {
            self.check_depth()?;
            let mut block = MemberBlock {
                nested: Table::new(),
                constraints: Table::new(),
                span: NO_SPAN,
            };
            loop {
                if self.at(TokenType::RightBrace) {
                    break;
                }
                if self.at(TokenType::Eof) {
                    return Err(make_error_msg(
                        DiagCode::UnexpectedToken,
                        self.curr().span,
                        "expected '}', found end of file".to_string(),
                    )
                    .with_note(open.span, "unclosed '{' opened here"));
                }
                self.parse_member(&mut block)?;
            }
            let close = self.take();
            block.span = SourceSpan::new(open.span.file, open.span.begin, close.span.end);
            Ok(block)
        })();
        self.depth -= 1;
        result
    }

    fn parse_member(&mut self, block: &mut MemberBlock) -> Result<(), Diagnostic> {
        if self.curr().ty.is_directive() {
            if self.curr().ty == TokenType::DirectiveCustom && self.curr().content == "@import" {
                return Err(make_error_msg(
                    DiagCode::InvalidSchema,
                    self.curr().span,
                    "'@import' is only allowed at the top level of a schema file",
                ));
            }
            if self.is_decl_directive("@type") || self.is_decl_directive("@enum") {
                return Err(make_error_msg(
                    DiagCode::InvalidSchema,
                    self.curr().span,
                    format!(
                        "'{}' is only allowed at the top level of a schema file",
                        self.curr().content
                    ),
                ));
            }
            return Err(make_error_msg(
                DiagCode::DirectiveInSchema,
                self.curr().span,
                format!(
                    "schema files never take directives; '{}' is document-only",
                    self.curr().content
                ),
            ));
        }
        if !self.at(TokenType::Identifier) {
            return Err(self.fail_here(DiagCode::UnexpectedToken, "a field or key"));
        }
        let key_token = self.take();
        if key_token.content == "pub"
            && (self.at(TokenType::Identifier) || self.curr().ty.is_directive())
        {
            return Err(make_error_msg(
                DiagCode::InvalidSchema,
                key_token.span,
                "'pub' is only allowed on top-level fields, aliases, and enums",
            ));
        }
        if self.at(TokenType::Colon) {
            return self.parse_decl(&mut block.nested, &key_token, false);
        }
        if self.at(TokenType::Equals) {
            self.take();
            if key_token.content == "type"
                || key_token.content == "required"
                || key_token.content == "fields"
            {
                return Err(make_error_msg(
                    DiagCode::InvalidSchema,
                    key_token.span,
                    format!(
                        "'{}' is declared with 'name: type', not as a key",
                        key_token.content
                    ),
                ));
            }
            let v = self.parse_value()?;
            if !self.at(TokenType::SemiColon) {
                return Err(
                    self.fail_after_prev(DiagCode::ExpectedSemicolon, "expected ';' after value")
                );
            }
            self.take();
            let key = key_token.content.clone();
            let ks = key_token.span;
            return self.insert_entry(&mut block.constraints, key, v, ks);
        }
        Err(self.fail_here(DiagCode::UnexpectedToken, "':' or '=' after key"))
    }

    fn parse_decl(
        &mut self,
        nested: &mut Table,
        name_token: &Token,
        top_level: bool,
    ) -> Result<(), Diagnostic> {
        self.take(); // ':'
        if !self.at(TokenType::Identifier) {
            return Err(self.fail_here(DiagCode::UnexpectedToken, "a type after ':'"));
        }
        let type_token = self.take();
        let mut optional = false;
        if self.at(TokenType::Question) {
            self.take();
            optional = true;
        }
        let mut definition = Table::new();
        let ts = type_token.span;
        definition.set_with_span(
            "type".to_string(),
            Value::Str(type_token.content.clone(), ts),
            ts,
        );
        if !optional {
            let ns = name_token.span;
            definition.set_with_span("required".to_string(), Value::Bool(true, ns), ns);
        }
        let mut braced = false;
        if self.at(TokenType::SemiColon) {
            self.take();
        } else if self.at(TokenType::LeftBrace) {
            braced = true;
            let open = self.take();
            let mut block = self.parse_member_block(&open)?;
            for entry in std::mem::replace(&mut block.constraints, Table::new()).iter() {
                self.insert_entry(
                    &mut definition,
                    entry.key.clone(),
                    entry.val.clone(),
                    entry.key_span,
                )?;
            }
            if !block.nested.is_empty() {
                let span = block.span;
                let nested_val =
                    Value::Table(std::mem::replace(&mut block.nested, Table::new()), span);
                let os = open.span;
                self.insert_entry(&mut definition, "fields".to_string(), nested_val, os)?;
            }
        } else {
            return Err(self.fail_here(DiagCode::UnexpectedToken, "';' or '{' after field type"));
        }
        let def_span = if braced {
            SourceSpan::new(
                name_token.span.file,
                name_token.span.begin,
                self.prev().span.end,
            )
        } else {
            SourceSpan::new(
                name_token.span.file,
                name_token.span.begin,
                type_token.span.end,
            )
        };
        let def_val = Value::Table(definition, def_span);
        let name = name_token.content.clone();
        let ns = name_token.span;
        if top_level {
            self.insert_declaration(nested, name, def_val, ns)
        } else {
            self.insert_entry(nested, name, def_val, ns)
        }
    }
}

fn parse_schema_value(tokens: &[Token]) -> Result<ParsedSchema, Diagnostic> {
    if tokens.is_empty() {
        return Err(make_error_msg(
            DiagCode::UnexpectedToken,
            NO_SPAN,
            "empty token stream",
        ));
    }
    SchemaParser::new(tokens).parse_file()
}

// ---------------------------------------------------------------------------
// Alias/enum expansion + import resolution
// ---------------------------------------------------------------------------

fn span_of_entry(e: &Entry) -> SourceSpan {
    if e.key_span.has_file() {
        e.key_span
    } else {
        e.val.span()
    }
}

fn field_label(name: &str) -> String {
    format!("field '{name}'")
}

fn has_marker(definition: &Table, marker: &str) -> bool {
    matches!(definition.get(marker).and_then(|v| v.as_bool()), Some(true))
}

fn is_public_field(definition: &Table) -> bool {
    has_marker(definition, "pub")
}

fn is_alias_definition(definition: &Table) -> bool {
    has_marker(definition, SCHEMA_ALIAS_MARKER)
}

fn is_enum_definition(definition: &Table) -> bool {
    has_marker(definition, SCHEMA_ENUM_MARKER)
}

fn is_declaration_definition(definition: &Table) -> bool {
    is_alias_definition(definition) || is_enum_definition(definition)
}

fn definition_named<'a>(root: &'a Table, name: &str) -> Option<&'a Table> {
    root.get(name)?.as_table()
}

fn strip_pub_markers(fields: &mut Table) {
    for entry in fields.iter_mut() {
        if let Some(def) = entry.val.as_table_mut() {
            def.erase("pub");
        }
    }
}

fn key_span_of(fields: &Table, name: &str) -> SourceSpan {
    for entry in fields.iter() {
        if entry.key == name {
            return span_of_entry(entry);
        }
    }
    NO_SPAN
}

fn copy_constraints(definition: &Table) -> Table {
    let mut out = Table::new();
    for member in definition.iter() {
        if member.key == "pub"
            || member.key == SCHEMA_ALIAS_MARKER
            || member.key == SCHEMA_ENUM_MARKER
        {
            continue;
        }
        out.set_with_span(member.key.clone(), member.val.clone(), member.key_span);
    }
    out
}

fn overlay_constraints(base: &mut Table, definition: &Table) {
    for member in definition.iter() {
        if member.key == "type"
            || member.key == "pub"
            || member.key == SCHEMA_ALIAS_MARKER
            || member.key == SCHEMA_ENUM_MARKER
        {
            continue;
        }
        base.set_with_span(member.key.clone(), member.val.clone(), member.key_span);
    }
}

struct AliasResolver<'a> {
    root: &'a Table,
    errors: Vec<Diagnostic>,
    active: Vec<String>,
    resolved: Vec<(String, Table)>,
    failed: Vec<String>,
}

impl<'a> AliasResolver<'a> {
    fn resolve(&mut self, name: &str) -> Option<Table> {
        for (n, t) in &self.resolved {
            if n == name {
                return Some(t.clone());
            }
        }
        if self.failed.iter().any(|f| f == name) {
            return None;
        }
        let definition = definition_named(self.root, name)
            .filter(|d| is_alias_definition(d))
            .cloned()?;
        if let Some(pos) = self.active.iter().position(|a| a == name) {
            let mut chain = String::new();
            for a in &self.active[pos..] {
                chain.push_str(&format!("'{a}' -> "));
                if !self.failed.iter().any(|f| f == a) {
                    self.failed.push(a.clone());
                }
            }
            chain.push_str(&format!("'{name}'"));
            if !self.failed.iter().any(|f| f == name) {
                self.failed.push(name.to_string());
            }
            self.errors.push(make_error_msg(
                DiagCode::InvalidSchema,
                key_span_of(self.root, name),
                format!("alias cycle {chain}"),
            ));
            return None;
        }
        let type_text = definition.get("type")?.as_string()?.clone();
        let type_span = definition.get("type").map(|v| v.span()).unwrap_or(NO_SPAN);
        self.active.push(name.to_string());
        let mut result: Option<Table> = None;
        let mut ok = false;
        if parse_schema_type(&type_text).is_some() {
            result = Some(copy_constraints(&definition));
            ok = true;
        } else {
            let base = definition_named(self.root, &type_text).cloned();
            match base {
                Some(b) if is_alias_definition(&b) => {
                    if let Some(mut r) = self.resolve(&type_text) {
                        overlay_constraints(&mut r, &definition);
                        result = Some(r);
                        ok = true;
                    }
                }
                Some(b) if is_enum_definition(&b) => {
                    if !self.failed.iter().any(|f| f == name) {
                        self.failed.push(name.to_string());
                    }
                    self.errors.push(make_error_msg(
                        DiagCode::InvalidSchema,
                        type_span,
                        format!(
                            "alias '{name}' has unknown type '{type_text}'; an alias takes a builtin type or another alias"
                        ),
                    ));
                }
                _ => {
                    if !self.failed.iter().any(|f| f == name) {
                        self.failed.push(name.to_string());
                    }
                    self.errors.push(make_error_msg(
                        DiagCode::InvalidSchema,
                        type_span,
                        format!("alias '{name}' has unknown type '{type_text}'"),
                    ));
                }
            }
        }
        if ok {
            if let Some(r) = result.as_mut() {
                if r.get("fields").and_then(|v| v.as_table()).is_some() {
                    let mut nested = r.get("fields").unwrap().as_table().unwrap().clone();
                    let ok2 = self.expand_field_table(&mut nested);
                    if let Some(f) = r.get_mut("fields") {
                        *f = Value::Table(nested, f.span());
                    }
                    if !ok2 {
                        ok = false;
                    }
                }
            }
        }
        self.active.pop();
        if !ok {
            if !self.failed.iter().any(|f| f == name) {
                self.failed.push(name.to_string());
            }
            return None;
        }
        let table = result.unwrap();
        self.resolved.push((name.to_string(), table.clone()));
        Some(table)
    }

    fn expand_field_definition(&mut self, name: &str, definition: &mut Table) -> bool {
        let (type_name, type_span) = match definition.get("type").and_then(|v| v.as_string()) {
            Some(t) => {
                let s = definition.get("type").map(|v| v.span()).unwrap_or(NO_SPAN);
                (t.clone(), s)
            }
            None => return true,
        };
        // Enum desugar.
        let enum_def = definition_named(self.root, &type_name)
            .filter(|d| is_enum_definition(d))
            .cloned();
        if let Some(enum_def) = enum_def {
            if definition.get("one_of").is_some() {
                let span = definition
                    .get("one_of")
                    .map(|v| v.span())
                    .unwrap_or(NO_SPAN);
                self.errors.push(make_error_msg(
                    DiagCode::InvalidSchema,
                    span,
                    format!(
                        "{} cannot combine enum type '{type_name}' with an explicit 'one_of'",
                        field_label(name)
                    ),
                ));
                return false;
            }
            definition.set_with_span(
                "type".to_string(),
                Value::Str("string".to_string(), type_span),
                type_span,
            );
            if let Some(members) = enum_def.get("one_of") {
                let ms = members.span();
                definition.set_with_span("one_of".to_string(), members.clone(), ms);
            }
            return true;
        }
        // Alias expansion.
        let alias_def = definition_named(self.root, &type_name)
            .filter(|d| is_alias_definition(d))
            .cloned();
        if alias_def.is_some() {
            let alias = self.resolve(&type_name);
            let Some(alias) = alias else {
                return false;
            };
            for member in alias.iter() {
                if member.key == "pub"
                    || member.key == SCHEMA_ALIAS_MARKER
                    || member.key == SCHEMA_ENUM_MARKER
                {
                    continue;
                }
                if member.key == "type" {
                    definition.set_with_span(
                        "type".to_string(),
                        member.val.clone(),
                        member.key_span,
                    );
                    continue;
                }
                if definition.get(&member.key).is_none() {
                    definition.set_with_span(
                        member.key.clone(),
                        member.val.clone(),
                        member.key_span,
                    );
                }
            }
        }
        // Recurse into nested declarations.
        if definition
            .get("fields")
            .and_then(|v| v.as_table())
            .is_some()
        {
            let mut nested = definition
                .get("fields")
                .unwrap()
                .as_table()
                .unwrap()
                .clone();
            let ok = self.expand_field_table(&mut nested);
            if let Some(f) = definition.get_mut("fields") {
                *f = Value::Table(nested, f.span());
            }
            return ok;
        }
        true
    }

    fn expand_field_table(&mut self, fields: &mut Table) -> bool {
        let mut ok = true;
        // Collect keys first to satisfy the borrow checker.
        let keys: Vec<String> = fields.iter().map(|e| e.key.clone()).collect();
        for key in keys {
            let is_decl = fields
                .get(&key)
                .and_then(|v| v.as_table())
                .map(is_declaration_definition)
                .unwrap_or(false);
            if is_decl {
                continue;
            }
            let mut def = fields.get(&key).unwrap().as_table().unwrap().clone();
            if !self.expand_field_definition(&key, &mut def) {
                ok = false;
            }
            if let Some(slot) = fields.get_mut(&key) {
                *slot = Value::Table(def, slot.span());
            }
        }
        ok
    }
}

fn expand_schema_declarations(
    root: &mut Table,
    errors: &mut Vec<Diagnostic>,
    strip_declarations: bool,
) -> bool {
    // Clone the root for the resolver's immutable view; apply mutations to
    // `root` directly afterwards. Simpler: run resolver on a snapshot, then
    // copy expanded tables back. To keep it tractable, do the resolution
    // loop here with owned clones.
    let snapshot = root.clone();
    let mut resolver = AliasResolver {
        root: &snapshot,
        errors: Vec::new(),
        active: Vec::new(),
        resolved: Vec::new(),
        failed: Vec::new(),
    };
    // Resolve every alias up front.
    let mut ok = true;
    let alias_names: Vec<String> = snapshot
        .iter()
        .filter(|e| e.val.as_table().map(is_alias_definition).unwrap_or(false))
        .map(|e| e.key.clone())
        .collect();
    // We need resolver.root to see intermediate expansions; the C++ resolver
    // reads `root` including previously resolved fields. Since resolve()
    // caches, operating on the snapshot is equivalent for cycle/unknown
    // detection on the alias graph itself.
    for name in &alias_names {
        // Re-point resolver root at the live-updated snapshot clone.
        if resolver.resolve(name).is_none() {
            ok = false;
        }
    }
    // Expand every field definition using the resolved aliases/enums.
    let field_names: Vec<String> = snapshot
        .iter()
        .filter(|e| {
            e.val
                .as_table()
                .map(|d| !is_declaration_definition(d))
                .unwrap_or(false)
        })
        .map(|e| e.key.clone())
        .collect();
    for name in &field_names {
        if let Some(v) = root.get_mut(name) {
            if let Some(def) = v.as_table_mut() {
                // Temporarily take ownership.
                let mut owned = std::mem::replace(def, Table::new());
                // Rebuild a resolver view that includes alias tables: use the
                // original snapshot (aliases never change during expansion).
                let good = resolver.expand_field_definition(name, &mut owned);
                *def = owned;
                if !good {
                    ok = false;
                }
            }
        }
    }
    // Nested field tables inside aliases were expanded in resolve(); copy
    // the resolved alias bodies back into root so use-sites see them.
    for (name, table) in resolver.resolved.clone() {
        if let Some(v) = root.get_mut(&name) {
            let span = v.span();
            *v = Value::Table(table, span);
        }
    }
    errors.extend(resolver.errors);
    if strip_declarations {
        let decls: Vec<String> = root
            .iter()
            .filter(|e| {
                e.val
                    .as_table()
                    .map(is_declaration_definition)
                    .unwrap_or(false)
            })
            .map(|e| e.key.clone())
            .collect();
        for d in decls {
            root.erase(&d);
        }
    }
    ok
}

// ---------------------------------------------------------------------------
// Imports
// ---------------------------------------------------------------------------

/// Lexically normalizes a path (resolves `.`/`..` without touching the fs).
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

fn absolute_normal(p: &Path) -> PathBuf {
    let abs = if p.is_absolute() {
        p.to_path_buf()
    } else {
        std::env::current_dir()
            .unwrap_or_else(|_| PathBuf::from("."))
            .join(p)
    };
    lexical_normal(&abs)
}

fn copy_entry(out: &mut Table, member: &Entry) {
    out.set_with_span(member.key.clone(), member.val.clone(), member.key_span);
}

fn merge_import(
    fields: &mut Table,
    target: &Table,
    import: &SchemaImport,
) -> Result<(), Vec<Diagnostic>> {
    let provide = |fields: &mut Table, member: &Entry| -> Result<(), Vec<Diagnostic>> {
        if fields.get(&member.key).is_some() {
            let first = key_span_of(fields, &member.key);
            let error = make_error_msg(
                DiagCode::InvalidSchema,
                import.span,
                format!(
                    "import of '{}' provides '{}', which is already declared",
                    import.path, member.key
                ),
            )
            .with_note(first, "already declared here");
            return Err(vec![error]);
        }
        copy_entry(fields, member);
        Ok(())
    };
    if import.names.is_empty() {
        for entry in target.iter() {
            let Some(def) = entry.val.as_table() else {
                continue;
            };
            if !is_public_field(def) {
                continue;
            }
            provide(fields, entry)?;
        }
        return Ok(());
    }
    for (i, name) in import.names.iter().enumerate() {
        let name_span = import.name_spans[i];
        let found = target.get(name);
        let def = found.and_then(|v| v.as_table());
        let Some(def) = def else {
            return Err(vec![make_error_msg(
                DiagCode::InvalidSchema,
                name_span,
                format!(
                    "import of '{}' has no field, alias, or enum '{name}'",
                    import.path
                ),
            )]);
        };
        if !is_public_field(def) {
            return Err(vec![make_error_msg(
                DiagCode::InvalidSchema,
                name_span,
                format!(
                    "field, alias, or enum '{name}' is private in '{}'; mark it 'pub' to import it",
                    import.path
                ),
            )]);
        }
        let member = target.iter().find(|e| e.key == *name).unwrap().clone();
        provide(fields, &member)?;
    }
    Ok(())
}

fn resolve_schema_imports(
    map: &mut SourceMap,
    fields: &mut Table,
    imports: &[SchemaImport],
    base: &Path,
    active: &mut Vec<(String, SourceSpan)>,
) -> Result<(), Vec<Diagnostic>> {
    for import in imports {
        let target_path = if Path::new(&import.path).is_absolute() {
            PathBuf::from(&import.path)
        } else {
            base.join(&import.path)
        };
        let normal = absolute_normal(&target_path).to_string_lossy().into_owned();
        if active.iter().any(|(p, _)| *p == normal) {
            let mut error = make_error_msg(
                DiagCode::ImportCycle,
                import.span,
                format!("cyclic schema import of '{}'", import.path),
            );
            for (_, use_span) in active.iter() {
                error = error.with_note(*use_span, "imported here");
            }
            return Err(vec![error]);
        }
        if !is_orchard_path(&target_path) {
            let error = make_error_msg(
                DiagCode::IoFailure,
                NO_SPAN,
                format!(
                    "{}: {}",
                    target_path.display(),
                    crate::source::IoError::NotOrchardFile
                ),
            )
            .with_note(import.path_span, "imported here");
            return Err(vec![error]);
        }
        let id = match map.add_file(&target_path) {
            Ok(id) => id,
            Err(e) => {
                let error = make_error_msg(
                    DiagCode::IoFailure,
                    NO_SPAN,
                    format!("{}: {e}", target_path.display()),
                )
                .with_note(import.path_span, "imported here");
                return Err(vec![error]);
            }
        };
        let text = map.get(id).unwrap().text().to_string();
        let tokens = match lex(&text, id) {
            Ok(t) => t,
            Err(e) => {
                return Err(vec![e.with_note(import.path_span, "imported here")]);
            }
        };
        let mut parsed = match parse_schema_value(&tokens) {
            Ok(p) => p,
            Err(e) => return Err(vec![e.with_note(import.path_span, "imported here")]),
        };
        let target_fields = match parsed.root.as_table_mut() {
            Some(t) => t as *mut Table,
            None => {
                let error = make_error_msg(
                    DiagCode::InvalidSchema,
                    parsed.root.span(),
                    "schema root must be a table",
                )
                .with_note(import.path_span, "imported here");
                return Err(vec![error]);
            }
        };
        // SAFETY: `target_fields` borrows from `parsed`, which outlives the
        // recursion below; `map` reallocation does not move `parsed`.
        let target_fields = unsafe { &mut *target_fields };
        active.push((normal, import.span));
        let parent = target_path
            .parent()
            .map(|p| p.to_path_buf())
            .unwrap_or_else(|| PathBuf::from(""));
        let resolved = resolve_schema_imports(map, target_fields, &parsed.imports, &parent, active);
        active.pop();
        resolved?;
        let mut expand_errors = Vec::new();
        if !expand_schema_declarations(target_fields, &mut expand_errors, false) {
            let annotated: Vec<Diagnostic> = expand_errors
                .into_iter()
                .map(|e| e.with_note(import.path_span, "imported here"))
                .collect();
            return Err(annotated);
        }
        merge_import(fields, target_fields, import)?;
    }
    Ok(())
}

// ---------------------------------------------------------------------------
// Schema builder (raw table -> Schema)
// ---------------------------------------------------------------------------

fn invalid(errors: &mut Vec<Diagnostic>, span: SourceSpan, message: String) {
    errors.push(make_error_msg(DiagCode::InvalidSchema, span, message));
}

fn is_numeric(ty: SchemaType) -> bool {
    matches!(
        ty,
        SchemaType::Integer | SchemaType::Floating | SchemaType::Number
    )
}

fn is_scalar(ty: SchemaType) -> bool {
    !matches!(ty, SchemaType::List | SchemaType::Table)
}

fn is_table_like(field: &FieldSchema) -> bool {
    field.ty == SchemaType::Table
        || (field.ty == SchemaType::List && field.element_type == Some(SchemaType::Table))
}

fn as_double(v: &Value) -> Option<f64> {
    match v {
        Value::Float(f, _) => Some(*f),
        Value::Int(i, _) => Some(*i as f64),
        _ => None,
    }
}

fn check_number_shape(v: &Value, field: &FieldSchema) -> Option<String> {
    match v {
        Value::Int(n, _) => {
            if let Some(min) = field.min.as_ref() {
                match min {
                    Value::Int(m, _) if *n < *m => {
                        return Some(format!("is below minimum {m}"));
                    }
                    Value::Float(m, _) if (*n as f64) < *m => {
                        return Some(format!("is below minimum {m}"));
                    }
                    _ => {}
                }
            }
            if let Some(max) = field.max.as_ref() {
                match max {
                    Value::Int(m, _) if *n > *m => {
                        return Some(format!("is above maximum {m}"));
                    }
                    Value::Float(m, _) if (*n as f64) > *m => {
                        return Some(format!("is above maximum {m}"));
                    }
                    _ => {}
                }
            }
            None
        }
        Value::Float(n, _) => {
            if let Some(min) = field.min.as_ref() {
                if let Some(m) = as_double(min) {
                    if *n < m {
                        return Some(format!("is below minimum {m}"));
                    }
                }
            }
            if let Some(max) = field.max.as_ref() {
                if let Some(m) = as_double(max) {
                    if *n > m {
                        return Some(format!("is above maximum {m}"));
                    }
                }
            }
            None
        }
        _ => None,
    }
}

const KNOWN_SCHEMA_KEYS: &[&str] = &[
    "type",
    "required",
    "default",
    "min",
    "max",
    "min_length",
    "max_length",
    "min_items",
    "max_items",
    "unique",
    "of",
    "one_of",
    "fields",
    "allow_unknown",
];

fn read_constraint_int(
    definition: &Table,
    key: &str,
    field_name: &str,
    errors: &mut Vec<Diagnostic>,
) -> Option<i64> {
    let v = definition.get(key)?;
    match v.as_int() {
        Some(n) => {
            if n < 0 {
                invalid(
                    errors,
                    v.span(),
                    format!("{} '{key}' must be non-negative", field_label(field_name)),
                );
                None
            } else {
                Some(n)
            }
        }
        None => {
            invalid(
                errors,
                v.span(),
                format!("{} '{key}' must be an int", field_label(field_name)),
            );
            None
        }
    }
}

fn check_scalar_shape(v: &Value, field: &FieldSchema) -> Option<String> {
    if !matches_type(field.ty, v.kind()) {
        return Some(format!(
            "expected {}, found {}",
            schema_type_name(field.ty),
            crate::type_name(v.kind())
        ));
    }
    if field.ty == SchemaType::Str || field.ty == SchemaType::Timestamp {
        let length = v.as_string().unwrap().len() as i64;
        if let Some(min) = field.min_length {
            if length < min {
                return Some(format!("is shorter than minimum length {min}"));
            }
        }
        if let Some(max) = field.max_length {
            if length > max {
                return Some(format!("is longer than maximum length {max}"));
            }
        }
        if field.ty == SchemaType::Timestamp
            && !crate::timestamp::is_valid_timestamp(v.as_string().unwrap())
        {
            return Some("is not a valid RFC 3339 timestamp".to_string());
        }
    }
    if field.ty == SchemaType::Number {
        return check_number_shape(v, field);
    }
    if field.ty == SchemaType::Integer {
        let number = v.as_int().unwrap();
        if let Some(min) = field.min.as_ref().and_then(|m| m.as_int()) {
            if number < min {
                return Some(format!("is below minimum {min}"));
            }
        }
        if let Some(max) = field.max.as_ref().and_then(|m| m.as_int()) {
            if number > max {
                return Some(format!("is above maximum {max}"));
            }
        }
    }
    if field.ty == SchemaType::Floating {
        let number = v.as_float().unwrap();
        if let Some(min) = field.min.as_ref().and_then(as_double) {
            if number < min {
                return Some(format!("is below minimum {min}"));
            }
        }
        if let Some(max) = field.max.as_ref().and_then(as_double) {
            if number > max {
                return Some(format!("is above maximum {max}"));
            }
        }
    }
    None
}

fn check_value_shape(v: &Value, field: &FieldSchema) -> Option<String> {
    if !matches_type(field.ty, v.kind()) {
        return Some(format!(
            "expected {}, found {}",
            schema_type_name(field.ty),
            crate::type_name(v.kind())
        ));
    }
    if field.ty == SchemaType::List {
        let items = v.as_list().unwrap();
        let count = items.len() as i64;
        if let Some(min) = field.min_items {
            if count < min {
                return Some(format!("has fewer than minimum items {min}"));
            }
        }
        if let Some(max) = field.max_items {
            if count > max {
                return Some(format!("has more than maximum items {max}"));
            }
        }
        if field.unique {
            for i in 0..items.len() {
                for j in (i + 1)..items.len() {
                    if items[i] == items[j] {
                        return Some("contains duplicate items".to_string());
                    }
                }
            }
        }
        if let Some(el) = field.element_type {
            for (i, item) in items.iter().enumerate() {
                let mut element = FieldSchema::named(field.name.clone(), el);
                if let Some(why) = check_scalar_shape(item, &element) {
                    element.name = field.name.clone();
                    return Some(format!("list item {i} {why}"));
                }
            }
        }
        return None;
    }
    if field.ty == SchemaType::Table {
        return None;
    }
    check_scalar_shape(v, field)
}

fn contains_value(values: &[Value], needle: &Value) -> bool {
    values.iter().any(|v| v == needle)
}

fn build_fields(definitions: &Table, errors: &mut Vec<Diagnostic>, depth: i32) -> Vec<FieldSchema> {
    let mut fields = Vec::new();
    if depth > MAX_SCHEMA_DEPTH {
        invalid(errors, NO_SPAN, "schema nesting is too deep".to_string());
        return fields;
    }
    for entry in definitions.iter() {
        let Some(definition) = entry.val.as_table() else {
            invalid(
                errors,
                entry.val.span(),
                format!("{} definition must be a table", field_label(&entry.key)),
            );
            continue;
        };
        if let Some(field) =
            build_field(&entry.key, span_of_entry(entry), definition, errors, depth)
        {
            fields.push(field);
        }
    }
    fields
}

#[allow(clippy::too_many_lines)]
fn build_field(
    name: &str,
    span: SourceSpan,
    definition: &Table,
    errors: &mut Vec<Diagnostic>,
    depth: i32,
) -> Option<FieldSchema> {
    let mut field = FieldSchema::named(name.to_string(), SchemaType::Str);
    field.span = span;

    for entry in definition.iter() {
        if !KNOWN_SCHEMA_KEYS.contains(&entry.key.as_str()) {
            invalid(
                errors,
                span_of_entry(entry),
                format!("{} has unknown key '{}'", field_label(name), entry.key),
            );
        }
    }

    let type_value = match definition.get("type") {
        Some(v) => v,
        None => {
            invalid(
                errors,
                span,
                format!("{} requires a 'type'", field_label(name)),
            );
            return None;
        }
    };
    let Some(type_text) = type_value.as_string() else {
        invalid(
            errors,
            type_value.span(),
            format!("{} 'type' must be a string", field_label(name)),
        );
        return None;
    };
    let Some(ty) = parse_schema_type(type_text) else {
        invalid(
            errors,
            type_value.span(),
            format!("{} has unknown type '{type_text}'", field_label(name)),
        );
        return None;
    };
    field.ty = ty;

    if let Some(required) = definition.get("required") {
        match required.as_bool() {
            Some(b) => field.required = b,
            None => invalid(
                errors,
                required.span(),
                format!("{} 'required' must be a bool", field_label(name)),
            ),
        }
    }
    if let Some(allow_unknown) = definition.get("allow_unknown") {
        match allow_unknown.as_bool() {
            Some(b) => field.allow_unknown = b,
            None => invalid(
                errors,
                allow_unknown.span(),
                format!("{} 'allow_unknown' must be a bool", field_label(name)),
            ),
        }
    }
    if let Some(d) = definition.get("default") {
        field.default_value = Some(d.clone());
    }
    if let Some(m) = definition.get("min") {
        field.min = Some(m.clone());
    }
    if let Some(m) = definition.get("max") {
        field.max = Some(m.clone());
    }
    if (field.min.is_some() || field.max.is_some()) && !is_numeric(field.ty) {
        invalid(
            errors,
            span,
            format!(
                "{} 'min' and 'max' are only valid for numeric fields",
                field_label(name)
            ),
        );
    }
    match field.ty {
        SchemaType::Integer => {
            if let Some(min) = &field.min {
                if min.as_int().is_none() {
                    invalid(
                        errors,
                        min.span(),
                        format!("{} 'min' must be an int", field_label(name)),
                    );
                }
            }
            if let Some(max) = &field.max {
                if max.as_int().is_none() {
                    invalid(
                        errors,
                        max.span(),
                        format!("{} 'max' must be an int", field_label(name)),
                    );
                }
            }
            if let (Some(Value::Int(lo, _)), Some(Value::Int(hi, _))) =
                (field.min.as_ref(), field.max.as_ref())
            {
                if lo > hi {
                    invalid(
                        errors,
                        span,
                        format!("{} has min greater than max", field_label(name)),
                    );
                }
            }
        }
        SchemaType::Floating | SchemaType::Number => {
            let has_min = field.min.as_ref().and_then(as_double);
            let has_max = field.max.as_ref().and_then(as_double);
            if let Some(min) = field.min.as_ref() {
                if has_min.is_none() {
                    invalid(
                        errors,
                        min.span(),
                        format!("{} 'min' must be numeric", field_label(name)),
                    );
                }
            }
            if let Some(max) = field.max.as_ref() {
                if has_max.is_none() {
                    invalid(
                        errors,
                        max.span(),
                        format!("{} 'max' must be numeric", field_label(name)),
                    );
                }
            }
            if let (Some(lo), Some(hi)) = (has_min, has_max) {
                if lo > hi {
                    invalid(
                        errors,
                        span,
                        format!("{} has min greater than max", field_label(name)),
                    );
                }
            }
        }
        _ => {}
    }

    field.min_length = read_constraint_int(definition, "min_length", name, errors);
    field.max_length = read_constraint_int(definition, "max_length", name, errors);
    field.min_items = read_constraint_int(definition, "min_items", name, errors);
    field.max_items = read_constraint_int(definition, "max_items", name, errors);

    if (field.min_length.is_some() || field.max_length.is_some())
        && field.ty != SchemaType::Str
        && field.ty != SchemaType::Timestamp
    {
        invalid(
            errors,
            span,
            format!(
                "{} 'min_length' and 'max_length' are only valid for strings and timestamps",
                field_label(name)
            ),
        );
    }
    if (field.min_items.is_some() || field.max_items.is_some()) && field.ty != SchemaType::List {
        invalid(
            errors,
            span,
            format!(
                "{} 'min_items' and 'max_items' are only valid for lists",
                field_label(name)
            ),
        );
    }
    if let (Some(lo), Some(hi)) = (field.min_length, field.max_length) {
        if lo > hi {
            invalid(
                errors,
                span,
                format!(
                    "{} has min_length greater than max_length",
                    field_label(name)
                ),
            );
        }
    }
    if let (Some(lo), Some(hi)) = (field.min_items, field.max_items) {
        if lo > hi {
            invalid(
                errors,
                span,
                format!("{} has min_items greater than max_items", field_label(name)),
            );
        }
    }

    if let Some(unique) = definition.get("unique") {
        match unique.as_bool() {
            Some(b) => field.unique = b,
            None => invalid(
                errors,
                unique.span(),
                format!("{} 'unique' must be a bool", field_label(name)),
            ),
        }
        if field.ty != SchemaType::List {
            invalid(
                errors,
                unique.span(),
                format!("{} 'unique' is only valid for lists", field_label(name)),
            );
        }
    }

    if let Some(one_of) = definition.get("one_of") {
        match one_of.as_list() {
            None => invalid(
                errors,
                one_of.span(),
                format!("{} 'one_of' must be a list", field_label(name)),
            ),
            Some(allowed) => {
                if field.ty == SchemaType::List || field.ty == SchemaType::Table {
                    invalid(
                        errors,
                        one_of.span(),
                        format!(
                            "{} 'one_of' is only valid for scalar fields",
                            field_label(name)
                        ),
                    );
                } else if allowed.is_empty() {
                    invalid(
                        errors,
                        one_of.span(),
                        format!("{} 'one_of' must not be empty", field_label(name)),
                    );
                } else {
                    field.one_of = allowed.clone();
                }
            }
        }
    }

    if let Some(of) = definition.get("of") {
        if field.ty != SchemaType::List {
            invalid(
                errors,
                of.span(),
                format!("{} 'of' is only valid for lists", field_label(name)),
            );
        } else {
            match of.as_string() {
                None => invalid(
                    errors,
                    of.span(),
                    format!("{} 'of' must be a type string", field_label(name)),
                ),
                Some(element_name) => match parse_schema_type(element_name) {
                    None => invalid(
                        errors,
                        of.span(),
                        format!(
                            "{} has unknown list type '{element_name}'",
                            field_label(name)
                        ),
                    ),
                    Some(el) => field.element_type = Some(el),
                },
            }
        }
    }

    if field.allow_unknown && !is_table_like(&field) {
        invalid(
            errors,
            span,
            format!(
                "{} 'allow_unknown' is only valid for table fields and lists of tables",
                field_label(name)
            ),
        );
    }

    if let Some(fields_val) = definition.get("fields") {
        if !is_table_like(&field) {
            invalid(
                errors,
                fields_val.span(),
                format!(
                    "{} nested fields are only valid for table fields and lists of tables",
                    field_label(name)
                ),
            );
        } else if let Some(nested) = fields_val.as_table() {
            field.fields = build_fields(nested, errors, depth + 1);
        } else {
            invalid(
                errors,
                fields_val.span(),
                format!("{} 'fields' must be a table", field_label(name)),
            );
        }
    } else if field.ty == SchemaType::Table && !field.allow_unknown {
        invalid(
            errors,
            span,
            format!(
                "{} table fields require nested fields or 'allow_unknown'",
                field_label(name)
            ),
        );
    } else if field.ty == SchemaType::List
        && field.element_type == Some(SchemaType::Table)
        && !field.allow_unknown
    {
        invalid(
            errors,
            span,
            format!(
                "{} lists of tables require nested fields or 'allow_unknown'",
                field_label(name)
            ),
        );
    }

    if !field.one_of.is_empty() {
        for allowed in field.one_of.clone() {
            if let Some(why) = check_scalar_shape(&allowed, &field) {
                invalid(
                    errors,
                    allowed.span(),
                    format!("{} 'one_of' value {why}", field_label(name)),
                );
            }
        }
    }

    if let Some(default) = field.default_value.clone() {
        if let Some(why) = check_value_shape(&default, &field) {
            invalid(
                errors,
                default.span(),
                format!("{} default {why}", field_label(name)),
            );
        } else if is_scalar(field.ty)
            && !field.one_of.is_empty()
            && !contains_value(&field.one_of, &default)
        {
            invalid(
                errors,
                default.span(),
                format!(
                    "{} default is not one of the allowed values",
                    field_label(name)
                ),
            );
        }
    }

    Some(field)
}

fn build_schema(doc: &Value, errors: &mut Vec<Diagnostic>) -> Option<Schema> {
    let root = doc.as_table()?;
    let mut allow_unknown = false;
    let mut definitions = Table::new();
    for member in root.iter() {
        if member.key == "allow_unknown" {
            match member.val.as_bool() {
                Some(b) => allow_unknown = b,
                None => invalid(
                    errors,
                    member.val.span(),
                    "schema 'allow_unknown' must be a bool".to_string(),
                ),
            }
            continue;
        }
        copy_entry(&mut definitions, member);
    }
    Some(Schema::from_fields(
        build_fields(&definitions, errors, 0),
        allow_unknown,
        doc.span(),
    ))
}

fn finish_schema(doc: Value, mut errors: Vec<Diagnostic>) -> Result<Schema, Vec<Diagnostic>> {
    let result = build_schema(&doc, &mut errors);
    if !errors.is_empty() {
        return Err(errors);
    }
    match result {
        Some(s) => Ok(s),
        None => Err(vec![make_error_msg(
            DiagCode::InvalidSchema,
            doc.span(),
            "invalid schema",
        )]),
    }
}

// ---------------------------------------------------------------------------
// Public schema loading
// ---------------------------------------------------------------------------

fn parse_schema_tokens(map: &mut SourceMap, id: crate::FileId) -> Result<Schema, Vec<Diagnostic>> {
    let text = map
        .get(id)
        .map(|f| f.text().to_string())
        .unwrap_or_default();
    let name = map
        .get(id)
        .map(|f| f.name().to_string())
        .unwrap_or_default();
    let tokens = lex(&text, id).map_err(|e| vec![e])?;
    let mut parsed = parse_schema_value(&tokens).map_err(|e| vec![e])?;
    let fields_ptr = match parsed.root.as_table_mut() {
        Some(t) => t as *mut Table,
        None => {
            return Err(vec![make_error_msg(
                DiagCode::InvalidSchema,
                parsed.root.span(),
                "schema root must be a table",
            )]);
        }
    };
    // SAFETY: `fields_ptr` borrows from `parsed`, which outlives the import
    // resolution below; `map` growth does not move `parsed`.
    let fields = unsafe { &mut *fields_ptr };
    let self_normal = absolute_normal(Path::new(&name))
        .to_string_lossy()
        .into_owned();
    let mut active = vec![(self_normal, NO_SPAN)];
    let base: PathBuf = Path::new(&name)
        .parent()
        .map(|p| p.to_path_buf())
        .unwrap_or_default();
    resolve_schema_imports(map, fields, &parsed.imports, &base, &mut active)?;
    strip_pub_markers(fields);
    let mut expand_errors = Vec::new();
    if !expand_schema_declarations(fields, &mut expand_errors, true) {
        return Err(expand_errors);
    }
    finish_schema(parsed.root, Vec::new())
}

/// Parses schema text into a [`Schema`].
///
/// Malformed or inconsistent schemas are returned as diagnostics with
/// `invalid_schema` (and related) codes pointing into `map`.
pub fn parse_schema(
    map: &mut SourceMap,
    name: &str,
    text: String,
) -> Result<Schema, Vec<Diagnostic>> {
    let id = map.add(name.to_string(), text).map_err(|e| {
        vec![make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!("{name}: {e}"),
        )]
    })?;
    parse_schema_tokens(map, id)
}

/// Loads and parses the schema file at `path`.
///
/// The path must end in `.orchard`; schema files never take directives.
pub fn load_schema(map: &mut SourceMap, path: &Path) -> Result<Schema, Vec<Diagnostic>> {
    if !is_orchard_path(path) {
        return Err(vec![make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!(
                "{}: {}",
                path.display(),
                crate::source::IoError::NotOrchardFile
            ),
        )]);
    }
    let id = map.add_file(path).map_err(|e| {
        vec![make_error_msg(
            DiagCode::IoFailure,
            NO_SPAN,
            format!("{}: {e}", path.display()),
        )]
    })?;
    // Reject stray leading text that is not valid UTF-8? (read_to_string
    // already guarantees UTF-8.)
    let _ = read_text_file(path).map(|_| ());
    parse_schema_tokens(map, id)
}

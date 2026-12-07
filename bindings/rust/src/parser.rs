//! Grammar: token stream → [`Value`] document.
//!
//! [`parse`] handles plain documents (directives rejected);
//! [`parse_document`] additionally accepts one top-of-file directive and
//! returns it alongside the root.
//!
//! ```
//! use dotorchard::{SourceMap, lex, parse_document, DirectiveKind};
//!
//! let mut map = SourceMap::new();
//! let id = map.add("doc.orchard".to_string(), "@no-schema\n a = 1;\n".to_string()).unwrap();
//! let tokens = lex(map.get(id).unwrap().text(), id).unwrap();
//! let doc = parse_document(&tokens).unwrap();
//! assert!(matches!(doc.directive.kind, DirectiveKind::NoSchema));
//! assert_eq!(doc.root.get("a").unwrap().as_int(), Some(1));
//! ```

use crate::{
    make_error_msg, DiagCode, Diagnostic, Entry, SourceSpan, Table, Token, TokenType, Value,
};

/// Maximum table/list nesting depth accepted by the parser and writer.
///
/// Deeper inputs fail with [`DiagCode::NestingTooDeep`].
pub const MAX_NESTING_DEPTH: i32 = 128;

/// Which schema-resolution preamble a document carries.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub enum DirectiveKind {
    /// No directive; use the sibling default or fail with `missing_schema`.
    #[default]
    None,
    /// `@schema "path"`: validate against that file.
    SchemaPath,
    /// `@no-schema`: explicit opt-out; no validation.
    NoSchema,
    /// Host-defined tag such as `@cherry`; resolved by the caller.
    Custom,
}

/// Parsed top-of-file directive plus its location.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct SchemaDirective {
    /// Which directive was present ([`DirectiveKind::None`] when absent).
    pub kind: DirectiveKind,
    /// Raw schema path for [`DirectiveKind::SchemaPath`]; empty otherwise.
    pub path: String,
    /// Host-defined tag for [`DirectiveKind::Custom`] (without `@`).
    pub tag: String,
    /// Location of the directive token, for diagnostics.
    pub span: SourceSpan,
}

/// A parsed document: the data-model root plus its preamble directive.
#[derive(Debug, Clone, PartialEq)]
pub struct Document {
    /// Parsed data model; always a table at the top level.
    pub root: Value,
    /// Schema-resolution directive seen before the content, if any.
    pub directive: SchemaDirective,
}

/// Decodes the body of a string literal (without surrounding quotes).
pub fn decode_string_body(body: &str) -> String {
    let mut out = String::with_capacity(body.len());
    let bytes = body.as_bytes();
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] != b'\\' {
            // Copy the full UTF-8 char.
            let ch = body[i..].chars().next().unwrap();
            out.push(ch);
            i += ch.len_utf8();
            continue;
        }
        i += 1;
        match bytes.get(i) {
            Some(b'n') => out.push('\n'),
            Some(b't') => out.push('\t'),
            Some(b'r') => out.push('\r'),
            Some(b'0') => out.push('\0'),
            Some(_) => out.push(bytes[i] as char),
            None => break,
        }
        i += 1;
    }
    out
}

/// Decodes a full string-literal token (including quotes) into its value.
pub fn decode_string_literal(content: &str) -> String {
    if content.len() >= 2 {
        decode_string_body(&content[1..content.len() - 1])
    } else {
        String::new()
    }
}

pub(crate) struct DocParser<'a> {
    pub tokens: &'a [Token],
    pub pos: usize,
    pub depth: i32,
}

impl<'a> DocParser<'a> {
    pub fn new(tokens: &'a [Token]) -> Self {
        Self {
            tokens,
            pos: 0,
            depth: 0,
        }
    }

    pub fn curr(&self) -> &Token {
        &self.tokens[self.pos]
    }

    pub fn prev(&self) -> &Token {
        &self.tokens[self.pos - 1]
    }

    pub fn at(&self, ty: TokenType) -> bool {
        self.curr().ty == ty
    }

    pub fn take(&mut self) -> Token {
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

    pub fn fail_here(&self, code: DiagCode, expected: &str) -> Diagnostic {
        make_error_msg(
            code,
            self.curr().span,
            format!("expected {expected}, found {}", Self::describe(self.curr())),
        )
    }

    pub fn fail_after_prev(&self, code: DiagCode, msg: &str) -> Diagnostic {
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

    pub fn insert_entry(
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

    fn parse_document_entries(
        &mut self,
        out: &mut Table,
        open: Option<Token>,
    ) -> Result<(), Diagnostic> {
        loop {
            if let Some(ref open_tok) = open {
                if self.at(TokenType::RightBrace) {
                    return Ok(());
                }
                if self.at(TokenType::Eof) {
                    return Err(make_error_msg(
                        DiagCode::UnexpectedToken,
                        self.curr().span,
                        "expected '}', found end of file".to_string(),
                    )
                    .with_note(open_tok.span, "unclosed '{' opened here"));
                }
            } else if self.at(TokenType::Eof) {
                return Ok(());
            }
            self.parse_document_item(out)?;
        }
    }

    fn parse_document_item(&mut self, out: &mut Table) -> Result<(), Diagnostic> {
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
                return Err(
                    self.fail_after_prev(DiagCode::ExpectedSemicolon, "expected ';' after value")
                );
            }
            self.take();
            v
        } else if self.at(TokenType::LeftBrace) {
            self.parse_table()?
        } else {
            return Err(self.fail_here(DiagCode::UnexpectedToken, "'=' or '{' after key"));
        };
        self.insert_entry(out, key, val, key_token.span)
    }

    pub fn parse_value(&mut self) -> Result<Value, Diagnostic> {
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
            TokenType::LeftBrace => self.parse_table(),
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

    pub fn parse_table(&mut self) -> Result<Value, Diagnostic> {
        let open = self.take();
        self.depth += 1;
        let result = (|| {
            self.check_depth()?;
            let mut t = Table::new();
            self.parse_document_entries(&mut t, Some(open.clone()))?;
            let close = self.take();
            Ok(Value::Table(
                t,
                SourceSpan::new(open.span.file, open.span.begin, close.span.end),
            ))
        })();
        self.depth -= 1;
        result
    }

    pub fn parse_list(&mut self) -> Result<Value, Diagnostic> {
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

    fn parse_directive(&mut self, directive: &mut SchemaDirective) -> Result<(), Diagnostic> {
        if !self.curr().ty.is_directive() {
            return Ok(());
        }
        let tok = self.take();
        match tok.ty {
            TokenType::DirectiveSchema => {
                if !self.at(TokenType::StringLiteral) {
                    return Err(make_error_msg(
                        DiagCode::UnexpectedToken,
                        self.curr().span,
                        format!(
                            "expected a string literal after '@schema', found {}",
                            Self::describe(self.curr())
                        ),
                    ));
                }
                let path_token = self.take();
                directive.kind = DirectiveKind::SchemaPath;
                directive.path = decode_string_literal(&path_token.content);
                directive.span =
                    SourceSpan::new(tok.span.file, tok.span.begin, path_token.span.end);
            }
            TokenType::DirectiveNoSchema => {
                directive.kind = DirectiveKind::NoSchema;
                directive.span = tok.span;
            }
            TokenType::DirectiveCustom => {
                directive.kind = DirectiveKind::Custom;
                directive.tag = tok.content[1..].to_string();
                directive.span = tok.span;
                if directive.tag == "import" || directive.tag == "type" || directive.tag == "enum" {
                    return Err(make_error_msg(
                        DiagCode::UnresolvedDirective,
                        directive.span,
                        format!(
                            "@{} is only allowed in schema files; documents take @schema, @no-schema, or a host-defined @tag",
                            directive.tag
                        ),
                    ));
                }
            }
            _ => {}
        }
        if self.curr().ty.is_directive() {
            let first = tok.span;
            return Err(make_error_msg(
                DiagCode::UnexpectedToken,
                self.curr().span,
                "at most one directive is allowed per file".to_string(),
            )
            .with_note(first, "first directive appears here"));
        }
        Ok(())
    }

    fn parse_file(mut self) -> Result<Document, Diagnostic> {
        let mut directive = SchemaDirective::default();
        self.parse_directive(&mut directive)?;
        let mut root = Table::new();
        self.parse_document_entries(&mut root, None)?;
        let span = SourceSpan::new(
            self.tokens
                .first()
                .map(|t| t.span.file)
                .unwrap_or(crate::NO_FILE),
            self.tokens.first().map(|t| t.span.begin).unwrap_or(0),
            self.tokens.last().map(|t| t.span.end).unwrap_or(0),
        );
        Ok(Document {
            root: Value::Table(root, span),
            directive,
        })
    }
}

/// Parses tokens, accepting one top-of-file directive.
///
/// At most one directive line may precede the content. Directives are
/// returned in [`Document::directive`], never in [`Document::root`].
pub fn parse_document(tokens: &[Token]) -> Result<Document, Diagnostic> {
    if tokens.is_empty() {
        return Err(make_error_msg(
            DiagCode::UnexpectedToken,
            crate::NO_SPAN,
            "empty token stream",
        ));
    }
    DocParser::new(tokens).parse_file()
}

/// Parses tokens for a plain document.
///
/// A leading directive is accepted and dropped (matching the C++ `parse`):
/// use [`parse_document`] when the directive matters. A misplaced
/// directive (after content) is still an error.
pub fn parse(tokens: &[Token]) -> Result<Value, Diagnostic> {
    let doc = parse_document(tokens)?;
    Ok(doc.root)
}

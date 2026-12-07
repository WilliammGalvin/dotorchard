//! Tokenizer: raw text → [`Token`] stream.
//!
//! [`lex`] scans the whole input and returns the token list (always
//! terminated by [`TokenType::Eof`](crate::TokenType::Eof)) or the first
//! lexical [`Diagnostic`](crate::Diagnostic). Comments (`#` to end of line)
//! and whitespace are skipped.
//!
//! ```
//! use dotorchard::{SourceMap, lex};
//!
//! let mut map = SourceMap::new();
//! let id = map.add("doc.orchard".to_string(), "a = 1;\n".to_string()).unwrap();
//! let text = map.get(id).unwrap().text().to_string();
//! let tokens = lex(&text, id).unwrap();
//! assert_eq!(tokens.len(), 5); // `a`, `=`, `1`, `;`, eof
//! ```

use crate::{make_error_msg, DiagCode, Diagnostic, FileId, SourceSpan, Token, TokenType};

fn is_digit(c: u8) -> bool {
    c.is_ascii_digit()
}

fn is_alpha(c: u8) -> bool {
    c.is_ascii_alphabetic()
}

fn is_space(c: u8) -> bool {
    matches!(c, b' ' | b'\t' | b'\n' | b'\r')
}

fn is_quote(c: u8) -> bool {
    c == b'"' || c == b'\''
}

fn is_ident_start(c: u8) -> bool {
    is_alpha(c) || c == b'_'
}

fn is_ident_continue(c: u8) -> bool {
    is_ident_start(c) || is_digit(c)
}

fn is_sign(c: u8) -> bool {
    c == b'-' || c == b'+'
}

fn is_escape(c: u8) -> bool {
    matches!(c, b'n' | b't' | b'r' | b'0' | b'\\' | b'"' | b'\'')
}

fn is_directive_continue(c: u8) -> bool {
    is_alpha(c) || is_digit(c) || c == b'-' || c == b'_'
}

struct Lexer<'a> {
    source: &'a [u8],
    file: FileId,
    pos: usize,
}

impl<'a> Lexer<'a> {
    fn at_end(&self) -> bool {
        self.pos >= self.source.len()
    }

    fn peek(&self, ahead: usize) -> u8 {
        *self.source.get(self.pos + ahead).unwrap_or(&0)
    }

    fn span(&self, begin: usize, end: usize) -> SourceSpan {
        SourceSpan::new(self.file, begin as u32, end as u32)
    }

    fn fail(&self, code: DiagCode, begin: usize, end: usize) -> Diagnostic {
        make_error_msg(code, self.span(begin, end), code.default_message())
    }

    fn fail_msg(&self, code: DiagCode, begin: usize, end: usize, msg: String) -> Diagnostic {
        make_error_msg(code, self.span(begin, end), msg)
    }

    fn skip_ws_and_comments(&mut self) {
        while !self.at_end() {
            let c = self.peek(0);
            if c == b'#' {
                while !self.at_end() && self.peek(0) != b'\n' {
                    self.pos += 1;
                }
            } else if is_space(c) {
                self.pos += 1;
            } else {
                break;
            }
        }
    }

    fn lex_symbol(&mut self) -> Result<Token, Diagnostic> {
        let begin = self.pos;
        let ty = match self.peek(0) {
            b'=' => TokenType::Equals,
            b':' => TokenType::Colon,
            b'?' => TokenType::Question,
            b';' => TokenType::SemiColon,
            b',' => TokenType::Comma,
            b'{' => TokenType::LeftBrace,
            b'}' => TokenType::RightBrace,
            b'[' => TokenType::LeftBracket,
            b']' => TokenType::RightBracket,
            _ => return Err(self.fail(DiagCode::UnexpectedCharacter, begin, begin + 1)),
        };
        self.pos += 1;
        Ok(Token {
            ty,
            content: self.source[begin..self.pos]
                .iter()
                .map(|&b| b as char)
                .collect(),
            span: self.span(begin, self.pos),
        })
    }

    fn lex_ident(&mut self) -> Token {
        let begin = self.pos;
        while !self.at_end() && is_ident_continue(self.peek(0)) {
            self.pos += 1;
        }
        Token {
            ty: TokenType::Identifier,
            content: String::from_utf8_lossy(&self.source[begin..self.pos]).into_owned(),
            span: self.span(begin, self.pos),
        }
    }

    fn lex_directive(&mut self) -> Result<Token, Diagnostic> {
        let begin = self.pos;
        self.pos += 1; // '@'
        let word_begin = self.pos;
        while !self.at_end() && is_directive_continue(self.peek(0)) {
            self.pos += 1;
        }
        let word = String::from_utf8_lossy(&self.source[word_begin..self.pos]).into_owned();
        let ty = if word == "schema" {
            TokenType::DirectiveSchema
        } else if word == "no-schema" {
            TokenType::DirectiveNoSchema
        } else if !word.is_empty() && is_ident_start(self.source[word_begin]) {
            TokenType::DirectiveCustom
        } else {
            let raw: String = String::from_utf8_lossy(&self.source[begin..self.pos]).into_owned();
            return Err(self.fail_msg(
                DiagCode::UnexpectedCharacter,
                begin,
                self.pos,
                format!("invalid directive '{raw}': a tag must start with a letter or '_'"),
            ));
        };
        Ok(Token {
            ty,
            content: String::from_utf8_lossy(&self.source[begin..self.pos]).into_owned(),
            span: self.span(begin, self.pos),
        })
    }

    fn lex_string(&mut self) -> Result<Token, Diagnostic> {
        let begin = self.pos;
        let quote = self.peek(0);
        self.pos += 1;
        while !self.at_end() {
            let c = self.peek(0);
            if c == quote {
                self.pos += 1;
                return Ok(Token {
                    ty: TokenType::StringLiteral,
                    content: String::from_utf8_lossy(&self.source[begin..self.pos]).into_owned(),
                    span: self.span(begin, self.pos),
                });
            }
            if c == b'\n' {
                return Err(self.fail(DiagCode::NewlineInString, begin, self.pos));
            }
            if c == b'\\' {
                let esc = self.pos;
                self.pos += 1;
                if !is_escape(self.peek(0)) {
                    let end = (self.pos + 1).min(self.source.len());
                    return Err(self.fail(DiagCode::InvalidEscape, esc, end));
                }
            }
            self.pos += 1;
        }
        Err(self.fail(DiagCode::UnterminatedString, begin, self.pos))
    }

    fn lex_number(&mut self) -> Result<Token, Diagnostic> {
        let begin = self.pos;
        let mut is_float = false;
        if is_sign(self.peek(0)) {
            self.pos += 1;
        }
        while !self.at_end() && is_digit(self.peek(0)) {
            self.pos += 1;
        }
        if self.peek(0) == b'.' && is_digit(self.peek(1)) {
            is_float = true;
            self.pos += 1;
            while !self.at_end() && is_digit(self.peek(0)) {
                self.pos += 1;
            }
        }
        if self.peek(0) == b'e' || self.peek(0) == b'E' {
            let mut i = 1usize;
            if is_sign(self.peek(i)) {
                i += 1;
            }
            if !is_digit(self.peek(i)) {
                while !self.at_end() && is_ident_continue(self.peek(0)) {
                    self.pos += 1;
                }
                return Err(self.fail(DiagCode::MalformedNumber, begin, self.pos));
            }
            is_float = true;
            self.pos += i;
            while !self.at_end() && is_digit(self.peek(0)) {
                self.pos += 1;
            }
        }
        if !self.at_end() && is_ident_continue(self.peek(0)) {
            while !self.at_end() && is_ident_continue(self.peek(0)) {
                self.pos += 1;
            }
            return Err(self.fail(DiagCode::MalformedNumber, begin, self.pos));
        }
        Ok(Token {
            ty: if is_float {
                TokenType::FloatLiteral
            } else {
                TokenType::IntegerLiteral
            },
            content: String::from_utf8_lossy(&self.source[begin..self.pos]).into_owned(),
            span: self.span(begin, self.pos),
        })
    }

    fn lex_next(&mut self) -> Result<Token, Diagnostic> {
        let c = self.peek(0);
        if c == b'@' {
            return self.lex_directive();
        }
        if is_quote(c) {
            return self.lex_string();
        }
        if is_digit(c) || (is_sign(c) && is_digit(self.peek(1))) {
            return self.lex_number();
        }
        if !self.at_end() && is_ident_start(c) {
            return Ok(self.lex_ident());
        }
        self.lex_symbol()
    }
}

/// Scans the whole input and returns all tokens including the final `eof`,
/// or the first lexical error.
pub fn lex(source: &str, file: FileId) -> Result<Vec<Token>, Diagnostic> {
    let mut lx = Lexer {
        source: source.as_bytes(),
        file,
        pos: 0,
    };
    let mut tokens = Vec::new();
    loop {
        lx.skip_ws_and_comments();
        if lx.at_end() {
            break;
        }
        let tok = lx.lex_next()?;
        tokens.push(tok);
    }
    let end = source.len();
    tokens.push(Token {
        ty: TokenType::Eof,
        content: String::new(),
        span: SourceSpan::new(file, end as u32, end as u32),
    });
    Ok(tokens)
}

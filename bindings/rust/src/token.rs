//! Lexer token kinds and the [`Token`] type.
//!
//! The lexer skips whitespace and `#` comments and produces a stream of
//! tokens terminated by [`TokenType::Eof`]. String literals keep their
//! quotes and escapes; unescaping happens in the parser.

use crate::SourceSpan;

/// Kind of one lexer [`Token`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TokenType {
    /// Bare identifier (`[A-Za-z_][A-Za-z0-9_]*`); keys and keywords.
    Identifier,
    /// Signed 64-bit integer literal (`42`, `-7`, `+3`).
    IntegerLiteral,
    /// Floating-point literal (`0.75`, `-2.5e3`); always contains `.`/`e`.
    FloatLiteral,
    /// Quoted string literal, including quotes and escapes.
    StringLiteral,
    /// `=` separating a key from its value.
    Equals,
    /// `:` separating a field name from its type in schemas.
    Colon,
    /// `?` marking an optional schema field (`type?`).
    Question,
    /// `;` terminating a `key = value` entry.
    SemiColon,
    /// `,` separating list items (trailing comma allowed).
    Comma,
    /// `{` opening a table or section.
    LeftBrace,
    /// `}` closing a table or section.
    RightBrace,
    /// `[` opening a list.
    LeftBracket,
    /// `]` closing a list.
    RightBracket,
    /// Top-of-file `@schema "path"` directive.
    DirectiveSchema,
    /// Top-of-file `@no-schema` directive.
    DirectiveNoSchema,
    /// Top-of-file host-defined directive tag (`@cherry`).
    DirectiveCustom,
    /// End of input; always the final token.
    Eof,
}

impl TokenType {
    /// Stable snake_case name of the token kind.
    pub fn name(self) -> &'static str {
        match self {
            TokenType::Identifier => "identifier",
            TokenType::IntegerLiteral => "integer_literal",
            TokenType::FloatLiteral => "float_literal",
            TokenType::StringLiteral => "string_literal",
            TokenType::Equals => "equals",
            TokenType::Colon => "colon",
            TokenType::Question => "question",
            TokenType::SemiColon => "semi_colon",
            TokenType::Comma => "comma",
            TokenType::LeftBrace => "left_brace",
            TokenType::RightBrace => "right_brace",
            TokenType::LeftBracket => "left_bracket",
            TokenType::RightBracket => "right_bracket",
            TokenType::DirectiveSchema => "directive_schema",
            TokenType::DirectiveNoSchema => "directive_no_schema",
            TokenType::DirectiveCustom => "directive_custom",
            TokenType::Eof => "eof",
        }
    }

    /// True for the three directive kinds.
    pub fn is_directive(self) -> bool {
        matches!(
            self,
            TokenType::DirectiveSchema | TokenType::DirectiveNoSchema | TokenType::DirectiveCustom
        )
    }
}

/// One lexical unit: kind, source text, and location.
///
/// `content` borrows from the lexed source (for a string literal it
/// includes the quotes and escapes; unescaping happens in the parser).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Token {
    /// What kind of text this token holds.
    pub ty: TokenType,
    /// Raw source text of the token.
    pub content: String,
    /// Location of the token in its source file.
    pub span: SourceSpan,
}

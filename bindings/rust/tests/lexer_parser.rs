//! Lexer and parser unit tests.

use dotorchard::{
    decode_string_literal, lex, parse_document, DiagCode, DirectiveKind, SourceMap, ValueType,
};

fn lex_ok(text: &str) -> (SourceMap, Vec<dotorchard::Token>) {
    let mut map = SourceMap::new();
    let id = map
        .add("test.orchard".to_string(), text.to_string())
        .unwrap();
    let text_owned = map.get(id).unwrap().text().to_string();
    let tokens = lex(&text_owned, id).unwrap();
    (map, tokens)
}

#[test]
fn lexes_basic_entries() {
    let (_map, tokens) = lex_ok("a = 1;\n");
    let kinds: Vec<_> = tokens.iter().map(|t| t.ty).collect();
    assert_eq!(
        kinds,
        vec![
            dotorchard::TokenType::Identifier,
            dotorchard::TokenType::Equals,
            dotorchard::TokenType::IntegerLiteral,
            dotorchard::TokenType::SemiColon,
            dotorchard::TokenType::Eof,
        ]
    );
    assert_eq!(tokens[0].content, "a");
    assert_eq!(tokens[2].content, "1");
}

#[test]
fn lexer_skips_comments_and_whitespace() {
    let (_map, tokens) = lex_ok("# header\n  a\t=\n#c\n1; # trailing");
    assert_eq!(tokens.len(), 5); // a, =, 1, ;, eof
    assert_eq!(tokens[0].content, "a");
    assert_eq!(tokens[3].ty, dotorchard::TokenType::SemiColon);
}

#[test]
fn lexes_numbers_and_strings() {
    let (_map, tokens) = lex_ok("a = -7; b = +3; c = 0.75; d = -2.5e3; e = \"x\"; f = 'y';");
    let kinds: Vec<_> = tokens.iter().map(|t| t.ty).collect();
    use dotorchard::TokenType::*;
    assert_eq!(
        kinds,
        vec![
            Identifier,
            Equals,
            IntegerLiteral,
            SemiColon,
            Identifier,
            Equals,
            IntegerLiteral,
            SemiColon,
            Identifier,
            Equals,
            FloatLiteral,
            SemiColon,
            Identifier,
            Equals,
            FloatLiteral,
            SemiColon,
            Identifier,
            Equals,
            StringLiteral,
            SemiColon,
            Identifier,
            Equals,
            StringLiteral,
            SemiColon,
            Eof,
        ]
    );
}

#[test]
fn lexer_rejects_unexpected_character() {
    let mut map = SourceMap::new();
    let id = map.add("t".to_string(), "a = @;".to_string()).unwrap();
    let text = map.get(id).unwrap().text().to_string();
    let err = lex(&text, id).unwrap_err();
    assert_eq!(err.code, DiagCode::UnexpectedCharacter);
}

#[test]
fn lexer_rejects_unterminated_string() {
    let mut map = SourceMap::new();
    let id = map.add("t".to_string(), "a = \"oops;".to_string()).unwrap();
    let text = map.get(id).unwrap().text().to_string();
    let err = lex(&text, id).unwrap_err();
    assert_eq!(err.code, DiagCode::UnterminatedString);
}

#[test]
fn lexer_rejects_newline_in_string() {
    let mut map = SourceMap::new();
    let id = map
        .add("t".to_string(), "a = \"oops\n\";".to_string())
        .unwrap();
    let text = map.get(id).unwrap().text().to_string();
    let err = lex(&text, id).unwrap_err();
    assert_eq!(err.code, DiagCode::NewlineInString);
}

#[test]
fn lexer_rejects_invalid_escape() {
    let mut map = SourceMap::new();
    let id = map
        .add("t".to_string(), "a = \"\\q\";".to_string())
        .unwrap();
    let text = map.get(id).unwrap().text().to_string();
    let err = lex(&text, id).unwrap_err();
    assert_eq!(err.code, DiagCode::InvalidEscape);
}

#[test]
fn lexer_rejects_malformed_number() {
    for text in ["a = 12abc;", "a = 1e;", "a = 1e+;"] {
        let mut map = SourceMap::new();
        let id = map.add("t".to_string(), text.to_string()).unwrap();
        let owned = map.get(id).unwrap().text().to_string();
        let err = lex(&owned, id).unwrap_err();
        assert_eq!(err.code, DiagCode::MalformedNumber, "{text}");
    }
}

#[test]
fn lexer_directives() {
    let (_map, tokens) = lex_ok("@schema \"a.schema.orchard\"\na = 1;");
    assert_eq!(tokens[0].ty, dotorchard::TokenType::DirectiveSchema);
    let (_map, tokens) = lex_ok("@no-schema\na = 1;");
    assert_eq!(tokens[0].ty, dotorchard::TokenType::DirectiveNoSchema);
    let (_map, tokens) = lex_ok("@cherry\na = 1;");
    assert_eq!(tokens[0].ty, dotorchard::TokenType::DirectiveCustom);
    assert_eq!(tokens[0].content, "@cherry");
}

#[test]
fn lexer_rejects_invalid_directive() {
    let mut map = SourceMap::new();
    let id = map
        .add("t".to_string(), "@-bad\na = 1;".to_string())
        .unwrap();
    let owned = map.get(id).unwrap().text().to_string();
    let err = lex(&owned, id).unwrap_err();
    assert_eq!(err.code, DiagCode::UnexpectedCharacter);
}

#[test]
fn parses_simple_document() {
    let (_map, tokens) = lex_ok("b = 1; a = 2;\n");
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::None);
    assert_eq!(doc.root.get("b").unwrap().as_int(), Some(1));
    assert_eq!(doc.root.get("a").unwrap().as_int(), Some(2));
    // Insertion order is preserved.
    let keys: Vec<_> = doc
        .root
        .as_table()
        .unwrap()
        .iter()
        .map(|e| &e.key)
        .collect();
    assert_eq!(keys, vec!["b", "a"]);
}

#[test]
fn parses_all_scalar_types() {
    let (_map, tokens) = lex_ok(
        "s = \"hi\"; i = -7; f = 0.75; e = -2.5e3; t = true; g = false; l = [1, 2,]; m = { }; n { x = 1; }",
    );
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.root.get("s").unwrap().as_string().unwrap(), "hi");
    assert_eq!(doc.root.get("i").unwrap().as_int(), Some(-7));
    assert_eq!(doc.root.get("f").unwrap().kind(), ValueType::Floating);
    assert_eq!(doc.root.get("e").unwrap().kind(), ValueType::Floating);
    assert_eq!(doc.root.get("t").unwrap().as_bool(), Some(true));
    assert_eq!(doc.root.get("g").unwrap().as_bool(), Some(false));
    assert_eq!(doc.root.get("l").unwrap().as_list().unwrap().len(), 2);
    assert!(doc.root.get("m").unwrap().as_table().unwrap().is_empty());
    assert_eq!(
        doc.root.get("n").unwrap().get("x").unwrap().as_int(),
        Some(1)
    );
}

#[test]
fn parses_string_escapes() {
    assert_eq!(
        decode_string_literal("\"a\\nb\\t\\r\\0\\\\\\\"\\'\""),
        "a\nb\t\r\0\\\"'"
    );
    let (_map, tokens) = lex_ok("s = \"a\\nb\";");
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.root.get("s").unwrap().as_string().unwrap(), "a\nb");
}

#[test]
fn rejects_duplicate_key_with_note() {
    let (_map, tokens) = lex_ok("a = 1; a = 2;");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::DuplicateKey);
    assert_eq!(err.notes.len(), 1);
    assert_eq!(err.notes[0].message, "first defined here");
}

#[test]
fn rejects_missing_semicolon() {
    let (_map, tokens) = lex_ok("a = 1");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::ExpectedSemicolon);
}

#[test]
fn rejects_stray_brace() {
    let (_map, tokens) = lex_ok("}");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::UnexpectedToken);
}

#[test]
fn rejects_missing_value() {
    let (_map, tokens) = lex_ok("a = ;");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::ExpectedValue);
}

#[test]
fn rejects_integer_overflow() {
    let (_map, tokens) = lex_ok("a = 9223372036854775808;");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::IntegerOverflow);
    // i64::MIN is fine.
    let (_map, tokens) = lex_ok("a = -9223372036854775808;");
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.root.get("a").unwrap().as_int(), Some(i64::MIN));
}

#[test]
fn rejects_float_out_of_range() {
    let (_map, tokens) = lex_ok("a = 1e999;");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::FloatOutOfRange);
}

#[test]
fn rejects_deep_nesting() {
    let mut text = String::new();
    for _ in 0..140 {
        text.push_str("a { ");
    }
    text.push_str("x = 1;");
    for _ in 0..140 {
        text.push_str(" }");
    }
    let mut map = SourceMap::new();
    let id = map.add("deep".to_string(), text).unwrap();
    let owned = map.get(id).unwrap().text().to_string();
    let tokens = lex(&owned, id).unwrap();
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::NestingTooDeep);
}

#[test]
fn parses_directives() {
    let (_map, tokens) = lex_ok("@schema \"s/a.schema.orchard\"\na = 1;");
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::SchemaPath);
    assert_eq!(doc.directive.path, "s/a.schema.orchard");
    // The directive never leaks into the data model.
    assert!(doc.root.get("@schema").is_none());
    assert_eq!(doc.root.as_table().unwrap().len(), 1);

    let (_map, tokens) = lex_ok("@no-schema\na = 1;");
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::NoSchema);

    let (_map, tokens) = lex_ok("@cherry\na = 1;");
    let doc = parse_document(&tokens).unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::Custom);
    assert_eq!(doc.directive.tag, "cherry");
}

#[test]
fn rejects_second_directive() {
    let mut map = SourceMap::new();
    // Two directives: the parser sees directive tokens back to back.
    let id = map
        .add("t".to_string(), "@no-schema @no-schema\na = 1;".to_string())
        .unwrap();
    let owned = map.get(id).unwrap().text().to_string();
    let tokens = lex(&owned, id).unwrap();
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::UnexpectedToken);
}

#[test]
fn rejects_misplaced_directive() {
    let (_map, tokens) = lex_ok("a = 1;\n@no-schema\n");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::UnexpectedToken);
}

#[test]
fn document_import_directive_is_unresolved() {
    let (_map, tokens) = lex_ok("@import \"x.schema.orchard\"\na = 1;");
    let err = parse_document(&tokens).unwrap_err();
    assert_eq!(err.code, DiagCode::UnresolvedDirective);
}

#[test]
fn spans_cover_source_text() {
    let (map, tokens) = lex_ok("ab = 1;");
    let doc = parse_document(&tokens).unwrap();
    let file = map.get(doc.root.span().file).unwrap();
    assert_eq!(file.slice_span(doc.root.span()), "ab = 1;");
    let val = doc.root.get("ab").unwrap();
    assert_eq!(file.slice_span(val.span()), "1");
}

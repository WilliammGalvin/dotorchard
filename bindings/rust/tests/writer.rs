//! Writer and round-trip tests.

use dotorchard::{
    lex, parse_document, parse_string, write, write_document, DiagCode, DirectiveKind,
    SchemaDirective, SourceMap, Table, Value, WriteOptions,
};

fn parse(text: &str) -> (SourceMap, Value) {
    let mut map = SourceMap::new();
    let parsed = parse_string(&mut map, "test.orchard", text.to_string()).unwrap();
    let root = parsed.root;
    (map, root)
}

#[test]
fn writes_simple_document() {
    let mut t = Table::new();
    t.set("name".to_string(), Value::string("cherry"));
    t.set("opt_level".to_string(), Value::int(2));
    let text = write(
        &Value::Table(t, dotorchard::NO_SPAN),
        &WriteOptions::default(),
    )
    .unwrap();
    assert_eq!(text, "name = \"cherry\";\nopt_level = 2;\n");
}

#[test]
fn writes_table_shorthand() {
    let (_map, root) = parse("target { cpu = \"x\"; }\n");
    let text = write(&root, &WriteOptions::default()).unwrap();
    assert_eq!(text, "target {\n  cpu = \"x\";\n}\n");
}

#[test]
fn writes_empty_containers() {
    let (_map, root) = parse("a = []; b { } c = {};\n");
    let text = write(&root, &WriteOptions::default()).unwrap();
    assert_eq!(text, "a = [];\nb { }\nc { }\n");
}

#[test]
fn writes_inline_and_expanded_lists() {
    let (_map, root) = parse("a = [1, 2];\n");
    let text = write(&root, &WriteOptions::default()).unwrap();
    assert_eq!(text, "a = [1, 2];\n");

    // A long scalar list expands one item per line.
    let mut items = Vec::new();
    for i in 0..40 {
        items.push(Value::int(i));
    }
    let mut t = Table::new();
    t.set("big".to_string(), Value::list(items));
    let text = write(
        &Value::Table(t, dotorchard::NO_SPAN),
        &WriteOptions::default(),
    )
    .unwrap();
    assert!(text.starts_with("big = [\n  0,\n"));
    assert!(text.ends_with("];\n"));

    // Lists of tables always expand.
    let (_map, root) = parse("deps = [ { name = \"a\"; }, ];\n");
    let text = write(&root, &WriteOptions::default()).unwrap();
    assert!(text.contains("deps = [\n"));
}

#[test]
fn writes_escapes_and_floats() {
    let mut t = Table::new();
    t.set("s".to_string(), Value::string("a\nb\t\"q\"\\"));
    t.set("f".to_string(), Value::float(0.75));
    t.set("n".to_string(), Value::float(2.0));
    t.set("b".to_string(), Value::bool(true));
    let text = write(
        &Value::Table(t, dotorchard::NO_SPAN),
        &WriteOptions::default(),
    )
    .unwrap();
    assert!(text.contains("s = \"a\\nb\\t\\\"q\\\"\\\\\";\n"), "{text}");
    assert!(text.contains("f = 0.75;\n"), "{text}");
    assert!(text.contains("n = 2.0;\n"), "{text}");
    assert!(text.contains("b = true;\n"), "{text}");
}

#[test]
fn rejects_invalid_key() {
    let mut t = Table::new();
    t.set("not a key".to_string(), Value::int(1));
    let err = write(
        &Value::Table(t, dotorchard::NO_SPAN),
        &WriteOptions::default(),
    )
    .unwrap_err();
    assert_eq!(err.code, DiagCode::InvalidKey);
}

#[test]
fn rejects_non_finite_float() {
    for v in [f64::NAN, f64::INFINITY, f64::NEG_INFINITY] {
        let mut t = Table::new();
        t.set("f".to_string(), Value::float(v));
        let err = write(
            &Value::Table(t, dotorchard::NO_SPAN),
            &WriteOptions::default(),
        )
        .unwrap_err();
        assert_eq!(err.code, DiagCode::NonFiniteFloat);
    }
}

#[test]
fn rejects_non_table_root() {
    let err = write(&Value::int(1), &WriteOptions::default()).unwrap_err();
    assert_eq!(err.code, DiagCode::RootNotTable);
}

#[test]
fn rejects_deep_nesting_on_write() {
    let mut v = Value::int(1);
    for _ in 0..140 {
        let mut t = Table::new();
        t.set("a".to_string(), v);
        v = Value::Table(t, dotorchard::NO_SPAN);
    }
    let err = write(&v, &WriteOptions::default()).unwrap_err();
    assert_eq!(err.code, DiagCode::NestingTooDeep);
}

#[test]
fn writes_directive_prefixes() {
    let mut t = Table::new();
    t.set("a".to_string(), Value::int(1));
    let root = Value::Table(t, dotorchard::NO_SPAN);
    let opts = WriteOptions::default();

    let none = SchemaDirective::default();
    assert_eq!(write_document(&none, &root, &opts).unwrap(), "a = 1;\n");

    let schema_path = SchemaDirective {
        kind: DirectiveKind::SchemaPath,
        path: "s/v.schema.orchard".to_string(),
        ..Default::default()
    };
    assert_eq!(
        write_document(&schema_path, &root, &opts).unwrap(),
        "@schema \"s/v.schema.orchard\"\n\na = 1;\n"
    );

    let no_schema = SchemaDirective {
        kind: DirectiveKind::NoSchema,
        ..Default::default()
    };
    assert_eq!(
        write_document(&no_schema, &root, &opts).unwrap(),
        "@no-schema\n\na = 1;\n"
    );

    let custom = SchemaDirective {
        kind: DirectiveKind::Custom,
        tag: "cherry".to_string(),
        ..Default::default()
    };
    assert_eq!(
        write_document(&custom, &root, &opts).unwrap(),
        "@cherry\n\na = 1;\n"
    );
}

#[test]
fn round_trips_fixtures() {
    for name in [
        "all_types",
        "cherry",
        "empty",
        "list_of_tables",
        "nested_blocks",
    ] {
        let path = format!("../../tests/valid/{name}.orchard");
        let text = std::fs::read_to_string(&path).unwrap();
        let mut map = SourceMap::new();
        let id = map.add(path.clone(), text).unwrap();
        let owned = map.get(id).unwrap().text().to_string();
        let tokens = lex(&owned, id).unwrap();
        let doc = parse_document(&tokens).unwrap();
        let out = write(&doc.root, &WriteOptions::default()).unwrap();
        // Parsing the output yields an equal value.
        let mut map2 = SourceMap::new();
        let id2 = map2.add("rt".to_string(), out).unwrap();
        let owned2 = map2.get(id2).unwrap().text().to_string();
        let tokens2 = lex(&owned2, id2).unwrap();
        let doc2 = parse_document(&tokens2).unwrap();
        assert_eq!(doc.root, doc2.root, "{name}");
    }
}

#[test]
fn write_output_reloads_through_load() {
    use dotorchard::{load_string, SourceMap};
    let (_map, root) = parse("name = \"cherry\";\nversion = 1;\n");
    let directive = SchemaDirective {
        kind: DirectiveKind::NoSchema,
        ..Default::default()
    };
    let text = write_document(&directive, &root, &WriteOptions::default()).unwrap();
    let mut map = SourceMap::new();
    let doc = load_string(&mut map, "rt.orchard", &text).unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::NoSchema);
    assert_eq!(doc.root().get("version").unwrap().as_int(), Some(1));
}

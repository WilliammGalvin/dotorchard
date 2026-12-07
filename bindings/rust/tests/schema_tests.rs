//! Schema parsing, validation, directives, imports, and timestamps.

use dotorchard::{
    apply_defaults, has_errors, load_schema, load_string, load_string_with_resolver, parse_schema,
    parse_string, render_all, validate, DiagCode, DirectiveKind, Schema, SourceMap,
};
use std::path::Path;

fn schema_of(text: &str) -> (SourceMap, Schema) {
    let mut map = SourceMap::new();
    let schema = parse_schema(&mut map, "test.schema.orchard", text.to_string())
        .unwrap_or_else(|e| panic!("schema failed: {}", render_all(&e, &map)));
    (map, schema)
}

fn doc_of(map: &mut SourceMap, text: &str) -> dotorchard::Value {
    // Raw parse (no validation); directives are dropped.
    parse_string(map, "test.orchard", text.to_string())
        .unwrap()
        .root
}

#[test]
fn parses_required_and_optional_fields() {
    let (_map, schema) = schema_of("version: int;\nopt: int?;\n");
    assert_eq!(schema.fields().len(), 2);
    let v = schema.find("version").unwrap();
    assert!(v.required);
    assert!(!schema.find("opt").unwrap().required);
}

#[test]
fn applies_defaults() {
    let (mut smap, schema) = schema_of("opt_level: int? { min = 0; max = 3; default = 2; }\n");
    let mut doc = doc_of(&mut smap, "");
    apply_defaults(&mut doc, &schema);
    assert!(validate(&doc, &schema).is_empty());
    assert_eq!(doc.get("opt_level").unwrap().as_int(), Some(2));
}

#[test]
fn does_not_overwrite_existing_values() {
    let (mut smap, schema) = schema_of("opt: int? { default = 2; }\n");
    let mut doc = doc_of(&mut smap, "opt = 5;\n");
    apply_defaults(&mut doc, &schema);
    assert_eq!(doc.get("opt").unwrap().as_int(), Some(5));
}

#[test]
fn reports_type_mismatch_and_unknown_key() {
    let (mut smap, schema) = schema_of("version: int;\n");
    let doc = doc_of(&mut smap, "version = 1.0;\nopt_levle = 3;\n");
    let errors = validate(&doc, &schema);
    assert_eq!(errors.len(), 2);
    assert_eq!(errors[0].code, DiagCode::TypeMismatch);
    assert!(errors[0].message.contains("'version'"));
    assert_eq!(errors[1].code, DiagCode::UnknownKey);
    assert!(errors[1].message.contains("opt_levle"));
}

#[test]
fn reports_missing_required_key() {
    let (mut smap, schema) = schema_of("name: string;\n");
    let doc = doc_of(&mut smap, "");
    let errors = validate(&doc, &schema);
    assert_eq!(errors.len(), 1);
    assert_eq!(errors[0].code, DiagCode::MissingKey);
    assert!(errors[0].message.contains("missing required key 'name'"));
}

#[test]
fn optional_without_default_may_be_absent() {
    let (mut smap, schema) = schema_of("name: string?;\n");
    let doc = doc_of(&mut smap, "");
    assert!(validate(&doc, &schema).is_empty());
}

#[test]
fn checks_numeric_bounds() {
    let (mut smap, schema) = schema_of("v: int { min = 0; max = 3; }\n");
    for (text, ok) in [("v = 2;", true), ("v = -1;", false), ("v = 4;", false)] {
        let doc = doc_of(&mut smap, text);
        let errors = validate(&doc, &schema);
        assert_eq!(errors.is_empty(), ok, "{text}");
        if !ok {
            assert_eq!(errors[0].code, DiagCode::OutOfRange);
        }
    }
    // Float bounds.
    let (mut smap, schema) = schema_of("r: float { min = 0.0; max = 1.0; }\n");
    let doc = doc_of(&mut smap, "r = 1.5;");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::OutOfRange);
    // `number` accepts both.
    let (mut smap, schema) = schema_of("n: number { min = 0; max = 10; }\n");
    for text in ["n = 3;", "n = 3.5;"] {
        let doc = doc_of(&mut smap, text);
        assert!(validate(&doc, &schema).is_empty(), "{text}");
    }
    let doc = doc_of(&mut smap, "n = 11;");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::OutOfRange);
    // `int` rejects floats and vice versa.
    let (mut smap, schema) = schema_of("v: int;\n");
    let doc = doc_of(&mut smap, "v = 1.0;");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::TypeMismatch);
}

#[test]
fn checks_string_lengths() {
    let (mut smap, schema) = schema_of("s: string { min_length = 2; max_length = 4; }\n");
    let doc = doc_of(&mut smap, "s = \"ab\";");
    assert!(validate(&doc, &schema).is_empty());
    let doc = doc_of(&mut smap, "s = \"a\";");
    let errors = validate(&doc, &schema);
    assert_eq!(errors[0].code, DiagCode::OutOfRange);
    assert!(errors[0].message.contains("shorter than minimum length"));
    let doc = doc_of(&mut smap, "s = \"abcde\";");
    let errors = validate(&doc, &schema);
    assert_eq!(errors[0].code, DiagCode::OutOfRange);
    assert!(errors[0].message.contains("longer than maximum length"));
}

#[test]
fn checks_list_constraints() {
    let (mut smap, schema) =
        schema_of("l: list { of = \"string\"; min_items = 1; max_items = 3; unique = true; }\n");
    let doc = doc_of(&mut smap, "l = [\"a\", \"b\"];");
    assert!(validate(&doc, &schema).is_empty());
    let doc = doc_of(&mut smap, "l = [];");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::OutOfRange);
    let doc = doc_of(&mut smap, "l = [\"a\", \"a\"];");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::DuplicateItem);
    let doc = doc_of(&mut smap, "l = [\"a\", 1];");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::TypeMismatch);
    let doc = doc_of(&mut smap, "l = [\"a\", \"b\", \"c\", \"d\"];");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::OutOfRange);
}

#[test]
fn checks_one_of() {
    let (mut smap, schema) = schema_of("mode: string { one_of = [\"a\", \"b\"]; }\n");
    let doc = doc_of(&mut smap, "mode = \"a\";");
    assert!(validate(&doc, &schema).is_empty());
    let doc = doc_of(&mut smap, "mode = \"z\";");
    let errors = validate(&doc, &schema);
    assert_eq!(errors[0].code, DiagCode::NotOneOf);
}

#[test]
fn checks_nested_tables_and_lists_of_tables() {
    let (mut smap, schema) = schema_of(
        "target: table { cpu: string; flags: list? { of = \"string\"; } }\n\
         deps: list? { of = \"table\"; name: string; }\n",
    );
    let doc = doc_of(
        &mut smap,
        "target { cpu = \"x\"; }\ndeps = [ { name = \"a\"; }, ];\n",
    );
    assert!(validate(&doc, &schema).is_empty());
    let doc = doc_of(&mut smap, "target { cpu = 1; }\n");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::TypeMismatch);
    let doc = doc_of(&mut smap, "target { cpu = \"x\"; unknown = 1; }\n");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::UnknownKey);
    // Nested defaults are applied inside tables and list items.
    let (mut smap, schema) = schema_of(
        "t: table { v: int? { default = 3; } }\nitems: list? { of = \"table\"; v: int? { default = 4; } }\n",
    );
    let mut doc = doc_of(&mut smap, "t { }\nitems = [ { }, ];\n");
    apply_defaults(&mut doc, &schema);
    assert!(validate(&doc, &schema).is_empty());
    assert_eq!(doc.get("t").unwrap().get("v").unwrap().as_int(), Some(3));
    assert_eq!(
        doc.get("items").unwrap().as_list().unwrap()[0]
            .get("v")
            .unwrap()
            .as_int(),
        Some(4)
    );
}

#[test]
fn checks_allow_unknown() {
    let (mut smap, schema) = schema_of("t: table { allow_unknown = true; a: int; }\n");
    let doc = doc_of(&mut smap, "t { a = 1; extra = 2; }\n");
    assert!(validate(&doc, &schema).is_empty());
    // File-level allow_unknown.
    let (mut smap, schema) = schema_of("allow_unknown = true;\na: int;\n");
    let doc = doc_of(&mut smap, "a = 1; extra = 2;\n");
    assert!(validate(&doc, &schema).is_empty());
}

#[test]
fn rejects_invalid_schemas() {
    // Unknown type.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "a: frobnicate;\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // min on a string.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "a: string { min = 1; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // Table without fields or allow_unknown.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "t: table;\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // one_of on a list.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "l: list { one_of = [1]; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // Default of the wrong type.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "a: int { default = \"x\"; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // min greater than max.
    let mut map = SourceMap::new();
    let err =
        parse_schema(&mut map, "s", "a: int { min = 5; max = 1; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // of on a non-list.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "a: int { of = \"string\"; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // Unknown constraint key.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "a: int { bogus = 1; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // The `fields` wrapper was removed.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "fields { a: int; }\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
}

#[test]
fn supports_aliases_and_enums() {
    let (mut smap, schema) = schema_of(
        "@type port int { min = 1; max = 100; }\n\
         @enum level { low, high }\n\
         p: port;\n\
         l: level;\n",
    );
    let doc = doc_of(&mut smap, "p = 50;\nl = \"low\";\n");
    assert!(validate(&doc, &schema).is_empty());
    let doc = doc_of(&mut smap, "p = 500;\n");
    let errors = validate(&doc, &schema);
    assert!(errors.iter().any(|d| d.code == DiagCode::OutOfRange));
    assert!(has_errors(&errors));
    let doc = doc_of(&mut smap, "l = \"mid\";\n");
    let errors = validate(&doc, &schema);
    assert!(errors.iter().any(|d| d.code == DiagCode::NotOneOf));
}

#[test]
fn alias_field_wins_per_key() {
    let (mut smap, schema) = schema_of(
        "@type port int { min = 1; max = 100; default = 5; }\n\
         p: port { max = 10; }\n",
    );
    // max is overridden at the use site; min/default come from the alias.
    let doc = doc_of(&mut smap, "p = 50;\n");
    let errors = validate(&doc, &schema);
    assert!(errors.iter().any(|d| d.code == DiagCode::OutOfRange));
    let mut doc = doc_of(&mut smap, "");
    apply_defaults(&mut doc, &schema);
    assert_eq!(doc.get("p").unwrap().as_int(), Some(5));
}

#[test]
fn alias_chains_resolve() {
    let (mut smap, schema) = schema_of(
        "@type a int { min = 1; }\n@type b a { max = 10; }\n\
         v: b;\n",
    );
    let doc = doc_of(&mut smap, "v = 5;\n");
    assert!(validate(&doc, &schema).is_empty());
}

#[test]
fn rejects_alias_cycles_and_unknown_bases() {
    let mut map = SourceMap::new();
    let err =
        parse_schema(&mut map, "s", "@type a b;\n@type b a;\nv: a;\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "@type a nosuch;\nv: a;\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // Builtin names cannot be redeclared.
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "@type int string;\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "@enum string { a };\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    // Combining an enum type with an explicit one_of is an error.
    let mut map = SourceMap::new();
    let err = parse_schema(
        &mut map,
        "s",
        "@enum e { a, b }\nv: e { one_of = [\"a\"]; }\n".to_string(),
    )
    .unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
}

#[test]
fn checks_timestamps() {
    let (mut smap, schema) = schema_of("t: timestamp;\n");
    for good in [
        "t = \"2026-01-02T03:04:05Z\";",
        "t = \"2026-01-02t03:04:05z\";",
        "t = \"2024-02-29T00:00:00+02:00\";",
        "t = \"2026-01-02T03:04:05.123456789Z\";",
        "t = \"2026-01-02T03:04:05-05:30\";",
    ] {
        let doc = doc_of(&mut smap, good);
        assert!(validate(&doc, &schema).is_empty(), "{good}");
    }
    for bad in [
        "t = \"2026-13-02T03:04:05Z\";",
        "t = \"2023-02-29T00:00:00Z\";",
        "t = \"2026-01-02 03:04:05Z\";",
        "t = \"2026-01-02T24:00:00Z\";",
        "t = \"2026-01-02T03:04:05\";",
        "t = \"not a date\";",
        "t = \"2026-01-02T03:04:05.\";",
    ] {
        let doc = doc_of(&mut smap, bad);
        let errors = validate(&doc, &schema);
        assert_eq!(errors.len(), 1, "{bad}");
        assert_eq!(errors[0].code, DiagCode::InvalidTimestamp, "{bad}");
    }
    // Non-strings fail with type_mismatch.
    let doc = doc_of(&mut smap, "t = 42;");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::TypeMismatch);
    // Length constraints apply to timestamps too.
    let (mut smap, schema) = schema_of("t: timestamp { min_length = 100; }\n");
    let doc = doc_of(&mut smap, "t = \"2026-01-02T03:04:05Z\";");
    assert_eq!(validate(&doc, &schema)[0].code, DiagCode::OutOfRange);
}

#[test]
fn checks_directive_in_schema() {
    let mut map = SourceMap::new();
    let err = parse_schema(&mut map, "s", "@no-schema\na: int;\n".to_string()).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::DirectiveInSchema));
}

#[test]
fn loads_schema_from_file() {
    let mut map = SourceMap::new();
    let schema = load_schema(
        &mut map,
        Path::new("../../tests/schema/project.schema.orchard"),
    )
    .unwrap_or_else(|e| panic!("load_schema failed: {}", render_all(&e, &map)));
    assert!(schema.find("name").unwrap().required);
    assert!(!schema.find("count").unwrap().required);
}

#[test]
fn validates_fixtures_against_project_schema() {
    let mut map = SourceMap::new();
    let schema = load_schema(
        &mut map,
        Path::new("../../tests/schema/project.schema.orchard"),
    )
    .unwrap_or_else(|e| panic!("load_schema failed: {}", render_all(&e, &map)));
    // missing_required.orchard lacks `name`.
    let mut vmap = SourceMap::new();
    let doc = parse_string(
        &mut vmap,
        "missing_required.orchard",
        std::fs::read_to_string("../../tests/schema/missing_required.orchard").unwrap(),
    )
    .unwrap()
    .root;
    let errors = validate(&doc, &schema);
    assert!(errors.iter().any(|d| d.code == DiagCode::MissingKey));
    // type_mismatch.orchard has a bad `name`.
    let mut vmap = SourceMap::new();
    let doc = parse_string(
        &mut vmap,
        "type_mismatch.orchard",
        std::fs::read_to_string("../../tests/schema/type_mismatch.orchard").unwrap(),
    )
    .unwrap()
    .root;
    let errors = validate(&doc, &schema);
    assert!(errors.iter().any(|d| d.code == DiagCode::TypeMismatch));
}

#[test]
fn directive_none_needs_sibling_or_fails() {
    let mut map = SourceMap::new();
    let err = load_string(&mut map, "doc.orchard", "a = 1;\n").unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::MissingSchema));
}

#[test]
fn no_schema_skips_validation() {
    let mut map = SourceMap::new();
    let doc = load_string(
        &mut map,
        "doc.orchard",
        "@no-schema\nanything = [1, \"x\"];",
    )
    .unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::NoSchema);
    assert!(doc.warnings.is_empty());
    assert_eq!(
        doc.contents
            .get("anything")
            .unwrap()
            .as_list()
            .unwrap()
            .len(),
        2
    );
}

#[test]
fn unresolved_custom_directive_fails_closed() {
    let mut map = SourceMap::new();
    let err = load_string(&mut map, "doc.orchard", "@cherry\na = 1;").unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::UnresolvedDirective));
}

#[test]
fn contained_tag_reports_removal() {
    let mut map = SourceMap::new();
    let err = load_string(&mut map, "doc.orchard", "@contained\na = 1;").unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::UnresolvedDirective));
    assert!(err[0].message.contains("2.0.0"));
}

#[test]
fn custom_resolver_links_schema() {
    let mut map = SourceMap::new();
    let schema = parse_schema(&mut map, "s", "a: int;\n".to_string()).unwrap();
    let owned = schema;
    let doc = load_string_with_resolver(
        &mut map,
        "doc.orchard",
        "@cherry\na = 1;",
        &move |tag, _path| {
            assert_eq!(tag, "cherry");
            Ok(Some(owned.clone()))
        },
    )
    .unwrap();
    assert_eq!(doc.directive.kind, DirectiveKind::Custom);
    assert_eq!(doc.directive.tag, "cherry");
    // Declined tags fail with unresolved_directive.
    let mut map = SourceMap::new();
    let err =
        load_string_with_resolver(&mut map, "doc.orchard", "@cherry\na = 1;", &|_, _| Ok(None))
            .unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::UnresolvedDirective));
    // Host errors propagate.
    let mut map = SourceMap::new();
    let err = load_string_with_resolver(&mut map, "doc.orchard", "@cherry\na = 1;", &|_, _| {
        Err(vec![dotorchard::make_error_msg(
            DiagCode::UnknownKey,
            dotorchard::NO_SPAN,
            "host says no",
        )])
    })
    .unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::UnknownKey));
}

#[test]
fn import_cycle_is_reported() {
    let dir = std::env::temp_dir().join(format!("dotorchard-cycle-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    std::fs::write(
        dir.join("a.schema.orchard"),
        "@import \"b.schema.orchard\";\nx: int;\n",
    )
    .unwrap();
    std::fs::write(
        dir.join("b.schema.orchard"),
        "@import \"a.schema.orchard\";\ny: int;\n",
    )
    .unwrap();
    let mut map = SourceMap::new();
    let err = load_schema(&mut map, &dir.join("a.schema.orchard")).unwrap_err();
    assert!(
        err.iter().any(|d| d.code == DiagCode::ImportCycle),
        "{}",
        render_all(&err, &map)
    );
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn import_collision_is_an_error() {
    let dir = std::env::temp_dir().join(format!("dotorchard-collide-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    std::fs::write(dir.join("base.schema.orchard"), "pub x: int;\n").unwrap();
    std::fs::write(
        dir.join("top.schema.orchard"),
        "@import \"base.schema.orchard\";\nx: int;\n",
    )
    .unwrap();
    let mut map = SourceMap::new();
    let err = load_schema(&mut map, &dir.join("top.schema.orchard")).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn private_imports_are_rejected() {
    let dir = std::env::temp_dir().join(format!("dotorchard-priv-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    std::fs::write(dir.join("base.schema.orchard"), "x: int;\n").unwrap();
    std::fs::write(
        dir.join("top.schema.orchard"),
        "@import { x } from \"base.schema.orchard\";\n",
    )
    .unwrap();
    let mut map = SourceMap::new();
    let err = load_schema(&mut map, &dir.join("top.schema.orchard")).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::InvalidSchema));
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn selective_and_transitive_imports_work() {
    let dir = std::env::temp_dir().join(format!("dotorchard-sel-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    std::fs::write(
        dir.join("base.schema.orchard"),
        "pub a: int;\ntext: string;\n",
    )
    .unwrap();
    std::fs::write(
        dir.join("mid.schema.orchard"),
        "@import { a } from \"base.schema.orchard\";\npub @type small int { min = 0; max = 9; }\npub b: small;\n",
    )
    .unwrap();
    std::fs::write(
        dir.join("top.schema.orchard"),
        "@import \"mid.schema.orchard\";\n",
    )
    .unwrap();
    let mut map = SourceMap::new();
    let schema = load_schema(&mut map, &dir.join("top.schema.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    // Full import takes only pub members of mid (a travelled through it).
    assert!(schema.find("a").is_some());
    assert!(schema.find("b").is_some());
    assert!(schema.find("text").is_none());
    let mut vmap = SourceMap::new();
    let doc = parse_string(&mut vmap, "d", "a = 1;\nb = 5;".to_string())
        .unwrap()
        .root;
    assert!(validate(&doc, &schema).is_empty());
    let _ = std::fs::remove_dir_all(&dir);
}

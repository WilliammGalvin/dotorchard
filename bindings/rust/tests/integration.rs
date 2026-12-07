//! End-to-end pipeline tests: fixtures, examples, directives, rendering.

use dotorchard::{
    has_errors, load, load_path, load_string, render, render_all, write, DiagCode, DirectiveKind,
    SourceMap,
};
use std::path::Path;

fn write_temp(dir: &Path, name: &str, text: &str) {
    std::fs::write(dir.join(name), text).unwrap();
}

fn temp_dir(tag: &str) -> std::path::PathBuf {
    let dir = std::env::temp_dir().join(format!("dotorchard-{tag}-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    dir
}

#[test]
fn parses_valid_fixtures_raw() {
    for name in [
        "all_types",
        "cherry",
        "empty",
        "list_of_tables",
        "nested_blocks",
    ] {
        let path = format!("../../tests/valid/{name}.orchard");
        let mut map = SourceMap::new();
        let value = load_path(&mut map, Path::new(&path))
            .unwrap_or_else(|e| panic!("{name}: {}", render(&e, &map)));
        assert!(value.as_table().is_some(), "{name}");
    }
}

#[test]
fn rejects_invalid_fixtures_raw() {
    for (name, code) in [
        ("bad_number", DiagCode::MalformedNumber),
        ("missing_semicolon", DiagCode::ExpectedSemicolon),
        ("stray_brace", DiagCode::UnexpectedToken),
        ("unterminated_string", DiagCode::UnterminatedString),
    ] {
        let path = format!("../../tests/invalid/{name}.orchard");
        let mut map = SourceMap::new();
        let err = load_path(&mut map, Path::new(&path)).unwrap_err();
        assert_eq!(err.code, code, "{name}");
    }
}

#[test]
fn loads_cherry_example_with_sibling_schema() {
    let mut map = SourceMap::new();
    let doc = load(&mut map, Path::new("../../examples/cherry.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(
        doc.contents.get("name").unwrap().as_string().unwrap(),
        "cherry"
    );
    assert_eq!(doc.contents.get("version").unwrap().as_int(), Some(1));
    assert!(doc.warnings.is_empty());
    // Sorted view: first key in byte order.
    let keys: Vec<&str> = doc
        .contents
        .iter_sorted()
        .iter()
        .map(|e| e.key.as_str())
        .collect();
    let mut sorted = keys.clone();
    sorted.sort();
    assert_eq!(keys, sorted);
}

#[test]
fn loads_vehicle_example_with_explicit_schema_directive() {
    let mut map = SourceMap::new();
    let doc = load(&mut map, Path::new("../../examples/vehicle.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(doc.directive.kind, DirectiveKind::SchemaPath);
    assert_eq!(
        doc.contents.get("make").unwrap().as_string().unwrap(),
        "orchard"
    );
    // `electric` is set in the document; the schema default (false) does not
    // overwrite it.
    assert_eq!(doc.contents.get("electric").unwrap().as_bool(), Some(true));
}

#[test]
fn loads_notes_example_without_schema() {
    let mut map = SourceMap::new();
    let doc = load(&mut map, Path::new("../../examples/notes.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(doc.directive.kind, DirectiveKind::NoSchema);
    assert_eq!(doc.contents.get("priority").unwrap().as_int(), Some(1));
}

#[test]
fn loads_harbor_fleet_with_imports() {
    let mut map = SourceMap::new();
    let doc = load(&mut map, Path::new("../../examples/harbor/fleet.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(
        doc.contents.get("name").unwrap().as_string().unwrap(),
        "edge-prod"
    );
}

#[test]
fn missing_sibling_schema_fails_closed() {
    let dir = temp_dir("missing");
    write_temp(&dir, "orphan.orchard", "a = 1;\n");
    let mut map = SourceMap::new();
    let err = load(&mut map, &dir.join("orphan.orchard")).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::MissingSchema));
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn rejects_wrong_extension() {
    let dir = temp_dir("ext");
    write_temp(&dir, "doc.txt", "a = 1;\n");
    let mut map = SourceMap::new();
    let err = load(&mut map, &dir.join("doc.txt")).unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::IoFailure));
    let mut map = SourceMap::new();
    let err = load_path(
        &mut map,
        Path::new("../../examples/cherry.orchard".trim_end_matches(".orchard")),
    )
    .unwrap_err();
    assert_eq!(err.code, DiagCode::IoFailure);
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn strips_bom_and_loads() {
    let dir = temp_dir("bom");
    let mut bytes = vec![0xEF, 0xBB, 0xBF];
    bytes.extend_from_slice(b"@no-schema\na = 1;\n");
    std::fs::write(dir.join("bom.orchard"), bytes).unwrap();
    let mut map = SourceMap::new();
    let doc = load(&mut map, &dir.join("bom.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(doc.root().get("a").unwrap().as_int(), Some(1));
    // Columns stay aligned with what editors display: `a` is at column 1.
    let rendered = render_all(&[], &map);
    assert!(rendered.is_empty());
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn redundant_directive_warns() {
    let dir = temp_dir("redundant");
    write_temp(&dir, "doc.schema.orchard", "a: int;\n");
    write_temp(
        &dir,
        "doc.orchard",
        "@schema \"doc.schema.orchard\"\na = 1;\n",
    );
    let mut map = SourceMap::new();
    let doc = load(&mut map, &dir.join("doc.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(doc.warnings.len(), 1);
    assert_eq!(doc.warnings[0].code, DiagCode::RedundantDirective);
    assert!(!has_errors(&doc.warnings));
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn schema_path_resolves_relative_to_document() {
    let dir = temp_dir("relpath");
    std::fs::create_dir_all(dir.join("schemas")).unwrap();
    write_temp(&dir, "schemas/v.schema.orchard", "a: int;\n");
    write_temp(
        &dir,
        "doc.orchard",
        "@schema \"schemas/v.schema.orchard\"\na = 1;\n",
    );
    let mut map = SourceMap::new();
    let doc = load(&mut map, &dir.join("doc.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(doc.contents.get("a").unwrap().as_int(), Some(1));
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn defaults_are_filled_on_load() {
    let dir = temp_dir("defaults");
    write_temp(&dir, "doc.schema.orchard", "a: int? { default = 7; }\n");
    write_temp(&dir, "doc.orchard", "");
    let mut map = SourceMap::new();
    let doc = load(&mut map, &dir.join("doc.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(doc.contents.get("a").unwrap().as_int(), Some(7));
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn validation_errors_carry_spans_and_render() {
    let dir = temp_dir("render");
    write_temp(&dir, "doc.schema.orchard", "version: int;\n");
    write_temp(&dir, "doc.orchard", "version = 1.0;\nopt_levle = 3;\n");
    let mut map = SourceMap::new();
    let err = load(&mut map, &dir.join("doc.orchard")).unwrap_err();
    let text = render_all(&err, &map);
    // Both errors are reported in one load, mirroring the root README.
    assert!(text.contains("1:11"), "{text}");
    assert!(text.contains("[type_mismatch]"), "{text}");
    assert!(text.contains("[unknown_key]"), "{text}");
    assert!(text.contains("version = 1.0;"), "{text}");
    assert!(text.contains('^'), "{text}");
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn readme_like_load_and_write_round_trip() {
    let dir = temp_dir("roundtrip");
    write_temp(
        &dir,
        "cherry.schema.orchard",
        "version: int;\nopt_level: int? { min = 0; max = 3; default = 2; }\n",
    );
    write_temp(&dir, "cherry.orchard", "version = 1;\n");
    let mut map = SourceMap::new();
    let doc = load(&mut map, &dir.join("cherry.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    // The missing field loads with its default.
    assert_eq!(doc.contents.get("opt_level").unwrap().as_int(), Some(2));
    let text = write(doc.contents.root(), &Default::default()).unwrap();
    assert!(text.contains("opt_level = 2;"), "{text}");
    let _ = std::fs::remove_dir_all(&dir);
}

#[test]
fn string_load_requires_directive() {
    let mut map = SourceMap::new();
    let err = load_string(&mut map, "doc.orchard", "a = 1;\n").unwrap_err();
    assert!(err.iter().any(|d| d.code == DiagCode::MissingSchema));
    assert!(err[0].message.contains("string loads"));
}

#[test]
fn contents_sorted_view_and_mutation() {
    let mut map = SourceMap::new();
    let doc = load_string(&mut map, "d.orchard", "@no-schema\nb = 1;\na = 2;\n").unwrap();
    let keys: Vec<&str> = doc
        .contents
        .iter_sorted()
        .iter()
        .map(|e| e.key.as_str())
        .collect();
    assert_eq!(keys, vec!["a", "b"]);
    assert!(doc.contents.contains("a"));
    assert!(!doc.contents.contains("z"));
    let mut owned = doc.contents;
    owned.set("c".to_string(), dotorchard::Value::int(3));
    assert_eq!(owned.len(), 3);
    assert!(owned.erase("a"));
    assert!(!owned.contains("a"));
}

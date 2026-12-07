//! Mirrors the crate README examples so they are compiled and run.

use dotorchard::{
    apply_defaults, load, load_string, parse_schema, parse_string, render_all, validate, SourceMap,
};
use std::path::Path;

#[test]
fn readme_quick_start() {
    let mut map = SourceMap::new();
    let text = "@no-schema\nname = \"cherry\";\nversion = 1;\n";
    let doc = load_string(&mut map, "cherry.orchard", text).unwrap();
    assert_eq!(
        doc.contents.get("name").unwrap().as_string().unwrap(),
        "cherry"
    );
    assert!(render_all(&doc.warnings, &map).is_empty());
}

#[test]
fn readme_cherry_with_sibling_schema() {
    let mut map = SourceMap::new();
    match load(&mut map, Path::new("../../examples/cherry.orchard")) {
        Ok(doc) => {
            let name = doc.contents.get("name").unwrap();
            assert_eq!(name.as_string().unwrap(), "cherry");
        }
        Err(errors) => panic!("{}", render_all(&errors, &map)),
    }
}

#[test]
fn readme_schema_example() {
    let mut map = SourceMap::new();
    let schema_src = "version: int;\nopt_level: int? { min = 0; max = 3; default = 2; }\n";
    let schema = parse_schema(&mut map, "cherry.schema.orchard", schema_src.to_string())
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));

    let mut doc = load_string(&mut map, "cherry.orchard", "@no-schema\nversion = 1;\n").unwrap();
    apply_defaults(doc.contents.root_mut(), &schema);
    assert_eq!(doc.contents.get("opt_level").unwrap().as_int(), Some(2));
}

#[test]
fn readme_error_rendering() {
    let mut map = SourceMap::new();
    let schema = parse_schema(
        &mut map,
        "cherry.schema.orchard",
        "version: int;\n".to_string(),
    )
    .unwrap();
    let doc = parse_string(&mut map, "cherry.orchard", "version = 1.0;\n".to_string())
        .unwrap()
        .root;
    let errors = validate(&doc, &schema);
    assert!(!errors.is_empty());
    let text = render_all(&errors, &map);
    assert!(text.contains("[type_mismatch]"));
}

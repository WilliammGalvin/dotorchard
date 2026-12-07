//! Typed conversion, `load_model`, and codegen tests.

use dotorchard::{
    default_root_name, generate_rust, load_model, load_model_all_string,
    load_model_all_string_with_resolver, load_model_string, load_model_string_with_resolver,
    load_model_with_resolver, load_schema, parse_schema, render_all, CodegenOptions, DiagCode,
    Diagnostic, FromValue, SourceMap, Table, TableBuilder, TableReader, ToValue, Value,
};
use std::collections::BTreeMap;
use std::path::PathBuf;
use std::process::Command;

fn temp_dir(tag: &str) -> PathBuf {
    let dir = std::env::temp_dir().join(format!("dotorchard-conv-{tag}-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&dir);
    std::fs::create_dir_all(&dir).unwrap();
    dir
}

fn table_of(pairs: Vec<(&str, Value)>) -> Value {
    let mut t = Table::new();
    for (k, v) in pairs {
        t.set(k.to_string(), v);
    }
    Value::table(t)
}

#[derive(Debug, Default, PartialEq)]
struct ServerCfg {
    host: String,
    port: Option<i64>,
}

impl FromValue for ServerCfg {
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        let mut reader = TableReader::new(v);
        let mut out = Self::default();
        reader.required("host", &mut out.host);
        reader.optional_opt("port", &mut out.port);
        reader.finish(out)
    }

    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        let mut reader = TableReader::new(v);
        let mut out = Self::default();
        reader.required("host", &mut out.host);
        reader.optional_opt("port", &mut out.port);
        reader.finish_all(out)
    }
}

#[test]
fn scalar_from_value_impls() {
    assert!(bool::from_value(&Value::bool(true)).unwrap());
    assert_eq!(
        bool::from_value(&Value::int(1)).unwrap_err().code,
        DiagCode::TypeMismatch
    );
    assert_eq!(
        String::from_value(&Value::string("hi")).unwrap(),
        "hi".to_string()
    );
    assert_eq!(
        String::from_value(&Value::int(1)).unwrap_err().code,
        DiagCode::TypeMismatch
    );
    assert_eq!(i8::from_value(&Value::int(-8)).unwrap(), -8);
    assert_eq!(i16::from_value(&Value::int(300)).unwrap(), 300);
    assert_eq!(i32::from_value(&Value::int(-1)).unwrap(), -1);
    assert_eq!(i64::from_value(&Value::int(9)).unwrap(), 9);
    assert_eq!(i128::from_value(&Value::int(9)).unwrap(), 9);
    assert_eq!(u8::from_value(&Value::int(255)).unwrap(), 255);
    assert_eq!(u16::from_value(&Value::int(1000)).unwrap(), 1000);
    assert_eq!(u32::from_value(&Value::int(70000)).unwrap(), 70000);
    assert_eq!(
        i32::from_value(&Value::float(1.5)).unwrap_err().code,
        DiagCode::TypeMismatch
    );
    assert_eq!(Value::from_value(&Value::int(3)).unwrap(), Value::int(3));
    let items = vec![Value::int(1), Value::int(2)];
    assert_eq!(
        Vec::<i64>::from_value(&Value::list(items)).unwrap(),
        vec![1, 2]
    );
    assert_eq!(
        Vec::<i64>::from_value(&Value::int(1)).unwrap_err().code,
        DiagCode::TypeMismatch
    );
    assert_eq!(Option::<i64>::from_value(&Value::int(1)).unwrap(), Some(1));
    let m = BTreeMap::<String, i64>::from_value(&table_of(vec![("b", Value::int(2))])).unwrap();
    assert_eq!(m["b"], 2);
    assert_eq!(
        BTreeMap::<String, i64>::from_value(&Value::int(1))
            .unwrap_err()
            .code,
        DiagCode::TypeMismatch
    );
}

#[test]
fn int_out_of_range_names_destination_range() {
    let err = u8::from_value(&Value::int(300)).unwrap_err();
    assert_eq!(err.code, DiagCode::OutOfRange);
    assert_eq!(err.message, "integer 300 is outside 0..255");

    let err = i8::from_value(&Value::int(200)).unwrap_err();
    assert_eq!(err.code, DiagCode::OutOfRange);
    assert_eq!(err.message, "integer 200 is outside -128..127");

    let err = u16::from_value(&Value::int(-1)).unwrap_err();
    assert_eq!(err.code, DiagCode::OutOfRange);
    assert!(err.message.contains("-1 is outside 0..65535"));
}

#[test]
fn float_promotes_int_and_rejects_bool() {
    assert_eq!(f64::from_value(&Value::int(2)).unwrap(), 2.0);
    assert_eq!(f32::from_value(&Value::int(2)).unwrap(), 2.0);
    assert_eq!(f64::from_value(&Value::float(1.5)).unwrap(), 1.5);
    assert_eq!(
        f64::from_value(&Value::bool(true)).unwrap_err().code,
        DiagCode::TypeMismatch
    );
    assert_eq!(
        f32::from_value(&Value::bool(false)).unwrap_err().code,
        DiagCode::TypeMismatch
    );
}

#[test]
fn vec_and_map_aggregate_with_from_value_all() {
    let v = Value::list(vec![Value::string("a"), Value::string("b")]);
    let errs = Vec::<i64>::from_value_all(&v).unwrap_err();
    assert_eq!(errs.len(), 2);
    assert!(errs.iter().all(|e| e.code == DiagCode::TypeMismatch));

    let single = Vec::<i64>::from_value(&v).unwrap_err();
    assert_eq!(single.code, DiagCode::TypeMismatch);

    let v = table_of(vec![("a", Value::string("x")), ("b", Value::string("y"))]);
    let errs = BTreeMap::<String, i64>::from_value_all(&v).unwrap_err();
    assert_eq!(errs.len(), 2);
}

#[test]
fn table_reader_required_reports_missing_key() {
    let v = table_of(vec![("host", Value::string("h"))]);
    let mut reader = TableReader::new(&v);
    let mut port = 0i64;
    reader.required("port", &mut port);
    let err = reader.finish(port).unwrap_err();
    assert_eq!(err.code, DiagCode::MissingKey);
    assert_eq!(err.message, "missing required key 'port'");
    assert_eq!(port, 0);

    // Reading from a non-table records type_mismatch and ignores fields.
    let v = Value::int(1);
    let mut reader = TableReader::new(&v);
    let mut host = String::new();
    reader.required("host", &mut host);
    let err = reader.finish(host).unwrap_err();
    assert_eq!(err.code, DiagCode::TypeMismatch);
}

#[test]
fn table_reader_optional_keeps_default_and_resets_option() {
    let v = Value::table(Table::new());
    let mut reader = TableReader::new(&v);
    let mut level = 2i64;
    let mut name: Option<String> = Some("old".to_string());
    reader.optional("level", &mut level);
    reader.optional_opt("name", &mut name);
    assert!(reader.finish(()).is_ok());
    assert_eq!(level, 2);
    assert_eq!(name, None);
}

#[test]
fn table_reader_unknown_key_and_allow_unknown() {
    let v = table_of(vec![("host", Value::string("h")), ("extra", Value::int(1))]);
    let mut reader = TableReader::new(&v);
    let mut cfg = ServerCfg::default();
    reader.required("host", &mut cfg.host);
    reader.optional_opt("port", &mut cfg.port);
    let err = reader.finish(cfg).unwrap_err();
    assert_eq!(err.code, DiagCode::UnknownKey);
    assert_eq!(err.message, "unknown key 'extra'");

    let v = table_of(vec![("host", Value::string("h")), ("extra", Value::int(1))]);
    let mut reader = TableReader::new(&v);
    reader.allow_unknown();
    let mut cfg = ServerCfg::default();
    reader.required("host", &mut cfg.host);
    reader.optional_opt("port", &mut cfg.port);
    let cfg = reader.finish(cfg).unwrap();
    assert_eq!(cfg.host, "h");
}

#[test]
fn table_reader_finish_first_vs_finish_all() {
    // Two missing keys plus one unknown key: finish reports the first,
    // finish_all reports all three.
    let v = table_of(vec![("zzz", Value::int(1))]);
    let mut reader = TableReader::new(&v);
    let mut a = 0i64;
    let mut b = 0i64;
    reader.required("a", &mut a).required("b", &mut b);
    let err = reader.finish((a, b)).unwrap_err();
    assert_eq!(err.code, DiagCode::MissingKey);

    let v = table_of(vec![("zzz", Value::int(1))]);
    let mut reader = TableReader::new(&v);
    let mut a = 0i64;
    let mut b = 0i64;
    reader.required("a", &mut a).required("b", &mut b);
    let errs = reader.finish_all((a, b)).unwrap_err();
    assert_eq!(errs.len(), 3);
    assert_eq!(errs[0].code, DiagCode::MissingKey);
    assert_eq!(errs[1].code, DiagCode::MissingKey);
    assert_eq!(errs[2].code, DiagCode::UnknownKey);
}

#[test]
fn to_value_and_table_builder_round_trip() {
    assert_eq!(42i32.to_value(), Value::int(42));
    assert_eq!(7u8.to_value(), Value::int(7));
    assert_eq!(true.to_value(), Value::bool(true));
    assert_eq!(1.5f64.to_value(), Value::float(1.5));
    assert_eq!("hi".to_value(), Value::string("hi"));
    assert_eq!("hi".to_string().to_value(), Value::string("hi"));

    let mut m = BTreeMap::new();
    m.insert("a".to_string(), 1i64);
    let v = m.to_value();
    assert_eq!(i64::from_value(v.get("a").unwrap()).unwrap(), 1);

    let v = vec![1i64, 2].to_value();
    assert_eq!(Vec::<i64>::from_value(&v).unwrap(), vec![1, 2]);

    let mut b = TableBuilder::new();
    b.set("name", "cherry")
        .set("version", 1i64)
        .set_opt("nick", Some("c".to_string()))
        .set_opt::<String>("missing", None);
    let v = b.build();
    assert_eq!(v.get("name").unwrap().as_string().unwrap(), "cherry");
    assert_eq!(
        String::from_value(v.get("nick").unwrap()).unwrap(),
        "c".to_string()
    );
    assert!(v.get("missing").is_none());
    // Round-trip back through a reader.
    let mut reader = TableReader::new(&v);
    let mut name = String::new();
    let mut version = 0i64;
    reader.required("name", &mut name);
    reader.required("version", &mut version);
    reader.allow_unknown();
    assert!(reader.finish((name, version)).is_ok());
}

#[test]
fn load_model_succeeds_with_sibling_schema() {
    let dir = temp_dir("sibling");
    std::fs::write(
        dir.join("doc.schema.orchard"),
        "name: string;\nversion: int;\n",
    )
    .unwrap();
    std::fs::write(dir.join("doc.orchard"), "name = \"c\";\nversion = 2;").unwrap();

    #[derive(Debug, PartialEq)]
    struct Doc {
        name: String,
        version: i64,
    }
    impl FromValue for Doc {
        fn from_value(v: &Value) -> Result<Self, Diagnostic> {
            let mut reader = TableReader::new(v);
            let mut out = Doc {
                name: String::new(),
                version: 0,
            };
            reader.required("name", &mut out.name);
            reader.required("version", &mut out.version);
            reader.finish(out)
        }
    }

    let mut map = SourceMap::new();
    let loaded = load_model::<Doc>(&mut map, &dir.join("doc.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    assert_eq!(loaded.model.name, "c");
    assert_eq!(loaded.model.version, 2);
    assert!(loaded.warnings.is_empty());
}

#[test]
fn load_model_reports_single_conversion_error() {
    // `number` validates a float, but the model wants an integer.
    let mut map = SourceMap::new();
    let loaded =
        load_model_string::<ServerCfg>(&mut map, "doc.orchard", "@no-schema\nhost = \"h\";\n")
            .unwrap();
    assert_eq!(loaded.model.host, "h");
    assert_eq!(loaded.model.port, None);

    let mut map = SourceMap::new();
    let errs = load_model_string::<ServerCfg>(
        &mut map,
        "doc.orchard",
        "@no-schema\nhost = 1;\nport = \"x\";\n",
    )
    .unwrap_err();
    assert_eq!(errs.len(), 1);
    assert_eq!(errs[0].code, DiagCode::TypeMismatch);
}

#[test]
fn load_model_string_and_resolver_variants() {
    #[derive(Debug, PartialEq)]
    struct Doc {
        a: i64,
    }
    impl FromValue for Doc {
        fn from_value(v: &Value) -> Result<Self, Diagnostic> {
            Ok(Doc {
                a: i64::from_value(v.get("a").unwrap())?,
            })
        }
    }

    let mut map = SourceMap::new();
    let loaded = load_model_string::<Doc>(&mut map, "doc.orchard", "@no-schema\na = 4;\n").unwrap();
    assert_eq!(loaded.model.a, 4);

    let mut map = SourceMap::new();
    let schema = parse_schema(&mut map, "s", "a: int;\n".to_string()).unwrap();
    let loaded = load_model_string_with_resolver::<Doc>(
        &mut map,
        "doc.orchard",
        "@site\na = 5;",
        &move |_, _| Ok(Some(schema.clone())),
    )
    .unwrap();
    assert_eq!(loaded.model.a, 5);
    assert_eq!(loaded.directive.tag, "site");

    let dir = temp_dir("resolver");
    std::fs::write(dir.join("doc.orchard"), "@site\na = 6;").unwrap();
    let mut map = SourceMap::new();
    let schema = parse_schema(&mut map, "s", "a: int;\n".to_string()).unwrap();
    let loaded =
        load_model_with_resolver::<Doc>(&mut map, &dir.join("doc.orchard"), &move |tag, _| {
            assert_eq!(tag, "site");
            Ok(Some(schema.clone()))
        })
        .unwrap();
    assert_eq!(loaded.model.a, 6);
}

#[test]
fn load_model_all_aggregates_conversion_errors() {
    #[derive(Debug, Default)]
    struct Two {
        a: i64,
        b: i64,
    }
    impl FromValue for Two {
        fn from_value(v: &Value) -> Result<Self, Diagnostic> {
            Self::from_value_all(v).map_err(|mut e| e.remove(0))
        }
        fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
            let mut reader = TableReader::new(v);
            let mut out = Self::default();
            reader.required("a", &mut out.a);
            reader.required("b", &mut out.b);
            reader.finish_all(out)
        }
    }

    let mut map = SourceMap::new();
    let errs = load_model_all_string::<Two>(
        &mut map,
        "doc.orchard",
        "@no-schema\na = \"x\";\nb = \"y\";",
    )
    .unwrap_err();
    assert_eq!(errs.len(), 2);

    // The single-error entry point reports only the first.
    let mut map = SourceMap::new();
    let errs = load_model_string::<Two>(
        &mut map,
        "doc.orchard",
        "@no-schema\na = \"x\";\nb = \"y\";",
    )
    .unwrap_err();
    assert_eq!(errs.len(), 1);

    // Resolver variant aggregates too.
    let mut map = SourceMap::new();
    let schema = parse_schema(&mut map, "s", "a: int;\nb: int;\n".to_string()).unwrap();
    let errs = load_model_all_string_with_resolver::<Two>(
        &mut map,
        "doc.orchard",
        "@site\na = \"x\";\nb = \"y\";",
        &move |_, _| Ok(Some(schema.clone())),
    )
    .unwrap_err();
    assert_eq!(errs.len(), 2);
}

#[test]
fn codegen_default_root_name_cases() {
    assert_eq!(default_root_name("cherry"), "Cherry");
    assert_eq!(default_root_name("my-app"), "MyApp");
    assert_eq!(default_root_name("my_app.schema"), "MyApp");
    assert_eq!(default_root_name("v2-config.schema"), "V2Config");
    assert_eq!(default_root_name(""), "GeneratedRoot");
    assert_eq!(default_root_name("a-b_c"), "ABC");
}

const CODEGEN_BASE_SCHEMA: &str = "pub @enum Color { red, green, blue };\n";
const CODEGEN_MAIN_SCHEMA: &str = concat!(
    "@import { Color } from \"base.schema.orchard\";\n",
    "allow_unknown = true;\n",
    "title: string;\n",
    "color: Color;\n",
    "count: int?;\n",
    "updated: timestamp?;\n",
    "server: table {\n",
    "  host: string;\n",
    "  port: int?;\n",
    "}\n",
    "items: list? {\n",
    "  of = \"table\";\n",
    "  name: string;\n",
    "  qty: int?;\n",
    "}\n",
);

fn codegen_test_schema(tag: &str) -> (SourceMap, dotorchard::Schema) {
    let dir = temp_dir(&format!("codegen-{tag}"));
    std::fs::write(dir.join("base.schema.orchard"), CODEGEN_BASE_SCHEMA).unwrap();
    std::fs::write(dir.join("main.schema.orchard"), CODEGEN_MAIN_SCHEMA).unwrap();
    let mut map = SourceMap::new();
    let schema = load_schema(&mut map, &dir.join("main.schema.orchard"))
        .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));
    (map, schema)
}

#[test]
fn codegen_snapshot_for_schema_with_nesting_and_import() {
    let (_map, schema) = codegen_test_schema("snapshot");
    let src = generate_rust(&schema, &CodegenOptions::new("shop"));
    assert!(src.starts_with("// Generated by dotorchard gen. Do not edit.\n"));
    assert!(src.contains("use dotorchard::{Diagnostic, FromValue, TableReader, Value};"));
    assert!(src.contains("pub struct Shop {"));
    assert!(src.contains("pub struct ShopServer {"));
    assert!(src.contains("pub struct ShopItems {"));
    assert!(src.contains("pub title: String,"));
    assert!(src.contains("pub color: String,"));
    assert!(src.contains("pub count: Option<i64>,"));
    assert!(src.contains("/// Timestamp (RFC 3339) stored as a string."));
    assert!(src.contains("pub updated: Option<String>,"));
    assert!(src.contains("pub server: ShopServer,"));
    assert!(src.contains("pub port: Option<i64>,"));
    assert!(src.contains("pub items: Option<Vec<ShopItems>>,"));
    assert!(src.contains("impl FromValue for Shop {"));
    assert!(src.contains("impl FromValue for ShopServer {"));
    assert!(src.contains("reader.optional_opt(\"count\", &mut out.count);"));
    assert!(src.contains("reader.required(\"title\", &mut out.title);"));
    // Root-level `allow_unknown = true` threads through to the reader.
    assert!(src.contains("reader.allow_unknown();"));

    let src = generate_rust(
        &schema,
        &CodegenOptions::new("shop").with_module("shop_model"),
    );
    assert!(src.contains("pub mod shop_model {"));
    assert!(src.contains("impl FromValue for Shop {"));
}

fn dotorchard_rlib() -> PathBuf {
    use std::time::SystemTime;
    let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    // `cargo test` does not guarantee target/debug/libdotorchard.rlib is
    // fresh, so rebuild first (fast when nothing changed, offline).
    let build = Command::new("cargo")
        .args(["build", "--offline"])
        .current_dir(&manifest)
        .output()
        .expect("failed to run cargo build (is Cargo installed?)");
    assert!(
        build.status.success(),
        "cargo build failed:\n{}",
        String::from_utf8_lossy(&build.stderr)
    );
    // Pick the newest matching rlib under target/.
    let mut best: Option<(SystemTime, PathBuf)> = None;
    let mut stack = vec![manifest.join("target")];
    while let Some(dir) = stack.pop() {
        let Ok(entries) = std::fs::read_dir(&dir) else {
            continue;
        };
        for entry in entries.flatten() {
            let path = entry.path();
            if path.is_dir() {
                stack.push(path);
                continue;
            }
            let Some(name) = path.file_name().and_then(|n| n.to_str()) else {
                continue;
            };
            let matches = name == "libdotorchard.rlib"
                || (name.starts_with("libdotorchard-") && name.ends_with(".rlib"));
            if !matches {
                continue;
            }
            let modified = std::fs::metadata(&path)
                .and_then(|m| m.modified())
                .unwrap_or(SystemTime::UNIX_EPOCH);
            if best.as_ref().is_none_or(|(t, _)| modified > *t) {
                best = Some((modified, path));
            }
        }
    }
    best.map(|(_, p)| p)
        .expect("libdotorchard.rlib not found under target/")
}

#[test]
fn generated_code_compiles_against_this_crate() {
    let (_map, schema) = codegen_test_schema("build");
    let src = generate_rust(&schema, &CodegenOptions::new("shop"));
    let dir = temp_dir("codegen-build");
    std::fs::write(dir.join("shop_model.rs"), &src).unwrap();
    let rlib = dotorchard_rlib();
    let output = Command::new("rustc")
        .args([
            "--edition=2021",
            "--crate-type=lib",
            "--crate-name=shop_model",
        ])
        .arg(format!("--extern=dotorchard={}", rlib.display()))
        .arg(dir.join("shop_model.rs"))
        .arg("-o")
        .arg(dir.join("libshop_model.rlib"))
        .current_dir(&dir)
        .output()
        .expect("failed to run rustc (is Rust installed?)");
    assert!(
        output.status.success(),
        "rustc failed:\n{}",
        String::from_utf8_lossy(&output.stderr)
    );
}

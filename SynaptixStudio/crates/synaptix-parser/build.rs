use std::env;
use std::fs;
use std::path::{Path, PathBuf};

fn collect_json(root: &Path, dir: &Path, out: &mut Vec<PathBuf>) {
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let p = entry.path();
        if p.is_dir() {
            if p.file_name().is_some_and(|n| n == "links") && dir == root {
                continue;
            }
            println!("cargo:rerun-if-changed={}", p.display());
            collect_json(root, &p, out);
        } else if p.extension().is_some_and(|x| x.eq_ignore_ascii_case("json")) {
            out.push(p);
        }
    }
}

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let schemas_dir = manifest_dir.join("schemas");
    println!("cargo:rerun-if-changed={}", schemas_dir.display());

    let mut files = Vec::new();
    collect_json(&schemas_dir, &schemas_dir, &mut files);
    files.sort();

    let mut code = String::from("pub static EMBEDDED_SCHEMAS: &[(&str, &str)] = &[\n");
    for f in &files {
        let rel = f
            .strip_prefix(&schemas_dir)
            .unwrap()
            .to_string_lossy()
            .replace('\\', "/");
        code.push_str(&format!(
            "    ({rel:?}, include_str!(concat!(env!(\"CARGO_MANIFEST_DIR\"), \"/schemas/{rel}\"))),\n"
        ));
    }
    code.push_str("];\n\n");
    code.push_str(
        "pub static EMBEDDED_LINKS_AOP: &str = include_str!(concat!(env!(\"CARGO_MANIFEST_DIR\"), \"/schemas/links/aop.json\"));\n",
    );

    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    fs::write(out_dir.join("embedded_data.rs"), code).unwrap();
}

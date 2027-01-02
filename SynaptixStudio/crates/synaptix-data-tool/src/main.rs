#![forbid(unsafe_code)]

use std::env;
use std::path::PathBuf;
use std::process::ExitCode;
use synaptix_data_schema::generate_json_schemas;
use synaptix_data_tool::{
    audit_visibility, compile_workspace, export_sprites, import_legacy_directory,
    unify_legacy_directories, validate_workspace, CompileOptions, ImportOptions,
    SpriteExportOptions, UnifyOptions,
};

fn print_usage() {
    eprintln!(
        "synaptix-data (Reforged Faith Online / Synaptix ADR-0001 Phase 2.5)\n\
         \n\
         Usage:\n\
         \tsynaptix-data import --source <dir> --out <SynaptixData> [--version 4.15|4.55] [--dry-run] [--quiet]\n\
         \tsynaptix-data unify --source-client <dir> --source-server <dir> --out <SynaptixData> [--version 4.15|4.55] [--locale en-ph] [--dry-run] [--quiet]\n\
         \tsynaptix-data validate --data <SynaptixData>\n\
         \tsynaptix-data audit-visibility --data <SynaptixData>\n\
         \tsynaptix-data compile --data <SynaptixData> --out <SynaptixData/dist>\n\
         \tsynaptix-data export-sprites --source <dir> --out <SynaptixData/masters/sprites> [--webp-lossless] [--dry-run] [--quiet]\n\
         \tsynaptix-data gen-schemas --out <SynaptixData/schema>"
    );
}

fn next_arg(args: &[String], idx: &mut usize, flag: &str) -> Result<String, String> {
    if *idx + 1 >= args.len() {
        return Err(format!("missing value for {flag}"));
    }
    *idx += 1;
    Ok(args[*idx].clone())
}

fn run() -> Result<(), String> {
    let args: Vec<String> = env::args().skip(1).collect();
    let Some(cmd) = args.first().map(String::as_str) else {
        print_usage();
        return Err("no subcommand provided".to_string());
    };

    match cmd {
        "import" => {
            let mut source: Option<PathBuf> = None;
            let mut out: Option<PathBuf> = None;
            let mut version = "4.15".to_string();
            let mut dry_run = false;
            let mut quiet = false;

            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--source" => source = Some(PathBuf::from(next_arg(&args, &mut i, "--source")?)),
                    "--out" => out = Some(PathBuf::from(next_arg(&args, &mut i, "--out")?)),
                    "--version" => version = next_arg(&args, &mut i, "--version")?,
                    "--dry-run" => dry_run = true,
                    "--quiet" => quiet = true,
                    other => return Err(format!("unknown argument for import: {other}")),
                }
                i += 1;
            }

            let source_dir = source.ok_or_else(|| "import requires --source <dir>".to_string())?;
            let out_dir = out.ok_or_else(|| "import requires --out <dir>".to_string())?;
            let mut opts = ImportOptions::new(source_dir, out_dir, version);
            opts.dry_run = dry_run;
            opts.progress = !quiet;

            let summary = import_legacy_directory(&opts).map_err(|e| e.to_string())?;
            let json = serde_json::to_string_pretty(&summary).map_err(|e| e.to_string())?;
            println!("{json}");
            Ok(())
        }
        "unify" => {
            let mut source_client: Option<PathBuf> = None;
            let mut source_server: Option<PathBuf> = None;
            let mut out: Option<PathBuf> = None;
            let mut version = "4.15".to_string();
            let mut locale = "en-ph".to_string();
            let mut dry_run = false;
            let mut quiet = false;

            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--source-client" => {
                        source_client =
                            Some(PathBuf::from(next_arg(&args, &mut i, "--source-client")?))
                    }
                    "--source-server" => {
                        source_server =
                            Some(PathBuf::from(next_arg(&args, &mut i, "--source-server")?))
                    }
                    "--out" => out = Some(PathBuf::from(next_arg(&args, &mut i, "--out")?)),
                    "--version" => version = next_arg(&args, &mut i, "--version")?,
                    "--locale" => locale = next_arg(&args, &mut i, "--locale")?,
                    "--dry-run" => dry_run = true,
                    "--quiet" => quiet = true,
                    other => return Err(format!("unknown argument for unify: {other}")),
                }
                i += 1;
            }

            let client_dir = source_client
                .ok_or_else(|| "unify requires --source-client <dir>".to_string())?;
            let server_dir = source_server
                .ok_or_else(|| "unify requires --source-server <dir>".to_string())?;
            let out_dir = out.ok_or_else(|| "unify requires --out <dir>".to_string())?;

            let mut opts = UnifyOptions::new(client_dir, server_dir, out_dir, version);
            opts.locale = locale;
            opts.dry_run = dry_run;
            opts.progress = !quiet;

            let summary = unify_legacy_directories(&opts).map_err(|e| e.to_string())?;
            let json = serde_json::to_string_pretty(&summary).map_err(|e| e.to_string())?;
            println!("{json}");
            Ok(())
        }
        "validate" => {
            let mut data: Option<PathBuf> = None;
            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--data" => data = Some(PathBuf::from(next_arg(&args, &mut i, "--data")?)),
                    other => return Err(format!("unknown argument for validate: {other}")),
                }
                i += 1;
            }
            let data_dir = data.ok_or_else(|| "validate requires --data <dir>".to_string())?;
            let report = validate_workspace(&data_dir)?;
            let json = serde_json::to_string_pretty(&report).map_err(|e| e.to_string())?;
            println!("{json}");
            if !report.is_ok() {
                return Err(format!(
                    "validation failed with {} error(s)",
                    report.errors.len()
                ));
            }
            Ok(())
        }
        "audit-visibility" => {
            let mut data: Option<PathBuf> = None;
            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--data" => data = Some(PathBuf::from(next_arg(&args, &mut i, "--data")?)),
                    other => {
                        return Err(format!("unknown argument for audit-visibility: {other}"));
                    }
                }
                i += 1;
            }
            let data_dir =
                data.ok_or_else(|| "audit-visibility requires --data <dir>".to_string())?;
            let report = audit_visibility(&data_dir)?;
            let json = serde_json::to_string_pretty(&report).map_err(|e| e.to_string())?;
            println!("{json}");
            Ok(())
        }
        "compile" => {
            let mut data: Option<PathBuf> = None;
            let mut out: Option<PathBuf> = None;
            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--data" => data = Some(PathBuf::from(next_arg(&args, &mut i, "--data")?)),
                    "--out" => out = Some(PathBuf::from(next_arg(&args, &mut i, "--out")?)),
                    other => return Err(format!("unknown argument for compile: {other}")),
                }
                i += 1;
            }
            let data_dir = data.ok_or_else(|| "compile requires --data <dir>".to_string())?;
            let out_dir = out.ok_or_else(|| "compile requires --out <dir>".to_string())?;
            let summary =
                compile_workspace(&CompileOptions { data_dir, out_dir }).map_err(|e| e.to_string())?;
            let json = serde_json::to_string_pretty(&summary).map_err(|e| e.to_string())?;
            println!("{json}");
            Ok(())
        }
        "export-sprites" => {
            let mut source: Option<PathBuf> = None;
            let mut out: Option<PathBuf> = None;
            let mut webp_lossless = false;
            let mut dry_run = false;
            let mut quiet = false;

            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--source" => source = Some(PathBuf::from(next_arg(&args, &mut i, "--source")?)),
                    "--out" => out = Some(PathBuf::from(next_arg(&args, &mut i, "--out")?)),
                    "--webp-lossless" => webp_lossless = true,
                    "--dry-run" => dry_run = true,
                    "--quiet" => quiet = true,
                    other => return Err(format!("unknown argument for export-sprites: {other}")),
                }
                i += 1;
            }
            let source_dir =
                source.ok_or_else(|| "export-sprites requires --source <dir>".to_string())?;
            let out_dir = out.ok_or_else(|| "export-sprites requires --out <dir>".to_string())?;
            let summary = export_sprites(&SpriteExportOptions {
                source_dir,
                out_dir,
                webp_lossless,
                dry_run,
                progress: !quiet,
            })
            .map_err(|e| e.to_string())?;
            let json = serde_json::to_string_pretty(&summary).map_err(|e| e.to_string())?;
            println!("{json}");
            Ok(())
        }
        "gen-schemas" => {
            let mut out: Option<PathBuf> = None;
            let mut i = 1usize;
            while i < args.len() {
                match args[i].as_str() {
                    "--out" => out = Some(PathBuf::from(next_arg(&args, &mut i, "--out")?)),
                    other => return Err(format!("unknown argument for gen-schemas: {other}")),
                }
                i += 1;
            }
            let out_dir = out.ok_or_else(|| "gen-schemas requires --out <dir>".to_string())?;
            let files = generate_json_schemas(&out_dir).map_err(|e| e.to_string())?;
            println!(
                "Generated {} JSON Schema file(s) in {}",
                files.len(),
                out_dir.display()
            );
            Ok(())
        }
        "--help" | "-h" | "help" => {
            print_usage();
            Ok(())
        }
        other => {
            print_usage();
            Err(format!("unknown subcommand: {other}"))
        }
    }
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(err) => {
            eprintln!("error: {err}");
            ExitCode::FAILURE
        }
    }
}

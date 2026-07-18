use std::{env, fs, path::PathBuf, process::Command};

fn main() {
    println!("cargo:rerun-if-changed=qml/Main.qml");
    println!("cargo:rerun-if-changed=qt/shell_controller.h");
    println!("cargo:rerun-if-changed=qt/shell_controller.cpp");

    let out_dir = PathBuf::from(env::var_os("OUT_DIR").expect("OUT_DIR is set by Cargo"));
    let qml = fs::read("qml/Main.qml").expect("failed to read qml/Main.qml");
    let embedded_qml = out_dir.join("embedded_qml.h");
    let bytes = qml.iter().map(u8::to_string).collect::<Vec<_>>().join(",");
    fs::write(
        &embedded_qml,
        format!(
            "#pragma once\nstatic const unsigned char RUSTDE_QML[] = {{{bytes}}};\n\
             static const unsigned long RUSTDE_QML_LEN = {length};\n",
            length = qml.len()
        ),
    )
    .expect("failed to embed QML");

    let packages = ["Qt6Core", "Qt6Gui", "Qt6Qml", "Qt6Quick", "Qt6Network"];
    let mut includes = Vec::new();
    let mut link_paths = Vec::new();
    let mut libraries = Vec::new();
    for package in packages {
        let library = pkg_config::Config::new()
            .cargo_metadata(false)
            .atleast_version("6.5")
            .probe(package)
            .unwrap_or_else(|error| {
                panic!("Qt 6.5+ development package `{package}` is required: {error}")
            });
        includes.extend(library.include_paths);
        link_paths.extend(library.link_paths);
        libraries.extend(library.libs);
    }

    let moc = find_moc();
    let moc_output = out_dir.join("moc_shell_controller.cpp");
    let mut moc_command = Command::new(&moc);
    for include in &includes {
        moc_command.arg(format!("-I{}", include.display()));
    }
    let status = moc_command
        .arg("-o")
        .arg(&moc_output)
        .arg("qt/shell_controller.h")
        .status()
        .unwrap_or_else(|error| panic!("failed to start Qt moc at {}: {error}", moc.display()));
    assert!(status.success(), "Qt moc failed");

    let mut build = cc::Build::new();
    build
        .cpp(true)
        .std("c++20")
        .file("qt/shell_controller.cpp")
        .file(moc_output)
        .include("qt")
        .include(&out_dir)
        .includes(includes)
        .flag_if_supported("-Wno-deprecated-declarations")
        .compile("rustde_qt_shell");

    link_paths.sort();
    link_paths.dedup();
    libraries.sort();
    libraries.dedup();
    for path in link_paths {
        println!("cargo:rustc-link-search=native={}", path.display());
    }
    for library in libraries {
        println!("cargo:rustc-link-lib=dylib={library}");
    }
}

fn find_moc() -> PathBuf {
    let candidates = env::var_os("MOC").map(PathBuf::from).into_iter().chain([
        PathBuf::from("moc6"),
        PathBuf::from("moc"),
        PathBuf::from("/usr/lib/qt6/libexec/moc"),
        PathBuf::from("/usr/lib/qt6/bin/moc"),
    ]);

    for candidate in candidates {
        if Command::new(&candidate).arg("--version").output().is_ok() {
            return candidate;
        }
    }
    panic!("Qt moc was not found; install qt6-base and set MOC if it is in a custom location");
}

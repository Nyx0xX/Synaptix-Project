fn main() {
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        let mut res = winresource::WindowsResource::new();
        let icon_path = std::path::Path::new("assets/icon.ico");
        if icon_path.exists() {
            res.set_icon(icon_path.to_str().unwrap());
        }
        res.set("ProductName", "Synaptix Studio");
        res.set("FileDescription", "Synaptix Studio - RF Online AoP 4.15 Development Suite");
        res.set("CompanyName", "Synaptix");
        let _ = res.compile();
    }
}

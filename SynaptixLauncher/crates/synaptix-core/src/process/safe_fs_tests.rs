use super::*;
use std::io::Write;

#[test]
fn opens_regular_file_and_verifies_handle_under_root() {
    let dir = tempfile::tempdir().unwrap();
    let sub = dir.path().join("sub");
    create_dir_all_safe(dir.path(), &sub).unwrap();
    let file_path = sub.join("data.bin");

    {
        let mut f = open_write_no_reparse(&file_path, true, false, true).unwrap();
        f.write_all(b"synaptix").unwrap();
        f.sync_all().unwrap();
    }

    let mut reader = open_read_no_reparse(&file_path).unwrap();
    let resolved = verify_handle_under(&reader, dir.path()).unwrap();
    assert!(resolved.ends_with("data.bin"));

    let digest = sha256_handle(&mut reader).unwrap();
    assert_eq!(digest.len(), 64);

    let other = tempfile::tempdir().unwrap();
    assert!(verify_handle_under(&reader, other.path()).is_err());
}

#[cfg(windows)]
#[test]
fn rejects_ntfs_directory_junction_and_symlink() {
    use std::os::windows::fs::symlink_dir;
    let dir = tempfile::tempdir().unwrap();
    let target = tempfile::tempdir().unwrap();
    let link = dir.path().join("junc");
    if symlink_dir(target.path(), &link).is_ok() {
        assert!(reject_reparse_point(&link).is_err());
        assert!(check_ancestors_no_reparse(dir.path(), &link.join("file.bin")).is_err());
    }
}

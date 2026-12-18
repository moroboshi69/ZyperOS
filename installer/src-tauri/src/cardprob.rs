//! Problems a card's game has that are found exactly, and their fixes. One
//! kind: a sheet (.cue, .gdi, .toc, .m3u) naming a file that isn't in its
//! folder, read as the handheld reads one (cardgames::sheet_read, src/sheet.c).
//! Fixed by a file chosen on this computer, copied in under the name the
//! sheet gives it and checked; or by Replace, a complete copy.

use std::path::Path;

use crate::cardgames;

/// The files `file`'s sheet names that aren't on the card, by their paths in
/// Roms/<folder>; none for a game that isn't a sheet
pub fn missing(volume: &Path, folder: &str, file: &str) -> Vec<String> {
    if !cardgames::sheet_is(file) {
        return Vec::new();
    }
    let root = volume.join("Roms").join(folder);
    let mut names = Vec::new();
    cardgames::sheet_read(&root, file, &mut names, 0);
    names.retain(|n| !root.join(n).is_file());
    names
}

/// `picked` copied to the card as `name`, one of the files game `file`'s
/// sheet names and the card hasn't, read back and checked
pub fn add_missing(volume: &Path, folder: &str, file: &str, name: &str, picked: &Path) -> Result<(), String> {
    if !missing(volume, folder, file).iter().any(|n| n == name) {
        return Err(format!("{name} is on the card already."));
    }
    let ext = |p: &str| Path::new(p).extension().map(|e| e.to_string_lossy().to_lowercase());
    let got = picked.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    if ext(&got) != ext(name) {
        return Err(format!("The sheet names a .{} file; that's {got}.", ext(name).unwrap_or_default()));
    }
    let to = volume.join("Roms").join(folder).join(name);
    let (dir, base) = (to.parent().ok_or("No folder")?, to.file_name().ok_or("No name")?.to_string_lossy().into_owned());
    crate::games::put_file(dir, &base, picked, true)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_sheets_missing_files_found_and_added() {
        let v = std::env::temp_dir().join(format!("zyperos-cardprob-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&v);
        let shelf = v.join("Roms").join("Sega CD");
        std::fs::create_dir_all(&shelf).unwrap();
        std::fs::write(shelf.join("A.cue"), "FILE \"A (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2352\nFILE \"A (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n").unwrap();
        std::fs::write(shelf.join("A (Track 1).bin"), b"data").unwrap();
        std::fs::write(shelf.join("B.chd"), b"x").unwrap();
        assert_eq!(missing(&v, "Sega CD", "A.cue"), vec!["A (Track 2).bin".to_string()]);
        assert!(missing(&v, "Sega CD", "B.chd").is_empty(), "not a sheet");

        let from = v.join("picked");
        std::fs::create_dir_all(&from).unwrap();
        std::fs::write(from.join("track2.wav"), b"wave").unwrap();
        std::fs::write(from.join("track2.bin"), b"music").unwrap();
        assert!(add_missing(&v, "Sega CD", "A.cue", "A (Track 2).bin", &from.join("track2.wav")).is_err(), "another kind of file");
        assert!(add_missing(&v, "Sega CD", "A.cue", "A (Track 1).bin", &from.join("track2.bin")).is_err(), "one already there");
        add_missing(&v, "Sega CD", "A.cue", "A (Track 2).bin", &from.join("track2.bin")).unwrap();
        assert_eq!(std::fs::read(shelf.join("A (Track 2).bin")).unwrap(), b"music", "under the sheet's name");
        assert!(missing(&v, "Sega CD", "A.cue").is_empty());
        let _ = std::fs::remove_dir_all(&v);
    }
}

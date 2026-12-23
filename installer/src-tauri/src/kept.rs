// What reading a player's file said (a zip's names, a disc's tracks, a
// game's measured sizes), kept from one run to the next, so the same file
// isn't opened again: over a network share each open waits on the server
// (measured: 496 s to look through a 215 GB backup's games, its folders
// already known).
//
// Kept by the file's path, size and date: one of another size or date is
// read again. What is kept is what the file holds, never what the installer
// made of it, so a newer installer's own rules still apply; what Beehive read
// is kept by its version too (beehive).
//
// A line of JSON for each, added as soon as it is known, in the installer's
// cache folder.

use std::collections::HashMap;
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

use serde::{de::DeserializeOwned, Deserialize, Serialize};
use sha2::{Digest, Sha256};

#[derive(Serialize, Deserialize)]
struct Line {
    k: String,
    v: serde_json::Value,
}

pub struct Store {
    file: std::fs::File,
    kept: HashMap<String, serde_json::Value>,
}

#[cfg_attr(test, allow(dead_code))]
static STORE: Mutex<Option<Arc<Mutex<Store>>>> = Mutex::new(None);

fn store() -> Option<Arc<Mutex<Store>>> {
    #[cfg(test)]
    return MINE.with(|m| m.borrow().clone());
    #[cfg(not(test))]
    STORE.lock().unwrap().clone()
}

// (each test its own: they write files of one name and size within a second)
#[cfg(test)]
thread_local!(pub static MINE: std::cell::RefCell<Option<Arc<Mutex<Store>>>> = const { std::cell::RefCell::new(None) });

/// Keep them in the file `at` from now on (main.rs, as the installer starts)
pub fn open(at: &Path) {
    match Store::open(at) {
        Ok(s) => *STORE.lock().unwrap() = Some(Arc::new(Mutex::new(s))),
        Err(e) => log_line!("what files hold can't be kept: {e}"),
    }
}

/// What `make` says of `files`, from what was kept where they are as they
/// were. None from `make` (it couldn't be read) isn't kept: it is asked again
pub fn of<T: Serialize + DeserializeOwned>(what: &str, files: &[&Path], make: impl FnOnce() -> Option<T>) -> Option<T> {
    let Some((store, k)) = store().and_then(|s| Some((s, key(what, files)?))) else { return make() };
    if let Some(v) = store.lock().unwrap().get(&k) {
        return Some(v);
    }
    let v = make()?;
    store.lock().unwrap().put(k, &v);
    Some(v)
}

/// The part of `what` that is Beehive's version: the commit Cargo.toml pins
pub fn beehive() -> &'static str {
    let t = include_str!("../Cargo.toml");
    t.lines().find(|l| l.starts_with("beehive = ")).and_then(|l| l.split("rev = \"").nth(1)).and_then(|r| r.split('"').next()).unwrap_or("")
}

/// None when one of them isn't there
fn key(what: &str, files: &[&Path]) -> Option<String> {
    let mut h = Sha256::new();
    h.update(what.as_bytes());
    for f in files {
        let (bytes, date) = crate::shareindex::stamp(f)?;
        h.update([0]);
        h.update(f.to_string_lossy().as_bytes());
        h.update([0]);
        h.update(bytes.to_le_bytes());
        h.update(date.to_le_bytes());
    }
    Some(h.finalize()[..16].iter().map(|b| format!("{b:02x}")).collect())
}

impl Store {
    /// A line cut short (the installer quit as it wrote it) is left out, and
    /// the file written anew without it
    pub fn open(at: &Path) -> io::Result<Store> {
        let text = match std::fs::read(at) {
            Ok(b) => b,
            Err(e) if e.kind() == io::ErrorKind::NotFound => Vec::new(),
            Err(e) => return Err(e),
        };
        let mut kept = HashMap::new();
        let mut lines = 0;
        for l in text.split(|b| *b == b'\n').filter(|l| !l.is_empty()) {
            lines += 1;
            if let Ok(l) = serde_json::from_slice::<Line>(l) {
                kept.insert(l.k, l.v);
            }
        }
        if lines > kept.len() {
            let part: PathBuf = at.with_extension("part");
            let mut f = io::BufWriter::new(std::fs::File::create(&part)?);
            for (k, v) in &kept {
                serde_json::to_writer(&mut f, &serde_json::json!({ "k": k, "v": v }))?;
                f.write_all(b"\n")?;
            }
            f.into_inner().map_err(|e| e.into_error())?.sync_all()?;
            std::fs::rename(&part, at)?;
        }
        Ok(Store { file: std::fs::OpenOptions::new().create(true).append(true).open(at)?, kept })
    }

    fn get<T: DeserializeOwned>(&self, k: &str) -> Option<T> {
        self.kept.get(k).and_then(|v| T::deserialize(v).ok())
    }

    fn put<T: Serialize>(&mut self, k: String, v: &T) {
        let Ok(v) = serde_json::to_value(v) else { return };
        let mut line = serde_json::json!({ "k": k, "v": v }).to_string().into_bytes();
        line.push(b'\n');
        if let Err(e) = self.file.write_all(&line) {
            log_line!("what files hold: {e}");
        }
        self.kept.insert(k, v);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Kept over a restart, a last line cut short left out
    #[test]
    fn kept_and_read_back() {
        let at = std::env::temp_dir().join(format!("zyperos-kept-{}.jsonl", std::process::id()));
        let _ = std::fs::remove_file(&at);
        let mut s = Store::open(&at).unwrap();
        s.put("a".into(), &vec!["Game.nes".to_string()]);
        s.put("b".into(), &0.123456789012345f64);
        drop(s);
        std::fs::OpenOptions::new().append(true).open(&at).unwrap().write_all(b"{\"k\":\"c\",\"v\":[1").unwrap();
        for _ in 0..2 {
            let s = Store::open(&at).unwrap();
            assert_eq!(s.get::<Vec<String>>("a").unwrap(), ["Game.nes"]);
            assert_eq!(s.get::<f64>("b"), Some(0.123456789012345));
            assert_eq!(s.get::<Vec<u8>>("c"), None);
        }
        assert_eq!(std::fs::read_to_string(&at).unwrap().lines().count(), 2);
        std::fs::remove_file(&at).unwrap();
    }

    /// A second look opens nothing: every file's bytes gone, its size and date as they were, the games are the same
    #[test]
    fn a_look_again_opens_nothing() {
        let d = std::env::temp_dir().join(format!("zyperos-kept-look-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(d.join("g/any")).unwrap();
        let z = d.join("g/any/Game.zip");
        let mut w = zip::ZipWriter::new(std::fs::File::create(&z).unwrap());
        w.start_file("Game.nes", zip::write::SimpleFileOptions::default()).unwrap();
        w.write_all(b"game").unwrap();
        w.finish().unwrap();
        std::fs::copy(Path::new(env!("CARGO_MANIFEST_DIR")).join("testdata/sevenz/game.7z"), d.join("g/any/Other.7z")).unwrap();
        let look = || {
            MINE.with(|m| *m.borrow_mut() = Some(Arc::new(Mutex::new(Store::open(&d.join("kept.jsonl")).unwrap()))));
            crate::games::scan(&[d.join("g")], None, &mut |_| {}, &|| false).games.iter()
                .map(|g| format!("{} {:?} {:?} {}", g.name, g.tag, g.makes, g.why)).collect::<Vec<_>>()
        };
        let one = look();
        assert_eq!(one.len(), 2, "{one:?}");
        assert!(one[0].contains("\"FC\"") || one[0].contains("NES"), "{one:?}");
        for f in ["Game.zip", "Other.7z"] {
            let f = d.join("g/any").join(f);
            let m = std::fs::metadata(&f).unwrap();
            std::fs::write(&f, vec![0; m.len() as usize]).unwrap();
            std::fs::File::options().write(true).open(&f).unwrap().set_modified(m.modified().unwrap()).unwrap();
        }
        assert_eq!(look(), one);
        std::fs::remove_dir_all(&d).unwrap();
    }

    /// Another size or date, another key; and none for a file that isn't there
    #[test]
    fn keyed_by_size_and_date() {
        let f = std::env::temp_dir().join(format!("zyperos-kept-key-{}.zip", std::process::id()));
        std::fs::write(&f, b"1").unwrap();
        let one = key("zip", &[&f]).unwrap();
        assert_eq!(key("zip", &[&f]).unwrap(), one);
        assert_ne!(key("7z", &[&f]).unwrap(), one);
        std::fs::write(&f, b"12").unwrap();
        let two = key("zip", &[&f]).unwrap();
        assert_ne!(two, one);
        std::fs::File::options().write(true).open(&f).unwrap().set_modified(std::time::UNIX_EPOCH).unwrap();
        assert_ne!(key("zip", &[&f]).unwrap(), two);
        std::fs::remove_file(&f).unwrap();
        assert_eq!(key("zip", &[&f]), None);
        assert_eq!(beehive().len(), 40);
    }
}

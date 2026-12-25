//! The Settings dialog's back end: the theme, a TMDB key of the player's
//! own, and what the installer keeps in its cache folder, each measured and
//! cleared by itself. The theme and the key are in `settings.json` in the
//! installer's settings folder, readable by the player alone (the key is a
//! credential). What the page alone needs is kept by the page.

use std::path::{Path, PathBuf};
use std::sync::Mutex;

use serde::{Deserialize, Serialize};
use tauri::{AppHandle, Manager};

#[derive(Serialize, Deserialize, Default, Clone, PartialEq, Debug)]
#[serde(default)]
struct Kept {
    /// "light" or "dark"; anything else is the computer's own
    theme: String,
    tmdb_key: Option<String>,
}

static KEPT: Mutex<Option<Kept>> = Mutex::new(None);

fn file(app: &AppHandle) -> Result<PathBuf, String> {
    app.path().app_config_dir().map(|d| d.join("settings.json")).map_err(|e| format!("No settings folder: {e}"))
}

/// `text` written whole to `path`, beside it and renamed over, for the
/// player's account alone
pub fn write_private(path: &Path, text: &[u8]) -> Result<(), String> {
    use std::io::Write;
    if let Some(d) = path.parent() {
        std::fs::create_dir_all(d).map_err(|e| format!("Making {}: {e}", d.display()))?;
    }
    let part = path.with_extension("json.part");
    // (one left by a run that stopped here keeps its own permissions: made new)
    match std::fs::remove_file(&part) {
        Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(format!("Writing {}: {e}", part.display())),
        _ => {}
    }
    let mut how = std::fs::OpenOptions::new();
    how.write(true).create_new(true);
    #[cfg(unix)]
    std::os::unix::fs::OpenOptionsExt::mode(&mut how, 0o600);
    let mut f = how.open(&part).map_err(|e| format!("Writing {}: {e}", part.display()))?;
    f.write_all(text).and_then(|_| f.sync_all()).map_err(|e| format!("Writing {}: {e}", part.display()))?;
    drop(f);
    std::fs::rename(&part, path).map_err(|e| format!("Keeping {}: {e}", path.display()))
}

fn read(path: &Path) -> Kept {
    match std::fs::read(path) {
        Ok(b) => serde_json::from_slice(&b).unwrap_or_else(|e| {
            log_line!("settings: {} unreadable, started afresh: {e}", path.display());
            Kept::default()
        }),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => Kept::default(),
        Err(e) => {
            log_line!("settings: reading {}: {e}", path.display());
            Kept::default()
        }
    }
}

fn kept() -> Kept {
    KEPT.lock().unwrap().clone().unwrap_or_default()
}

fn change(app: &AppHandle, f: impl FnOnce(&mut Kept)) -> Result<(), String> {
    let mut held = KEPT.lock().unwrap();
    let mut new = held.clone().unwrap_or_default();
    f(&mut new);
    let text = serde_json::to_vec(&new).map_err(|e| e.to_string())?;
    write_private(&file(app)?, &text)?;
    *held = Some(new);
    Ok(())
}

fn theme_of(name: &str) -> Option<tauri::Theme> {
    match name {
        "light" => Some(tauri::Theme::Light),
        "dark" => Some(tauri::Theme::Dark),
        _ => None,
    }
}

/// Read as the installer starts, before its page is: the page's first
/// picture is already in the theme chosen
pub fn open(app: &AppHandle) {
    let k = match file(app) {
        Ok(f) => read(&f),
        Err(e) => {
            log_line!("settings: {e}");
            Kept::default()
        }
    };
    if let Some(t) = theme_of(&k.theme) {
        app.set_theme(Some(t));
    }
    *KEPT.lock().unwrap() = Some(k);
}

/// The player's own TMDB key, when there is one
pub fn tmdb_key() -> Option<String> {
    kept().tmdb_key
}

/// What the dialog shows of it: the theme, and whether there is a key (never
/// the key)
#[derive(Serialize)]
pub struct Shown {
    theme: String,
    tmdb_own: bool,
    /// Whether this build has a TMDB key of its own
    tmdb: bool,
}

#[tauri::command]
pub fn settings_load() -> Shown {
    let k = kept();
    Shown {
        theme: if theme_of(&k.theme).is_some() { k.theme } else { "auto".into() },
        tmdb_own: k.tmdb_key.is_some(),
        tmdb: crate::tmdb::built_in().is_some(),
    }
}

/// Light, dark, or the computer's own ("auto"): the window's theme, which is
/// the one its page draws itself in
#[tauri::command]
pub fn settings_theme(app: AppHandle, theme: String) -> Result<(), String> {
    change(&app, |k| k.theme = theme.clone())?;
    app.set_theme(theme_of(&theme));
    Ok(())
}

/// A TMDB key of the player's own, kept once TMDB takes it; None to go back
/// to the build's
#[tauri::command]
pub async fn settings_tmdb_key(app: AppHandle, key: Option<String>) -> Result<(), String> {
    let key = key.map(|k| k.trim().to_string()).filter(|k| !k.is_empty());
    tauri::async_runtime::spawn_blocking(move || {
        if let Some(k) = &key {
            crate::tmdb::check_key(k)?;
        }
        change(&app, |s| s.tmdb_key = key)
    })
    .await
    .map_err(|e| e.to_string())?
}

// ---- the cache folder ------------------------------------------------------

/// Each cache the dialog lists, by its id: what it is made of, in the
/// installer's cache folder. The ZyperOS image downloaded for this run is in
/// none of them: it goes by itself as the installer quits
const CACHES: &[(&str, &[&str])] = &[
    ("index", &["shares", "looked.jsonl"]),
    ("art", &["art", "lookups", "media", "samples", "screenscraper"]),
    ("made", &["games", "audio-made"]),
    ("migration", &["old-card", "migration-db", "migration-file"]),
    ("system", &["portmaster", "brick-closed"]),
];

/// The bytes at `p`, a file's or all of a folder's; none for one that isn't
/// there. A link isn't followed
fn bytes(p: &Path) -> std::io::Result<u64> {
    let m = match std::fs::symlink_metadata(p) {
        Ok(m) => m,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(0),
        Err(e) => return Err(e),
    };
    if !m.is_dir() {
        return Ok(m.len());
    }
    let mut n = 0;
    for e in std::fs::read_dir(p)? {
        n += bytes(&e?.path())?;
    }
    Ok(n)
}

fn sizes(cache: &Path) -> Result<Vec<(&'static str, u64)>, String> {
    CACHES.iter().map(|(id, parts)| {
        let mut n = 0;
        for p in *parts {
            n += bytes(&cache.join(p)).map_err(|e| format!("Measuring {}: {e}", cache.join(p).display()))?;
        }
        Ok((*id, n))
    }).collect()
}

fn clear(cache: &Path, id: &str) -> Result<(), String> {
    let (_, parts) = CACHES.iter().find(|(i, _)| *i == id).ok_or_else(|| format!("No cache named {id}."))?;
    for p in *parts {
        let at = cache.join(p);
        let gone = match std::fs::symlink_metadata(&at) {
            Ok(m) if m.is_dir() => std::fs::remove_dir_all(&at),
            Ok(_) => std::fs::remove_file(&at),
            Err(e) => Err(e),
        };
        match gone {
            Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(format!("Clearing {}: {e}", at.display())),
            _ => {}
        }
    }
    Ok(())
}

fn cache(app: &AppHandle) -> Result<PathBuf, String> {
    app.path().app_cache_dir().map_err(|e| format!("No cache folder: {e}"))
}

#[tauri::command]
pub async fn cache_sizes(app: AppHandle) -> Result<Vec<(&'static str, u64)>, String> {
    let at = cache(&app)?;
    tauri::async_runtime::spawn_blocking(move || sizes(&at)).await.map_err(|e| e.to_string())?
}

/// One of them cleared. Never while a card is written or copied to: that
/// reads from them
#[tauri::command]
pub async fn cache_clear(app: AppHandle, id: String) -> Result<(), String> {
    let at = cache(&app)?;
    tauri::async_runtime::spawn_blocking(move || {
        // under the write's lock, so none starts meanwhile
        let running = app.state::<crate::Running>();
        let slot = running.0.lock().unwrap();
        if slot.is_some() {
            return Err("The cache cannot be cleared while a card is being written.".to_string());
        }
        if id == "index" {
            // what is held in memory goes with the files, and new ones are begun
            crate::kept::close();
            let done = clear(&at, &id);
            crate::shareindex::open(at.join("shares"));
            crate::kept::open(&at.join("looked.jsonl"));
            return done;
        }
        if id == "system" {
            // (its download, if there is one, would write into a folder gone)
            crate::prefetch::PORTMASTER.stop();
        }
        clear(&at, &id)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[cfg(test)]
mod tests {
    use super::*;

    fn dir(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("zyperos-appset-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn each_cache_by_itself() {
        let d = dir("caches");
        for (f, n) in [("shares/nas.json", 5), ("looked.jsonl", 7), ("art/a/b.png", 11), ("lookups/c.jpg", 13), ("games/x.hive", 17),
            ("old-card/s/y.mp3", 19), ("portmaster/v/z.zip", 23), ("downloads/zyperos-installer-1/i.xz", 29)] {
            let p = d.join(f);
            std::fs::create_dir_all(p.parent().unwrap()).unwrap();
            std::fs::write(p, vec![0; n]).unwrap();
        }
        assert_eq!(sizes(&d).unwrap(), [("index", 12), ("art", 24), ("made", 17), ("migration", 19), ("system", 23)]);
        clear(&d, "art").unwrap();
        clear(&d, "index").unwrap();
        // (one that is empty already is no error)
        clear(&d, "art").unwrap();
        assert_eq!(sizes(&d).unwrap(), [("index", 0), ("art", 0), ("made", 17), ("migration", 19), ("system", 23)]);
        assert!(d.join("downloads/zyperos-installer-1/i.xz").exists(), "this run's own download stays");
        assert!(clear(&d, "..").is_err());
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn kept_for_the_player_alone() {
        let d = dir("kept");
        let f = d.join("in/settings.json");
        let k = Kept { theme: "dark".into(), tmdb_key: Some("sample".into()) };
        write_private(&f, &serde_json::to_vec(&k).unwrap()).unwrap();
        write_private(&f, &serde_json::to_vec(&k).unwrap()).unwrap();
        assert_eq!(read(&f), k);
        #[cfg(unix)]
        assert_eq!(std::os::unix::fs::PermissionsExt::mode(&std::fs::metadata(&f).unwrap().permissions()) & 0o777, 0o600);
        // one from a later installer, or a broken one, is no reason not to start
        std::fs::write(&f, br#"{"theme":"light","later":1}"#).unwrap();
        assert_eq!(read(&f).theme, "light");
        std::fs::write(&f, b"{").unwrap();
        assert_eq!(read(&f), Kept::default());
        std::fs::remove_dir_all(&d).unwrap();
    }
}

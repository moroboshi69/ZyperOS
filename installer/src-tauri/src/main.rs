// ZyperOS Installer: the window, and the commands its page calls. Run with
// `--write` it is the helper instead, with no window (install.rs).
//
// Built on TortOS Installer by Eric Reinsmidt, from its MIT-licensed versions
// (LICENSES/MIT-TortOS-Installer.txt): the writer, the cards and the way each
// system opens a disk are his, adapted for ZyperOS; the page is ZyperOS's own.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod art;
mod bios;
mod cards;
mod carried;
mod closed;
mod device;
mod drive;
mod esmedia;
mod exfat;
mod convert;
mod games;
mod home;
mod image;
mod install;
mod pico8;
mod portmaster;
mod r36s;
mod release;
mod seed;
mod selfupdate;
mod shrink;
mod squashfs;
mod writer;

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, Manager, State};

/// Windows' AutoPlay held off while a card is written. Blanking a card's table
/// makes Windows mount it as one unformatted volume, and AutoPlay then offered
/// to format it, or opened it and said "The directory name is invalid", in the
/// middle of an install (seen 2026-10-24). Windows asks the window in front
/// with the "QueryCancelAutoPlay" message before it shows anything, and an
/// answer of 1 cancels it: the installer's window answers so while it writes.
#[cfg(windows)]
mod autoplay {
    use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
    use windows::core::w;
    use windows::Win32::Foundation::{HWND, LPARAM, LRESULT, WPARAM};
    use windows::Win32::UI::Shell::{DefSubclassProc, SetWindowSubclass};
    use windows::Win32::UI::WindowsAndMessaging::RegisterWindowMessageW;

    pub static HOLD: AtomicBool = AtomicBool::new(false);
    static QUERY: AtomicU32 = AtomicU32::new(0);

    unsafe extern "system" fn answer(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM, _id: usize, _data: usize) -> LRESULT {
        if msg != 0 && msg == QUERY.load(Ordering::Relaxed) && HOLD.load(Ordering::Relaxed) {
            return LRESULT(1);
        }
        DefSubclassProc(hwnd, msg, wp, lp)
    }

    /// The window to answer from: called on its own thread
    pub fn watch(hwnd: isize) {
        unsafe {
            QUERY.store(RegisterWindowMessageW(w!("QueryCancelAutoPlay")), Ordering::Relaxed);
            let _ = SetWindowSubclass(HWND(hwnd as _), Some(answer), 1, 0);
        }
    }
}

/// The write under way, if any: its cancel flag.
#[derive(Default)]
struct Running(Mutex<Option<Arc<AtomicBool>>>);

/// Add games (games.rs): the last look through the player's folders, whose
/// games start's picks name by their ids, and the stop for the look
/// running. A look asked for while another runs stops that one, and only
/// the last asked for is kept: a look that ends after a newer one began is
/// the page's no longer, and its ids name other games (each look is
/// numbered, and the page names the look its picks are from)
#[derive(Default)]
struct Games {
    scan: Mutex<Option<games::Scan>>,
    /// Each folder's own look, and the card it looked at (its volume): a
    /// folder added is looked through alone, the others' looks taken from
    /// here, joined in the page's order (games::merge)
    looked: Mutex<Vec<(PathBuf, Option<PathBuf>, games::Scan)>>,
    stop: Mutex<Arc<AtomicBool>>,
    asked: std::sync::atomic::AtomicU64,
}

/// The last look, when it is the one the page names (`scan`, its number)
fn scan_named<'a>(games: &'a Games, scan: u64) -> Result<std::sync::MutexGuard<'a, Option<games::Scan>>, String> {
    let s = games.scan.lock().unwrap();
    match s.as_ref() {
        None => Err("Look through your folders first.".into()),
        Some(x) if x.id != scan => Err("The games found changed since this list was made. Look through your folders again.".into()),
        Some(_) => Ok(s),
    }
}

/// The EmulationStation lists over the games picked (esmedia.rs), how many
/// of the look's games each is over, and what of them to bring
struct MediaPlan {
    lists: Vec<esmedia::List>,
    games_in: Vec<usize>,
    want: esmedia::Bring,
}

/// Add games: game `index` of `total` (`name`) starts being made into
/// something ("make"), sent ("send") or given its cover ("art"), for the
/// bees on the page; `job`, its place in the picks, for the page's queue.
/// "bios": the BIOS files picked, copied after the games
/// "made": a game made into a .hive with music, for the page's player
/// "media": file `index` of `total` of an EmulationStation list's covers
/// and videos onto the shelf whose tag is `name`, after the games
#[derive(serde::Serialize, Clone)]
struct GamesStep {
    stage: &'static str,
    index: usize,
    total: usize,
    name: String,
    job: Option<usize>,
    #[serde(skip_serializing_if = "Option::is_none")]
    music: Option<Music>,
    /// A game just compressed ("sized"): its files' bytes before, and what
    /// it was made into after, as they are on disk
    #[serde(skip_serializing_if = "Option::is_none")]
    sizes: Option<(u64, u64)>,
}

/// A .hive just made, whose music the page's player can play while the
/// rest are compressed, as Beehive's Music Player plays a pack's: its
/// tracks (MSU-1 number, seconds) and its box art
#[derive(serde::Serialize, Clone)]
struct Music {
    path: PathBuf,
    cover: Option<PathBuf>,
    tracks: Vec<(u16, f64)>,
}

impl Music {
    fn of(hive: &Path, cover: Option<&Path>) -> Option<Music> {
        let m = beehive::hive::manifest(hive).ok()?;
        let tracks: Vec<(u16, f64)> = m.tracks.iter().map(|t| (t.number, t.samples as f64 / 44_100.0)).collect();
        (!tracks.is_empty()).then(|| Music { path: hive.to_path_buf(), cover: cover.map(Path::to_path_buf), tracks })
    }
}

/// The player's tracks open, by the number each was opened as (Beehive's
/// track_open, track_read and track_close)
#[derive(Default)]
struct Streams {
    next: std::sync::atomic::AtomicU32,
    open: Mutex<std::collections::HashMap<u32, Arc<Mutex<beehive::hive::TrackStream>>>>,
}

#[derive(serde::Serialize)]
struct OpenedTrack {
    id: u32,
    /// Its length in sample frames, at 44.1 kHz
    frames: u64,
}

/// Opens one track of a .hive made for the player, which reads it a piece
/// at a time with track_read, so it starts at once, and closes it
#[tauri::command]
async fn track_open(streams: State<'_, Streams>, path: PathBuf, number: u16) -> Result<OpenedTrack, String> {
    let stream = tauri::async_runtime::spawn_blocking(move || beehive::hive::TrackStream::open(&path, number).map_err(|e| format!("{e:#}")))
        .await
        .map_err(|e| e.to_string())??;
    let frames = stream.frames();
    let id = streams.next.fetch_add(1, Ordering::Relaxed);
    streams.open.lock().unwrap().insert(id, Arc::new(Mutex::new(stream)));
    Ok(OpenedTrack { id, frames })
}

/// The next (up to) `frames` frames of an opened track, as little-endian
/// 32-bit floats: the left channel's, then the right's. Empty at its end
#[tauri::command]
async fn track_read(streams: State<'_, Streams>, id: u32, frames: usize) -> Result<tauri::ipc::Response, String> {
    let stream = streams.open.lock().unwrap().get(&id).cloned().ok_or("that track was closed")?;
    tauri::async_runtime::spawn_blocking(move || {
        let samples = stream.lock().unwrap().read(frames.min(441_000)).map_err(|e| format!("{e:#}"))?;
        Ok(tauri::ipc::Response::new(samples.iter().flat_map(|v| v.to_le_bytes()).collect::<Vec<u8>>()))
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
fn track_close(streams: State<'_, Streams>, id: u32) {
    streams.open.lock().unwrap().remove(&id);
}

/// The player's box art: the picture's bytes, only one fetched for a game
/// being added (art.rs puts them in the app's cache)
/// The encoder this computer has for making videos smaller (shrink.rs):
/// "AVFoundation" on a Mac, ffmpeg's path elsewhere, None where there is none
#[tauri::command]
fn video_encoder() -> Option<String> {
    shrink::video_encoder()
}

#[tauri::command]
fn cover_bytes(app: AppHandle, path: PathBuf) -> Result<tauri::ipc::Response, String> {
    let cache = app.path().app_cache_dir().map_err(|e| e.to_string())?;
    if !path.starts_with(&cache) {
        return Err("Not a cover the installer fetched.".into());
    }
    std::fs::read(&path).map(tauri::ipc::Response::new).map_err(|e| e.to_string())
}

/// Add games, before it starts: for each pick, whether it is on the card
/// already and whether what it is made into is in the folder kept already
/// (both asked about), and about how many bytes it needs; the card's free
/// bytes
#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
struct GamesCheck {
    /// Each pick that can't be sent, and why (None for one that can): the
    /// page takes it out and lists it with the games that can't be added
    refused: Vec<Option<String>>,
    on_card: Vec<bool>,
    made_there: Vec<bool>,
    bytes: Vec<u64>,
    free: Option<u64>,
}

#[derive(serde::Serialize, Clone)]
struct ProgressEvent {
    phase: &'static str,
    done: u64,
    total: u64,
}

#[derive(serde::Serialize, Clone)]
struct FinishedEvent {
    ok: bool,
    cancelled: bool,
    message: String,
    /// Whether the card was ejected after a job that finished well, and if
    /// not, why
    ejected: bool,
    eject_error: String,
}

/// The cards in this computer and what is on each. Asks the system for its
/// disks, which takes a moment, so it runs off the window's thread.
#[tauri::command]
async fn list_cards() -> Vec<cards::Card> {
    tauri::async_runtime::spawn_blocking(cards::list).await.unwrap_or_default()
}

/// What the release row installs: for the screen to say which ZyperOS, and to
/// offer the devices it has an image for.
#[derive(serde::Serialize, Clone, Debug, PartialEq)]
struct Latest {
    /// "1.0.5", or "from <file>" with a local image in place of the download
    version: String,
    /// The devices the newest release has a card image for, and those with a
    /// local image: one with neither is In testing on the page, and its card
    /// comes from an image file
    devices: Vec<cards::Device>,
}

/// ZyperOS's latest version and its devices.
#[tauri::command]
async fn latest_zyperos() -> Result<Latest, String> {
    tauri::async_runtime::spawn_blocking(latest).await.map_err(|e| e.to_string())?
}

fn latest() -> Result<Latest, String> {
    // A carried handheld's variable is its image's: offered where that
    // image carries it
    let local: Vec<(cards::Device, PathBuf)> = cards::Device::all()
        .filter_map(|d| local_release(d).map(|p| (d, p)))
        .filter(|(d, p)| !d.carried() || image::carries(p, d.image()).is_ok_and(|c| c.contains(d)))
        .collect();
    let Some((_, path)) = local.first() else {
        let r = release::latest()?;
        return Ok(Latest { version: r.version().to_string(), devices: r.devices() });
    };
    // A local image installs its own device whatever the release has; the
    // others still download, where GitHub answers
    let released = release::latest().map(|r| r.devices()).unwrap_or_default();
    Ok(Latest {
        version: format!("from {}", path.file_name().unwrap_or_default().to_string_lossy()),
        devices: with_local(&released, &local.iter().map(|(d, _)| *d).collect::<Vec<_>>()),
    })
}

/// The released devices and the local ones together, in the page's order
fn with_local(released: &[cards::Device], local: &[cards::Device]) -> Vec<cards::Device> {
    cards::Device::all().filter(|d| released.contains(d) || local.contains(d)).collect()
}

/// The ZyperOS a handheld takes on its Update Channel (release::for_handheld),
/// for Update over Flash Drive's review: "1.2.0"
#[tauri::command]
async fn handheld_release(device: String, test: bool) -> Result<String, String> {
    tauri::async_runtime::spawn_blocking(move || release::for_handheld(&device, test).map(|r| r.version().to_string()))
        .await
        .map_err(|e| e.to_string())?
}

/// A newer installer, if one is out, and whether this one can put it in its
/// own place (selfupdate.rs). Says nothing when GitHub can't be asked: this
/// is only ever a notice.
#[tauri::command]
async fn installer_update(app: AppHandle) -> Option<selfupdate::Offer> {
    let pending = app.state::<selfupdate::Pending>();
    let why = match selfupdate::way(&pending.exe, pending.original()) {
        selfupdate::Way::InPlace => {
            // Tauri's updater first; when its look doesn't work (no
            // latest.json in the latest release, as up to 1.0.5), the
            // releases' look below
            #[cfg(any(target_os = "macos", windows))]
            if let Ok(offer) = selfupdate::check(&app, &pending).await {
                return offer;
            }
            None
        }
        selfupdate::Way::Page(why) => why,
    };
    let version = tauri::async_runtime::spawn_blocking(release::newer_installer).await.ok().flatten()?;
    Some(selfupdate::Offer { version, in_place: false, why: why.map(String::from) })
}

#[cfg(any(target_os = "macos", windows))]
#[derive(serde::Serialize, Clone)]
struct UpdateProgress {
    done: u64,
    /// 0 when the server didn't say
    total: u64,
}

/// Downloads the newer installer installer_update found and checks its
/// signature; its progress arrives as "update-progress" events. It doesn't
/// touch any card, so it may go on during a write.
#[tauri::command]
async fn download_update(app: AppHandle) -> Result<(), String> {
    #[cfg(any(target_os = "macos", windows))]
    {
        let pending = app.state::<selfupdate::Pending>();
        let mut last: Option<std::time::Instant> = None;
        selfupdate::download(&pending, |done, total| {
            if last.is_none_or(|t| t.elapsed().as_millis() >= 100) || Some(done) == total {
                let _ = app.emit("update-progress", UpdateProgress { done, total: total.unwrap_or(0) });
                last = Some(std::time::Instant::now());
            }
        })
        .await
    }
    #[cfg(not(any(target_os = "macos", windows)))]
    {
        let _ = app;
        Err("This installer can't update itself on this system.".into())
    }
}

/// What restart_to_update says during a write; the page keeps offering it
const BEING_WRITTEN: &str = "A card is being written. Restart when it is done.";

/// Puts the downloaded installer in this one's place and opens it. Never
/// during a write; and no write starts while it goes in place.
#[tauri::command]
async fn restart_to_update(app: AppHandle) -> Result<(), String> {
    #[cfg(any(target_os = "macos", windows))]
    {
        let pending = app.state::<selfupdate::Pending>();
        {
            // Under the write's lock: start() looks at installing under it too
            let running = app.state::<Running>();
            let slot = running.0.lock().unwrap();
            if slot.is_some() {
                return Err(BEING_WRITTEN.into());
            }
            pending.installing.store(true, Ordering::SeqCst);
        }
        let handle = app.clone();
        let installed = tauri::async_runtime::spawn_blocking(move || {
            selfupdate::install(&handle.state::<selfupdate::Pending>())
        })
        .await
        .map_err(|e| e.to_string())
        .and_then(|r| r);
        match installed {
            Ok(()) => selfupdate::restart(&app, &pending),
            Err(e) => {
                pending.installing.store(false, Ordering::SeqCst);
                Err(e)
            }
        }
    }
    #[cfg(not(any(target_os = "macos", windows)))]
    {
        let _ = (app, BEING_WRITTEN);
        Err("This installer can't update itself on this system.".into())
    }
}

/// Debug builds only: with ZYPEROS_INSTALLER_SELFUPDATE_TEST naming a file,
/// the window updates the installer as soon as it opens, with no click, and
/// writes each step to that file: for trying an update end to end on this
/// computer with a test key and a local latest.json (installer/README.md).
#[cfg(all(debug_assertions, any(target_os = "macos", windows)))]
async fn selfupdate_test(app: AppHandle, log: PathBuf) {
    use std::io::Write;
    let say = |line: String| {
        if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(&log) {
            let _ = writeln!(f, "{line}");
        }
    };
    let pending = app.state::<selfupdate::Pending>();
    say(format!("running {} from {}", app.package_info().version, pending.exe.display()));
    match selfupdate::check(&app, &pending).await {
        Ok(Some(offer)) => say(format!("offered {}", offer.version)),
        Ok(None) => return say("up to date".into()),
        Err(e) => return say(format!("check failed: {e}")),
    }
    let mut seen = 0;
    if let Err(e) = selfupdate::download(&pending, |done, _| seen = done).await {
        return say(format!("download failed: {e}"));
    }
    say(format!("downloaded and checked {seen} bytes"));
    if let Err(e) = selfupdate::install(&pending) {
        return say(format!("install failed: {e}"));
    }
    say("installed, restarting".into());
    selfupdate::restart(&app, &pending);
}

/// The installer's releases page, in the browser. A fixed address: nothing
/// from the page goes into the command.
#[tauri::command]
fn open_installer_releases() {
    let url = release::INSTALLER_RELEASES;
    #[cfg(target_os = "macos")]
    let opener = "open";
    #[cfg(windows)]
    let opener = "explorer";
    #[cfg(target_os = "linux")]
    let opener = "xdg-open";
    let _ = std::process::Command::new(opener).arg(url).spawn();
}

/// A card image on this computer, chosen instead of a download: what the
/// screen shows of it before anything is written.
#[derive(serde::Serialize, Clone)]
struct LocalImage {
    path: String,
    name: String,
    /// The file's size, and the image's once unpacked
    file_bytes: u64,
    image_bytes: u64,
    device: cards::Device,
    /// The handhelds another's image carries that this one has the files
    /// for (image::carries): the Brick Pro in a Brick image from after it
    carries: Vec<cards::Device>,
    /// Whether a SHA256SUMS beside it names it: then it is checked against
    /// that before it is written. Without one, an .xz still checks itself as
    /// it unpacks (each block has its own check), a plain .img nothing
    checksum: bool,
}

/// A local image looked at: it must be ZyperOS's, for either device, a
/// whole number of sectors once unpacked. Reads it, never writes it.
fn inspect(path: &Path) -> Result<LocalImage, String> {
    let name = path.file_name().unwrap_or_default().to_string_lossy().into_owned();
    let lower = name.to_ascii_lowercase();
    if !(lower.ends_with(".img") || lower.ends_with(".img.xz")) {
        return Err(format!("{name} isn't a card image. Choose an .img.xz or .img file."));
    }
    let meta = std::fs::metadata(path).map_err(|e| format!("Reading {name}: {e}"))?;
    if !meta.is_file() {
        return Err(format!("{name} isn't a file."));
    }
    let image_bytes = image::size(path).map_err(|e| format!("Reading {name}: {e}"))?;
    if image_bytes == 0 || image_bytes % writer::SECTOR != 0 {
        return Err(format!("{name} isn't a whole card image: its size isn't a whole number of sectors."));
    }
    let device = image::device_of(path)
        .map_err(|e| format!("Reading {name}: {e}"))?
        .ok_or_else(|| format!("{name} isn't a ZyperOS card image: it has no PX2BOOT or BRICKBOOT partition."))?;
    let carries = image::carries(path, device).map_err(|e| format!("Reading {name}: {e}"))?;
    Ok(LocalImage {
        path: path.to_string_lossy().into_owned(),
        name,
        file_bytes: meta.len(),
        image_bytes,
        device,
        carries,
        checksum: release::local_sum(path).is_some(),
    })
}

/// A local image, from a path the page has: one dropped on the window.
#[tauri::command]
async fn check_image(path: String) -> Result<LocalImage, String> {
    tauri::async_runtime::spawn_blocking(move || inspect(Path::new(&path)))
        .await
        .map_err(|e| e.to_string())?
}

/// A folder of the player's looked through, its folders too, for the BIOS
/// files the installer knows by name (bios.rs): read for their sizes, never
/// kept. None when the dialog is closed without one.
#[tauri::command]
async fn find_bios(app: AppHandle) -> Result<Option<Vec<bios::Found>>, String> {
    use tauri_plugin_dialog::DialogExt;
    tauri::async_runtime::spawn_blocking(move || {
        match app.dialog().file().set_title("Choose a folder to look for BIOS files in").blocking_pick_folder().map(|p| p.into_path()) {
            None => Ok(None),
            Some(Ok(dir)) => Ok(Some(bios::look(&dir, games::MAX_DEPTH, &|| false).iter().filter_map(|p| bios::found(p)).collect())),
            Some(Err(e)) => Err(format!("Opening that folder: {e}")),
        }
    })
    .await
    .map_err(|e| e.to_string())?
}

/// The player's own copy of a BIOS, for the BIOS panel: read for its size,
/// never kept. None when the dialog is closed without one.
#[tauri::command]
async fn pick_bios(app: AppHandle, key: String) -> Result<Option<bios::Found>, String> {
    use tauri_plugin_dialog::DialogExt;
    let what = bios::ALL.iter().find(|b| b.key == key).ok_or("Unknown BIOS")?;
    let title = format!("Choose your {}", what.names[0].rsplit('/').next().unwrap_or(what.names[0]));
    tauri::async_runtime::spawn_blocking(move || {
        match app.dialog().file().set_title(title).blocking_pick_file().map(|p| p.into_path()) {
            None => Ok(None),
            Some(Ok(path)) => bios::chosen(&key, &path).map(Some),
            Some(Err(e)) => Err(format!("Opening that file: {e}")),
        }
    })
    .await
    .map_err(|e| e.to_string())?
}

/// The system's own file chooser, for a card image: its path, for
/// check_image next (the page says it is reading it meanwhile, as
/// pick_pico8's zip). None when it is closed without one.
#[tauri::command]
async fn pick_image(app: AppHandle) -> Result<Option<String>, String> {
    use tauri_plugin_dialog::DialogExt;
    tauri::async_runtime::spawn_blocking(move || {
        let picked = app
            .dialog()
            .file()
            .set_title("Choose a ZyperOS card image")
            .add_filter("ZyperOS card image", &["xz", "img"])
            .blocking_pick_file();
        match picked.map(|p| p.into_path()) {
            None => Ok(None),
            Some(Ok(path)) => Ok(Some(path.to_string_lossy().into_owned())),
            Some(Err(e)) => Err(format!("Opening that file: {e}")),
        }
    })
    .await
    .map_err(|e| e.to_string())?
}

/// The player's PICO-8 zip, from a path the page has: one dropped on the
/// window. Reads it, never keeps it.
#[tauri::command]
async fn check_pico8(path: String) -> Result<pico8::Chosen, String> {
    tauri::async_runtime::spawn_blocking(move || pico8::look(Path::new(&path)))
        .await
        .map_err(|e| e.to_string())
}

/// PortMaster's latest release and the size of its full installer, for the
/// PortMaster row (portmaster.rs): what "PortMaster for use without Wi-Fi"
/// downloads.
#[tauri::command]
async fn portmaster_latest() -> Result<portmaster::Release, String> {
    tauri::async_runtime::spawn_blocking(portmaster::latest).await.map_err(|e| e.to_string())?
}

/// The system's own file chooser, for the player's PICO-8 zip: its path,
/// for check_pico8 next (the page says "Checking the zip" meanwhile). None
/// when it is closed without one.
#[tauri::command]
async fn pick_pico8(app: AppHandle) -> Result<Option<String>, String> {
    use tauri_plugin_dialog::DialogExt;
    tauri::async_runtime::spawn_blocking(move || {
        let picked = app
            .dialog()
            .file()
            .set_title("Choose your PICO-8 for Raspberry Pi zip")
            .add_filter("PICO-8 for Raspberry Pi", &["zip"])
            .blocking_pick_file();
        match picked.map(|p| p.into_path()) {
            None => Ok(None),
            Some(Ok(path)) => Ok(Some(path.to_string_lossy().into_owned())),
            Some(Err(e)) => Err(format!("Opening that file: {e}")),
        }
    })
    .await
    .map_err(|e| e.to_string())?
}

/// Add games: the system's own chooser, for folders with games in them
/// (`folders`) or game files: their paths, none when it is closed
#[tauri::command]
async fn pick_games(app: AppHandle, folders: bool) -> Result<Vec<String>, String> {
    use tauri_plugin_dialog::DialogExt;
    tauri::async_runtime::spawn_blocking(move || {
        let dialog = app.dialog().file();
        let picked = if folders {
            dialog.set_title("Choose folders with your games").blocking_pick_folders()
        } else {
            dialog.set_title("Choose your games").blocking_pick_files()
        };
        picked
            .unwrap_or_default()
            .into_iter()
            .map(|p| p.into_path().map(|p| p.to_string_lossy().into_owned()).map_err(|e| format!("Opening that: {e}")))
            .collect()
    })
    .await
    .map_err(|e| e.to_string())?
}

/// Add games: the folder games made into something are kept in
#[tauri::command]
async fn pick_keep_folder(app: AppHandle) -> Result<Option<String>, String> {
    use tauri_plugin_dialog::DialogExt;
    tauri::async_runtime::spawn_blocking(move || {
        app.dialog().file().set_title("Choose where to keep the compressed games").blocking_pick_folder()
            .map(|p| p.into_path().map(|p| p.to_string_lossy().into_owned()).map_err(|e| format!("Opening that: {e}")))
            .transpose()
    })
    .await
    .map_err(|e| e.to_string())?
}

/// Add games, before it starts: what Beehive's Send to Device asks about
/// first (games on the card already, compressed games already in the
/// folder kept, the room)
#[tauri::command]
async fn games_check(app: AppHandle, scan: u64, picks: Vec<games::Pick>, card: String, keep: Option<String>)
    -> Result<GamesCheck, String> {
    let jobs = {
        let state = app.state::<Games>();
        let scan = scan_named(&state, scan)?;
        let scan = scan.as_ref().expect("named");
        picks.iter().map(|p| scan.job(p)).collect::<Vec<_>>()
    };
    tauri::async_runtime::spawn_blocking(move || {
        let volume = cards::list().into_iter().find(|c| c.id == card).and_then(|c| c.volume).ok_or(NOT_MOUNTED)?;
        let volume = PathBuf::from(volume);
        let keep = keep.map(PathBuf::from);
        Ok(GamesCheck {
            refused: jobs.iter().map(|j| j.as_ref().err().cloned()).collect(),
            on_card: jobs.iter().map(|j| j.as_ref().is_ok_and(|j| j.on_card(&volume))).collect(),
            made_there: jobs.iter().map(|j| j.as_ref().is_ok_and(|j| keep.as_deref().is_some_and(|k| j.made_there(k)))).collect(),
            bytes: jobs.iter().map(|j| j.as_ref().map_or(0, games::Job::bytes)).collect(),
            free: portmaster::free_bytes(&volume),
        })
    })
    .await
    .map_err(|e| e.to_string())?
}

/// Add games: the player's folders and files looked through for games
/// (games.rs), and which of them the card (`card`, by its id) has already.
/// "scanning" events say how far it got; stop_scan stops it
#[tauri::command]
async fn scan_games(app: AppHandle, paths: Vec<String>, card: Option<String>, media: Option<games::MediaLook>) -> Result<games::Scan, String> {
    // what of the games' lists and media to read: the Covers and videos
    // switches on
    let want = media.unwrap_or(games::MediaLook::ALL);
    let volume = card
        .and_then(|id| cards::list().into_iter().find(|c| c.id == id))
        .and_then(|c| c.volume)
        .map(PathBuf::from);
    let paths: Vec<PathBuf> = paths.into_iter().map(PathBuf::from).collect();
    let state = app.state::<Games>();
    let me = state.asked.fetch_add(1, Ordering::SeqCst) + 1;
    // The look before, if it still runs, stopped: this one is the page's
    let stop = Arc::new(AtomicBool::new(false));
    std::mem::replace(&mut *state.stop.lock().unwrap(), stop.clone()).store(true, Ordering::Relaxed);
    let kept = state.looked.lock().unwrap().clone();
    let a = app.clone();
    let scan = tauri::async_runtime::spawn_blocking(move || {
        // To the page five times a second, and at once when a stage starts
        let mut last = std::time::Instant::now();
        let mut stage = std::mem::discriminant(&games::ScanProgress::Looking { files: 0 });
        let mut seen = |p: games::ScanProgress| {
            let now = std::mem::discriminant(&p);
            if now != stage || last.elapsed().as_millis() >= 200 {
                let _ = a.emit("scanning", p);
                last = std::time::Instant::now();
                stage = now;
            }
        };
        // Each folder: its look kept when it was against this card, else
        // looked through now. One stopped part way is not kept. A kept one
        // that didn't read media now switched on reads that only: its lists
        // and media again, not its games
        let mut looked = Vec::new();
        for p in &paths {
            let had = kept.iter().find(|(at, card, _)| at == p && *card == volume);
            let s = match had {
                Some((_, _, s)) if s.looked.has(want) => s.clone(),
                Some((_, _, s)) => {
                    let mut s = s.clone();
                    let look = s.looked.or(want);
                    games::look_media(&mut s, std::slice::from_ref(p), look, &mut seen);
                    s
                }
                None => games::scan_with(std::slice::from_ref(p), volume.as_deref(), want, &mut seen, &|| stop.load(Ordering::Relaxed)),
            };
            if stop.load(Ordering::Relaxed) {
                break;
            }
            looked.push((p.clone(), volume.clone(), s));
        }
        let all = stop.load(Ordering::Relaxed);
        (games::merge(looked.iter().map(|(_, _, s)| s.clone()).collect()), looked, all)
    })
    .await
    .map_err(|e| e.to_string())?;
    let (mut scan, looked, stopped) = scan;
    scan.id = me;
    let state = app.state::<Games>();
    let mut kept = state.scan.lock().unwrap();
    if state.asked.load(Ordering::SeqCst) != me {
        return Err("A newer look began.".into());
    }
    // the folders now picked, as far as the look got
    if !stopped {
        *state.looked.lock().unwrap() = looked;
    }
    *kept = Some(scan.clone());
    Ok(scan)
}

/// Every BIOS the installer knows, and which the card (`card`, by its id)
/// has in its Bios folder: for the BIOS panel, which works with no game
/// folder looked through
#[derive(serde::Serialize)]
struct BiosInfo {
    known: &'static [bios::Bios],
    on_card: Vec<(&'static str, &'static str, bool)>,
}

#[tauri::command]
fn bios_info(card: Option<String>) -> BiosInfo {
    let volume = card.and_then(|id| cards::list().into_iter().find(|c| c.id == id)).and_then(|c| c.volume);
    BiosInfo { known: bios::ALL, on_card: volume.map(|v| bios::on_card(Path::new(&v))).unwrap_or_default() }
}

/// Stops a look through the player's folders
#[tauri::command]
fn stop_scan(games: State<Games>) {
    games.stop.lock().unwrap().store(true, Ordering::Relaxed);
}

/// Whether game `id` of the last look is on the card (`card`, by its id)
/// on shelf `tag`: for a game whose shelf the player chooses
#[tauri::command]
fn game_on_card(games: State<Games>, scan: u64, id: usize, tag: String, card: String) -> Result<games::OnCard, String> {
    let volume = cards::list().into_iter().find(|c| c.id == card).and_then(|c| c.volume).ok_or(NOT_MOUNTED)?;
    scan_named(&games, scan)?.as_ref().expect("named").on_card(id, &tag, Path::new(&volume))
}

/// A card image to use instead of downloading one, for trying out a build
/// before it is published: the device's own variable (cards::Spec's
/// image_var), ZYPEROS_IMAGE for the Pixel, ZYPEROS_BRICK_IMAGE for the Brick
/// and so on. Its device is released for the page even when the release
/// has no image for it.
fn local_release(device: cards::Device) -> Option<PathBuf> {
    std::env::var_os(device.spec().image_var).map(PathBuf::from)
}

fn find(card_id: &str, size: u64) -> Result<cards::Card, String> {
    let card = cards::list()
        .into_iter()
        .find(|c| c.id == card_id)
        .ok_or("The card isn't there anymore. Put it back in and choose it again.")?;
    // The one confirmed, not another card given the same name by the system
    // since: a card swapped in the same reader gets the same disk
    if card.size_bytes != size {
        return Err("The card in that reader changed. Choose it again.".into());
    }
    // Only the ZYPEROS part of a card, which no update, erase or Add is for
    if card.flash_drive {
        return Err(cards::flash_drive_refused());
    }
    if card.locked {
        return Err("This card is locked: slide the lock switch on its side up, put it back in, and try again.".into());
    }
    Ok(card)
}

/// A new folder for a download, made fresh with a name nobody can guess and
/// open only to this user: nothing else on the computer can have made it
/// first or put its own file in place of the one that was checked, before
/// the write reads it (as root, through the helper, on Linux). Removed with
/// what is in it after the write.
///
/// It is in the app's own cache folder (`cache`, where the closed files are
/// kept), on the disk, and only without one in the temporary folder. On
/// Linux that is /tmp, often a tmpfs in memory with a quota for each user:
/// an image of a few hundred megabytes saved there stopped at "Disk quota
/// exceeded" (1.1.2-rc.2), while the same image chosen as a file wrote.
fn private_dir(cache: Option<&Path>) -> Result<PathBuf, String> {
    use std::hash::{BuildHasher, Hasher};
    let random = std::collections::hash_map::RandomState::new().build_hasher().finish();
    let base = match cache {
        Some(c) => {
            let d = c.join("downloads");
            std::fs::create_dir_all(&d).map_err(|e| format!("Making a folder for the download: {e}"))?;
            d
        }
        None => std::env::temp_dir(),
    };
    let dir = base.join(format!("zyperos-installer-{}-{random:016x}", std::process::id()));
    let mut builder = std::fs::DirBuilder::new();
    #[cfg(unix)]
    std::os::unix::fs::DirBuilderExt::mode(&mut builder, 0o700);
    // Fails if anything is there already: never someone else's folder
    builder.create(&dir).map_err(|e| format!("Making a folder for the download: {e}"))?;
    Ok(dir)
}

/// The image to write, ready: downloaded and checked, or the local file
/// checked against the SHA256SUMS beside it. Returns its path and, for a
/// download, the folder it is in, to be removed after.
fn source(
    device: cards::Device,
    local: Option<PathBuf>,
    cache: Option<&Path>,
    progress: &mut dyn FnMut(writer::Progress),
    cancel: &AtomicBool,
) -> Result<(PathBuf, Option<PathBuf>), String> {
    let cancelled = || cancel.load(Ordering::Relaxed);
    let (path, folder) = match local.or_else(|| local_release(device)) {
        Some(path) => {
            let image = inspect(&path)?;
            if image.device != device.image() {
                return Err(format!("{} is for {}, not {}.", image.name, device_name(image.device), device_name(device)));
            }
            if device.carried() && !image.carries.contains(&device) {
                return Err(older(&image.name, device));
            }
            if let Some(want) = release::local_sum(&path) {
                release::check_local(&path, &want, progress, &cancelled)?;
            }
            (path, None)
        }
        None => {
            let latest = release::latest()?;
            let asset = latest.asset(device.image())?;
            let dir = private_dir(cache)?;
            match release::download(&latest, asset, &dir, progress, &cancelled) {
                Ok(path) => (path, Some(dir)),
                Err(e) => {
                    let _ = std::fs::remove_dir_all(&dir);
                    return Err(e);
                }
            }
        }
    };
    // A release for the wrong device, or not ZyperOS's at all, never goes on,
    // nor one from before a handheld it is to carry
    if let Some(dir) = &folder {
        if image::device_of(&path).ok().flatten() != Some(device.image()) {
            let _ = std::fs::remove_dir_all(dir);
            return Err(format!("The download isn't ZyperOS for {}. Nothing was written.", device_name(device)));
        }
        if device.carried() && !image::carries(&path, device.image()).is_ok_and(|c| c.contains(&device)) {
            let _ = std::fs::remove_dir_all(dir);
            return Err(older("The download", device));
        }
    }
    Ok((path, folder))
}

fn device_name(d: cards::Device) -> &'static str {
    d.spec().the
}

/// An image from before a handheld another's image carries: it has no files
/// for it (carried.rs)
fn older(what: &str, device: cards::Device) -> String {
    format!("{what} is older than {}: it has no {}. Choose a newer image. Nothing was written.", device_name(device),
            carried::files(device).join(" or "))
}

/// What the PICO-8 row says when the card's games partition can't be
/// copied to
const NOT_MOUNTED: &str = "The card's ZYPEROS volume is not mounted.";

/// Where a started card's PICO-8 goes: its mounted games partition
fn games_volume(card: &cards::Card) -> Result<PathBuf, String> {
    card.volume.as_ref().map(PathBuf::from).ok_or_else(|| format!("{NOT_MOUNTED} Nothing was written."))
}

/// What PortMaster for use without Wi-Fi says when the card can't take it
const PM_NOT_STARTED: &str =
    "This card has no ZYPEROS volume for PortMaster's file yet: start it in the handheld once. Nothing was written.";

/// PortMaster's full installer, from PortMaster's latest release into the
/// installer's cache folder (portmaster.rs): before anything is written
fn portmaster_file(
    cache: Option<&Path>,
    progress: &mut dyn FnMut(writer::Progress),
    cancel: &AtomicBool,
) -> Result<PathBuf, String> {
    let cache = cache.ok_or("This computer has no folder for the installer's own files. Nothing was written.")?;
    let release = portmaster::latest()?;
    portmaster::fetch(&release, cache, progress, &|| cancel.load(Ordering::Relaxed))
}

/// The write, once the card is found again: it must still be there, the
/// size the player confirmed, and an update must be onto that device's
/// system. The player's PICO-8 zip is checked first, so a zip that changed
/// writes nothing. PortMaster's file (`portmaster`: an update of a started
/// card, of a device that runs ports) is downloaded next, then the image,
/// then for a device whose images list closed files those its own lists name
/// (closed.rs), into `cache`, so a failed download writes nothing; then the
/// image is written, with PICO-8 and PortMaster's file copied to a
/// started card's games partition just before it (the system write unmounts
/// it), or PICO-8 riding along in the image's boot partition for a card that
/// never started, as every fresh install is; a download is removed after,
/// with its folder. `board` is the R36S's board, whose lines go in its
/// r36s-boot.txt (r36s.rs), None for every other device; `home_off` the systems an erase leaves off
/// the home, for its zyperos-home.txt (home.rs).
#[allow(clippy::too_many_arguments)]
fn write(
    card_id: &str,
    card_size: u64,
    device: cards::Device,
    action: install::Action,
    local: Option<PathBuf>,
    zip: Option<PathBuf>,
    portmaster: bool,
    board: Option<&str>,
    home_off: &[String],
    cache: Option<&Path>,
    progress: &mut dyn FnMut(writer::Progress),
    cancel: &AtomicBool,
) -> Result<(), String> {
    let card = find(card_id, card_size)?;
    // A carried handheld's card is its image's handheld's system
    if action == install::Action::Update && card.device != Some(device.image()) {
        return Err(format!("This card doesn't have ZyperOS for {} on it to update.", device_name(device)));
    }
    let p8 = zip.as_deref().map(pico8::load).transpose()?;
    // A started card being updated keeps its games partition: PICO-8 goes
    // there. Everything else is a card whose first start is still to come
    let into_volume = p8.is_some() && action == install::Action::Update && card.started;
    if into_volume {
        games_volume(&card)?;
    }
    // PortMaster's file only onto a started card's games partition, of a
    // device that runs ports: the page offers it for nothing else
    if portmaster {
        if !device.spec().ports {
            return Err(format!("{} runs no ports, so PortMaster isn't offered for it.", device_name(device)));
        }
        if action != install::Action::Update || !card.started {
            return Err(PM_NOT_STARTED.into());
        }
        games_volume(&card)?;
    }
    let pm_file = portmaster.then(|| portmaster_file(cache, progress, cancel)).transpose()?;
    let (path, folder) = source(device, local, cache, progress, cancel)?;
    let result = closed_files(device, &path, cache, progress, cancel).and_then(|closed| {
        // Found again after the download, which can take minutes: still
        // there, still the same card
        let card = find(card_id, card_size)?;
        let cancelled = || cancel.load(Ordering::Relaxed);
        let rides = match &p8 {
            Some(p) if into_volume => {
                pico8::copy_to(&games_volume(&card)?, p, progress, &cancelled)?;
                None
            }
            Some(_) => zip.as_deref(),
            None => None,
        };
        if let Some(file) = &pm_file {
            portmaster::copy_to(&games_volume(&card)?, file, progress, &cancelled)?;
        }
        // A handheld another's image carries is named in its card's file
        let handheld = device.carried().then(|| device.id());
        install::run(card_id, action, &path, card_size, &closed, rides, board, handheld, home_off, progress, cancel)
    });
    if let Some(dir) = folder {
        let _ = std::fs::remove_dir_all(dir);
    }
    result
}

/// The closed files the image at `path` needs, for a device whose images
/// list them (Spec::closed): its own lists, read from the image, and each
/// file they name fetched into the installer's cache and checked (closed.rs).
/// Nothing for every other device, whose images need none.
fn closed_files(
    device: cards::Device,
    path: &Path,
    cache: Option<&Path>,
    progress: &mut dyn FnMut(writer::Progress),
    cancel: &AtomicBool,
) -> Result<closed::Fetched, String> {
    if !device.spec().closed {
        return Ok(closed::Fetched::default());
    }
    // A Cell, as both progress closures below tell the one `progress`
    let progress = std::cell::RefCell::new(progress);
    closed::for_image(
        &|| image::open(path),
        cache.map(|c| c.join("brick-closed")).as_deref(),
        &closed::http_get,
        &mut |done, total| (*progress.borrow_mut())(writer::Progress::Reading { done, total }),
        &mut |done, total| (*progress.borrow_mut())(writer::Progress::Fetching { done, total }),
        &|| cancel.load(Ordering::Relaxed),
    )
}

/// Add: the player's PICO-8 into Bios/PICO-8, and PortMaster's file into
/// Roms/Ports/PortMaster-offline, on a started card's mounted games
/// partition, and nothing else. No system is written, so no disk is opened
/// and no password asked. PortMaster's file is downloaded first, so a failed
/// download writes nothing.
fn add(
    card_id: &str,
    card_size: u64,
    zip: Option<&Path>,
    portmaster: bool,
    cache: Option<&Path>,
    progress: &mut dyn FnMut(writer::Progress),
    cancel: &AtomicBool,
) -> Result<(), String> {
    let card = find(card_id, card_size)?;
    if card.device.is_none() || !card.started {
        return Err("This card has no ZYPEROS volume for them to go in yet. Nothing was written.".into());
    }
    if zip.is_none() && !portmaster {
        return Err(NOTHING_TO_ADD.into());
    }
    if portmaster && !card.device.is_some_and(|d| d.spec().ports) {
        return Err("This card's handheld runs no ports, so PortMaster isn't offered for it.".into());
    }
    games_volume(&card)?;
    let p8 = zip.map(pico8::load).transpose()?;
    let pm_file = portmaster.then(|| portmaster_file(cache, progress, cancel)).transpose()?;
    // Found again after the download, which can take minutes: still there,
    // still the same card
    let volume = games_volume(&find(card_id, card_size)?)?;
    let cancelled = || cancel.load(Ordering::Relaxed);
    if let Some(p8) = &p8 {
        pico8::copy_to(&volume, p8, progress, &cancelled)?;
    }
    if let Some(file) = &pm_file {
        portmaster::copy_to(&volume, file, progress, &cancelled)?;
    }
    Ok(())
}

const NOTHING_TO_ADD: &str = "Choose your PICO-8 zip, or PortMaster, first.";

/// Add games (games.rs): the games picked onto the card's ZYPEROS volume,
/// once the card is found again, still the one chosen. A handheld's Flash
/// Drive takes them too, as its own volume (drive::volume): only files under
/// Roms/ are written, never its system. As Beehive does it: the games to
/// make into something are made first (convert.rs), into `keep` or, to be
/// deleted after, the app's cache; then sent, one at a time
#[allow(clippy::too_many_arguments)]
fn add_games(
    card_id: &str,
    size: u64,
    jobs: &[games::Job],
    bios: &[bios::Pick],
    keep: Option<&Path>,
    cache: Option<&Path>,
    media: &MediaPlan,
    progress: &mut dyn FnMut(writer::Progress),
    step: &dyn Fn(GamesStep),
    cancel: &AtomicBool,
) -> Result<games::Sent, String> {
    let card = cards::list()
        .into_iter()
        .find(|c| c.id == card_id)
        .ok_or("The card isn't there anymore. Put it back in and choose it again.")?;
    if card.size_bytes != size {
        return Err("The card in that reader changed. Choose it again.".into());
    }
    if card.locked {
        return Err("This card is locked: slide the lock switch on its side up, put it back in, and try again.".into());
    }
    // A card in a reader: ZyperOS's, its ZYPEROS made. A Flash Drive: one
    // whose handheld left its note on it, so ZyperOS's
    let zyperos = if card.flash_drive {
        card.handheld.is_some()
    } else {
        card.device.is_some() && card.started && card.os.as_deref() == Some("ZyperOS")
    };
    if !zyperos {
        return Err("This card has no ZYPEROS volume with ZyperOS on it for games yet. Nothing was written.".into());
    }
    let volume = games_volume(&card)?;
    if card.flash_drive {
        drive::volume(&volume)?;
    }
    let stopped = || cancel.load(Ordering::Relaxed);
    let mut sent = games::Sent::default();
    // Made into something first: in the folder kept, or a folder of the
    // app's cache that goes when the games are on the card
    let work = match keep {
        Some(k) => k.to_path_buf(),
        None => cache.ok_or("The installer has no cache folder to compress the games in.")?.join("games"),
    };
    if keep.is_none() {
        let _ = std::fs::remove_dir_all(&work);
    }
    // A pause left from a job before is not this one's
    *PAUSED.lock().unwrap() = false;
    let to_make: Vec<usize> = (0..jobs.len()).filter(|i| jobs[*i].make != convert::Make::Same).collect();
    let mut items = Vec::new();
    let total_make = to_make.len() as u64 * 1000;
    for (i, job) in jobs.iter().enumerate() {
        let k = to_make.iter().position(|x| *x == i);
        if let Some(k) = k {
            if stopped() {
                break;
            }
            step(GamesStep { stage: "make", index: k, total: to_make.len(), name: job.name().to_string(), job: Some(i), music: None, sizes: None });
            let base = k as u64 * 1000;
            let at = std::sync::Mutex::new(0u64);
            let mut shown = None;
            let report = |f: f64| {
                *at.lock().unwrap() = base + (f.clamp(0.0, 1.0) * 1000.0) as u64;
                pause_point(cancel);
            };
            let made = std::thread::scope(|s| {
                let h = s.spawn(|| job.prepare(&work, &report, cancel));
                // The share made, to the page, from this thread (progress
                // isn't Sync): as the game's packing moves it
                while !h.is_finished() {
                    let now = *at.lock().unwrap();
                    if shown != Some(now) {
                        progress(writer::Progress::GameMake { done: now, total: total_make });
                        shown = Some(now);
                    }
                    std::thread::park_timeout(std::time::Duration::from_millis(100));
                }
                h.join().unwrap_or_else(|_| Err("the compressing stopped unexpectedly".into()))
            });
            progress(writer::Progress::GameMake { done: base + 1000, total: total_make });
            match made {
                Ok(placed) => {
                    sent.made += 1;
                    let compressed = matches!(job.make, convert::Make::Hive | convert::Make::Chd);
                    // A .hive gets its pictures inside, as Beehive's packs
                    // have them (art.rs), before it goes on the card
                    let mut cover = None;
                    if job.make == convert::Make::Hive {
                        if let Some(cache) = cache {
                            match placed.files.first().map(|f| art::into_hive(&f.0, placed.folder, job.name(), cache)) {
                                Some(Ok(Ok(pic))) => cover = Some(pic),
                                Some(Ok(Err(art::Cover::NoMatch))) => sent.no_cover.push((job.name().to_string(), "libretro-thumbnails has no box art that fits it".into())),
                                Some(Ok(Err(_))) | None => {}
                                Some(Err(e)) => sent.no_cover.push((job.name().to_string(), e)),
                            }
                        }
                    }
                    // Its pictures went inside it, so it is a new size: what
                    // the copy is checked against (and a .chd measured too,
                    // for the page's savings)
                    let mut placed = placed;
                    if compressed {
                        let measured: Result<(), String> = placed.files.iter_mut().try_for_each(|f| {
                            f.2 = std::fs::metadata(&f.0).map_err(|e| format!("Reading {}: {e}", f.0.display()))?.len();
                            Ok(())
                        });
                        if let Err(e) = measured {
                            sent.failed.push((job.name().to_string(), e));
                            continue;
                        }
                    }
                    if compressed {
                        let after = placed.files.iter().map(|f| f.2).sum();
                        step(GamesStep { stage: "sized", index: k, total: to_make.len(), name: job.name().to_string(), job: Some(i), music: None,
                                         sizes: Some((job.source_bytes(), after)) });
                    }
                    if job.make == convert::Make::Hive {
                        if let Some(music) = placed.files.first().and_then(|f| Music::of(&f.0, cover.as_deref())) {
                            step(GamesStep { stage: "made", index: k, total: to_make.len(), name: job.name().to_string(), job: Some(i), music: Some(music), sizes: None });
                        }
                    }
                    items.push(games::Item { index: i, name: job.name().to_string(), placed, overwrite: job.overwrite, compressed, cover });
                }
                Err(_) if stopped() => break,
                Err(e) => sent.failed.push((job.name().to_string(), e)),
            }
        } else {
            match job.prepare(&work, &|_| {}, cancel) {
                Ok(placed) => items.push(games::Item { index: i, name: job.name().to_string(), placed, overwrite: job.overwrite,
                                                      compressed: false, cover: None }),
                Err(e) => sent.failed.push((job.name().to_string(), e)),
            }
        }
    }
    if stopped() {
        sent.stopped = true;
    } else {
        let n = items.len();
        games::send(&volume, &items, &mut sent, progress,
                    &|k, name| step(GamesStep { stage: "send", index: k, total: n, name: name.to_string(), job: Some(items[k].index), music: None, sizes: None }), &stopped);
        // What the games copied were before they were made into anything:
        // the room compressing saved
        sent.source_bytes = sent.copied_items.iter().map(|&k| jobs[items[k].index].source_bytes()).sum();
        // Each EmulationStation list over the games copied, onto their
        // shelves (esmedia.rs): their entries, as each game is named on the
        // card, and their covers and videos; a list's every cover and video,
        // and every entry, when all its games were picked and copied
        let want = media.want;
        if !stopped() && (want.details || want.covers || want.videos) {
            let mut shelves: std::collections::BTreeMap<(usize, &'static str), Vec<usize>> = Default::default();
            for &k in &sent.copied_items {
                if let Some(m) = &jobs[items[k].index].media {
                    shelves.entry((m.list, items[k].placed.folder)).or_default().push(k);
                }
            }
            let picked_in = |li: usize| jobs.iter().filter(|j| j.media.as_ref().is_some_and(|m| m.list == li)).count();
            for ((li, folder), ks) in &shelves {
                if stopped() {
                    break;
                }
                let Some(list) = media.lists.get(*li) else { continue };
                let whole = picked_in(*li) == media.games_in.get(*li).copied().unwrap_or(usize::MAX) && ks.len() == picked_in(*li);
                let files: Vec<(PathBuf, bool)> = if whole {
                    esmedia::everything(list, true, true).into_iter().map(|(p, _, v)| (p, v)).collect()
                } else {
                    let mut f: Vec<(PathBuf, bool)> = Vec::new();
                    for &k in ks {
                        let m = jobs[items[k].index].media.as_ref().expect("grouped by its media");
                        for (p, v) in m.covers.iter().map(|c| (&c.0, false)).chain(m.videos.iter().map(|c| (&c.0, true))) {
                            if !f.iter().any(|(q, _)| q == p) {
                                f.push((p.clone(), v));
                            }
                        }
                    }
                    f
                };
                let s = esmedia::ShelfMedia {
                    list,
                    folder,
                    games: ks.iter().map(|&k| (jobs[items[k].index].media.as_ref().and_then(|m| m.entry), games::launch_of(&items[k].placed))).collect(),
                    whole,
                    media: files,
                };
                let tag = jobs[items[ks[0]].index].tag;
                let each = |done: usize, total: usize| {
                    step(GamesStep { stage: "media", index: done, total, name: tag.to_string(), job: None, music: None, sizes: None });
                };
                // Each made smaller first where asked (shrink.rs), kept in the
                // cache; one that can't be goes as it is, and is reported
                let unshrunk = std::cell::RefCell::new(Vec::new());
                let sizes = std::cell::Cell::new((0u64, 0u64));
                let make = |p: &Path, video: bool| -> Result<PathBuf, String> {
                    let made = match (cache, video, want.cover_level, want.video_level) {
                        (Some(c), false, Some(l), _) => Some(shrink::cover(p, l, c)),
                        (Some(c), true, _, Some(l)) => Some(shrink::video(p, l, c)),
                        _ => None,
                    };
                    let Some(made) = made else { return Ok(p.to_path_buf()) };
                    let to = made.unwrap_or_else(|e| {
                        unshrunk.borrow_mut().push((p.display().to_string(), e));
                        p.to_path_buf()
                    });
                    let len = |f: &Path| std::fs::metadata(f).map(|m| m.len()).unwrap_or(0);
                    let (a, b) = sizes.get();
                    sizes.set((a + len(p), b + len(&to)));
                    Ok(to)
                };
                let r = esmedia::bring(&volume, &s, want, &games::put_file, &make, &each, &stopped, &mut sent.media);
                sent.media.as_they_were.append(&mut unshrunk.borrow_mut());
                let (a, b) = sizes.get();
                sent.media.bytes_before += a;
                sent.media.bytes_after += b;
                if let Err(e) = r {
                    sent.media.failed.push((list.dir.join("gamelist.xml").display().to_string(), e));
                }
            }
        }
        // Each compressed game copied gets its cover on the card (art.rs),
        // where libretro has one: a .hive's the one put inside it
        if let Some(cache) = cache {
            let copied: Vec<usize> = std::mem::take(&mut sent.copied_items).into_iter().filter(|&k| items[k].compressed).collect();
            let total = copied.len() as u64;
            for (done, &k) in copied.iter().enumerate() {
                if stopped() {
                    break;
                }
                progress(writer::Progress::GameArt { done: done as u64, total });
                let it = &items[k];
                // One whose own list brought its cover has it
                if want.covers && jobs[it.index].media.as_ref().is_some_and(|m| !m.covers.is_empty()) {
                    continue;
                }
                step(GamesStep { stage: "art", index: done, total: copied.len(), name: it.name.clone(), job: Some(it.index), music: None, sizes: None });
                let rel = games::launch_of(&it.placed);
                let r = match &it.cover {
                    Some(pic) => art::place(&volume, it.placed.folder, &rel, pic, &games::put_file),
                    // A .hive with none found has said so already
                    None if it.placed.files.first().is_some_and(|f| f.0.extension().is_some_and(|e| e == "hive")) => continue,
                    None => art::cover(&volume, it.placed.folder, &rel, &it.name, cache, &games::put_file),
                };
                match r {
                    Ok(art::Cover::Put(_)) => sent.covers += 1,
                    Ok(art::Cover::Had | art::Cover::NoCollection) => {}
                    Ok(art::Cover::NoMatch) => sent.no_cover.push((it.name.clone(), "libretro-thumbnails has no box art that fits it".into())),
                    Err(e) => sent.no_cover.push((it.name.clone(), e)),
                }
            }
            progress(writer::Progress::GameArt { done: total, total });
        }
        // The BIOS files picked, into Bios/ (bios.rs)
        if !stopped() && !bios.is_empty() {
            step(GamesStep { stage: "bios", index: 0, total: bios.len(), name: String::new(), job: None, music: None, sizes: None });
            (sent.bios, sent.bios_failed) = bios::copy(&volume, bios, &games::put_file);
        }
    }
    if keep.is_none() {
        let _ = std::fs::remove_dir_all(&work);
    }
    Ok(sent)
}

/// Update over Flash Drive (drive.rs): the release the handheld takes on its
/// Update Channel, its System Update files put in one folder on the card the
/// handheld's Flash Drive is. Only a Flash Drive, never a card in a reader
/// (find() and cards::writable keep refusing a Flash Drive every other job);
/// nothing but that folder is written, and no password is asked
fn update_over_drive(
    card_id: &str,
    size: u64,
    device: cards::Device,
    cache: Option<&Path>,
    progress: &mut dyn FnMut(writer::Progress),
    cancel: &AtomicBool,
) -> Result<(), String> {
    let card = cards::list()
        .into_iter()
        .find(|c| c.id == card_id)
        .ok_or("The handheld's Flash Drive isn't there anymore. Start Flash Drive on it again, and choose it again.")?;
    if card.size_bytes != size {
        return Err("The drive changed. Choose it again.".into());
    }
    if !card.flash_drive {
        return Err("Only a handheld's Flash Drive takes an update this way. Nothing was written.".into());
    }
    let root = card.volume.ok_or("The Flash Drive's ZYPEROS volume is not mounted.")?;
    drive::volume(Path::new(&root))?;
    let handheld = card.handheld.ok_or(
        "The handheld says nothing of itself on its Flash Drive: its ZyperOS is older than Update over Flash Drive. \
         Put its card in a card reader and choose Update.",
    )?;
    if handheld.device != device.id() {
        return Err(format!("This Flash Drive is {}'s. Go back to Handheld to choose it.",
                           cards::Device::from_id(&handheld.device).map_or("another handheld", |d| d.spec().the)));
    }
    let release = release::for_handheld(&handheld.device, handheld.test)?;
    let sums = release::sums(&release)?;
    let cancelled = || cancel.load(Ordering::Relaxed);
    drive::stage(
        Path::new(&root),
        &handheld,
        &release,
        &sums,
        &mut |asset, dir, progress| release::download_against(&release, &sums, asset, dir, progress, &cancelled),
        &closed::http_get,
        cache,
        &portmaster::free_bytes,
        progress,
        &cancelled,
    )
    .map(|_| ())
}

/// What start does: a write (update, fresh), Add alone (PICO-8,
/// PortMaster's file, or both), or Update over Flash Drive
#[derive(Clone, Copy, PartialEq)]
enum Job {
    Write(install::Action),
    Add,
    Drive,
    Games,
}

/// Starts a job; progress and the end arrive as "progress" and "finished"
/// events. `action` is update, fresh, add (no system: PICO-8, PortMaster's
/// file, or both) or drive (Update over Flash Drive); `size` is the card's size as the player confirmed it;
/// `image` a local card image, or none to download the latest release;
/// `pico8` the player's PICO-8 zip, to go on the card too; `portmaster`
/// PortMaster for use without Wi-Fi, onto a started card (portmaster.rs);
/// `board` the device's board (cards::Spec's boards, the R36S's), whose
/// lines (its panel or clone board, and a handheld it names) go in its
/// r36s-boot.txt, and nothing for a device with no boards to pick; `systems_off` the tags of the systems an erase leaves off the
/// home (home.rs), and nothing for every system on.
#[allow(clippy::too_many_arguments)]
#[tauri::command]
fn start(app: AppHandle, running: State<Running>, card: String, size: u64, device: String, action: String,
         image: Option<String>, pico8: Option<String>, portmaster: Option<bool>, board: Option<String>,
         systems_off: Option<Vec<String>>, games: Option<Vec<games::Pick>>, keep: Option<String>,
         bios: Option<Vec<bios::Pick>>, scan: Option<u64>, media: Option<esmedia::Bring>)
         -> Result<(), String> {
    let zip = pico8;
    let portmaster = portmaster.unwrap_or(false);
    let device = cards::Device::from_id(&device).ok_or("Unknown device")?;
    let r36s_board = board_for(device, board.as_deref())?;
    let job = match (action.as_str(), install::Action::parse(&action)) {
        ("add", _) => Job::Add,
        ("drive", _) => Job::Drive,
        ("games", _) => Job::Games,
        (_, Some(a)) => Job::Write(a),
        _ => return Err("Unknown action".into()),
    };
    let local = image.filter(|p| !p.is_empty()).map(PathBuf::from);
    let zip = zip.filter(|p| !p.is_empty()).map(PathBuf::from);
    if job == Job::Add && zip.is_none() && !portmaster {
        return Err(NOTHING_TO_ADD.into());
    }
    // The home's systems, for an erase only (the page's Systems step), and
    // checked before anything is downloaded
    let home_off = match job {
        Job::Write(install::Action::Fresh | install::Action::FreshLater) => systems_off.unwrap_or_default(),
        _ => Vec::new(),
    };
    home::text(&home_off)?;
    let bios = bios.unwrap_or_default();
    // Add games: each game picked, on its shelf, from the last look, and
    // the EmulationStation lists over them
    let mut plan = MediaPlan { lists: Vec::new(), games_in: Vec::new(), want: media.unwrap_or_default() };
    let jobs: Vec<games::Job> = if job == Job::Games {
        let picks = games.unwrap_or_default();
        if picks.is_empty() && bios.is_empty() {
            return Err("Choose the games to add first.".into());
        }
        // (BIOS files only: no look needed, none may have been made)
        if picks.is_empty() {
            Vec::new()
        } else {
            let state = app.state::<Games>();
            let scan = scan_named(&state, scan.ok_or("Look through your folders first.")?)?;
            let scan = scan.as_ref().expect("named");
            plan.lists = scan.es.clone();
            plan.games_in = (0..scan.es.len()).map(|li| scan.media.iter().flatten().filter(|m| m.list == li).count()).collect();
            picks.iter().map(|p| scan.job(p)).collect::<Result<_, _>>()?
        }
    } else {
        Vec::new()
    };
    let cancel = Arc::new(AtomicBool::new(false));
    {
        let mut slot = running.0.lock().unwrap();
        if slot.is_some() {
            return Err("A card is already being written.".into());
        }
        // The new installer going in place, just before it restarts
        if app.state::<selfupdate::Pending>().installing.load(Ordering::SeqCst) {
            return Err("The installer is updating itself, and opens again in a moment.".into());
        }
        *slot = Some(cancel.clone());
    }
    std::thread::spawn(move || {
        let mut last = std::time::Instant::now();
        let mut last_phase = "";
        let mut progress = |p: writer::Progress| {
            let (phase, done, total) = match p {
                writer::Progress::Downloading { done, total } => ("downloading", done, total),
                writer::Progress::Verifying { done, total } => ("verifying", done, total),
                writer::Progress::Reading { done, total } => ("reading", done, total),
                writer::Progress::Fetching { done, total } => ("fetching", done, total),
                writer::Progress::Writing { done, total } => ("writing", done, total),
                writer::Progress::Checking { done, total } => ("checking", done, total),
                writer::Progress::Pico8 { done, total } => ("pico8", done, total),
                writer::Progress::Pico8Check { done, total } => ("pico8check", done, total),
                writer::Progress::PortMaster { done, total } => ("pmdownload", done, total),
                writer::Progress::PortMasterCopy { done, total } => ("pmcopy", done, total),
                writer::Progress::PortMasterCheck { done, total } => ("pmcheck", done, total),
                writer::Progress::Formatting { done, total } => ("formatting", done, total),
                writer::Progress::Seed { done, total } => ("seed", done, total),
                writer::Progress::GameCopy { done, total } => ("gamecopy", done, total),
                writer::Progress::GameMake { done, total } => ("gamemake", done, total),
                writer::Progress::GameArt { done, total } => ("gameart", done, total),
            };
            // A new phase always gets through: the screen tells a stop before
            // anything was written from one after
            if phase != last_phase || done == total || last.elapsed().as_millis() >= 100 {
                let _ = app.emit("progress", ProgressEvent { phase, done, total });
                last = std::time::Instant::now();
                last_phase = phase;
            }
        };
        #[cfg(windows)]
        autoplay::HOLD.store(true, Ordering::Relaxed);
        // The closed files and PortMaster's file are kept between
        // installs in the app's own cache folder, so a second card needs no
        // download; never a shared one
        let cache = app.path().app_cache_dir().ok();
        let result = match job {
            Job::Add => add(&card, size, zip.as_deref(), portmaster, cache.as_deref(), &mut progress, &cancel),
            Job::Drive => update_over_drive(&card, size, device, cache.as_deref(), &mut progress, &cancel),
            Job::Games => {
                let keep = keep.as_deref().filter(|k| !k.is_empty()).map(Path::new);
                let step = |s: GamesStep| {
                    let _ = app.emit("games-step", s);
                };
                add_games(&card, size, &jobs, &bios, keep, cache.as_deref(), &plan, &mut progress, &step, &cancel).and_then(|sent| {
                    let _ = app.emit("games-copied", &sent);
                    // Stopped, or the card gone: not finished, nothing to eject
                    if sent.stopped {
                        Err("cancelled".into())
                    } else if sent.card_removed.is_some() {
                        Err("The card was taken out before every game was on it.".into())
                    } else {
                        Ok(())
                    }
                })
            }
            Job::Write(action) => write(&card, size, device, action, local, zip, portmaster, r36s_board, &home_off,
                                        cache.as_deref(), &mut progress, &cancel),
        };
        // A card that finished well is ejected, ready to take out; one that
        // didn't stays, to be written again. One set up here for its games
        // (Add games now) stays too: the page goes on to Add games for it
        let keep_in = job == Job::Write(install::Action::Fresh);
        let eject = (result.is_ok() && !keep_in).then(|| {
            let _ = app.emit("progress", ProgressEvent { phase: "ejecting", done: 0, total: 0 });
            device::eject(&card)
        });
        #[cfg(windows)]
        autoplay::HOLD.store(false, Ordering::Relaxed);
        if let Some(r) = app.try_state::<Running>() {
            *r.0.lock().unwrap() = None;
        }
        let cancelled = matches!(&result, Err(e) if e == "cancelled");
        let (ok, message) = match result {
            Ok(()) => (true, String::new()),
            Err(e) => (false, e),
        };
        let ejected = matches!(eject, Some(Ok(())));
        let eject_error = eject.and_then(Result::err).unwrap_or_default();
        let _ = app.emit("finished", FinishedEvent { ok, cancelled, message, ejected, eject_error });
    });
    Ok(())
}

/// A device's boards, for the page's board choice (cards::Spec's boards, the
/// R36S's from r36s.rs): none for a device whose card is the same on every
/// board, and for an id this installer doesn't know
#[tauri::command]
fn boards(device: String) -> Vec<r36s::Board> {
    cards::Device::from_id(&device).map(|d| d.spec().boards.to_vec()).unwrap_or_default()
}

/// The board a write puts the lines of in r36s-boot.txt (r36s::into_boot:
/// its panel or clone board, and a handheld it names): the picked board's
/// id; None for the default (the card's own panel 4) and for every device
/// with no boards to pick, whatever the page sends
fn board_for(device: cards::Device, board: Option<&str>) -> Result<Option<&'static str>, String> {
    let boards = device.spec().boards;
    if boards.is_empty() {
        return Ok(None);
    }
    match board {
        None | Some("") => Ok(None),
        Some(id) => Ok(boards
            .iter()
            .find(|b| b.id == id)
            .map(|b| (b.panel.is_some() || b.clone.is_some()).then_some(b.id))
            .ok_or_else(|| format!("Unknown {} board", device.spec().name))?),
    }
}

/// The games partition of a card just set up here (Add games now), opened
/// for Add games where this computer doesn't open it itself
#[tauri::command]
async fn open_games(card: String) -> Result<(), String> {
    tauri::async_runtime::spawn_blocking(move || cards::open_games(&card)).await.map_err(|e| e.to_string())?
}

/// A card ejected for taking out: one set up here for its games whose
/// player chose not to add any now
#[tauri::command]
async fn eject_card(card: String) -> Result<(), String> {
    tauri::async_runtime::spawn_blocking(move || device::eject(&card)).await.map_err(|e| e.to_string())?
}

/// Stops the job at the next chunk; a compressing paused wakes to stop.
#[tauri::command]
fn cancel(running: State<Running>) {
    if let Some(c) = running.0.lock().unwrap().as_ref() {
        // Under the pause's lock, so a pause about to wait sees it
        let _held = PAUSED.lock().unwrap();
        c.store(true, Ordering::Relaxed);
        RESUME.notify_all();
    }
}

/// Add games' compressing, paused (the page's Pause) or going on: it stops
/// where the game being compressed next says how far it got
static PAUSED: Mutex<bool> = Mutex::new(false);
static RESUME: std::sync::Condvar = std::sync::Condvar::new();

#[tauri::command]
fn pause_compressing(paused: bool) {
    *PAUSED.lock().unwrap() = paused;
    RESUME.notify_all();
}

/// Waits here while compressing is paused, until it goes on or is stopped
fn pause_point(cancel: &AtomicBool) {
    let mut paused = PAUSED.lock().unwrap();
    while *paused && !cancel.load(Ordering::Relaxed) {
        paused = RESUME.wait(paused).unwrap();
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.get(1).map(String::as_str) == Some("--write") {
        std::process::exit(install::helper(&args[2..]));
    }
    // The cards the window would offer, as JSON, and nothing else: reads
    // only. For checking on a new system (and in CI) that no fixed or system
    // disk is ever listed.
    if args.get(1).map(String::as_str) == Some("--list") {
        println!("{}", serde_json::to_string_pretty(&cards::list()).unwrap_or_default());
        return;
    }
    // Read now: an update on Windows renames this exe before it restarts
    let exe = std::env::current_exe().unwrap_or_default();
    #[cfg(windows)]
    selfupdate::remove_kept_aside(&exe);
    let builder = tauri::Builder::default().plugin(tauri_plugin_dialog::init());
    #[cfg(any(target_os = "macos", windows))]
    let builder = builder.plugin(tauri_plugin_updater::Builder::new().build());
    builder
        .manage(Running::default())
        .manage(Games::default())
        .manage(Streams::default())
        .manage(selfupdate::Pending::new(exe))
        .setup(|_app| {
            #[cfg(windows)]
            if let Some(Ok(hwnd)) = _app.get_webview_window("main").map(|w| w.hwnd()) {
                autoplay::watch(hwnd.0 as isize);
            }
            #[cfg(all(debug_assertions, any(target_os = "macos", windows)))]
            if let Some(log) = std::env::var_os("ZYPEROS_INSTALLER_SELFUPDATE_TEST") {
                tauri::async_runtime::spawn(selfupdate_test(_app.handle().clone(), log.into()));
            }
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![list_cards, latest_zyperos, installer_update, download_update,
                                                 restart_to_update, open_installer_releases, check_image, pick_image, pick_bios, find_bios, bios_info, pause_compressing, track_open, track_read, track_close, cover_bytes, video_encoder, open_games, eject_card,
                                                 check_pico8, pick_pico8, portmaster_latest, boards, start,
                                                 cancel, handheld_release, pick_games, scan_games, stop_scan,
            pick_keep_folder,
            games_check,
                                                 game_on_card])
        .run(tauri::generate_context!())
        .expect("ZyperOS Installer could not start");
}

#[cfg(test)]
mod tests {
    use super::cards::dev;

    /// A local image's device is offered beside the release's, in the page's
    /// order: a Brick image to try is offered when the release has the Pixel
    /// 2 only
    #[test]
    fn offers_a_local_images_device_too() {
        use super::with_local;
        assert_eq!(with_local(&[dev("pixel2")], &[]), vec![dev("pixel2")]);
        assert_eq!(with_local(&[dev("pixel2")], &[dev("brick")]), vec![dev("pixel2"), dev("brick")]);
        assert_eq!(with_local(&[], &[dev("brick")]), vec![dev("brick")], "GitHub not answering");
        assert_eq!(with_local(&[dev("brick"), dev("pixel2")], &[dev("pixel2")]), vec![dev("pixel2"), dev("brick")]);
    }

    /// Only the R36S gets a panel, and only from a board it knows
    #[test]
    fn only_the_r36s_gets_a_panel() {
        use super::board_for;
        assert_eq!(board_for(dev("r36s"), Some("v22")), Ok(Some("v22")));
        assert_eq!(board_for(dev("r36s"), Some("v12-panel0")), Ok(Some("v12-panel0")));
        assert_eq!(board_for(dev("r36s"), Some("v2p1")), Ok(Some("v2p1")), "a clone board");
        assert_eq!(board_for(dev("r36s"), Some("hl-r36h-v21")), Ok(Some("hl-r36h-v21")), "the R36H's");
        assert_eq!(board_for(dev("r36s"), Some("not-sure")), Ok(None), "the card's own default");
        assert_eq!(board_for(dev("r36s"), None), Ok(None));
        assert!(board_for(dev("r36s"), Some("panel-9")).is_err());
        for d in [dev("pixel2"), dev("brick"), dev("smartpro")] {
            assert_eq!(board_for(d, Some("v22")), Ok(None), "{d:?}");
            assert_eq!(board_for(d, None), Ok(None), "{d:?}");
        }
    }

    #[test]
    fn a_download_folder_is_new_and_private() {
        let a = super::private_dir(None).unwrap();
        let b = super::private_dir(None).unwrap();
        assert_ne!(a, b, "a name of its own each time");
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(std::fs::metadata(&a).unwrap().permissions().mode() & 0o777, 0o700);
        }
        std::fs::remove_dir(&a).unwrap();
        std::fs::remove_dir(&b).unwrap();
    }

    /// The download goes into the app's cache folder, on the disk, never the
    /// temporary folder when there is a cache: Linux's /tmp is often memory
    /// with a quota, which a download outgrew (1.1.2-rc.2)
    #[test]
    fn a_download_goes_into_the_apps_cache() {
        let cache = std::env::temp_dir().join(format!("zyperos-installer-cache-test-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&cache);
        let a = super::private_dir(Some(&cache)).unwrap();
        let b = super::private_dir(Some(&cache)).unwrap();
        assert_eq!(a.parent(), Some(cache.join("downloads").as_path()), "in the cache, not {}", a.display());
        assert_ne!(a, b, "a name of its own each time");
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(std::fs::metadata(&a).unwrap().permissions().mode() & 0o777, 0o700);
        }
        std::fs::remove_dir_all(&cache).unwrap();
    }
}

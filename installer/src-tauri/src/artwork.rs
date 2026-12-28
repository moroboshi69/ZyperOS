//! Easy's "Download missing artwork" (esmedia::Bring, download_art): looked
//! up beside the copy, on a thread of its own, and put on the card once
//! every file is there. The player can leave the rest out then
//! ("Skip the Rest"): the handheld can download it later.

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError};
use std::sync::Arc;
use std::time::Duration;

use crate::{art, esmedia, games, screenscraper};

/// Where from, as the page says
#[derive(serde::Deserialize, Clone, Debug, Default)]
#[serde(default)]
pub struct Source {
    /// ScreenScraper first, the free box art library for what it lacks;
    /// else the free library alone
    pub ss: bool,
    pub video: bool,
    pub details: bool,
    pub prefer: screenscraper::Prefer,
}

/// What the page is told: `done` of `total` looked up; `left`, every file is
/// on the card and the copy waits for these alone
#[derive(serde::Serialize, Clone)]
pub struct Step {
    done: usize,
    total: usize,
    left: bool,
}

pub type Say = Arc<dyn Fn(Step) + Send + Sync>;

static SKIP: AtomicBool = AtomicBool::new(false);

#[tauri::command]
pub fn artwork_skip() {
    SKIP.store(true, Ordering::SeqCst);
}

/// One game to look up: its place in the picks, and what it lacks
struct Lacks {
    job: usize,
    folder: &'static str,
    rel: Vec<String>,
    name: String,
    want: screenscraper::Want,
}

pub struct Finder {
    list: Vec<(usize, &'static str, Vec<String>, String)>,
    rx: Receiver<(usize, Result<screenscraper::Found, String>)>,
    say: Say,
    stop: Arc<AtomicBool>,
}

/// What `job` lacks of what is downloaded: a picture or video it has, one
/// chosen for it, and one its sheet took off, are not looked up
fn lacks(job: &games::Job, want: esmedia::Bring, from: &Source) -> screenscraper::Want {
    let has = |on: bool, f: fn(&crate::esmedia::GameMedia) -> bool| on && job.media.as_ref().is_some_and(f);
    screenscraper::Want {
        cover: job.cover.is_none() && !job.no_cover && !has(want.covers, |m| !m.covers.is_empty()),
        video: from.ss && from.video && job.video.is_none() && !job.no_video && !has(want.videos, |m| !m.videos.is_empty()),
        details: from.ss && from.details && job.details.is_none() && !has(want.details, |m| m.entry.is_some()),
    }
}

/// Begun with the copy; None where nothing is to be looked up
pub fn begin(volume: &Path, jobs: &[games::Job], want: esmedia::Bring, from: &Source, cache: Option<&Path>, say: Option<&Say>) -> Option<Finder> {
    let (cache, say) = (cache?.to_path_buf(), say?.clone());
    if !want.download_art {
        return None;
    }
    let from = Source { ss: from.ss && screenscraper::signed_in(), ..from.clone() };
    let todo: Vec<Lacks> = jobs.iter().enumerate().filter(|(_, j)| !j.skipped(volume)).filter_map(|(i, j)| {
        let p = j.planned();
        let rel = games::launch_of(&p);
        let mut w = lacks(j, want, &from);
        // (a game copied again keeps the picture the card has)
        w.cover = w.cover && !art::there(volume, p.folder, &rel);
        (w != screenscraper::Want::default()).then(|| Lacks { job: i, folder: p.folder, rel, name: j.name().to_string(), want: w })
    }).collect();
    if todo.is_empty() {
        return None;
    }
    SKIP.store(false, Ordering::SeqCst);
    let stop = Arc::new(AtomicBool::new(false));
    let (tx, rx) = channel();
    let list = todo.iter().map(|l| (l.job, l.folder, l.rel.clone(), l.name.clone())).collect();
    let (halt, tell) = (stop.clone(), say.clone());
    let total = todo.len();
    say(Step { done: 0, total, left: false });
    std::thread::spawn(move || {
        let mut ss = from.ss;
        for (n, l) in todo.into_iter().enumerate() {
            if halt.load(Ordering::SeqCst) || SKIP.load(Ordering::SeqCst) {
                return;
            }
            let r = look(&cache, &l, &from, &mut ss);
            if tx.send((n, r)).is_err() {
                return;
            }
            tell(Step { done: n + 1, total, left: false });
        }
    });
    Some(Finder { list, rx, say, stop })
}

/// ScreenScraper's, then the free library's box art where it has none. An
/// answer that is about the account or the service ends the asking there
/// for this copy (`ss`): each game after would get the same one
fn look(cache: &Path, l: &Lacks, from: &Source, ss: &mut bool) -> Result<screenscraper::Found, String> {
    let mut got = screenscraper::Found::default();
    let mut why = None;
    if *ss {
        let file = l.rel.last().cloned().unwrap_or_default();
        match screenscraper::fetch(cache, l.folder, &file, l.want, &from.prefer) {
            Ok(f) => got = f.unwrap_or_default(),
            Err(e) => {
                log_line!("artwork: {}: {e}", l.name);
                *ss = !screenscraper::for_all(&e);
                why = Some(e);
            }
        }
    }
    if l.want.cover && got.cover.is_none() {
        match art::fetch_cover(cache, l.folder, &l.name) {
            Ok(p) => got.cover = p,
            Err(e) => why = Some(why.map_or(e.clone(), |w| format!("{w} {e}"))),
        }
    }
    match why {
        Some(e) if got == screenscraper::Found::default() => Err(e),
        _ => Ok(got),
    }
}

impl Finder {
    /// Every file is on the card: what was found put beside its game, then
    /// the rest as it comes, until it is all there, skipped or stopped
    pub fn finish(self, volume: &Path, put: &dyn Fn(&Path, &str, &Path) -> Result<(), String>, sent: &mut games::Sent, stopped: &dyn Fn() -> bool) {
        let total = self.list.len();
        let mut found: Vec<Option<screenscraper::Details>> = vec![None; total];
        let mut seen = vec![false; total];
        let mut done = 0;
        while done < total && !stopped() && !SKIP.load(Ordering::SeqCst) {
            let (n, r) = match self.rx.recv_timeout(Duration::from_millis(100)) {
                Ok(x) => x,
                // (said again: the page shows Skip the Rest once it waits)
                Err(RecvTimeoutError::Timeout) => {
                    (self.say)(Step { done, total, left: true });
                    continue;
                }
                Err(RecvTimeoutError::Disconnected) => break,
            };
            done += 1;
            seen[n] = true;
            let (_, folder, rel, name) = &self.list[n];
            let at = rel.iter().fold(volume.join("Roms").join(folder), |p, x| p.join(x));
            if !volume.is_dir() {
                sent.card_removed = Some(Vec::new());
                break;
            }
            // one that didn't get there needs none
            if !at.is_file() {
                continue;
            }
            match r {
                Err(e) => sent.no_cover.push((name.clone(), e)),
                Ok(f) => {
                    match &f.cover {
                        Some(pic) => match art::place(volume, folder, rel, pic, put, false) {
                            Ok(art::Cover::Put(_)) => sent.covers += 1,
                            Ok(_) => {}
                            Err(e) => sent.no_cover.push((name.clone(), e)),
                        },
                        None if f.video.is_none() && f.details.is_none() => sent.no_cover.push((name.clone(), "no artwork was found for it".into())),
                        None => {}
                    }
                    if let Some(v) = &f.video {
                        match video(volume, folder, rel, v, put) {
                            Ok(()) => sent.media.videos += 1,
                            Err(e) => sent.media.failed.push((format!("{name} (video)"), e)),
                        }
                    }
                    found[n] = f.details;
                }
            }
        }
        self.stop.store(true, Ordering::SeqCst);
        // the details, one write of each system's list
        let mut by: std::collections::BTreeMap<&'static str, Vec<(Vec<String>, screenscraper::Details)>> = Default::default();
        for (d, (_, folder, rel, _)) in found.into_iter().zip(&self.list) {
            if let Some(d) = d {
                by.entry(folder).or_default().push((rel.clone(), d));
            }
        }
        for (folder, l) in by {
            if let Err(e) = esmedia::write_details(volume, folder, &l) {
                sent.media.failed.push((format!("Roms/{folder}/gamelist.xml"), e));
            }
        }
        // Stopped: the games whose artwork had not come get it in the copy after
        if stopped() {
            sent.bare.extend(self.list.iter().zip(&seen).filter(|(_, s)| !**s).map(|(l, _)| l.0));
            sent.bare.sort_unstable();
            sent.bare.dedup();
        }
    }
}

/// A video in ZyperOS's own .media, by its game's name
pub fn video(volume: &Path, folder: &str, rel: &[String], from: &Path, put: &dyn Fn(&Path, &str, &Path) -> Result<(), String>) -> Result<(), String> {
    let (file, parents) = rel.split_last().ok_or("a game with no file")?;
    let stem = Path::new(file).file_stem().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
    let dir: PathBuf = parents.iter().fold(volume.join("Roms").join(folder), |p, x| p.join(x)).join(".media");
    std::fs::create_dir_all(&dir).map_err(|e| format!("Making {}: {e}", dir.display()))?;
    put(&dir, &format!("{stem}.mp4"), from)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn finder(list: &[&str], said: Arc<std::sync::Mutex<Vec<(usize, bool)>>>) -> (Finder, std::sync::mpsc::Sender<(usize, Result<screenscraper::Found, String>)>) {
        let (tx, rx) = channel();
        let list = list.iter().enumerate().map(|(i, n)| (i + 10, "SNES", vec![format!("{n}.sfc")], n.to_string())).collect();
        let say: Say = Arc::new(move |s: Step| said.lock().unwrap().push((s.done, s.left)));
        (Finder { list, rx, say, stop: Default::default() }, tx)
    }

    #[test]
    fn what_was_found_goes_beside_its_game() {
        let d = std::env::temp_dir().join(format!("zyperos-artwork-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        let shelf = d.join("Roms/SNES");
        std::fs::create_dir_all(&shelf).unwrap();
        for n in ["One", "Two", "Four"] {
            std::fs::write(shelf.join(format!("{n}.sfc")), b"x").unwrap();
        }
        let pic = d.join("p.png");
        std::fs::write(&pic, b"picture").unwrap();
        let put = |to: &Path, n: &str, f: &Path| std::fs::copy(f, to.join(n)).map(|_| ()).map_err(|e| e.to_string());
        let all = || screenscraper::Found { cover: Some(pic.clone()), video: Some(pic.clone()), details: Some(screenscraper::Details { year: "1994".into(), ..Default::default() }) };

        let said = Arc::new(std::sync::Mutex::new(Vec::new()));
        let (f, tx) = finder(&["One", "Two", "Three"], said.clone());
        tx.send((0, Ok(all()))).unwrap();
        tx.send((1, Err("no".into()))).unwrap();
        // (one that did not get onto the card gets nothing there)
        tx.send((2, Ok(all()))).unwrap();
        let mut sent = games::Sent::default();
        f.finish(&d, &put, &mut sent, &|| false);
        assert!(shelf.join(".media/One.png").is_file() && shelf.join(".media/One.mp4").is_file());
        assert!(!shelf.join(".media/Three.png").exists());
        assert!(std::fs::read_to_string(shelf.join("gamelist.xml")).unwrap().contains("19940101T000000"));
        assert_eq!((sent.covers, sent.media.videos, sent.no_cover.len(), sent.bare.len()), (1, 1, 1, 0));

        // stopped as it waits: the ones not come are named for the copy after
        let (f, tx) = finder(&["Two", "Four"], said.clone());
        tx.send((0, Ok(all()))).unwrap();
        let mut sent = games::Sent::default();
        let s = said.clone();
        f.finish(&d, &put, &mut sent, &|| s.lock().unwrap().iter().any(|x| x.1));
        assert_eq!(sent.bare, [11]);
        assert_eq!(*said.lock().unwrap().last().unwrap(), (1, true), "the page is told it waits");
        drop(tx);
        std::fs::remove_dir_all(&d).unwrap();
    }
}

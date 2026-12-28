//! ScreenScraper (https://www.screenscraper.fr): a game's box art, video and
//! details, asked for as ZyperOS's own scraper asks (src/ss.h, src/ssfetch.h,
//! whose measurements the comments here name). A call carries two pairs: the
//! build's developer pair, compiled in from SS_DEVID and SS_DEVPASS as the
//! launcher's is, and the player's own account, which every request is
//! counted against. A build without the first says so and uses the free
//! library alone.
//!
//! The reply's picture addresses carry both pairs. They stay in here: the page
//! names a match and a picture by number. Neither pair is ever logged or in an
//! error.

use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::time::Duration;

use serde::{Deserialize, Serialize};
use serde_json::Value;
use tauri::{AppHandle, Manager};

const API: &str = "https://api.screenscraper.fr/api2";
/// The software the developer pair is registered for
const SOFT: &str = "zyperos";
/// The largest reply read (SS_REPLY_MAX: Super Mario World's is 849,420 bytes)
const REPLY_MOST: u64 = 4 << 20;
/// A video snap or a cover bigger than this is not one
const MEDIA_MOST: u64 = 64 << 20;
pub const NOT_SET_UP: &str = "ScreenScraper is not set up in this build.";
const SIGN_IN: &str = "Sign in to ScreenScraper first.";

#[derive(Serialize, Deserialize, Clone, PartialEq, Debug)]
struct Account {
    user: String,
    password: String,
}

static ACCOUNT: Mutex<Option<Account>> = Mutex::new(None);
/// What the account has used today and may use, from the last reply
static USED: Mutex<(u32, u32)> = Mutex::new((0, 0));
/// One request at a time: a free account has one thread
static ONE: Mutex<()> = Mutex::new(());
/// The matches the page was shown last: it names them by their place
static SHOWN: Mutex<Vec<Game>> = Mutex::new(Vec::new());

fn dev() -> Option<(&'static str, &'static str)> {
    let of = |v: Option<&'static str>| v.filter(|s| !s.is_empty());
    Some((of(option_env!("SS_DEVID"))?, of(option_env!("SS_DEVPASS"))?))
}

pub fn signed_in() -> bool {
    dev().is_some() && ACCOUNT.lock().unwrap().is_some()
}

fn file(app: &AppHandle) -> Result<PathBuf, String> {
    app.path().app_config_dir().map(|d| d.join("screenscraper.json")).map_err(|e| format!("No settings folder: {e}"))
}

/// The account kept, read as the installer starts
pub fn open(app: &AppHandle) {
    let at = match file(app) {
        Ok(f) => f,
        Err(e) => return log_line!("screenscraper: {e}"),
    };
    match std::fs::read(&at) {
        Ok(b) => match serde_json::from_slice(&b) {
            Ok(a) => *ACCOUNT.lock().unwrap() = Some(a),
            // (never what it holds)
            Err(_) => log_line!("screenscraper: {} unreadable: sign in again", at.display()),
        },
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
        Err(e) => log_line!("screenscraper: reading {}: {e}", at.display()),
    }
}

/// Their id for each shelf's folder: src/ssfetch.c's SYS
const SYSTEMS: &[(&str, u32)] = &[
    ("NES", 3), ("Master System", 2), ("Game Boy", 9), ("Genesis", 1), ("TurboGrafx-16", 31), ("Game Gear", 21), ("SNES", 4),
    ("Neo Geo Pocket", 25), ("Game Boy Color", 10), ("Neo Geo Pocket Color", 82), ("Game Boy Advance", 12), ("Nintendo DS", 15),
    ("PlayStation", 57), ("Dreamcast", 23), ("Atari 2600", 26), ("Game & Watch", 52), ("Atari 7800", 41), ("Arcade", 75),
    ("Neo Geo", 142), ("Sega CD", 20), ("32X", 19), ("Neo Geo CD", 70), ("PICO-8", 234), ("Atari 5200", 40), ("Vectrex", 102),
    ("MSX2", 116), ("Atari Lynx", 28), ("3DO", 29), ("Virtual Boy", 11), ("Nintendo 64", 14), ("WonderSwan", 45),
    ("WonderSwan Color", 46), ("Pokemon Mini", 211), ("MAME", 75), ("NAOMI", 56), ("Atomiswave", 53), ("ScummVM", 123), ("Saturn", 22),
    ("PSP", 61), ("ColecoVision", 183), ("Doom", 290), ("TIC-80", 222), ("SG-1000", 109),
];

fn system(folder: &str) -> Option<u32> {
    SYSTEMS.iter().find(|(f, _)| *f == folder).map(|(_, id)| *id)
}

// ---- asking ---------------------------------------------------------------

/// `text` with every form of the two pairs taken out
fn hide(text: String, secrets: &[&str]) -> String {
    let mut t = text;
    for s in secrets.iter().filter(|s| !s.is_empty()) {
        t = t.replace(s, "…").replace(&crate::art::encode(s), "…");
    }
    t
}

const NOT_ACCEPTED: &str = "ScreenScraper did not accept this user name and password.";
const APP_REFUSED: &str = "ScreenScraper does not accept this installer right now. The user name and password are not the problem.";

/// Which login a 403 refuses, by its own text: the player's ("identifiants
/// utilisateurs"), or this app's ("identifiants développeur"), which the
/// player can do nothing about
fn refused(body: &str) -> &'static str {
    let b = body.to_lowercase();
    if b.contains("veloppeur") && !b.contains("utilisateur") { APP_REFUSED } else { NOT_ACCEPTED }
}

/// What a status means, for the player: their web API's own list
fn status(code: u16) -> String {
    match code {
        401 | 423 => "ScreenScraper is closed for now. Try again later.".into(),
        403 => NOT_ACCEPTED.into(),
        426 => "ScreenScraper does not accept this version of the installer.".into(),
        429 => "ScreenScraper is busy with another request from this account. Try again.".into(),
        430 | 431 => "This account's ScreenScraper lookups for today are used up. They start again tomorrow.".into(),
        c => format!("ScreenScraper answered {c}. Try again later."),
    }
}

/// Whether an error is about the account or the service, not one game: the
/// next request would get the same
pub fn for_all(e: &str) -> bool {
    e == NOT_SET_UP || e == SIGN_IN || e == APP_REFUSED || [401, 403, 426, 430].iter().any(|c| e == status(*c))
}

fn agent(secs: u64) -> ureq::Agent {
    ureq::Agent::config_builder()
        .user_agent(concat!("zyperos-installer/", env!("CARGO_PKG_VERSION")))
        .timeout_connect(Some(Duration::from_secs(15)))
        .timeout_global(Some(Duration::from_secs(secs)))
        .http_status_as_error(false)
        .build()
        .into()
}

/// A reply of one of their pages; None where they know no such game
fn ask(page: &str, who: &Account, query: &[(&str, &str)]) -> Result<Option<Value>, String> {
    let (id, pass) = dev().ok_or(NOT_SET_UP)?;
    let secrets = [pass, who.password.as_str(), id, who.user.as_str()];
    let _one = ONE.lock().unwrap();
    // (a lookup was measured at up to 45 s: SS_WAIT_S)
    let mut r = agent(60).get(format!("{API}/{page}")).query("devid", id).query("devpassword", pass).query("softname", SOFT)
        .query("output", "json").query("ssid", &who.user).query("sspassword", &who.password);
    for (k, v) in query {
        r = r.query(*k, *v);
    }
    let mut a = r.call().map_err(|e| hide(format!("Could not reach ScreenScraper: {e}"), &secrets))?;
    match a.status().as_u16() {
        200 => {}
        404 => return Ok(None),
        // (its text is only looked at: it can quote the request)
        403 => return Err(refused(&a.body_mut().with_config().limit(4096).read_to_string().unwrap_or_default()).into()),
        c => return Err(status(c)),
    }
    let text = a.body_mut().with_config().limit(REPLY_MOST).read_to_vec()
        .map_err(|e| hide(format!("Reading ScreenScraper's answer: {e}"), &secrets))?;
    // (a refusal can be a line of text with a 200: never shown, it can quote the request)
    let v: Value = serde_json::from_slice(&text).map_err(|_| "ScreenScraper's answer did not read. Try again later.".to_string())?;
    let v = v.get("response").cloned().unwrap_or(Value::Null);
    if let Some(u) = v.get("ssuser") {
        let n = |k: &str| num(u.get(k));
        *USED.lock().unwrap() = (n("requeststoday"), n("maxrequestsperday"));
    }
    Ok(Some(v))
}

/// A number they write as a string of digits
fn num(v: Option<&Value>) -> u32 {
    v.and_then(|v| v.as_str().and_then(|s| s.parse().ok()).or_else(|| v.as_u64().map(|n| n as u32))).unwrap_or(0)
}

// ---- reading a reply --------------------------------------------------------

#[derive(Clone, Copy, Debug, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Kind {
    Box,
    Box3d,
    Title,
    Shot,
}

#[derive(Clone, Debug, PartialEq)]
struct Pic {
    kind: Kind,
    region: String,
    url: String,
}

/// A game's details, as gamelist.xml and the handheld's library have them
#[derive(Clone, Debug, PartialEq, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct Details {
    pub title: String,
    pub year: String,
    pub publisher: String,
    pub developer: String,
    pub players: String,
    pub genres: String,
    pub synopsis: String,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Game {
    id: String,
    names: Vec<String>,
    details: Details,
    pics: Vec<Pic>,
    video: Option<(String, u32)>,
}

/// What the player prefers (Settings, Files): the box art's region for a file
/// that names none, and the details' language
#[derive(Deserialize, Clone, Debug, Default)]
#[serde(default)]
pub struct Prefer {
    /// "us", "eu" or "jp"
    pub region: String,
    /// "fr"; empty is English
    pub language: String,
}

/// The regions in the order they are taken: the file's own, the player's,
/// then the launcher's order (art_of)
fn regions(name: &str, prefer: &Prefer) -> Vec<String> {
    let tags = crate::art::tags(name);
    let own = tags.iter().find_map(|t| match t.as_str() {
        "usa" | "us" | "u" => Some("us"),
        "europe" | "eu" | "e" => Some("eu"),
        "japan" | "jp" | "j" => Some("jp"),
        "world" => Some("wor"),
        "korea" => Some("kr"),
        "brazil" => Some("br"),
        "australia" => Some("au"),
        _ => None,
    });
    let mut out: Vec<String> = Vec::new();
    for r in own.into_iter().chain([prefer.region.as_str()]).chain(["us", "wor", "ss", "eu", "au", "br", "jp", "kr"]) {
        if !r.is_empty() && !out.iter().any(|o| o == r) {
            out.push(r.to_string());
        }
    }
    out
}

/// The five entities their text has (ssfetch.c, unescape), and spaces at its ends
fn plain(s: &str) -> String {
    s.replace("&quot;", "\"").replace("&apos;", "'").replace("&#39;", "'").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&").trim().to_string()
}

fn list<'a>(v: &'a Value, key: &str) -> &'a [Value] {
    v.get(key).and_then(Value::as_array).map_or(&[], |a| a)
}

fn text<'a>(v: &'a Value, key: &str) -> &'a str {
    v.get(key).and_then(Value::as_str).unwrap_or("")
}

/// The entry of `all` for the first of `want` it has, by its `key`; else its first
fn first_of<'a>(all: &'a [Value], key: &str, want: &[String]) -> Option<&'a Value> {
    want.iter().find_map(|w| all.iter().find(|e| text(e, key) == w)).or_else(|| all.first())
}

/// The text in the language chosen, else in English; none in another
/// (ssfetch.c: a paragraph of French under an English menu is worse than none)
fn in_language(all: &[Value], language: &str) -> String {
    [language, "en"].iter().filter(|l| !l.is_empty())
        .find_map(|l| all.iter().find(|e| text(e, "langue") == *l).map(|e| plain(text(e, "text"))).filter(|t| !t.is_empty()))
        .unwrap_or_default()
}

fn game(j: &Value, order: &[String], language: &str) -> Option<Game> {
    let noms = list(j, "noms");
    let names: Vec<String> = noms.iter().map(|n| plain(text(n, "text"))).filter(|n| !n.is_empty()).collect();
    let title = first_of(noms, "region", order).map(|n| plain(text(n, "text"))).filter(|n| !n.is_empty()).or_else(|| names.first().cloned())?;
    let inner = |k: &str| j.get(k).map(|v| plain(text(v, "text"))).unwrap_or_default();
    let genres: Vec<String> = list(j, "genres").iter().map(|g| in_language(list(g, "noms"), language)).filter(|g| !g.is_empty()).collect();
    let medias = list(j, "medias");
    let mut pics = Vec::new();
    for (name, kind, most) in [("box-2D", Kind::Box, 4), ("box-3D", Kind::Box3d, 1), ("sstitle", Kind::Title, 1), ("ss", Kind::Shot, 1)] {
        let mut of: Vec<&Value> = medias.iter().filter(|m| text(m, "type") == name && text(m, "url").starts_with("https://")).collect();
        of.sort_by_key(|m| order.iter().position(|r| r == text(m, "region")).unwrap_or(order.len()));
        let mut had: Vec<&str> = Vec::new();
        for m in of {
            let region = text(m, "region");
            if pics.len() < 7 && had.len() < most && !had.contains(&region) {
                had.push(region);
                pics.push(Pic { kind, region: region.to_string(), url: text(m, "url").to_string() });
            }
        }
    }
    // (their small one: "video" is ten times its size)
    let video = medias.iter().find(|m| text(m, "type") == "video-normalized" && text(m, "url").starts_with("https://"))
        .map(|m| (text(m, "url").to_string(), num(m.get("size"))));
    Some(Game {
        id: j.get("id").map(|v| v.as_str().map(str::to_string).unwrap_or_else(|| v.to_string())).unwrap_or_default(),
        details: Details {
            title,
            year: first_of(list(j, "dates"), "region", order).map(|d| text(d, "text").chars().take(4).collect()).unwrap_or_default(),
            publisher: inner("editeur"),
            developer: inner("developpeur"),
            players: inner("joueurs"),
            genres: genres.join(", "),
            synopsis: in_language(list(j, "synopsis"), language),
        },
        names,
        pics,
        video,
    })
}

/// Whether a reply's names can be the game `file` is named after: its sequel
/// number is in one of them (ss_name_ok, whose comment has why only that)
fn name_ok(file: &str, names: &[String]) -> bool {
    if names.is_empty() || names.iter().any(|n| n.contains("#NONGAME") || n.to_lowercase().starts_with("zzz(notgame)")) {
        return false;
    }
    let digits = |s: &str| -> Vec<String> {
        let mut depth = 0;
        let base: String = s.chars().filter(|c| {
            match c { '(' | '[' => depth += 1, ')' | ']' => { depth = (depth - 1).max(0); return false } _ => {} }
            depth == 0
        }).collect();
        base.to_lowercase().split(|c: char| !c.is_alphanumeric()).filter_map(|w| {
            let w = ["i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x"].iter().position(|r| *r == w).map_or(w.to_string(), |n| (n + 1).to_string());
            (!w.is_empty() && w.chars().all(|c| c.is_ascii_digit())).then_some(w)
        }).collect()
    };
    let want = digits(file);
    want.is_empty() || names.iter().any(|n| digits(n).iter().any(|d| want.contains(d)))
}

fn account() -> Result<Account, String> {
    dev().ok_or(NOT_SET_UP)?;
    ACCOUNT.lock().unwrap().clone().ok_or_else(|| SIGN_IN.to_string())
}

/// The game a file is (its name with its extension), on shelf `folder`: by
/// its name, which finds a disc and a game alike. None for one they do not
/// know, or whose answer is another game's
fn lookup(folder: &str, file: &str, prefer: &Prefer) -> Result<Option<Game>, String> {
    let who = account()?;
    let Some(sys) = system(folder) else { return Ok(None) };
    let stem = Path::new(file).file_stem().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
    let v = ask("jeuInfos.php", &who, &[("systemeid", &sys.to_string()), ("romtype", "rom"), ("romnom", file)])?;
    let g = v.as_ref().and_then(|v| v.get("jeu")).and_then(|j| game(j, &regions(&stem, prefer), &prefer.language));
    Ok(g.filter(|g| name_ok(&stem, &g.names)))
}

/// The games `query` finds on shelf `folder`
fn search(folder: &str, query: &str, name: &str, prefer: &Prefer) -> Result<Vec<Game>, String> {
    let who = account()?;
    let sys = system(folder).ok_or("ScreenScraper does not have this system.")?;
    let v = ask("jeuRecherche.php", &who, &[("systemeid", &sys.to_string()), ("recherche", query)])?;
    let order = regions(name, prefer);
    // (none found is a list of one empty entry)
    Ok(v.as_ref().map(|v| list(v, "jeux").iter().filter_map(|j| game(j, &order, &prefer.language))
        .filter(|g| !g.names.iter().any(|n| n.contains("#NONGAME"))).collect()).unwrap_or_default())
}

/// One of a reply's pictures or videos downloaded: at most `px` across for a
/// picture (mediaJeu.php's own maxwidth), as it is for a video
fn media(url: &str, px: Option<u32>) -> Result<Vec<u8>, String> {
    let who = account()?;
    let (id, pass) = dev().ok_or(NOT_SET_UP)?;
    let secrets = [pass, who.password.as_str(), id, who.user.as_str()];
    if !url.split('/').nth(2).is_some_and(|h| h.ends_with("screenscraper.fr")) {
        return Err("ScreenScraper sent an address that is not its own.".into());
    }
    let sized = match px {
        Some(n) => format!("{url}{}maxwidth={n}&maxheight={n}&outputformat=png", if url.contains('?') { '&' } else { '?' }),
        None => url.to_string(),
    };
    let _one = ONE.lock().unwrap();
    let mut a = agent(180).get(&sized).call().map_err(|e| {
        let e = e.to_string().replace(sized.as_str(), "…");
        hide(format!("Could not download from ScreenScraper: {e}"), &secrets)
    })?;
    if a.status().as_u16() != 200 {
        return Err(status(a.status().as_u16()));
    }
    let b = a.body_mut().with_config().limit(MEDIA_MOST).read_to_vec().map_err(|e| hide(format!("Downloading from ScreenScraper: {e}"), &secrets))?;
    let right = match px {
        Some(_) => crate::lookup::image_kind(&b).is_some(),
        None => b.get(4..8) == Some(b"ftyp"),
    };
    if right { Ok(b) } else { Err("ScreenScraper sent something that is not a picture or a video.".into()) }
}

/// A picture or video of `g` in the cache, downloaded unless it is there
fn kept(cache: &Path, g: &Game, what: &str, url: &str, px: Option<u32>) -> Result<PathBuf, String> {
    let dir = cache.join("screenscraper");
    let safe = |s: &str| s.chars().filter(|c| c.is_ascii_alphanumeric() || *c == '-').collect::<String>();
    let at = dir.join(format!("{}-{}.{}", safe(&g.id), safe(what), if px.is_some() { "png" } else { "mp4" }));
    if at.is_file() {
        return Ok(at);
    }
    let mut b = media(url, px)?;
    if px.is_some() && !b.starts_with(b"\x89PNG") {
        // the handheld reads a cover as a PNG
        let pic = image::load_from_memory(&b).map_err(|e| format!("ScreenScraper's picture did not open: {e}"))?;
        b.clear();
        pic.write_to(&mut std::io::Cursor::new(&mut b), image::ImageFormat::Png).map_err(|e| format!("Saving the picture: {e}"))?;
    }
    std::fs::create_dir_all(&dir).map_err(|e| format!("Making {}: {e}", dir.display()))?;
    let part = at.with_extension("part");
    std::fs::write(&part, &b).and_then(|_| std::fs::rename(&part, &at)).map_err(|e| format!("Saving {}: {e}", at.display()))?;
    Ok(at)
}

/// The size a cover is kept at: more than the largest the handheld draws, so
/// the installer's own picture sizes choose
const COVER: u32 = 640;

fn cover_of(cache: &Path, g: &Game, p: &Pic) -> Result<PathBuf, String> {
    kept(cache, g, &format!("{:?}-{}", p.kind, p.region), &p.url, Some(COVER))
}

/// What is wanted for a game
#[derive(Deserialize, Clone, Copy, Debug, Default, PartialEq)]
#[serde(default)]
pub struct Want {
    pub cover: bool,
    pub video: bool,
    pub details: bool,
}

/// What was found for one
#[derive(Serialize, Clone, Debug, Default, PartialEq)]
pub struct Found {
    pub cover: Option<PathBuf>,
    pub video: Option<PathBuf>,
    pub details: Option<Details>,
}

/// A game's artwork and details, downloaded into the cache for the copy to
/// put on the card. None where they do not know it
pub fn fetch(cache: &Path, folder: &str, file: &str, want: Want, prefer: &Prefer) -> Result<Option<Found>, String> {
    let Some(g) = lookup(folder, file, prefer)? else { return Ok(None) };
    let front = g.pics.iter().find(|p| p.kind == Kind::Box);
    Ok(Some(Found {
        cover: match front.filter(|_| want.cover) { Some(p) => Some(cover_of(cache, &g, p)?), None => None },
        video: match g.video.as_ref().filter(|_| want.video) { Some((u, _)) => Some(kept(cache, &g, "video", u, None)?), None => None },
        details: want.details.then(|| g.details.clone()),
    }))
}

// ---- the page's -------------------------------------------------------------

#[derive(Serialize)]
pub struct State {
    /// Whether this build can ask them at all
    ready: bool,
    user: Option<String>,
    used: u32,
    most: u32,
}

#[tauri::command]
pub fn ss_state() -> State {
    let (used, most) = *USED.lock().unwrap();
    State { ready: dev().is_some(), user: ACCOUNT.lock().unwrap().as_ref().map(|a| a.user.clone()), used, most }
}

/// Signed in: there is no token, so the account's own record is asked for,
/// and the pair kept once it comes (ss_sign_in)
#[tauri::command]
pub async fn ss_sign_in(app: AppHandle, user: String, password: String) -> Result<State, String> {
    let who = Account { user: user.trim().to_string(), password };
    if who.user.is_empty() || who.password.is_empty() {
        return Err("Type a user name and password.".into());
    }
    tauri::async_runtime::spawn_blocking(move || {
        let v = ask("ssuserInfos.php", &who, &[])?;
        if v.as_ref().and_then(|v| v.get("ssuser")).is_none() {
            return Err(status(403));
        }
        crate::appset::write_private(&file(&app)?, &serde_json::to_vec(&who).map_err(|e| e.to_string())?)?;
        *ACCOUNT.lock().unwrap() = Some(who);
        Ok(ss_state())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub fn ss_sign_out(app: AppHandle) -> Result<State, String> {
    let at = file(&app)?;
    match std::fs::remove_file(&at) {
        Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(format!("Signing out: {e}")),
        _ => {}
    }
    *ACCOUNT.lock().unwrap() = None;
    *USED.lock().unwrap() = (0, 0);
    SHOWN.lock().unwrap().clear();
    Ok(ss_state())
}

fn folder_of(tag: &str) -> Result<&'static str, String> {
    crate::games::SHELVES.iter().find(|s| s.tag == tag).map(|s| s.folder).ok_or_else(|| "That shelf is not known.".into())
}

/// A match on the page: never its addresses
#[derive(Serialize)]
pub struct Match {
    name: String,
    details: Details,
    pics: Vec<(Kind, String)>,
    video: Option<u32>,
}

#[tauri::command]
pub async fn ss_search(tag: String, query: String, name: String, prefer: Prefer) -> Result<Vec<Match>, String> {
    let folder = folder_of(&tag)?;
    tauri::async_runtime::spawn_blocking(move || {
        let l = search(folder, query.trim(), &name, &prefer)?;
        let out = l.iter().map(|g| Match { name: g.details.title.clone(), details: g.details.clone(),
            pics: g.pics.iter().map(|p| (p.kind, p.region.clone())).collect(), video: g.video.as_ref().map(|v| v.1) }).collect();
        *SHOWN.lock().unwrap() = l;
        Ok(out)
    })
    .await
    .map_err(|e| e.to_string())?
}

fn shown(game: usize) -> Result<Game, String> {
    SHOWN.lock().unwrap().get(game).cloned().ok_or_else(|| "Search again: that list is gone.".into())
}

/// A match's picture, small, to choose by
#[tauri::command]
pub async fn ss_picture(game: usize, pic: usize) -> Result<tauri::ipc::Response, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let g = shown(game)?;
        let p = g.pics.get(pic).ok_or("That picture is gone.")?;
        media(&p.url, Some(200)).map(tauri::ipc::Response::new)
    })
    .await
    .map_err(|e| e.to_string())?
}

/// What was chosen of a match, downloaded: `pic` its picture for the box art
#[tauri::command]
pub async fn ss_take(app: AppHandle, game: usize, pic: Option<usize>, video: bool, details: bool) -> Result<Found, String> {
    let cache = app.path().app_cache_dir().map_err(|e| format!("No cache folder: {e}"))?;
    tauri::async_runtime::spawn_blocking(move || {
        let g = shown(game)?;
        let f = Found {
            cover: match pic { Some(n) => Some(cover_of(&cache, &g, g.pics.get(n).ok_or("That picture is gone.")?)?), None => None },
            video: match g.video.as_ref().filter(|_| video) { Some((u, _)) => Some(kept(&cache, &g, "video", u, None)?), None => None },
            details: details.then(|| g.details.clone()),
        };
        crate::picked(&f.cover, &f.video);
        Ok(f)
    })
    .await
    .map_err(|e| e.to_string())?
}

/// A game's artwork and details by its file's name (Download Missing)
#[tauri::command]
pub async fn ss_fetch(app: AppHandle, tag: String, file: String, want: Want, prefer: Prefer) -> Result<Option<Found>, String> {
    let cache = app.path().app_cache_dir().map_err(|e| format!("No cache folder: {e}"))?;
    let folder = folder_of(&tag)?;
    tauri::async_runtime::spawn_blocking(move || {
        let f = fetch(&cache, folder, &file, want, &prefer)?;
        if let Some(f) = &f {
            crate::picked(&f.cover, &f.video);
        }
        Ok(f)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_refused_login_names_whose() {
        assert_eq!(refused("Erreur de login : Vérifier vos identifiants utilisateurs !"), NOT_ACCEPTED);
        assert_eq!(refused("Erreur de login : Vérifier vos identifiants développeur !"), APP_REFUSED);
        assert_eq!(refused(""), NOT_ACCEPTED);
        assert!(for_all(APP_REFUSED) && for_all(NOT_ACCEPTED));
    }

    /// Written for this test, in their shape
    const REPLY: &str = r#"{"id":"77","noms":[{"region":"jp","text":"Hoshi no Tabi II"},{"region":"us","text":"Star Trip &amp; Co 2"}],
        "editeur":{"id":"1","text":"Sample House"},"developpeur":{"text":"Sample Team"},"joueurs":{"text":"1-2"},
        "dates":[{"region":"us","text":"1994-03-01"},{"region":"jp","text":"1993-07-21"}],
        "genres":[{"noms":[{"langue":"en","text":"Platform"},{"langue":"fr","text":"Plateforme"}]}],
        "synopsis":[{"langue":"en","text":"A &quot;sample&quot; game."},{"langue":"fr","text":"Un jeu exemple."}],
        "medias":[{"type":"box-2D","region":"jp","url":"https://neoclone.screenscraper.fr/a?x=1"},
            {"type":"box-2D","region":"eu","url":"https://neoclone.screenscraper.fr/b?x=1"},
            {"type":"box-2D","region":"eu","url":"https://neoclone.screenscraper.fr/b2?x=1"},
            {"type":"ss","region":"wor","url":"https://neoclone.screenscraper.fr/c?x=1"},
            {"type":"video","url":"https://neoclone.screenscraper.fr/big"},
            {"type":"video-normalized","url":"https://neoclone.screenscraper.fr/small","size":"2400000"}]}"#;

    fn read(name: &str, p: Prefer) -> Game {
        game(&serde_json::from_str(REPLY).unwrap(), &regions(name, &p), &p.language).unwrap()
    }
    fn p(region: &str, language: &str) -> Prefer {
        Prefer { region: region.into(), language: language.into() }
    }

    #[test]
    fn a_reply_read_as_the_player_prefers() {
        let g = read("Star Trip 2", p("eu", "fr"));
        assert_eq!((g.details.genres.as_str(), g.details.synopsis.as_str()), ("Plateforme", "Un jeu exemple."));
        let pics: Vec<_> = g.pics.iter().map(|p| (p.kind, p.region.as_str())).collect();
        assert_eq!(pics, [(Kind::Box, "eu"), (Kind::Box, "jp"), (Kind::Shot, "wor")]);
        assert_eq!(g.video, Some(("https://neoclone.screenscraper.fr/small".into(), 2_400_000)));
        // the file's own region before the player's, and English where the language has none
        let g = read("Star Trip 2 (Japan)", p("eu", "vi"));
        assert_eq!((g.details.title.as_str(), g.details.year.as_str(), g.pics[0].region.as_str()), ("Hoshi no Tabi II", "1993", "jp"));
        assert_eq!(g.details.synopsis, "A \"sample\" game.");
        assert_eq!(read("x", p("us", "")).details.title, "Star Trip & Co 2");
    }

    #[test]
    fn another_games_answer_is_not_taken() {
        let n = |l: &[&str]| l.iter().map(|s| s.to_string()).collect::<Vec<_>>();
        assert!(name_ok("Star Trip II (USA)", &n(&["Star Trip 2"])));
        assert!(!name_ok("Star Trip 2", &n(&["Star Trip"])));
        // a translation's name has no word of the original's: only the number is compared
        assert!(name_ok("Samurai Pizza Cats", &n(&["Kyatto Ninden Teyandee"])));
        assert!(!name_ok("Anything", &n(&["ZZZ(notgame):#NONGAME"])));
        assert!(!name_ok("Anything", &[]));
    }

    #[test]
    fn neither_pair_is_in_an_error() {
        let t = hide("GET https://x/?devpassword=p%26q&sspassword=a b, a%20b, p&q".into(), &["p&q", "a b"]);
        assert!(!t.contains("p&q") && !t.contains("p%26q") && !t.contains("a b") && !t.contains("a%20b"), "{t}");
    }

    #[test]
    fn every_shelf_with_covers_is_known() {
        for s in crate::games::SHELVES {
            if !crate::art::collections(s.folder).is_empty() {
                assert!(system(s.folder).is_some(), "{}", s.folder);
            }
        }
    }

    /// ScreenScraper itself, with the build's pair and SS_USER and SS_PASSWORD:
    /// `cargo test ss_itself -- --ignored`
    #[test]
    #[ignore]
    fn ss_itself() {
        let v = |k: &str| std::env::var(k).unwrap_or_default();
        *ACCOUNT.lock().unwrap() = Some(Account { user: v("SS_USER"), password: v("SS_PASSWORD") });
        let g = lookup("SNES", "Super Mario World (USA).sfc", &p("us", "")).unwrap().unwrap();
        println!("{} {} {} pictures, video {:?}", g.details.title, g.details.year, g.pics.len(), g.video.as_ref().map(|v| v.1));
        assert!(g.details.synopsis.len() > 40 && g.pics.iter().any(|p| p.kind == Kind::Box));
    }
}

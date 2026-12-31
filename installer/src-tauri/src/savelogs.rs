//! Help's Save Logs: the last runs' logs in one zip on the Desktop, to send
//! to whoever looks into a problem; and Report a Bug: the same files to the
//! ZyperOS Board, and its report form with them attached. The logs name files by their whole path
//! (which folder a game was in often is the problem), so on their way out
//! each path loses where it is on the computer: the account, the
//! drive or share, and every folder but the one the file is in. The files in
//! the log folder stay as they are.

use std::io::Write;
use std::path::{Path, PathBuf};

/// The file that says which app this is from and what it was doing
pub const REPORT: &str = "installer-report.txt";

/// Folders of the system's own: nothing in them is the player's
const SYSTEM: &[&str] = &["dev", "usr", "bin", "sbin", "etc", "proc", "sys", "boot", "System", "Library", "Applications"];

fn sep(c: char) -> bool {
    c == '/' || c == '\\'
}

/// Whether a whole path starts at `at`: a slash, a drive's letter, a share
fn starts(text: &str, at: usize) -> bool {
    let (before, rest) = text.split_at(at);
    if before.ends_with("file://") && rest.starts_with('/') {
        return true;
    }
    if before.chars().next_back().is_some_and(|c| c.is_alphanumeric() || sep(c) || matches!(c, '.' | '_' | '-' | '%' | '>' | '…')) {
        return false;
    }
    let mut c = rest.chars();
    let (a, b, d) = (c.next(), c.next(), c.next());
    if rest.starts_with("\\\\") || rest.starts_with("smb://") {
        return true;
    }
    match (a, b, d) {
        (Some('/'), Some(b), _) => !sep(b) && !b.is_whitespace(),
        (Some(a), Some(':'), Some(d)) => a.is_ascii_alphabetic() && sep(d),
        _ => false,
    }
}

/// Where the path that starts `text` ends. A folder's name can have spaces
/// in it, so it goes on until what the log puts after one: ": ", " | ", a
/// quote, a line's end, or the next path
fn ends(text: &str) -> usize {
    text.char_indices()
        .skip(1)
        .find(|&(i, c)| {
            let rest = &text[i..];
            matches!(c, '\n' | '"') || rest.starts_with(": ") || rest.starts_with(" | ") || (c == ' ' && starts(text, i + 1))
        })
        .map_or(text.len(), |(i, _)| i)
}

/// `path` without where it is on this computer. None: one of the system's own
fn short(path: &str) -> Option<String> {
    let share = path.starts_with("\\\\") || path.starts_with("smb://");
    let parts: Vec<&str> = path.trim_start_matches("smb:").split(sep).filter(|p| !p.is_empty() && !matches!(*p, "?" | ".")).collect();
    let drive = parts.first().is_some_and(|p| p.len() == 2 && p.ends_with(':'));
    let at = |n: usize| parts.get(n + usize::from(drive)).copied().unwrap_or("");
    let (label, gone) = if at(0).eq_ignore_ascii_case("users") || at(0) == "home" {
        ("<home>", 2 + usize::from(drive))
    } else if drive {
        ("<drive>", 1)
    } else if share {
        ("<share>", 2)
    } else {
        match at(0) {
            "Volumes" | "mnt" => ("<drive>", 2),
            // (/media/<account>/<drive>, /run/media/<account>/<drive>)
            "media" => ("<drive>", 3),
            "run" if at(1) == "media" => ("<drive>", 4),
            p if SYSTEM.contains(&p) => return None,
            _ => ("<folder>", 1),
        }
    };
    let gone = gone.min(parts.len());
    // (the card's own folders are ZyperOS's: all of them stay)
    let card = label == "<drive>" && parts[..gone].last().is_some_and(|p| p.starts_with("ZYPEROS"));
    let rest = &parts[gone..];
    let mut out = String::from(if card { "<card>" } else { label });
    if rest.len() > 2 && !card {
        out.push_str("/…");
    }
    for p in &rest[if card { 0 } else { rest.len().saturating_sub(2) }..] {
        out.push('/');
        out.push_str(p);
    }
    Some(out)
}

/// The account's name, where it is still beside a slash (a web address has
/// its slashes as %2F)
fn unnamed(text: String, account: &str) -> String {
    if account.is_empty() {
        return text;
    }
    let edge = |s: &str, end: bool| {
        ["/", "\\", "%2F", "%2f", "%5C", "%5c"].iter().any(|e| if end { s.ends_with(e) } else { s.starts_with(e) })
    };
    let (mut out, mut rest) = (String::with_capacity(text.len()), text.as_str());
    while let Some(i) = rest.find(account) {
        let (before, after) = (&rest[..i], &rest[i + account.len()..]);
        out.push_str(before);
        out.push_str(if edge(before, true) && (edge(after, false) || after.is_empty()) { "<account>" } else { account });
        rest = after;
    }
    out + rest
}

/// `text` with every path shortened (the module's words)
pub fn clean(text: &str, account: &str) -> String {
    let mut out = String::with_capacity(text.len());
    let mut i = 0;
    while let Some(c) = text[i..].chars().next() {
        if starts(text, i) {
            let end = i + ends(&text[i..]);
            if let Some(s) = short(&text[i..end]) {
                out.push_str(&s);
                i = end;
                continue;
            }
        }
        out.push(c);
        i += c.len_utf8();
    }
    unnamed(out, account)
}

/// The last thing that went wrong in a run's log
fn last_error(log: &str) -> Option<&str> {
    log.lines().rev().find(|l| ["failed", " error: ", " unhandled: ", " panic on thread "].iter().any(|w| l.contains(w)))
}

/// The system's name and version, as it says them itself
fn system() -> String {
    #[cfg(target_os = "macos")]
    let v = std::process::Command::new("/usr/bin/sw_vers").arg("-productVersion").output()
        .map(|o| format!("macOS {}", String::from_utf8_lossy(&o.stdout).trim()));
    #[cfg(windows)]
    let v = {
        use std::os::windows::process::CommandExt;
        std::process::Command::new("cmd").args(["/C", "ver"]).creation_flags(0x0800_0000).output() // CREATE_NO_WINDOW
            .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
    };
    #[cfg(target_os = "linux")]
    let v = std::fs::read_to_string("/etc/os-release").map(|t| {
        t.lines().find_map(|l| l.strip_prefix("PRETTY_NAME=")).unwrap_or("Linux").trim_matches('"').to_string()
    });
    let name = v.unwrap_or_else(|e| format!("{} (its version: {e})", std::env::consts::OS));
    format!("{name}, {}", std::env::consts::ARCH)
}

/// The runs' logs, cleaned, the last run's first
fn logs(dir: &Path, account: &str) -> Result<Vec<(String, String)>, String> {
    let mut logs = Vec::new();
    for n in 0..crate::applog::KEEP {
        let name = if n == 0 { crate::applog::NAME.to_string() } else { format!("installer.{n}.log") };
        match std::fs::read(dir.join(&name)) {
            Ok(b) => logs.push((name, clean(&String::from_utf8_lossy(&b), account))),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
            Err(e) => return Err(format!("Reading {name}: {e}")),
        }
    }
    if logs.is_empty() {
        return Err("The installer has no logs yet.".into());
    }
    Ok(logs)
}

/// What the report says, a line each: `facts` are the page's (the handheld, the card, the step)
fn lines(logs: &[(String, String)], facts: &[(String, String)], account: &str) -> Vec<(String, String)> {
    let wrong = logs.first().filter(|(n, _)| n == crate::applog::NAME).and_then(|(_, l)| last_error(l));
    let mut out = vec![("Installer".to_string(), env!("CARGO_PKG_VERSION").to_string()), ("System".to_string(), system())];
    out.extend(facts.iter().map(|(k, v)| (k.clone(), clean(v, account).replace(['\n', '\r'], " "))));
    out.push(("Last error this time".into(), wrong.unwrap_or("none").to_string()));
    out
}

/// The files that are sent or saved: the report first, then each run's log
fn files(dir: &Path, facts: &[(String, String)], account: &str) -> Result<Vec<(String, String)>, String> {
    let logs = logs(dir, account)?;
    let mut report = String::from("ZyperOS Installer report\n\n");
    for (k, v) in lines(&logs, facts, account) {
        report.push_str(&format!("{k}: {v}\n"));
    }
    report.push_str("\nWhere files are on this computer is left out: <home>, <drive>, <share> and <folder> stand for it.\n");
    Ok(std::iter::once((REPORT.to_string(), report)).chain(logs).collect())
}

/// Save Logs' zip
pub fn pack(dir: &Path, facts: &[(String, String)], account: &str) -> Result<Vec<u8>, String> {
    let mut zip = zip::ZipWriter::new(std::io::Cursor::new(Vec::new()));
    let how = zip::write::SimpleFileOptions::default().compression_method(zip::CompressionMethod::Deflated);
    for (name, text) in files(dir, facts, account)? {
        zip.start_file(name, how).map_err(|e| e.to_string())?;
        zip.write_all(text.as_bytes()).map_err(|e| e.to_string())?;
    }
    Ok(zip.finish().map_err(|e| e.to_string())?.into_inner())
}

/// The ZyperOS Board (src/reportlink.h has the same address)
pub const BOARD: &str = "https://zyperos.com/board";
/// The most the Board takes (portal/src/tickets.js)
const MOST: usize = 10 * 1024 * 1024;

/// What Report a Bug shows before anything is sent, a line each
pub fn told(dir: &Path, facts: &[(String, String)], account: &str) -> Result<Vec<(String, String)>, String> {
    Ok(lines(&logs(dir, account)?, facts, account))
}

/// The same files as the Board takes them: a .tar.gz
fn tar_gz(files: &[(String, String)]) -> std::io::Result<Vec<u8>> {
    let mut tar = tar::Builder::new(flate2::write::GzEncoder::new(Vec::new(), flate2::Compression::default()));
    for (name, text) in files {
        let mut h = tar::Header::new_ustar();
        h.set_size(text.len() as u64);
        h.set_mode(0o644);
        tar.append_data(&mut h, name, text.as_bytes())?;
    }
    tar.into_inner()?.finish()
}

/// The logs to the Board, as the handheld's Report a Bug sends its own (src/reportsend.c): its answer is a ticket,
/// which the report's link carries. Only the reporter and the developers can open them there
pub fn send(board: &str, dir: &Path, facts: &[(String, String)], account: &str) -> Result<String, String> {
    let bytes = tar_gz(&files(dir, facts, account)?).map_err(|e| e.to_string())?;
    if bytes.len() > MOST {
        return Err("The logs are larger than the 10 MB the Board takes.".into());
    }
    let agent: ureq::Agent = ureq::Agent::config_builder()
        .user_agent(crate::lookup::USER_AGENT)
        .timeout_connect(Some(std::time::Duration::from_secs(15)))
        .timeout_global(Some(std::time::Duration::from_secs(120)))
        .http_status_as_error(false)
        .build()
        .into();
    let mut r = agent.post(format!("{board}/tickets")).header("content-type", "application/gzip").send(&bytes[..])
        .map_err(|e| format!("Could not reach the ZyperOS Board: {e}"))?;
    let status = r.status().as_u16();
    let said = r.body_mut().read_to_string().map_err(|e| format!("Could not read the ZyperOS Board's answer: {e}"))?;
    let said = said.trim();
    if status == 201 && said.len() == 10 && said.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit()) {
        return Ok(said.to_string());
    }
    log_line!("report: the Board said {status}: {}", said.chars().take(200).collect::<String>());
    Err(match status {
        // (its own sentences, in English)
        400 | 413 | 429 | 500 | 503 if said.len() < 200 && !said.contains('<') => said.to_string(),
        _ => format!("The ZyperOS Board did not take the logs (error {status})."),
    })
}

/// The report form's link: h, v, b and t are the Board's own (portal/src/pages/new.js, shortReport); from, title and
/// body are what Board item 469 asks for, left out by a Board that does not know them. Installer reports are told
/// from the handheld's by how their title starts
pub fn link(board: &str, told: &[(String, String)], device: &str, board_id: &str, ticket: &str) -> String {
    link_within(if cfg!(windows) { EXPLORER } else { usize::MAX }, board, told, device, board_id, ticket)
}

/// The longest link given to Windows' explorer, which is reported to cut what it opens at 260 characters, its end
/// included, and to show a folder in place of the page
const EXPLORER: usize = 259;

/// The link in `most` characters: where it is longer, the facts stay out of it (the logs' own report has them), then
/// the whole description
fn link_within(most: usize, board: &str, told: &[(String, String)], device: &str, board_id: &str, ticket: &str) -> String {
    let plain = |s: &str| !s.is_empty() && s.len() <= 32 && s.bytes().all(|c| c.is_ascii_alphanumeric() || b"._-".contains(&c));
    let mut out = format!("{board}/r?from=installer&v={}", env!("CARGO_PKG_VERSION"));
    for (k, v) in [("h", device), ("b", board_id), ("t", ticket)] {
        if plain(v) {
            out.push_str(&format!("&{k}={v}"));
        }
    }
    out = out + "&title=" + &crate::art::encode("Installer: ");
    let ask = "What happened:\n\n\nWhat I did just before:\n\n\n";
    let mut body = format!("{ask}---\n");
    for (k, v) in told {
        body.push_str(&format!("{k}: {}\n", v.chars().take(300).collect::<String>()));
    }
    [body.as_str(), ask].iter().map(|b| format!("{out}&body={}", crate::art::encode(b))).find(|l| l.len() <= most).unwrap_or(out)
}

/// `bytes` in `dir` as `<name>.zip`, or `<name> 2.zip` and on: a zip saved
/// before is never written over
pub fn put(dir: &Path, name: &str, bytes: &[u8]) -> std::io::Result<PathBuf> {
    for n in 1.. {
        let path = dir.join(if n == 1 { format!("{name}.zip") } else { format!("{name} {n}.zip") });
        match std::fs::File::create_new(&path) {
            Ok(mut f) => {
                return match f.write_all(bytes).and_then(|()| f.sync_all()) {
                    Ok(()) => Ok(path),
                    Err(e) => {
                        drop(f);
                        std::fs::remove_file(&path)?;
                        Err(e)
                    }
                };
            }
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {}
            Err(e) => return Err(e),
        }
    }
    unreachable!("a name is free before the numbers end")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[track_caller]
    fn says(from: &str, to: &str) {
        assert_eq!(clean(from, "jane"), to);
    }

    #[test]
    fn a_path_loses_where_it_is() {
        says("left out: /Volumes/Games/Console/Roms/Nintendo 64/1080 Snow.zip: is a zip with no game in it",
             "left out: <drive>/…/Nintendo 64/1080 Snow.zip: is a zip with no game in it");
        says("look: 2 folders: /Users/jane/My Things/Roms | /Volumes/Big Drive", "look: 2 folders: <home>/My Things/Roms | <drive>");
        says("could not read \"/home/jane/a/b/c/x.sfc\" (os error 2)", "could not read \"<home>/…/c/x.sfc\" (os error 2)");
        says("moving /Users/jane/a.zip to /run/media/jane/STICK/x/y/z.zip: no room", "moving <home>/a.zip to <drive>/…/y/z.zip: no room");
        says("/srv/private/roms/gba/a.gba", "<folder>/…/gba/a.gba");
    }

    #[test]
    fn windows_and_shares() {
        says(r"left out: C:\Users\Jane Doe\Desktop\old\SNES\a.sfc: why", "left out: <home>/…/SNES/a.sfc: why");
        says(r"D:\Roms\a.sfc", "<drive>/Roms/a.sfc");
        says(r"\\NAS-OF-JANE\media\x\y\z.chd: gone", "<share>/…/y/z.chd: gone");
        says("smb://nas/media/z.chd", "<share>/z.chd");
    }

    #[test]
    fn the_card_and_the_system_stay() {
        says("copy: /Volumes/ZYPEROS/Roms/SFC/images/a.png: read-only", "copy: <card>/Roms/SFC/images/a.png: read-only");
        says("authopen: couldn't open /dev/rdisk4: Operation not permitted", "authopen: couldn't open /dev/rdisk4: Operation not permitted");
        says("copy: Roms/32X (0 of 10785 games started) at 38 MB/s", "copy: Roms/32X (0 of 10785 games started) at 38 MB/s");
        says("error: x at tauri://localhost/app.js:12:3 | https://github.com/tarikbc/ZyperOS/releases",
             "error: x at tauri://localhost/app.js:12:3 | https://github.com/tarikbc/ZyperOS/releases");
    }

    #[test]
    fn the_account_in_an_address() {
        says("asset://localhost/%2FUsers%2Fjane%2Fa.png", "asset://localhost/%2FUsers%2F<account>%2Fa.png");
        says("file:///Users/jane/x/y/z.png", "file://<home>/…/y/z.png");
        // (a game may have the account's name)
        says("copy: jane goes home.gb", "copy: jane goes home.gb");
    }

    #[test]
    fn the_zip_has_the_report_and_every_run() {
        let dir = std::env::temp_dir().join(format!("zyperos-savelogs-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        assert!(pack(&dir, &[], "jane").is_err());
        std::fs::write(dir.join("installer.log"), "[1s] fresh: failed: /Users/jane/a/b/c.img: gone\n[2s] page: step: card\n").unwrap();
        std::fs::write(dir.join("installer.2.log"), "[1s] an older run\n").unwrap();
        let bytes = pack(&dir, &[("Handheld".into(), "R36S".into())], "jane").unwrap();
        let mut zip = zip::ZipArchive::new(std::io::Cursor::new(&bytes)).unwrap();
        let names: Vec<String> = (0..zip.len()).map(|i| zip.by_index(i).unwrap().name().unwrap().to_string()).collect();
        assert_eq!(names, [REPORT, "installer.log", "installer.2.log"]);
        let report = std::io::read_to_string(zip.by_name(REPORT).unwrap()).unwrap();
        assert!(report.contains("Handheld: R36S\n"), "{report}");
        assert!(report.contains("Last error this time: [1s] fresh: failed: <home>/…/b/c.img: gone\n"), "{report}");
        let (one, two) = (put(&dir, "Logs", &bytes).unwrap(), put(&dir, "Logs", b"x").unwrap());
        assert!(one.ends_with("Logs.zip") && two.ends_with("Logs 2.zip"));
        assert_eq!(std::fs::read(&one).unwrap(), bytes);
        std::fs::remove_dir_all(&dir).unwrap();
    }

    /// What the Board gets, read back, and what each of its answers does. The Board here is this test's own
    #[test]
    fn the_board_gets_the_logs_and_gives_a_ticket() {
        use std::io::{BufRead, BufReader, Read};
        let dir = std::env::temp_dir().join(format!("zyperos-sendlogs-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("installer.log"), "[1s] fresh: failed: /Users/jane/a/b/c.img: gone\n").unwrap();
        let answer = |head: &'static str, body: &'static str| {
            let l = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
            let at = format!("http://{}/board", l.local_addr().unwrap());
            let got = std::thread::spawn(move || {
                let mut s = BufReader::new(l.accept().unwrap().0);
                let (mut first, mut n) = (String::new(), 0);
                s.read_line(&mut first).unwrap();
                loop {
                    let mut h = String::new();
                    s.read_line(&mut h).unwrap();
                    if let Some(v) = h.to_lowercase().strip_prefix("content-length:") {
                        n = v.trim().parse().unwrap();
                    }
                    if h == "\r\n" {
                        break;
                    }
                }
                let mut b = vec![0; n];
                s.read_exact(&mut b).unwrap();
                write!(s.get_mut(), "HTTP/1.1 {head}\r\ncontent-length: {}\r\nconnection: close\r\n\r\n{body}", body.len()).unwrap();
                (first, b)
            });
            (send(&at, &dir, &[("Handheld".into(), "R36S".into())], "jane"), got.join().unwrap())
        };
        let (ticket, (first, bytes)) = answer("201 Created", "abcdefgh23\n");
        assert_eq!(ticket.unwrap(), "abcdefgh23");
        assert!(first.starts_with("POST /board/tickets "), "{first}");
        let mut tar = tar::Archive::new(flate2::read::GzDecoder::new(&bytes[..]));
        let got: Vec<(String, String)> = tar.entries().unwrap().map(|e| {
            let mut e = e.unwrap();
            let name = e.path().unwrap().to_string_lossy().into_owned();
            let mut t = String::new();
            e.read_to_string(&mut t).unwrap();
            (name, t)
        }).collect();
        assert_eq!(got.iter().map(|x| x.0.as_str()).collect::<Vec<_>>(), [REPORT, "installer.log"]);
        assert!(got[0].1.contains("Handheld: R36S\n") && !got.iter().any(|x| x.1.contains("jane")), "{got:?}");
        assert_eq!(answer("429 Too Many", "Too many logs from here. Try again later.\n").0.unwrap_err(), "Too many logs from here. Try again later.");
        assert_eq!(answer("201 Created", "<html>").0.unwrap_err(), "The ZyperOS Board did not take the logs (error 201).");
        assert_eq!(answer("404 Not Found", "<html>").0.unwrap_err(), "The ZyperOS Board did not take the logs (error 404).");
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn the_reports_link() {
        let told = [("Handheld".to_string(), "R36S & co".to_string())];
        let l = link_within(usize::MAX, BOARD, &told, "r36s", "v21", "abcdefgh23");
        assert!(l.starts_with(&format!("https://zyperos.com/board/r?from=installer&v={}&h=r36s&b=v21&t=abcdefgh23&title=Installer%3A%20&body=", env!("CARGO_PKG_VERSION"))), "{l}");
        assert!(l.contains("R36S%20%26%20co"), "{l}");
        assert!(!link(BOARD, &told, "", "a b", "").contains("&b="));
    }

    /// Windows: under explorer's 260 for each handheld and board, with the ticket and both questions in it
    #[test]
    fn the_reports_link_in_explorer() {
        let told = [("Last error this time".to_string(), "\u{6e38}".repeat(300))];
        println!("longest: {}", link_within(usize::MAX, BOARD, &told, "r36s", "v21", "abcdefgh23").len());
        for d in &crate::cards::DEVICES {
            for b in ["", "r36s-v22-2025-05-18"] {
                let l = link_within(EXPLORER, BOARD, &told, d.id, b, "abcdefgh23");
                assert!(l.len() < 260 && l.contains("&t=abcdefgh23&title=Installer%3A%20"), "{} {l}", l.len());
                assert!(b != "" || l.contains("&body=What%20happened"), "{} {l}", l.len());
            }
        }
        assert!(!link_within(150, BOARD, &told, "r36s", "v21", "abcdefgh23").contains("&body="));
    }

    /// ZYPEROS_LOGS=<a log folder> ZYPEROS_LOGS_TO=<a folder>: that folder's
    /// logs, packed as the button packs them
    #[test]
    #[ignore = "reads a log folder of this computer"]
    fn a_real_log_folder() {
        let get = |k: &str| PathBuf::from(std::env::var(k).expect(k));
        let home = PathBuf::from(std::env::var("HOME").expect("HOME"));
        let bytes = pack(&get("ZYPEROS_LOGS"), &[], &home.file_name().unwrap().to_string_lossy()).unwrap();
        println!("{} bytes in {}", bytes.len(), put(&get("ZYPEROS_LOGS_TO"), "logs", &bytes).unwrap().display());
    }
}

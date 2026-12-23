// SPDX-License-Identifier: GPL-3.0-only
//! Games made into what the card plays best before they are copied, as
//! Beehive's Compress page makes them: a `.hive` (Beehive's packs, for the
//! Beehive cores) or a `.chd` of a disc, a PSP disc's a DVD `.chd` (PPSSPP
//! reads the kind `chdman createdvd` writes), all through Beehive's own
//! packager crate; and a `.7z` repacked as a `.zip`, since
//! Diatom unpacks `.zip` only, or unpacked for a shelf that takes no `.zip`.
//! Every file made is read back and checked before it takes its name.

use std::collections::BTreeMap;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicBool;

use beehive::game::Game as BeeGame;
use beehive::measure::Measured;
use beehive::pack::{OutputFormat, Preset};
use serde::{Deserialize, Serialize};

/// What a game is made into before it goes on the card
#[derive(Serialize, Deserialize, Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
#[serde(rename_all = "lowercase")]
pub enum Make {
    /// Copied as it is
    Same,
    Hive,
    Chd,
    /// A .7z repacked as a .zip
    Zip,
    /// A .7z's one game file, unpacked
    Unpack,
}

impl Make {
    pub fn extension(self) -> Option<&'static str> {
        match self {
            Make::Hive => Some("hive"),
            Make::Chd => Some("chd"),
            Make::Zip => Some("zip"),
            Make::Same | Make::Unpack => None,
        }
    }
}

/// Bytes per second of music for each quality step: Beehive's own figures
/// (gui/src/main.rs, audio_rate), only for estimates
fn audio_rate(preset: Preset) -> f64 {
    match preset {
        Preset::Smallest => 6_000.0,
        Preset::Tiny => 10_200.0,
        Preset::Small => 12_300.0,
        Preset::Handheld => 16_500.0,
        Preset::Balanced => 23_500.0,
        Preset::High => 32_000.0,
        Preset::Archival => 111_000.0,
    }
}
/// Beehive's shares left after compression (gui/src/main.rs): an MSU-1
/// data file after zstd, a CD data track after zstd, a CD image as a .chd
const DATA_RATIO: f64 = 0.75;
const DISC_DATA_RATIO: f64 = 0.6;
const CHD_RATIO: f64 = 0.65;

/// What one disc or cartridge can be made into, and about how big each is
#[derive(Clone, Debug)]
pub struct Unit {
    /// Beehive's game: a disc (a PSP disc's too), an MSU-1 set or an MSU-MD
    /// game
    pub game: Option<BeeGame>,
    /// A .7z: its entries' names and sizes
    pub sevenz: Option<Vec<(String, u64)>>,
    /// What a disc not read yet can likely be made into, by its system and
    /// type: one on an old card's Linux partition (games.rs, from_card),
    /// read when it is copied; its sizes not known before
    pub guess: Vec<Make>,
}

impl Unit {
    /// The shelf of a disc Beehive read, from that read (games.rs's
    /// decide, so the disc isn't read again to know it)
    pub fn disc_shelf(&self) -> Option<&'static str> {
        use beehive::manifest::System;
        match self.game.as_ref()? {
            BeeGame::SegaCd(_) => Some("SEGACD"),
            BeeGame::PceCd(_) => Some("PCE"),
            BeeGame::Saturn(_) => Some("SATURN"),
            BeeGame::Psp(_) => Some("PSP"),
            BeeGame::ChdOnly(d) => match d.system {
                System::Psx => Some("PS1"),
                System::Saturn => Some("SATURN"),
                System::Dreamcast => Some("DC"),
                _ => None,
            },
            BeeGame::Msu1(_) | BeeGame::MsuMd(_) => None,
        }
    }
}

/// What a game (all its discs) can be made into, for the page
#[derive(Serialize, Clone, Debug, Default)]
#[serde(rename_all = "camelCase")]
pub struct Info {
    /// Beside Same: each format every disc can be made into (before the
    /// shelf's own list is asked)
    pub makes: Vec<Make>,
    /// A .hive's size at each quality step
    pub hive: BTreeMap<Preset, u64>,
    pub chd: u64,
    /// The .7z's game unpacked (and about that for a .zip)
    pub unpacked: u64,
    /// Lossless isn't for it (Beehive's cores for discs have no FLAC)
    pub no_flac: bool,
    /// Its sizes made aren't known: a disc not read yet (Unit::guess)
    pub unknown: bool,
}

/// Looks at one disc or cartridge's main file
pub fn unit(main: &Path, files: &[PathBuf]) -> Unit {
    let ext = main.extension().map(|e| e.to_string_lossy().to_ascii_lowercase()).unwrap_or_default();
    let mut u = Unit { game: None, sevenz: None, guess: Vec::new() };
    match ext.as_str() {
        "7z" => u.sevenz = list_7z(main).ok(),
        "cue" | "iso" | "gdi" | "chd" => u.game = BeeGame::open(main).ok(),
        "sfc" | "smc" => {
            if let Some(msu) = files.iter().find(|f| f.extension().is_some_and(|e| e.eq_ignore_ascii_case("msu"))) {
                u.game = BeeGame::open(msu).ok();
            }
        }
        "md" | "gen" | "bin" | "smd" if files.len() > 1 => u.game = BeeGame::open(main).ok(),
        _ => {}
    }
    u
}

fn size(p: &Path) -> u64 {
    std::fs::metadata(p).map(|m| m.len()).unwrap_or(0)
}

/// What every one of `units` can be made into, and the sizes
pub fn info(units: &[Unit]) -> Info {
    info_measured(units, &[])
}

/// What measure() found of one unit: None where there is nothing to measure
#[derive(Clone, Debug, Default)]
pub struct Sampled {
    /// Beehive's own, for a .hive
    hive: Option<Measured>,
    /// The share of its disc's bytes left in a .chd
    chd: Option<f64>,
}

/// Each unit measured from samples of its own music and data: as Beehive's
/// Compress page measures a game (beehive::measure), and as a .chd's pieces
/// are compressed (chd_share). Nothing for a cartridge or a .7z
pub fn measure(units: &[Unit]) -> Vec<Sampled> {
    let no = AtomicBool::new(false);
    units.iter().map(|u| u.game.as_ref().map_or_else(Sampled::default, |g| Sampled {
        hive: beehive::measure::measure(g, &no).ok(),
        chd: g.formats().contains(&OutputFormat::Chd).then(|| chd_share(g)).flatten(),
    })).collect()
}

/// Pieces of a disc looked at to know its .chd's size, spread evenly from
/// its first to its last
const CHD_PIECES: u64 = 128;

/// The share of a disc's bytes its .chd keeps: pieces of the disc
/// compressed by the same crate, codecs and hunks its .chd is written with
/// (beehive's chd_write and psp). None where it can't be read
fn chd_share(g: &BeeGame) -> Option<f64> {
    use chd::write::{ChdWriteOptions, ChdWriter};
    use rayon::prelude::*;
    let (options, pieces, raw) = match g {
        BeeGame::Psp(p) => {
            let options = ChdWriteOptions::dvd().logical_bytes(p.bytes);
            let pieces = psp_pieces(p, options.sizes().0 as usize)?;
            let raw = pieces.iter().map(Vec::len).sum();
            (options, pieces, raw)
        }
        _ => {
            let (pieces, raw) = cd_pieces(&g.disc()?.toc)?;
            (ChdWriteOptions::cd().logical_bytes((pieces.len() * beehive::chd_write::HUNK) as u64), pieces, raw)
        }
    };
    if raw == 0 {
        return None;
    }
    let writer = ChdWriter::new(std::io::Cursor::new(Vec::new()), options).ok()?;
    writer.compressor().ok()?;
    let made: usize = pieces.par_iter()
        .map_init(|| writer.compressor().expect("made above"), |by, p| by.compress(p).map(|c| c.len()))
        .sum::<chd::Result<usize>>().ok()?;
    Some(made as f64 / raw as f64)
}

/// Where `CHD_PIECES` pieces of `each` start in `len`, spread evenly, or
/// every one where there are no more than that
fn piece_starts(len: u64, each: u64) -> Vec<u64> {
    let all = len.div_ceil(each);
    if all <= CHD_PIECES {
        return (0..all).map(|i| i * each).collect();
    }
    (0..CHD_PIECES).map(|i| i * (all - 1) / (CHD_PIECES - 1) * each).collect()
}

fn psp_pieces(p: &beehive::psp::PspDisc, hunk: usize) -> Option<Vec<Vec<u8>>> {
    let mut f = std::fs::File::open(&p.image).ok()?;
    piece_starts(p.bytes, hunk as u64).into_iter().map(|at| {
        let mut b = vec![0u8; hunk];
        f.seek(SeekFrom::Start(at)).ok()?;
        f.read_exact(&mut b[..(p.bytes - at).min(hunk as u64) as usize]).ok()?;
        Some(b)
    }).collect()
}

/// Hunks of a CD image as its .chd has them (each sector in a frame, its
/// subcode empty, music big-endian), and how many bytes of the image they are
fn cd_pieces(toc: &beehive::disc::DiscToc) -> Option<(Vec<Vec<u8>>, usize)> {
    use beehive::{chd_write::{FRAME, HUNK}, disc::{DiscReader, TrackKind}};
    let total: u64 = toc.tracks.iter().map(|t| t.sectors()).sum();
    let mut reader = DiscReader::open(toc).ok()?;
    let mut raw = 0;
    let mut out = Vec::new();
    for at in piece_starts(total, (HUNK / FRAME) as u64) {
        let mut hunk = vec![0u8; HUNK];
        for (k, frame) in hunk.chunks_exact_mut(FRAME).enumerate() {
            // sector `n` of all the tracks, end to end
            let mut n = at + k as u64;
            let Some(t) = toc.tracks.iter().find(|t| { let here = n < t.sectors(); if !here { n -= t.sectors(); } here }) else { break };
            let s = reader.sector(t, t.start + n).ok()?;
            frame[..s.len()].copy_from_slice(s);
            raw += s.len();
            if t.kind == TrackKind::Audio {
                frame[..s.len()].chunks_exact_mut(2).for_each(|b| b.swap(0, 1));
            }
        }
        out.push(hunk);
    }
    Some((out, raw))
}

/// info(), its .hive sizes from what measure() found (Beehive's estimate:
/// stored + data × its measured share + music seconds × its measured rate)
/// and its .chd's from its own pieces, each unit not measured as info() has
/// it
pub fn info_measured(units: &[Unit], measured: &[Sampled]) -> Info {
    let mut out = Info::default();
    let mut makes: Option<Vec<Make>> = None;
    for (k, u) in units.iter().enumerate() {
        let m = measured.get(k).and_then(|s| s.hive.as_ref());
        let chd_left = measured.get(k).and_then(|s| s.chd).unwrap_or(CHD_RATIO);
        let mut mine = Vec::new();
        let (mut fixed, mut audio, mut chd, mut no_flac) = (0f64, 0f64, 0u64, true);
        if let Some(g) = &u.game {
            for f in g.formats() {
                mine.push(match f {
                    OutputFormat::Hive => Make::Hive,
                    OutputFormat::Chd => Make::Chd,
                });
            }
            match g {
                BeeGame::Msu1(ms) => {
                    let tracks: Vec<u64> = ms.tracks.iter().map(|(_, p)| size(p)).collect();
                    audio = tracks.iter().map(|b| b.saturating_sub(8) as f64 / 4.0 / 44_100.0).sum();
                    fixed = size(&ms.rom) as f64
                        + ms.data.as_deref().map(size).unwrap_or(0) as f64 * m.and_then(|m| m.data_ratio).unwrap_or(DATA_RATIO);
                    no_flac = false;
                }
                BeeGame::MsuMd(d) | BeeGame::SegaCd(d) | BeeGame::PceCd(d) | BeeGame::Saturn(d) | BeeGame::ChdOnly(d) => {
                    audio = d.audio_seconds();
                    let rom = d.rom.as_deref().map(size).unwrap_or(0);
                    fixed = match &d.rom {
                        Some(_) => rom as f64,
                        None => d.data_bytes() as f64 * m.and_then(|m| m.data_ratio).unwrap_or(DISC_DATA_RATIO),
                    };
                    chd = rom + ((d.source_bytes() - rom) as f64 * chd_left) as u64;
                }
                BeeGame::Psp(p) => chd = (p.bytes as f64 * chd_left) as u64,
            }
        }
        if u.game.is_none() && !u.guess.is_empty() {
            mine.extend(u.guess.iter().copied());
            out.unknown = true;
        }
        if let Some(entries) = &u.sevenz {
            mine.push(Make::Zip);
            mine.push(Make::Unpack);
            out.unpacked += entries.iter().map(|e| e.1).sum::<u64>();
        }
        out.no_flac |= no_flac && mine.contains(&Make::Hive);
        for p in Preset::ALL {
            let rate = m.and_then(|m| m.audio_rates.get(&p).copied())
                .unwrap_or_else(|| audio_rate(if no_flac { p.without_flac() } else { p }));
            *out.hive.entry(p).or_default() += (fixed + audio * rate) as u64;
        }
        out.chd += chd;
        makes = Some(match makes {
            None => mine,
            Some(m) => m.into_iter().filter(|x| mine.contains(x)).collect(),
        });
    }
    out.makes = makes.unwrap_or_default();
    out
}

/// The share of a game made so far, as Beehive's Compress page counts it
/// (compress.js, fraction)
pub fn fraction(p: &beehive::pack::Progress, has_data: bool, chd: bool) -> Option<f64> {
    use beehive::pack::Progress as P;
    if chd {
        return match p {
            P::Found { .. } => Some(0.02),
            P::Data { done, total } => Some(0.02 + 0.83 * if *total > 0 { *done as f64 / *total as f64 } else { 1.0 }),
            P::Verifying => Some(0.86),
            _ => None,
        };
    }
    match p {
        P::Found { .. } => Some(0.02),
        // Reading and encoding, as it goes; a finished track's own event moves nothing
        P::Work { done, total } => Some(0.02 + if has_data { 0.68 } else { 0.88 } * if *total > 0 { *done as f64 / *total as f64 } else { 1.0 }),
        P::Track { .. } => None,
        P::Data { done, total } => Some(0.7 + 0.25 * if *total > 0 { *done as f64 / *total as f64 } else { 1.0 }),
        P::Writing => Some(if has_data { 0.7 } else { 0.92 }),
        P::Verifying => Some(0.96),
        P::Warning { .. } => None,
    }
}

/// Makes one unit into `make` in folder `dir`, the new file named `name`
/// (with its extension). Returns every file written, the main one first
#[allow(clippy::too_many_arguments)]
pub fn make(u: &Unit, main: &Path, make: Make, preset: Preset, dir: &Path, name: &str, takes: &[&str],
            progress: &(dyn Fn(f64) + Sync), cancel: &AtomicBool) -> Result<Vec<PathBuf>, String> {
    std::fs::create_dir_all(dir).map_err(|e| format!("Can't make {}: {e}", dir.display()))?;
    let out = dir.join(name);
    match make {
        Make::Same => Err("nothing to make".into()),
        Make::Hive | Make::Chd => {
            let g = u.game.as_ref().ok_or_else(|| format!("{} can't be made into that", file_name(main)))?;
            let format = if make == Make::Hive { OutputFormat::Hive } else { OutputFormat::Chd };
            let preset = match g {
                BeeGame::Msu1(_) => preset,
                _ => preset.without_flac(),
            };
            let has_data = g.disc().is_some_and(|d| d.toc.data_tracks().next().is_some()) || matches!(g, BeeGame::Msu1(m) if m.data.is_some());
            let opts = beehive::pack::PackOptions {
                preset,
                audio: None,
                data: beehive::manifest::DataCodec::ZstdSeekable,
                zstd_level: 19,
                title: None,
            };
            let report = |p: beehive::pack::Progress| {
                if let Some(f) = fraction(&p, has_data, make == Make::Chd) {
                    progress(f);
                }
            };
            let r = g.make(&out, format, &opts, &report, cancel).map_err(|e| {
                if e.downcast_ref::<beehive::pack::Cancelled>().is_some() { "cancelled".to_string() } else { format!("{e:#}") }
            })?;
            Ok(std::iter::once(r.output).chain(r.also_written).collect())
        }
        Make::Zip => {
            repack_7z(main, &out, progress, cancel)?;
            Ok(vec![out])
        }
        Make::Unpack => {
            let entries = u.sevenz.as_ref().ok_or("not a .7z")?;
            let game = one_game(entries, takes).ok_or_else(|| format!("{} holds no one game file to unpack", file_name(main)))?;
            let out = dir.join(Path::new(&game).file_name().unwrap_or_default());
            unpack_7z(main, &game, &out, progress, cancel)?;
            Ok(vec![out])
        }
    }
}

fn file_name(p: &Path) -> String {
    p.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()
}

/// The one entry of a .7z a shelf taking `takes` plays
pub fn one_game(entries: &[(String, u64)], takes: &[&str]) -> Option<String> {
    let mut games = entries.iter().filter(|(n, _)| {
        Path::new(n).extension().is_some_and(|e| takes.iter().any(|t| e.eq_ignore_ascii_case(t)))
    });
    match (games.next(), games.next()) {
        (Some((n, _)), None) => Some(n.clone()),
        _ => None,
    }
}

/// A .7z's files: names and sizes
pub fn list_7z(p: &Path) -> Result<Vec<(String, u64)>, String> {
    let a = sevenz_rust2::Archive::open(p).map_err(|e| format!("{e}"))?;
    Ok(a.files.iter().filter(|f| f.has_stream() && !f.is_directory()).map(|f| (f.name().to_string(), f.size())).collect())
}

/// A hidden name beside `out` to write to; renamed to `out` once checked
fn part_of(out: &Path) -> PathBuf {
    out.with_file_name(format!(".{}.part", file_name(out)))
}

fn cancelled(cancel: &AtomicBool) -> bool {
    cancel.load(std::sync::atomic::Ordering::Relaxed)
}

/// A .7z's files repacked into a .zip at `out`, Deflate, in the same order,
/// then read back and each file's CRC-32 compared with the .7z's
pub fn repack_7z(src: &Path, out: &Path, progress: &(dyn Fn(f64) + Sync), cancel: &AtomicBool) -> Result<(), String> {
    let part = part_of(out);
    let r = (|| {
        let total: u64 = list_7z(src)?.iter().map(|e| e.1).sum::<u64>().max(1);
        let mut zip = zip::ZipWriter::new(std::fs::File::create(&part).map_err(|e| format!("{e}"))?);
        // Zip64 only for a file of 4 GiB or more, as Info-ZIP and 7-Zip
        // write it: Diatom (diatom/src/zip.c) reads a zip's sizes from its
        // headers, where Zip64 leaves 0xFFFFFFFF, and a small game written
        // so never started
        let opts = zip::write::SimpleFileOptions::default()
            .compression_method(zip::CompressionMethod::Deflated);
        let mut done = 0u64;
        let mut want: Vec<(String, u32)> = Vec::new();
        let mut buf = vec![0u8; 1 << 20];
        let mut failed: Option<String> = None;
        sevenz_rust2::ArchiveReader::open(src, sevenz_rust2::Password::empty())
            .map_err(|e| format!("{e}"))?
            .for_each_entries(|entry, reader| {
                if entry.is_directory() || !entry.has_stream() {
                    return Ok(true);
                }
                if let Err(e) = zip.start_file(entry.name(), opts.large_file(entry.size() >= u64::from(u32::MAX))) {
                    failed = Some(format!("{e}"));
                    return Ok(false);
                }
                let mut crc = crc32fast::Hasher::new();
                loop {
                    if cancelled(cancel) {
                        failed = Some("cancelled".into());
                        return Ok(false);
                    }
                    let k = reader.read(&mut buf)?;
                    if k == 0 {
                        break;
                    }
                    crc.update(&buf[..k]);
                    zip.write_all(&buf[..k])?;
                    done += k as u64;
                    progress(0.9 * done as f64 / total as f64);
                }
                want.push((entry.name().to_string(), crc.finalize()));
                Ok(true)
            })
            .map_err(|e| format!("{e}"))?;
        if let Some(e) = failed {
            return Err(e);
        }
        let f = zip.finish().map_err(|e| format!("{e}"))?;
        f.sync_all().map_err(|e| format!("{e}"))?;
        drop(f);
        // Read back: every file there, whole, with the CRC-32 it had
        let mut z = zip::ZipArchive::new(std::fs::File::open(&part).map_err(|e| format!("{e}"))?).map_err(|e| format!("{e}"))?;
        if z.len() != want.len() {
            return Err("the new .zip doesn't hold every file".into());
        }
        for (name, crc) in &want {
            let mut e = z.by_name(name).map_err(|e| format!("{name}: {e}"))?;
            let mut h = crc32fast::Hasher::new();
            loop {
                let k = e.read(&mut buf).map_err(|e| format!("{name}: {e}"))?;
                if k == 0 {
                    break;
                }
                h.update(&buf[..k]);
            }
            if h.finalize() != *crc {
                return Err(format!("{name} read back different from the .zip"));
            }
        }
        progress(1.0);
        std::fs::rename(&part, out).map_err(|e| format!("{e}"))
    })();
    if r.is_err() {
        let _ = std::fs::remove_file(&part);
    }
    r.map_err(|e| if e == "cancelled" { e } else { format!("Repacking {} as a .zip: {e}", file_name(src)) })
}

/// One file of a .7z, `name`, unpacked to `out` (the .7z checks its CRC-32
/// as it reads)
pub fn unpack_7z(src: &Path, name: &str, out: &Path, progress: &(dyn Fn(f64) + Sync), cancel: &AtomicBool) -> Result<(), String> {
    let part = part_of(out);
    let r = (|| {
        let mut w = std::fs::File::create(&part).map_err(|e| format!("{e}"))?;
        let mut found = false;
        let mut failed: Option<String> = None;
        let mut buf = vec![0u8; 1 << 20];
        sevenz_rust2::ArchiveReader::open(src, sevenz_rust2::Password::empty())
            .map_err(|e| format!("{e}"))?
            .for_each_entries(|entry, reader| {
                if entry.name() != name {
                    return Ok(true);
                }
                found = true;
                let total = entry.size().max(1);
                let mut done = 0u64;
                loop {
                    if cancelled(cancel) {
                        failed = Some("cancelled".into());
                        return Ok(false);
                    }
                    let k = reader.read(&mut buf)?;
                    if k == 0 {
                        break;
                    }
                    w.write_all(&buf[..k])?;
                    done += k as u64;
                    progress(done as f64 / total as f64);
                }
                Ok(false)
            })
            .map_err(|e| format!("{e}"))?;
        if let Some(e) = failed {
            return Err(e);
        }
        if !found {
            return Err(format!("{name} isn't in it"));
        }
        w.sync_all().map_err(|e| format!("{e}"))?;
        drop(w);
        std::fs::rename(&part, out).map_err(|e| format!("{e}"))
    })();
    if r.is_err() {
        let _ = std::fs::remove_file(&part);
    }
    r.map_err(|e| if e == "cancelled" { e } else { format!("Unpacking {}: {e}", file_name(src)) })
}


#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("zyperos-convert-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    /// A made-up PSP disc (no real game): 21 sectors (an odd count, the last
    /// hunk half empty), not all alike, with a PSP's primary volume descriptor
    /// at sector 16, as Beehive's own test makes one (packager/tests/psp.rs)
    fn fake_psp_iso(path: &Path) -> Vec<u8> {
        let mut data: Vec<u8> = (0..21 * 2048).map(|i| ((i * 7) ^ (i >> 11)) as u8).collect();
        let pvd = &mut data[16 * 2048..17 * 2048];
        pvd[0] = 1;
        pvd[1..6].copy_from_slice(b"CD001");
        pvd[6] = 1;
        pvd[8..40].copy_from_slice(b"PSP GAME                        ");
        std::fs::write(path, &data).unwrap();
        data
    }

    /// A PSP disc made into a DVD .chd by Beehive's packager, as the
    /// Compress step makes it: .chd only, read back whole by chd
    #[test]
    fn psp_iso_to_dvd_chd() {
        let d = tmp("dvd");
        let iso = d.join("Game.iso");
        let data = fake_psp_iso(&iso);
        let u = unit(&iso, std::slice::from_ref(&iso));
        assert!(matches!(u.game, Some(BeeGame::Psp(_))));
        let i = info(std::slice::from_ref(&u));
        assert_eq!(i.makes, vec![Make::Chd]);
        assert!(i.chd > 0);
        let no = AtomicBool::new(false);
        let out = make(&u, &iso, Make::Chd, Preset::Handheld, &d, "Game.chd", &[], &|_| {}, &no).unwrap();
        assert_eq!(out, vec![d.join("Game.chd")]);
        let mut c = chd::Chd::open(std::fs::File::open(&out[0]).unwrap(), None).unwrap();
        assert_eq!(c.header().unit_bytes(), 2048);
        assert_eq!(c.header().logical_bytes(), data.len() as u64);
        let tags: Vec<u32> = c.metadata_refs().map(|m| { use chd::metadata::MetadataTag; m.unwrap().metatag() }).collect();
        assert_eq!(tags, vec![beehive::psp::DVD_TAG]);
        // chdman, where it is installed, finds it sound
        if let Ok(o) = std::process::Command::new("chdman").args(["verify", "-i"]).arg(&out[0]).output() {
            assert!(o.status.success(), "{}", String::from_utf8_lossy(&o.stderr));
        }
        // An .iso that is no PSP disc is offered nothing to make
        std::fs::write(d.join("Other.iso"), vec![0u8; 21 * 2048]).unwrap();
        let other = d.join("Other.iso");
        let o = unit(&other, std::slice::from_ref(&other));
        assert!(info(&[o]).makes.is_empty());
        std::fs::remove_dir_all(&d).unwrap();
    }

    /// A CD's .chd, and a PSP disc's, told from pieces of it: all of a
    /// small one's, so within its header and map of what is then made
    #[test]
    fn a_chds_size_is_measured() {
        let d = tmp("chd-size");
        let no = AtomicBool::new(false);
        // a data track of 900 sectors, and one of music that is no pattern
        let mut seed = 7u32;
        let mut noise = || { seed = seed.wrapping_mul(1_103_515_245).wrapping_add(12_345); (seed >> 16) as u8 };
        let mut data = Vec::new();
        for i in 0..900u32 {
            let mut s = vec![0u8; 2352];
            s[..12].copy_from_slice(&[0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0]);
            let lba = i + 150;
            let bcd = |v: u32| ((v / 10) << 4 | v % 10) as u8;
            s[12..16].copy_from_slice(&[bcd(lba / 4500), bcd(lba / 75 % 60), bcd(lba % 75), 2]);
            for b in &mut s[24..2072] { *b = if i % 3 == 0 { noise() } else { (i / 9) as u8 }; }
            data.extend(s);
        }
        let music: Vec<u8> = (0..300 * 2352).map(|_| noise()).collect();
        std::fs::write(d.join("Game (Track 1).bin"), &data).unwrap();
        std::fs::write(d.join("Game (Track 2).bin"), &music).unwrap();
        let cue = d.join("Game.cue");
        std::fs::write(&cue, "FILE \"Game (Track 1).bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\nFILE \"Game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n").unwrap();
        let toc = beehive::disc::read_image(&cue).unwrap();
        let (pieces, raw) = cd_pieces(&toc).unwrap();
        assert!(raw as u64 <= toc.bytes() && !pieces.is_empty());
        let share = {
            use chd::write::{ChdWriteOptions, ChdWriter};
            let w = ChdWriter::new(std::io::Cursor::new(Vec::new()), ChdWriteOptions::cd().logical_bytes((pieces.len() * beehive::chd_write::HUNK) as u64)).unwrap();
            let mut c = w.compressor().unwrap();
            pieces.iter().map(|p| c.compress(p).unwrap().len()).sum::<usize>() as f64 / raw as f64
        };
        let r = beehive::chd_write::write_chd(&toc, &d.join("Game.chd"), &|_| {}, &no).unwrap();
        let said = share * toc.bytes() as f64;
        assert!((said - r.bytes as f64).abs() < r.bytes as f64 * 0.08, "said {said}, made {}", r.bytes);
        // the PSP disc's, all of it looked at
        let iso = d.join("Psp.iso");
        fake_psp_iso(&iso);
        let u = [unit(&iso, std::slice::from_ref(&iso))];
        let said = info_measured(&u, &measure(&u)).chd;
        let made = make(&u[0], &iso, Make::Chd, Preset::Handheld, &d, "Psp.chd", &[], &|_| {}, &no).unwrap();
        assert!(size(&made[0]).abs_diff(said) < 1024, "said {said}, made {}", size(&made[0]));
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn a_discs_pieces_spread_over_it() {
        assert_eq!(piece_starts(100, 8), (0..13).map(|i| i * 8).collect::<Vec<u64>>());
        let s = piece_starts(1 << 30, 8);
        assert_eq!((s.len() as u64, s[0], *s.last().unwrap()), (CHD_PIECES, 0, (1 << 30) - 8));
        assert!(piece_starts(0, 8).is_empty());
    }

    /// A real PSP disc: PSP_ISO=<.iso> PSP_CHD_DIR=<folder for its .chd>
    #[test]
    #[ignore]
    fn a_real_psp_iso() {
        let iso = PathBuf::from(std::env::var("PSP_ISO").expect("PSP_ISO"));
        let dir = PathBuf::from(std::env::var("PSP_CHD_DIR").expect("PSP_CHD_DIR"));
        let u = unit(&iso, std::slice::from_ref(&iso));
        make(&u, &iso, Make::Chd, Preset::Handheld, &dir, "Game.chd", &[], &|_| {}, &AtomicBool::new(false)).unwrap();
    }

    /// testdata/sevenz/game.7z (its make.sh): a made-up 300 KB Game.z64 and
    /// a readme, LZMA2
    #[test]
    fn sevenz_repacked_and_unpacked() {
        let src = Path::new(env!("CARGO_MANIFEST_DIR")).join("testdata/sevenz/game.7z");
        let want: Vec<u8> = (0..300 * 1024usize).map(|i| ((i * 31 + (i >> 9)) & 255) as u8).collect();
        let entries = list_7z(&src).unwrap();
        assert_eq!(entries, vec![("Game.z64".to_string(), 300 * 1024), ("readme.txt".to_string(), 30)]);
        let d = tmp("7z");
        let no = AtomicBool::new(false);
        // As a .zip: both files, whole
        let zip = d.join("Game.zip");
        repack_7z(&src, &zip, &|_| {}, &no).unwrap();
        let mut z = zip::ZipArchive::new(std::fs::File::open(&zip).unwrap()).unwrap();
        let mut got = Vec::new();
        z.by_name("Game.z64").unwrap().read_to_end(&mut got).unwrap();
        assert_eq!(got, want);
        assert_eq!(z.len(), 2);
        // A plain zip, as Diatom reads one: each file's sizes in its headers
        // (no Zip64's 0xFFFFFFFF there), opened by version 2.0
        let raw = std::fs::read(&zip).unwrap();
        let le32 = |b: &[u8]| u32::from_le_bytes([b[0], b[1], b[2], b[3]]);
        let le16 = |b: &[u8]| u16::from_le_bytes([b[0], b[1]]);
        assert_eq!(le32(&raw[..4]), 0x0403_4b50);
        assert_eq!((le16(&raw[4..]), le32(&raw[22..])), (20, 300 * 1024), "the local header");
        let cd = raw.windows(4).position(|w| w == b"PK\x01\x02").unwrap();
        assert_eq!((le16(&raw[cd + 6..]), le32(&raw[cd + 24..])), (20, 300 * 1024), "the central directory");
        assert!(!raw.windows(4).any(|w| w == b"PK\x06\x06"), "no Zip64 end record");
        // Unpacked: the one game file a shelf of .z64 takes
        let u = unit(&src, std::slice::from_ref(&src));
        let out = make(&u, &src, Make::Unpack, Preset::Handheld, &d, "Game", &["n64", "z64", "v64", "zip"], &|_| {}, &no).unwrap();
        assert_eq!(out, vec![d.join("Game.z64")]);
        assert_eq!(std::fs::read(&out[0]).unwrap(), want);
        assert_eq!(info(&[u]).makes, vec![Make::Zip, Make::Unpack]);
        // Stopped: nothing left behind
        let stop = AtomicBool::new(true);
        let gone = d.join("Stopped.zip");
        assert_eq!(repack_7z(&src, &gone, &|_| {}, &stop), Err("cancelled".to_string()));
        assert!(!gone.exists() && !part_of(&gone).exists());
    }

    #[test]
    fn one_game_in_a_7z() {
        let e = |n: &str| (n.to_string(), 1u64);
        assert_eq!(one_game(&[e("Mario.z64"), e("readme.txt")], &["z64", "n64"]), Some("Mario.z64".into()));
        assert_eq!(one_game(&[e("a.z64"), e("b.z64")], &["z64"]), None);
        assert_eq!(one_game(&[e("readme.txt")], &["z64"]), None);
    }
}

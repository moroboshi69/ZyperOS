//! Which shelves play a .hive on the ZyperOS the games go to: a .hive opens
//! only in a Beehive core, and not every ZyperOS has them. Asked of the card
//! for Add games, and of the ZyperOS being installed for a New Install or an
//! Update: a release's own list of its files (docs/updates.md), or the files
//! in the image chosen (seed.rs). The page warns before games are made into
//! .hive files that the card could not play.

use std::path::Path;

use crate::squashfs::Node;

const SYSTEMS: &str = include_str!("../../../config/systems.cfg");

/// The name every Beehive core ends with (config/systems.cfg)
const CORE: &str = "_beehive";

/// The tags of the shelves that list .hive files and have a Beehive core
/// `has` says is there
fn shelves(has: &dyn Fn(&str) -> bool) -> Vec<&'static str> {
    SYSTEMS
        .lines()
        .filter_map(|l| l.strip_prefix("sys|"))
        .map(|l| l.split('|').collect::<Vec<_>>())
        .filter(|f| f.len() > 6 && f[6].split(',').any(|e| e.trim() == "hive"))
        .filter(|f| f[2].split(',').map(str::trim).any(|c| c.ends_with(CORE) && has(c)))
        .map(|f| f[3])
        .collect()
}

fn file_of(core: &str) -> String {
    format!("{core}_libretro.so")
}

/// On a card with ZyperOS, its games partition at `volume`. A folder of
/// cores that can't be looked in is an error, never "none"
pub fn on_card(volume: &Path) -> Result<Vec<&'static str>, String> {
    let dir = volume.join("ZyperOS/cores");
    let names = std::fs::read_dir(&dir)
        .and_then(|d| d.map(|e| e.map(|e| e.file_name().to_string_lossy().into_owned())).collect::<Result<Vec<_>, _>>())
        .map_err(|e| format!("Reading {}: {e}", dir.display()))?;
    Ok(shelves(&|c| names.contains(&file_of(c))))
}

/// In a release, from its list of files for the handheld
/// (ZyperOS-r36s-update.txt): a line a file, its path last
pub fn in_list(list: &str) -> Result<Vec<&'static str>, String> {
    if !list.starts_with("zyperos-update ") || !list.lines().any(|l| l == "end" || l.starts_with("end ")) {
        return Err("The release's list of files is not one this installer can read.".into());
    }
    Ok(shelves(&|c| {
        let path = format!("cores/{}", file_of(c));
        list.lines().filter(|l| l.starts_with("file ")).any(|l| l.rsplit(' ').next() == Some(&path))
    }))
}

/// In a card image, from the files its first start puts on the card
pub fn in_image(nodes: &[Node]) -> Vec<&'static str> {
    shelves(&|c| {
        let file = file_of(c);
        nodes.iter().any(|n| matches!(n, Node::File(p, _) if p.len() == 3 && p[0] == "ZyperOS" && p[1] == "cores" && p[2] == file))
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    const EVERY: [&str; 5] = ["MD", "PCE", "SEGACD", "SFC", "SATURN"];

    fn sorted(mut v: Vec<&'static str>) -> Vec<&'static str> {
        v.sort_unstable();
        v
    }

    fn list(cores: &[&str]) -> String {
        let files: String = cores.iter().map(|c| format!("file 00 1 0 1 g cores/{c}_libretro.so\n")).collect();
        format!("zyperos-update 1\nkind folder\ndevice r36s\n{files}end\n")
    }

    /// Every shelf a .hive can be made for has a core to play it, so none is
    /// warned about on a ZyperOS with all four
    #[test]
    fn every_shelf_hives_are_made_for() {
        let all = sorted(shelves(&|_| true));
        assert_eq!(all, sorted(EVERY.to_vec()));
        assert_eq!(all, sorted(crate::games::SHELVES.iter().filter(|s| s.exts.contains(&"hive")).map(|s| s.tag).collect()));
        assert!(shelves(&|_| false).is_empty());
    }

    #[test]
    fn a_releases_list() {
        // ZyperOS 1.1.2's cores for these shelves: none is a Beehive core
        assert!(in_list(&list(&["snes9x2010", "picodrive", "genesis_plus_gx", "mednafen_pce_fast"])).unwrap().is_empty());
        // Each core by itself: the shelves it plays, and no other
        assert_eq!(in_list(&list(&["snes9x_beehive"])).unwrap(), ["SFC"]);
        assert_eq!(sorted(in_list(&list(&["genesis_plus_gx_beehive"])).unwrap()), ["MD", "SEGACD"]);
        // Not a list, or one cut short: no answer, rather than "none"
        assert!(in_list("<html>").is_err());
        assert!(in_list("zyperos-update 1\nfile 00 1 0 1 g cores/snes9x_beehive_libretro.so\n").is_err());
    }

    /// The newest release's list, as the page asks for it, for every handheld
    /// it has an image for: `cargo test -- --ignored the_newest_releases_lists`
    #[test]
    #[ignore]
    fn the_newest_releases_lists() {
        let r = crate::release::latest().unwrap();
        for d in r.devices() {
            println!("{} on the {}: {:?}", r.version(), d.id(), in_list(&crate::release::files_list(&r, d).unwrap()).unwrap());
        }
    }

    #[test]
    fn a_card_and_an_image() {
        let dir = std::env::temp_dir().join(format!("zy-hive-{}", std::process::id()));
        assert!(on_card(&dir).is_err(), "no cores folder is no answer");
        std::fs::create_dir_all(dir.join("ZyperOS/cores")).unwrap();
        assert!(on_card(&dir).unwrap().is_empty());
        std::fs::write(dir.join("ZyperOS/cores/snes9x_beehive_libretro.so"), b"x").unwrap();
        assert_eq!(on_card(&dir).unwrap(), ["SFC"]);
        std::fs::remove_dir_all(&dir).unwrap();

        let f = |p: &str| Node::File(p.split('/').map(String::from).collect(), 1);
        assert!(in_image(&[f("ZyperOS/cores/snes9x2010_libretro.so")]).is_empty());
        assert_eq!(in_image(&[f("ZyperOS/cores/snes9x_beehive_libretro.so")]), ["SFC"]);
    }
}

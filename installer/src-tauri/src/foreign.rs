//! Systems ZyperOS does not have, so a folder of their games is named for
//! what it is ("Commodore 64") and not said to be a problem. A file is one of
//! theirs only where both agree: the nearest folder that names a system names
//! this one, and the file is of a type it uses (or an archive that holds one).

use std::path::Path;

struct System {
    name: &'static str,
    /// Its folder's names, each as games.rs's `key` makes it
    folders: &'static [&'static str],
    exts: &'static [&'static str],
}

const fn sys(name: &'static str, folders: &'static [&'static str], exts: &'static [&'static str]) -> System {
    System { name, folders, exts }
}

const DISC: &[&str] = &["iso", "cue", "chd", "bin", "img", "ccd", "mds", "m3u"];

const SYSTEMS: [System; 66] = [
    sys("Commodore 64", &["commodore64", "c64"], &["d64", "d71", "d81", "g64", "t64", "tap", "prg", "p00", "crt", "nib", "x64", "m3u"]),
    sys("Commodore 128", &["commodore128", "c128"], &["d64", "d71", "d81", "g64", "prg", "crt"]),
    sys("Commodore VIC-20", &["commodorevic20", "vic20"], &["d64", "prg", "crt", "tap", "t64", "20", "40", "60", "70", "a0", "b0"]),
    sys("Commodore Plus/4", &["commodoreplus4", "plus4", "commodore16", "c16", "c16plus4"], &["d64", "prg", "tap", "t64", "crt"]),
    sys("Commodore PET", &["commodorepet", "pet"], &["d64", "d80", "d82", "prg", "tap", "t64"]),
    sys("Amiga CD32", &["amigacd32", "commodoreamigacd32", "cd32"], DISC),
    sys("Commodore CDTV", &["commodorecdtv", "cdtv", "amigacdtv"], DISC),
    sys("Amiga", &["amiga", "commodoreamiga", "amiga500", "amiga600", "amiga1200", "amigaocs", "amigaecs", "amigaaga"],
        &["adf", "adz", "dms", "ipf", "hdf", "hdz", "lha", "lzx", "slave", "info", "fdi", "m3u", "uae"]),
    sys("Amstrad CPC", &["amstradcpc", "cpc", "amstrad", "amstradgx4000", "gx4000"], &["dsk", "sna", "cdt", "voc", "cpr", "tap", "m3u"]),
    sys("ZX Spectrum", &["zxspectrum", "sinclairzxspectrum", "spectrum", "zxs"], &["tzx", "tap", "z80", "sna", "szx", "scl", "trd", "dsk", "pzx", "rzx", "mgt"]),
    sys("ZX81", &["zx81", "sinclairzx81"], &["p", "p81", "81", "t81", "tzx"]),
    sys("SAM Coupe", &["samcoupe", "mgtsamcoupe"], &["dsk", "mgt", "sbt", "sad"]),
    sys("Atari ST", &["atarist", "st", "ste", "atariste", "ataristefalcon"], &["st", "stx", "msa", "dim", "ipf", "hd", "m3u"]),
    sys("Atari 8-bit", &["atari800", "atari400", "atarixl", "atarixe", "atarixegs", "atari8bit", "atari8bitfamily", "xegs"],
        &["atr", "atx", "xex", "xfd", "cas", "car", "rom", "bin", "dcm", "com", "bas"]),
    sys("Atari Jaguar CD", &["atarijaguarcd", "jaguarcd"], &["cue", "bin", "cdi", "chd", "iso"]),
    sys("Atari Jaguar", &["atarijaguar", "jaguar"], &["j64", "jag", "rom", "bin", "abs", "cof", "prg"]),
    sys("Apple II", &["apple2", "appleii", "apple2e", "appleiie"], &["dsk", "do", "po", "nib", "woz", "2mg", "hdv", "m3u"]),
    sys("Apple IIGS", &["apple2gs", "appleiigs"], &["2mg", "po", "hdv", "dsk", "woz"]),
    sys("Macintosh", &["macintosh", "applemacintosh", "classicmacintosh", "mac"], &["dsk", "img", "hda", "hfs", "sit", "dmg", "toast", "iso", "cue", "chd"]),
    sys("MS-DOS", &["dos", "msdos", "pcdos", "ibmpc", "dosbox"], &["exe", "com", "bat", "conf", "dosz", "img", "ima", "iso", "cue", "m3u"]),
    sys("Windows", &["windows", "windows9x", "win95", "win98", "winxp", "pcwindows"], &["exe", "msi", "bat", "iso", "cue", "img"]),
    sys("NEC PC-88", &["pc88", "pc8800", "pc8801", "necpc88", "necpc8801"], &["d88", "88d", "cmt", "t88", "u88", "m3u"]),
    sys("NEC PC-98", &["pc98", "pc9800", "pc9801", "necpc98", "necpc9801"], &["d88", "d98", "88d", "98d", "fdi", "fdd", "hdi", "hdm", "hdn", "nhd", "xdf", "tfd", "dcp", "dup", "m3u"]),
    sys("Sharp X1", &["sharpx1", "x1"], &["2d", "2hd", "d88", "88d", "dx1", "tap", "tfd", "hdm", "xdf"]),
    sys("Sharp X68000", &["sharpx68000", "x68000", "x68k"], &["dim", "img", "d88", "88d", "hdm", "dup", "2hd", "xdf", "hdf", "m3u"]),
    sys("FM Towns", &["fmtowns", "fujitsufmtowns", "towns"], &["cue", "iso", "chd", "bin", "ccd", "mds", "hdm", "d77", "d88"]),
    sys("Fujitsu FM-7", &["fm7", "fujitsufm7"], &["d77", "t77", "d88", "2d"]),
    sys("Tandy Color Computer", &["coco", "trs80coco", "tandycolorcomputer", "colorcomputer", "tandycoco"], &["dsk", "cas", "ccc", "rom", "vdk", "bin", "wav", "bas"]),
    sys("TRS-80", &["trs80", "tandytrs80"], &["dsk", "dmk", "cmd", "cas", "jv1", "jv3"]),
    sys("Dragon 32", &["dragon32", "dragon", "dragon64"], &["cas", "vdk", "dsk", "ccc", "rom", "wav"]),
    sys("BBC Micro", &["bbcmicro", "bbc", "acornbbcmicro"], &["ssd", "dsd", "uef", "adf", "adl", "csw"]),
    sys("Acorn Electron", &["acornelectron", "electron"], &["uef", "ssd", "dsd", "adf", "csw"]),
    sys("Acorn Archimedes", &["acornarchimedes", "archimedes"], &["adf", "apd", "jfd", "hdf", "arc"]),
    sys("Oric", &["oric", "oricatmos", "tangerineoric"], &["tap", "dsk", "ort"]),
    sys("Thomson MO/TO", &["thomson", "moto", "thomsonmoto", "to8", "mo5"], &["fd", "sap", "k7", "m7", "m5", "rom"]),
    sys("TI-99", &["ti99", "ti994a", "texasinstrumentsti994a"], &["rpk", "ctg", "dsk", "bin", "c", "d", "g"]),
    sys("Nintendo GameCube", &["gamecube", "nintendogamecube", "gc", "ngc"], &["iso", "gcm", "gcz", "rvz", "ciso", "wbfs", "wia", "m3u"]),
    sys("Nintendo Wii U", &["wiiu", "nintendowiiu"], &["wud", "wux", "wua", "rpx"]),
    sys("Nintendo Wii", &["wii", "nintendowii", "wiiware"], &["iso", "wbfs", "rvz", "wia", "gcz", "ciso", "wad"]),
    sys("Nintendo 3DS", &["3ds", "nintendo3ds", "n3ds", "new3ds", "nintendonew3ds"], &["3ds", "cia", "cci", "cxi", "3dsx", "app"]),
    sys("Nintendo Switch", &["switch", "nintendoswitch", "nsw"], &["nsp", "xci", "nsz", "xcz", "nro"]),
    sys("PlayStation 2", &["playstation2", "ps2", "sonyplaystation2"], &["iso", "chd", "cso", "zso", "bin", "cue", "img", "mdf", "nrg", "gz", "m3u"]),
    sys("PlayStation 3", &["playstation3", "ps3", "sonyplaystation3"], &["iso", "pkg", "ps3", "rap"]),
    sys("PlayStation 4", &["playstation4", "ps4", "sonyplaystation4"], &["pkg"]),
    sys("PlayStation Vita", &["playstationvita", "psvita", "vita", "sonyplaystationvita"], &["vpk", "pkg", "psvita", "mai"]),
    sys("Xbox 360", &["xbox360", "microsoftxbox360", "x360"], &["iso", "xex", "god", "zar"]),
    sys("Xbox", &["xbox", "microsoftxbox"], &["iso", "xiso", "xbe", "cci"]),
    sys("Philips CD-i", &["cdi", "philipscdi", "cdimono1"], DISC),
    sys("PC-FX", &["pcfx", "necpcfx"], DISC),
    sys("Pippin", &["pippin", "applepippin", "applebandaipippin", "bandaipippin"], DISC),
    sys("Intellivision", &["intellivision", "mattelintellivision", "intv"], &["int", "bin", "rom", "itv"]),
    sys("Odyssey 2", &["odyssey2", "magnavoxodyssey2", "videopac", "philipsvideopac", "o2em"], &["bin", "o2", "rom"]),
    sys("Channel F", &["channelf", "fairchildchannelf"], &["bin", "chf", "rom"]),
    sys("Arcadia 2001", &["arcadia2001", "arcadia", "emersonarcadia2001", "emersonarcadia"], &["bin", "rom"]),
    sys("Bally Astrocade", &["astrocade", "ballyastrocade", "astrocde"], &["bin", "rom"]),
    sys("CreatiVision", &["creativision", "vtechcreativision", "crvision"], &["bin", "rom"]),
    sys("Sega Pico", &["segapico"], &["bin", "md", "gen", "smd"]),
    sys("Casio PV-1000", &["pv1000", "casiopv1000"], &["bin", "rom"]),
    sys("Casio Loopy", &["loopy", "casioloopy"], &["bin", "ic1", "rom"]),
    sys("Watara Supervision", &["supervision", "watarasupervision"], &["sv", "bin", "rom"]),
    sys("Mega Duck", &["megaduck", "creatronicmegaduck"], &["bin", "md1", "md2", "duck"]),
    sys("Gamate", &["gamate", "bitcorpgamate"], &["bin", "rom"]),
    sys("V.Smile", &["vsmile", "vtechvsmile"], &["bin", "rom"]),
    sys("N-Gage", &["ngage", "nokiangage"], &["n-gage", "ngage", "app", "sis"]),
    sys("Sega Model 2", &["model2", "segamodel2"], &[]),
    sys("Sega Model 3", &["model3", "segamodel3"], &[]),
];

/// Words after a system's name in a folder's that say nothing of which
const PLAIN: [&str; 14] = ["game", "games", "rom", "roms", "disk", "disks", "disc", "discs", "tape", "tapes", "collection", "set", "pack", "files"];

/// The system a folder's name names, with or without what follows it: its
/// files' type ("Amiga ADF"), "games", a part in brackets
fn named(folder: &str) -> Option<&'static System> {
    let of = |k: &str| SYSTEMS.iter().find(|s| s.folders.contains(&k));
    let plain = crate::games::unbracketed(folder);
    std::iter::once(plain.as_str()).chain(plain.rsplit(" - ")).find_map(|part| {
        let mut words: Vec<String> = part.split(|c: char| c.is_whitespace() || c == '_').map(crate::games::key).filter(|w| !w.is_empty()).collect();
        loop {
            if let Some(s) = of(&words.concat()) {
                return Some(s);
            }
            let last = words.pop()?;
            if !PLAIN.contains(&last.as_str()) && !of(&words.concat()).is_some_and(|s| s.exts.contains(&last.as_str())) {
                return None;
            }
        }
    })
}

fn ext(name: &str) -> String {
    Path::new(name).extension().map(|e| e.to_string_lossy().to_ascii_lowercase()).unwrap_or_default()
}

/// The system without a place in ZyperOS that `file` is for; `folders`, the
/// names of those it is in, the nearest first
pub fn system(file: &Path, folders: &[String]) -> Option<&'static str> {
    let s = folders.iter().find_map(|f| match crate::games::folder_shelf(f) {
        Some(_) => Some(None),
        None => named(f).map(Some),
    })??;
    let is = |n: &str| s.exts.contains(&ext(n).as_str());
    let name = file.to_string_lossy();
    let its = match ext(&name).as_str() {
        "zip" => crate::games::zip_names(file)?.iter().any(|n| is(n)),
        "7z" => crate::convert::list_7z(file).ok()?.iter().any(|e| is(&e.0)),
        _ => is(&name),
    };
    its.then_some(s.name)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn at(file: &str, folders: &[&str]) -> Option<&'static str> {
        system(Path::new(file), &folders.iter().map(|s| s.to_string()).collect::<Vec<_>>())
    }

    #[test]
    fn a_folder_and_a_file_type_name_the_system() {
        assert_eq!(at("Elite.d64", &["Commodore 64 - Games"]), Some("Commodore 64"));
        assert_eq!(at("Turrican.adf", &["T", "Amiga ADF"]), Some("Amiga"));
        assert_eq!(at("Doom.jag", &["Atari - Jaguar (J64)"]), Some("Atari Jaguar"));
        assert_eq!(at("Game.iso", &["GC iso"]), Some("Nintendo GameCube"));
        assert_eq!(at("Game.dsk", &["Amstrad - CPC"]), Some("Amstrad CPC"));
    }

    #[test]
    fn never_from_one_of_the_two_alone() {
        // the type alone, the folder alone, and a folder that is only like one
        assert_eq!(at("Elite.d64", &["Old Games"]), None);
        assert_eq!(at("Readme.txt", &["Commodore 64"]), None);
        assert_eq!(at("Elite.d64", &["Commodore 64 Manuals"]), None);
        // the nearest folder that names a system says which
        assert_eq!(at("Game.iso", &["PlayStation", "PS2"]), None);
        assert_eq!(at("Game.iso", &["PS2", "PlayStation"]), Some("PlayStation 2"));
    }

    #[test]
    fn none_is_a_system_zyperos_has() {
        for s in &SYSTEMS {
            for f in s.folders {
                assert_eq!(crate::games::folder_shelf(f), None, "{} is a folder of ZyperOS's own", f);
                assert_eq!(&crate::games::key(f), f);
            }
        }
    }
}

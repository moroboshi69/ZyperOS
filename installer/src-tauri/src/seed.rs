// ZyperOS's own files for the card, from the image being written: the folder
// the handheld's first start copies onto a card with no ZyperOS
// (plastron's package/zyperos/zyperos.init, seed(): /usr/share/zyperos/card
// in its system), put on a fresh install's games partition here instead
// (exfat.rs, writer.rs), so that start finds ZyperOS there and copies
// nothing. The same files: the image's own, ZyperOS/VERSION with them, so
// zyperos.init, which copies only when the card has no launch.sh, no
// launcher or an older version than the image's, leaves them as they are.
//
// As seed() takes them: everything under the folder, at any depth, but the
// names at its top that start with a dot, which its `"$SEED/"*` leaves out;
// so never a .userdata, whose absence is what makes the handheld's first
// start its first (the tutorial, sd/zyperos/launch.sh's FIRST_START).
//
// An image from before the folder has none: its card gets an empty games
// partition, and the handheld's first start copies ZyperOS as it always did.

use crate::squashfs::{Node, Open, Tree};

/// Where the folder is in the image's system
pub const FOLDER: [&str; 4] = ["usr", "share", "zyperos", "card"];

/// The folder's files and folders, as they go on the card
pub struct Seed {
    tree: Tree,
    /// What goes on the card, parents first (exfat.rs's tree)
    pub nodes: Vec<Node>,
    /// Each of the tree's nodes' place in `nodes`, None for one left out
    place: Vec<Option<usize>>,
    /// The files' bytes, all of them
    pub bytes: u64,
}

/// The image's seed, read from its system's tables: one pass over the image,
/// to the end of its system's squashfs. None for an image without one.
pub fn read(open: Open, progress: &mut dyn FnMut(u64, u64), cancelled: &dyn Fn() -> bool) -> Result<Option<Seed>, String> {
    let (at, len) = crate::closed::span(&mut *open().map_err(|e| format!("Opening the image: {e}"))?, crate::closed::ROOT, "system")?;
    let Some(tree) = crate::squashfs::tree(open, at, len, &FOLDER, progress, cancelled)? else { return Ok(None) };
    Ok(Some(of(tree)))
}

fn of(tree: Tree) -> Seed {
    let mut nodes = Vec::new();
    let mut place = Vec::with_capacity(tree.nodes.len());
    let mut bytes = 0;
    for node in &tree.nodes {
        let path = match node {
            Node::Dir(p) | Node::File(p, _) => p,
        };
        if path[0].starts_with('.') {
            place.push(None);
            continue;
        }
        if let Node::File(_, len) = node {
            bytes += len;
        }
        place.push(Some(nodes.len()));
        nodes.push(node.clone());
    }
    Seed { tree, nodes, place, bytes }
}

impl Seed {
    /// Every file's bytes as `sink(its index in nodes, offset in it, bytes)`,
    /// in the image's order: one pass over the image (squashfs.rs's stream)
    pub fn stream(
        &self,
        open: Open,
        sink: crate::squashfs::Sink,
        progress: &mut dyn FnMut(u64, u64),
        cancelled: &dyn Fn() -> bool,
    ) -> Result<(), String> {
        self.tree.stream(
            open,
            &mut |node, at, piece| match self.place[node] {
                Some(n) => sink(n, at, piece),
                None => Ok(()),
            },
            progress,
            cancelled,
        )
    }

    /// Each file's index in `nodes`, by its path
    #[cfg(test)]
    pub fn index(&self) -> std::collections::HashMap<Vec<String>, usize> {
        self.nodes
            .iter()
            .enumerate()
            .filter_map(|(i, n)| match n {
                Node::File(p, _) => Some((p.clone(), i)),
                Node::Dir(_) => None,
            })
            .collect()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    /// The squashfs fixture with a seed: usr/share/zyperos/card as an image
    /// has it, with a dot-folder at its top that stays off the card
    #[test]
    fn the_seed_as_seed_takes_it() {
        let fs = crate::squashfs::tests::fixture("seed.sqfs");
        let image = crate::closed::tests::image_with(&fs);
        let open = || -> std::io::Result<Box<dyn std::io::Read + Send>> { Ok(Box::new(std::io::Cursor::new(image.clone()))) };
        let seed = read(&open, &mut |_, _| {}, &|| false).unwrap().unwrap();
        let names: Vec<String> = seed
            .nodes
            .iter()
            .map(|n| match n {
                Node::Dir(p) => p.join("/") + "/",
                Node::File(p, _) => p.join("/"),
            })
            .collect();
        assert!(names.contains(&"ZyperOS/launch.sh".to_string()), "{names:?}");
        assert!(names.contains(&"ZyperOS/.hidden".to_string()), "dot-files inside ZyperOS/ come: {names:?}");
        assert!(names.contains(&"Roms/GB/".to_string()), "{names:?}");
        assert!(!names.iter().any(|n| n.starts_with(".userdata")), "{names:?}");
        let index = seed.index();
        let mut got: HashMap<usize, Vec<u8>> = HashMap::new();
        seed.stream(
            &open,
            &mut |n, at, piece| {
                let v = got.entry(n).or_default();
                v.resize(v.len().max((at as usize) + piece.len()), 0);
                v[at as usize..at as usize + piece.len()].copy_from_slice(piece);
                Ok(())
            },
            &mut |_, _| {},
            &|| false,
        )
        .unwrap();
        let launch = &got[&index[&vec!["ZyperOS".to_string(), "launch.sh".to_string()]]];
        assert_eq!(launch, b"#!/bin/sh\necho launch\n");
        let big = &got[&index[&vec!["ZyperOS".to_string(), "zyperos.elf".to_string()]]];
        assert_eq!(big.len(), 300_000);
        assert!(big.iter().enumerate().all(|(i, &b)| b == (i % 251) as u8));
        assert_eq!(seed.bytes, seed.nodes.iter().map(|n| if let Node::File(_, l) = n { *l } else { 0 }).sum::<u64>());
        // No seed: an image from before it
        let old = crate::closed::tests::image_with(&crate::squashfs::tests::fixture("v111.sqfs"));
        let open = || -> std::io::Result<Box<dyn std::io::Read + Send>> { Ok(Box::new(std::io::Cursor::new(old.clone()))) };
        assert!(read(&open, &mut |_, _| {}, &|| false).unwrap().is_none());
    }
}

// Box art and video snaps from the player's game lists (esmedia.rs) made
// smaller on their way to the card, as the player's own scripts did with
// ImageMagick, pngquant and ffmpeg.
//
// Box art: shrunk to the size ZyperOS ever draws a cover at, its longest
// edge 512 (src/artshrink.c's ART_MAX_PX: the shelf card is 332x461, and a
// landscape cover can be drawn 464 wide), by averaging each area of pixels as
// artshrink.c does (image's thumbnail), never made larger; then a PNG's
// colours cut to a palette of 256 by imagequant, pngquant's own library, at
// the quality the level asks (pngquant's --quality min-max: one it can't
// reach that low keeps its colours, as pngquant leaves such a file alone).
// A copy no smaller than the file it came from is not used: the file goes
// as it is.
//
// A JPEG is always made a PNG so, whatever its size, and whether it comes
// out smaller or not: ZyperOS draws PNG covers (src/main.c starts its
// picture loader for PNG alone), so a .jpg on the card shows nothing.
//
// A PNG drawn at its own size already (512 or less on its longest edge)
// and of 256 colours already goes as it is, not tried: there is nothing
// left to take out of it. On a collection of those, trying them saved
// almost nothing (2 of 63 smaller, by 4.6 KB in all), while each over 512
// was a tenth to two fifths smaller. A small one of full colour is tried:
// the palette alone takes much of it.
//
// Each is made once: kept in the installer's cache by its path, size, time
// and level, so a second card takes them from there; and one that came out
// no smaller is remembered so (its `.same` beside where the copy would be),
// so it is not tried again.

use std::path::{Path, PathBuf};

use sha2::{Digest, Sha256};

/// The longest edge ZyperOS draws a cover at (src/artshrink.c, ART_MAX_PX)
pub const COVER_EDGE: u32 = 512;

/// How far box art is made smaller
#[derive(Clone, Copy, Debug, PartialEq, Eq, serde::Deserialize, serde::Serialize)]
#[serde(rename_all = "lowercase")]
pub enum CoverLevel {
    /// Shrunk to the size it is drawn at, every colour kept
    Lossless,
    /// And a palette, pngquant's quality 70-95
    Sharp,
    /// The player's own script's: pngquant's quality 40-60
    Balanced,
    /// pngquant's quality 20-45
    Smallest,
}

impl CoverLevel {
    /// pngquant's --quality min-max, None to keep every colour
    fn quality(self) -> Option<(u8, u8)> {
        match self {
            CoverLevel::Lossless => None,
            CoverLevel::Sharp => Some((70, 95)),
            CoverLevel::Balanced => Some((40, 60)),
            CoverLevel::Smallest => Some((20, 45)),
        }
    }
    fn name(self) -> &'static str {
        match self {
            CoverLevel::Lossless => "lossless",
            CoverLevel::Sharp => "sharp",
            CoverLevel::Balanced => "balanced",
            CoverLevel::Smallest => "smallest",
        }
    }
}

/// The name a made copy is kept under in `cache`: from the file's path, size
/// and time, and how it is made
fn kept(cache: &Path, src: &Path, how: &str, ext: &str) -> Result<PathBuf, String> {
    let m = std::fs::metadata(src).map_err(|e| format!("Reading {}: {e}", src.display()))?;
    let when = m.modified().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map(|d| d.as_nanos()).unwrap_or(0);
    let mut h = Sha256::new();
    h.update(src.to_string_lossy().as_bytes());
    h.update(m.len().to_le_bytes());
    h.update(when.to_le_bytes());
    h.update(how.as_bytes());
    let hex: String = h.finalize().iter().take(16).map(|b| format!("{b:02x}")).collect();
    Ok(cache.join("media").join(format!("{hex}.{ext}")))
}

/// Where a made copy that came out no smaller is remembered: an empty file
/// beside where the copy would have been kept
fn same(to: &Path) -> PathBuf {
    to.with_extension("same")
}

/// That `to`'s copy came out no smaller, remembered
fn remember_same(to: &Path) -> Result<(), String> {
    keep(&same(to), &[])
}

/// A file's size
fn len(path: &Path) -> Result<u64, String> {
    std::fs::metadata(path).map(|m| m.len()).map_err(|e| format!("Reading {}: {e}", path.display()))
}

/// Writes `bytes` to `to` through a part file, so a stop half way leaves no
/// half a copy in the cache
fn keep(to: &Path, bytes: &[u8]) -> Result<(), String> {
    let dir = to.parent().ok_or("no folder")?;
    std::fs::create_dir_all(dir).map_err(|e| format!("Making {}: {e}", dir.display()))?;
    let part = to.with_extension("part");
    std::fs::write(&part, bytes).map_err(|e| format!("Writing {}: {e}", part.display()))?;
    std::fs::rename(&part, to).map_err(|e| format!("Writing {}: {e}", to.display()))
}

/// Whether `p` is a JPEG by its name: a cover that goes on the card as a PNG
pub fn is_jpeg(p: &Path) -> bool {
    p.extension().map(|e| e.to_string_lossy().to_lowercase()).is_some_and(|e| e == "jpg" || e == "jpeg")
}

/// Box art `src` made smaller at `level`, kept in `cache`: the file to send
/// (`src` itself where no copy is smaller). A JPEG always a PNG
pub fn cover(src: &Path, level: CoverLevel, cache: &Path) -> Result<PathBuf, String> {
    let jpeg = is_jpeg(src);
    if !jpeg && !src.extension().is_some_and(|e| e.eq_ignore_ascii_case("png")) {
        return Ok(src.to_path_buf());
    }
    // Drawn at its own size and of 256 colours already: as it is (its
    // header only, read)
    if !jpeg && done_already(src)? {
        return Ok(src.to_path_buf());
    }
    let to = kept(cache, src, &format!("cover-{}", level.name()), "png")?;
    if to.is_file() {
        return Ok(to);
    }
    if !jpeg && same(&to).is_file() {
        return Ok(src.to_path_buf());
    }
    let made = cover_bytes(src, level)?;
    if !jpeg && made.len() as u64 >= len(src)? {
        remember_same(&to)?;
        return Ok(src.to_path_buf());
    }
    keep(&to, &made)?;
    Ok(to)
}

/// Whether PNG `src` is drawn at its own size (COVER_EDGE or less on its
/// longest edge) and of a palette already, by its header (IHDR: its width,
/// height and colour type, 3 for a palette's)
fn done_already(src: &Path) -> Result<bool, String> {
    use std::io::Read;
    let mut head = [0u8; 26];
    std::fs::File::open(src)
        .and_then(|mut f| f.read_exact(&mut head))
        .map_err(|e| format!("Reading {}: {e}", src.display()))?;
    if head[..8] != *b"\x89PNG\r\n\x1a\n" || head[12..16] != *b"IHDR" {
        return Err(format!("{} isn't a PNG this can read", src.display()));
    }
    let w = u32::from_be_bytes(head[16..20].try_into().unwrap());
    let h = u32::from_be_bytes(head[20..24].try_into().unwrap());
    Ok(w.max(h) <= COVER_EDGE && head[25] == 3)
}

/// The size a picture of `w` by `h` is drawn at, at most: its longest edge
/// COVER_EDGE, never larger than it is
fn drawn(w: u32, h: u32) -> (u32, u32) {
    let long = w.max(h);
    if long <= COVER_EDGE {
        return (w, h);
    }
    let k = COVER_EDGE as f64 / long as f64;
    (((w as f64 * k).round() as u32).max(1), ((h as f64 * k).round() as u32).max(1))
}

fn cover_bytes(src: &Path, level: CoverLevel) -> Result<Vec<u8>, String> {
    let bytes = std::fs::read(src).map_err(|e| format!("Reading {}: {e}", src.display()))?;
    let img = image::load_from_memory(&bytes).map_err(|e| format!("{} isn't a picture this can read: {e}", src.display()))?;
    let rgba = img.to_rgba8();
    let (w, h) = drawn(rgba.width(), rgba.height());
    let rgba = if (w, h) == rgba.dimensions() { rgba } else { image::imageops::thumbnail(&rgba, w, h) };
    let mut out = Vec::new();
    if let Some((min, max)) = level.quality() {
        if let Some(png) = paletted(&rgba, min, max)? {
            return Ok(png);
        }
    }
    let enc = image::codecs::png::PngEncoder::new_with_quality(&mut out, image::codecs::png::CompressionType::Best, image::codecs::png::FilterType::Adaptive);
    image::ImageEncoder::write_image(enc, rgba.as_raw(), w, h, image::ExtendedColorType::Rgba8)
        .map_err(|e| format!("Writing {}: {e}", src.display()))?;
    Ok(out)
}

/// A picture as a PNG of 256 colours or fewer, by imagequant at quality
/// min-max; None where it can't be made that good (pngquant's exit 99)
fn paletted(rgba: &image::RgbaImage, min: u8, max: u8) -> Result<Option<Vec<u8>>, String> {
    let (w, h) = rgba.dimensions();
    let px: Vec<imagequant::RGBA> = rgba.pixels().map(|p| imagequant::RGBA::new(p[0], p[1], p[2], p[3])).collect();
    let mut liq = imagequant::new();
    liq.set_quality(min, max).map_err(|e| e.to_string())?;
    let mut img = liq.new_image(&px[..], w as usize, h as usize, 0.0).map_err(|e| e.to_string())?;
    let mut res = match liq.quantize(&mut img) {
        Ok(r) => r,
        Err(imagequant::Error::QualityTooLow) => return Ok(None),
        Err(e) => return Err(e.to_string()),
    };
    res.set_dithering_level(1.0).map_err(|e| e.to_string())?;
    let (palette, indices) = res.remapped(&mut img).map_err(|e| e.to_string())?;
    let mut out = Vec::new();
    {
        let mut enc = png::Encoder::new(&mut out, w, h);
        enc.set_color(png::ColorType::Indexed);
        enc.set_depth(png::BitDepth::Eight);
        enc.set_compression(png::Compression::High);
        enc.set_palette(palette.iter().flat_map(|c| [c.r, c.g, c.b]).collect::<Vec<u8>>());
        let alpha: Vec<u8> = palette.iter().map(|c| c.a).collect();
        let keep = alpha.iter().rposition(|a| *a != 255).map(|i| i + 1).unwrap_or(0);
        if keep > 0 {
            enc.set_trns(alpha[..keep].to_vec());
        }
        let mut wr = enc.write_header().map_err(|e| e.to_string())?;
        wr.write_image_data(&indices).map_err(|e| e.to_string())?;
    }
    Ok(Some(out))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn dir(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("zyperos-shrink-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    /// A picture of flat areas, hard edges and a soft sky, as a cover has
    fn picture(w: u32, h: u32) -> image::RgbaImage {
        const INKS: [[u8; 3]; 6] = [[230, 40, 50], [20, 60, 190], [250, 210, 30], [255, 255, 255], [10, 10, 10], [40, 170, 80]];
        image::RgbaImage::from_fn(w, h, |x, y| {
            if y < h / 4 {
                return image::Rgba([90, 150, (200 + y * 55 / (h / 4)) as u8, 255]);
            }
            let c = INKS[((x / 61) + (y / 43) * 3) as usize % INKS.len()];
            image::Rgba([c[0], c[1], c[2], 255])
        })
    }

    #[test]
    fn a_cover_is_drawn_at_most_512_on_its_longest_edge() {
        assert_eq!(drawn(512, 731), (359, 512));
        assert_eq!(drawn(1000, 700), (512, 358));
        assert_eq!(drawn(300, 400), (300, 400), "never made larger");
    }

    #[test]
    fn a_png_cover_is_shrunk_paletted_and_kept() {
        let d = dir("png");
        let src = d.join("Sonic.png");
        picture(1000, 1400).save(&src).unwrap();
        let cache = d.join("cache");
        let made = cover(&src, CoverLevel::Balanced, &cache).unwrap();
        assert!(made.starts_with(&cache));
        let back = image::open(&made).unwrap();
        assert_eq!((back.width(), back.height()), (366, 512));
        assert!(std::fs::metadata(&made).unwrap().len() < std::fs::metadata(&src).unwrap().len());
        let dec = png::Decoder::new(std::io::BufReader::new(std::fs::File::open(&made).unwrap()));
        assert_eq!(dec.read_info().unwrap().info().color_type, png::ColorType::Indexed);
        // kept: the same file the second time
        assert_eq!(cover(&src, CoverLevel::Balanced, &cache).unwrap(), made);
        // Lossless: every colour kept, still the drawn size
        let full = cover(&src, CoverLevel::Lossless, &cache).unwrap();
        let dec = png::Decoder::new(std::io::BufReader::new(std::fs::File::open(&full).unwrap()));
        assert_eq!(dec.read_info().unwrap().info().color_type, png::ColorType::Rgba);
        std::fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_small_cover_of_256_colours_goes_as_it_is_untried_and_one_of_full_colour_is_paletted() {
        let d = dir("own");
        // a palette's already, from a cover made smaller before
        let full = d.join("Full.png");
        picture(400, 512).save(&full).unwrap();
        let once = cover(&full, CoverLevel::Balanced, &d.join("cache")).unwrap();
        assert_ne!(once, full, "full colour at its own size: paletted");
        assert!(std::fs::metadata(&once).unwrap().len() < std::fs::metadata(&full).unwrap().len());
        let src = d.join("Contra.png");
        std::fs::copy(&once, &src).unwrap();
        let cache = d.join("cache2");
        assert_eq!(cover(&src, CoverLevel::Smallest, &cache).unwrap(), src);
        assert!(!cache.exists(), "nothing made for it");
        std::fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_cover_no_smaller_is_remembered_and_not_tried_again() {
        let d = dir("same");
        // 600 by 600 of 256 colours, every pixel any of them: shrunk,
        // Lossless keeps every colour the averaging makes, far more bytes
        let src = d.join("Noise.png");
        let mut seed = 7u32;
        let mut next = || {
            seed = seed.wrapping_mul(1_103_515_245).wrapping_add(12_345);
            (seed >> 16) as u8
        };
        let palette: Vec<u8> = (0..256 * 3).map(|_| next()).collect();
        let pixels: Vec<u8> = (0..600 * 600).map(|_| next()).collect();
        let mut enc = png::Encoder::new(std::io::BufWriter::new(std::fs::File::create(&src).unwrap()), 600, 600);
        enc.set_color(png::ColorType::Indexed);
        enc.set_palette(palette);
        enc.write_header().unwrap().write_image_data(&pixels).unwrap();
        let cache = d.join("cache");
        assert_eq!(cover(&src, CoverLevel::Lossless, &cache).unwrap(), src);
        let to = kept(&cache, &src, "cover-lossless", "png").unwrap();
        assert!(same(&to).is_file(), "remembered");
        assert!(!to.exists());
        // remembered: not made again (a copy kept there would be taken)
        std::fs::remove_file(same(&to)).unwrap();
        keep(&same(&to), &[]).unwrap();
        let before = std::fs::metadata(same(&to)).unwrap().modified().unwrap();
        assert_eq!(cover(&src, CoverLevel::Lossless, &cache).unwrap(), src);
        assert_eq!(std::fs::metadata(same(&to)).unwrap().modified().unwrap(), before);
        std::fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_jpeg_is_always_made_a_png_and_one_no_smaller_goes_as_it_is() {
        let d = dir("jpg");
        let src = d.join("Columns.jpg");
        image::DynamicImage::ImageRgba8(picture(900, 1200)).to_rgb8().save(&src).unwrap();
        let made = cover(&src, CoverLevel::Smallest, &d.join("cache")).unwrap();
        assert_eq!(made.extension().unwrap(), "png");
        assert_eq!(image::open(&made).unwrap().height(), 512);
        // small already, and a PNG no smaller than it: a PNG all the same
        let small = d.join("Tiny.jpg");
        let rgb = image::DynamicImage::ImageRgba8(picture(200, 280)).to_rgb8();
        let mut out = Vec::new();
        image::codecs::jpeg::JpegEncoder::new_with_quality(&mut out, 10).encode_image(&rgb).unwrap();
        std::fs::write(&small, out).unwrap();
        let png_of = cover(&small, CoverLevel::Lossless, &d.join("cache")).unwrap();
        assert_ne!(png_of, small);
        assert_eq!(image::ImageFormat::from_path(&png_of).unwrap(), image::ImageFormat::Png);
        assert_eq!(image::open(&png_of).unwrap().height(), 280);
        // one made already: no copy of it is smaller, so it goes as it is
        let png = d.join("Sonic.png");
        picture(900, 1200).save(&png).unwrap();
        let once = cover(&png, CoverLevel::Lossless, &d.join("cache")).unwrap();
        let again = d.join("Again.png");
        std::fs::copy(&once, &again).unwrap();
        assert_eq!(cover(&again, CoverLevel::Lossless, &d.join("cache2")).unwrap(), again);
        std::fs::remove_dir_all(d).unwrap();
    }
}

// ---- Video snaps ------------------------------------------------------------
//
// ZyperOS draws a snap at its own shape, its pixel aspect counted, in a
// texture of up to 640x480 (src/gamegrid.c's snap(), src/snapview.c's
// snapv_texture): so a snap is made to fit inside the level's box at the
// shape it is shown at, never stretched, padded or made larger; at 30 frames
// a second at most (a 60 fps snap's every other frame), H.264 with AAC
// sound, its index at the front so it starts at once. By the system's own
// encoder: the Mac's AVFoundation; elsewhere ffmpeg, where it is installed.

/// How far videos are made smaller: the box each fits inside, its video's
/// bits a second (AVFoundation's) or ffmpeg's -crf, and its sound's
#[derive(Clone, Copy, Debug, PartialEq, Eq, serde::Deserialize, serde::Serialize)]
#[serde(rename_all = "lowercase")]
pub enum VideoLevel {
    Light,
    Balanced,
    Small,
    Smallest,
}

impl VideoLevel {
    /// (box width, box height, video kbit/s, ffmpeg crf, sound kbit/s)
    pub fn how(self) -> (u32, u32, u32, u32, u32) {
        match self {
            VideoLevel::Light => (640, 480, 1500, 23, 128),
            VideoLevel::Balanced => (640, 480, 900, 26, 96),
            VideoLevel::Small => (480, 360, 500, 28, 96),
            // The player's own script's: 320x240, crf 28, 96k
            VideoLevel::Smallest => (320, 240, 300, 28, 96),
        }
    }
    fn name(self) -> &'static str {
        match self {
            VideoLevel::Light => "light",
            VideoLevel::Balanced => "balanced",
            VideoLevel::Small => "small",
            VideoLevel::Smallest => "smallest",
        }
    }
}

/// A picture of `w` by `h` (as shown) fitted inside `bw` by `bh`: never made
/// larger, each side even, as H.264 takes (ffmpeg's filter does the same
/// off the Mac)
#[cfg_attr(not(target_os = "macos"), allow(dead_code))]
pub fn fit(w: f64, h: f64, bw: u32, bh: u32) -> (u32, u32) {
    let k = (bw as f64 / w).min(bh as f64 / h).min(1.0);
    let even = |v: f64| ((v * k / 2.0).round() as u32 * 2).max(2);
    (even(w), even(h))
}

/// The encoder this computer has for videos: "AVFoundation" on a Mac, the
/// path of ffmpeg elsewhere where it is installed, None where neither is
pub fn video_encoder() -> Option<String> {
    if cfg!(target_os = "macos") {
        return Some("AVFoundation".into());
    }
    ffmpeg().map(|p| p.display().to_string())
}

/// A video this computer can make smaller: AVFoundation opens it on a Mac,
/// ffmpeg anything elsewhere, where it is installed
pub fn film_reads(src: &Path) -> bool {
    #[cfg(target_os = "macos")]
    return mac::reads(src);
    #[cfg(not(target_os = "macos"))]
    ffmpeg().is_some()
}

/// ffmpeg on the PATH
fn ffmpeg() -> Option<PathBuf> {
    let name = if cfg!(windows) { "ffmpeg.exe" } else { "ffmpeg" };
    std::env::split_paths(&std::env::var_os("PATH")?).map(|d| d.join(name)).find(|p| p.is_file())
}

/// (box width, box height, video kbit/s, ffmpeg crf, sound kbit/s), as
/// VideoLevel::how gives them
pub type How = (u32, u32, u32, u32, u32);

/// Video `src` made smaller at `level`, kept in `cache`: the file to send
/// (`src` itself where the copy is no smaller)
pub fn video(src: &Path, level: VideoLevel, cache: &Path) -> Result<PathBuf, String> {
    made(src, level.how(), &format!("video-{}", level.name()), cache)
}

/// A film or an episode for the Videos part, made to fit inside `bw` by
/// `bh` (720p, 480p, or the handheld's screen): its picture's bits a second
/// by its area, 900 kbit/s at 640x480 as the snaps' Balanced has it, from
/// 700 to 2,500 (720p); its sound at 128 kbit/s, as Light's
pub fn film(src: &Path, bw: u32, bh: u32, cache: &Path) -> Result<PathBuf, String> {
    let vbr = ((900.0 * (bw * bh) as f64 / (640.0 * 480.0)) as u32).clamp(700, 2500);
    made(src, (bw, bh, vbr, 23, 128), &format!("film-{bw}x{bh}"), cache)
}

fn made(src: &Path, how: How, tag: &str, cache: &Path) -> Result<PathBuf, String> {
    let to = kept(cache, src, tag, "mp4")?;
    if to.is_file() {
        return Ok(to);
    }
    if same(&to).is_file() {
        return Ok(src.to_path_buf());
    }
    // The Mac's encoder makes the bits a second it is asked for (how's video and sound), so the size a video would
    // come out at is known before it is made: one the original is no bigger than goes as it is, never encoded (the
    // user, 2026-12-21: box-art videos of about 150 kbit/s each took 60 to 100 s to make at a level of 396 or more,
    // then went as they were). ffmpeg elsewhere makes a quality asked (crf), a size known only once it is made
    #[cfg(target_os = "macos")]
    if let Some(secs) = mac::seconds(src) {
        let (_, _, vbr, _, abr) = how;
        if ((vbr + abr) as f64 * 1000.0 / 8.0 * secs) as u64 >= len(src)? {
            let dir = to.parent().ok_or("no folder")?;
            std::fs::create_dir_all(dir).map_err(|e| format!("Making {}: {e}", dir.display()))?;
            remember_same(&to)?;
            return Ok(src.to_path_buf());
        }
    }
    let dir = to.parent().ok_or("no folder")?;
    std::fs::create_dir_all(dir).map_err(|e| format!("Making {}: {e}", dir.display()))?;
    let part = to.with_extension("part.mp4");
    let _ = std::fs::remove_file(&part);
    let made = encode(src, &part, how);
    if let Err(e) = made {
        let _ = std::fs::remove_file(&part);
        return Err(e);
    }
    if len(&part)? >= len(src)? {
        std::fs::remove_file(&part).map_err(|e| format!("Removing {}: {e}", part.display()))?;
        remember_same(&to)?;
        return Ok(src.to_path_buf());
    }
    std::fs::rename(&part, &to).map_err(|e| format!("Writing {}: {e}", to.display()))?;
    Ok(to)
}

#[cfg(not(target_os = "macos"))]
fn encode(src: &Path, out: &Path, how: How) -> Result<(), String> {
    let ff = ffmpeg().ok_or("ffmpeg is needed to make videos smaller, and it isn't installed")?;
    let (bw, bh, _, crf, abr) = how;
    // the shape it is shown at (its width times its pixel aspect), fitted
    // inside the box, never larger, each side even (both sides from the
    // shown shape: force_original_aspect_ratio fits by the stored one, and
    // made a 720x480 snap of 8:9 pixels 640x426)
    let k = format!("min(1,min({bw}/(iw*sar),{bh}/ih))");
    let scale = format!("scale=w='max(2,trunc(iw*sar*{k}/2)*2)':h='max(2,trunc(ih*{k}/2)*2)',setsar=1,fps='min(30,source_fps)'");
    let o = std::process::Command::new(ff)
        .args(["-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i"])
        .arg(src)
        .args(["-map", "0:v:0", "-map", "0:a:0?", "-vf", &scale, "-c:v", "libx264", "-preset", "medium", "-crf", &crf.to_string(),
               "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", &format!("{abr}k"), "-ac", "2", "-movflags", "+faststart", "-f", "mp4"])
        .arg(out)
        .output()
        .map_err(|e| format!("Running ffmpeg: {e}"))?;
    if !o.status.success() {
        let err = String::from_utf8_lossy(&o.stderr);
        return Err(format!("ffmpeg couldn't make it smaller: {}", err.lines().last().unwrap_or("")));
    }
    Ok(())
}

#[cfg(target_os = "macos")]
fn encode(src: &Path, out: &Path, how: How) -> Result<(), String> {
    mac::encode(src, out, how)
}

#[cfg(target_os = "macos")]
mod mac {
    //! The Mac's own H.264 and AAC encoders, through AVFoundation: an
    //! AVAssetReader decodes the snap, an AVAssetWriter encodes it at the
    //! size and bits a second asked, as Apple's sample "Reading and Writing
    //! Assets" does, each input fed on its own queue when it asks
    use super::*;
    use std::cell::Cell;
    use std::sync::mpsc;

    use block2::RcBlock;
    use dispatch2::DispatchQueue;
    use objc2::rc::Retained;
    use objc2::runtime::AnyObject;
    use objc2_av_foundation::*;
    use objc2_core_media::{CMFormatDescription, CMTime, CMVideoFormatDescriptionGetPresentationDimensions};
    use objc2_foundation::{NSDictionary, NSNumber, NSString, NSURL};

    /// kAudioFormatLinearPCM and kAudioFormatMPEG4AAC (CoreAudioTypes.h)
    const LPCM: u32 = u32::from_be_bytes(*b"lpcm");
    const AAC: u32 = u32::from_be_bytes(*b"aac ");

    fn key(k: Option<&'static NSString>, name: &str) -> Result<&'static NSString, String> {
        k.ok_or_else(|| format!("AVFoundation has no {name}"))
    }

    fn dict(pairs: &[(&NSString, Retained<AnyObject>)]) -> Retained<NSDictionary<NSString, AnyObject>> {
        let keys: Vec<&NSString> = pairs.iter().map(|p| p.0).collect();
        let vals: Vec<&AnyObject> = pairs.iter().map(|p| &*p.1).collect();
        NSDictionary::from_slices(&keys, &vals)
    }

    fn num(n: f64) -> Retained<AnyObject> {
        Retained::into_super(Retained::into_super(NSNumber::new_f64(n))).into()
    }
    fn int(n: i64) -> Retained<AnyObject> {
        Retained::into_super(Retained::into_super(NSNumber::new_i64(n))).into()
    }
    fn obj<T: objc2::Message>(o: &T) -> Retained<AnyObject> {
        // SAFETY: every Objective-C object is an AnyObject
        unsafe { Retained::cast_unchecked(o.retain()) }
    }

    /// AVFoundation finds a picture in it (not in an MKV, an AVI or a
    /// WebM, which it doesn't open)
    pub fn reads(src: &Path) -> bool {
        unsafe {
            let url = NSURL::fileURLWithPath(&NSString::from_str(&src.to_string_lossy()));
            let asset = AVURLAsset::URLAssetWithURL_options(&url, None);
            let Ok(video) = key(AVMediaTypeVideo, "video") else { return false };
            #[allow(deprecated)]
            let found = asset.tracksWithMediaType(video).firstObject().is_some();
            found
        }
    }

    /// How long it plays, in seconds, from its file's header: None where
    /// AVFoundation can't open it or gives no length
    pub fn seconds(src: &Path) -> Option<f64> {
        unsafe {
            let url = NSURL::fileURLWithPath(&NSString::from_str(&src.to_string_lossy()));
            let asset = AVURLAsset::URLAssetWithURL_options(&url, None);
            #[allow(deprecated)]
            let s = asset.duration().seconds();
            (s.is_finite() && s > 0.0).then_some(s)
        }
    }
    pub fn encode(src: &Path, out: &Path, how: How) -> Result<(), String> {
        let (bw, bh, vbr, _, abr) = how;
        let bad = |what: &str, e: Option<Retained<objc2_foundation::NSError>>| {
            format!("{what}: {}", e.map(|e| e.localizedDescription().to_string()).unwrap_or_else(|| "no reason given".into()))
        };
        unsafe {
            let url = NSURL::fileURLWithPath(&NSString::from_str(&src.to_string_lossy()));
            let asset = AVURLAsset::URLAssetWithURL_options(&url, None);
            #[allow(deprecated)]
            let vtrack = asset.tracksWithMediaType(key(AVMediaTypeVideo, "video")?).firstObject().ok_or("It has no video in it")?;
            #[allow(deprecated)]
            let atrack = asset.tracksWithMediaType(key(AVMediaTypeAudio, "audio")?).firstObject();
            // The shape it is shown at: its pixel aspect counted, turned as
            // it is turned
            let descs = vtrack.formatDescriptions();
            let desc = descs.firstObject().ok_or("Its video has no format")?;
            let desc: &CMFormatDescription = &*(Retained::as_ptr(&desc) as *const CMFormatDescription);
            let shown = CMVideoFormatDescriptionGetPresentationDimensions(desc, true, false);
            let t = vtrack.preferredTransform();
            let turned = t.b.abs() > 0.5;
            let (w, h) = if turned { (shown.height, shown.width) } else { (shown.width, shown.height) };
            let (ow, oh) = fit(w, h, bw, bh);
            let (ew, eh) = if turned { (oh, ow) } else { (ow, oh) };

            let reader = AVAssetReader::assetReaderWithAsset_error(&asset).map_err(|e| bad("Reading it", Some(e)))?;
            let pix: &NSString = &*(objc2_core_video::kCVPixelBufferPixelFormatTypeKey as *const _ as *const NSString);
            let vout = AVAssetReaderTrackOutput::assetReaderTrackOutputWithTrack_outputSettings(
                &vtrack,
                Some(&dict(&[(pix, int(objc2_core_video::kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange as i64))])),
            );
            vout.setAlwaysCopiesSampleData(false);
            reader.addOutput(&vout);
            // AVAudioSettings.h's keys, whose values are their names
            let (fmt, rate, chans, bits) = (NSString::from_str("AVFormatIDKey"), NSString::from_str("AVSampleRateKey"),
                NSString::from_str("AVNumberOfChannelsKey"), NSString::from_str("AVEncoderBitRateKey"));
            let aout = atrack.as_ref().map(|a| {
                let o = AVAssetReaderTrackOutput::assetReaderTrackOutputWithTrack_outputSettings(
                    a,
                    Some(&dict(&[(&fmt, int(LPCM as i64)), (&rate, num(44100.0)), (&chans, int(2))])),
                );
                o.setAlwaysCopiesSampleData(false);
                reader.addOutput(&o);
                o
            });

            let outurl = NSURL::fileURLWithPath(&NSString::from_str(&out.to_string_lossy()));
            let writer = AVAssetWriter::assetWriterWithURL_fileType_error(&outurl, key(AVFileTypeMPEG4, "MPEG-4")?)
                .map_err(|e| bad("Writing it", Some(e)))?;
            writer.setShouldOptimizeForNetworkUse(true);
            let props = dict(&[
                (key(AVVideoAverageBitRateKey, "bit rate")?, int(vbr as i64 * 1000)),
                (key(AVVideoMaxKeyFrameIntervalKey, "key frames")?, int(60)),
                (key(AVVideoExpectedSourceFrameRateKey, "frame rate")?, int(30)),
                (key(AVVideoProfileLevelKey, "profile")?, obj(key(AVVideoProfileLevelH264HighAutoLevel, "High profile")?)),
            ]);
            let vin = AVAssetWriterInput::assetWriterInputWithMediaType_outputSettings(
                key(AVMediaTypeVideo, "video")?,
                Some(&dict(&[
                    (key(AVVideoCodecKey, "codec")?, obj(key(AVVideoCodecTypeH264, "H.264")?)),
                    (key(AVVideoWidthKey, "width")?, int(ew as i64)),
                    (key(AVVideoHeightKey, "height")?, int(eh as i64)),
                    // the size asked is the shape it is shown at already
                    (key(AVVideoScalingModeKey, "scaling")?, obj(key(AVVideoScalingModeResize, "resize")?)),
                    (key(AVVideoCompressionPropertiesKey, "compression")?, obj(&*props)),
                ])),
            );
            vin.setExpectsMediaDataInRealTime(false);
            vin.setTransform(t);
            writer.addInput(&vin);
            let ain = aout.as_ref().map(|_| {
                let i = AVAssetWriterInput::assetWriterInputWithMediaType_outputSettings(
                    AVMediaTypeAudio.expect("audio"),
                    Some(&dict(&[(&fmt, int(AAC as i64)), (&rate, num(44100.0)), (&chans, int(2)), (&bits, int(abr as i64 * 1000))])),
                );
                i.setExpectsMediaDataInRealTime(false);
                writer.addInput(&i);
                i
            });

            if !writer.startWriting() {
                return Err(bad("Writing it", writer.error()));
            }
            if !reader.startReading() {
                writer.cancelWriting();
                return Err(bad("Reading it", reader.error()));
            }
            writer.startSessionAtSourceTime(CMTime::with_seconds(0.0, 600));

            // Each input fed on its own queue as it asks, until its output
            // has no more; the video's frames at most 30 a second
            let (tx, rx) = mpsc::channel::<bool>();
            let feed = |input: Retained<AVAssetWriterInput>, output: Retained<AVAssetReaderTrackOutput>, frames: bool, name: &str| {
                let queue = DispatchQueue::new(name, None);
                let tx = tx.clone();
                let done = Cell::new(false);
                let last = Cell::new(f64::NEG_INFINITY);
                let i2 = input.clone();
                let block = RcBlock::new(move || {
                    while !done.get() && i2.isReadyForMoreMediaData() {
                        match output.copyNextSampleBuffer() {
                            Some(buf) => {
                                if frames {
                                    let at = buf.presentation_time_stamp().seconds();
                                    // a frame closer than a 30th of a second
                                    // (less a quarter of a 60th, for jitter)
                                    // after the last kept is left out
                                    if at - last.get() < 1.0 / 30.0 - 0.25 / 60.0 {
                                        continue;
                                    }
                                    last.set(at);
                                }
                                if !i2.appendSampleBuffer(&buf) {
                                    done.set(true);
                                    i2.markAsFinished();
                                    let _ = tx.send(false);
                                }
                            }
                            None => {
                                done.set(true);
                                i2.markAsFinished();
                                let _ = tx.send(true);
                            }
                        }
                    }
                });
                input.requestMediaDataWhenReadyOnQueue_usingBlock(&queue, &block);
            };
            let mut inputs = 1;
            feed(vin.clone(), vout.clone(), true, "zyperos.shrink.video");
            if let (Some(ain), Some(aout)) = (ain, aout) {
                feed(ain, aout, false, "zyperos.shrink.audio");
                inputs += 1;
            }
            let mut ok = true;
            for _ in 0..inputs {
                ok &= rx.recv().unwrap_or(false);
            }
            if !ok || reader.status() == AVAssetReaderStatus::Failed {
                let why = if reader.status() == AVAssetReaderStatus::Failed { bad("Reading it", reader.error()) } else { bad("Writing it", writer.error()) };
                reader.cancelReading();
                writer.cancelWriting();
                return Err(why);
            }
            let (ftx, frx) = mpsc::channel::<()>();
            let fin = RcBlock::new(move || {
                let _ = ftx.send(());
            });
            writer.finishWritingWithCompletionHandler(&fin);
            let _ = frx.recv();
            if writer.status() != AVAssetWriterStatus::Completed {
                return Err(bad("Writing it", writer.error()));
            }
            Ok(())
        }
    }
}

#[cfg(test)]
mod video_tests {
    use super::*;

    #[test]
    fn a_video_fits_its_box_at_its_own_shape() {
        assert_eq!(fit(640.0, 480.0, 640, 480), (640, 480));
        assert_eq!(fit(480.0, 640.0, 640, 480), (360, 480), "3:4 stands upright in it");
        assert_eq!(fit(720.0, 480.0, 640, 480), (640, 426), "3:2 as wide and shorter");
        assert_eq!(fit(640.0, 480.0, 320, 240), (320, 240));
        assert_eq!(fit(256.0, 224.0, 640, 480), (256, 224), "never made larger");
    }

    /// A film in the folder ZYPEROS_TEST_VIDEOS names (film.mp4, 1280x720,
    /// and film.mkv, the same in an MKV) made to fit a 640x480 screen, its
    /// length kept; the MKV readable here only where ffmpeg makes it, and
    /// each one's bitrate read for the page's estimate (audio.rs's scan)
    #[test]
    #[ignore]
    fn a_film_is_made_to_fit_the_screen() {
        let dir = PathBuf::from(std::env::var("ZYPEROS_TEST_VIDEOS").expect("ZYPEROS_TEST_VIDEOS"));
        let cache = dir.join("cache-film");
        let _ = std::fs::remove_dir_all(&cache);
        let src = dir.join("film.mp4");
        assert!(film_reads(&src));
        assert_eq!(film_reads(&dir.join("film.mkv")), !cfg!(target_os = "macos"), "AVFoundation opens no MKV");
        let made = film(&src, 640, 480, &cache).unwrap();
        assert_ne!(made, src);
        let (a, b) = (std::fs::metadata(&src).unwrap().len(), std::fs::metadata(&made).unwrap().len());
        assert!(b < a / 3, "{a} -> {b}");
        let line = std::process::Command::new("ffprobe")
            .args(["-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height:format=duration", "-of", "csv=p=0"])
            .arg(&made).output().unwrap();
        let text = String::from_utf8_lossy(&line.stdout);
        assert!(text.starts_with("640,360"), "{text}");
        let secs: f64 = text.lines().last().unwrap().trim().parse().unwrap();
        assert!((secs - 8.0).abs() < 0.2, "{secs}");
        let items = crate::audio::scan(crate::audio::Kind::Videos, &[dir.join("film.mp4").display().to_string(), dir.join("film.mkv").display().to_string()], None);
        for it in &items {
            let t = &it.tracks[0];
            // 8 MB over 8 seconds: about 8,000 kbit/s
            assert!(t.kbps.is_some_and(|k| (7500..8500).contains(&k)), "{}: {:?}", t.rel, t.kbps);
        }
        assert_eq!(items.len(), 2);
        let _ = std::fs::remove_dir_all(&cache);
    }

    /// Snaps in the folder ZYPEROS_TEST_VIDEOS names (wide.mp4, 640x480 at
    /// 60 fps; upright.mp4, 480x640; sar.mp4, 720x480 at 8:9) made smaller by
    /// this computer's encoder, each to its shape, at most 30 fps, smaller
    #[test]
    #[ignore]
    fn videos_are_made_smaller_by_the_systems_encoder() {
        let dir = PathBuf::from(std::env::var("ZYPEROS_TEST_VIDEOS").expect("ZYPEROS_TEST_VIDEOS"));
        let cache = dir.join("cache");
        let _ = std::fs::remove_dir_all(&cache);
        for (name, level, want) in [("wide.mp4", VideoLevel::Balanced, (640, 480)), ("upright.mp4", VideoLevel::Balanced, (360, 480)),
                                    ("sar.mp4", VideoLevel::Balanced, (640, 480)), ("wide.mp4", VideoLevel::Smallest, (320, 240))] {
            let src = dir.join(name);
            let t = std::time::Instant::now();
            let made = video(&src, level, &cache).unwrap();
            assert_ne!(made, src, "{name} made smaller");
            let probe = std::process::Command::new("ffprobe")
                .args(["-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height,avg_frame_rate,sample_aspect_ratio,profile", "-of", "csv=p=0"])
                .arg(&made).output().unwrap();
            let line = String::from_utf8_lossy(&probe.stdout).trim().to_string();
            let a = std::fs::metadata(&src).unwrap().len();
            let b = std::fs::metadata(&made).unwrap().len();
            log_line!("{name} {level:?}: {line}, {a} -> {b} bytes in {:?}", t.elapsed());
            let f: Vec<&str> = line.split(',').collect();
            assert_eq!((f[1].parse::<u32>().unwrap(), f[2].parse::<u32>().unwrap()), want, "{name}");
            let fps: Vec<f64> = f[4].split('/').map(|x| x.parse().unwrap()).collect();
            assert!(fps[0] / fps[1] <= 30.5, "{name}: {}", f[4]);
        }
    }

    /// A video already at fewer bits a second than any level makes
    /// (ZYPEROS_TEST_LOW_VIDEO: a box-art video of about 150 kbit/s, as
    /// a list's 640x480 snaps are) goes as it is, unencoded: in well under
    /// a second, where encoding it took 9 to 24 s for nothing
    #[test]
    #[ignore]
    #[cfg(target_os = "macos")]
    fn a_video_no_level_can_make_smaller_is_sent_unencoded() {
        let src = PathBuf::from(std::env::var("ZYPEROS_TEST_LOW_VIDEO").expect("ZYPEROS_TEST_LOW_VIDEO"));
        for level in [VideoLevel::Light, VideoLevel::Balanced, VideoLevel::Small, VideoLevel::Smallest] {
            let cache = std::env::temp_dir().join(format!("zyperos-low-video-{level:?}"));
            let _ = std::fs::remove_dir_all(&cache);
            let t = std::time::Instant::now();
            assert_eq!(video(&src, level, &cache).unwrap(), src, "{level:?} sends it as it is");
            assert!(t.elapsed() < std::time::Duration::from_secs(1), "{level:?} took {:?}", t.elapsed());
        }
    }
}

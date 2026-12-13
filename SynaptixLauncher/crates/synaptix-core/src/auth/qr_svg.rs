//! Self-contained QR Code SVG generator (Byte mode, EC Level L, Mask 0).
use std::fmt::Write;

use super::qr_rs::{encode_codewords, pick_version, VersionSpec};

const FORMAT_MASK_0_L: u16 = 0x77C4;

struct Grid {
    n: usize,
    dark: Vec<bool>,
    res: Vec<bool>,
}

impl Grid {
    fn new(n: usize) -> Self {
        Self { n, dark: vec![false; n * n], res: vec![false; n * n] }
    }

    fn set(&mut self, r: usize, c: usize, val: bool, reserve: bool) {
        let i = r * self.n + c;
        self.dark[i] = val;
        if reserve {
            self.res[i] = true;
        }
    }

    fn place_finder(&mut self, top: usize, left: usize) {
        for dr in -1isize..=7 {
            for dc in -1isize..=7 {
                let (r, c) = (top as isize + dr, left as isize + dc);
                if r < 0 || c < 0 || r >= self.n as isize || c >= self.n as isize {
                    continue;
                }
                let in_box = (0..=6).contains(&dr) && (0..=6).contains(&dc);
                let border = dr == 0 || dr == 6 || dc == 0 || dc == 6;
                let center = (2..=4).contains(&dr) && (2..=4).contains(&dc);
                self.set(r as usize, c as usize, in_box && (border || center), true);
            }
        }
    }

    fn place_alignment(&mut self, cr: usize, cc: usize) {
        for dr in -2isize..=2 {
            for dc in -2isize..=2 {
                let d = dr.abs().max(dc.abs());
                self.set((cr as isize + dr) as usize, (cc as isize + dc) as usize, d != 1, true);
            }
        }
    }

    fn setup_patterns(&mut self, spec: &VersionSpec) {
        let n = self.n;
        self.place_finder(0, 0);
        self.place_finder(0, n - 7);
        self.place_finder(n - 7, 0);
        for i in 8..(n - 8) {
            self.set(6, i, i.is_multiple_of(2), true);
            self.set(i, 6, i.is_multiple_of(2), true);
        }
        for &r in spec.align {
            for &c in spec.align {
                if (r <= 8 && c <= 8) || (r <= 8 && c >= n - 9) || (r >= n - 9 && c <= 8) {
                    continue;
                }
                self.place_alignment(r, c);
            }
        }
        self.set(4 * usize::from(spec.ver) + 9, 8, true, true);
        for i in 0..9 {
            if i != 6 {
                self.res[8 * n + i] = true;
                self.res[i * n + 8] = true;
            }
        }
        for i in 0..8 {
            self.res[8 * n + (n - 1 - i)] = true;
            self.res[(n - 1 - i) * n + 8] = true;
        }
        if spec.ver >= 7 {
            for i in 0..18 {
                let bit = ((spec.ver_bits >> i) & 1) != 0;
                self.set(n - 11 + (i % 3), i / 3, bit, true);
                self.set(i / 3, n - 11 + (i % 3), bit, true);
            }
        }
    }

    fn place_data_and_mask(&mut self, codewords: &[u8]) {
        let mut bit_idx = 0usize;
        let total_bits = codewords.len() * 8;
        let mut col = self.n as isize - 1;
        let mut upward = true;
        while col > 0 {
            if col == 6 {
                col -= 1;
            }
            for step in 0..self.n {
                let r = if upward { self.n - 1 - step } else { step };
                for dc in [0isize, -1isize] {
                    let c = (col + dc) as usize;
                    let idx = r * self.n + c;
                    if !self.res[idx] {
                        let bit = if bit_idx < total_bits {
                            let b = (codewords[bit_idx / 8] >> (7 - (bit_idx % 8))) & 1;
                            bit_idx += 1;
                            b != 0
                        } else {
                            false
                        };
                        self.dark[idx] = bit ^ (r + c).is_multiple_of(2);
                    }
                }
            }
            col -= 2;
            upward = !upward;
        }
        for i in 0..15 {
            let bit = ((FORMAT_MASK_0_L >> i) & 1) != 0;
            let (r1, c1) = match i {
                0..=5 => (8, i),
                6 => (8, 7),
                7 => (8, 8),
                8 => (7, 8),
                _ => (14 - i, 8),
            };
            let (r2, c2) = if i < 8 { (8, self.n - 1 - i) } else { (self.n - 15 + i, 8) };
            self.set(r1, c1, bit, true);
            self.set(r2, c2, bit, true);
        }
    }
}

pub fn render_svg(text: &str) -> Option<String> {
    let spec = pick_version(text.len())?;
    let codewords = encode_codewords(text.as_bytes(), spec);
    let mut grid = Grid::new(spec.size);
    grid.setup_patterns(spec);
    grid.place_data_and_mask(&codewords);

    let quiet = 2usize;
    let total = spec.size + quiet * 2;
    let mut path = String::with_capacity(spec.size * spec.size * 6);
    for r in 0..spec.size {
        for c in 0..spec.size {
            if grid.dark[r * spec.size + c] {
                let _ = write!(path, "M{},{}h1v1h-1z", c + quiet, r + quiet);
            }
        }
    }
    Some(format!(
        r##"<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {total} {total}" shape-rendering="crispEdges"><rect width="{total}" height="{total}" fill="#fff"/><path fill="#000" d="{path}"/></svg>"##
    ))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn renders_crisp_svg_for_otpauth_uri() {
        let uri = "otpauth://totp/SynaptixRF:tester1?secret=JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP&issuer=SynaptixRF&algorithm=SHA1&digits=6&period=30";
        let svg = render_svg(uri).expect("QR SVG");
        assert!(svg.starts_with("<svg ") && svg.ends_with("</svg>"));
        assert!(svg.contains("M2,2h1v1h-1z"));
    }
}

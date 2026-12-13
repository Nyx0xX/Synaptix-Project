//! Reed-Solomon GF(256) and QR byte-mode codeword encoder (Versions 1..=9, EC Level L).

pub struct VersionSpec {
    pub ver: u8,
    pub size: usize,
    pub blocks: usize,
    pub data_per_block: usize,
    pub ec_per_block: usize,
    pub align: &'static [usize],
    pub ver_bits: u32,
}

pub const SPECS: &[VersionSpec] = &[
    VersionSpec { ver: 1, size: 21, blocks: 1, data_per_block: 19, ec_per_block: 7, align: &[], ver_bits: 0 },
    VersionSpec { ver: 2, size: 25, blocks: 1, data_per_block: 34, ec_per_block: 10, align: &[6, 18], ver_bits: 0 },
    VersionSpec { ver: 3, size: 29, blocks: 1, data_per_block: 55, ec_per_block: 15, align: &[6, 22], ver_bits: 0 },
    VersionSpec { ver: 4, size: 33, blocks: 1, data_per_block: 80, ec_per_block: 20, align: &[6, 26], ver_bits: 0 },
    VersionSpec { ver: 5, size: 37, blocks: 1, data_per_block: 108, ec_per_block: 26, align: &[6, 30], ver_bits: 0 },
    VersionSpec { ver: 6, size: 41, blocks: 2, data_per_block: 68, ec_per_block: 18, align: &[6, 34], ver_bits: 0 },
    VersionSpec { ver: 7, size: 45, blocks: 2, data_per_block: 78, ec_per_block: 20, align: &[6, 22, 38], ver_bits: 0x07C94 },
    VersionSpec { ver: 8, size: 49, blocks: 2, data_per_block: 97, ec_per_block: 24, align: &[6, 24, 42], ver_bits: 0x085BC },
    VersionSpec { ver: 9, size: 53, blocks: 2, data_per_block: 116, ec_per_block: 30, align: &[6, 26, 46], ver_bits: 0x09A99 },
];

pub fn pick_version(payload_len: usize) -> Option<&'static VersionSpec> {
    SPECS.iter().find(|s| payload_len + 2 <= s.blocks * s.data_per_block)
}

fn gf_mul(mut a: u8, mut b: u8) -> u8 {
    let mut r = 0u8;
    for _ in 0..8 {
        if (b & 1) != 0 {
            r ^= a;
        }
        let hi = (a & 0x80) != 0;
        a <<= 1;
        if hi {
            a ^= 0x1D;
        }
        b >>= 1;
    }
    r
}

fn gf_pow(exp: usize) -> u8 {
    let mut x = 1u8;
    for _ in 0..exp {
        x = gf_mul(x, 2);
    }
    x
}

fn rs_generator(degree: usize) -> Vec<u8> {
    let mut poly = vec![1u8];
    for i in 0..degree {
        let root = gf_pow(i);
        let mut next = vec![0u8; poly.len() + 1];
        for (j, &c) in poly.iter().enumerate() {
            next[j] ^= c;
            next[j + 1] ^= gf_mul(c, root);
        }
        poly = next;
    }
    poly
}

fn rs_remainder(data: &[u8], degree: usize) -> Vec<u8> {
    let gen = rs_generator(degree);
    let mut rem = vec![0u8; degree];
    for &b in data {
        let factor = b ^ rem[0];
        rem.rotate_left(1);
        rem[degree - 1] = 0;
        for (r, &g) in rem.iter_mut().zip(gen.iter().skip(1)) {
            *r ^= gf_mul(g, factor);
        }
    }
    rem
}

pub fn encode_codewords(payload: &[u8], spec: &VersionSpec) -> Vec<u8> {
    let total_data = spec.blocks * spec.data_per_block;
    let mut bits: Vec<u8> = Vec::with_capacity(total_data * 8);
    let push_bits = |v: u32, n: usize, dst: &mut Vec<u8>| {
        for i in (0..n).rev() {
            dst.push(((v >> i) & 1) as u8);
        }
    };
    push_bits(0b0100, 4, &mut bits);
    push_bits(payload.len() as u32, 8, &mut bits);
    for &b in payload {
        push_bits(u32::from(b), 8, &mut bits);
    }
    let term = (total_data * 8).saturating_sub(bits.len()).min(4);
    push_bits(0, term, &mut bits);
    while !bits.len().is_multiple_of(8) {
        bits.push(0);
    }
    let mut data = Vec::with_capacity(total_data);
    for chunk in bits.chunks_exact(8) {
        let byte = chunk.iter().fold(0u8, |acc, &b| (acc << 1) | b);
        data.push(byte);
    }
    let pads = [0xECu8, 0x11u8];
    let mut pad_i = 0usize;
    while data.len() < total_data {
        data.push(pads[pad_i % 2]);
        pad_i += 1;
    }

    let ec_blocks: Vec<Vec<u8>> = data
        .chunks_exact(spec.data_per_block)
        .map(|blk| rs_remainder(blk, spec.ec_per_block))
        .collect();
    let mut out = Vec::with_capacity(total_data + spec.blocks * spec.ec_per_block);
    for i in 0..spec.data_per_block {
        for blk in data.chunks_exact(spec.data_per_block) {
            out.push(blk[i]);
        }
    }
    for i in 0..spec.ec_per_block {
        for ec in &ec_blocks {
            out.push(ec[i]);
        }
    }
    out
}

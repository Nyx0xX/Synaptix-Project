//! Frame layout: `[len:u16 LE][opcode bytes...]`, `len` counts the whole frame.
use std::io::Read;

use super::NetError;

/// Opcode byte (index 2) of the server keep-alive; never surfaced to callers.
const KEEP_ALIVE: u8 = 0x65;

fn fill<R: Read>(r: &mut R, buf: &mut [u8], what: &'static str) -> Result<(), NetError> {
    let mut done = 0;
    while done < buf.len() {
        match r.read(&mut buf[done..])? {
            0 => return Err(NetError::Closed(what)),
            n => done += n,
        }
    }
    Ok(())
}

/// Reads the next non-keep-alive frame. A declared length below 4 yields just the 4-byte header,
/// exactly like the legacy launcher.
pub fn read_frame<R: Read>(r: &mut R) -> Result<Vec<u8>, NetError> {
    loop {
        let mut header = [0u8; 4];
        fill(r, &mut header, "while reading header")?;
        let len = usize::from(u16::from_le_bytes([header[0], header[1]]));
        if len < 4 {
            return Ok(header.to_vec());
        }
        let mut frame = vec![0u8; len];
        frame[..4].copy_from_slice(&header);
        fill(r, &mut frame[4..], "while reading body")?;
        if frame[2] != KEEP_ALIVE {
            return Ok(frame);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    #[test]
    fn reads_one_frame() {
        let mut c = Cursor::new(vec![7, 0, 0x15, 0x0D, 1, 2, 3, 9, 9]);
        assert_eq!(read_frame(&mut c).unwrap(), vec![7, 0, 0x15, 0x0D, 1, 2, 3]);
        assert_eq!(c.position(), 7);
    }

    #[test]
    fn skips_keep_alive_frames() {
        let mut c = Cursor::new(vec![5, 0, 0x65, 0, 0, 6, 0, 0x15, 0x04, 0, 0]);
        assert_eq!(read_frame(&mut c).unwrap(), vec![6, 0, 0x15, 0x04, 0, 0]);
    }

    #[test]
    fn short_length_returns_header_only() {
        let mut c = Cursor::new(vec![2, 0, 0x15, 0x04, 0xAA]);
        assert_eq!(read_frame(&mut c).unwrap(), vec![2, 0, 0x15, 0x04]);
    }

    #[test]
    fn truncated_body_is_closed_error() {
        let mut c = Cursor::new(vec![9, 0, 0x15, 0x04, 1]);
        assert!(matches!(read_frame(&mut c), Err(NetError::Closed(_))));
    }

    #[test]
    fn empty_stream_is_closed_error() {
        assert!(matches!(read_frame(&mut Cursor::new(Vec::new())), Err(NetError::Closed(_))));
    }
}

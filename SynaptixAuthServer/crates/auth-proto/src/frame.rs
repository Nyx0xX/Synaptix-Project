//! `_MSG_HEADER` 4-byte framing (`[wSize: u16 LE][type0: u8][type1: u8][payload...]`).

use bytes::{BufMut, BytesMut};
use tokio_util::codec::{Decoder, Encoder};

use crate::ProtoError;

pub const HEADER_LEN: usize = 4;

/// NetLib heartbeat `[5, 0, 101, 0, 0]`.
pub const HEARTBEAT_FRAME_BYTES: [u8; 5] = [0x05, 0x00, 0x65, 0x00, 0x00];

/// A single decoded RF Online binary frame.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RfFrame {
    pub type0: u8,
    pub type1: u8,
    pub payload: Vec<u8>,
}

impl RfFrame {
    pub fn new(type0: u8, type1: u8, payload: Vec<u8>) -> Self {
        Self {
            type0,
            type1,
            payload,
        }
    }

    pub fn heartbeat() -> Self {
        Self {
            type0: 101,
            type1: 0,
            payload: vec![0],
        }
    }

    #[inline]
    pub fn is_keepalive(&self) -> bool {
        self.type0 == 101 || (self.type0 == 40 && self.type1 == 1)
    }

    pub fn wire_len(&self) -> usize {
        HEADER_LEN + self.payload.len()
    }
}

/// Tokio `Decoder` + `Encoder` for `_MSG_HEADER` frames.
#[derive(Debug, Clone)]
pub struct RfFrameCodec {
    max_frame_size: usize,
}

impl RfFrameCodec {
    pub fn new(max_frame_size: usize) -> Self {
        Self { max_frame_size }
    }
}

impl Decoder for RfFrameCodec {
    type Item = RfFrame;
    type Error = ProtoError;

    fn decode(&mut self, src: &mut BytesMut) -> Result<Option<Self::Item>, Self::Error> {
        if src.len() < HEADER_LEN {
            return Ok(None);
        }
        let total_len = u16::from_le_bytes([src[0], src[1]]);
        let total = usize::from(total_len);
        if total < HEADER_LEN || total > self.max_frame_size {
            return Err(ProtoError::InvalidFrameLength(total_len));
        }
        if src.len() < total {
            src.reserve(total - src.len());
            return Ok(None);
        }

        let frame_bytes = src.split_to(total);
        let type0 = frame_bytes[2];
        let type1 = frame_bytes[3];
        let payload = frame_bytes[HEADER_LEN..].to_vec();
        Ok(Some(RfFrame {
            type0,
            type1,
            payload,
        }))
    }
}

impl Encoder<RfFrame> for RfFrameCodec {
    type Error = ProtoError;

    fn encode(&mut self, item: RfFrame, dst: &mut BytesMut) -> Result<(), Self::Error> {
        let total = HEADER_LEN + item.payload.len();
        if total > u16::MAX as usize || total > self.max_frame_size {
            return Err(ProtoError::InvalidFrameLength(total as u16));
        }
        dst.reserve(total);
        dst.put_u16_le(total as u16);
        dst.put_u8(item.type0);
        dst.put_u8(item.type1);
        dst.put_slice(&item.payload);
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn codec_round_trips_and_rejects_oversized() {
        let mut codec = RfFrameCodec::new(4096);
        let mut buf = BytesMut::new();
        codec
            .encode(RfFrame::new(0x15, 0x0D, vec![1, 2, 3]), &mut buf)
            .unwrap();
        assert_eq!(&buf[..], &[7, 0, 0x15, 0x0D, 1, 2, 3]);
        let decoded = codec.decode(&mut buf).unwrap().unwrap();
        assert_eq!(decoded.type0, 0x15);
        assert_eq!(decoded.type1, 0x0D);
        assert_eq!(decoded.payload, vec![1, 2, 3]);

        let mut bad = BytesMut::from(&[2, 0, 0x15, 0x03][..]);
        assert!(matches!(
            codec.decode(&mut bad),
            Err(ProtoError::InvalidFrameLength(2))
        ));
    }
}

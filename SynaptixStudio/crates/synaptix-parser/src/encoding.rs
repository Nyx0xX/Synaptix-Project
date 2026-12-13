//! Per-locale Windows CodePage / multi-byte text encoding engine.
//!
//! RF Online clients store localized text in legacy 8-bit / multi-byte
//! encodings determined by the client's language folder (e.g. `ru-ru` ->
//! Windows-1251, `ko-kr` -> EUC-KR/CP949, `en-ph` -> Windows-1252).
//! Untouched bytes in `Table::rows` and `Table::texts` are never re-encoded
//! on open/save, so `save(open(f)) == f` remains 100% byte-exact.

use std::path::Path;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Default, serde::Serialize, serde::Deserialize)]
pub enum TextEncoding {
    Latin1,
    #[default]
    Windows1252,
    Windows1251,
    EucKr,
    ShiftJis,
    Gbk,
    Big5,
    Windows874,
    Windows1254,
    Utf8,
}

impl TextEncoding {
    pub fn codepage_label(self) -> &'static str {
        match self {
            TextEncoding::Latin1 => "ISO-8859-1",
            TextEncoding::Windows1252 => "CP1252",
            TextEncoding::Windows1251 => "CP1251",
            TextEncoding::EucKr => "CP949",
            TextEncoding::ShiftJis => "CP932",
            TextEncoding::Gbk => "CP936",
            TextEncoding::Big5 => "CP950",
            TextEncoding::Windows874 => "CP874",
            TextEncoding::Windows1254 => "CP1254",
            TextEncoding::Utf8 => "UTF-8",
        }
    }

    pub fn all() -> &'static [TextEncoding] {
        &[
            TextEncoding::Windows1252,
            TextEncoding::Windows1251,
            TextEncoding::EucKr,
            TextEncoding::ShiftJis,
            TextEncoding::Gbk,
            TextEncoding::Big5,
            TextEncoding::Windows874,
            TextEncoding::Windows1254,
            TextEncoding::Latin1,
            TextEncoding::Utf8,
        ]
    }

    fn encoding_rs(self) -> Option<&'static encoding_rs::Encoding> {
        match self {
            TextEncoding::Latin1 | TextEncoding::Utf8 => None,
            TextEncoding::Windows1252 => Some(encoding_rs::WINDOWS_1252),
            TextEncoding::Windows1251 => Some(encoding_rs::WINDOWS_1251),
            TextEncoding::EucKr => Some(encoding_rs::EUC_KR),
            TextEncoding::ShiftJis => Some(encoding_rs::SHIFT_JIS),
            TextEncoding::Gbk => Some(encoding_rs::GBK),
            TextEncoding::Big5 => Some(encoding_rs::BIG5),
            TextEncoding::Windows874 => Some(encoding_rs::WINDOWS_874),
            TextEncoding::Windows1254 => Some(encoding_rs::WINDOWS_1254),
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct LocaleProfile {
    pub code: &'static str,
    pub label: &'static str,
    pub codepage: u32,
    pub encoding: TextEncoding,
    pub default_font: &'static str,
}

const IDA_LOCALES: &[LocaleProfile] = &[
    LocaleProfile {
        code: "en-ph",
        label: "English (Philippines)",
        codepage: 1252,
        encoding: TextEncoding::Windows1252,
        default_font: "Arial",
    },
    LocaleProfile {
        code: "ru-ru",
        label: "Russian (Russia)",
        codepage: 1251,
        encoding: TextEncoding::Windows1251,
        default_font: "Arial",
    },
    LocaleProfile {
        code: "en-id",
        label: "Indonesian / English (ID)",
        codepage: 1252,
        encoding: TextEncoding::Windows1252,
        default_font: "Arial",
    },
    LocaleProfile {
        code: "en-gb",
        label: "English (UK)",
        codepage: 1252,
        encoding: TextEncoding::Windows1252,
        default_font: "Arial",
    },
    LocaleProfile {
        code: "en-us",
        label: "English (US)",
        codepage: 1252,
        encoding: TextEncoding::Windows1252,
        default_font: "Arial",
    },
    LocaleProfile {
        code: "pt-br",
        label: "Portuguese (Brazil)",
        codepage: 1252,
        encoding: TextEncoding::Windows1252,
        default_font: "Arial",
    },
    LocaleProfile {
        code: "ko-kr",
        label: "Korean (Korea)",
        codepage: 949,
        encoding: TextEncoding::EucKr,
        default_font: "Gulim",
    },
    LocaleProfile {
        code: "ja-jp",
        label: "Japanese (Japan)",
        codepage: 932,
        encoding: TextEncoding::ShiftJis,
        default_font: "MS Gothic",
    },
    LocaleProfile {
        code: "zh-cn",
        label: "Chinese Simplified (PRC)",
        codepage: 936,
        encoding: TextEncoding::Gbk,
        default_font: "SimSun",
    },
    LocaleProfile {
        code: "zh-tw",
        label: "Chinese Traditional (Taiwan)",
        codepage: 950,
        encoding: TextEncoding::Big5,
        default_font: "PMingLiU",
    },
    LocaleProfile {
        code: "th-th",
        label: "Thai (Thailand)",
        codepage: 874,
        encoding: TextEncoding::Windows874,
        default_font: "Tahoma",
    },
];

pub fn all_ida_locales() -> &'static [LocaleProfile] {
    IDA_LOCALES
}

pub fn locale_profile(locale: &str) -> Option<&'static LocaleProfile> {
    let lower = locale.trim();
    IDA_LOCALES.iter().find(|p| p.code.eq_ignore_ascii_case(lower))
}

pub fn encoding_for_locale(locale: &str) -> TextEncoding {
    if let Some(p) = locale_profile(locale) {
        return p.encoding;
    }
    if locale.trim().eq_ignore_ascii_case("tr-tr") {
        return TextEncoding::Windows1254;
    }
    TextEncoding::Windows1252
}

pub fn encoding_for_path(path: &Path) -> TextEncoding {
    if let Some(parent) = path.parent().and_then(|p| p.file_name()).and_then(|n| n.to_str()) {
        if let Some(p) = locale_profile(parent) {
            return p.encoding;
        }
        if parent.eq_ignore_ascii_case("tr-tr") {
            return TextEncoding::Windows1254;
        }
    }
    TextEncoding::Windows1252
}

pub fn decode_bytes(enc: TextEncoding, bytes: &[u8]) -> String {
    match enc {
        TextEncoding::Latin1 => bytes.iter().map(|&b| b as char).collect(),
        TextEncoding::Utf8 => String::from_utf8_lossy(bytes).into_owned(),
        _ => {
            let rs_enc = enc.encoding_rs().expect("encoding_rs");
            rs_enc.decode_without_bom_handling(bytes).0.into_owned()
        }
    }
}

pub fn encode_str(enc: TextEncoding, text: &str) -> Result<Vec<u8>, String> {
    if text.contains('\0') {
        return Err("text can't contain a NUL character".into());
    }
    match enc {
        TextEncoding::Latin1 => {
            let mut out = Vec::with_capacity(text.len());
            for ch in text.chars() {
                let c = ch as u32;
                if c > 0xFF {
                    return Err(format!("'{ch}' can't be encoded in {}", enc.codepage_label()));
                }
                out.push(c as u8);
            }
            Ok(out)
        }
        TextEncoding::Utf8 => Ok(text.as_bytes().to_vec()),
        _ => {
            let rs_enc = enc.encoding_rs().expect("encoding_rs");
            let (cow, _actual, had_errors) = rs_enc.encode(text);
            if had_errors {
                // Find the first unrepresentable character for a clear diagnostic.
                let mut tmp = [0u8; 4];
                for ch in text.chars() {
                    let s = ch.encode_utf8(&mut tmp);
                    let (_, _, ch_err) = rs_enc.encode(s);
                    if ch_err {
                        return Err(format!("'{ch}' can't be encoded in {}", enc.codepage_label()));
                    }
                }
                return Err(format!("text contains characters not representable in {}", enc.codepage_label()));
            }
            Ok(cow.into_owned())
        }
    }
}

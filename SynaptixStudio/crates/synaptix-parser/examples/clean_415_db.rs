use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::{Path, PathBuf};

use synaptix_parser::codec::Kind;
use synaptix_parser::doc::Document;
use synaptix_parser::encoding::{decode_bytes, TextEncoding};
use synaptix_parser::health::{run_health_check, StringBugKind};
use synaptix_parser::localize::sanitize_cp949_text;
use synaptix_parser::schema::Registry;
use synaptix_parser::workspace::{code_column, ParserWorkspace};

const CLIENT_DIR: &str =
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\output\Client\DataTable";
const SERVER_DIR: &str =
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\output\Server\Script";

fn decode_raw_cp949(bytes: &[u8]) -> String {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    decode_bytes(TextEncoding::EucKr, &bytes[..end])
}

fn translate_pcroom_name(kr: &str) -> String {
    let mut s = kr.to_string();
    for (from, to) in [
        ("벨라토", "Bellato"),
        ("아크", "Accretia"),
        ("코라", "Cora"),
        ("워리어", "Warrior"),
        ("레인저", "Ranger"),
        ("포스", "Force"),
        ("스페", "Specialist"),
        ("런처", "Launcher"),
    ] {
        s = s.replace(from, to);
    }
    s.trim().to_string()
}

fn translate_combine_type(kr: &str, uncovered: &mut HashSet<String>) -> String {
    // Longest-match Hangul dictionary covering all 387 Hangul tokens in CombineTable.dat + CombineTable2.dat.
    const DICT: &[(&str, &str)] = &[
        // Long compound phrases first
        ("급방패스페셜옵션조합", "Class Shield Special Opt Combine"),
        ("급방어구옵션변경조합", "Class Armor Opt Change"),
        ("일본벨라방어구조합", "JP Bellato Armor Combine"),
        ("일본아크방어구조합", "JP Accretia Armor Combine"),
        ("일본코라방어구조합", "JP Cora Armor Combine"),
        ("벨라토공용레인저형", "Bellato Common Ranger"),
        ("벨라토공용전사형", "Bellato Common Warrior"),
        ("벨라토공용포스형", "Bellato Common Force"),
        ("아크레시아런쳐형", "Accretia Launcher"),
        ("아크레시아레인저형", "Accretia Ranger"),
        ("아크레시아전사형", "Accretia Warrior"),
        ("코라공용레인저형", "Cora Common Ranger"),
        ("코라공용전사형", "Cora Common Warrior"),
        ("코라공용포스형", "Cora Common Force"),
        ("형스페셜옵션조합", "Type Special Opt Combine"),
        ("형스폐셜옵션조합", "Type Special Opt Combine"),
        ("급방패옵션조합", "Class Shield Opt Combine"),
        ("급방패옵션추출", "Class Shield Opt Extract"),
        ("은총업그레이더", "Grace Upgrader"),
        ("은혜업그레이더", "Mercy Upgrader"),
        ("자비업그레이더", "Mercy2 Upgrader"),
        ("지혜업그레이더", "Wisdom Upgrader"),
        ("암흑업그레이더", "Darkness Upgrader"),
        ("혼돈업그래이더", "Chaos Upgrader"),
        ("무지업그레이더", "Ignorant Upgrader"),
        ("무지의탈릭분해", "Ignorant Talic Dismantle"),
        ("탈릭결정체조합", "Talic Crystal Combine"),
        ("속성탈릭조합", "Elemental Talic Combine"),
        ("레릭아이템조합", "Relic Item Combine"),
        ("레온아이템조합", "Leon Item Combine"),
        ("세트아이템조합", "Set Item Combine"),
        ("스폐셜아이템조합", "Special Item Combine"),
        ("고급다크조합", "High Dark Combine"),
        ("고급아쿠아조합", "High Aqua Combine"),
        ("고급윈드조합", "High Wind Combine"),
        ("고급테라조합", "High Terra Combine"),
        ("고급파이어조합", "High Fire Combine"),
        ("고급홀리조합", "High Holy Combine"),
        ("초경험치포션", "Super EXP Potion"),
        ("분경험치포션", "Min EXP Potion"),
        ("경험치포션", "EXP Potion"),
        ("레벨완화무기", "Lv-Eased Weapon"),
        ("방패옵션변경", "Shield Opt Change"),
        ("소켓익스텐더", "Socket Extender"),
        ("압축팩교환", "Pack Exchange"),
        ("보석셋트조합", "Gem Set Combine"),
        ("레드스톤조합", "Red Stone Combine"),
        ("벨라런처머리", "Bellato Launcher Helm"),
        ("벨라런처상의", "Bellato Launcher Upper"),
        ("벨라런처신발", "Bellato Launcher Shoes"),
        ("벨라런처장갑", "Bellato Launcher Gloves"),
        ("벨라런처하의", "Bellato Launcher Lower"),
        ("벨라레인저머리", "Bellato Ranger Helm"),
        ("벨라레인저상의", "Bellato Ranger Upper"),
        ("벨라레인저신발", "Bellato Ranger Shoes"),
        ("벨라레인저장갑", "Bellato Ranger Gloves"),
        ("벨라레인저하의", "Bellato Ranger Lower"),
        ("벨라레인저형", "Bellato Ranger Type"),
        ("벨라전사머리", "Bellato Warrior Helm"),
        ("벨라전사상의", "Bellato Warrior Upper"),
        ("벨라전사신발", "Bellato Warrior Shoes"),
        ("벨라전사장갑", "Bellato Warrior Gloves"),
        ("벨라전사하의", "Bellato Warrior Lower"),
        ("벨라전사형", "Bellato Warrior Type"),
        ("벨라포스형", "Bellato Force Type"),
        ("아크런처머리", "Accretia Launcher Helm"),
        ("아크런처상의", "Accretia Launcher Upper"),
        ("아크런처신발", "Accretia Launcher Shoes"),
        ("아크런처장갑", "Accretia Launcher Gloves"),
        ("아크런처하의", "Accretia Launcher Lower"),
        ("아크레인저머리", "Accretia Ranger Helm"),
        ("아크레인저상의", "Accretia Ranger Upper"),
        ("아크레인저신발", "Accretia Ranger Shoes"),
        ("아크레인저장갑", "Accretia Ranger Gloves"),
        ("아크레인저하의", "Accretia Ranger Lower"),
        ("아크레인저형", "Accretia Ranger Type"),
        ("아크전사머리", "Accretia Warrior Helm"),
        ("아크전사상의", "Accretia Warrior Upper"),
        ("아크전사신발", "Accretia Warrior Shoes"),
        ("아크전사장갑", "Accretia Warrior Gloves"),
        ("아크전사하의", "Accretia Warrior Lower"),
        ("아크전사형", "Accretia Warrior Type"),
        ("아크포스형", "Accretia Force Type"),
        ("코라레인저머리", "Cora Ranger Helm"),
        ("코라레인저상의", "Cora Ranger Upper"),
        ("코라레인저신발", "Cora Ranger Shoes"),
        ("코라레인저장갑", "Cora Ranger Gloves"),
        ("코라레인저하의", "Cora Ranger Lower"),
        ("코라레인저형", "Cora Ranger Type"),
        ("코라전사머리", "Cora Warrior Helm"),
        ("코라전사상의", "Cora Warrior Upper"),
        ("코라전사신발", "Cora Warrior Shoes"),
        ("코라전사장갑", "Cora Warrior Gloves"),
        ("코라전사하의", "Cora Warrior Lower"),
        ("코라전사형", "Cora Warrior Type"),
        ("코라포스머리", "Cora Force Helm"),
        ("코라포스상의", "Cora Force Upper"),
        ("코라포스신발", "Cora Force Shoes"),
        ("코라포스장갑", "Cora Force Gloves"),
        ("코라포스하의", "Cora Force Lower"),
        ("코라포스형", "Cora Force Type"),
        ("벨라토연방의", "Bellato Union"),
        ("방어구불안정", "Armor Unstable"),
        ("방어구안정", "Armor Stable"),
        ("방어구조합", "Armor Combine"),
        ("봉인무기해제", "Unseal Weapon"),
        ("부분유료화", "CashShop"),
        ("공격력증가", "Attack Boost"),
        ("히어로아이템", "Hero Item"),
        ("일일퀘스트", "Daily Quest"),
        ("야수퀘스트", "Beast Quest"),
        ("한손검조합", "1H Sword Combine"),
        ("양손검조합", "2H Sword Combine"),
        ("지팡이조합", "Staff Combine"),
        ("파여암조합", "Firearm Combine"),
        ("런쳐조합", "Launcher Combine"),
        ("파염조합", "Firearm Combine"),
        ("방패조합", "Shield Combine"),
        ("도끼조합", "Axe Combine"),
        ("둔기조합", "Mace Combine"),
        ("보우조합", "Bow Combine"),
        ("창조합", "Spear Combine"),
        ("파우조합", "Bow Combine"),
        ("전리품조합", "Booty Combine"),
        ("장신구조합", "Acc Combine"),
        ("형옵션조합", "Type Opt Combine"),
        ("스페셜무기", "Special Weapon"),
        ("슈페리어급", "Superior"),
        ("슈패리어급", "Superior"),
        ("업그레이더", "Upgrader"),
        ("나이트워커", "NightWalker"),
        ("안티샤프", "Anti-Sharp"),
        ("명중옵션", "Accuracy Opt"),
        ("뱀파옵션", "Vampire Opt"),
        ("저주옵션", "Curse Opt"),
        ("옵션추출", "Opt Extract"),
        ("등급완화", "Grade Eased"),
        ("완화된", "Eased"),
        ("소켓확장", "Socket Extend"),
        ("무지불안정", "Ignorant Unstable"),
        ("무지인첸", "Ignorant Enchant"),
        ("은총업글", "Grace Upg"),
        ("대폭조합", "Large Combine"),
        ("중폭조합", "Medium Combine"),
        ("소폭조합", "Small Combine"),
        ("미량재료", "Trace Mat"),
        ("소폭재료", "Small Mat"),
        ("노멀무기", "Normal Weapon"),
        ("노멀신발", "Normal Shoes"),
        ("노멀장갑", "Normal Gloves"),
        ("노멀헬맷", "Normal Helmet"),
        ("급방어구", "-Class Armor"),
        ("급무기", "-Class Weapon"),
        ("급상의", "-Class Upper"),
        ("급하의", "-Class Lower"),
        ("급신발", "-Class Shoes"),
        ("급장갑", "-Class Gloves"),
        ("급헬맷", "-Class Helmet"),
        ("네임쿠폰", "Name Coupon"),
        ("아크레시아", "Accretia"),
        ("아크", "Accretia"),
        ("벨라토", "Bellato"),
        ("벨라박스", "Bellato Box"),
        ("아크박스", "Accretia Box"),
        ("코라박스", "Cora Box"),
        ("다이달로스", "Daedalus"),
        ("브레이슬릿", "Bracelet"),
        ("엘리멘탈", "Elemental"),
        ("크리스마스", "Christmas"),
        ("페이스가드", "FaceGuard"),
        ("풀플레이트", "FullPlate"),
        ("프로텍션", "Protection"),
        ("프로텍터", "Protector"),
        ("제너레이터", "Generator"),
        ("플라이언트", "Pliant"),
        ("카르텔라", "Cartella"),
        ("에이션트", "Ancient"),
        ("어드벤스드", "Advanced"),
        ("어드밴스", "Advance"),
        ("인듀런스", "Endurance"),
        ("홀리스톤", "HolyStone"),
        ("회복캡슐", "HP Capsule"),
        ("회복포션", "HP Potion"),
        ("다간형제", "Dagan Bros"),
        ("조각셋트", "Piece Set"),
        ("중급자의", "Mid-Tier"),
        ("초심자의", "Novice"),
        ("순간이동", "Teleport"),
        ("결정체", "Crystal"),
        ("경험치", "EXP"),
        ("공격력", "Attack"),
        ("광휘의", "Glory"),
        ("교환권", "Ticket"),
        ("그랜드", "Grand"),
        ("그리브", "Greaves"),
        ("건틀렛", "Gauntlet"),
        ("나이프", "Knife"),
        ("대리자", "Archon"),
        ("도금석", "Plating"),
        ("드로잉", "Drawing"),
        ("디셈의", "Desem"),
        ("런처류", "Launcher"),
        ("레온무기", "Leon Weapon"),
        ("레온의", "Leon"),
        ("렐릭무기", "Relic Weapon"),
        ("리더의", "Leader"),
        ("리슬릿", "Wristlet"),
        ("리파인", "Refine"),
        ("마법석", "MagicStone"),
        ("마스터", "Master"),
        ("마이티", "Mighty"),
        ("마인드", "Mind"),
        ("마일드", "Mild"),
        ("메이스", "Mace"),
        ("목소리", "Voice"),
        ("무지의", "Ignorant"),
        ("무한링", "Infinite Ring"),
        ("방어구", "Armor"),
        ("뱀파이어", "Vampire"),
        ("보석", "Gem"),
        ("부스터", "Booster"),
        ("부활의", "Restoration"),
        ("불안정한", "Unstable"),
        ("불안정", "Unstable"),
        ("빛나는", "Shiny"),
        ("세이빙", "Saving"),
        ("수호의", "Guard"),
        ("슈페리어", "Superior"),
        ("스노우", "Snow"),
        ("스태프", "Staff"),
        ("스트랭스", "Strength"),
        ("스트롱", "Strong"),
        ("스프레이", "Spray"),
        ("스프리츠", "Spritz"),
        ("스피어", "Spear"),
        ("신념의", "Belief"),
        ("아뮬렛", "Amulet"),
        ("아이템", "Item"),
        ("악세서리", "Accessory"),
        ("안정된", "Stable"),
        ("어드스트", "AdvStr"),
        ("어팬딕스", "Appendix"),
        ("연마재", "Polish"),
        ("워리어", "Warrior"),
        ("원거리", "Ranged"),
        ("은총의", "Grace"),
        ("은혜의", "Mercy"),
        ("이벤트", "Event"),
        ("이어링", "Earring"),
        ("이어머프", "Earmuff"),
        ("자비의", "Mercy"),
        ("장신구", "Accessory"),
        ("전사의", "Warrior"),
        ("정화의", "SacredFire"),
        ("제국의", "Empire"),
        ("족장복", "Archon Armor"),
        ("지혜의", "Wisdom"),
        ("체인져", "Changer"),
        ("칩교환", "Chip Exch"),
        ("파멸의", "Destruction"),
        ("파이어암", "Firearm"),
        ("페르디온", "Ferdion"),
        ("풀헬름", "FullHelm"),
        ("혼돈의", "Chaos"),
        ("훈련용", "Training"),
        ("증오의", "Hatred"),
        ("암흑의", "Darkness"),
        ("노바스링", "Novus Ring"),
        ("노바잔", "Novajan"),
        ("에이스링", "Ace Ring"),
        ("텍티컬", "Tactical"),
        ("가디언", "Guardian"),
        ("게이트", "Gate"),
        ("글로우", "Glow"),
        ("길마복", "GL Armor"),
        ("런쳐", "Launcher"),
        ("레어", "Rare"),
        ("렌딩", "Rending"),
        ("마인드", "Mind"),
        ("망토", "Cloak"),
        ("무기", "Weapon"),
        ("무지", "Ignorant"),
        ("물리", "Melee"),
        ("방어", "Defense"),
        ("방패", "Shield"),
        ("배틀", "Battle"),
        ("벨라", "Bellato"),
        ("변경", "Change"),
        ("보디", "Body"),
        ("보우", "Bow"),
        ("부츠", "Boots"),
        ("사냥", "Hunt"),
        ("상의", "Upper"),
        ("상자", "Box"),
        ("상징", "Symbol"),
        ("샤이닝", "Shining"),
        ("샤프", "Sharp"),
        ("셋트", "Set"),
        ("세트", "Set"),
        ("소드", "Sword"),
        ("소켓", "Slot"),
        ("소폭", "Small"),
        ("소환", "Summon"),
        ("솔리드", "Solid"),
        ("수집", "Collect"),
        ("슈페", "Sup"),
        ("신발", "Shoes"),
        ("썬링", "Sun Ring"),
        ("암릿", "Armlet"),
        ("암흑", "Darkness"),
        ("액스", "Axe"),
        ("업글", "Upg"),
        ("옵션", "Opt"),
        ("은총", "Grace"),
        ("은혜", "Mercy"),
        ("일본", "JP"),
        ("일일", "Daily"),
        ("인듀", "Endu"),
        ("자비", "Mercy"),
        ("장갑", "Gloves"),
        ("쟈켓", "Jacket"),
        ("전투", "Battle"),
        ("저확", "LowProb"),
        ("조각", "Piece"),
        ("조합석", "CombStone"),
        ("조합", "Combine"),
        ("주년", "Anniv"),
        ("중폭", "Med"),
        ("중확", "MedProb"),
        ("증명", "Proof"),
        ("증표", "Token"),
        ("지혜", "Wisdom"),
        ("캡슐", "Capsule"),
        ("커스", "Curse"),
        ("코라", "Cora"),
        ("코벨", "CoBell"),
        ("코어", "Core"),
        ("클래스", "Class"),
        ("탈릭", "Talic"),
        ("토큰", "Token"),
        ("트라우저", "Trousers"),
        ("안정", "Stable"),
        ("최상", "Best"),
        ("크", "C"),
        ("투구", "Helm"),
        ("트랩", "Trap"),
        ("파워", "Power"),
        ("파인", "Fine"),
        ("팔마스", "Palmas"),
        ("포션", "Potion"),
        ("포스", "Force"),
        ("하의", "Lower"),
        ("함성", "Roar"),
        ("행운", "Lucky"),
        ("헤드", "Head"),
        ("헬맷", "Helmet"),
        ("헬멧", "Helmet"),
        ("혼돈", "Chaos"),
        ("황금", "Gold"),
        ("교환", "Exch"),
        ("근접", "Melee"),
        ("결정", "Crystal"),
        ("고확", "HighProb"),
        ("공격", "Atk"),
        ("공통", "Common"),
        ("광폭", "Berserk"),
        ("기본", "Basic"),
        ("노멀", "Normal"),
        ("노작", "Clean"),
        ("단계", "Step"),
        ("대폭", "Large"),
        ("레그", "Leg"),
        ("박스", "Box"),
        // Single syllables / short tokens last
        ("가드", "Guard"),
        ("개", "pc"),
        ("급", "-Class"),
        ("덴", "Den"),
        ("레", "Re"),
        ("렙", "Lv"),
        ("링", "Ring"),
        ("벨", "Bel"),
        ("상", "Upper"),
        ("아", "Acc"),
        ("암", "Arm"),
        ("엘", "El"),
        ("일", "Day"),
        ("중", "Mid"),
        ("참", "Charm"),
        ("초", "Sec"),
        ("코", "Cora"),
        ("툼", "Tomb"),
        ("하", "Lower"),
        ("휴", "Hue"),
    ];

    let mut out = String::with_capacity(kr.len());
    let mut rest = kr;
    while !rest.is_empty() {
        let mut matched = false;
        for &(pat, rep) in DICT {
            if let Some(after) = rest.strip_prefix(pat) {
                if !out.is_empty()
                    && !out.ends_with(' ')
                    && !out.ends_with('.')
                    && !out.ends_with('-')
                    && !out.ends_with('(')
                    && !rep.starts_with('-')
                {
                    out.push(' ');
                }
                out.push_str(rep);
                rest = after;
                matched = true;
                break;
            }
        }
        if matched {
            continue;
        }
        let ch = rest.chars().next().unwrap();
        if ('\u{AC00}'..='\u{D7A3}').contains(&ch) {
            let tok: String = rest
                .chars()
                .take_while(|c| ('\u{AC00}'..='\u{D7A3}').contains(c))
                .collect();
            uncovered.insert(tok.clone());
            out.push_str(&tok);
            rest = &rest[tok.len()..];
        } else {
            if ch.is_ascii_alphanumeric() && out.ends_with(|c: char| c.is_ascii_alphabetic()) {
                // Keep numbers glued if preceded by Slot/Lv, or space if needed
            }
            out.push(ch);
            rest = &rest[ch.len_utf8()..];
        }
    }

    // Collapse multiple spaces and trim, and ensure pure ASCII
    let mut collapsed = out.split_whitespace().collect::<Vec<_>>().join(" ");
    collapsed = collapsed
        .replace('α', "Alpha")
        .replace('β', "Beta")
        .replace('∞', "Inf");
    collapsed
}

fn fit_bytes(s: &str, max_payload: usize) -> String {
    if s.len() <= max_payload {
        return s.to_string();
    }
    let mut end = max_payload;
    while end > 0 && !s.is_char_boundary(end) {
        end -= 1;
    }
    s[..end].trim_end().to_string()
}

fn clean_en_punct(s: &str) -> String {
    let (mut out, _, _) = sanitize_cp949_text(s);
    out = out
        .replace('\u{2018}', "'")
        .replace('\u{2019}', "'")
        .replace('\u{201C}', "\"")
        .replace('\u{201D}', "\"")
        .replace('\u{00A9}', "");
    out
}

fn fix_truncated_aop_tags(s: &str) -> String {
    const TAGS: &[(&str, &str)] = &[
        ("[Master", "[Master]"),
        ("[Maste", "[Master]"),
        ("[Mast", "[Master]"),
        ("[Mas", "[Master]"),
        ("[Ma", "[Master]"),
        ("[High", "[High]"),
        ("[Hig", "[High]"),
        ("[Hi", "[High]"),
        ("[Low", "[Low]"),
        ("[Lo", "[Low]"),
        ("[Mid", "[Mid]"),
        ("[Mi", "[Mid]"),
    ];
    let mut out = String::with_capacity(s.len() + 16);
    let mut rest = s;
    while let Some(pos) = rest.find('[') {
        out.push_str(&rest[..pos]);
        let after_bracket = &rest[pos..];
        let mut replaced = false;
        for &(prefix, full) in TAGS {
            if let Some(tail) = after_bracket.strip_prefix(prefix) {
                let next = tail.chars().next();
                if next.is_none()
                    || next.is_some_and(|c| {
                        c != ']' && (c.is_whitespace() || c.is_ascii_punctuation())
                    })
                {
                    out.push_str(full);
                    rest = tail;
                    replaced = true;
                    break;
                }
            }
        }
        if !replaced {
            out.push('[');
            rest = &after_bracket[1..];
        }
    }
    out.push_str(rest);
    out
}

fn fix_unmatched_brackets(s: &str, max_payload: usize) -> String {
    let mut out = s.to_string();
    // Known exact fixes
    if out == "Party Mask A)[Rare E]" {
        return "Party Mask (A)[Rare E]".to_string();
    }
    if out == "Asmodeus Naiad Amice [Rare D " || out == "Asmodeus Naiad Amice [Rare D" {
        return "Asmodeus Naiad Amice [Rare D]".to_string();
    }
    if out == "Golden Black Bellacity BootsCoraRangerTypeB)" {
        return "Golden Black Bellacity Boots (CoraRangerTypeB)".to_string();
    }
    if out == "Turncoat Striker Captain Guard)" {
        return "Turncoat Striker Captain Guard".to_string();
    }

    // Pass 1: drop unmatched closing ']' and ')' without disturbing matched pairs
    let mut sq_depth = 0usize;
    let mut paren_depth = 0usize;
    let mut balanced = String::with_capacity(out.len());
    for ch in out.chars() {
        match ch {
            '[' => {
                sq_depth += 1;
                balanced.push(ch);
            }
            ']' => {
                if sq_depth > 0 {
                    sq_depth -= 1;
                    balanced.push(ch);
                }
            }
            '(' => {
                paren_depth += 1;
                balanced.push(ch);
            }
            ')' => {
                if paren_depth > 0 {
                    paren_depth -= 1;
                    balanced.push(ch);
                }
            }
            _ => balanced.push(ch),
        }
    }
    out = balanced;

    // Pass 2: close any remaining unclosed '[' and '(' (or strip excess if at max_payload)
    if sq_depth > 0 {
        if out.len() + sq_depth <= max_payload {
            for _ in 0..sq_depth {
                out.push(']');
            }
        } else {
            let mut rem = sq_depth;
            let mut trimmed = String::with_capacity(out.len());
            for ch in out.chars().rev() {
                if ch == '[' && rem > 0 {
                    rem -= 1;
                    trimmed.push(' ');
                } else {
                    trimmed.push(ch);
                }
            }
            out = trimmed.chars().rev().collect();
        }
    }

    if paren_depth > 0 {
        if out.len() + paren_depth <= max_payload {
            for _ in 0..paren_depth {
                out.push(')');
            }
        } else {
            let mut rem = paren_depth;
            let mut trimmed = String::with_capacity(out.len());
            for ch in out.chars().rev() {
                if ch == '(' && rem > 0 {
                    rem -= 1;
                    trimmed.push(' ');
                } else {
                    trimmed.push(ch);
                }
            }
            out = trimmed.chars().rev().collect();
        }
    }
    out
}

fn main() {
    let client_dir = Path::new(CLIENT_DIR);
    let server_dir = Path::new(SERVER_DIR);
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    // 1. Pre-clean audit
    {
        let mut ws = ParserWorkspace::new();
        ws.open_folder(client_dir).expect("open client dir");
        ws.set_locale("en-ph");
        let rep = run_health_check(&mut ws, None);
        println!("=== PRE-CLEAN HEALTH CHECK ===");
        println!("item_summary: {:?}", rep.item_summary);
        println!("relation_summary: {:?}", rep.relation_summary);
        println!("string_bug_summary: {:?}", rep.string_bug_summary);
        println!("missing_db_summary: {:?}", rep.missing_db_summary);
    }

    // 2. Build ResourceItem.dat Code -> Name map
    let mut res_names: HashMap<String, String> = HashMap::new();
    {
        let res_path = server_dir.join("ResourceItem.dat");
        let doc = Document::open(&res_path, &reg).expect("open ResourceItem.dat");
        let tb = &doc.tables[0];
        let cc = code_column(tb).unwrap();
        let nc = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Name")).unwrap();
        let mut cb = String::new();
        let mut nb = String::new();
        for r in 0..tb.count() {
            cb.clear();
            nb.clear();
            tb.cell_text(r, cc, &mut cb);
            tb.cell_text(r, nc, &mut nb);
            if !cb.trim().is_empty() && !nb.trim().is_empty() {
                res_names.insert(cb.trim().to_ascii_lowercase(), nb.trim().to_string());
            }
        }
    }

    // 3. Build Client en-ph/NDItem.edf Code -> Name map (excluding ???)
    let mut nd_item_names: HashMap<String, String> = HashMap::new();
    {
        let item_doc = Document::open(&client_dir.join("Item.edf"), &reg).expect("open Item.edf");
        let nd_doc = Document::open(&client_dir.join("en-ph").join("NDItem.edf"), &reg)
            .expect("open en-ph/NDItem.edf");
        for it in &item_doc.tables {
            let Some(cc) = code_column(it) else { continue };
            let Some(nt) = nd_doc.tables.iter().find(|t| t.name == format!("{} Names", it.name)) else {
                continue;
            };
            let Some(nc) = nt.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Name")) else {
                continue;
            };
            let mut cb = String::new();
            let mut nb = String::new();
            for r in 0..it.count().min(nt.count()) {
                cb.clear();
                nb.clear();
                it.cell_text(r, cc, &mut cb);
                nt.cell_text(r, nc, &mut nb);
                let c = cb.trim();
                let n = nb.trim();
                if !c.is_empty() && !n.is_empty() && !n.contains("???") {
                    nd_item_names.insert(c.to_ascii_lowercase(), n.to_string());
                }
            }
        }
    }

    // 4. Remove non-en-ph locale folder (ru-ru) if present, and clean en-ph/PcRoom.edf + Server/Script/PcRoom.dat
    let ru_dir = client_dir.join("ru-ru");
    if ru_dir.exists() {
        std::fs::remove_dir_all(&ru_dir).expect("remove ru-ru locale dir");
        println!("Removed non-en-ph locale dir: {}", ru_dir.display());
    }
    for path in [
        client_dir.join("en-ph").join("PcRoom.edf"),
        server_dir.join("PcRoom.dat"),
    ] {
        let mut doc = Document::open(&path, &reg).expect("open PcRoom");
        let tb = &doc.tables[0];
        let nc = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Name")).unwrap();
        let max_p = tb.cols[nc].ty.size.saturating_sub(1);
        let mut updates = Vec::new();
        for r in 0..tb.count() {
            let raw = tb.field(r, nc);
            if raw.iter().any(|&b| b >= 0x80) {
                let kr = decode_raw_cp949(raw);
                let en = fit_bytes(&translate_pcroom_name(&kr), max_p);
                updates.push((r, en));
            }
        }
        let cnt = updates.len();
        for (r, v) in updates {
            doc.set_cell(0, r, nc, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned {} ({cnt} rows)", path.display());
    }

    // 5. Clean ItemUpgrade.dat
    {
        let p = server_dir.join("ItemUpgrade.dat");
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let cc = code_column(tb).unwrap();
        let nc = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Name")).unwrap();
        let max_p = tb.cols[nc].ty.size.saturating_sub(1);
        let mut updates = Vec::new();
        let mut cb = String::new();
        for r in 0..tb.count() {
            cb.clear();
            tb.cell_text(r, cc, &mut cb);
            if let Some(en) = res_names.get(&cb.trim().to_ascii_lowercase()) {
                updates.push((r, fit_bytes(en, max_p)));
            }
        }
        let cnt = updates.len();
        for (r, v) in updates {
            doc.set_cell(0, r, nc, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned ItemUpgrade.dat ({cnt} rows)");
    }

    // 6. Clean Force.dat & Skill.dat MastKorName -> MastEngName (with typo fixes)
    for fname in ["Force.dat", "Skill.dat"] {
        let p = server_dir.join(fname);
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let kc = tb.cols.iter().position(|c| c.name == "MastKorName").unwrap();
        let ec = tb.cols.iter().position(|c| c.name == "MastEngName").unwrap();
        let max_p = tb.cols[kc].ty.size.saturating_sub(1);
        let mut updates = Vec::new();
        let mut eb = String::new();
        for r in 0..tb.count() {
            eb.clear();
            tb.cell_text(r, ec, &mut eb);
            let clean = eb
                .trim()
                .replace("Devine", "Divine")
                .replace("Lighting", "Lightning")
                .replace("Shinking", "Sinking")
                .replace("Granduer", "Grandeur");
            updates.push((r, fit_bytes(&clean, max_p)));
        }
        let cnt = updates.len();
        for (r, v) in updates {
            doc.set_cell(0, r, kc, &v).unwrap();
            doc.set_cell(0, r, ec, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned {fname} ({cnt} rows)");
    }

    // 7. Clean Class.dat Temp column
    {
        let p = server_dir.join("Class.dat");
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let tc = tb.cols.iter().position(|c| c.name == "Temp").unwrap();
        let max_p = tb.cols[tc].ty.size.saturating_sub(1);
        let map: HashMap<&str, &str> = [
            ("벨라토전사", "Bellato Warrior"),
            ("벨라토레인저", "Bellato Ranger"),
            ("벨라토정신계", "Bellato Spiritualist"),
            ("벨라토특수계", "Bellato Specialist"),
            ("아크레시아전사", "Accretia Warrior"),
            ("아크레시아레인저", "Accretia Ranger"),
            ("아크레시아특수계", "Accretia Specialist"),
            ("코라전사", "Cora Warrior"),
            ("코라레인저", "Cora Ranger"),
            ("코라정신계", "Cora Spiritualist"),
            ("코라특수계", "Cora Specialist"),
        ]
        .into_iter()
        .collect();
        let mut updates = Vec::new();
        for r in 0..tb.count() {
            let raw = tb.field(r, tc);
            if raw.iter().any(|&b| b >= 0x80) {
                let kr = decode_raw_cp949(raw);
                let en = map.get(kr.trim()).copied().unwrap_or("Class");
                updates.push((r, fit_bytes(en, max_p)));
            }
        }
        let cnt = updates.len();
        for (r, v) in updates {
            doc.set_cell(0, r, tc, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned Class.dat ({cnt} rows)");
    }

    // 8. Clean schedule.dat
    {
        let p = server_dir.join("schedule.dat");
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let nc = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("name")).unwrap();
        let max_p = tb.cols[nc].ty.size.saturating_sub(1);
        let mut updates = Vec::new();
        for r in 0..tb.count() {
            let raw = tb.field(r, nc);
            if raw.iter().any(|&b| b >= 0x80) {
                let kr = decode_raw_cp949(raw);
                let en = kr
                    .replace("수송선_도착(점령지구로)", "Transport_Arrive(CragMine)")
                    .replace("수송선_도착(플랫폼으로)", "Transport_Arrive(Platform)")
                    .replace("수송선_출발(점령지구로)", "Transport_Depart(CragMine)")
                    .replace("수송선_출발(플랫폼으로)", "Transport_Depart(Platform)")
                    .replace("종족_전쟁(시작)", "Chip_War(Start)")
                    .replace("종족_전쟁(알림)", "Chip_War(Notice)");
                updates.push((r, fit_bytes(&en, max_p)));
            }
        }
        let cnt = updates.len();
        for (r, v) in updates {
            doc.set_cell(0, r, nc, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned schedule.dat ({cnt} rows)");
    }

    // 9. Clean PlayerCharacter.dat & PlayerCharacter_str.dat
    for fname in ["PlayerCharacter.dat", "PlayerCharacter_str.dat"] {
        let p = server_dir.join(fname);
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let mut updates = Vec::new();
        for ci in 0..tb.cols.len() {
            if !matches!(tb.cols[ci].ty.kind, Kind::Str | Kind::Text) {
                continue;
            }
            let max_p = tb.cols[ci].ty.size.saturating_sub(1);
            for r in 0..tb.count() {
                let raw = tb.field(r, ci);
                if raw.iter().any(|&b| b >= 0x80) {
                    let kr = decode_raw_cp949(raw);
                    let en = match kr.trim() {
                        "벨라토남자" => "Bellato Male",
                        "벨라토여자" => "Bellato Female",
                        "아크레시아" => "Accretia",
                        "코라남자" => "Cora Male",
                        "코라여자" => "Cora Female",
                        other => other,
                    };
                    updates.push((r, ci, fit_bytes(en, max_p)));
                }
            }
        }
        let cnt = updates.len();
        for (r, ci, v) in updates {
            doc.set_cell(0, r, ci, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned {fname} ({cnt} cells)");
    }

    // 10. Clean CheckPotionEffect.dat & CheckPotionEffect_str.dat
    for fname in ["CheckPotionEffect.dat", "CheckPotionEffect_str.dat"] {
        let p = server_dir.join(fname);
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let mut updates = Vec::new();
        for ci in 0..tb.cols.len() {
            if !matches!(tb.cols[ci].ty.kind, Kind::Str | Kind::Text) {
                continue;
            }
            let max_p = tb.cols[ci].ty.size.saturating_sub(1);
            for r in 0..tb.count() {
                let raw = tb.field(r, ci);
                if raw.iter().any(|&b| b >= 0x80) {
                    let kr = decode_raw_cp949(raw);
                    let en = kr.replace("외로운 늑대(겨울 이벤트)", "Lone Wolf (Winter Event)");
                    updates.push((r, ci, fit_bytes(&en, max_p)));
                }
            }
        }
        let cnt = updates.len();
        for (r, ci, v) in updates {
            doc.set_cell(0, r, ci, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned {fname} ({cnt} cells)");
    }

    // 11. Clean CombineTable.dat & CombineTable2.dat
    let mut uncovered = HashSet::new();
    let mut combine_docs = Vec::new();
    for fname in ["CombineTable.dat", "CombineTable2.dat"] {
        let p = server_dir.join(fname);
        let doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];
        let cc = tb.cols.iter().position(|c| c.name == "CombType").unwrap();
        let max_p = tb.cols[cc].ty.size.saturating_sub(1);
        let mut updates = Vec::new();
        for r in 0..tb.count() {
            let raw = tb.field(r, cc);
            if raw.iter().any(|&b| b >= 0x80) {
                let kr = decode_raw_cp949(raw);
                let en = fit_bytes(&translate_combine_type(&kr, &mut uncovered), max_p);
                updates.push((r, en));
            }
        }
        combine_docs.push((fname, doc, cc, updates));
    }
    if !uncovered.is_empty() {
        let mut list: Vec<_> = uncovered.into_iter().collect();
        list.sort();
        panic!("Uncovered CombineTable Hangul tokens: {list:?}");
    }
    for (fname, mut doc, cc, updates) in combine_docs {
        let cnt = updates.len();
        for (r, v) in updates {
            doc.set_cell(0, r, cc, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned {fname} ({cnt} rows)");
    }

    // 12. Clean MobMessage_str.dat: mirror clean English (_GB_ -> _PH_ -> _IN_) into every locale column per slot
    {
        const LOCALE_TAGS: &[&str] = &[
            "_kr_", "_ch_", "_jp_", "_ru_", "_tp_", "_br_",
            "_gb_", "_ph_", "_in_", "_th_", "_tw_", "_cn_",
        ];
        let p = server_dir.join("MobMessage_str.dat");
        let mut doc = Document::open(&p, &reg).unwrap();
        let tb = &doc.tables[0];

        let mut slots: BTreeMap<String, Vec<(usize, &'static str)>> = BTreeMap::new();
        for (ci, col) in tb.cols.iter().enumerate() {
            if !matches!(col.ty.kind, Kind::Str | Kind::Text) {
                continue;
            }
            let lower = col.name.to_ascii_lowercase();
            for &tag in LOCALE_TAGS {
                if let Some(pos) = lower.find(tag) {
                    let suffix = lower[pos + tag.len()..].to_string();
                    slots.entry(suffix).or_default().push((ci, tag));
                    break;
                }
            }
        }

        let mut updates: Vec<(usize, usize, String)> = Vec::new();
        let mut buf = String::new();
        for r in 0..tb.count() {
            for cols in slots.values() {
                let mut en_src = String::new();
                for pref in ["_gb_", "_ph_", "_in_"] {
                    if let Some(&(ci, _)) = cols.iter().find(|&&(_, tag)| tag == pref) {
                        buf.clear();
                        tb.cell_text(r, ci, &mut buf);
                        let candidate = clean_en_punct(&buf)
                            .replace("don''t", "don't")
                            .replace("don't'", "don't");
                        if !candidate.trim().is_empty() {
                            en_src = candidate;
                            break;
                        }
                    }
                }

                for &(ci, _) in cols {
                    let ty = &tb.cols[ci].ty;
                    let max_p = if ty.kind == Kind::Text {
                        2048
                    } else {
                        ty.size.saturating_sub(1)
                    };
                    let target = fit_bytes(&en_src, max_p);
                    buf.clear();
                    tb.cell_text(r, ci, &mut buf);
                    if buf != target {
                        updates.push((r, ci, target));
                    }
                }
            }
        }
        let cnt = updates.len();
        for (r, ci, v) in updates {
            doc.set_cell(0, r, ci, &v).unwrap();
        }
        doc.save(None, false).unwrap();
        println!("Cleaned MobMessage_str.dat ({cnt} cells across {} slots)", slots.len());
    }

    // 13. Clean stray ©, ???, unmatched brackets, and leading/trailing whitespace across all Server .dat files
    let mut server_dats: Vec<PathBuf> = std::fs::read_dir(server_dir)
        .unwrap()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("dat")))
        .collect();
    server_dats.sort();

    let mut total_server_cell_fixes = 0usize;
    for path in &server_dats {
        let fname = path.file_name().and_then(|n| n.to_str()).unwrap_or("");
        if fname.eq_ignore_ascii_case("MobMessage_str.dat") {
            continue;
        }
        let Ok(mut doc) = Document::open(path, &reg) else {
            continue;
        };
        let mut changed_file = 0usize;
        for ti in 0..doc.tables.len() {
            let cc = code_column(&doc.tables[ti]);
            let row_count = doc.tables[ti].count();
            let col_count = doc.tables[ti].cols.len();
            let mut updates: Vec<(usize, usize, String)> = Vec::new();
            let mut buf = String::new();
            let mut code_buf = String::new();

            for ci in 0..col_count {
                let ty = &doc.tables[ti].cols[ci].ty;
                if !matches!(ty.kind, Kind::Str | Kind::Text | Kind::Code) || ty.label == "blob16" {
                    continue;
                }
                let col_name = doc.tables[ti].cols[ci].name.clone();
                let col_lower = col_name.to_ascii_lowercase();
                let is_name_code = col_lower == "name"
                    || col_lower == "korname"
                    || col_lower == "npcname"
                    || col_lower == "code"
                    || col_lower.ends_with("name")
                    || col_lower.ends_with("code");
                let is_text_col = is_name_code || col_lower.starts_with("text") || col_lower == "combtype";
                let max_p = if ty.kind == Kind::Text {
                    2048
                } else {
                    ty.size.saturating_sub(1)
                };

                for r in 0..row_count {
                    buf.clear();
                    doc.tables[ti].cell_text(r, ci, &mut buf);
                    if buf.is_empty() {
                        continue;
                    }
                    let mut s = clean_en_punct(&buf);
                    if is_name_code {
                        let trimmed = s.trim();
                        if trimmed.len() != s.len() {
                            s = trimmed.to_string();
                        }
                    }
                    if is_text_col && s.contains("???") {
                        let mut resolved = None;
                        if let Some(cidx) = cc {
                            code_buf.clear();
                            doc.tables[ti].cell_text(r, cidx, &mut code_buf);
                            if let Some(nd_n) = nd_item_names.get(&code_buf.trim().to_ascii_lowercase()) {
                                resolved = Some(nd_n.clone());
                            }
                        }
                        s = resolved.unwrap_or_else(|| {
                            if s.contains("Arrow") {
                                s.replace("???", "Unused")
                            } else if fname.to_ascii_lowercase().starts_with("booty") {
                                "Unused Booty".to_string()
                            } else if fname.to_ascii_lowercase().starts_with("town") {
                                "Unused Town Scroll".to_string()
                            } else if fname.to_ascii_lowercase().contains("item") {
                                "Unused Armor".to_string()
                            } else {
                                s.replace("???", "Unused")
                            }
                        });
                    }
                    if is_text_col {
                        s = fix_unmatched_brackets(&s, max_p);
                    }
                    s = fit_bytes(&s, max_p);
                    if s != buf {
                        updates.push((r, ci, s));
                    }
                }
            }
            if !updates.is_empty() {
                changed_file += updates.len();
                for (r, ci, v) in updates {
                    let _ = doc.set_cell(ti, r, ci, &v);
                }
            }
        }
        if changed_file > 0 {
            doc.save(None, false).unwrap();
            total_server_cell_fixes += changed_file;
            println!("Cleaned {fname}: {changed_file} cell(s)");
        }
    }
    println!("Total extra server cell fixes: {total_server_cell_fixes}");

    // 14. Clean en-ph/*.edf (ND*.edf, Hint.edf, UIHelp.edf) for any remaining ??? / CP949 punct / trailing spaces
    let en_ph_dir = client_dir.join("en-ph");
    let mut edfs: Vec<PathBuf> = std::fs::read_dir(&en_ph_dir)
        .unwrap()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("edf")))
        .collect();
    edfs.sort();
    for path in &edfs {
        let fname = path.file_name().and_then(|n| n.to_str()).unwrap_or("");
        if fname.eq_ignore_ascii_case("PcRoom.edf") {
            continue;
        }
        let Ok(mut doc) = Document::open(path, &reg) else {
            continue;
        };
        let mut changed_file = 0usize;
        for ti in 0..doc.tables.len() {
            let row_count = doc.tables[ti].count();
            let col_count = doc.tables[ti].cols.len();
            let mut updates: Vec<(usize, usize, String)> = Vec::new();
            let mut buf = String::new();
            for ci in 0..col_count {
                let ty = &doc.tables[ti].cols[ci].ty;
                if !matches!(ty.kind, Kind::Str | Kind::Text) || ty.label == "blob16" {
                    continue;
                }
                let col_lower = doc.tables[ti].cols[ci].name.to_ascii_lowercase();
                let is_name = col_lower == "name" || col_lower.ends_with("name");
                let is_text_or_desc = is_name
                    || col_lower.contains("desc")
                    || col_lower.contains("text")
                    || col_lower.contains("title")
                    || col_lower.contains("msg")
                    || col_lower.contains("hint")
                    || col_lower.contains("help")
                    || col_lower.contains("tooltip")
                    || ty.kind == Kind::Text;
                let max_p = if ty.kind == Kind::Text {
                    2048
                } else {
                    ty.size.saturating_sub(1)
                };
                for r in 0..row_count {
                    buf.clear();
                    doc.tables[ti].cell_text(r, ci, &mut buf);
                    if buf.is_empty() {
                        continue;
                    }
                    let mut s = clean_en_punct(&buf);
                    if is_name {
                        let t = s.trim();
                        if t.len() != s.len() {
                            s = t.to_string();
                        }
                    }
                    if s.contains("???") {
                        s = s.replace("???", "Unused");
                    }
                    if is_text_or_desc {
                        s = fix_truncated_aop_tags(&s);
                        if max_p > 0 {
                            s = fit_bytes(&s, max_p);
                        }
                        s = fix_unmatched_brackets(&s, max_p);
                    } else if max_p > 0 {
                        s = fit_bytes(&s, max_p);
                    }
                    if s != buf {
                        updates.push((r, ci, s));
                    }
                }
            }
            if !updates.is_empty() {
                changed_file += updates.len();
                for (r, ci, v) in updates {
                    let _ = doc.set_cell(ti, r, ci, &v);
                }
            }
        }
        if changed_file > 0 {
            doc.save(None, false).unwrap();
            println!("Cleaned en-ph/{fname}: {changed_file} cell(s)");
        }
    }

    // 15. Post-clean audit
    println!("\n=== POST-CLEAN HEALTH CHECK ===");
    let mut ws = ParserWorkspace::new();
    ws.open_folder(client_dir).expect("open client dir");
    ws.set_locale("en-ph");
    let rep = run_health_check(&mut ws, None);
    println!("item_summary: {:?}", rep.item_summary);
    println!("relation_summary: {:?}", rep.relation_summary);
    println!("string_bug_summary: {:?}", rep.string_bug_summary);
    println!("missing_db_summary: {:?}", rep.missing_db_summary);

    let mut by_kind: BTreeMap<String, usize> = BTreeMap::new();
    let mut by_file: BTreeMap<String, usize> = BTreeMap::new();
    for b in &rep.string_bug_entries {
        *by_kind.entry(format!("{:?}", b.kind)).or_default() += 1;
        *by_file.entry(b.file_label.clone()).or_default() += 1;
    }
    println!("Shown bugs by kind: {by_kind:?}");
    println!("Shown bugs by file: {by_file:?}");
    for b in rep.string_bug_entries.iter().filter(|e| {
        !matches!(
            e.kind,
            StringBugKind::EmptyName | StringBugKind::DuplicateCode
        )
    }).take(25) {
        println!(
            "  [{:?}] {} | {} | row {} | {} = {:?} ({})",
            b.kind, b.file_label, b.table_name, b.file_row, b.col_name, b.value, b.reason
        );
    }
}

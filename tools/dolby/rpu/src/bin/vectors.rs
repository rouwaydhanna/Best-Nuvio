// What tests/film_rpu.sh holds src/film_rpu.c against: Dolby Vision data of two-layer
// films, and what quietvoid's own library makes of it (dovi_tool's mode 2, profile 8.1).
//
//   cargo run --release --bin vectors -- OUT FILE...
//
// FILE: RPUs behind start codes, like those in dovi_tool's assets/tests (MIT). To them come
// some made up here, with curves and layers of every shape. OUT: pairs of NAL units, the
// old and the new, each behind its length (16 bits, low byte first); a new one of length 0
// is one that can't be converted.
use anyhow::Result;
use dolby_vision::rpu::dovi_rpu::DoviRpu;
use dolby_vision::rpu::extension_metadata::blocks::{ExtMetadataBlock, ExtMetadataBlockLevel1};
use dolby_vision::rpu::generate::{GenerateConfig, GenerateProfile};
use dolby_vision::rpu::vdr_dm_data::CmVersion;

struct Dice(u64);
impl Dice {
    fn up_to(&mut self, n: u64) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0 % n
    }
}

fn made_up(dice: &mut Dice) -> Result<DoviRpu> {
    let mut config = GenerateConfig {
        profile: if dice.up_to(3) == 0 { GenerateProfile::Profile81 } else { GenerateProfile::Profile84 },
        length: 1,
        cm_version: if dice.up_to(2) == 0 { CmVersion::V29 } else { CmVersion::V40 },
        ..Default::default()
    };
    config.default_metadata_blocks.push(ExtMetadataBlock::Level1(ExtMetadataBlockLevel1 {
        min_pq: dice.up_to(60) as u16,
        max_pq: 2100 + dice.up_to(1900) as u16,
        avg_pq: 820 + dice.up_to(900) as u16,
    }));
    let mut rpu = match config.profile {
        GenerateProfile::Profile84 => DoviRpu::profile84_config(&config)?,
        _ => DoviRpu::profile81_config(&config)?,
    };
    rpu.convert_with_mode(1)?; // a second layer that adds nothing
    let full = dice.up_to(3) > 0;
    let denom = 13 + dice.up_to(11);
    rpu.header.coefficient_log2_denom = denom;
    rpu.header.coefficient_log2_denom_length = denom as u32;
    let part = 1u64 << denom;
    if let Some(m) = rpu.rpu_data_mapping.as_mut() {
        for c in m.curves.iter_mut() {
            if let Some(p) = c.polynomial.as_mut() {
                for piece in 0..p.poly_order_minus1.len() {
                    p.poly_order_minus1[piece] = dice.up_to(2);
                    let n = p.poly_order_minus1[piece] as usize + 2;
                    p.poly_coef_int[piece].clear();
                    p.poly_coef[piece].clear();
                    for _ in 0..n {
                        p.poly_coef_int[piece].push(dice.up_to(200) as i64 - 100);
                        p.poly_coef[piece].push(dice.up_to(part));
                    }
                }
                p.linear_interp_flag = vec![false; p.poly_order_minus1.len()];
            }
            if let Some(m) = c.mmr.as_mut() {
                for piece in 0..m.mmr_constant.len() {
                    m.mmr_constant[piece] = dice.up_to(part);
                    for order in m.mmr_coef[piece].iter_mut() {
                        for v in order.iter_mut() {
                            *v = dice.up_to(part);
                        }
                    }
                }
            }
        }
        if let (true, Some(n)) = (full, m.nlq.as_mut()) {
            for i in 0..3 {
                n.nlq_offset[i] = dice.up_to(513) as u16;
                n.vdr_in_max_int[i] = dice.up_to(3);
                n.vdr_in_max[i] = dice.up_to(part);
                n.linear_deadzone_slope_int[i] = dice.up_to(3000);
                n.linear_deadzone_slope[i] = dice.up_to(part);
                n.linear_deadzone_threshold_int[i] = dice.up_to(9);
                n.linear_deadzone_threshold[i] = dice.up_to(part);
            }
        }
    }
    Ok(rpu)
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let mut all: Vec<Vec<u8>> = Vec::new();
    for name in &args[2..] {
        let b = std::fs::read(name)?;
        let mut at: Vec<usize> = (0..b.len().saturating_sub(4))
            .filter(|&i| b[i..].starts_with(&[0, 0, 1, 0x7c]) || b[i..].starts_with(&[0, 0, 1, 0x19]))
            .map(|i| i + 3)
            .collect();
        if at.is_empty() {
            at.push(0);
        }
        for (k, &from) in at.iter().enumerate() {
            let mut to = if k + 1 < at.len() { at[k + 1] - 3 } else { b.len() };
            while k + 1 < at.len() && to > from && b[to - 1] == 0 {
                to -= 1;
            }
            let mut nal = b[from..to].to_vec();
            if nal[0] == 0x19 {
                nal.splice(0..0, [0x7c, 1]);
            }
            all.push(nal);
        }
    }
    let mut dice = Dice(0x5eed_f11a);
    for _ in 0..60 {
        all.push(made_up(&mut dice)?.write_hevc_unspec62_nalu()?);
    }
    let mut out = Vec::new();
    let (mut good, mut bad) = (0, 0);
    for nal in all {
        let new = DoviRpu::parse_unspec62_nalu(&nal)
            .and_then(|mut r| {
                anyhow::ensure!(r.dovi_profile == 7 || r.dovi_profile == 8);
                r.convert_with_mode(2)?;
                r.write_hevc_unspec62_nalu()
            })
            .unwrap_or_default();
        if new.is_empty() { bad += 1 } else { good += 1 }
        for n in [&nal, &new] {
            out.extend((n.len() as u16).to_le_bytes());
            out.extend(n);
        }
    }
    std::fs::write(&args[1], out)?;
    println!("{good} converted, {bad} that can't be");
    Ok(())
}

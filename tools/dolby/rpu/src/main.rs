// The Dolby Vision data of a clip, for tools/dolby/make-clip.py.
//
//   rpu SHOTS OUT     SHOTS: one line a shot, "frames min max avg" (12-bit PQ codes)
//
// OUT gets one HEVC NAL unit (type 62) a frame in the order they are shown, each behind
// its length (32 bits, low byte first). Profile 8.1: an HDR10 picture plus this.
use anyhow::{Context, Result};
use dolby_vision::rpu::extension_metadata::blocks::{
    ExtMetadataBlock, ExtMetadataBlockLevel1, ExtMetadataBlockLevel6,
};
use dolby_vision::rpu::generate::{GenerateConfig, GenerateProfile, VideoShot};

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let (shots_file, out_file) = (args.get(1).context("SHOTS")?, args.get(2).context("OUT")?);
    let mut shots = Vec::new();
    let mut start = 0;
    for line in std::fs::read_to_string(shots_file)?.lines() {
        let n: Vec<u16> = line.split_whitespace().map(|w| w.parse()).collect::<Result<_, _>>()?;
        let duration = n[0] as usize;
        let light = ExtMetadataBlockLevel1 { min_pq: n[1], max_pq: n[2], avg_pq: n[3] };
        shots.push(VideoShot {
            start,
            duration,
            metadata_blocks: vec![ExtMetadataBlock::Level1(light)],
            ..Default::default()
        });
        start += duration;
    }
    let config = GenerateConfig {
        profile: GenerateProfile::Profile81,
        length: start,
        level6: Some(ExtMetadataBlockLevel6 {
            max_display_mastering_luminance: 1000,
            min_display_mastering_luminance: 1,
            max_content_light_level: 1000,
            max_frame_average_light_level: 100,
        }),
        shots,
        ..Default::default()
    };
    let mut out = Vec::new();
    for rpu in config.generate_rpu_list()? {
        let nal = rpu.write_hevc_unspec62_nalu()?;
        out.extend((nal.len() as u32).to_le_bytes());
        out.extend(nal);
    }
    std::fs::write(out_file, out)?;
    Ok(())
}

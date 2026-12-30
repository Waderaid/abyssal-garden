# Audio Credits — Abyssal Garden Quest 3 VR (Spatial Atmos Edition)

All real-world ocean, hydrophone, whale, bubble, reef, surf, and submerged pier recordings bundled in this app are **Public Domain** or **CC0 / Public Domain Mark 1.0** works. They are processed into seamless 48 kHz stems and a 6-channel 5.1 Dolby Digital Plus (`E-AC-3`) surround bed by [`tools/build_atmos_assets.py`](tools/build_atmos_assets.py).

| Bundled Asset | Source Recording | Author / Agency | License | Source URL |
|---|---|---|---|---|
| `ocean_deep_bed.ogg` | *Platania, Crete, underwater* (`1618underjetty.ogg`) | Radio Aporee contributors | Public Domain Mark 1.0 | https://archive.org/details/aporee_44373_50462 |
| `ocean_surround_bed.ogg` | *Mäebe, Saare County, Estonia, sea hydrophone* (`veskikivibeachunder.mp3`) | Radio Aporee contributors | Public Domain Mark 1.0 | https://archive.org/details/aporee_61134_70282 |
| `reef_hydrophone.ogg` | *Underwater Kakan, Croatia* (`791eHYKAKANCthuluhydrophonewaterrecording2105230396.mp3`) | Radio Aporee contributors | Public Domain Mark 1.0 | https://archive.org/details/aporee_53720_61407 |
| `ocean_surface_waves.ogg` | *Rolling surf onto the beach at Tybee Island* (`WATRSurfOceanWavesSurfBeachRollingsurfontothebeachatTybeeIsland.mp3`) | Radio Aporee contributors | Public Domain Mark 1.0 | https://archive.org/details/aporee_69842_81323 |
| `bubbles_underwater.ogg` | *Bubbles sound effects* (`fbrj1-nmycb.mp3`) / *SFX underwater like* (`766536__sadiquecat__sfx-underwater-like.mp3`) | Internet Archive Public Domain / CC0 | Public Domain / CC0 | https://archive.org/details/bubblessoundeffects |
| `shipwreck_creak.ogg` | *Šventoji, Lithuania, old pier underwater* (`sventojihydro07251114.mp3`) | Radio Aporee contributors | Public Domain Mark 1.0 | https://archive.org/details/aporee_64887_74935 |
| `water_rush_swim.ogg` | *Middle Mill Weir Underwater* (`hydropwier.ogg`) | Radio Aporee contributors | Public Domain Mark 1.0 | https://archive.org/details/aporee_30821_35445 |
| `whale_humpback.ogg` | *Alaskan Humpback Whale vocalizations* (`humpback.ogg`) | U.S. National Park Service / NOAA (via cetace.info) | Public Domain (U.S. Federal Gov.) | https://www.cetace.info/en/sonotheque-des-cetaces/ |
| `whale_blue.ogg` | *Blue Whale song* (`blue_whale.ogg`) | NOAA (via cetace.info) | Public Domain (U.S. Federal Gov.) | https://www.cetace.info/en/sonotheque-des-cetaces/ |
| `whale_52hz.ogg` | *52 Hz Whale recording* (`52hz_whale.wav`) | NOAA / WHOI (via cetace.info) | Public Domain (U.S. Federal Gov.) | https://www.cetace.info/en/sonotheque-des-cetaces/ |
| `abyssal_ocean_ddp.mp4` | 6-ch 5.1 E-AC-3 (640 kbps, 48 kHz) mix of the above deep sea, reef, surface wave, and whale stems | Built by `tools/build_atmos_assets.py` | Public Domain / CC0 | See stems above |

## Note on Dolby Atmos / E-AC-3 JOC vs. ADM BWF

- On Meta Quest 3, the app delivers **real-time head-tracked 7.1.4 Spatial Atmos rendering** (12-channel bed with 4 overhead height channels + 6DoF 3D object spatialization anchored to Abyssal Garden landmarks) directly through Oboe/AAudio HRTF binaural rendering and Android/Horizon OS `Spatializer` (`CHANNEL_OUT_7POINT1POINT4`).
- The app also includes a genuine **Dolby Digital Plus (5.1 `E-AC-3`, 640 kbps)** stream (`abyssal_ocean_ddp.mp4`) played via Media3 `ExoPlayer` and probes Quest 3 hardware codecs (`audio/eac3-joc` and `audio/eac3`).
- Producing a *certified commercial* Dolby Atmos `E-AC-3 JOC` bitstream requires Dolby's proprietary HMAC key / Dolby Encoding Engine. To support mastering pipelines, `tools/build_atmos_assets.py --export-adm <path.wav>` exports an **ITU-R BS.2076 ADM BWF** 12-channel 7.1.4 master file containing proper `chna` and `axml` metadata ready for Dolby Media Encoder or compatible Atmos renderers.

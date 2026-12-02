# libzune: source and documentation index

Generated from the current checkout by `node tools/update-toc.mjs`.
Run `node tools/update-toc.mjs --check` to detect stale references.
Node.js is needed only to regenerate this document, not to build or use libzune.

The public API is [include/zune.h](../include/zune.h). This index covers every
ordinary C function definition in `src/*.c` and private definitions in `src/*.h` and `src/hd/*.h`,
including static helpers and both platform/FFmpeg conditional branches.
Definitions under inactive build conditions are indexed, not a promise that
every symbol is present in every compiled library. Authentication values are
never read or reproduced by the generator. Tool and test functions are listed
separately below. Source links point to definition starts; header links carry
complete public signatures and their contracts.

## Start here

- [README](../README.md): build, integration and the Rebellion API.
- [Buildable examples](../examples/README.md): standalone public-API clients and software-only checks.
- [API reference](API_REFERENCE.md): every public signature, ownership, status codes and implementation limits.
- [Public authentication setup](PUBLIC_CREDENTIALS.md): embedded-header and external-file behavior.
- [Wire capture findings](WIRE_CAPTURE_FINDINGS.md): observed Windows-client protocol behavior.
- [Linux testing](LINUX_TESTING.md): hardware findings and test workflow.
- [Artist reuse](ARTIST_REUSE.md): `zune_forge_artist` reuses a live matching artist;
  failed inventory reads do not justify creating one, and existing duplicates are not deleted.
- [HD artist-content C API](HD_ARTWORK_API.md): reusable native USB content API, callbacks, examples and hardening handoff.
- [HD artwork research](HD_ARTWORK_RESEARCH.md): artist-background identity, USB tunnel evidence and experimental hardware gates.
- [How HD artwork travels over USB](HD_ARTWORK_TRANSPORT.md): native local HTTP responder, protocol layers, image roles and current limits.
- [Metadata probe](METADATA_PROBE.md): native/fallback tags and disc/year behavior.
- [Video titles](VIDEO_TITLES.md): independent display titles and wire filenames.
- [Spoken-media integration](SPOKEN_MEDIA.md): podcast APIs, identity, covers, CLI testing and audiobook limits.
- [Spoken-media research](SPOKEN_MEDIA_RESEARCH.md): capture evidence, Classic hardware gates and audiobook protocol leads.
- [Podcast listening-state investigation](SPOKEN_MEDIA_RESEARCH.md#podcast-listening-state-investigation-2026-10-09): candidate bookmark/played fields, read-only HD baseline and retention validation gates.
- [Vendor property catalog](ZUNE_VENDOR_PROPERTIES.md): metadata hex codes, types and evidence boundaries.

The macOS DriverKit backend is included in this repository. The corresponding
`ZuneUSBDriver` extension implementation belongs to the consuming macOS project;
there is no `Driver/` source tree here. Linux uses the libusb backend.

## Public API

130 declarations in `include/zune.h`. Consult the linked header for
ownership, return values and threading requirements before calling an operation.

| Function | Declaration | Implementation |
|---|---|---|
| `zune_hd_art_validate()` | [include/zune.h:126](../include/zune.h#L126) | [src/hd_artwork.c:80](../src/hd_artwork.c#L80) |
| `zune_hd_art_serve()` | [include/zune.h:137](../include/zune.h#L137) | [src/hd_artwork.c:302](../src/hd_artwork.c#L302) |
| `zune_hd_art_serve_with()` | [include/zune.h:156](../include/zune.h#L156) | [src/hd_artwork.c:310](../src/hd_artwork.c#L310) |
| `zune_hd_art_ensure_artist()` | [include/zune.h:170](../include/zune.h#L170) | [src/hd_artwork.c:557](../src/hd_artwork.c#L557) |
| `zune_hd_art_inspect_artist()` | [include/zune.h:198](../include/zune.h#L198) | [src/hd_artwork.c:738](../src/hd_artwork.c#L738) |
| `zune_hd_art_enroll_artist()` | [include/zune.h:207](../include/zune.h#L207) | [src/hd_artwork.c:780](../src/hd_artwork.c#L780) |
| `zune_hd_art_reindex()` | [include/zune.h:215](../include/zune.h#L215) | [src/hd_artwork.c:843](../src/hd_artwork.c#L843) |
| `zune_hd_art_replace_plan()` | [include/zune.h:245](../include/zune.h#L245) | [src/hd_artwork.c:968](../src/hd_artwork.c#L968) |
| `zune_hd_art_free_plan()` | [include/zune.h:248](../include/zune.h#L248) | [src/hd_artwork.c:1003](../src/hd_artwork.c#L1003) |
| `zune_hd_art_read_plan()` | [include/zune.h:251](../include/zune.h#L251) | [src/hd_artwork.c:1005](../src/hd_artwork.c#L1005) |
| `zune_hd_art_replace_run()` | [include/zune.h:266](../include/zune.h#L266) | [src/hd_artwork.c:1020](../src/hd_artwork.c#L1020) |
| `zune_hd_art_list_artists()` | [include/zune.h:283](../include/zune.h#L283) | [src/hd_artwork.c:937](../src/hd_artwork.c#L937) |
| `zune_hd_art_free_artists()` | [include/zune.h:285](../include/zune.h#L285) | [src/hd_artwork.c:966](../src/hd_artwork.c#L966) |
| `zune_hd_art_replace_plan_many()` | [include/zune.h:299](../include/zune.h#L299) | [src/hd_artwork.c:985](../src/hd_artwork.c#L985) |
| `zune_hd_art_replace_run_many()` | [include/zune.h:317](../include/zune.h#L317) | [src/hd_artwork.c:1035](../src/hd_artwork.c#L1035) |
| `zune_dossier()` | [include/zune.h:329](../include/zune.h#L329) | [src/device.c:37](../src/device.c#L37) |
| `zune_wiretap()` | [include/zune.h:352](../include/zune.h#L352) | [src/wiretap.c:42](../src/wiretap.c#L42) |
| `zune_set_chatter()` | [include/zune.h:357](../include/zune.h#L357) | [src/wiretap.c:35](../src/wiretap.c#L35) |
| `zune_breach()` | [include/zune.h:386](../include/zune.h#L386) | [src/device.c:251](../src/device.c#L251) |
| `zune_sever()` | [include/zune.h:391](../include/zune.h#L391) | [src/device.c:291](../src/device.c#L291) |
| `zune_go_dark()` | [include/zune.h:397](../include/zune.h#L397) | [src/device.c:313](../src/device.c#L313) |
| `zune_get_name()` | [include/zune.h:401](../include/zune.h#L401) | [src/device.c:319](../src/device.c#L319) |
| `zune_get_model()` | [include/zune.h:402](../include/zune.h#L402) | [src/device.c:323](../src/device.c#L323) |
| `zune_get_serial()` | [include/zune.h:403](../include/zune.h#L403) | [src/device.c:327](../src/device.c#L327) |
| `zune_get_battery()` | [include/zune.h:404](../include/zune.h#L404) | [src/device.c:331](../src/device.c#L331) |
| `zune_get_capacity()` | [include/zune.h:405](../include/zune.h#L405) | [src/device.c:335](../src/device.c#L335) |
| `zune_get_headroom()` | [include/zune.h:406](../include/zune.h#L406) | [src/device.c:339](../src/device.c#L339) |
| `zune_refresh_storage()` | [include/zune.h:412](../include/zune.h#L412) | [src/device.c:348](../src/device.c#L348) |
| `zune_identify()` | [include/zune.h:413](../include/zune.h#L413) | [src/device.c:366](../src/device.c#L366) |
| `zune_get_family()` | [include/zune.h:418](../include/zune.h#L418) | [src/device.c:397](../src/device.c#L397) |
| `zune_is_hdd()` | [include/zune.h:422](../include/zune.h#L422) | [src/device.c:408](../src/device.c#L408) |
| `zune_rename()` | [include/zune.h:425](../include/zune.h#L425) | [src/device.c:559](../src/device.c#L559) |
| `zune_is_live()` | [include/zune.h:429](../include/zune.h#L429) | [src/device.c:416](../src/device.c#L416) |
| `zune_abort()` | [include/zune.h:433](../include/zune.h#L433) | [src/device.c:506](../src/device.c#L506) |
| `zune_is_aborted()` | [include/zune.h:436](../include/zune.h#L436) | [src/device.c:510](../src/device.c#L510) |
| `zune_clear_abort()` | [include/zune.h:439](../include/zune.h#L439) | [src/device.c:514](../src/device.c#L514) |
| `zune_autopsy()` | [include/zune.h:446](../include/zune.h#L446) | [src/device.c:520](../src/device.c#L520) |
| `zune_autopsy_name()` | [include/zune.h:449](../include/zune.h#L449) | [src/device.c:524](../src/device.c#L524) |
| `zune_unjam()` | [include/zune.h:454](../include/zune.h#L454) | [src/usb_recovery.c:13](../src/usb_recovery.c#L13) |
| `zune_forge_folder()` | [include/zune.h:458](../include/zune.h#L458) | [src/device.c:425](../src/device.c#L425) |
| `zune_get_folders()` | [include/zune.h:466](../include/zune.h#L466) | [src/device.c:437](../src/device.c#L437) |
| `zune_free_folders()` | [include/zune.h:467](../include/zune.h#L467) | [src/device.c:498](../src/device.c#L498) |
| `zune_get_tracks()` | [include/zune.h:488](../include/zune.h#L488) | [src/track.c:48](../src/track.c#L48) |
| `zune_free_tracks()` | [include/zune.h:489](../include/zune.h#L489) | [src/track.c:171](../src/track.c#L171) |
| `zune_smuggle_track()` | [include/zune.h:495](../include/zune.h#L495) | [src/track.c:283](../src/track.c#L283) |
| `zune_smuggle_track_tagged()` | [include/zune.h:499](../include/zune.h#L499) | [src/track.c:302](../src/track.c#L302) |
| `zune_purge_track()` | [include/zune.h:506](../include/zune.h#L506) | [src/track.c:359](../src/track.c#L359) |
| `zune_extract_track()` | [include/zune.h:509](../include/zune.h#L509) | [src/track.c:377](../src/track.c#L377) |
| `zune_get_track_state()` | [include/zune.h:517](../include/zune.h#L517) | [src/track.c:461](../src/track.c#L461) |
| `zune_set_track_state()` | [include/zune.h:524](../include/zune.h#L524) | [src/track.c:504](../src/track.c#L504) |
| `zune_verify()` | [include/zune.h:532](../include/zune.h#L532) | [src/track.c:395](../src/track.c#L395) |
| `zune_rename_item()` | [include/zune.h:539](../include/zune.h#L539) | [src/finalize.c:54](../src/finalize.c#L54) |
| `zune_sync_notify()` | [include/zune.h:556](../include/zune.h#L556) | [src/finalize.c:91](../src/finalize.c#L91) |
| `zune_open_vault()` | [include/zune.h:571](../include/zune.h#L571) | [src/vault.c:52](../src/vault.c#L52) |
| `zune_seal_vault()` | [include/zune.h:577](../include/zune.h#L577) | [src/vault.c:114](../src/vault.c#L114) |
| `zune_probe_object()` | [include/zune.h:583](../include/zune.h#L583) | [src/track.c:542](../src/track.c#L542) |
| `zune_probe_object_named()` | [include/zune.h:587](../include/zune.h#L587) | [src/track.c:550](../src/track.c#L550) |
| `zune_get_item_refs()` | [include/zune.h:593](../include/zune.h#L593) | [src/track.c:572](../src/track.c#L572) |
| `zune_find_track()` | [include/zune.h:603](../include/zune.h#L603) | [src/search.c:14](../src/search.c#L14) |
| `zune_find_video()` | [include/zune.h:610](../include/zune.h#L610) | [src/search.c:40](../src/search.c#L40) |
| `zune_find_photo()` | [include/zune.h:614](../include/zune.h#L614) | [src/search.c:57](../src/search.c#L57) |
| `zune_get_videos()` | [include/zune.h:639](../include/zune.h#L639) | [src/video.c:221](../src/video.c#L221) |
| `zune_free_videos()` | [include/zune.h:640](../include/zune.h#L640) | [src/video.c:340](../src/video.c#L340) |
| `zune_smuggle_video_named()` | [include/zune.h:658](../include/zune.h#L658) | [src/video.c:350](../src/video.c#L350) |
| `zune_smuggle_movie()` | [include/zune.h:673](../include/zune.h#L673) | [src/video.c:395](../src/video.c#L395) |
| `zune_get_series_info()` | [include/zune.h:681](../include/zune.h#L681) | [src/video.c:419](../src/video.c#L419) |
| `zune_smuggle_episode()` | [include/zune.h:688](../include/zune.h#L688) | [src/video.c:473](../src/video.c#L473) |
| `zune_smuggle_clip()` | [include/zune.h:696](../include/zune.h#L696) | [src/video.c:518](../src/video.c#L518) |
| `zune_smuggle_other()` | [include/zune.h:702](../include/zune.h#L702) | [src/video.c:542](../src/video.c#L542) |
| `zune_purge_video()` | [include/zune.h:708](../include/zune.h#L708) | [src/video.c:565](../src/video.c#L565) |
| `zune_extract_video()` | [include/zune.h:711](../include/zune.h#L711) | [src/video.c:582](../src/video.c#L582) |
| `zune_get_photos()` | [include/zune.h:730](../include/zune.h#L730) | [src/photo.c:139](../src/photo.c#L139) |
| `zune_free_photos()` | [include/zune.h:731](../include/zune.h#L731) | [src/photo.c:215](../src/photo.c#L215) |
| `zune_get_dimensions()` | [include/zune.h:735](../include/zune.h#L735) | [src/photo.c:222](../src/photo.c#L222) |
| `zune_get_photo_albums()` | [include/zune.h:739](../include/zune.h#L739) | [src/photo.c:260](../src/photo.c#L260) |
| `zune_free_photo_albums()` | [include/zune.h:742](../include/zune.h#L742) | [src/photo.c:314](../src/photo.c#L314) |
| `zune_arm_photo()` | [include/zune.h:747](../include/zune.h#L747) | [src/photo.c:331](../src/photo.c#L331) |
| `zune_smuggle_photo()` | [include/zune.h:752](../include/zune.h#L752) | [src/photo.c:374](../src/photo.c#L374) |
| `zune_purge_photo()` | [include/zune.h:756](../include/zune.h#L756) | [src/photo.c:497](../src/photo.c#L497) |
| `zune_extract_photo()` | [include/zune.h:759](../include/zune.h#L759) | [src/photo.c:514](../src/photo.c#L514) |
| `zune_get_playlists()` | [include/zune.h:772](../include/zune.h#L772) | [src/playlist.c:13](../src/playlist.c#L13) |
| `zune_free_playlists()` | [include/zune.h:773](../include/zune.h#L773) | [src/playlist.c:98](../src/playlist.c#L98) |
| `zune_forge_playlist()` | [include/zune.h:776](../include/zune.h#L776) | [src/playlist.c:125](../src/playlist.c#L125) |
| `zune_rewire_playlist()` | [include/zune.h:780](../include/zune.h#L780) | [src/playlist.c:199](../src/playlist.c#L199) |
| `zune_purge_playlist()` | [include/zune.h:785](../include/zune.h#L785) | [src/playlist.c:230](../src/playlist.c#L230) |
| `zune_forge_album()` | [include/zune.h:796](../include/zune.h#L796) | [src/album.c:45](../src/album.c#L45) |
| `zune_rewire_album()` | [include/zune.h:805](../include/zune.h#L805) | [src/album.c:163](../src/album.c#L163) |
| `zune_forge_artist()` | [include/zune.h:815](../include/zune.h#L815) | [src/album.c:278](../src/album.c#L278) |
| `zune_link_artist()` | [include/zune.h:819](../include/zune.h#L819) | [src/album.c:377](../src/album.c#L377) |
| `zune_get_albums()` | [include/zune.h:831](../include/zune.h#L831) | [src/album.c:395](../src/album.c#L395) |
| `zune_get_albums_checked()` | [include/zune.h:836](../include/zune.h#L836) | [src/hd_artwork.c:879](../src/hd_artwork.c#L879) |
| `zune_free_albums()` | [include/zune.h:839](../include/zune.h#L839) | [src/album.c:477](../src/album.c#L477) |
| `zune_get_orphan_tracks()` | [include/zune.h:853](../include/zune.h#L853) | [src/album.c:522](../src/album.c#L522) |
| `zune_rewire_track()` | [include/zune.h:860](../include/zune.h#L860) | [src/album.c:676](../src/album.c#L676) |
| `zune_get_podcast_series()` | [include/zune.h:882](../include/zune.h#L882) | [src/podcast.c:94](../src/podcast.c#L94) |
| `zune_free_podcast_series()` | [include/zune.h:883](../include/zune.h#L883) | [src/podcast.c:85](../src/podcast.c#L85) |
| `zune_get_podcast_episodes()` | [include/zune.h:898](../include/zune.h#L898) | [src/spoken_inventory.c:98](../src/spoken_inventory.c#L98) |
| `zune_free_podcast_episodes()` | [include/zune.h:899](../include/zune.h#L899) | [src/spoken_inventory.c:89](../src/spoken_inventory.c#L89) |
| `zune_get_podcast_episode_sources()` | [include/zune.h:913](../include/zune.h#L913) | [src/podcast.c:522](../src/podcast.c#L522) |
| `zune_free_podcast_episode_sources()` | [include/zune.h:914](../include/zune.h#L914) | [src/podcast.c:515](../src/podcast.c#L515) |
| `zune_get_podcast_states()` | [include/zune.h:934](../include/zune.h#L934) | [src/podcast_state.c:151](../src/podcast_state.c#L151) |
| `zune_free_podcast_states()` | [include/zune.h:935](../include/zune.h#L935) | [src/podcast_state.c:144](../src/podcast_state.c#L144) |
| `zune_forge_podcast_series()` | [include/zune.h:946](../include/zune.h#L946) | [src/podcast.c:277](../src/podcast.c#L277) |
| `zune_smuggle_podcast_episode()` | [include/zune.h:976](../include/zune.h#L976) | [src/podcast.c:331](../src/podcast.c#L331) |
| `zune_find_podcast_episode()` | [include/zune.h:985](../include/zune.h#L985) | [src/podcast.c:430](../src/podcast.c#L430) |
| `zune_get_audiobook_parts()` | [include/zune.h:1000](../include/zune.h#L1000) | [src/spoken_inventory.c:140](../src/spoken_inventory.c#L140) |
| `zune_free_audiobook_parts()` | [include/zune.h:1001](../include/zune.h#L1001) | [src/spoken_inventory.c:131](../src/spoken_inventory.c#L131) |
| `zune_find_audiobook_part()` | [include/zune.h:1014](../include/zune.h#L1014) | [src/audiobook.c:132](../src/audiobook.c#L132) |
| `zune_smuggle_audiobook_part()` | [include/zune.h:1023](../include/zune.h#L1023) | [src/audiobook.c:215](../src/audiobook.c#L215) |
| `zune_brand()` | [include/zune.h:1030](../include/zune.h#L1030) | [src/thumbnail.c:16](../src/thumbnail.c#L16) |
| `zune_get_brand_limits()` | [include/zune.h:1039](../include/zune.h#L1039) | [src/thumbnail.c:91](../src/thumbnail.c#L91) |
| `zune_grab_thumb()` | [include/zune.h:1046](../include/zune.h#L1046) | [src/thumbnail.c:140](../src/thumbnail.c#L140) |
| `zune_grab_photo_thumb()` | [include/zune.h:1052](../include/zune.h#L1052) | [src/thumbnail.c:174](../src/thumbnail.c#L174) |
| `zune_arm_audio()` | [include/zune.h:1061](../include/zune.h#L1061) | [src/transcode.c:51](../src/transcode.c#L51) |
| `zune_retag()` | [include/zune.h:1066](../include/zune.h#L1066) | [src/transcode.c:83](../src/transcode.c#L83) |
| `zune_arm_video()` | [include/zune.h:1071](../include/zune.h#L1071) | [src/transcode.c:235](../src/transcode.c#L235) |
| `zune_arm_episode()` | [include/zune.h:1075](../include/zune.h#L1075) | [src/transcode.c:241](../src/transcode.c#L241) |
| `zune_infiltrate_legacy()` | [include/zune.h:1091](../include/zune.h#L1091) | [src/zmdb.c:880](../src/zmdb.c#L880) |
| `zune_free_library()` | [include/zune.h:1093](../include/zune.h#L1093) | [src/zmdb.c:1305](../src/zmdb.c#L1305) |
| `zune_finalize()` | [include/zune.h:1100](../include/zune.h#L1100) | [src/finalize.c:13](../src/finalize.c#L13) |
| `zune_decode_filename()` | [include/zune.h:1107](../include/zune.h#L1107) | [src/util.c:446](../src/util.c#L446) |
| `zune_snap_thumb()` | [include/zune.h:1115](../include/zune.h#L1115) | [src/util.c:517](../src/util.c#L517) |
| `zune_probe()` | [include/zune.h:1139](../include/zune.h#L1139) | [src/util.c:792](../src/util.c#L792)<br>[src/util.c:882](../src/util.c#L882) |
| `zune_free_metadata()` | [include/zune.h:1140](../include/zune.h#L1140) | [src/util.c:986](../src/util.c#L986) |
| `zune_smuggle_track_ex()` | [include/zune.h:1149](../include/zune.h#L1149) | [src/track.c:323](../src/track.c#L323) |
| `zune_infiltrate()` | [include/zune.h:1196](../include/zune.h#L1196) | [src/zmdb.c:1049](../src/zmdb.c#L1049) |
| `zune_free_scan()` | [include/zune.h:1199](../include/zune.h#L1199) | [src/zmdb.c:1093](../src/zmdb.c#L1093) |
| `zune_dump_raw()` | [include/zune.h:1205](../include/zune.h#L1205) | [src/zmdb.c:1139](../src/zmdb.c#L1139) |
| `zune_infiltrate_deep()` | [include/zune.h:1210](../include/zune.h#L1210) | [src/zmdb.c:1171](../src/zmdb.c#L1171) |
| `zune_get_error()` | [include/zune.h:1220](../include/zune.h#L1220) | [src/device.c:28](../src/device.c#L28) |

## Library definitions

598 function definitions, including conditional alternatives. `public` means
declared in `include/zune.h`; `internal` means a non-static implementation
symbol outside that API; `static` means file-local or header-inline.

### src/album.c

| Function | Scope | Definition |
|---|---|---|
| `zune_artist_index_invalidate()` | internal | [src/album.c:21](../src/album.c#L21) |
| `zune_forge_failed()` | internal | [src/album.c:27](../src/album.c#L27) |
| `zune_forge_album()` | public | [src/album.c:45](../src/album.c#L45) |
| `zune_rewire_album()` | public | [src/album.c:163](../src/album.c#L163) |
| `artist_name_equal()` | static | [src/album.c:218](../src/album.c#L218) |
| `find_artist()` | static | [src/album.c:243](../src/album.c#L243) |
| `artist_index_note_created()` | static | [src/album.c:261](../src/album.c#L261) |
| `zune_forge_artist()` | public | [src/album.c:278](../src/album.c#L278) |
| `zune_link_artist()` | public | [src/album.c:377](../src/album.c#L377) |
| `zune_get_albums()` | public | [src/album.c:395](../src/album.c#L395) |
| `zune_free_albums()` | public | [src/album.c:477](../src/album.c#L477) |
| `orphan_compare_id()` | static | [src/album.c:494](../src/album.c#L494) |
| `orphan_text()` | static | [src/album.c:500](../src/album.c#L500) |
| `orphan_number()` | static | [src/album.c:513](../src/album.c#L513) |
| `zune_get_orphan_tracks()` | public | [src/album.c:522](../src/album.c#L522) |
| `zune_rewire_track()` | public | [src/album.c:676](../src/album.c#L676) |

### src/audiobook.c

| Function | Scope | Definition |
|---|---|---|
| `book_ready()` | static | [src/audiobook.c:6](../src/audiobook.c#L6) |
| `book_text()` | static | [src/audiobook.c:21](../src/audiobook.c#L21) |
| `book_input()` | static | [src/audiobook.c:34](../src/audiobook.c#L34) |
| `book_read_text()` | static | [src/audiobook.c:48](../src/audiobook.c#L48) |
| `book_number()` | static | [src/audiobook.c:64](../src/audiobook.c#L64) |
| `book_inventory()` | static | [src/audiobook.c:79](../src/audiobook.c#L79) |
| `book_folders()` | static | [src/audiobook.c:92](../src/audiobook.c#L92) |
| `zune_find_audiobook_part()` | public | [src/audiobook.c:132](../src/audiobook.c#L132) |
| `zune_smuggle_audiobook_part()` | public | [src/audiobook.c:215](../src/audiobook.c#L215) |

### src/bytes.h

| Function | Scope | Definition |
|---|---|---|
| `zune_le16()` | static | [src/bytes.h:11](../src/bytes.h#L11) |
| `zune_le32()` | static | [src/bytes.h:16](../src/bytes.h#L16) |
| `zune_le64()` | static | [src/bytes.h:21](../src/bytes.h#L21) |
| `zune_put_le16()` | static | [src/bytes.h:26](../src/bytes.h#L26) |
| `zune_put_le32()` | static | [src/bytes.h:32](../src/bytes.h#L32) |
| `zune_put_le64()` | static | [src/bytes.h:38](../src/bytes.h#L38) |

### src/device.c

| Function | Scope | Definition |
|---|---|---|
| `zune_set_error()` | internal | [src/device.c:15](../src/device.c#L15) |
| `zune_clear_error()` | internal | [src/device.c:24](../src/device.c#L24) |
| `zune_get_error()` | public | [src/device.c:28](../src/device.c#L28) |
| `zune_dossier()` | public | [src/device.c:37](../src/device.c#L37) |
| `breach_open()` | static | [src/device.c:47](../src/device.c#L47) |
| `breach_session()` | static | [src/device.c:83](../src/device.c#L83) |
| `breach_auth()` | static | [src/device.c:120](../src/device.c#L120) |
| `breach_identify()` | static | [src/device.c:156](../src/device.c#L156) |
| `breach_storage()` | static | [src/device.c:228](../src/device.c#L228) |
| `zune_breach()` | public | [src/device.c:251](../src/device.c#L251) |
| `zune_sever()` | public | [src/device.c:291](../src/device.c#L291) |
| `zune_go_dark()` | public | [src/device.c:313](../src/device.c#L313) |
| `zune_get_name()` | public | [src/device.c:319](../src/device.c#L319) |
| `zune_get_model()` | public | [src/device.c:323](../src/device.c#L323) |
| `zune_get_serial()` | public | [src/device.c:327](../src/device.c#L327) |
| `zune_get_battery()` | public | [src/device.c:331](../src/device.c#L331) |
| `zune_get_capacity()` | public | [src/device.c:335](../src/device.c#L335) |
| `zune_get_headroom()` | public | [src/device.c:339](../src/device.c#L339) |
| `zune_refresh_storage()` | public | [src/device.c:348](../src/device.c#L348) |
| `zune_identify()` | public | [src/device.c:366](../src/device.c#L366) |
| `zune_get_family()` | public | [src/device.c:397](../src/device.c#L397) |
| `zune_is_hdd()` | public | [src/device.c:408](../src/device.c#L408) |
| `zune_is_live()` | public | [src/device.c:416](../src/device.c#L416) |
| `zune_forge_folder()` | public | [src/device.c:425](../src/device.c#L425) |
| `zune_get_folders()` | public | [src/device.c:437](../src/device.c#L437) |
| `zune_free_folders()` | public | [src/device.c:498](../src/device.c#L498) |
| `zune_abort()` | public | [src/device.c:506](../src/device.c#L506) |
| `zune_is_aborted()` | public | [src/device.c:510](../src/device.c#L510) |
| `zune_clear_abort()` | public | [src/device.c:514](../src/device.c#L514) |
| `zune_autopsy()` | public | [src/device.c:520](../src/device.c#L520) |
| `zune_autopsy_name()` | public | [src/device.c:524](../src/device.c#L524) |
| `zune_rename()` | public | [src/device.c:559](../src/device.c#L559) |

### src/devinfo.c

| Function | Scope | Definition |
|---|---|---|
| `devinfo_skip()` | static | [src/devinfo.c:14](../src/devinfo.c#L14) |
| `devinfo_skip_string()` | static | [src/devinfo.c:21](../src/devinfo.c#L21) |
| `devinfo_skip_u16_array()` | static | [src/devinfo.c:26](../src/devinfo.c#L26) |
| `zune_parse_device_info()` | internal | [src/devinfo.c:45](../src/devinfo.c#L45) |

### src/driverkit_usb.c

| Function | Scope | Definition |
|---|---|---|
| `get_data()` | static | [src/driverkit_usb.c:64](../src/driverkit_usb.c#L64) |
| `driverkit_open()` | static | [src/driverkit_usb.c:71](../src/driverkit_usb.c#L71) |
| `driverkit_close()` | static | [src/driverkit_usb.c:194](../src/driverkit_usb.c#L194) |
| `driverkit_bulk_read()` | static | [src/driverkit_usb.c:221](../src/driverkit_usb.c#L221) |
| `driverkit_bulk_write()` | static | [src/driverkit_usb.c:269](../src/driverkit_usb.c#L269) |
| `driverkit_clear_halt()` | static | [src/driverkit_usb.c:324](../src/driverkit_usb.c#L324) |
| `driverkit_reset()` | static | [src/driverkit_usb.c:354](../src/driverkit_usb.c#L354) |
| `zune_usb_get_backend()` | internal | [src/driverkit_usb.c:392](../src/driverkit_usb.c#L392) |
| `zune_usb_find_device()` | internal | [src/driverkit_usb.c:399](../src/driverkit_usb.c#L399) |

### src/finalize.c

| Function | Scope | Definition |
|---|---|---|
| `zune_finalize()` | public | [src/finalize.c:13](../src/finalize.c#L13) |
| `zune_rename_item()` | public | [src/finalize.c:54](../src/finalize.c#L54) |
| `zune_sync_notify()` | public | [src/finalize.c:91](../src/finalize.c#L91) |

### src/hd_artwork.c

| Function | Scope | Definition |
|---|---|---|
| `hd_guid()` | static | [src/hd_artwork.c:16](../src/hd_artwork.c#L16) |
| `hd_name()` | static | [src/hd_artwork.c:38](../src/hd_artwork.c#L38) |
| `hd_sink_emit()` | static | [src/hd_artwork.c:46](../src/hd_artwork.c#L46) |
| `hd_prepare()` | static | [src/hd_artwork.c:50](../src/hd_artwork.c#L50) |
| `zune_hd_art_validate()` | public | [src/hd_artwork.c:80](../src/hd_artwork.c#L80) |
| `hd_progress()` | static | [src/hd_artwork.c:111](../src/hd_artwork.c#L111) |
| `hd_public_emit()` | static | [src/hd_artwork.c:125](../src/hd_artwork.c#L125) |
| `hd_public_ready()` | static | [src/hd_artwork.c:130](../src/hd_artwork.c#L130) |
| `hd_complete()` | static | [src/hd_artwork.c:147](../src/hd_artwork.c#L147) |
| `hd_log_requests()` | static | [src/hd_artwork.c:191](../src/hd_artwork.c#L191) |
| `hd_public_packet()` | static | [src/hd_artwork.c:207](../src/hd_artwork.c#L207) |
| `hd_reply_text()` | static | [src/hd_artwork.c:216](../src/hd_artwork.c#L216) |
| `hd_log_control()` | static | [src/hd_artwork.c:228](../src/hd_artwork.c#L228) |
| `hd_public_tick()` | static | [src/hd_artwork.c:241](../src/hd_artwork.c#L241) |
| `hd_pause()` | static | [src/hd_artwork.c:266](../src/hd_artwork.c#L266) |
| `hd_other_result()` | static | [src/hd_artwork.c:280](../src/hd_artwork.c#L280) |
| `zune_hd_art_serve()` | public | [src/hd_artwork.c:302](../src/hd_artwork.c#L302) |
| `zune_hd_art_serve_with()` | public | [src/hd_artwork.c:310](../src/hd_artwork.c#L310) |
| `hd_equal_name()` | static | [src/hd_artwork.c:454](../src/hd_artwork.c#L454) |
| `hd_read_name()` | static | [src/hd_artwork.c:472](../src/hd_artwork.c#L472) |
| `hd_name_wire()` | static | [src/hd_artwork.c:488](../src/hd_artwork.c#L488) |
| `hd_prop()` | static | [src/hd_artwork.c:507](../src/hd_artwork.c#L507) |
| `hd_artist_read()` | static | [src/hd_artwork.c:515](../src/hd_artwork.c#L515) |
| `hd_artist_parent()` | static | [src/hd_artwork.c:527](../src/hd_artwork.c#L527) |
| `zune_hd_art_ensure_artist()` | public | [src/hd_artwork.c:557](../src/hd_artwork.c#L557) |
| `hd_snapshot_export()` | static | [src/hd_artwork.c:672](../src/hd_artwork.c#L672) |
| `hd_snapshot_import()` | static | [src/hd_artwork.c:681](../src/hd_artwork.c#L681) |
| `hd_existing_ready()` | static | [src/hd_artwork.c:696](../src/hd_artwork.c#L696) |
| `hd_existing_failure()` | static | [src/hd_artwork.c:704](../src/hd_artwork.c#L704) |
| `hd_existing_inventory_ex()` | static | [src/hd_artwork.c:712](../src/hd_artwork.c#L712) |
| `hd_existing_inventory()` | static | [src/hd_artwork.c:732](../src/hd_artwork.c#L732) |
| `zune_hd_art_inspect_artist()` | public | [src/hd_artwork.c:738](../src/hd_artwork.c#L738) |
| `hd_enroll_write_allowed()` | static | [src/hd_artwork.c:774](../src/hd_artwork.c#L774) |
| `zune_hd_art_enroll_artist()` | public | [src/hd_artwork.c:780](../src/hd_artwork.c#L780) |
| `zune_hd_art_reindex()` | public | [src/hd_artwork.c:843](../src/hd_artwork.c#L843) |
| `zune_get_albums_checked()` | public | [src/hd_artwork.c:879](../src/hd_artwork.c#L879) |
| `zune_hd_art_list_artists()` | public | [src/hd_artwork.c:937](../src/hd_artwork.c#L937) |
| `zune_hd_art_free_artists()` | public | [src/hd_artwork.c:966](../src/hd_artwork.c#L966) |
| `zune_hd_art_replace_plan()` | public | [src/hd_artwork.c:968](../src/hd_artwork.c#L968) |
| `zune_hd_art_replace_plan_many()` | public | [src/hd_artwork.c:985](../src/hd_artwork.c#L985) |
| `zune_hd_art_free_plan()` | public | [src/hd_artwork.c:1003](../src/hd_artwork.c#L1003) |
| `zune_hd_art_read_plan()` | public | [src/hd_artwork.c:1005](../src/hd_artwork.c#L1005) |
| `zune_hd_art_replace_run()` | public | [src/hd_artwork.c:1020](../src/hd_artwork.c#L1020) |
| `zune_hd_art_replace_run_many()` | public | [src/hd_artwork.c:1035](../src/hd_artwork.c#L1035) |

### src/mtp.c

| Function | Scope | Definition |
|---|---|---|
| `utf8_to_ucs2_chars()` | static | [src/mtp.c:55](../src/mtp.c#L55) |
| `ucs2_char_to_utf8()` | static | [src/mtp.c:150](../src/mtp.c#L150) |
| `mtp_string_to_ucs2()` | internal | [src/mtp.c:167](../src/mtp.c#L167) |
| `mtp_ucs2_to_string()` | internal | [src/mtp.c:233](../src/mtp.c#L233) |
| `mtp_read_string()` | static | [src/mtp.c:294](../src/mtp.c#L294) |
| `mtp_get_storage_ids()` | internal | [src/mtp.c:321](../src/mtp.c#L321) |
| `mtp_get_storage_info()` | internal | [src/mtp.c:379](../src/mtp.c#L379) |
| `mtp_free_storage_info()` | internal | [src/mtp.c:439](../src/mtp.c#L439) |
| `mtp_get_object_handles()` | internal | [src/mtp.c:452](../src/mtp.c#L452) |
| `mtp_get_object_info()` | internal | [src/mtp.c:518](../src/mtp.c#L518) |
| `mtp_free_object_info()` | internal | [src/mtp.c:594](../src/mtp.c#L594) |
| `drop_reply()` | static | [src/mtp.c:603](../src/mtp.c#L603) |
| `mtp_get_object()` | internal | [src/mtp.c:612](../src/mtp.c#L612) |
| `mtp_get_object_to_file()` | internal | [src/mtp.c:638](../src/mtp.c#L638) |
| `mtp_pack_object_info()` | static | [src/mtp.c:684](../src/mtp.c#L684) |
| `mtp_send_object_info()` | internal | [src/mtp.c:740](../src/mtp.c#L740) |
| `mtp_send_object()` | internal | [src/mtp.c:803](../src/mtp.c#L803) |
| `mtp_send_object_from_fd()` | internal | [src/mtp.c:822](../src/mtp.c#L822) |
| `mtp_send_object_from_file()` | internal | [src/mtp.c:838](../src/mtp.c#L838) |
| `mtp_delete_object()` | internal | [src/mtp.c:851](../src/mtp.c#L851) |
| `mtp_get_object_prop_value()` | internal | [src/mtp.c:884](../src/mtp.c#L884) |
| `mtp_set_object_prop_value_u16()` | internal | [src/mtp.c:914](../src/mtp.c#L914) |
| `mtp_set_object_prop_value_u32()` | internal | [src/mtp.c:943](../src/mtp.c#L943) |
| `mtp_set_object_prop_value_str()` | internal | [src/mtp.c:972](../src/mtp.c#L972) |
| `mtp_set_object_prop_value_ucs2()` | internal | [src/mtp.c:1007](../src/mtp.c#L1007) |
| `mtp_get_object_prop_list()` | internal | [src/mtp.c:1059](../src/mtp.c#L1059) |
| `mtp_get_object_references()` | internal | [src/mtp.c:1097](../src/mtp.c#L1097) |
| `mtp_set_object_references()` | internal | [src/mtp.c:1159](../src/mtp.c#L1159) |
| `mtp_create_folder()` | internal | [src/mtp.c:1209](../src/mtp.c#L1209) |
| `mtp_get_representative_sample()` | internal | [src/mtp.c:1242](../src/mtp.c#L1242) |
| `mtp_send_representative_sample()` | internal | [src/mtp.c:1289](../src/mtp.c#L1289) |
| `mtp_pack_prop_list()` | static | [src/mtp.c:1365](../src/mtp.c#L1365) |
| `mtp_send_object_prop_list()` | internal | [src/mtp.c:1527](../src/mtp.c#L1527) |
| `mtp_set_object_prop_list()` | internal | [src/mtp.c:1595](../src/mtp.c#L1595) |
| `mtp_get_props_supported()` | internal | [src/mtp.c:1632](../src/mtp.c#L1632) |
| `mtp_get_prop_desc()` | internal | [src/mtp.c:1704](../src/mtp.c#L1704) |
| `mtp_vendor_operation()` | internal | [src/mtp.c:1744](../src/mtp.c#L1744) |

### src/mtp.h

| Function | Scope | Definition |
|---|---|---|
| `mtp_read_string_prop()` | static | [src/mtp.h:597](../src/mtp.h#L597) |
| `mtp_prop_desc_writable()` | static | [src/mtp.h:615](../src/mtp.h#L615) |

### src/mtp_text.h

| Function | Scope | Definition |
|---|---|---|
| `mtp_text_to_array()` | static | [src/mtp_text.h:11](../src/mtp_text.h#L11) |
| `mtp_array_to_text()` | static | [src/mtp_text.h:52](../src/mtp_text.h#L52) |

### src/mtpz.c

| Function | Scope | Definition |
|---|---|---|
| `mtpz_wipe()` | static | [src/mtpz.c:62](../src/mtpz.c#L62) |
| `mtpz_alloc()` | static | [src/mtpz.c:74](../src/mtpz.c#L74) |
| `fgets_strip()` | static | [src/mtpz.c:86](../src/mtpz.c#L86) |
| `hex_to_bytes()` | static | [src/mtpz.c:108](../src/mtpz.c#L108) |
| `mtpz_release_keys()` | static | [src/mtpz.c:132](../src/mtpz.c#L132) |
| `mtpz_load_embedded_keys()` | static | [src/mtpz.c:150](../src/mtpz.c#L150) |
| `mtpz_load_keys_from_file()` | static | [src/mtpz.c:186](../src/mtpz.c#L186) |
| `mtpz_load_keys_now()` | static | [src/mtpz.c:270](../src/mtpz.c#L270) |
| `mtpz_load_keys()` | internal | [src/mtpz.c:291](../src/mtpz.c#L291) |
| `mtpz_free_keys()` | internal | [src/mtpz.c:301](../src/mtpz.c#L301) |
| `mtpz_keys_available()` | internal | [src/mtpz.c:309](../src/mtpz.c#L309) |
| `mtpz_gcrypt_setup()` | static | [src/mtpz.c:322](../src/mtpz.c#L322) |
| `mtpz_init_gcrypt()` | internal | [src/mtpz.c:336](../src/mtpz.c#L336) |
| `mtpz_bswap32()` | static | [src/mtpz.c:346](../src/mtpz.c#L346) |
| `mtpz_rsa_init()` | static | [src/mtpz.c:369](../src/mtpz.c#L369) |
| `mtpz_rsa_free()` | static | [src/mtpz.c:397](../src/mtpz.c#L397) |
| `mtpz_rsa_decrypt()` | static | [src/mtpz.c:404](../src/mtpz.c#L404) |
| `mtpz_rsa_sign()` | static | [src/mtpz.c:443](../src/mtpz.c#L443) |
| `mtpz_hash_init_state()` | static | [src/mtpz.c:463](../src/mtpz.c#L463) |
| `mtpz_hash_reset_state()` | static | [src/mtpz.c:471](../src/mtpz.c#L471) |
| `mtpz_hash_transform_hash()` | static | [src/mtpz.c:487](../src/mtpz.c#L487) |
| `mtpz_hash_finalize_hash()` | static | [src/mtpz.c:527](../src/mtpz.c#L527) |
| `mtpz_hash_custom6A5DC()` | static | [src/mtpz.c:567](../src/mtpz.c#L567) |
| `mtpz_hash_compute_hash()` | static | [src/mtpz.c:597](../src/mtpz.c#L597) |
| `mtpz_hash_f()` | static | [src/mtpz.c:642](../src/mtpz.c#L642) |
| `mtpz_hash_rotate_left()` | static | [src/mtpz.c:653](../src/mtpz.c#L653) |
| `mtpz_encryption_cipher_advanced()` | static | [src/mtpz.c:1184](../src/mtpz.c#L1184) |
| `mtpz_encryption_expand_key()` | static | [src/mtpz.c:1250](../src/mtpz.c#L1250) |
| `mtpz_encryption_expand_key_inner()` | static | [src/mtpz.c:1295](../src/mtpz.c#L1295) |
| `mtpz_encryption_inv_mix_columns()` | static | [src/mtpz.c:1353](../src/mtpz.c#L1353) |
| `mtpz_encryption_decrypt_custom()` | static | [src/mtpz.c:1369](../src/mtpz.c#L1369) |
| `mtpz_encryption_encrypt_custom()` | static | [src/mtpz.c:1442](../src/mtpz.c#L1442) |
| `mtpz_encryption_encrypt_mac()` | static | [src/mtpz.c:1517](../src/mtpz.c#L1517) |
| `mtpz_encode_mtp_string()` | static | [src/mtpz.c:2059](../src/mtpz.c#L2059) |
| `mtpz_handshake()` | internal | [src/mtpz.c:2091](../src/mtpz.c#L2091) |

### src/photo.c

| Function | Scope | Definition |
|---|---|---|
| `zune_free_folder_cache()` | internal | [src/photo.c:25](../src/photo.c#L25) |
| `folder_cache_insert()` | static | [src/photo.c:37](../src/photo.c#L37) |
| `folder_cache_lookup()` | static | [src/photo.c:46](../src/photo.c#L46) |
| `folder_cache_count()` | static | [src/photo.c:54](../src/photo.c#L54) |
| `zune_cache_folder_names()` | internal | [src/photo.c:69](../src/photo.c#L69) |
| `folder_cache_find()` | static | [src/photo.c:105](../src/photo.c#L105) |
| `file_is_jpeg()` | static | [src/photo.c:113](../src/photo.c#L113) |
| `is_picture_format()` | static | [src/photo.c:128](../src/photo.c#L128) |
| `zune_get_photos()` | public | [src/photo.c:139](../src/photo.c#L139) |
| `zune_free_photos()` | public | [src/photo.c:215](../src/photo.c#L215) |
| `zune_get_dimensions()` | public | [src/photo.c:222](../src/photo.c#L222) |
| `zune_get_photo_albums()` | public | [src/photo.c:260](../src/photo.c#L260) |
| `zune_free_photo_albums()` | public | [src/photo.c:314](../src/photo.c#L314) |
| `zune_arm_photo()` | public | [src/photo.c:331](../src/photo.c#L331) |
| `zune_smuggle_photo()` | public | [src/photo.c:374](../src/photo.c#L374) |
| `zune_purge_photo()` | public | [src/photo.c:497](../src/photo.c#L497) |
| `zune_extract_photo()` | public | [src/photo.c:514](../src/photo.c#L514) |

### src/playlist.c

| Function | Scope | Definition |
|---|---|---|
| `zune_get_playlists()` | public | [src/playlist.c:13](../src/playlist.c#L13) |
| `zune_free_playlists()` | public | [src/playlist.c:98](../src/playlist.c#L98) |
| `zune_forge_playlist()` | public | [src/playlist.c:125](../src/playlist.c#L125) |
| `zune_rewire_playlist()` | public | [src/playlist.c:199](../src/playlist.c#L199) |
| `zune_purge_playlist()` | public | [src/playlist.c:230](../src/playlist.c#L230) |

### src/podcast.c

| Function | Scope | Definition |
|---|---|---|
| `podcast_ready()` | static | [src/podcast.c:16](../src/podcast.c#L16) |
| `podcast_text_valid()` | static | [src/podcast.c:24](../src/podcast.c#L24) |
| `podcast_filename_valid()` | static | [src/podcast.c:45](../src/podcast.c#L45) |
| `podcast_read_text()` | static | [src/podcast.c:55](../src/podcast.c#L55) |
| `zune_free_podcast_series()` | public | [src/podcast.c:85](../src/podcast.c#L85) |
| `zune_get_podcast_series()` | public | [src/podcast.c:94](../src/podcast.c#L94) |
| `podcast_preflight()` | static | [src/podcast.c:124](../src/podcast.c#L124) |
| `podcast_date_readback()` | static | [src/podcast.c:142](../src/podcast.c#L142) |
| `podcast_title_filename()` | static | [src/podcast.c:160](../src/podcast.c#L160) |
| `podcast_log_filename()` | static | [src/podcast.c:171](../src/podcast.c#L171) |
| `podcast_verify_properties()` | static | [src/podcast.c:191](../src/podcast.c#L191) |
| `podcast_cleanup()` | static | [src/podcast.c:263](../src/podcast.c#L263) |
| `zune_forge_podcast_series()` | public | [src/podcast.c:277](../src/podcast.c#L277) |
| `podcast_date_valid()` | static | [src/podcast.c:314](../src/podcast.c#L314) |
| `zune_smuggle_podcast_episode()` | public | [src/podcast.c:331](../src/podcast.c#L331) |
| `zune_find_podcast_episode()` | public | [src/podcast.c:430](../src/podcast.c#L430) |
| `podcast_series_by_id()` | static | [src/podcast.c:487](../src/podcast.c#L487) |
| `podcast_series_by_feed()` | static | [src/podcast.c:493](../src/podcast.c#L493) |
| `podcast_source_by_identity()` | static | [src/podcast.c:498](../src/podcast.c#L498) |
| `podcast_source_by_id()` | static | [src/podcast.c:504](../src/podcast.c#L504) |
| `podcast_u32_order()` | static | [src/podcast.c:510](../src/podcast.c#L510) |
| `zune_free_podcast_episode_sources()` | public | [src/podcast.c:515](../src/podcast.c#L515) |
| `zune_get_podcast_episode_sources()` | public | [src/podcast.c:522](../src/podcast.c#L522) |

### src/podcast_state.c

| Function | Scope | Definition |
|---|---|---|
| `state_by_id()` | static | [src/podcast_state.c:14](../src/podcast_state.c#L14) |
| `state_by_offset()` | static | [src/podcast_state.c:19](../src/podcast_state.c#L19) |
| `state_utf8()` | static | [src/podcast_state.c:27](../src/podcast_state.c#L27) |
| `zune_parse_podcast_states()` | internal | [src/podcast_state.c:47](../src/podcast_state.c#L47) |
| `zune_free_podcast_states()` | public | [src/podcast_state.c:144](../src/podcast_state.c#L144) |
| `zune_get_podcast_states()` | public | [src/podcast_state.c:151](../src/podcast_state.c#L151) |

### src/ptp.c

| Function | Scope | Definition |
|---|---|---|
| `ptp_usb_write_timeout()` | static | [src/ptp.c:83](../src/ptp.c#L83) |
| `ptp_usb_write()` | static | [src/ptp.c:102](../src/ptp.c#L102) |
| `ptp_usb_read_timeout()` | static | [src/ptp.c:115](../src/ptp.c#L115) |
| `ptp_usb_read()` | static | [src/ptp.c:132](../src/ptp.c#L132) |
| `ptp_reply_wait_ms()` | static | [src/ptp.c:142](../src/ptp.c#L142) |
| `ptp_now_ms()` | static | [src/ptp.c:151](../src/ptp.c#L151) |
| `ptp_usb_read_wait()` | static | [src/ptp.c:162](../src/ptp.c#L162) |
| `ptp_container_plausible()` | static | [src/ptp.c:194](../src/ptp.c#L194) |
| `ptp_usb_discard()` | static | [src/ptp.c:209](../src/ptp.c#L209) |
| `ptp_read_own()` | static | [src/ptp.c:233](../src/ptp.c#L233) |
| `ptp_cancel_transaction()` | static | [src/ptp.c:295](../src/ptp.c#L295) |
| `ptp_send_command()` | static | [src/ptp.c:360](../src/ptp.c#L360) |
| `ptp_source_bytes()` | static | [src/ptp.c:412](../src/ptp.c#L412) |
| `ptp_send_data()` | static | [src/ptp.c:443](../src/ptp.c#L443) |
| `ptp_recv_data()` | static | [src/ptp.c:661](../src/ptp.c#L661) |
| `ptp_recv_response_timeout()` | static | [src/ptp.c:858](../src/ptp.c#L858) |
| `ptp_recv_response()` | static | [src/ptp.c:964](../src/ptp.c#L964) |
| `ptp_recv_close_response()` | static | [src/ptp.c:973](../src/ptp.c#L973) |
| `ptp_session_init()` | internal | [src/ptp.c:990](../src/ptp.c#L990) |
| `ptp_open_session()` | internal | [src/ptp.c:1009](../src/ptp.c#L1009) |
| `ptp_close_session()` | internal | [src/ptp.c:1072](../src/ptp.c#L1072) |
| `ptp_transaction_with()` | static | [src/ptp.c:1121](../src/ptp.c#L1121) |
| `ptp_transaction()` | internal | [src/ptp.c:1216](../src/ptp.c#L1216) |
| `ptp_transaction_file()` | internal | [src/ptp.c:1230](../src/ptp.c#L1230) |
| `ptp_get_device_prop_value()` | internal | [src/ptp.c:1260](../src/ptp.c#L1260) |
| `ptp_set_device_prop_value()` | internal | [src/ptp.c:1296](../src/ptp.c#L1296) |

### src/search.c

| Function | Scope | Definition |
|---|---|---|
| `zune_find_track()` | public | [src/search.c:14](../src/search.c#L14) |
| `zune_find_video()` | public | [src/search.c:40](../src/search.c#L40) |
| `zune_find_photo()` | public | [src/search.c:57](../src/search.c#L57) |

### src/spoken_inventory.c

| Function | Scope | Definition |
|---|---|---|
| `spoken_ready()` | static | [src/spoken_inventory.c:8](../src/spoken_inventory.c#L8) |
| `spoken_compare_id()` | static | [src/spoken_inventory.c:22](../src/spoken_inventory.c#L22) |
| `spoken_handles()` | static | [src/spoken_inventory.c:28](../src/spoken_inventory.c#L28) |
| `spoken_text()` | static | [src/spoken_inventory.c:44](../src/spoken_inventory.c#L44) |
| `spoken_number()` | static | [src/spoken_inventory.c:64](../src/spoken_inventory.c#L64) |
| `spoken_info()` | static | [src/spoken_inventory.c:75](../src/spoken_inventory.c#L75) |
| `zune_free_podcast_episodes()` | public | [src/spoken_inventory.c:89](../src/spoken_inventory.c#L89) |
| `zune_get_podcast_episodes()` | public | [src/spoken_inventory.c:98](../src/spoken_inventory.c#L98) |
| `zune_free_audiobook_parts()` | public | [src/spoken_inventory.c:131](../src/spoken_inventory.c#L131) |
| `zune_get_audiobook_parts()` | public | [src/spoken_inventory.c:140](../src/spoken_inventory.c#L140) |

### src/thumbnail.c

| Function | Scope | Definition |
|---|---|---|
| `zune_brand()` | public | [src/thumbnail.c:16](../src/thumbnail.c#L16) |
| `le()` | static | [src/thumbnail.c:36](../src/thumbnail.c#L36) |
| `declared_max()` | static | [src/thumbnail.c:46](../src/thumbnail.c#L46) |
| `zune_get_brand_limits()` | public | [src/thumbnail.c:91](../src/thumbnail.c#L91) |
| `zune_grab_thumb()` | public | [src/thumbnail.c:140](../src/thumbnail.c#L140) |
| `zune_grab_photo_thumb()` | public | [src/thumbnail.c:174](../src/thumbnail.c#L174) |

### src/track.c

| Function | Scope | Definition |
|---|---|---|
| `read_u32_prop()` | static | [src/track.c:14](../src/track.c#L14) |
| `read_u16_prop()` | static | [src/track.c:32](../src/track.c#L32) |
| `zune_get_tracks()` | public | [src/track.c:48](../src/track.c#L48) |
| `zune_free_tracks()` | public | [src/track.c:171](../src/track.c#L171) |
| `get_file_size()` | static | [src/track.c:187](../src/track.c#L187) |
| `format_from_ext()` | static | [src/track.c:197](../src/track.c#L197) |
| `basename_of()` | static | [src/track.c:208](../src/track.c#L208) |
| `send_track_internal()` | static | [src/track.c:217](../src/track.c#L217) |
| `zune_smuggle_track()` | public | [src/track.c:283](../src/track.c#L283) |
| `zune_smuggle_track_tagged()` | public | [src/track.c:302](../src/track.c#L302) |
| `zune_smuggle_track_ex()` | public | [src/track.c:323](../src/track.c#L323) |
| `zune_purge_track()` | public | [src/track.c:359](../src/track.c#L359) |
| `zune_extract_track()` | public | [src/track.c:377](../src/track.c#L377) |
| `zune_verify()` | public | [src/track.c:395](../src/track.c#L395) |
| `zune_get_track_state()` | public | [src/track.c:461](../src/track.c#L461) |
| `zune_set_track_state()` | public | [src/track.c:504](../src/track.c#L504) |
| `zune_probe_object()` | public | [src/track.c:542](../src/track.c#L542) |
| `zune_probe_object_named()` | public | [src/track.c:550](../src/track.c#L550) |
| `zune_get_item_refs()` | public | [src/track.c:572](../src/track.c#L572) |

### src/transcode.c

| Function | Scope | Definition |
|---|---|---|
| `temp_output()` | static | [src/transcode.c:16](../src/transcode.c#L16) |
| `finish_output()` | static | [src/transcode.c:31](../src/transcode.c#L31) |
| `zune_arm_audio()` | public | [src/transcode.c:51](../src/transcode.c#L51) |
| `zune_retag()` | public | [src/transcode.c:83](../src/transcode.c#L83) |
| `model_to_profile()` | static | [src/transcode.c:153](../src/transcode.c#L153) |
| `metadata_arg()` | static | [src/transcode.c:165](../src/transcode.c#L165) |
| `transcode_video_impl()` | static | [src/transcode.c:175](../src/transcode.c#L175) |
| `zune_arm_video()` | public | [src/transcode.c:235](../src/transcode.c#L235) |
| `zune_arm_episode()` | public | [src/transcode.c:241](../src/transcode.c#L241) |

### src/upload.c

| Function | Scope | Definition |
|---|---|---|
| `source_name()` | static | [src/upload.c:18](../src/upload.c#L18) |
| `display_name()` | static | [src/upload.c:22](../src/upload.c#L22) |
| `zune_smuggle_core()` | internal | [src/upload.c:28](../src/upload.c#L28) |

### src/usb_libusb.c

| Function | Scope | Definition |
|---|---|---|
| `get_data()` | static | [src/usb_libusb.c:21](../src/usb_libusb.c#L21) |
| `libusb_backend_open()` | static | [src/usb_libusb.c:25](../src/usb_libusb.c#L25) |
| `libusb_backend_close()` | static | [src/usb_libusb.c:100](../src/usb_libusb.c#L100) |
| `libusb_backend_bulk_read()` | static | [src/usb_libusb.c:115](../src/usb_libusb.c#L115) |
| `libusb_backend_bulk_write()` | static | [src/usb_libusb.c:142](../src/usb_libusb.c#L142) |
| `libusb_backend_clear_halt()` | static | [src/usb_libusb.c:160](../src/usb_libusb.c#L160) |
| `libusb_backend_reset()` | static | [src/usb_libusb.c:166](../src/usb_libusb.c#L166) |
| `libusb_backend_class_request()` | static | [src/usb_libusb.c:172](../src/usb_libusb.c#L172) |
| `zune_usb_get_backend()` | internal | [src/usb_libusb.c:192](../src/usb_libusb.c#L192) |
| `zune_usb_find_device()` | internal | [src/usb_libusb.c:196](../src/usb_libusb.c#L196) |

### src/usb_recovery.c

| Function | Scope | Definition |
|---|---|---|
| `zune_unjam()` | public | [src/usb_recovery.c:13](../src/usb_recovery.c#L13) |

### src/util.c

| Function | Scope | Definition |
|---|---|---|
| `is_executable_file()` | static | [src/util.c:33](../src/util.c#L33) |
| `tool_search()` | static | [src/util.c:42](../src/util.c#L42) |
| `zune_tool_path()` | internal | [src/util.c:60](../src/util.c#L60) |
| `zune_mktemp()` | internal | [src/util.c:105](../src/util.c#L105) |
| `zune_tool_output_ok()` | internal | [src/util.c:153](../src/util.c#L153) |
| `tool_spawn()` | static | [src/util.c:162](../src/util.c#L162) |
| `tool_resolve()` | static | [src/util.c:186](../src/util.c#L186) |
| `tool_wait()` | static | [src/util.c:199](../src/util.c#L199) |
| `zune_run_tool()` | internal | [src/util.c:214](../src/util.c#L214) |
| `path_get_dirname()` | static | [src/util.c:236](../src/util.c#L236) |
| `path_get_basename()` | static | [src/util.c:255](../src/util.c#L255) |
| `strip_trim()` | static | [src/util.c:272](../src/util.c#L272) |
| `clean_series_name()` | static | [src/util.c:293](../src/util.c#L293) |
| `read_number()` | static | [src/util.c:331](../src/util.c#L331) |
| `decode_season_episode()` | static | [src/util.c:348](../src/util.c#L348) |
| `zune_decode_filename()` | public | [src/util.c:446](../src/util.c#L446) |
| `zune_snap_thumb()` | public | [src/util.c:517](../src/util.c#L517) |
| `probe_space()` | static | [src/util.c:580](../src/util.c#L580) |
| `probe_trim()` | static | [src/util.c:596](../src/util.c#L596) |
| `probe_tags_free()` | static | [src/util.c:619](../src/util.c#L619) |
| `probe_number()` | static | [src/util.c:625](../src/util.c#L625) |
| `probe_two_digits()` | static | [src/util.c:645](../src/util.c#L645) |
| `probe_year()` | static | [src/util.c:655](../src/util.c#L655) |
| `probe_text()` | static | [src/util.c:705](../src/util.c#L705) |
| `probe_numeric()` | static | [src/util.c:715](../src/util.c#L715) |
| `probe_fill()` | static | [src/util.c:726](../src/util.c#L726) |
| `probe_duration()` | static | [src/util.c:744](../src/util.c#L744) |
| `probe_dictionary()` | static | [src/util.c:755](../src/util.c#L755) |
| `probe_selected_stream()` | static | [src/util.c:767](../src/util.c#L767) |
| `zune_probe()` | public | [src/util.c:792](../src/util.c#L792) |
| `probe_flat_value()` | static | [src/util.c:833](../src/util.c#L833) |
| `probe_flat_tag()` | static | [src/util.c:865](../src/util.c#L865) |
| `probe_flat_duration()` | static | [src/util.c:874](../src/util.c#L874) |
| `zune_probe()` | public | [src/util.c:882](../src/util.c#L882) |
| `zune_free_metadata()` | public | [src/util.c:986](../src/util.c#L986) |

### src/vault.c

| Function | Scope | Definition |
|---|---|---|
| `vault_device_ready()` | static | [src/vault.c:36](../src/vault.c#L36) |
| `zune_open_vault()` | public | [src/vault.c:52](../src/vault.c#L52) |
| `zune_seal_vault()` | public | [src/vault.c:114](../src/vault.c#L114) |

### src/video.c

| Function | Scope | Definition |
|---|---|---|
| `simple_utf8_to_ucs2()` | static | [src/video.c:23](../src/video.c#L23) |
| `is_video_format()` | static | [src/video.c:53](../src/video.c#L53) |
| `format_from_extension()` | static | [src/video.c:63](../src/video.c#L63) |
| `send_representative_sample()` | static | [src/video.c:78](../src/video.c#L78) |
| `set_video_metadata()` | static | [src/video.c:108](../src/video.c#L108) |
| `set_video_series()` | static | [src/video.c:147](../src/video.c#L147) |
| `send_video_file()` | static | [src/video.c:169](../src/video.c#L169) |
| `zune_get_videos()` | public | [src/video.c:221](../src/video.c#L221) |
| `zune_free_videos()` | public | [src/video.c:340](../src/video.c#L340) |
| `zune_smuggle_video_named()` | public | [src/video.c:350](../src/video.c#L350) |
| `zune_smuggle_movie()` | public | [src/video.c:395](../src/video.c#L395) |
| `zune_get_series_info()` | public | [src/video.c:419](../src/video.c#L419) |
| `zune_smuggle_episode()` | public | [src/video.c:473](../src/video.c#L473) |
| `zune_smuggle_clip()` | public | [src/video.c:518](../src/video.c#L518) |
| `zune_smuggle_other()` | public | [src/video.c:542](../src/video.c#L542) |
| `zune_purge_video()` | public | [src/video.c:565](../src/video.c#L565) |
| `zune_extract_video()` | public | [src/video.c:582](../src/video.c#L582) |

### src/wiretap.c

| Function | Scope | Definition |
|---|---|---|
| `chatter_from_environment()` | static | [src/wiretap.c:22](../src/wiretap.c#L22) |
| `zune_set_chatter()` | public | [src/wiretap.c:35](../src/wiretap.c#L35) |
| `zune_wiretap()` | public | [src/wiretap.c:42](../src/wiretap.c#L42) |
| `zune_log_codes()` | internal | [src/wiretap.c:50](../src/wiretap.c#L50) |
| `zune_log()` | internal | [src/wiretap.c:66](../src/wiretap.c#L66) |

### src/zmdb.c

| Function | Scope | Definition |
|---|---|---|
| `zmdb_span_ok()` | static | [src/zmdb.c:72](../src/zmdb.c#L72) |
| `zmdb_array_ok()` | static | [src/zmdb.c:76](../src/zmdb.c#L76) |
| `zmdb_log_hex()` | static | [src/zmdb.c:80](../src/zmdb.c#L80) |
| `rdi32()` | static | [src/zmdb.c:90](../src/zmdb.c#L90) |
| `rd64()` | static | [src/zmdb.c:94](../src/zmdb.c#L94) |
| `read_utf8()` | static | [src/zmdb.c:99](../src/zmdb.c#L99) |
| `zmdb_index_order()` | static | [src/zmdb.c:151](../src/zmdb.c#L151) |
| `zmdb_find_record()` | static | [src/zmdb.c:159](../src/zmdb.c#L159) |
| `zmdb_placeholder()` | static | [src/zmdb.c:183](../src/zmdb.c#L183) |
| `zmdb_resolve_string()` | static | [src/zmdb.c:199](../src/zmdb.c#L199) |
| `zmdb_parse_varint_fields()` | static | [src/zmdb.c:254](../src/zmdb.c#L254) |
| `zmdb_parse_track()` | static | [src/zmdb.c:325](../src/zmdb.c#L325) |
| `zmdb_parse_video()` | static | [src/zmdb.c:400](../src/zmdb.c#L400) |
| `zmdb_parse_picture()` | static | [src/zmdb.c:470](../src/zmdb.c#L470) |
| `zmdb_parse_album()` | static | [src/zmdb.c:494](../src/zmdb.c#L494) |
| `zmdb_parse_artist()` | static | [src/zmdb.c:527](../src/zmdb.c#L527) |
| `zmdb_parse_photo_album()` | static | [src/zmdb.c:548](../src/zmdb.c#L548) |
| `zmdb_discover()` | static | [src/zmdb.c:590](../src/zmdb.c#L590) |
| `zmdb_fail()` | static | [src/zmdb.c:627](../src/zmdb.c#L627) |
| `zmdb_load()` | static | [src/zmdb.c:636](../src/zmdb.c#L636) |
| `zmdb_desc_ok()` | static | [src/zmdb.c:737](../src/zmdb.c#L737) |
| `zmdb_media_slots_ok()` | static | [src/zmdb.c:751](../src/zmdb.c#L751) |
| `zmdb_desc_atom()` | static | [src/zmdb.c:761](../src/zmdb.c#L761) |
| `zmdb_capacity()` | static | [src/zmdb.c:768](../src/zmdb.c#L768) |
| `zmdb_array()` | static | [src/zmdb.c:776](../src/zmdb.c#L776) |
| `zmdb_parse()` | static | [src/zmdb.c:782](../src/zmdb.c#L782) |
| `zune_infiltrate_legacy()` | public | [src/zmdb.c:880](../src/zmdb.c#L880) |
| `zmdb_full_preflight()` | static | [src/zmdb.c:910](../src/zmdb.c#L910) |
| `zmdb_alloc_library()` | static | [src/zmdb.c:938](../src/zmdb.c#L938) |
| `zmdb_parse_media()` | static | [src/zmdb.c:979](../src/zmdb.c#L979) |
| `zmdb_log_playlists()` | static | [src/zmdb.c:1012](../src/zmdb.c#L1012) |
| `zmdb_parse_full()` | static | [src/zmdb.c:1028](../src/zmdb.c#L1028) |
| `zune_infiltrate()` | public | [src/zmdb.c:1049](../src/zmdb.c#L1049) |
| `zune_free_scan()` | public | [src/zmdb.c:1093](../src/zmdb.c#L1093) |
| `zune_dump_raw()` | public | [src/zmdb.c:1139](../src/zmdb.c#L1139) |
| `zune_infiltrate_deep()` | public | [src/zmdb.c:1171](../src/zmdb.c#L1171) |
| `zune_free_library()` | public | [src/zmdb.c:1305](../src/zmdb.c#L1305) |

### src/zmdb_io.c

| Function | Scope | Definition |
|---|---|---|
| `zmdb_now_ms()` | static | [src/zmdb_io.c:27](../src/zmdb_io.c#L27) |
| `zmdb_read()` | static | [src/zmdb_io.c:35](../src/zmdb_io.c#L35) |
| `zmdb_is_response()` | static | [src/zmdb_io.c:46](../src/zmdb_io.c#L46) |
| `zmdb_drain()` | static | [src/zmdb_io.c:53](../src/zmdb_io.c#L53) |
| `zmdb_discard()` | static | [src/zmdb_io.c:77](../src/zmdb_io.c#L77) |
| `zune_zmdb_read_response()` | internal | [src/zmdb_io.c:89](../src/zmdb_io.c#L89) |
| `zune_zmdb_read_payload()` | internal | [src/zmdb_io.c:290](../src/zmdb_io.c#L290) |

### src/zune_internal.h

| Function | Scope | Definition |
|---|---|---|
| `zune_response_uncertain()` | static | [src/zune_internal.h:103](../src/zune_internal.h#L103) |
| `zune_wound_is_mortal()` | static | [src/zune_internal.h:154](../src/zune_internal.h#L154) |
| `zune_filename_no_ext()` | static | [src/zune_internal.h:234](../src/zune_internal.h#L234) |
| `zune_prop_listed()` | static | [src/zune_internal.h:253](../src/zune_internal.h#L253) |

### src/hd/hd_art_gallery.h

| Function | Scope | Definition |
|---|---|---|
| `hd_art_gallery_release()` | static | [src/hd/hd_art_gallery.h:18](../src/hd/hd_art_gallery.h#L18) |
| `hd_art_jpeg_decode()` | static | [src/hd/hd_art_gallery.h:23](../src/hd/hd_art_gallery.h#L23) |
| `hd_art_gallery_load()` | static | [src/hd/hd_art_gallery.h:49](../src/hd/hd_art_gallery.h#L49) |
| `hd_art_gallery_load_roles()` | static | [src/hd/hd_art_gallery.h:76](../src/hd/hd_art_gallery.h#L76) |
| `hd_art_gallery_configure()` | static | [src/hd/hd_art_gallery.h:100](../src/hd/hd_art_gallery.h#L100) |

### src/hd/hd_artist_binding.h

| Function | Scope | Definition |
|---|---|---|
| `hd_bind_nonzero()` | static | [src/hd/hd_artist_binding.h:28](../src/hd/hd_artist_binding.h#L28) |
| `hd_bind_ready()` | static | [src/hd/hd_artist_binding.h:33](../src/hd/hd_artist_binding.h#L33) |
| `hd_bind_wire_string()` | static | [src/hd/hd_artist_binding.h:39](../src/hd/hd_artist_binding.h#L39) |
| `hd_bind_name_matches()` | static | [src/hd/hd_artist_binding.h:45](../src/hd/hd_artist_binding.h#L45) |
| `hd_bind_valid_snapshot()` | static | [src/hd/hd_artist_binding.h:73](../src/hd/hd_artist_binding.h#L73) |
| `hd_bind_same_device()` | static | [src/hd/hd_artist_binding.h:81](../src/hd/hd_artist_binding.h#L81) |
| `hd_bind_get()` | static | [src/hd/hd_artist_binding.h:84](../src/hd/hd_artist_binding.h#L84) |
| `hd_bind_descriptor()` | static | [src/hd/hd_artist_binding.h:97](../src/hd/hd_artist_binding.h#L97) |
| `hd_bind_read_state()` | static | [src/hd/hd_artist_binding.h:109](../src/hd/hd_artist_binding.h#L109) |
| `hd_bind_matches()` | static | [src/hd/hd_artist_binding.h:130](../src/hd/hd_artist_binding.h#L130) |
| `hd_artist_binding_snapshot()` | static | [src/hd/hd_artist_binding.h:142](../src/hd/hd_artist_binding.h#L142) |
| `hd_bind_explicit_refusal()` | static | [src/hd/hd_artist_binding.h:153](../src/hd/hd_artist_binding.h#L153) |
| `hd_bind_write_guarded()` | static | [src/hd/hd_artist_binding.h:158](../src/hd/hd_artist_binding.h#L158) |
| `hd_bind_write()` | static | [src/hd/hd_artist_binding.h:186](../src/hd/hd_artist_binding.h#L186) |
| `hd_artist_binding_apply_guarded()` | static | [src/hd/hd_artist_binding.h:190](../src/hd/hd_artist_binding.h#L190) |
| `hd_artist_binding_apply()` | static | [src/hd/hd_artist_binding.h:197](../src/hd/hd_artist_binding.h#L197) |
| `hd_artist_binding_restore()` | static | [src/hd/hd_artist_binding.h:203](../src/hd/hd_artist_binding.h#L203) |

### src/hd/hd_artist_index.h

| Function | Scope | Definition |
|---|---|---|
| `artist_index_free()` | static | [src/hd/hd_artist_index.h:53](../src/hd/hd_artist_index.h#L53) |
| `artist_index_drop()` | static | [src/hd/hd_artist_index.h:60](../src/hd/hd_artist_index.h#L60) |
| `artist_index_stopped()` | static | [src/hd/hd_artist_index.h:66](../src/hd/hd_artist_index.h#L66) |
| `artist_index_compare()` | static | [src/hd/hd_artist_index.h:70](../src/hd/hd_artist_index.h#L70) |
| `artist_index_list()` | static | [src/hd/hd_artist_index.h:77](../src/hd/hd_artist_index.h#L77) |
| `artist_index_read_name()` | static | [src/hd/hd_artist_index.h:102](../src/hd/hd_artist_index.h#L102) |
| `artist_index_read_catalog()` | static | [src/hd/hd_artist_index.h:122](../src/hd/hd_artist_index.h#L122) |
| `artist_index_get()` | static | [src/hd/hd_artist_index.h:144](../src/hd/hd_artist_index.h#L144) |
| `artist_index_row()` | static | [src/hd/hd_artist_index.h:209](../src/hd/hd_artist_index.h#L209) |
| `artist_index_agrees()` | static | [src/hd/hd_artist_index.h:223](../src/hd/hd_artist_index.h#L223) |
| `artist_index_add()` | static | [src/hd/hd_artist_index.h:233](../src/hd/hd_artist_index.h#L233) |

### src/hd/hd_artist_probe.h

| Function | Scope | Definition |
|---|---|---|
| `hd_art_u16()` | static | [src/hd/hd_artist_probe.h:9](../src/hd/hd_artist_probe.h#L9) |
| `hd_art_u32()` | static | [src/hd/hd_artist_probe.h:12](../src/hd/hd_artist_probe.h#L12) |
| `hd_art_string()` | static | [src/hd/hd_artist_probe.h:17](../src/hd/hd_artist_probe.h#L17) |
| `hd_art_sample_count()` | static | [src/hd/hd_artist_probe.h:36](../src/hd/hd_artist_probe.h#L36) |
| `hd_art_stopped()` | static | [src/hd/hd_artist_probe.h:41](../src/hd/hd_artist_probe.h#L41) |
| `hd_art_read()` | static | [src/hd/hd_artist_probe.h:44](../src/hd/hd_artist_probe.h#L44) |
| `hd_art_operations()` | static | [src/hd/hd_artist_probe.h:55](../src/hd/hd_artist_probe.h#L55) |
| `hd_artist_probe_report()` | static | [src/hd/hd_artist_probe.h:94](../src/hd/hd_artist_probe.h#L94) |

### src/hd/hd_artist_replace.h

| Function | Scope | Definition |
|---|---|---|
| `hd_rp_song()` | static | [src/hd/hd_artist_replace.h:44](../src/hd/hd_artist_replace.h#L44) |
| `hd_rp_kind_allowed()` | static | [src/hd/hd_artist_replace.h:45](../src/hd/hd_artist_replace.h#L45) |
| `hd_rp_free()` | static | [src/hd/hd_artist_replace.h:48](../src/hd/hd_artist_replace.h#L48) |
| `hd_rp_transport()` | static | [src/hd/hd_artist_replace.h:56](../src/hd/hd_artist_replace.h#L56) |
| `hd_rp_get()` | static | [src/hd/hd_artist_replace.h:59](../src/hd/hd_artist_replace.h#L59) |
| `hd_rp_u32()` | static | [src/hd/hd_artist_replace.h:66](../src/hd/hd_artist_replace.h#L66) |
| `hd_rp_bytes16()` | static | [src/hd/hd_artist_replace.h:73](../src/hd/hd_artist_replace.h#L73) |
| `hd_rp_size()` | static | [src/hd/hd_artist_replace.h:81](../src/hd/hd_artist_replace.h#L81) |
| `hd_rp_refs()` | static | [src/hd/hd_artist_replace.h:91](../src/hd/hd_artist_replace.h#L91) |
| `hd_rp_format_has_artist()` | static | [src/hd/hd_artist_replace.h:102](../src/hd/hd_artist_replace.h#L102) |
| `hd_rp_cmp_u32()` | static | [src/hd/hd_artist_replace.h:115](../src/hd/hd_artist_replace.h#L115) |
| `hd_rp_find()` | static | [src/hd/hd_artist_replace.h:119](../src/hd/hd_artist_replace.h#L119) |
| `hd_rp_scan()` | static | [src/hd/hd_artist_replace.h:130](../src/hd/hd_artist_replace.h#L130) |
| `hd_rp_put()` | static | [src/hd/hd_artist_replace.h:165](../src/hd/hd_artist_replace.h#L165) |
| `hd_rp_put_u16()` | static | [src/hd/hd_artist_replace.h:176](../src/hd/hd_artist_replace.h#L176) |
| `hd_rp_put_u32()` | static | [src/hd/hd_artist_replace.h:177](../src/hd/hd_artist_replace.h#L177) |
| `hd_rp_put_u64()` | static | [src/hd/hd_artist_replace.h:178](../src/hd/hd_artist_replace.h#L178) |
| `hd_rp_crc()` | static | [src/hd/hd_artist_replace.h:179](../src/hd/hd_artist_replace.h#L179) |
| `hd_rp_serialize()` | static | [src/hd/hd_artist_replace.h:189](../src/hd/hd_artist_replace.h#L189) |
| `hd_rp_take()` | static | [src/hd/hd_artist_replace.h:215](../src/hd/hd_artist_replace.h#L215) |
| `hd_rp_take_u16()` | static | [src/hd/hd_artist_replace.h:220](../src/hd/hd_artist_replace.h#L220) |
| `hd_rp_take_u32()` | static | [src/hd/hd_artist_replace.h:221](../src/hd/hd_artist_replace.h#L221) |
| `hd_rp_take_into()` | static | [src/hd/hd_artist_replace.h:222](../src/hd/hd_artist_replace.h#L222) |
| `hd_rp_parse()` | static | [src/hd/hd_artist_replace.h:226](../src/hd/hd_artist_replace.h#L226) |
| `hd_rp_summarize()` | static | [src/hd/hd_artist_replace.h:280](../src/hd/hd_artist_replace.h#L280) |
| `hd_rp_refuse()` | static | [src/hd/hd_artist_replace.h:290](../src/hd/hd_artist_replace.h#L290) |
| `hd_rp_read_item()` | static | [src/hd/hd_artist_replace.h:295](../src/hd/hd_artist_replace.h#L295) |
| `hd_rp_item_same()` | static | [src/hd/hd_artist_replace.h:304](../src/hd/hd_artist_replace.h#L304) |
| `hd_rp_free_artists()` | static | [src/hd/hd_artist_replace.h:313](../src/hd/hd_artist_replace.h#L313) |
| `hd_rp_list()` | static | [src/hd/hd_artist_replace.h:319](../src/hd/hd_artist_replace.h#L319) |
| `hd_rp_note()` | static | [src/hd/hd_artist_replace.h:346](../src/hd/hd_artist_replace.h#L346) |
| `hd_rp_plan_end()` | static | [src/hd/hd_artist_replace.h:359](../src/hd/hd_artist_replace.h#L359) |
| `hd_rp_plan_fail()` | static | [src/hd/hd_artist_replace.h:364](../src/hd/hd_artist_replace.h#L364) |
| `hd_rp_plan_batch()` | static | [src/hd/hd_artist_replace.h:370](../src/hd/hd_artist_replace.h#L370) |
| `hd_rp_artists()` | static | [src/hd/hd_artist_replace.h:512](../src/hd/hd_artist_replace.h#L512) |
| `hd_rp_create()` | static | [src/hd/hd_artist_replace.h:545](../src/hd/hd_artist_replace.h#L545) |
| `hd_rp_move()` | static | [src/hd/hd_artist_replace.h:585](../src/hd/hd_artist_replace.h#L585) |
| `hd_rp_check()` | static | [src/hd/hd_artist_replace.h:616](../src/hd/hd_artist_replace.h#L616) |
| `hd_rp_cmp_move()` | static | [src/hd/hd_artist_replace.h:652](../src/hd/hd_artist_replace.h#L652) |
| `hd_rp_has()` | static | [src/hd/hd_artist_replace.h:655](../src/hd/hd_artist_replace.h#L655) |
| `hd_rp_unchanged()` | static | [src/hd/hd_artist_replace.h:662](../src/hd/hd_artist_replace.h#L662) |
| `hd_rp_run_end()` | static | [src/hd/hd_artist_replace.h:703](../src/hd/hd_artist_replace.h#L703) |
| `hd_rp_run_fail()` | static | [src/hd/hd_artist_replace.h:707](../src/hd/hd_artist_replace.h#L707) |
| `hd_rp_items_overlap()` | static | [src/hd/hd_artist_replace.h:712](../src/hd/hd_artist_replace.h#L712) |
| `hd_rp_run_batch()` | static | [src/hd/hd_artist_replace.h:720](../src/hd/hd_artist_replace.h#L720) |

### src/hd/hd_cli_teardown.h

| Function | Scope | Definition |
|---|---|---|
| `hd_cli_transaction_uncertain()` | static | [src/hd/hd_cli_teardown.h:8](../src/hd/hd_cli_teardown.h#L8) |
| `hd_cli_sever()` | static | [src/hd/hd_cli_teardown.h:15](../src/hd/hd_cli_teardown.h#L15) |

### src/hd/hd_http_init.h

| Function | Scope | Definition |
|---|---|---|
| `hd_http_init_run()` | static | [src/hd/hd_http_init.h:29](../src/hd/hd_http_init.h#L29) |
| `hd_http_init()` | static | [src/hd/hd_http_init.h:71](../src/hd/hd_http_init.h#L71) |
| `hd_http_init_full_ex()` | static | [src/hd/hd_http_init.h:84](../src/hd/hd_http_init.h#L84) |
| `hd_http_init_full()` | static | [src/hd/hd_http_init.h:140](../src/hd/hd_http_init.h#L140) |

### src/hd/hd_image_server.h

| Function | Scope | Definition |
|---|---|---|
| `hdis_u16()` | static | [src/hd/hd_image_server.h:89](../src/hd/hd_image_server.h#L89) |
| `hdis_u32()` | static | [src/hd/hd_image_server.h:92](../src/hd/hd_image_server.h#L92) |
| `hdis_w16()` | static | [src/hd/hd_image_server.h:96](../src/hd/hd_image_server.h#L96) |
| `hdis_w32()` | static | [src/hd/hd_image_server.h:100](../src/hd/hd_image_server.h#L100) |
| `hdis_sum()` | static | [src/hd/hd_image_server.h:106](../src/hd/hd_image_server.h#L106) |
| `hdis_fold()` | static | [src/hd/hd_image_server.h:116](../src/hd/hd_image_server.h#L116) |
| `hdis_checksum()` | static | [src/hd/hd_image_server.h:121](../src/hd/hd_image_server.h#L121) |
| `hdis_transport_sum()` | static | [src/hd/hd_image_server.h:124](../src/hd/hd_image_server.h#L124) |
| `hdis_ip()` | static | [src/hd/hd_image_server.h:129](../src/hd/hd_image_server.h#L129) |
| `hdis_art_host()` | static | [src/hd/hd_image_server.h:145](../src/hd/hd_image_server.h#L145) |
| `hdis_host()` | static | [src/hd/hd_image_server.h:150](../src/hd/hd_image_server.h#L150) |
| `hdis_xml_text()` | static | [src/hd/hd_image_server.h:169](../src/hd/hd_image_server.h#L169) |
| `hdis_xml_name()` | static | [src/hd/hd_image_server.h:229](../src/hd/hd_image_server.h#L229) |
| `hdis_biography_xml()` | static | [src/hd/hd_image_server.h:238](../src/hd/hd_image_server.h#L238) |
| `hd_image_server_set_biography()` | static | [src/hd/hd_image_server.h:269](../src/hd/hd_image_server.h#L269) |
| `hdis_jpeg_dimensions()` | static | [src/hd/hd_image_server.h:280](../src/hd/hd_image_server.h#L280) |
| `hd_image_server_set_artist()` | static | [src/hd/hd_image_server.h:323](../src/hd/hd_image_server.h#L323) |
| `hdis_set_assets()` | static | [src/hd/hd_image_server.h:412](../src/hd/hd_image_server.h#L412) |
| `hd_image_server_set_assets()` | static | [src/hd/hd_image_server.h:486](../src/hd/hd_image_server.h#L486) |
| `hd_image_server_set_asset_roles()` | static | [src/hd/hd_image_server.h:494](../src/hd/hd_image_server.h#L494) |
| `hdis_image_query()` | static | [src/hd/hd_image_server.h:502](../src/hd/hd_image_server.h#L502) |
| `hdis_catalog_route()` | static | [src/hd/hd_image_server.h:553](../src/hd/hd_image_server.h#L553) |
| `hdis_tcp()` | static | [src/hd/hd_image_server.h:665](../src/hd/hd_image_server.h#L665) |
| `hdis_dns()` | static | [src/hd/hd_image_server.h:695](../src/hd/hd_image_server.h#L695) |
| `hdis_send_response()` | static | [src/hd/hd_image_server.h:744](../src/hd/hd_image_server.h#L744) |
| `hdis_request()` | static | [src/hd/hd_image_server.h:776](../src/hd/hd_image_server.h#L776) |
| `hd_image_server_init()` | static | [src/hd/hd_image_server.h:885](../src/hd/hd_image_server.h#L885) |
| `hd_image_server_bind_catalogs()` | static | [src/hd/hd_image_server.h:930](../src/hd/hd_image_server.h#L930) |
| `hd_image_server_packet()` | static | [src/hd/hd_image_server.h:956](../src/hd/hd_image_server.h#L956) |
| `hd_image_server_tick()` | static | [src/hd/hd_image_server.h:1166](../src/hd/hd_image_server.h#L1166) |

### src/hd/hd_network_probe.h

| Function | Scope | Definition |
|---|---|---|
| `hd_network_be16()` | static | [src/hd/hd_network_probe.h:61](../src/hd/hd_network_probe.h#L61) |
| `hd_network_unexpected()` | static | [src/hd/hd_network_probe.h:64](../src/hd/hd_network_probe.h#L64) |
| `hd_network_checksum()` | static | [src/hd/hd_network_probe.h:73](../src/hd/hd_network_probe.h#L73) |
| `hd_network_emit()` | static | [src/hd/hd_network_probe.h:79](../src/hd/hd_network_probe.h#L79) |
| `hd_network_reply()` | static | [src/hd/hd_network_probe.h:89](../src/hd/hd_network_probe.h#L89) |
| `hd_network_valid_ip()` | static | [src/hd/hd_network_probe.h:95](../src/hd/hd_network_probe.h#L95) |
| `hd_network_ip_summary()` | static | [src/hd/hd_network_probe.h:106](../src/hd/hd_network_probe.h#L106) |
| `hd_network_packet()` | static | [src/hd/hd_network_probe.h:129](../src/hd/hd_network_probe.h#L129) |
| `hd_network_frame()` | static | [src/hd/hd_network_probe.h:207](../src/hd/hd_network_probe.h#L207) |
| `hd_network_feed()` | static | [src/hd/hd_network_probe.h:247](../src/hd/hd_network_probe.h#L247) |
| `hd_network_startup_feed()` | static | [src/hd/hd_network_probe.h:274](../src/hd/hd_network_probe.h#L274) |
| `hd_network_client_reply()` | static | [src/hd/hd_network_probe.h:296](../src/hd/hd_network_probe.h#L296) |
| `hd_network_encode()` | static | [src/hd/hd_network_probe.h:303](../src/hd/hd_network_probe.h#L303) |
| `hd_network_usb_send()` | static | [src/hd/hd_network_probe.h:316](../src/hd/hd_network_probe.h#L316) |
| `hd_network_control_take()` | static | [src/hd/hd_network_probe.h:343](../src/hd/hd_network_probe.h#L343) |
| `hd_network_probe_run_control()` | static | [src/hd/hd_network_probe.h:350](../src/hd/hd_network_probe.h#L350) |
| `hd_network_probe_run_diagnostic()` | static | [src/hd/hd_network_probe.h:500](../src/hd/hd_network_probe.h#L500) |
| `hd_network_probe_run_detail()` | static | [src/hd/hd_network_probe.h:507](../src/hd/hd_network_probe.h#L507) |
| `hd_network_probe_run_ex_lifecycle()` | static | [src/hd/hd_network_probe.h:513](../src/hd/hd_network_probe.h#L513) |
| `hd_network_probe_run_ex_status()` | static | [src/hd/hd_network_probe.h:519](../src/hd/hd_network_probe.h#L519) |
| `hd_network_probe_run_ex()` | static | [src/hd/hd_network_probe.h:524](../src/hd/hd_network_probe.h#L524) |
| `hd_network_probe_run()` | static | [src/hd/hd_network_probe.h:529](../src/hd/hd_network_probe.h#L529) |

### src/hd/hd_tunnel_probe.h

| Function | Scope | Definition |
|---|---|---|
| `hd_tunnel_fcs()` | static | [src/hd/hd_tunnel_probe.h:25](../src/hd/hd_tunnel_probe.h#L25) |
| `hd_tunnel_lcp()` | static | [src/hd/hd_tunnel_probe.h:34](../src/hd/hd_tunnel_probe.h#L34) |
| `hd_tunnel_feed()` | static | [src/hd/hd_tunnel_probe.h:58](../src/hd/hd_tunnel_probe.h#L58) |
| `hd_tunnel_ack()` | static | [src/hd/hd_tunnel_probe.h:76](../src/hd/hd_tunnel_probe.h#L76) |
| `hd_tunnel_now_ms()` | static | [src/hd/hd_tunnel_probe.h:96](../src/hd/hd_tunnel_probe.h#L96) |
| `hd_tunnel_pause()` | static | [src/hd/hd_tunnel_probe.h:104](../src/hd/hd_tunnel_probe.h#L104) |
| `hd_tunnel_ready()` | static | [src/hd/hd_tunnel_probe.h:129](../src/hd/hd_tunnel_probe.h#L129) |
| `hd_tunnel_transaction()` | static | [src/hd/hd_tunnel_probe.h:139](../src/hd/hd_tunnel_probe.h#L139) |
| `hd_tunnel_probe_report()` | static | [src/hd/hd_tunnel_probe.h:173](../src/hd/hd_tunnel_probe.h#L173) |

## Headers, types and constants

| Header | Contents |
|---|---|
| [include/zune.h](../include/zune.h) | Public functions, opaque device handle, models/families, metadata, media records, database scan types and progress callback. |
| [src/zune_internal.h](../src/zune_internal.h) | Device state, shared internal helpers and caches. |
| [src/usb.h](../src/usb.h) | USB backend vtable, device identifiers, endpoints and transport abstraction. |
| [src/ptp.h](../src/ptp.h) | PTP sessions, containers, response codes, MTP/vendor operation and property constants. |
| [src/mtp.h](../src/mtp.h) | MTP storage/object/property data structures and operation declarations. |
| [src/mtpz.h](../src/mtpz.h) | MTPZ key-loading and authentication declarations. |

Optional `src/mtpz_keys.h` supplies embedded authentication material. It is not
part of this generated index or required for a credential-free library build.
See [PUBLIC_CREDENTIALS.md](PUBLIC_CREDENTIALS.md) for the runtime override.

## Source inventory

| File | Lines |
|---|---|
| [include/zune.h](../include/zune.h) | 1226 |
| [src/album.c](../src/album.c) | 700 |
| [src/audiobook.c](../src/audiobook.c) | 338 |
| [src/bytes.h](../src/bytes.h) | 44 |
| [src/device.c](../src/device.c) | 585 |
| [src/devinfo.c](../src/devinfo.c) | 65 |
| [src/driverkit_usb.c](../src/driverkit_usb.c) | 435 |
| [src/finalize.c](../src/finalize.c) | 160 |
| [src/hd_artwork.c](../src/hd_artwork.c) | 1052 |
| [src/mtp.c](../src/mtp.c) | 1772 |
| [src/mtp.h](../src/mtp.h) | 631 |
| [src/mtp_text.h](../src/mtp_text.h) | 84 |
| [src/mtpz.c](../src/mtpz.c) | 2236 |
| [src/mtpz.h](../src/mtpz.h) | 45 |
| [src/photo.c](../src/photo.c) | 528 |
| [src/playlist.c](../src/playlist.c) | 244 |
| [src/podcast.c](../src/podcast.c) | 632 |
| [src/podcast_state.c](../src/podcast_state.c) | 177 |
| [src/ptp.c](../src/ptp.c) | 1315 |
| [src/ptp.h](../src/ptp.h) | 347 |
| [src/search.c](../src/search.c) | 70 |
| [src/spoken_inventory.c](../src/spoken_inventory.c) | 170 |
| [src/thumbnail.c](../src/thumbnail.c) | 244 |
| [src/track.c](../src/track.c) | 579 |
| [src/transcode.c](../src/transcode.c) | 246 |
| [src/upload.c](../src/upload.c) | 143 |
| [src/usb.h](../src/usb.h) | 146 |
| [src/usb_libusb.c](../src/usb_libusb.c) | 209 |
| [src/usb_recovery.c](../src/usb_recovery.c) | 41 |
| [src/util.c](../src/util.c) | 991 |
| [src/vault.c](../src/vault.c) | 162 |
| [src/video.c](../src/video.c) | 596 |
| [src/wiretap.c](../src/wiretap.c) | 103 |
| [src/wiretap.h](../src/wiretap.h) | 28 |
| [src/zmdb.c](../src/zmdb.c) | 1323 |
| [src/zmdb.h](../src/zmdb.h) | 24 |
| [src/zmdb_io.c](../src/zmdb_io.c) | 293 |
| [src/zune_internal.h](../src/zune_internal.h) | 261 |
| [src/hd/hd_art_gallery.h](../src/hd/hd_art_gallery.h) | 107 |
| [src/hd/hd_artist_binding.h](../src/hd/hd_artist_binding.h) | 209 |
| [src/hd/hd_artist_index.h](../src/hd/hd_artist_index.h) | 262 |
| [src/hd/hd_artist_probe.h](../src/hd/hd_artist_probe.h) | 191 |
| [src/hd/hd_artist_replace.h](../src/hd/hd_artist_replace.h) | 872 |
| [src/hd/hd_cli_teardown.h](../src/hd/hd_cli_teardown.h) | 29 |
| [src/hd/hd_http_init.h](../src/hd/hd_http_init.h) | 143 |
| [src/hd/hd_image_server.h](../src/hd/hd_image_server.h) | 1187 |
| [src/hd/hd_network_probe.h](../src/hd/hd_network_probe.h) | 533 |
| [src/hd/hd_tunnel_probe.h](../src/hd/hd_tunnel_probe.h) | 256 |

## Integration examples

- [examples/README.md](../examples/README.md)
- [examples/audiobook_send.c](../examples/audiobook_send.c)
- [examples/common.h](../examples/common.h)
- [examples/device_info.c](../examples/device_info.c)
- [examples/hd_artwork.c](../examples/hd_artwork.c)
- [examples/podcast_send.c](../examples/podcast_send.c)
- [examples/spoken_inventory.c](../examples/spoken_inventory.c)

## Tools and regression tests

These are development tools, not additional library API. Software tests do not
replace device authentication, transfer and readback tests on real hardware.

- [tools/audiobook_test.h](../tools/audiobook_test.h)
  - `book_test_load()`: [tools/audiobook_test.h:12](../tools/audiobook_test.h#L12)
  - `book_test_inventory()`: [tools/audiobook_test.h:37](../tools/audiobook_test.h#L37)
  - `book_test_verify()`: [tools/audiobook_test.h:46](../tools/audiobook_test.h#L46)
  - `cmd_audiobook_test()`: [tools/audiobook_test.h:79](../tools/audiobook_test.h#L79)
- [tools/hd_art_album_recovery.h](../tools/hd_art_album_recovery.h)
  - `hd_album_recovery_take()`: [tools/hd_art_album_recovery.h:7](../tools/hd_art_album_recovery.h#L7)
  - `hd_album_recovery_record()`: [tools/hd_art_album_recovery.h:16](../tools/hd_art_album_recovery.h#L16)
  - `hd_album_recovery_object()`: [tools/hd_art_album_recovery.h:25](../tools/hd_art_album_recovery.h#L25)
  - `hd_album_recovery_load()`: [tools/hd_art_album_recovery.h:51](../tools/hd_art_album_recovery.h#L51)
  - `hd_album_recovery_classify()`: [tools/hd_art_album_recovery.h:254](../tools/hd_art_album_recovery.h#L254)
  - `hd_album_recovery_inspect()`: [tools/hd_art_album_recovery.h:327](../tools/hd_art_album_recovery.h#L327)
  - `hd_album_recovery_prepare()`: [tools/hd_art_album_recovery.h:337](../tools/hd_art_album_recovery.h#L337)
- [tools/hd_art_album_sync.h](../tools/hd_art_album_sync.h)
  - `hd_album_string()`: [tools/hd_art_album_sync.h:50](../tools/hd_art_album_sync.h#L50)
  - `hd_album_text()`: [tools/hd_art_album_sync.h:91](../tools/hd_art_album_sync.h#L91)
  - `hd_album_number()`: [tools/hd_art_album_sync.h:99](../tools/hd_art_album_sync.h#L99)
  - `hd_album_read_file()`: [tools/hd_art_album_sync.h:116](../tools/hd_art_album_sync.h#L116)
  - `hd_album_release()`: [tools/hd_art_album_sync.h:158](../tools/hd_art_album_sync.h#L158)
  - `hd_album_local()`: [tools/hd_art_album_sync.h:171](../tools/hd_art_album_sync.h#L171)
  - `hd_album_allowed()`: [tools/hd_art_album_sync.h:277](../tools/hd_art_album_sync.h#L277)
  - `hd_album_record()`: [tools/hd_art_album_sync.h:299](../tools/hd_art_album_sync.h#L299)
  - `hd_album_tx()`: [tools/hd_art_album_sync.h:327](../tools/hd_art_album_sync.h#L327)
  - `hd_album_get()`: [tools/hd_art_album_sync.h:366](../tools/hd_art_album_sync.h#L366)
  - `hd_album_value()`: [tools/hd_art_album_sync.h:372](../tools/hd_art_album_sync.h#L372)
  - `hd_album_handles()`: [tools/hd_art_album_sync.h:383](../tools/hd_art_album_sync.h#L383)
  - `hd_album_mismatch()`: [tools/hd_art_album_sync.h:422](../tools/hd_art_album_sync.h#L422)
  - `hd_album_expect()`: [tools/hd_art_album_sync.h:436](../tools/hd_art_album_sync.h#L436)
  - `hd_album_expect_number()`: [tools/hd_art_album_sync.h:447](../tools/hd_art_album_sync.h#L447)
  - `hd_album_same_text()`: [tools/hd_art_album_sync.h:453](../tools/hd_art_album_sync.h#L453)
  - `hd_album_verify()`: [tools/hd_art_album_sync.h:467](../tools/hd_art_album_sync.h#L467)
  - `hd_album_payload()`: [tools/hd_art_album_sync.h:577](../tools/hd_art_album_sync.h#L577)
  - `hd_album_configure()`: [tools/hd_art_album_sync.h:587](../tools/hd_art_album_sync.h#L587)
  - `hd_album_absent()`: [tools/hd_art_album_sync.h:619](../tools/hd_art_album_sync.h#L619)
  - `hd_album_set_guid()`: [tools/hd_art_album_sync.h:645](../tools/hd_art_album_sync.h#L645)
  - `hd_album_guid_absent()`: [tools/hd_art_album_sync.h:679](../tools/hd_art_album_sync.h#L679)
  - `hd_album_plan_journal()`: [tools/hd_art_album_sync.h:696](../tools/hd_art_album_sync.h#L696)
  - `hd_album_prepare()`: [tools/hd_art_album_sync.h:746](../tools/hd_art_album_sync.h#L746)
  - `hd_album_prop_string()`: [tools/hd_art_album_sync.h:782](../tools/hd_art_album_sync.h#L782)
  - `hd_album_props()`: [tools/hd_art_album_sync.h:791](../tools/hd_art_album_sync.h#L791)
  - `hd_album_new_id()`: [tools/hd_art_album_sync.h:840](../tools/hd_art_album_sync.h#L840)
  - `hd_album_create()`: [tools/hd_art_album_sync.h:852](../tools/hd_art_album_sync.h#L852)
  - `hd_album_refs()`: [tools/hd_art_album_sync.h:904](../tools/hd_art_album_sync.h#L904)
  - `hd_album_link()`: [tools/hd_art_album_sync.h:917](../tools/hd_art_album_sync.h#L917)
  - `hd_album_cover()`: [tools/hd_art_album_sync.h:938](../tools/hd_art_album_sync.h#L938)
  - `hd_album_id_present()`: [tools/hd_art_album_sync.h:967](../tools/hd_art_album_sync.h#L967)
  - `hd_album_extra_verify()`: [tools/hd_art_album_sync.h:974](../tools/hd_art_album_sync.h#L974)
  - `hd_album_extras_present()`: [tools/hd_art_album_sync.h:1033](../tools/hd_art_album_sync.h#L1033)
  - `hd_album_closed_links()`: [tools/hd_art_album_sync.h:1046](../tools/hd_art_album_sync.h#L1046)
  - `hd_album_prefix_proof()`: [tools/hd_art_album_sync.h:1088](../tools/hd_art_album_sync.h#L1088)
  - `hd_album_tick()`: [tools/hd_art_album_sync.h:1178](../tools/hd_art_album_sync.h#L1178)
  - `hd_album_inventory()`: [tools/hd_art_album_sync.h:1228](../tools/hd_art_album_sync.h#L1228)
  - `hd_album_complete()`: [tools/hd_art_album_sync.h:1261](../tools/hd_art_album_sync.h#L1261)
- [tools/hd_art_bind_ready.h](../tools/hd_art_bind_ready.h)
  - `hd_art_ready_options()`: [tools/hd_art_bind_ready.h:22](../tools/hd_art_bind_ready.h#L22)
  - `hd_art_ready_now()`: [tools/hd_art_bind_ready.h:30](../tools/hd_art_bind_ready.h#L30)
  - `hd_art_ready_init()`: [tools/hd_art_bind_ready.h:34](../tools/hd_art_bind_ready.h#L34)
  - `hd_art_ready_cancelled()`: [tools/hd_art_bind_ready.h:40](../tools/hd_art_bind_ready.h#L40)
  - `hd_art_ready_write_allowed()`: [tools/hd_art_bind_ready.h:43](../tools/hd_art_bind_ready.h#L43)
  - `hd_art_ready_prepare()`: [tools/hd_art_bind_ready.h:48](../tools/hd_art_bind_ready.h#L48)
  - `hd_art_ready_tick()`: [tools/hd_art_bind_ready.h:66](../tools/hd_art_bind_ready.h#L66)
  - `hd_art_ready_finish()`: [tools/hd_art_bind_ready.h:86](../tools/hd_art_bind_ready.h#L86)
- [tools/hd_art_binding_cli.h](../tools/hd_art_binding_cli.h)
  - `cmd_hd_art_bind()`: [tools/hd_art_binding_cli.h:6](../tools/hd_art_binding_cli.h#L6)
  - `cmd_hd_art_restore()`: [tools/hd_art_binding_cli.h:24](../tools/hd_art_binding_cli.h#L24)
- [tools/hd_art_first_recovery.h](../tools/hd_art_first_recovery.h)
  - `hd_first_read_all()`: [tools/hd_art_first_recovery.h:5](../tools/hd_art_first_recovery.h#L5)
  - `hd_first_recovery_load()`: [tools/hd_art_first_recovery.h:18](../tools/hd_art_first_recovery.h#L18)
  - `hd_first_recovery_inspect()`: [tools/hd_art_first_recovery.h:107](../tools/hd_art_first_recovery.h#L107)
  - `hd_first_recovery_proof()`: [tools/hd_art_first_recovery.h:197](../tools/hd_art_first_recovery.h#L197)
  - `hd_first_recovery_delete()`: [tools/hd_art_first_recovery.h:231](../tools/hd_art_first_recovery.h#L231)
- [tools/hd_art_first_sync.h](../tools/hd_art_first_sync.h)
  - `hd_first_u16()`: [tools/hd_art_first_sync.h:43](../tools/hd_art_first_sync.h#L43)
  - `hd_first_u32()`: [tools/hd_art_first_sync.h:47](../tools/hd_art_first_sync.h#L47)
  - `hd_first_write_all()`: [tools/hd_art_first_sync.h:51](../tools/hd_art_first_sync.h#L51)
  - `hd_first_record()`: [tools/hd_art_first_sync.h:80](../tools/hd_art_first_sync.h#L80)
  - `hd_first_identity()`: [tools/hd_art_first_sync.h:102](../tools/hd_art_first_sync.h#L102)
  - `hd_first_allowed()`: [tools/hd_art_first_sync.h:108](../tools/hd_art_first_sync.h#L108)
  - `hd_first_tx()`: [tools/hd_art_first_sync.h:116](../tools/hd_art_first_sync.h#L116)
  - `hd_first_get()`: [tools/hd_art_first_sync.h:176](../tools/hd_art_first_sync.h#L176)
  - `hd_first_children()`: [tools/hd_art_first_sync.h:184](../tools/hd_art_first_sync.h#L184)
  - `hd_first_handles()`: [tools/hd_art_first_sync.h:225](../tools/hd_art_first_sync.h#L225)
  - `hd_first_name_match()`: [tools/hd_art_first_sync.h:229](../tools/hd_art_first_sync.h#L229)
  - `hd_first_value()`: [tools/hd_art_first_sync.h:242](../tools/hd_art_first_sync.h#L242)
  - `hd_first_verify()`: [tools/hd_art_first_sync.h:256](../tools/hd_art_first_sync.h#L256)
  - `hd_first_configure()`: [tools/hd_art_first_sync.h:358](../tools/hd_art_first_sync.h#L358)
  - `hd_first_roots()`: [tools/hd_art_first_sync.h:392](../tools/hd_art_first_sync.h#L392)
  - `hd_first_absent_names()`: [tools/hd_art_first_sync.h:451](../tools/hd_art_first_sync.h#L451)
  - `hd_first_new_handle()`: [tools/hd_art_first_sync.h:479](../tools/hd_art_first_sync.h#L479)
  - `hd_first_prop()`: [tools/hd_art_first_sync.h:493](../tools/hd_art_first_sync.h#L493)
  - `hd_first_str()`: [tools/hd_art_first_sync.h:502](../tools/hd_art_first_sync.h#L502)
  - `hd_first_props()`: [tools/hd_art_first_sync.h:511](../tools/hd_art_first_sync.h#L511)
  - `hd_first_create()`: [tools/hd_art_first_sync.h:552](../tools/hd_art_first_sync.h#L552)
  - `hd_first_refs_check()`: [tools/hd_art_first_sync.h:636](../tools/hd_art_first_sync.h#L636)
  - `hd_first_refs_set()`: [tools/hd_art_first_sync.h:658](../tools/hd_art_first_sync.h#L658)
  - `hd_first_create_music()`: [tools/hd_art_first_sync.h:681](../tools/hd_art_first_sync.h#L681)
  - `hd_first_tick()`: [tools/hd_art_first_sync.h:740](../tools/hd_art_first_sync.h#L740)
  - `hd_first_delete()`: [tools/hd_art_first_sync.h:757](../tools/hd_art_first_sync.h#L757)
  - `hd_first_finish()`: [tools/hd_art_first_sync.h:795](../tools/hd_art_first_sync.h#L795)
  - `hd_first_retain()`: [tools/hd_art_first_sync.h:863](../tools/hd_art_first_sync.h#L863)
  - `hd_first_retained_handoff()`: [tools/hd_art_first_sync.h:941](../tools/hd_art_first_sync.h#L941)
  - `hd_first_complete()`: [tools/hd_art_first_sync.h:968](../tools/hd_art_first_sync.h#L968)
  - `hd_first_probe_name()`: [tools/hd_art_first_sync.h:984](../tools/hd_art_first_sync.h#L984)
  - `hd_first_prepare()`: [tools/hd_art_first_sync.h:1005](../tools/hd_art_first_sync.h#L1005)
  - `hd_first_local()`: [tools/hd_art_first_sync.h:1056](../tools/hd_art_first_sync.h#L1056)
  - `hd_first_release()`: [tools/hd_art_first_sync.h:1097](../tools/hd_art_first_sync.h#L1097)
- [tools/hd_art_gallery.h](../tools/hd_art_gallery.h)
- [tools/hd_art_graph_recovery.h](../tools/hd_art_graph_recovery.h)
  - `hd_first_graph_load()`: [tools/hd_art_graph_recovery.h:5](../tools/hd_art_graph_recovery.h#L5)
  - `hd_first_print_text()`: [tools/hd_art_graph_recovery.h:98](../tools/hd_art_graph_recovery.h#L98)
  - `hd_first_graph_inventory()`: [tools/hd_art_graph_recovery.h:109](../tools/hd_art_graph_recovery.h#L109)
  - `hd_first_graph_diagnose()`: [tools/hd_art_graph_recovery.h:187](../tools/hd_art_graph_recovery.h#L187)
  - `hd_first_graph_record_stage()`: [tools/hd_art_graph_recovery.h:252](../tools/hd_art_graph_recovery.h#L252)
  - `hd_first_graph_returned()`: [tools/hd_art_graph_recovery.h:260](../tools/hd_art_graph_recovery.h#L260)
  - `hd_first_graph_recovery_load()`: [tools/hd_art_graph_recovery.h:277](../tools/hd_art_graph_recovery.h#L277)
  - `hd_first_graph_extra_verify()`: [tools/hd_art_graph_recovery.h:428](../tools/hd_art_graph_recovery.h#L428)
  - `hd_first_graph_inbound()`: [tools/hd_art_graph_recovery.h:472](../tools/hd_art_graph_recovery.h#L472)
  - `hd_first_graph_extra_record()`: [tools/hd_art_graph_recovery.h:538](../tools/hd_art_graph_recovery.h#L538)
  - `hd_first_graph_recovery_inspect()`: [tools/hd_art_graph_recovery.h:549](../tools/hd_art_graph_recovery.h#L549)
  - `hd_first_graph_already_absent()`: [tools/hd_art_graph_recovery.h:685](../tools/hd_art_graph_recovery.h#L685)
  - `hd_first_graph_recovery_retain()`: [tools/hd_art_graph_recovery.h:730](../tools/hd_art_graph_recovery.h#L730)
  - `hd_first_graph_recovery_delete()`: [tools/hd_art_graph_recovery.h:743](../tools/hd_art_graph_recovery.h#L743)
- [tools/hd_art_journal.h](../tools/hd_art_journal.h)
  - `hd_art_journal_save()`: [tools/hd_art_journal.h:17](../tools/hd_art_journal.h#L17)
  - `hd_art_journal_load()`: [tools/hd_art_journal.h:40](../tools/hd_art_journal.h#L40)
  - `hd_art_binding_result()`: [tools/hd_art_journal.h:57](../tools/hd_art_journal.h#L57)
- [tools/hd_art_serve.h](../tools/hd_art_serve.h)
  - `hd_art_emit()`: [tools/hd_art_serve.h:21](../tools/hd_art_serve.h#L21)
  - `hd_art_log()`: [tools/hd_art_serve.h:25](../tools/hd_art_serve.h#L25)
  - `hd_art_observation_complete()`: [tools/hd_art_serve.h:41](../tools/hd_art_serve.h#L41)
  - `hd_art_album_proof_budget()`: [tools/hd_art_serve.h:66](../tools/hd_art_serve.h#L66)
  - `hd_art_packet()`: [tools/hd_art_serve.h:72](../tools/hd_art_serve.h#L72)
  - `hd_art_tick()`: [tools/hd_art_serve.h:79](../tools/hd_art_serve.h#L79)
  - `hd_art_load_jpeg()`: [tools/hd_art_serve.h:103](../tools/hd_art_serve.h#L103)
  - `hd_art_load_biography()`: [tools/hd_art_serve.h:118](../tools/hd_art_serve.h#L118)
  - `hd_art_serve_experiment_content()`: [tools/hd_art_serve.h:132](../tools/hd_art_serve.h#L132)
  - `hd_art_serve_experiment_work()`: [tools/hd_art_serve.h:190](../tools/hd_art_serve.h#L190)
  - `hd_art_serve_experiment_assets()`: [tools/hd_art_serve.h:194](../tools/hd_art_serve.h#L194)
  - `hd_art_serve_experiment()`: [tools/hd_art_serve.h:198](../tools/hd_art_serve.h#L198)
  - `hd_art_serve_bound()`: [tools/hd_art_serve.h:202](../tools/hd_art_serve.h#L202)
  - `hd_art_serve_ex()`: [tools/hd_art_serve.h:206](../tools/hd_art_serve.h#L206)
  - `hd_art_serve()`: [tools/hd_art_serve.h:210](../tools/hd_art_serve.h#L210)
- [tools/hd_artist_binding.h](../tools/hd_artist_binding.h)
- [tools/hd_artist_probe.h](../tools/hd_artist_probe.h)
- [tools/hd_cli_teardown.h](../tools/hd_cli_teardown.h)
- [tools/hd_http_init.h](../tools/hd_http_init.h)
- [tools/hd_image_server.h](../tools/hd_image_server.h)
- [tools/hd_network_probe.h](../tools/hd_network_probe.h)
- [tools/hd_tunnel_probe.h](../tools/hd_tunnel_probe.h)
- [tools/inspect-podcast-state.mjs](../tools/inspect-podcast-state.mjs)
- [tools/media_capabilities.h](../tools/media_capabilities.h)
  - `media_probe_format()`: [tools/media_capabilities.h:10](../tools/media_capabilities.h#L10)
  - `media_probe_report()`: [tools/media_capabilities.h:23](../tools/media_capabilities.h#L23)
- [tools/podcast_send.h](../tools/podcast_send.h)
  - `cmd_podcast_send()`: [tools/podcast_send.h:7](../tools/podcast_send.h#L7)
- [tools/podcast_test.h](../tools/podcast_test.h)
  - `podcast_test_interrupt()`: [tools/podcast_test.h:7](../tools/podcast_test.h#L7)
  - `podcast_test_new_id()`: [tools/podcast_test.h:9](../tools/podcast_test.h#L9)
  - `podcast_test_same_file()`: [tools/podcast_test.h:18](../tools/podcast_test.h#L18)
  - `cmd_podcast_test()`: [tools/podcast_test.h:33](../tools/podcast_test.h#L33)
- [tools/ptp-decode.py](../tools/ptp-decode.py)
- [tools/update-api-reference.mjs](../tools/update-api-reference.mjs)
- [tools/update-toc.mjs](../tools/update-toc.mjs)
- [tools/zunetool.c](../tools/zunetool.c)
  - `die()`: [tools/zunetool.c:37](../tools/zunetool.c#L37)
  - `connect_or_die()`: [tools/zunetool.c:46](../tools/zunetool.c#L46)
  - `cmd_info()`: [tools/zunetool.c:59](../tools/zunetool.c#L59)
  - `cmd_list()`: [tools/zunetool.c:74](../tools/zunetool.c#L74)
  - `cmd_send()`: [tools/zunetool.c:91](../tools/zunetool.c#L91)
  - `cmd_purge()`: [tools/zunetool.c:113](../tools/zunetool.c#L113)
  - `cmd_torture()`: [tools/zunetool.c:126](../tools/zunetool.c#L126)
  - `interrupt_video_test()`: [tools/zunetool.c:162](../tools/zunetool.c#L162)
  - `video_test_string()`: [tools/zunetool.c:167](../tools/zunetool.c#L167)
  - `video_test_number()`: [tools/zunetool.c:182](../tools/zunetool.c#L182)
  - `video_test_readback()`: [tools/zunetool.c:197](../tools/zunetool.c#L197)
  - `cmd_video_title_test()`: [tools/zunetool.c:218](../tools/zunetool.c#L218)
  - `cmd_audit()`: [tools/zunetool.c:322](../tools/zunetool.c#L322)
  - `cmd_refs()`: [tools/zunetool.c:407](../tools/zunetool.c#L407)
  - `cmd_playlists()`: [tools/zunetool.c:437](../tools/zunetool.c#L437)
  - `cmd_mkplaylist()`: [tools/zunetool.c:454](../tools/zunetool.c#L454)
  - `cmd_zmdbdump()`: [tools/zunetool.c:473](../tools/zunetool.c#L473)
  - `cmd_extract()`: [tools/zunetool.c:482](../tools/zunetool.c#L482)
  - `cmd_media_capabilities()`: [tools/zunetool.c:492](../tools/zunetool.c#L492)
  - `cmd_hd_art_probe()`: [tools/zunetool.c:504](../tools/zunetool.c#L504)
  - `hd_tunnel_interrupt()`: [tools/zunetool.c:519](../tools/zunetool.c#L519)
  - `cmd_hd_tunnel_probe()`: [tools/zunetool.c:520](../tools/zunetool.c#L520)
  - `cmd_hd_art_album_inspect()`: [tools/zunetool.c:540](../tools/zunetool.c#L540)
  - `cmd_hd_art_first_inspect()`: [tools/zunetool.c:556](../tools/zunetool.c#L556)
  - `cmd_hd_art_recover_graph()`: [tools/zunetool.c:566](../tools/zunetool.c#L566)
  - `cmd_hd_art_recover_music()`: [tools/zunetool.c:587](../tools/zunetool.c#L587)
  - `cmd_hd_art_serve()`: [tools/zunetool.c:610](../tools/zunetool.c#L610)
  - `cmd_hd_network_probe()`: [tools/zunetool.c:723](../tools/zunetool.c#L723)
  - `cmd_podcasts()`: [tools/zunetool.c:741](../tools/zunetool.c#L741)
  - `main()`: [tools/zunetool.c:760](../tools/zunetool.c#L760)
- [tests/abort-flags.c](../tests/abort-flags.c)
  - `check()`: [tests/abort-flags.c:9](../tests/abort-flags.c#L9)
  - `transfer()`: [tests/abort-flags.c:18](../tests/abort-flags.c#L18)
  - `main()`: [tests/abort-flags.c:24](../tests/abort-flags.c#L24)
- [tests/artist_index.c](../tests/artist_index.c)
  - `zune_set_error()`: [tests/artist_index.c:15](../tests/artist_index.c#L15)
  - `zune_clear_error()`: [tests/artist_index.c:21](../tests/artist_index.c#L21)
  - `zune_get_error()`: [tests/artist_index.c:22](../tests/artist_index.c#L22)
  - `zune_autopsy_name()`: [tests/artist_index.c:23](../tests/artist_index.c#L23)
  - `check()`: [tests/artist_index.c:25](../tests/artist_index.c#L25)
  - `reset_device()`: [tests/artist_index.c:45](../tests/artist_index.c#L45)
  - `transactions()`: [tests/artist_index.c:52](../tests/artist_index.c#L52)
  - `wire_name()`: [tests/artist_index.c:57](../tests/artist_index.c#L57)
  - `find_object()`: [tests/artist_index.c:74](../tests/artist_index.c#L74)
  - `add_raw()`: [tests/artist_index.c:79](../tests/artist_index.c#L79)
  - `add_artist()`: [tests/artist_index.c:88](../tests/artist_index.c#L88)
  - `rename_artist()`: [tests/artist_index.c:94](../tests/artist_index.c#L94)
  - `reply_u32s()`: [tests/artist_index.c:99](../tests/artist_index.c#L99)
  - `dataset_name()`: [tests/artist_index.c:109](../tests/artist_index.c#L109)
  - `ptp_transaction()`: [tests/artist_index.c:125](../tests/artist_index.c#L125)
  - `new_device()`: [tests/artist_index.c:201](../tests/artist_index.c#L201)
  - `existing_artists()`: [tests/artist_index.c:215](../tests/artist_index.c#L215)
  - `new_artists()`: [tests/artist_index.c:235](../tests/artist_index.c#L235)
  - `main()`: [tests/artist_index.c:249](../tests/artist_index.c#L249)
  - `main()`: [tests/artist_index.c:262](../tests/artist_index.c#L262)
- [tests/artist_reuse.c](../tests/artist_reuse.c)
  - `zune_set_error()`: [tests/artist_reuse.c:7](../tests/artist_reuse.c#L7)
  - `zune_clear_error()`: [tests/artist_reuse.c:8](../tests/artist_reuse.c#L8)
  - `zune_autopsy_name()`: [tests/artist_reuse.c:9](../tests/artist_reuse.c#L9)
  - `mtp_get_props_supported()`: [tests/artist_reuse.c:10](../tests/artist_reuse.c#L10)
  - `mtp_get_object_handles()`: [tests/artist_reuse.c:13](../tests/artist_reuse.c#L13)
  - `mtp_get_object_prop_value()`: [tests/artist_reuse.c:20](../tests/artist_reuse.c#L20)
  - `mtp_ucs2_to_string()`: [tests/artist_reuse.c:29](../tests/artist_reuse.c#L29)
  - `mtp_send_object_prop_list()`: [tests/artist_reuse.c:30](../tests/artist_reuse.c#L30)
  - `mtp_send_object()`: [tests/artist_reuse.c:39](../tests/artist_reuse.c#L39)
  - `mtp_delete_object()`: [tests/artist_reuse.c:42](../tests/artist_reuse.c#L42)
  - `check()`: [tests/artist_reuse.c:44](../tests/artist_reuse.c#L44)
  - `main()`: [tests/artist_reuse.c:48](../tests/artist_reuse.c#L48)
- [tests/audiobook-protocol.c](../tests/audiobook-protocol.c)
  - `read32()`: [tests/audiobook-protocol.c:20](../tests/audiobook-protocol.c#L20)
  - `read16()`: [tests/audiobook-protocol.c:23](../tests/audiobook-protocol.c#L23)
  - `put32()`: [tests/audiobook-protocol.c:24](../tests/audiobook-protocol.c#L24)
  - `zune_set_error()`: [tests/audiobook-protocol.c:25](../tests/audiobook-protocol.c#L25)
  - `zune_clear_error()`: [tests/audiobook-protocol.c:28](../tests/audiobook-protocol.c#L28)
  - `zune_get_error()`: [tests/audiobook-protocol.c:29](../tests/audiobook-protocol.c#L29)
  - `check()`: [tests/audiobook-protocol.c:30](../tests/audiobook-protocol.c#L30)
  - `object()`: [tests/audiobook-protocol.c:34](../tests/audiobook-protocol.c#L34)
  - `duplicate()`: [tests/audiobook-protocol.c:38](../tests/audiobook-protocol.c#L38)
  - `property()`: [tests/audiobook-protocol.c:47](../tests/audiobook-protocol.c#L47)
  - `reply()`: [tests/audiobook-protocol.c:51](../tests/audiobook-protocol.c#L51)
  - `reset()`: [tests/audiobook-protocol.c:56](../tests/audiobook-protocol.c#L56)
  - `zune_forge_folder()`: [tests/audiobook-protocol.c:68](../tests/audiobook-protocol.c#L68)
  - `type_for()`: [tests/audiobook-protocol.c:76](../tests/audiobook-protocol.c#L76)
  - `ptp_transaction()`: [tests/audiobook-protocol.c:81](../tests/audiobook-protocol.c#L81)
  - `main()`: [tests/audiobook-protocol.c:162](../tests/audiobook-protocol.c#L162)
- [tests/audiobook_gate.c](../tests/audiobook_gate.c)
  - `__wrap_zune_breach()`: [tests/audiobook_gate.c:13](../tests/audiobook_gate.c#L13)
  - `__wrap_mtp_get_object_prop_value()`: [tests/audiobook_gate.c:17](../tests/audiobook_gate.c#L17)
  - `__wrap_mtp_get_object_handles()`: [tests/audiobook_gate.c:28](../tests/audiobook_gate.c#L28)
  - `check()`: [tests/audiobook_gate.c:40](../tests/audiobook_gate.c#L40)
  - `main()`: [tests/audiobook_gate.c:47](../tests/audiobook_gate.c#L47)
- [tests/brand-limits.c](../tests/brand-limits.c)
  - `zune_set_error()`: [tests/brand-limits.c:12](../tests/brand-limits.c#L12)
  - `zune_clear_error()`: [tests/brand-limits.c:18](../tests/brand-limits.c#L18)
  - `zune_get_error()`: [tests/brand-limits.c:19](../tests/brand-limits.c#L19)
  - `zune_autopsy_name()`: [tests/brand-limits.c:20](../tests/brand-limits.c#L20)
  - `zune_is_aborted()`: [tests/brand-limits.c:21](../tests/brand-limits.c#L21)
  - `zune_unjam()`: [tests/brand-limits.c:22](../tests/brand-limits.c#L22)
  - `check()`: [tests/brand-limits.c:24](../tests/brand-limits.c#L24)
  - `format_of()`: [tests/brand-limits.c:45](../tests/brand-limits.c#L45)
  - `copy()`: [tests/brand-limits.c:56](../tests/brand-limits.c#L56)
  - `made()`: [tests/brand-limits.c:65](../tests/brand-limits.c#L65)
  - `ptp_transaction()`: [tests/brand-limits.c:78](../tests/brand-limits.c#L78)
  - `limits()`: [tests/brand-limits.c:140](../tests/brand-limits.c#L140)
  - `main()`: [tests/brand-limits.c:146](../tests/brand-limits.c#L146)
- [tests/error-convention.c](../tests/error-convention.c)
  - `check()`: [tests/error-convention.c:13](../tests/error-convention.c#L13)
  - `plant()`: [tests/error-convention.c:19](../tests/error-convention.c#L19)
  - `planted()`: [tests/error-convention.c:20](../tests/error-convention.c#L20)
  - `main()`: [tests/error-convention.c:37](../tests/error-convention.c#L37)
- [tests/examples.c](../tests/examples.c)
  - `check()`: [tests/examples.c:28](../tests/examples.c#L28)
  - `reset()`: [tests/examples.c:34](../tests/examples.c#L34)
  - `run()`: [tests/examples.c:35](../tests/examples.c#L35)
  - `writes()`: [tests/examples.c:52](../tests/examples.c#L52)
  - `owned()`: [tests/examples.c:53](../tests/examples.c#L53)
  - `read_failed()`: [tests/examples.c:57](../tests/examples.c#L57)
  - `write_file()`: [tests/examples.c:58](../tests/examples.c#L58)
  - `zune_breach()`: [tests/examples.c:63](../tests/examples.c#L63)
  - `zune_sever()`: [tests/examples.c:64](../tests/examples.c#L64)
  - `zune_get_name()`: [tests/examples.c:65](../tests/examples.c#L65)
  - `zune_get_model()`: [tests/examples.c:66](../tests/examples.c#L66)
  - `zune_get_serial()`: [tests/examples.c:67](../tests/examples.c#L67)
  - `zune_get_battery()`: [tests/examples.c:68](../tests/examples.c#L68)
  - `zune_get_error()`: [tests/examples.c:69](../tests/examples.c#L69)
  - `zune_autopsy()`: [tests/examples.c:70](../tests/examples.c#L70)
  - `zune_get_podcast_series()`: [tests/examples.c:71](../tests/examples.c#L71)
  - `zune_free_podcast_series()`: [tests/examples.c:80](../tests/examples.c#L80)
  - `zune_get_podcast_episodes()`: [tests/examples.c:86](../tests/examples.c#L86)
  - `zune_free_podcast_episodes()`: [tests/examples.c:95](../tests/examples.c#L95)
  - `zune_get_audiobook_parts()`: [tests/examples.c:101](../tests/examples.c#L101)
  - `zune_free_audiobook_parts()`: [tests/examples.c:112](../tests/examples.c#L112)
  - `zune_get_podcast_states()`: [tests/examples.c:118](../tests/examples.c#L118)
  - `zune_free_podcast_states()`: [tests/examples.c:129](../tests/examples.c#L129)
  - `zune_get_podcast_episode_sources()`: [tests/examples.c:135](../tests/examples.c#L135)
  - `zune_free_podcast_episode_sources()`: [tests/examples.c:144](../tests/examples.c#L144)
  - `zune_find_podcast_episode()`: [tests/examples.c:150](../tests/examples.c#L150)
  - `zune_forge_folder()`: [tests/examples.c:159](../tests/examples.c#L159)
  - `zune_forge_podcast_series()`: [tests/examples.c:163](../tests/examples.c#L163)
  - `zune_smuggle_podcast_episode()`: [tests/examples.c:169](../tests/examples.c#L169)
  - `zune_find_audiobook_part()`: [tests/examples.c:176](../tests/examples.c#L176)
  - `zune_smuggle_audiobook_part()`: [tests/examples.c:183](../tests/examples.c#L183)
  - `zune_brand()`: [tests/examples.c:191](../tests/examples.c#L191)
  - `zune_finalize()`: [tests/examples.c:196](../tests/examples.c#L196)
  - `main()`: [tests/examples.c:198](../tests/examples.c#L198)
- [tests/forge-partial.c](../tests/forge-partial.c)
  - `zune_set_error()`: [tests/forge-partial.c:11](../tests/forge-partial.c#L11)
  - `zune_clear_error()`: [tests/forge-partial.c:17](../tests/forge-partial.c#L17)
  - `zune_get_error()`: [tests/forge-partial.c:18](../tests/forge-partial.c#L18)
  - `zune_autopsy_name()`: [tests/forge-partial.c:19](../tests/forge-partial.c#L19)
  - `check()`: [tests/forge-partial.c:21](../tests/forge-partial.c#L21)
  - `ptp_transaction()`: [tests/forge-partial.c:31](../tests/forge-partial.c#L31)
  - `reset()`: [tests/forge-partial.c:77](../tests/forge-partial.c#L77)
  - `main()`: [tests/forge-partial.c:83](../tests/forge-partial.c#L83)
- [tests/hd_art_album_sync.c](../tests/hd_art_album_sync.c)
  - `now()`: [tests/hd_art_album_sync.c:30](../tests/hd_art_album_sync.c#L30)
  - `check()`: [tests/hd_art_album_sync.c:31](../tests/hd_art_album_sync.c#L31)
  - `find()`: [tests/hd_art_album_sync.c:39](../tests/hd_art_album_sync.c#L39)
  - `prop()`: [tests/hd_art_album_sync.c:45](../tests/hd_art_album_sync.c#L45)
  - `set()`: [tests/hd_art_album_sync.c:54](../tests/hd_art_album_sync.c#L54)
  - `textprop()`: [tests/hd_art_album_sync.c:60](../tests/hd_art_album_sync.c#L60)
  - `copyout()`: [tests/hd_art_album_sync.c:66](../tests/hd_art_album_sync.c#L66)
  - `ptp_transaction()`: [tests/hd_art_album_sync.c:72](../tests/hd_art_album_sync.c#L72)
  - `write_plan()`: [tests/hd_art_album_sync.c:229](../tests/hd_art_album_sync.c#L229)
  - `setup()`: [tests/hd_art_album_sync.c:239](../tests/hd_art_album_sync.c#L239)
  - `teardown()`: [tests/hd_art_album_sync.c:270](../tests/hd_art_album_sync.c#L270)
  - `graph()`: [tests/hd_art_album_sync.c:271](../tests/hd_art_album_sync.c#L271)
  - `main()`: [tests/hd_art_album_sync.c:277](../tests/hd_art_album_sync.c#L277)
- [tests/hd_art_bind_ready.c](../tests/hd_art_bind_ready.c)
  - `clock_mock()`: [tests/hd_art_bind_ready.c:8](../tests/hd_art_bind_ready.c#L8)
  - `ptp_transaction()`: [tests/hd_art_bind_ready.c:9](../tests/hd_art_bind_ready.c#L9)
  - `snapshot_mock()`: [tests/hd_art_bind_ready.c:14](../tests/hd_art_bind_ready.c#L14)
  - `save_mock()`: [tests/hd_art_bind_ready.c:18](../tests/hd_art_bind_ready.c#L18)
  - `apply_mock()`: [tests/hd_art_bind_ready.c:21](../tests/hd_art_bind_ready.c#L21)
  - `restore_mock()`: [tests/hd_art_bind_ready.c:29](../tests/hd_art_bind_ready.c#L29)
  - `check()`: [tests/hd_art_bind_ready.c:32](../tests/hd_art_bind_ready.c#L32)
  - `setup()`: [tests/hd_art_bind_ready.c:33](../tests/hd_art_bind_ready.c#L33)
  - `prepare()`: [tests/hd_art_bind_ready.c:38](../tests/hd_art_bind_ready.c#L38)
  - `main()`: [tests/hd_art_bind_ready.c:39](../tests/hd_art_bind_ready.c#L39)
- [tests/hd_art_first_sync.c](../tests/hd_art_first_sync.c)
  - `mock_now()`: [tests/hd_art_first_sync.c:23](../tests/hd_art_first_sync.c#L23)
  - `check()`: [tests/hd_art_first_sync.c:24](../tests/hd_art_first_sync.c#L24)
  - `lookup()`: [tests/hd_art_first_sync.c:31](../tests/hd_art_first_sync.c#L31)
  - `response_data()`: [tests/hd_art_first_sync.c:37](../tests/hd_art_first_sync.c#L37)
  - `wire_string()`: [tests/hd_art_first_sync.c:44](../tests/hd_art_first_sync.c#L44)
  - `journal_before_write()`: [tests/hd_art_first_sync.c:52](../tests/hd_art_first_sync.c#L52)
  - `parse_creation()`: [tests/hd_art_first_sync.c:59](../tests/hd_art_first_sync.c#L59)
  - `ptp_transaction()`: [tests/hd_art_first_sync.c:122](../tests/hd_art_first_sync.c#L122)
  - `setup()`: [tests/hd_art_first_sync.c:419](../tests/hd_art_first_sync.c#L419)
  - `teardown()`: [tests/hd_art_first_sync.c:459](../tests/hd_art_first_sync.c#L459)
  - `prepare()`: [tests/hd_art_first_sync.c:466](../tests/hd_art_first_sync.c#L466)
  - `complete()`: [tests/hd_art_first_sync.c:471](../tests/hd_art_first_sync.c#L471)
  - `main()`: [tests/hd_art_first_sync.c:478](../tests/hd_art_first_sync.c#L478)
- [tests/hd_art_gallery.c](../tests/hd_art_gallery.c)
  - `check()`: [tests/hd_art_gallery.c:4](../tests/hd_art_gallery.c#L4)
  - `emit()`: [tests/hd_art_gallery.c:5](../tests/hd_art_gallery.c#L5)
  - `jpeg()`: [tests/hd_art_gallery.c:6](../tests/hd_art_gallery.c#L6)
  - `main()`: [tests/hd_art_gallery.c:21](../tests/hd_art_gallery.c#L21)
- [tests/hd_art_journal.c](../tests/hd_art_journal.c)
  - `connect_or_die()`: [tests/hd_art_journal.c:3](../tests/hd_art_journal.c#L3)
  - `main()`: [tests/hd_art_journal.c:5](../tests/hd_art_journal.c#L5)
- [tests/hd_artist_binding.c](../tests/hd_artist_binding.c)
  - `put16()`: [tests/hd_artist_binding.c:10](../tests/hd_artist_binding.c#L10)
  - `put32()`: [tests/hd_artist_binding.c:11](../tests/hd_artist_binding.c#L11)
  - `wire_ascii()`: [tests/hd_artist_binding.c:12](../tests/hd_artist_binding.c#L12)
  - `check()`: [tests/hd_artist_binding.c:17](../tests/hd_artist_binding.c#L17)
  - `reset()`: [tests/hd_artist_binding.c:20](../tests/hd_artist_binding.c#L20)
  - `ptp_transaction()`: [tests/hd_artist_binding.c:30](../tests/hd_artist_binding.c#L30)
  - `snapshot()`: [tests/hd_artist_binding.c:96](../tests/hd_artist_binding.c#L96)
  - `rejected_snapshot()`: [tests/hd_artist_binding.c:101](../tests/hd_artist_binding.c#L101)
  - `guard_before_write()`: [tests/hd_artist_binding.c:106](../tests/hd_artist_binding.c#L106)
  - `main()`: [tests/hd_artist_binding.c:109](../tests/hd_artist_binding.c#L109)
- [tests/hd_artist_index.c](../tests/hd_artist_index.c)
  - `zune_set_error()`: [tests/hd_artist_index.c:17](../tests/hd_artist_index.c#L17)
  - `zune_clear_error()`: [tests/hd_artist_index.c:18](../tests/hd_artist_index.c#L18)
  - `zune_get_error()`: [tests/hd_artist_index.c:19](../tests/hd_artist_index.c#L19)
  - `check()`: [tests/hd_artist_index.c:20](../tests/hd_artist_index.c#L20)
  - `reset_device()`: [tests/hd_artist_index.c:46](../tests/hd_artist_index.c#L46)
  - `transactions()`: [tests/hd_artist_index.c:52](../tests/hd_artist_index.c#L52)
  - `find_object()`: [tests/hd_artist_index.c:56](../tests/hd_artist_index.c#L56)
  - `wire()`: [tests/hd_artist_index.c:60](../tests/hd_artist_index.c#L60)
  - `catalog_text()`: [tests/hd_artist_index.c:65](../tests/hd_artist_index.c#L65)
  - `add_object()`: [tests/hd_artist_index.c:68](../tests/hd_artist_index.c#L68)
  - `add_artist()`: [tests/hd_artist_index.c:79](../tests/hd_artist_index.c#L79)
  - `put32()`: [tests/hd_artist_index.c:85](../tests/hd_artist_index.c#L85)
  - `serve_prop()`: [tests/hd_artist_index.c:88](../tests/hd_artist_index.c#L88)
  - `mtp_get_object_handles()`: [tests/hd_artist_index.c:117](../tests/hd_artist_index.c#L117)
  - `mtp_get_object_prop_value()`: [tests/hd_artist_index.c:129](../tests/hd_artist_index.c#L129)
  - `mtp_get_object_references()`: [tests/hd_artist_index.c:132](../tests/hd_artist_index.c#L132)
  - `zune_free_albums()`: [tests/hd_artist_index.c:141](../tests/hd_artist_index.c#L141)
  - `mtp_send_object()`: [tests/hd_artist_index.c:146](../tests/hd_artist_index.c#L146)
  - `create_from()`: [tests/hd_artist_index.c:150](../tests/hd_artist_index.c#L150)
  - `ptp_transaction()`: [tests/hd_artist_index.c:166](../tests/hd_artist_index.c#L166)
  - `device()`: [tests/hd_artist_index.c:199](../tests/hd_artist_index.c#L199)
  - `renew()`: [tests/hd_artist_index.c:204](../tests/hd_artist_index.c#L204)
  - `populate()`: [tests/hd_artist_index.c:216](../tests/hd_artist_index.c#L216)
  - `inspect_all()`: [tests/hd_artist_index.c:226](../tests/hd_artist_index.c#L226)
  - `ensure_all()`: [tests/hd_artist_index.c:234](../tests/hd_artist_index.c#L234)
  - `create_all()`: [tests/hd_artist_index.c:243](../tests/hd_artist_index.c#L243)
  - `main()`: [tests/hd_artist_index.c:257](../tests/hd_artist_index.c#L257)
- [tests/hd_artist_probe.c](../tests/hd_artist_probe.c)
  - `u16()`: [tests/hd_artist_probe.c:16](../tests/hd_artist_probe.c#L16)
  - `u32()`: [tests/hd_artist_probe.c:17](../tests/hd_artist_probe.c#L17)
  - `allocate()`: [tests/hd_artist_probe.c:18](../tests/hd_artist_probe.c#L18)
  - `ptp_transaction()`: [tests/hd_artist_probe.c:21](../tests/hd_artist_probe.c#L21)
  - `check()`: [tests/hd_artist_probe.c:105](../tests/hd_artist_probe.c#L105)
  - `reset()`: [tests/hd_artist_probe.c:109](../tests/hd_artist_probe.c#L109)
  - `run()`: [tests/hd_artist_probe.c:115](../tests/hd_artist_probe.c#L115)
  - `main()`: [tests/hd_artist_probe.c:123](../tests/hd_artist_probe.c#L123)
- [tests/hd_artist_replace.c](../tests/hd_artist_replace.c)
  - `zune_set_error()`: [tests/hd_artist_replace.c:43](../tests/hd_artist_replace.c#L43)
  - `zune_clear_error()`: [tests/hd_artist_replace.c:44](../tests/hd_artist_replace.c#L44)
  - `zune_get_error()`: [tests/hd_artist_replace.c:45](../tests/hd_artist_replace.c#L45)
  - `zune_free_albums()`: [tests/hd_artist_replace.c:46](../tests/hd_artist_replace.c#L46)
  - `check()`: [tests/hd_artist_replace.c:49](../tests/hd_artist_replace.c#L49)
  - `put16()`: [tests/hd_artist_replace.c:54](../tests/hd_artist_replace.c#L54)
  - `put32()`: [tests/hd_artist_replace.c:55](../tests/hd_artist_replace.c#L55)
  - `wire()`: [tests/hd_artist_replace.c:56](../tests/hd_artist_replace.c#L56)
  - `find()`: [tests/hd_artist_replace.c:61](../tests/hd_artist_replace.c#L61)
  - `has_artist()`: [tests/hd_artist_replace.c:65](../tests/hd_artist_replace.c#L65)
  - `add()`: [tests/hd_artist_replace.c:68](../tests/hd_artist_replace.c#L68)
  - `fixture()`: [tests/hd_artist_replace.c:76](../tests/hd_artist_replace.c#L76)
  - `reconnect()`: [tests/hd_artist_replace.c:95](../tests/hd_artist_replace.c#L95)
  - `op()`: [tests/hd_artist_replace.c:104](../tests/hd_artist_replace.c#L104)
  - `mtp_get_object_handles()`: [tests/hd_artist_replace.c:115](../tests/hd_artist_replace.c#L115)
  - `prop()`: [tests/hd_artist_replace.c:124](../tests/hd_artist_replace.c#L124)
  - `mtp_get_object_prop_value()`: [tests/hd_artist_replace.c:141](../tests/hd_artist_replace.c#L141)
  - `mtp_get_object_references()`: [tests/hd_artist_replace.c:149](../tests/hd_artist_replace.c#L149)
  - `mtp_send_object()`: [tests/hd_artist_replace.c:158](../tests/hd_artist_replace.c#L158)
  - `take_string()`: [tests/hd_artist_replace.c:164](../tests/hd_artist_replace.c#L164)
  - `ptp_transaction()`: [tests/hd_artist_replace.c:165](../tests/hd_artist_replace.c#L165)
  - `make_plan()`: [tests/hd_artist_replace.c:237](../tests/hd_artist_replace.c#L237)
  - `run()`: [tests/hd_artist_replace.c:242](../tests/hd_artist_replace.c#L242)
  - `save()`: [tests/hd_artist_replace.c:244](../tests/hd_artist_replace.c#L244)
  - `same_as_saved()`: [tests/hd_artist_replace.c:245](../tests/hd_artist_replace.c#L245)
  - `refused_before_writes()`: [tests/hd_artist_replace.c:246](../tests/hd_artist_replace.c#L246)
  - `test_clean()`: [tests/hd_artist_replace.c:252](../tests/hd_artist_replace.c#L252)
  - `test_every_cut()`: [tests/hd_artist_replace.c:283](../tests/hd_artist_replace.c#L283)
  - `test_plan_cuts()`: [tests/hd_artist_replace.c:313](../tests/hd_artist_replace.c#L313)
  - `mutate_parent()`: [tests/hd_artist_replace.c:325](../tests/hd_artist_replace.c#L325)
  - `test_refusals()`: [tests/hd_artist_replace.c:327](../tests/hd_artist_replace.c#L327)
  - `free_planned()`: [tests/hd_artist_replace.c:438](../tests/hd_artist_replace.c#L438)
  - `plan_both()`: [tests/hd_artist_replace.c:442](../tests/hd_artist_replace.c#L442)
  - `run_both()`: [tests/hd_artist_replace.c:446](../tests/hd_artist_replace.c#L446)
  - `reconnect_both()`: [tests/hd_artist_replace.c:452](../tests/hd_artist_replace.c#L452)
  - `both_complete()`: [tests/hd_artist_replace.c:459](../tests/hd_artist_replace.c#L459)
  - `test_batch_clean()`: [tests/hd_artist_replace.c:466](../tests/hd_artist_replace.c#L466)
  - `test_batch_cuts()`: [tests/hd_artist_replace.c:516](../tests/hd_artist_replace.c#L516)
  - `test_batch_refusals()`: [tests/hd_artist_replace.c:554](../tests/hd_artist_replace.c#L554)
  - `main()`: [tests/hd_artist_replace.c:642](../tests/hd_artist_replace.c#L642)
- [tests/hd_artwork_api.c](../tests/hd_artwork_api.c)
  - `test_now()`: [tests/hd_artwork_api.c:6](../tests/hd_artwork_api.c#L6)
  - `test_pause()`: [tests/hd_artwork_api.c:7](../tests/hd_artwork_api.c#L7)
  - `zune_set_error()`: [tests/hd_artwork_api.c:24](../tests/hd_artwork_api.c#L24)
  - `zune_clear_error()`: [tests/hd_artwork_api.c:25](../tests/hd_artwork_api.c#L25)
  - `zune_get_error()`: [tests/hd_artwork_api.c:26](../tests/hd_artwork_api.c#L26)
  - `mtp_get_object_handles()`: [tests/hd_artwork_api.c:27](../tests/hd_artwork_api.c#L27)
  - `mtp_get_object_prop_value()`: [tests/hd_artwork_api.c:33](../tests/hd_artwork_api.c#L33)
  - `mtp_get_object_references()`: [tests/hd_artwork_api.c:52](../tests/hd_artwork_api.c#L52)
  - `zune_free_albums()`: [tests/hd_artwork_api.c:55](../tests/hd_artwork_api.c#L55)
  - `mtp_send_object()`: [tests/hd_artwork_api.c:59](../tests/hd_artwork_api.c#L59)
  - `ptp_transaction()`: [tests/hd_artwork_api.c:62](../tests/hd_artwork_api.c#L62)
  - `check()`: [tests/hd_artwork_api.c:104](../tests/hd_artwork_api.c#L104)
  - `hd_test_cancel_soon()`: [tests/hd_artwork_api.c:107](../tests/hd_artwork_api.c#L107)
  - `device()`: [tests/hd_artwork_api.c:110](../tests/hd_artwork_api.c#L110)
  - `renew()`: [tests/hd_artwork_api.c:112](../tests/hd_artwork_api.c#L112)
  - `reset()`: [tests/hd_artwork_api.c:113](../tests/hd_artwork_api.c#L113)
  - `ready()`: [tests/hd_artwork_api.c:114](../tests/hd_artwork_api.c#L114)
  - `uncertain_ready()`: [tests/hd_artwork_api.c:115](../tests/hd_artwork_api.c#L115)
  - `progress_log()`: [tests/hd_artwork_api.c:117](../tests/hd_artwork_api.c#L117)
  - `emit_ok()`: [tests/hd_artwork_api.c:122](../tests/hd_artwork_api.c#L122)
  - `main()`: [tests/hd_artwork_api.c:123](../tests/hd_artwork_api.c#L123)
- [tests/hd_artwork_enrollment.c](../tests/hd_artwork_enrollment.c)
  - `zune_set_error()`: [tests/hd_artwork_enrollment.c:14](../tests/hd_artwork_enrollment.c#L14)
  - `zune_clear_error()`: [tests/hd_artwork_enrollment.c:15](../tests/hd_artwork_enrollment.c#L15)
  - `zune_get_error()`: [tests/hd_artwork_enrollment.c:16](../tests/hd_artwork_enrollment.c#L16)
  - `mtp_get_object_handles()`: [tests/hd_artwork_enrollment.c:17](../tests/hd_artwork_enrollment.c#L17)
  - `mtp_get_object_prop_value()`: [tests/hd_artwork_enrollment.c:24](../tests/hd_artwork_enrollment.c#L24)
  - `mtp_get_object_references()`: [tests/hd_artwork_enrollment.c:35](../tests/hd_artwork_enrollment.c#L35)
  - `mtp_send_object()`: [tests/hd_artwork_enrollment.c:36](../tests/hd_artwork_enrollment.c#L36)
  - `zune_free_albums()`: [tests/hd_artwork_enrollment.c:37](../tests/hd_artwork_enrollment.c#L37)
  - `put16()`: [tests/hd_artwork_enrollment.c:39](../tests/hd_artwork_enrollment.c#L39)
  - `put32()`: [tests/hd_artwork_enrollment.c:40](../tests/hd_artwork_enrollment.c#L40)
  - `wire_ascii()`: [tests/hd_artwork_enrollment.c:41](../tests/hd_artwork_enrollment.c#L41)
  - `check()`: [tests/hd_artwork_enrollment.c:46](../tests/hd_artwork_enrollment.c#L46)
  - `reset()`: [tests/hd_artwork_enrollment.c:49](../tests/hd_artwork_enrollment.c#L49)
  - `ptp_transaction()`: [tests/hd_artwork_enrollment.c:61](../tests/hd_artwork_enrollment.c#L61)
  - `snapshot()`: [tests/hd_artwork_enrollment.c:136](../tests/hd_artwork_enrollment.c#L136)
  - `main()`: [tests/hd_artwork_enrollment.c:141](../tests/hd_artwork_enrollment.c#L141)
- [tests/hd_cli_teardown.c](../tests/hd_cli_teardown.c)
  - `close_usb()`: [tests/hd_cli_teardown.c:5](../tests/hd_cli_teardown.c#L5)
  - `zune_sever()`: [tests/hd_cli_teardown.c:11](../tests/hd_cli_teardown.c#L11)
  - `device()`: [tests/hd_cli_teardown.c:16](../tests/hd_cli_teardown.c#L16)
  - `check()`: [tests/hd_cli_teardown.c:22](../tests/hd_cli_teardown.c#L22)
  - `main()`: [tests/hd_cli_teardown.c:23](../tests/hd_cli_teardown.c#L23)
- [tests/hd_http_init.c](../tests/hd_http_init.c)
  - `ptp_transaction()`: [tests/hd_http_init.c:12](../tests/hd_http_init.c#L12)
  - `check()`: [tests/hd_http_init.c:64](../tests/hd_http_init.c#L64)
  - `reset()`: [tests/hd_http_init.c:68](../tests/hd_http_init.c#L68)
  - `report()`: [tests/hd_http_init.c:74](../tests/hd_http_init.c#L74)
  - `full_tests()`: [tests/hd_http_init.c:82](../tests/hd_http_init.c#L82)
  - `main()`: [tests/hd_http_init.c:122](../tests/hd_http_init.c#L122)
- [tests/hd_image_server.c](../tests/hd_image_server.c)
  - `emit()`: [tests/hd_image_server.c:15](../tests/hd_image_server.c#L15)
  - `init()`: [tests/hd_image_server.c:25](../tests/hd_image_server.c#L25)
  - `packet()`: [tests/hd_image_server.c:35](../tests/hd_image_server.c#L35)
  - `input()`: [tests/hd_image_server.c:57](../tests/hd_image_server.c#L57)
  - `handshake()`: [tests/hd_image_server.c:63](../tests/hd_image_server.c#L63)
  - `image_test()`: [tests/hd_image_server.c:72](../tests/hd_image_server.c#L72)
  - `bad_and_retransmit()`: [tests/hd_image_server.c:107](../tests/hd_image_server.c#L107)
  - `dns_query()`: [tests/hd_image_server.c:137](../tests/hd_image_server.c#L137)
  - `dns_test()`: [tests/hd_image_server.c:157](../tests/hd_image_server.c#L157)
  - `route_test()`: [tests/hd_image_server.c:189](../tests/hd_image_server.c#L189)
  - `failed_emit()`: [tests/hd_image_server.c:199](../tests/hd_image_server.c#L199)
  - `rejection_test()`: [tests/hd_image_server.c:205](../tests/hd_image_server.c#L205)
  - `mss_and_fragment_test()`: [tests/hd_image_server.c:245](../tests/hd_image_server.c#L245)
  - `udp_test()`: [tests/hd_image_server.c:280](../tests/hd_image_server.c#L280)
  - `fwlink_diagnostic_test()`: [tests/hd_image_server.c:307](../tests/hd_image_server.c#L307)
  - `element()`: [tests/hd_image_server.c:347](../tests/hd_image_server.c#L347)
  - `collect_response()`: [tests/hd_image_server.c:355](../tests/hd_image_server.c#L355)
  - `catalog_test()`: [tests/hd_image_server.c:387](../tests/hd_image_server.c#L387)
  - `catalog_configuration_test()`: [tests/hd_image_server.c:504](../tests/hd_image_server.c#L504)
  - `multi_init()`: [tests/hd_image_server.c:559](../tests/hd_image_server.c#L559)
  - `multi_asset_test()`: [tests/hd_image_server.c:579](../tests/hd_image_server.c#L579)
  - `multi_validation_test()`: [tests/hd_image_server.c:687](../tests/hd_image_server.c#L687)
  - `separate_roles_test()`: [tests/hd_image_server.c:739](../tests/hd_image_server.c#L739)
  - `multi_interleaved_test()`: [tests/hd_image_server.c:810](../tests/hd_image_server.c#L810)
  - `biography_test()`: [tests/hd_image_server.c:853](../tests/hd_image_server.c#L853)
  - `port_input()`: [tests/hd_image_server.c:908](../tests/hd_image_server.c#L908)
  - `concurrent_capacity_test()`: [tests/hd_image_server.c:915](../tests/hd_image_server.c#L915)
  - `table_init()`: [tests/hd_image_server.c:987](../tests/hd_image_server.c#L987)
  - `catalog_table_test()`: [tests/hd_image_server.c:999](../tests/hd_image_server.c#L999)
  - `main()`: [tests/hd_image_server.c:1052](../tests/hd_image_server.c#L1052)
- [tests/hd_network_probe.c](../tests/hd_network_probe.c)
  - `test_now()`: [tests/hd_network_probe.c:12](../tests/hd_network_probe.c#L12)
  - `test_pause()`: [tests/hd_network_probe.c:13](../tests/hd_network_probe.c#L13)
  - `check()`: [tests/hd_network_probe.c:14](../tests/hd_network_probe.c#L14)
  - `save()`: [tests/hd_network_probe.c:15](../tests/hd_network_probe.c#L15)
  - `init()`: [tests/hd_network_probe.c:16](../tests/hd_network_probe.c#L16)
  - `set_length()`: [tests/hd_network_probe.c:17](../tests/hd_network_probe.c#L17)
  - `ip_packet()`: [tests/hd_network_probe.c:18](../tests/hd_network_probe.c#L18)
  - `negotiate()`: [tests/hd_network_probe.c:26](../tests/hd_network_probe.c#L26)
  - `callback()`: [tests/hd_network_probe.c:34](../tests/hd_network_probe.c#L34)
  - `state_tests()`: [tests/hd_network_probe.c:35](../tests/hd_network_probe.c#L35)
  - `framing_tests()`: [tests/hd_network_probe.c:68](../tests/hd_network_probe.c#L68)
  - `diagnostic_tests()`: [tests/hd_network_probe.c:81](../tests/hd_network_probe.c#L81)
  - `startup_reply()`: [tests/hd_network_probe.c:94](../tests/hd_network_probe.c#L94)
  - `startup_tests()`: [tests/hd_network_probe.c:98](../tests/hd_network_probe.c#L98)
  - `ptp_transaction()`: [tests/hd_network_probe.c:173](../tests/hd_network_probe.c#L173)
  - `lifecycle_tick()`: [tests/hd_network_probe.c:212](../tests/hd_network_probe.c#L212)
  - `budget_tick()`: [tests/hd_network_probe.c:220](../tests/hd_network_probe.c#L220)
  - `run_transport()`: [tests/hd_network_probe.c:226](../tests/hd_network_probe.c#L226)
  - `image_emit()`: [tests/hd_network_probe.c:325](../tests/hd_network_probe.c#L325)
  - `image_input()`: [tests/hd_network_probe.c:326](../tests/hd_network_probe.c#L326)
  - `observed_ack_budget_test()`: [tests/hd_network_probe.c:327](../tests/hd_network_probe.c#L327)
  - `hold_tick()`: [tests/hd_network_probe.c:361](../tests/hd_network_probe.c#L361)
  - `hold_tests()`: [tests/hd_network_probe.c:367](../tests/hd_network_probe.c#L367)
  - `main()`: [tests/hd_network_probe.c:397](../tests/hd_network_probe.c#L397)
- [tests/hd_tunnel_probe.c](../tests/hd_tunnel_probe.c)
  - `fake_now()`: [tests/hd_tunnel_probe.c:28](../tests/hd_tunnel_probe.c#L28)
  - `fake_pause()`: [tests/hd_tunnel_probe.c:29](../tests/hd_tunnel_probe.c#L29)
  - `check()`: [tests/hd_tunnel_probe.c:32](../tests/hd_tunnel_probe.c#L32)
  - `payload()`: [tests/hd_tunnel_probe.c:36](../tests/hd_tunnel_probe.c#L36)
  - `ptp_transaction()`: [tests/hd_tunnel_probe.c:40](../tests/hd_tunnel_probe.c#L40)
  - `reset()`: [tests/hd_tunnel_probe.c:122](../tests/hd_tunnel_probe.c#L122)
  - `run()`: [tests/hd_tunnel_probe.c:127](../tests/hd_tunnel_probe.c#L127)
  - `codec_tests()`: [tests/hd_tunnel_probe.c:134](../tests/hd_tunnel_probe.c#L134)
  - `main()`: [tests/hd_tunnel_probe.c:168](../tests/hd_tunnel_probe.c#L168)
- [tests/honest-failures.c](../tests/honest-failures.c)
  - `clear_error()`: [tests/honest-failures.c:14](../tests/honest-failures.c#L14)
  - `copy_of()`: [tests/honest-failures.c:16](../tests/honest-failures.c#L16)
  - `ptp_transaction()`: [tests/honest-failures.c:23](../tests/honest-failures.c#L23)
  - `check()`: [tests/honest-failures.c:75](../tests/honest-failures.c#L75)
  - `main()`: [tests/honest-failures.c:81](../tests/honest-failures.c#L81)
- [tests/media_capabilities.c](../tests/media_capabilities.c)
  - `ptp_transaction()`: [tests/media_capabilities.c:12](../tests/media_capabilities.c#L12)
  - `check()`: [tests/media_capabilities.c:55](../tests/media_capabilities.c#L55)
  - `report()`: [tests/media_capabilities.c:61](../tests/media_capabilities.c#L61)
  - `main()`: [tests/media_capabilities.c:77](../tests/media_capabilities.c#L77)
- [tests/media_prep.c](../tests/media_prep.c)
  - `zune_set_error()`: [tests/media_prep.c:8](../tests/media_prep.c#L8)
  - `zune_clear_error()`: [tests/media_prep.c:16](../tests/media_prep.c#L16)
  - `exists()`: [tests/media_prep.c:18](../tests/media_prep.c#L18)
  - `main()`: [tests/media_prep.c:24](../tests/media_prep.c#L24)
- [tests/metadata_probe.c](../tests/metadata_probe.c)
  - `zune_set_error()`: [tests/metadata_probe.c:7](../tests/metadata_probe.c#L7)
  - `zune_clear_error()`: [tests/metadata_probe.c:8](../tests/metadata_probe.c#L8)
  - `check()`: [tests/metadata_probe.c:11](../tests/metadata_probe.c#L11)
  - `same()`: [tests/metadata_probe.c:17](../tests/metadata_probe.c#L17)
  - `empty()`: [tests/metadata_probe.c:21](../tests/metadata_probe.c#L21)
  - `load()`: [tests/metadata_probe.c:27](../tests/metadata_probe.c#L27)
  - `main()`: [tests/metadata_probe.c:34](../tests/metadata_probe.c#L34)
- [tests/mtp-helpers.c](../tests/mtp-helpers.c)
  - `check()`: [tests/mtp-helpers.c:7](../tests/mtp-helpers.c#L7)
  - `mtp_get_prop_desc()`: [tests/mtp-helpers.c:17](../tests/mtp-helpers.c#L17)
  - `mtp_get_object_prop_value()`: [tests/mtp-helpers.c:27](../tests/mtp-helpers.c#L27)
  - `mtp_ucs2_to_string()`: [tests/mtp-helpers.c:33](../tests/mtp-helpers.c#L33)
  - `desc()`: [tests/mtp-helpers.c:41](../tests/mtp-helpers.c#L41)
  - `main()`: [tests/mtp-helpers.c:49](../tests/mtp-helpers.c#L49)
- [tests/mtp-unpack.c](../tests/mtp-unpack.c)
  - `ptp_transaction()`: [tests/mtp-unpack.c:15](../tests/mtp-unpack.c#L15)
  - `check()`: [tests/mtp-unpack.c:36](../tests/mtp-unpack.c#L36)
  - `put32()`: [tests/mtp-unpack.c:42](../tests/mtp-unpack.c#L42)
  - `array_reply()`: [tests/mtp-unpack.c:47](../tests/mtp-unpack.c#L47)
  - `storage_ids()`: [tests/mtp-unpack.c:55](../tests/mtp-unpack.c#L55)
  - `references()`: [tests/mtp-unpack.c:58](../tests/mtp-unpack.c#L58)
  - `handles()`: [tests/mtp-unpack.c:61](../tests/mtp-unpack.c#L61)
  - `uint32_arrays()`: [tests/mtp-unpack.c:65](../tests/mtp-unpack.c#L65)
  - `props_supported()`: [tests/mtp-unpack.c:100](../tests/mtp-unpack.c#L100)
  - `outbound_arrays()`: [tests/mtp-unpack.c:112](../tests/mtp-unpack.c#L112)
  - `put_string()`: [tests/mtp-unpack.c:131](../tests/mtp-unpack.c#L131)
  - `device_info()`: [tests/mtp-unpack.c:138](../tests/mtp-unpack.c#L138)
  - `devinfo()`: [tests/mtp-unpack.c:157](../tests/mtp-unpack.c#L157)
  - `main()`: [tests/mtp-unpack.c:192](../tests/mtp-unpack.c#L192)
- [tests/mtpz-keys.c](../tests/mtpz-keys.c)
  - `check()`: [tests/mtpz-keys.c:18](../tests/mtpz-keys.c#L18)
  - `__wrap_fopen()`: [tests/mtpz-keys.c:30](../tests/mtpz-keys.c#L30)
  - `__wrap_free()`: [tests/mtpz-keys.c:43](../tests/mtpz-keys.c#L43)
  - `__wrap_gcry_control()`: [tests/mtpz-keys.c:68](../tests/mtpz-keys.c#L68)
  - `__wrap_gcry_check_version()`: [tests/mtpz-keys.c:74](../tests/mtpz-keys.c#L74)
  - `repeat()`: [tests/mtpz-keys.c:84](../tests/mtpz-keys.c#L84)
  - `write_keys()`: [tests/mtpz-keys.c:89](../tests/mtpz-keys.c#L89)
  - `tap()`: [tests/mtpz-keys.c:106](../tests/mtpz-keys.c#L106)
  - `remove_keys()`: [tests/mtpz-keys.c:114](../tests/mtpz-keys.c#L114)
  - `main()`: [tests/mtpz-keys.c:120](../tests/mtpz-keys.c#L120)
- [tests/mtpz-nullcheck.c](../tests/mtpz-nullcheck.c)
  - `test_malloc()`: [tests/mtpz-nullcheck.c:22](../tests/mtpz-nullcheck.c#L22)
  - `test_calloc()`: [tests/mtpz-nullcheck.c:23](../tests/mtpz-nullcheck.c#L23)
  - `test_strdup()`: [tests/mtpz-nullcheck.c:25](../tests/mtpz-nullcheck.c#L25)
  - `check()`: [tests/mtpz-nullcheck.c:35](../tests/mtpz-nullcheck.c#L35)
  - `mpi_hex()`: [tests/mtpz-nullcheck.c:47](../tests/mtpz-nullcheck.c#L47)
  - `install_keys()`: [tests/mtpz-nullcheck.c:62](../tests/mtpz-nullcheck.c#L62)
  - `build_response()`: [tests/mtpz-nullcheck.c:89](../tests/mtpz-nullcheck.c#L89)
  - `ptp_transaction()`: [tests/mtpz-nullcheck.c:139](../tests/mtpz-nullcheck.c#L139)
  - `ptp_set_device_prop_value()`: [tests/mtpz-nullcheck.c:167](../tests/mtpz-nullcheck.c#L167)
  - `main()`: [tests/mtpz-nullcheck.c:172](../tests/mtpz-nullcheck.c#L172)
- [tests/orphan_tracks.c](../tests/orphan_tracks.c)
  - `check()`: [tests/orphan_tracks.c:12](../tests/orphan_tracks.c#L12)
  - `zune_set_error()`: [tests/orphan_tracks.c:17](../tests/orphan_tracks.c#L17)
  - `zune_clear_error()`: [tests/orphan_tracks.c:20](../tests/orphan_tracks.c#L20)
  - `zune_autopsy_name()`: [tests/orphan_tracks.c:21](../tests/orphan_tracks.c#L21)
  - `zune_get_albums_checked()`: [tests/orphan_tracks.c:26](../tests/orphan_tracks.c#L26)
  - `mtp_set_object_prop_value_str()`: [tests/orphan_tracks.c:43](../tests/orphan_tracks.c#L43)
  - `mtp_set_object_prop_value_u16()`: [tests/orphan_tracks.c:48](../tests/orphan_tracks.c#L48)
  - `zune_free_tracks()`: [tests/orphan_tracks.c:52](../tests/orphan_tracks.c#L52)
  - `mtp_get_object_handles()`: [tests/orphan_tracks.c:65](../tests/orphan_tracks.c#L65)
  - `mtp_get_object_info()`: [tests/orphan_tracks.c:75](../tests/orphan_tracks.c#L75)
  - `mtp_free_object_info()`: [tests/orphan_tracks.c:91](../tests/orphan_tracks.c#L91)
  - `text()`: [tests/orphan_tracks.c:95](../tests/orphan_tracks.c#L95)
  - `mtp_ucs2_to_string()`: [tests/orphan_tracks.c:103](../tests/orphan_tracks.c#L103)
  - `mtp_get_object_prop_value()`: [tests/orphan_tracks.c:106](../tests/orphan_tracks.c#L106)
  - `device()`: [tests/orphan_tracks.c:124](../tests/orphan_tracks.c#L124)
  - `reset()`: [tests/orphan_tracks.c:129](../tests/orphan_tracks.c#L129)
  - `find()`: [tests/orphan_tracks.c:133](../tests/orphan_tracks.c#L133)
  - `main()`: [tests/orphan_tracks.c:138](../tests/orphan_tracks.c#L138)
- [tests/photo-upload.c](../tests/photo-upload.c)
  - `zune_set_error()`: [tests/photo-upload.c:14](../tests/photo-upload.c#L14)
  - `zune_clear_error()`: [tests/photo-upload.c:22](../tests/photo-upload.c#L22)
  - `zune_get_error()`: [tests/photo-upload.c:23](../tests/photo-upload.c#L23)
  - `zune_autopsy_name()`: [tests/photo-upload.c:24](../tests/photo-upload.c#L24)
  - `zune_is_aborted()`: [tests/photo-upload.c:25](../tests/photo-upload.c#L25)
  - `zune_unjam()`: [tests/photo-upload.c:26](../tests/photo-upload.c#L26)
  - `add_folder()`: [tests/photo-upload.c:48](../tests/photo-upload.c#L48)
  - `object_info_for()`: [tests/photo-upload.c:55](../tests/photo-upload.c#L55)
  - `ptp_transaction()`: [tests/photo-upload.c:72](../tests/photo-upload.c#L72)
  - `check()`: [tests/photo-upload.c:154](../tests/photo-upload.c#L154)
  - `write_file()`: [tests/photo-upload.c:160](../tests/photo-upload.c#L160)
  - `temp_files()`: [tests/photo-upload.c:166](../tests/photo-upload.c#L166)
  - `reset_counters()`: [tests/photo-upload.c:176](../tests/photo-upload.c#L176)
  - `main()`: [tests/photo-upload.c:182](../tests/photo-upload.c#L182)
- [tests/podcast-state.c](../tests/podcast-state.c)
  - `check()`: [tests/podcast-state.c:6](../tests/podcast-state.c#L6)
  - `zune_set_error()`: [tests/podcast-state.c:9](../tests/podcast-state.c#L9)
  - `zune_clear_error()`: [tests/podcast-state.c:11](../tests/podcast-state.c#L11)
  - `zune_get_error()`: [tests/podcast-state.c:12](../tests/podcast-state.c#L12)
  - `put32()`: [tests/podcast-state.c:13](../tests/podcast-state.c#L13)
  - `put16()`: [tests/podcast-state.c:15](../tests/podcast-state.c#L15)
  - `fixture()`: [tests/podcast-state.c:19](../tests/podcast-state.c#L19)
  - `parse()`: [tests/podcast-state.c:38](../tests/podcast-state.c#L38)
  - `fake_read()`: [tests/podcast-state.c:49](../tests/podcast-state.c#L49)
  - `fake_write()`: [tests/podcast-state.c:60](../tests/podcast-state.c#L60)
  - `transport_fixture()`: [tests/podcast-state.c:68](../tests/podcast-state.c#L68)
  - `get()`: [tests/podcast-state.c:75](../tests/podcast-state.c#L75)
  - `main()`: [tests/podcast-state.c:84](../tests/podcast-state.c#L84)
- [tests/podcasts.c](../tests/podcasts.c)
  - `read32()`: [tests/podcasts.c:14](../tests/podcasts.c#L14)
  - `read16()`: [tests/podcasts.c:15](../tests/podcasts.c#L15)
  - `put32()`: [tests/podcasts.c:16](../tests/podcasts.c#L16)
  - `check()`: [tests/podcasts.c:17](../tests/podcasts.c#L17)
  - `zune_set_error()`: [tests/podcasts.c:18](../tests/podcasts.c#L18)
  - `zune_clear_error()`: [tests/podcasts.c:19](../tests/podcasts.c#L19)
  - `zune_get_error()`: [tests/podcasts.c:20](../tests/podcasts.c#L20)
  - `object()`: [tests/podcasts.c:21](../tests/podcasts.c#L21)
  - `prop()`: [tests/podcasts.c:22](../tests/podcasts.c#L22)
  - `reply()`: [tests/podcasts.c:23](../tests/podcasts.c#L23)
  - `reset()`: [tests/podcasts.c:24](../tests/podcasts.c#L24)
  - `duplicate()`: [tests/podcasts.c:29](../tests/podcasts.c#L29)
  - `type_for()`: [tests/podcasts.c:33](../tests/podcasts.c#L33)
  - `ptp_transaction()`: [tests/podcasts.c:40](../tests/podcasts.c#L40)
  - `forge()`: [tests/podcasts.c:121](../tests/podcasts.c#L121)
  - `main()`: [tests/podcasts.c:122](../tests/podcasts.c#L122)
- [tests/ptp-cancel.c](../tests/ptp-cancel.c)
  - `usleep()`: [tests/ptp-cancel.c:20](../tests/ptp-cancel.c#L20)
  - `__wrap_clock_gettime()`: [tests/ptp-cancel.c:22](../tests/ptp-cancel.c#L22)
  - `check()`: [tests/ptp-cancel.c:30](../tests/ptp-cancel.c#L30)
  - `put16()`: [tests/ptp-cancel.c:45](../tests/ptp-cancel.c#L45)
  - `put32()`: [tests/ptp-cancel.c:46](../tests/ptp-cancel.c#L46)
  - `fake_write()`: [tests/ptp-cancel.c:48](../tests/ptp-cancel.c#L48)
  - `fake_read()`: [tests/ptp-cancel.c:58](../tests/ptp-cancel.c#L58)
  - `fake_clear_halt()`: [tests/ptp-cancel.c:78](../tests/ptp-cancel.c#L78)
  - `fake_class()`: [tests/ptp-cancel.c:84](../tests/ptp-cancel.c#L84)
  - `reset()`: [tests/ptp-cancel.c:107](../tests/ptp-cancel.c#L107)
  - `session()`: [tests/ptp-cancel.c:114](../tests/ptp-cancel.c#L114)
  - `main()`: [tests/ptp-cancel.c:123](../tests/ptp-cancel.c#L123)
- [tests/ptp-stale.c](../tests/ptp-stale.c)
  - `check()`: [tests/ptp-stale.c:17](../tests/ptp-stale.c#L17)
  - `zune_set_error()`: [tests/ptp-stale.c:23](../tests/ptp-stale.c#L23)
  - `zune_clear_error()`: [tests/ptp-stale.c:29](../tests/ptp-stale.c#L29)
  - `zune_get_error()`: [tests/ptp-stale.c:30](../tests/ptp-stale.c#L30)
  - `zune_autopsy_name()`: [tests/ptp-stale.c:31](../tests/ptp-stale.c#L31)
  - `zune_is_aborted()`: [tests/ptp-stale.c:32](../tests/ptp-stale.c#L32)
  - `usleep()`: [tests/ptp-stale.c:36](../tests/ptp-stale.c#L36)
  - `__wrap_clock_gettime()`: [tests/ptp-stale.c:38](../tests/ptp-stale.c#L38)
  - `put16()`: [tests/ptp-stale.c:51](../tests/ptp-stale.c#L51)
  - `put32()`: [tests/ptp-stale.c:52](../tests/ptp-stale.c#L52)
  - `enqueue()`: [tests/ptp-stale.c:54](../tests/ptp-stale.c#L54)
  - `pending()`: [tests/ptp-stale.c:62](../tests/ptp-stale.c#L62)
  - `reset()`: [tests/ptp-stale.c:63](../tests/ptp-stale.c#L63)
  - `response()`: [tests/ptp-stale.c:70](../tests/ptp-stale.c#L70)
  - `pattern()`: [tests/ptp-stale.c:76](../tests/ptp-stale.c#L76)
  - `data()`: [tests/ptp-stale.c:79](../tests/ptp-stale.c#L79)
  - `fake_read()`: [tests/ptp-stale.c:90](../tests/ptp-stale.c#L90)
  - `fake_write()`: [tests/ptp-stale.c:115](../tests/ptp-stale.c#L115)
  - `fake_halt()`: [tests/ptp-stale.c:127](../tests/ptp-stale.c#L127)
  - `session()`: [tests/ptp-stale.c:135](../tests/ptp-stale.c#L135)
  - `nodata()`: [tests/ptp-stale.c:144](../tests/ptp-stale.c#L144)
  - `getdata()`: [tests/ptp-stale.c:149](../tests/ptp-stale.c#L149)
  - `pattern_ok()`: [tests/ptp-stale.c:154](../tests/ptp-stale.c#L154)
  - `ptp_cases()`: [tests/ptp-stale.c:159](../tests/ptp-stale.c#L159)
  - `upload_case()`: [tests/ptp-stale.c:347](../tests/ptp-stale.c#L347)
  - `main()`: [tests/ptp-stale.c:390](../tests/ptp-stale.c#L390)
- [tests/ptp_file_adapter.c](../tests/ptp_file_adapter.c)
  - `ptp_transaction_file()`: [tests/ptp_file_adapter.c:8](../tests/ptp_file_adapter.c#L8)
- [tests/ptp_optional_data.c](../tests/ptp_optional_data.c)
  - `put16()`: [tests/ptp_optional_data.c:9](../tests/ptp_optional_data.c#L9)
  - `put32()`: [tests/ptp_optional_data.c:10](../tests/ptp_optional_data.c#L10)
  - `packet()`: [tests/ptp_optional_data.c:11](../tests/ptp_optional_data.c#L11)
  - `read_usb()`: [tests/ptp_optional_data.c:15](../tests/ptp_optional_data.c#L15)
  - `write_usb()`: [tests/ptp_optional_data.c:21](../tests/ptp_optional_data.c#L21)
  - `reset()`: [tests/ptp_optional_data.c:27](../tests/ptp_optional_data.c#L27)
  - `run()`: [tests/ptp_optional_data.c:28](../tests/ptp_optional_data.c#L28)
  - `idle()`: [tests/ptp_optional_data.c:40](../tests/ptp_optional_data.c#L40)
  - `main()`: [tests/ptp_optional_data.c:41](../tests/ptp_optional_data.c#L41)
- [tests/run-abort-flags.sh](../tests/run-abort-flags.sh)
- [tests/run-artist-index.sh](../tests/run-artist-index.sh)
- [tests/run-artist-reuse.sh](../tests/run-artist-reuse.sh)
- [tests/run-audiobook-gate.sh](../tests/run-audiobook-gate.sh)
- [tests/run-audiobook-protocol.sh](../tests/run-audiobook-protocol.sh)
- [tests/run-brand-limits.sh](../tests/run-brand-limits.sh)
- [tests/run-error-convention.sh](../tests/run-error-convention.sh)
- [tests/run-examples.sh](../tests/run-examples.sh)
- [tests/run-forge-partial.sh](../tests/run-forge-partial.sh)
- [tests/run-fuzz-smoke.sh](../tests/run-fuzz-smoke.sh)
- [tests/run-hd-art-album-cli.sh](../tests/run-hd-art-album-cli.sh)
- [tests/run-hd-art-album-sync.sh](../tests/run-hd-art-album-sync.sh)
- [tests/run-hd-art-bind-ready.sh](../tests/run-hd-art-bind-ready.sh)
- [tests/run-hd-art-first-sync.sh](../tests/run-hd-art-first-sync.sh)
- [tests/run-hd-art-gallery-cli.sh](../tests/run-hd-art-gallery-cli.sh)
- [tests/run-hd-art-gallery.sh](../tests/run-hd-art-gallery.sh)
- [tests/run-hd-art-journal.sh](../tests/run-hd-art-journal.sh)
- [tests/run-hd-artist-binding.sh](../tests/run-hd-artist-binding.sh)
- [tests/run-hd-artist-index.sh](../tests/run-hd-artist-index.sh)
- [tests/run-hd-artist-probe.sh](../tests/run-hd-artist-probe.sh)
- [tests/run-hd-artist-replace.sh](../tests/run-hd-artist-replace.sh)
- [tests/run-hd-artwork-api.sh](../tests/run-hd-artwork-api.sh)
- [tests/run-hd-artwork-enrollment.sh](../tests/run-hd-artwork-enrollment.sh)
- [tests/run-hd-cli-teardown.sh](../tests/run-hd-cli-teardown.sh)
- [tests/run-hd-http-init.sh](../tests/run-hd-http-init.sh)
- [tests/run-hd-image-server.sh](../tests/run-hd-image-server.sh)
- [tests/run-hd-network-probe.sh](../tests/run-hd-network-probe.sh)
- [tests/run-hd-tunnel-probe.sh](../tests/run-hd-tunnel-probe.sh)
- [tests/run-honest-failures.sh](../tests/run-honest-failures.sh)
- [tests/run-media-capabilities.sh](../tests/run-media-capabilities.sh)
- [tests/run-media-prep.sh](../tests/run-media-prep.sh)
- [tests/run-metadata-probe.sh](../tests/run-metadata-probe.sh)
- [tests/run-mtp-unpack.sh](../tests/run-mtp-unpack.sh)
- [tests/run-mtpz-keys.sh](../tests/run-mtpz-keys.sh)
- [tests/run-mtpz-nullcheck.sh](../tests/run-mtpz-nullcheck.sh)
- [tests/run-orphan-tracks.sh](../tests/run-orphan-tracks.sh)
- [tests/run-photo-upload.sh](../tests/run-photo-upload.sh)
- [tests/run-podcast-state.sh](../tests/run-podcast-state.sh)
- [tests/run-podcasts.sh](../tests/run-podcasts.sh)
- [tests/run-ptp-cancel.sh](../tests/run-ptp-cancel.sh)
- [tests/run-ptp-optional-data.sh](../tests/run-ptp-optional-data.sh)
- [tests/run-ptp-stale.sh](../tests/run-ptp-stale.sh)
- [tests/run-send-retry.sh](../tests/run-send-retry.sh)
- [tests/run-shrink-giants.sh](../tests/run-shrink-giants.sh)
- [tests/run-spoken-inventory.sh](../tests/run-spoken-inventory.sh)
- [tests/run-symbols.sh](../tests/run-symbols.sh)
- [tests/run-sync-notify.sh](../tests/run-sync-notify.sh)
- [tests/run-tool-exec.sh](../tests/run-tool-exec.sh)
- [tests/run-transcode-profiles.sh](../tests/run-transcode-profiles.sh)
- [tests/run-upload-engine.sh](../tests/run-upload-engine.sh)
- [tests/run-upload-stream.sh](../tests/run-upload-stream.sh)
- [tests/run-vault.sh](../tests/run-vault.sh)
- [tests/run-video-named.sh](../tests/run-video-named.sh)
- [tests/run-wiretap.sh](../tests/run-wiretap.sh)
- [tests/run-zmdb-capacity.sh](../tests/run-zmdb-capacity.sh)
- [tests/run-zmdb-hostile.sh](../tests/run-zmdb-hostile.sh)
- [tests/run-zmdb-patience.sh](../tests/run-zmdb-patience.sh)
- [tests/run-zmdb-transport.sh](../tests/run-zmdb-transport.sh)
- [tests/send-retry.c](../tests/send-retry.c)
  - `zune_set_error()`: [tests/send-retry.c:16](../tests/send-retry.c#L16)
  - `zune_clear_error()`: [tests/send-retry.c:22](../tests/send-retry.c#L22)
  - `zune_get_error()`: [tests/send-retry.c:23](../tests/send-retry.c#L23)
  - `zune_autopsy_name()`: [tests/send-retry.c:24](../tests/send-retry.c#L24)
  - `zune_is_aborted()`: [tests/send-retry.c:28](../tests/send-retry.c#L28)
  - `zune_unjam()`: [tests/send-retry.c:29](../tests/send-retry.c#L29)
  - `ptp_transaction()`: [tests/send-retry.c:31](../tests/send-retry.c#L31)
  - `check()`: [tests/send-retry.c:68](../tests/send-retry.c#L68)
  - `reset()`: [tests/send-retry.c:74](../tests/send-retry.c#L74)
  - `write_file()`: [tests/send-retry.c:80](../tests/send-retry.c#L80)
  - `main()`: [tests/send-retry.c:86](../tests/send-retry.c#L86)
- [tests/shrink-giants.c](../tests/shrink-giants.c)
  - `check()`: [tests/shrink-giants.c:13](../tests/shrink-giants.c#L13)
  - `decode_golden()`: [tests/shrink-giants.c:139](../tests/shrink-giants.c#L139)
  - `decode_bounds()`: [tests/shrink-giants.c:184](../tests/shrink-giants.c#L184)
  - `decode_separators()`: [tests/shrink-giants.c:230](../tests/shrink-giants.c#L230)
  - `bytes()`: [tests/shrink-giants.c:251](../tests/shrink-giants.c#L251)
  - `names()`: [tests/shrink-giants.c:265](../tests/shrink-giants.c#L265)
  - `main()`: [tests/shrink-giants.c:285](../tests/shrink-giants.c#L285)
- [tests/spoken-inventory.c](../tests/spoken-inventory.c)
  - `zune_set_error()`: [tests/spoken-inventory.c:9](../tests/spoken-inventory.c#L9)
  - `zune_clear_error()`: [tests/spoken-inventory.c:12](../tests/spoken-inventory.c#L12)
  - `check()`: [tests/spoken-inventory.c:13](../tests/spoken-inventory.c#L13)
  - `next()`: [tests/spoken-inventory.c:17](../tests/spoken-inventory.c#L17)
  - `mtp_get_object_handles()`: [tests/spoken-inventory.c:22](../tests/spoken-inventory.c#L22)
  - `mtp_get_object_info()`: [tests/spoken-inventory.c:34](../tests/spoken-inventory.c#L34)
  - `mtp_free_object_info()`: [tests/spoken-inventory.c:41](../tests/spoken-inventory.c#L41)
  - `number()`: [tests/spoken-inventory.c:42](../tests/spoken-inventory.c#L42)
  - `string()`: [tests/spoken-inventory.c:46](../tests/spoken-inventory.c#L46)
  - `mtp_get_object_prop_value()`: [tests/spoken-inventory.c:53](../tests/spoken-inventory.c#L53)
  - `reset()`: [tests/spoken-inventory.c:69](../tests/spoken-inventory.c#L69)
  - `main()`: [tests/spoken-inventory.c:74](../tests/spoken-inventory.c#L74)
- [tests/symbols.c](../tests/symbols.c)
  - `main()`: [tests/symbols.c:11](../tests/symbols.c#L11)
- [tests/sync_notify.c](../tests/sync_notify.c)
  - `zune_clear_error()`: [tests/sync_notify.c:13](../tests/sync_notify.c#L13)
  - `zune_set_error()`: [tests/sync_notify.c:14](../tests/sync_notify.c#L14)
  - `ptp_transaction()`: [tests/sync_notify.c:15](../tests/sync_notify.c#L15)
  - `check()`: [tests/sync_notify.c:26](../tests/sync_notify.c#L26)
  - `expected()`: [tests/sync_notify.c:30](../tests/sync_notify.c#L30)
  - `notify()`: [tests/sync_notify.c:36](../tests/sync_notify.c#L36)
  - `main()`: [tests/sync_notify.c:44](../tests/sync_notify.c#L44)
- [tests/tool_exec.c](../tests/tool_exec.c)
  - `zune_set_error()`: [tests/tool_exec.c:19](../tests/tool_exec.c#L19)
  - `zune_clear_error()`: [tests/tool_exec.c:25](../tests/tool_exec.c#L25)
  - `zune_get_error()`: [tests/tool_exec.c:26](../tests/tool_exec.c#L26)
  - `mtp_get_representative_sample()`: [tests/tool_exec.c:29](../tests/tool_exec.c#L29)
  - `mtp_get_object_to_file()`: [tests/tool_exec.c:37](../tests/tool_exec.c#L37)
  - `check()`: [tests/tool_exec.c:47](../tests/tool_exec.c#L47)
  - `read_log()`: [tests/tool_exec.c:57](../tests/tool_exec.c#L57)
  - `clear_log()`: [tests/tool_exec.c:72](../tests/tool_exec.c#L72)
  - `who_is()`: [tests/tool_exec.c:82](../tests/tool_exec.c#L82)
  - `argv_is()`: [tests/tool_exec.c:101](../tests/tool_exec.c#L101)
  - `exists()`: [tests/tool_exec.c:120](../tests/tool_exec.c#L120)
  - `injected()`: [tests/tool_exec.c:126](../tests/tool_exec.c#L126)
  - `write_file()`: [tests/tool_exec.c:137](../tests/tool_exec.c#L137)
  - `long_path()`: [tests/tool_exec.c:145](../tests/tool_exec.c#L145)
  - `test_snap_thumb()`: [tests/tool_exec.c:158](../tests/tool_exec.c#L158)
  - `test_arm_photo()`: [tests/tool_exec.c:255](../tests/tool_exec.c#L255)
  - `test_photo_thumb()`: [tests/tool_exec.c:270](../tests/tool_exec.c#L270)
  - `ends_with()`: [tests/tool_exec.c:287](../tests/tool_exec.c#L287)
  - `release()`: [tests/tool_exec.c:292](../tests/tool_exec.c#L292)
  - `temp_files()`: [tests/tool_exec.c:299](../tests/tool_exec.c#L299)
  - `valid_utf8()`: [tests/tool_exec.c:310](../tests/tool_exec.c#L310)
  - `private_temp()`: [tests/tool_exec.c:322](../tests/tool_exec.c#L322)
  - `test_temp_files()`: [tests/tool_exec.c:329](../tests/tool_exec.c#L329)
  - `test_lookup()`: [tests/tool_exec.c:390](../tests/tool_exec.c#L390)
  - `main()`: [tests/tool_exec.c:542](../tests/tool_exec.c#L542)
- [tests/transcode_profiles.c](../tests/transcode_profiles.c)
  - `zune_set_error()`: [tests/transcode_profiles.c:7](../tests/transcode_profiles.c#L7)
  - `zune_clear_error()`: [tests/transcode_profiles.c:15](../tests/transcode_profiles.c#L15)
  - `main()`: [tests/transcode_profiles.c:17](../tests/transcode_profiles.c#L17)
- [tests/upload-engine.c](../tests/upload-engine.c)
  - `zune_set_error()`: [tests/upload-engine.c:13](../tests/upload-engine.c#L13)
  - `zune_clear_error()`: [tests/upload-engine.c:19](../tests/upload-engine.c#L19)
  - `zune_get_error()`: [tests/upload-engine.c:20](../tests/upload-engine.c#L20)
  - `zune_autopsy_name()`: [tests/upload-engine.c:21](../tests/upload-engine.c#L21)
  - `zune_is_aborted()`: [tests/upload-engine.c:22](../tests/upload-engine.c#L22)
  - `zune_unjam()`: [tests/upload-engine.c:24](../tests/upload-engine.c#L24)
  - `usleep()`: [tests/upload-engine.c:25](../tests/upload-engine.c#L25)
  - `check()`: [tests/upload-engine.c:27](../tests/upload-engine.c#L27)
  - `next()`: [tests/upload-engine.c:45](../tests/upload-engine.c#L45)
  - `ptp_transaction()`: [tests/upload-engine.c:47](../tests/upload-engine.c#L47)
  - `reset()`: [tests/upload-engine.c:89](../tests/upload-engine.c#L89)
  - `run()`: [tests/upload-engine.c:102](../tests/upload-engine.c#L102)
  - `main()`: [tests/upload-engine.c:115](../tests/upload-engine.c#L115)
- [tests/upload-stream.c](../tests/upload-stream.c)
  - `check()`: [tests/upload-stream.c:11](../tests/upload-stream.c#L11)
  - `__wrap_malloc()`: [tests/upload-stream.c:19](../tests/upload-stream.c#L19)
  - `rd32()`: [tests/upload-stream.c:36](../tests/upload-stream.c#L36)
  - `rd16()`: [tests/upload-stream.c:37](../tests/upload-stream.c#L37)
  - `wr32()`: [tests/upload-stream.c:38](../tests/upload-stream.c#L38)
  - `respond()`: [tests/upload-stream.c:40](../tests/upload-stream.c#L40)
  - `payload()`: [tests/upload-stream.c:49](../tests/upload-stream.c#L49)
  - `fake_write()`: [tests/upload-stream.c:59](../tests/upload-stream.c#L59)
  - `fake_read()`: [tests/upload-stream.c:82](../tests/upload-stream.c#L82)
  - `fake_halt()`: [tests/upload-stream.c:93](../tests/upload-stream.c#L93)
  - `upload()`: [tests/upload-stream.c:98](../tests/upload-stream.c#L98)
  - `main()`: [tests/upload-stream.c:115](../tests/upload-stream.c#L115)
- [tests/vault.c](../tests/vault.c)
  - `zune_clear_error()`: [tests/vault.c:15](../tests/vault.c#L15)
  - `zune_set_error()`: [tests/vault.c:16](../tests/vault.c#L16)
  - `note()`: [tests/vault.c:17](../tests/vault.c#L17)
  - `ptp_get_device_prop_value()`: [tests/vault.c:19](../tests/vault.c#L19)
  - `ptp_transaction()`: [tests/vault.c:27](../tests/vault.c#L27)
  - `mtpz_handshake()`: [tests/vault.c:54](../tests/vault.c#L54)
  - `check()`: [tests/vault.c:56](../tests/vault.c#L56)
  - `hd()`: [tests/vault.c:60](../tests/vault.c#L60)
  - `reset()`: [tests/vault.c:65](../tests/vault.c#L65)
  - `main()`: [tests/vault.c:70](../tests/vault.c#L70)
- [tests/video_named.c](../tests/video_named.c)
  - `check()`: [tests/video_named.c:20](../tests/video_named.c#L20)
  - `property()`: [tests/video_named.c:26](../tests/video_named.c#L26)
  - `put_property()`: [tests/video_named.c:32](../tests/video_named.c#L32)
  - `put_string()`: [tests/video_named.c:46](../tests/video_named.c#L46)
  - `string_equals()`: [tests/video_named.c:54](../tests/video_named.c#L54)
  - `number_equals()`: [tests/video_named.c:63](../tests/video_named.c#L63)
  - `reset_transport()`: [tests/video_named.c:69](../tests/video_named.c#L69)
  - `copy_reply()`: [tests/video_named.c:80](../tests/video_named.c#L80)
  - `ptp_transaction()`: [tests/video_named.c:89](../tests/video_named.c#L89)
  - `zune_is_aborted()`: [tests/video_named.c:160](../tests/video_named.c#L160)
  - `zune_unjam()`: [tests/video_named.c:161](../tests/video_named.c#L161)
  - `zune_autopsy_name()`: [tests/video_named.c:162](../tests/video_named.c#L162)
  - `zune_set_error()`: [tests/video_named.c:163](../tests/video_named.c#L163)
  - `zune_clear_error()`: [tests/video_named.c:169](../tests/video_named.c#L169)
  - `zune_get_error()`: [tests/video_named.c:170](../tests/video_named.c#L170)
  - `send_named()`: [tests/video_named.c:172](../tests/video_named.c#L172)
  - `main()`: [tests/video_named.c:180](../tests/video_named.c#L180)
- [tests/wiretap.c](../tests/wiretap.c)
  - `ptp_transaction()`: [tests/wiretap.c:12](../tests/wiretap.c#L12)
  - `check()`: [tests/wiretap.c:26](../tests/wiretap.c#L26)
  - `record()`: [tests/wiretap.c:39](../tests/wiretap.c#L39)
  - `reset()`: [tests/wiretap.c:49](../tests/wiretap.c#L49)
  - `truncated_storage_reply()`: [tests/wiretap.c:52](../tests/wiretap.c#L52)
  - `capture_default()`: [tests/wiretap.c:64](../tests/wiretap.c#L64)
  - `emit_talk()`: [tests/wiretap.c:83](../tests/wiretap.c#L83)
  - `replace_self()`: [tests/wiretap.c:87](../tests/wiretap.c#L87)
  - `log_many()`: [tests/wiretap.c:94](../tests/wiretap.c#L94)
  - `main()`: [tests/wiretap.c:100](../tests/wiretap.c#L100)
- [tests/zmdb-capacity.c](../tests/zmdb-capacity.c)
  - `zune_set_error()`: [tests/zmdb-capacity.c:13](../tests/zmdb-capacity.c#L13)
  - `zune_clear_error()`: [tests/zmdb-capacity.c:19](../tests/zmdb-capacity.c#L19)
  - `zune_get_error()`: [tests/zmdb-capacity.c:20](../tests/zmdb-capacity.c#L20)
  - `zune_zmdb_read_payload()`: [tests/zmdb-capacity.c:21](../tests/zmdb-capacity.c#L21)
  - `zune_zmdb_read_response()`: [tests/zmdb-capacity.c:25](../tests/zmdb-capacity.c#L25)
  - `zune_get_playlists()`: [tests/zmdb-capacity.c:30](../tests/zmdb-capacity.c#L30)
  - `zune_free_videos()`: [tests/zmdb-capacity.c:35](../tests/zmdb-capacity.c#L35)
  - `check()`: [tests/zmdb-capacity.c:45](../tests/zmdb-capacity.c#L45)
  - `put16()`: [tests/zmdb-capacity.c:53](../tests/zmdb-capacity.c#L53)
  - `put32()`: [tests/zmdb-capacity.c:54](../tests/zmdb-capacity.c#L54)
  - `atom()`: [tests/zmdb-capacity.c:65](../tests/zmdb-capacity.c#L65)
  - `set_desc()`: [tests/zmdb-capacity.c:67](../tests/zmdb-capacity.c#L67)
  - `add()`: [tests/zmdb-capacity.c:75](../tests/zmdb-capacity.c#L75)
  - `atoms()`: [tests/zmdb-capacity.c:90](../tests/zmdb-capacity.c#L90)
  - `build()`: [tests/zmdb-capacity.c:99](../tests/zmdb-capacity.c#L99)
  - `named()`: [tests/zmdb-capacity.c:177](../tests/zmdb-capacity.c#L177)
  - `large()`: [tests/zmdb-capacity.c:183](../tests/zmdb-capacity.c#L183)
  - `over_bound()`: [tests/zmdb-capacity.c:235](../tests/zmdb-capacity.c#L235)
  - `main()`: [tests/zmdb-capacity.c:267](../tests/zmdb-capacity.c#L267)
- [tests/zmdb-hostile.c](../tests/zmdb-hostile.c)
  - `zune_set_error()`: [tests/zmdb-hostile.c:17](../tests/zmdb-hostile.c#L17)
  - `zune_clear_error()`: [tests/zmdb-hostile.c:23](../tests/zmdb-hostile.c#L23)
  - `zune_get_error()`: [tests/zmdb-hostile.c:24](../tests/zmdb-hostile.c#L24)
  - `zune_zmdb_read_payload()`: [tests/zmdb-hostile.c:29](../tests/zmdb-hostile.c#L29)
  - `zune_get_playlists()`: [tests/zmdb-hostile.c:38](../tests/zmdb-hostile.c#L38)
  - `zune_free_videos()`: [tests/zmdb-hostile.c:44](../tests/zmdb-hostile.c#L44)
  - `check()`: [tests/zmdb-hostile.c:54](../tests/zmdb-hostile.c#L54)
  - `put16()`: [tests/zmdb-hostile.c:77](../tests/zmdb-hostile.c#L77)
  - `put32()`: [tests/zmdb-hostile.c:78](../tests/zmdb-hostile.c#L78)
  - `desc()`: [tests/zmdb-hostile.c:82](../tests/zmdb-hostile.c#L82)
  - `set_desc()`: [tests/zmdb-hostile.c:83](../tests/zmdb-hostile.c#L83)
  - `add_record()`: [tests/zmdb-hostile.c:90](../tests/zmdb-hostile.c#L90)
  - `build()`: [tests/zmdb-hostile.c:108](../tests/zmdb-hostile.c#L108)
  - `rejected()`: [tests/zmdb-hostile.c:144](../tests/zmdb-hostile.c#L144)
  - `parses_one_track()`: [tests/zmdb-hostile.c:157](../tests/zmdb-hostile.c#L157)
  - `index_offset_of()`: [tests/zmdb-hostile.c:178](../tests/zmdb-hostile.c#L178)
  - `hostile_cases()`: [tests/zmdb-hostile.c:182](../tests/zmdb-hostile.c#L182)
  - `zune_zmdb_read_response()`: [tests/zmdb-hostile.c:321](../tests/zmdb-hostile.c#L321)
  - `public_paths()`: [tests/zmdb-hostile.c:334](../tests/zmdb-hostile.c#L334)
  - `real_dump()`: [tests/zmdb-hostile.c:404](../tests/zmdb-hostile.c#L404)
  - `classic_table_bound()`: [tests/zmdb-hostile.c:428](../tests/zmdb-hostile.c#L428)
  - `build_compact_classic()`: [tests/zmdb-hostile.c:446](../tests/zmdb-hostile.c#L446)
  - `compact_classic_cases()`: [tests/zmdb-hostile.c:469](../tests/zmdb-hostile.c#L469)
  - `rename_record()`: [tests/zmdb-hostile.c:506](../tests/zmdb-hostile.c#L506)
  - `placeholder_cases()`: [tests/zmdb-hostile.c:523](../tests/zmdb-hostile.c#L523)
  - `main()`: [tests/zmdb-hostile.c:561](../tests/zmdb-hostile.c#L561)
- [tests/zmdb-patience.c](../tests/zmdb-patience.c)
  - `zune_set_error()`: [tests/zmdb-patience.c:13](../tests/zmdb-patience.c#L13)
  - `zune_clear_error()`: [tests/zmdb-patience.c:19](../tests/zmdb-patience.c#L19)
  - `check()`: [tests/zmdb-patience.c:22](../tests/zmdb-patience.c#L22)
  - `usleep()`: [tests/zmdb-patience.c:30](../tests/zmdb-patience.c#L30)
  - `__wrap_clock_gettime()`: [tests/zmdb-patience.c:32](../tests/zmdb-patience.c#L32)
  - `put16()`: [tests/zmdb-patience.c:45](../tests/zmdb-patience.c#L45)
  - `put32()`: [tests/zmdb-patience.c:46](../tests/zmdb-patience.c#L46)
  - `enqueue()`: [tests/zmdb-patience.c:48](../tests/zmdb-patience.c#L48)
  - `pending()`: [tests/zmdb-patience.c:56](../tests/zmdb-patience.c#L56)
  - `reset()`: [tests/zmdb-patience.c:57](../tests/zmdb-patience.c#L57)
  - `fake_read()`: [tests/zmdb-patience.c:64](../tests/zmdb-patience.c#L64)
  - `fake_write()`: [tests/zmdb-patience.c:84](../tests/zmdb-patience.c#L84)
  - `byte_at()`: [tests/zmdb-patience.c:96](../tests/zmdb-patience.c#L96)
  - `response()`: [tests/zmdb-patience.c:98](../tests/zmdb-patience.c#L98)
  - `zmdb()`: [tests/zmdb-patience.c:104](../tests/zmdb-patience.c#L104)
  - `intact()`: [tests/zmdb-patience.c:115](../tests/zmdb-patience.c#L115)
  - `run()`: [tests/zmdb-patience.c:120](../tests/zmdb-patience.c#L120)
  - `main()`: [tests/zmdb-patience.c:126](../tests/zmdb-patience.c#L126)
- [tests/zmdb-transport.c](../tests/zmdb-transport.c)
  - `zune_set_error()`: [tests/zmdb-transport.c:11](../tests/zmdb-transport.c#L11)
  - `zune_clear_error()`: [tests/zmdb-transport.c:19](../tests/zmdb-transport.c#L19)
  - `check()`: [tests/zmdb-transport.c:22](../tests/zmdb-transport.c#L22)
  - `enqueue()`: [tests/zmdb-transport.c:33](../tests/zmdb-transport.c#L33)
  - `pending()`: [tests/zmdb-transport.c:43](../tests/zmdb-transport.c#L43)
  - `reset_pipe()`: [tests/zmdb-transport.c:45](../tests/zmdb-transport.c#L45)
  - `fake_read()`: [tests/zmdb-transport.c:51](../tests/zmdb-transport.c#L51)
  - `fake_write()`: [tests/zmdb-transport.c:70](../tests/zmdb-transport.c#L70)
  - `put32()`: [tests/zmdb-transport.c:81](../tests/zmdb-transport.c#L81)
  - `script()`: [tests/zmdb-transport.c:86](../tests/zmdb-transport.c#L86)
  - `run()`: [tests/zmdb-transport.c:117](../tests/zmdb-transport.c#L117)
  - `main()`: [tests/zmdb-transport.c:133](../tests/zmdb-transport.c#L133)

## Documentation map

The linked source is authoritative for current signatures. Historical protocol
notes describe the captures and experiments stated in each document; older
architecture/API narratives may describe an earlier implementation.

| Document | Title |
|---|---|
| [ALBUM_HIERARCHY.md](ALBUM_HIERARCHY.md) | Zune MTP Album/Artist Object Hierarchy |
| [API_REFERENCE.md](API_REFERENCE.md) | libzune API reference |
| [ARTIST_REUSE.md](ARTIST_REUSE.md) | Reuse existing artist objects (2026-10-02) |
| [BUILD_WITH_MTPZ.md](BUILD_WITH_MTPZ.md) | Building with Zune authentication |
| [FIRMWARE_FLASH_CAPTURE.md](FIRMWARE_FLASH_CAPTURE.md) | Zune Firmware Flash — USB Capture Guide |
| [HARDENING_0.3.0.md](HARDENING_0.3.0.md) | Operation Clean Getaway: libzune 0.3.0 Hardening Spec |
| [HD_ARTWORK_API.md](HD_ARTWORK_API.md) | Zune HD artist content C API |
| [HD_ARTWORK_HANDOFF_2026-10-22.md](HD_ARTWORK_HANDOFF_2026-10-22.md) | Zune HD artist-background research: session handoff |
| [HD_ARTWORK_RESEARCH.md](HD_ARTWORK_RESEARCH.md) | Zune HD Now Playing artist-art research |
| [HD_ARTWORK_TRANSPORT.md](HD_ARTWORK_TRANSPORT.md) | How Zune HD artwork travels over USB |
| [LINUX_TESTING.md](LINUX_TESTING.md) | Testing libzune on Linux |
| [MACOS_ZUNE_QUIRKS.md](MACOS_ZUNE_QUIRKS.md) | macOS Zune Quirks — Everything That's Different from Linux |
| [METADATA_PROBE.md](METADATA_PROBE.md) | Metadata probe contract — tester release R2 |
| [MTPZ_PROTOCOL.md](MTPZ_PROTOCOL.md) | MTPZ Authentication Protocol |
| [PROJECT_OVERVIEW.md](PROJECT_OVERVIEW.md) | libzune project overview |
| [PUBLIC_CREDENTIALS.md](PUBLIC_CREDENTIALS.md) | Private and public authentication builds |
| [RELEASE_0.2.0.md](RELEASE_0.2.0.md) | libzune 0.2.0 |
| [RELEASE_0.3.0.md](RELEASE_0.3.0.md) | libzune 0.3.0 |
| [SPOKEN_MEDIA.md](SPOKEN_MEDIA.md) | Podcasts and audiobooks: integration guide |
| [SPOKEN_MEDIA_RESEARCH.md](SPOKEN_MEDIA_RESEARCH.md) | Spoken media and HD artist-art research |
| [SYNC_PIPELINE.md](SYNC_PIPELINE.md) | Building a sync pipeline with libzune |
| [VIDEO_TITLES.md](VIDEO_TITLES.md) | Video display titles and transport filenames |
| [WHY_C.md](WHY_C.md) | Why C? |
| [WIRE_CAPTURE_FINDINGS.md](WIRE_CAPTURE_FINDINGS.md) | Wire Capture Findings — Windows 8 Zune Client Ground Truth |
| [ZMDB_DUMP_ANALYSIS.md](ZMDB_DUMP_ANALYSIS.md) | ZMDB Dump Analysis — Zuuned Zune (Classic, ZMed v2) |
| [ZMDB_FORMAT.md](ZMDB_FORMAT.md) | ZMDB Binary Format — Zune Media Database |
| [ZUNEDB_ARCHITECTURE.md](ZUNEDB_ARCHITECTURE.md) | ZuneDB — Unified Device Library Engine |
| [ZUNE_MTP_PROTOCOL_FINDINGS.md](ZUNE_MTP_PROTOCOL_FINDINGS.md) | Zune MTP Protocol — Reverse Engineering Findings |
| [ZUNE_VENDOR_OPS.md](ZUNE_VENDOR_OPS.md) | Zune vendor opcodes — decoded from Windows client captures |
| [ZUNE_VENDOR_PROPERTIES.md](ZUNE_VENDOR_PROPERTIES.md) | Zune Vendor MTP Properties & Operations |
| [ZUUNEDMAC_ARCHITECTURE.md](ZUUNEDMAC_ARCHITECTURE.md) | ZuunedMac — SwiftUI Architecture |

# Game content (CDNi shards): what is in the APK bundle and what is missing

Findings from `tools/shardscan.c` (read-only scan of `split_asset_pack.apk`) and the engine's own
manifest parser (`libgame.so` 0x2e53100-0x2e54b00) and fastfile header check (0xfda5a0).

## Where boot stops

After start-up the engine looks for its code zones as files: `Android/data/<pkg>/files/zone/<lang>_code_post_gfx.ff`,
`zone/ww_code_pre_gfx.xpak`, and for `files/shard/manifest.json`. None exist, and the engine stops with
`DEV ERROR 10486`. On a phone these files are written by the "CDN Install" step, which assembles them from shards
listed in a manifest downloaded from `prod.cdni.callofduty.com` (offline since April 2026).

## What the APK bundle contains

`split_asset_pack.apk` holds 2,605 shards, 1.7 GB, at `assets/shard/<2 hex>/<16 hex key>.shard`, plus
`shard/cdni_build_info` (only the two CDN host names). The key is a 64-bit content hash; nothing in a shard
names the file it belongs to.

| kind | count | notes |
|---|---|---|
| complete fastfile in one shard (`IWffn100`, declared length = shard size - 224) | ~1,250 | header only; payload is `IWC*` blocks, Oodle-compressed |
| head of a multi-shard fastfile (declared length > shard size) | 114 | need 718.7 MB of continuation data |
| image pack head (`KAPI`) | 37 | compressed textures/SPIR-V shaders, no name directory |
| headerless continuation chunks | ~1,200 | belong to the 151 multi-shard files; order is not recorded |
| small bootstrap stubs with names in plain text | ~45 | `<lang>_code_pre_gfx`, `code_post_gfx` variants, `_cdn` / `_stub` zones |

No shard references another shard's key in its first 256 KB.

### Fastfile header (224 bytes), as the engine checks it (0xfda5a0)

| offset | content |
|---|---|
| 0 | magic `IWffn100` (else error 6033) |
| 8 | version, must be 0x17 (else 6031 too old / 6032 too new) |
| 12 | data version: 0x1e68 (1,180 files), 0x1efd (61), 0x22ab (123); compared with a value computed at run time (else 6034) |
| 18 | flag byte; bit 1 set gives error 10345 |
| 20 | payload length (shard size - 224 for single-shard files) |
| 24 | 32-bit value unique per file; not CRC-32/Adler/FNV/djb2/sdbm/Murmur3 of the name or the payload |
| 40 | 64-bit build id shared by most files (`0x2737e43d4ade716e`) |

## The manifest the engine expects (JSON)

Recovered from the parser's key strings, in order:

- top level: `data_ver`, `exe_ver`, `patch_ver`, `use_short_shard_id`
- `shards`: array of `{ shard_id, shard_xhash, shard_size }`
- `aggregates`: array of `{ aggregate_name, expect_from_data_version, shards: [index...] }` (`_dupe_` handled)
- `languages`, with `lang_%s` groups
- scenario groups `{ group_name, title, group_type, mandatory, preload_content, scenarios: [...] }`
- scenarios `{ scenario_name, scenario_type, scenario_on_disc, zones: [...], files: [...] }`
- files `{ file_name, file_size, file_checksum, file_region, file_lang, file_dsss_idx, file_device_spec,
  file_map_spec, shards: [index...] }`

A file is an ordered list of indices into the top-level `shards` array.

## What would unlock the content

1. **The game's own data folder from a device where it was installed while the servers were up:**
   `/sdcard/Android/data/com.activision.callofduty.wzm310x/files/`. It holds the downloaded manifest
   (`cdni.meta`, `cdni_manifest_*.manifest.*`, or `shard/manifest.json`) and the assembled `zone/` files. Copy it to
   `output\WZM\fs\storage\emulated\0\Android\data\com.activision.callofduty.wzm310x\files\`.
   This is ordinary game data, not code.
2. **Rebuilding the manifest from the shards** (no device needed, but large): decompress every zone (Oodle),
   identify each of ~1,400 zones by its contents, order ~1,200 continuation chunks by block continuity, and
   reproduce `file_checksum`. Even then, the protected functions below still stand in the way.

## Protected code (separate problem)

120 functions are reached through protector stubs and 2,936 are stored encrypted. None of the encrypted ones and
only one stub (#32, a clean-up call whose result is ignored) were reached before the content stop, so how many the
game needs to reach a menu is unknown until the content problem is solved.

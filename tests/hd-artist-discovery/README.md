# Automatic HD artist artwork discovery

Run `bash tests/hd-artist-discovery/run.sh` for native offline fixtures. The test
uses an isolated temporary profile, injected providers/downloads and real Qt
image preparation. It never opens USB or changes the user's library.

Coverage includes serialized requests, invalid-image fallback, duplicate gallery
sources, immutable snapshot validation, provider attribution, offline restart,
stable catalog/set IDs after new album evidence, cancellation of stale results,
customization pause/resume and artists with backgrounds but no portrait.
Existing identity/provider regression tests are `tests/music-identity/run.sh`.

For an intentional live provider check, use:

```bash
bash tests/hd-artist-discovery/run.sh --live 'Adele|Skyfall|21' 'Billie Eilish|Happier Than Ever'
```

The pipe-separated suffixes supply the same local album evidence used by the
application. Name-only searches can correctly return `needsMatch`. That mode contacts the existing MusicBrainz/Fanart services, downloads original
images and prepares a temporary HD set. Output reports statuses, dimensions,
byte counts and gallery/provenance counts. This does not test device delivery.

`HdArtistArtDiscovery` does provider work and image preparation on one worker at
a time. Admitted sync artists are promoted ahead of background gallery prefetch.
`LibraryService` always selects a manual HD set before an automatic set.
Manual Apply pauses publication and invalidates the artist generation. Explicitly
clearing a saved HD set also records `_hdArtistArtDisabled`, preventing automatic
artwork from immediately replacing the user's removal. Global discovery uses
`hdArtistArtAutomatic`, enabled by default in Settings → Device.

Automatic manifests live separately in the profile's `hd-artist-art-auto/` store.
The index is published atomically only after generation validation. Startup
validates a cached set before provider access, allowing offline reuse. New album
context rechecks identity; unchanged provider identity preserves the catalog and
set IDs. Backgrounds, thumbnails and at most six gallery images use the existing
`HdArtistArtStore` size/format limits. Copyright/source metadata stays with the
manifest. Artist portraits may serve as the background fallback. MusicBrainz
annotations are not automatically presented as biographies.

October 27 (user decision): an artist the providers do not know or have no
pictures for (`needsMatch`, `noArtwork`), with no library portrait, gets the
cover of its first album (`fallbackSource: "albumCover"`): from the library
(earliest year, then title; the first with a cover), else as read from the
Zune (`albumCoverFrom: "zune"`, pinned by content hash). A provider outage, or a
recognized artist whose downloads fail, never uses the cover. The cover stays out
of the discovery key, so no other artist's set changes; a different cover remakes
a cover set with the same catalog, set and slot IDs, and a cover arriving after a
failure does not wait out the retry delay. 117 checks.

`requestHdArtistArtwork` emits `hdArtistArtworkReady` with a manifest and status
(`ready`, `needsMatch`, `noArtwork`, `providerUnavailable` or `disabled`). A result
only prepares local resources. Sync admission, snapshots and device work belong
to SyncEngine/DeviceWorker. Provider failure does not authorize deleting an artist
or changing a device catalog identity, and cannot fail an ordinary music upload.

Cancellation uses per-request tokens checked before provider work, each image
fetch, preparation and publication. Invalidating an artist or destroying/stopping
the service prevents later requests from that worker. Service stop is also wired
to `aboutToQuit`. Active HTTP shutdown continues to use the application's existing
`ArtworkHttp::beginShutdown` path, which aborts active replies and pacing waits;
production `main.cpp` invokes it before draining the global thread pool. Service
teardown does not globally cancel other services during normal operation.

The offline suite now also covers invalidation during provider lookup, destruction
during a download, no subsequent fetch/preparation, and no stale cache index.
The Customize fixture explicitly disables unrelated automatic HD discovery and
mirrors the production terminal shutdown guard because it bypasses `main.cpp`.

## Customize preview and explicit retry

The offline fixture passes 88 checks, including observable discovery status and
explicit retry of needs-match, no-artwork and unavailable-provider results.
Normal requests retain failure cooldowns; an explicit Find pictures request can
retry them, without duplicating in-flight work or discarding a ready cache.
`LibraryService::requestHdArtistArtworkPreview` carries a request token and artist
into a separate preview signal. Retiring the sheet token does not cancel work
needed by sync. Manual sets continue to win for transfer; automatic preview
results do not mutate preferences, provider identities or desktop artwork.

## Existing library portrait fallback

If identity resolution has no confident match, a provider is unavailable, or all
remote backgrounds fail validation, the discovery worker can use the existing
library artist portrait supplied by LibraryService. The context keys are
`_localArtistPortrait` (absolute regular-file path) and
`_localArtistPortraitRevision` (`size:mtimeMillis`). Both contribute to the
versioned request fingerprint. The worker rejects symlinks, stale revisions,
nonregular files, oversized or undecodable images; it compares inode, device,
size, nanosecond mtime and ctime before and after bounded reading. Source bytes
are copied into the immutable artwork store, preserving the original portrait.

Fallback sets are usable (`ready`) while `fallbackSource=libraryArtistImage`
and `discoveryStatus` preserve why provider discovery did not provide pictures.
They invent neither a provider identity nor a biography. Confident provider
images take precedence. A changed local portrait creates a fresh revision while
preserving the catalog/set identity when the provider identity is unchanged.
Normal requests reuse the prepared fallback; explicit Find pictures bypasses
only fallback caches so a subsequent confident result can replace them.

The offline fixtures cover missing/corrupt/stale/symlink local inputs, provider
failures without image requests, remote-image precedence, failed-download
fallback, immutable originals, local replacement and explicit lookup upgrades.

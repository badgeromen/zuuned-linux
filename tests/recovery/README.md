# Interrupted music/photo recovery

Run after a native build:

```sh
node tests/recovery/run-backend.mjs
```

The fixture constructs SyncEngine with disposable XDG state and links the real
native objects. It never constructs DeviceService, opens USB, or touches the
user's profile. Pure eligibility/readback checks accompany actual marker-file
and completion-correlation checks.

Music/photo markers are atomic JSON records containing media kind, intended
identity, device serial, pre-existing media IDs, a request token and returned
object ID when available. A send that may have left an object (libzune: an
unanswered creation, or a partial object it could not remove, whose handle the
worker reads from its error) stops the batch and retains its marker. Since
November 14 a song libzune reports with nothing left on the Zune (a refusal,
a dead connection after removal, a clean cancel) leaves no marker; see
`tests/music-sync/README.md`.
New syncs cannot overwrite unresolved recovery. Only explicit dismissal or
confirmed, token-correlated exact deletion clears it.

Automatic recovery refuses legacy title-only markers, missing exact IDs, missing
or different serials, pre-existing IDs, invalid IDs and incompatible live media
readback. It does not infer a deletion target from unique-looking titles or
filenames. The worker rechecks the connected serial and exact object's metadata
before DeleteObject. Thus an ID-less crash requires manual review in the device
library, followed by explicit dismissal. The existing video filename recovery
path remains separate.

No hardware safety or transfer success is claimed by these fixtures. Real-device
recovery gates remain separate, controlled tests using disposable media.

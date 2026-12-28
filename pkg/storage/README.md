# bloody_storage

Use `bloody.storage` for files and model paths and `bloody.storage.persistence` for settings and history.

## Ownership

Keep one linear `StorageDb` in the runtime database task and defer `StorageDb.close(move owner)` at startup. All database operations borrow that handle mutably. Windows holds an exclusive writer lease until close. Put the database and its WAL in a private directory outside user-accessible roots. Opening the handle enables WAL and foreign keys and applies versioned migrations. A newer schema fails closed.

Use `MemoryHistory.new()` by default. Call the matching methods on the database only when durable history is enabled. Both accept a sanitized public history payload. The protocol layer must strip credentials before constructing a history entry. Pages use insertion order and zero-based offsets.

The Blood v0.0.25 dependency manifest for `bsqlite` requires Fs, Clock and Stdio, including for consumers that only call its file API. The yaml dependency requires no capabilities.

## Files

Supply trusted roots, including a separate UserData directory for each authenticated user. Decode request paths once before validation. RelativeAssetPath accepts slash-separated paths and rejects percent signs, Windows device names, trailing spaces and periods, and reserved characters. Only input, output and temp annotations are accepted.

Keep directory mutation under the storage owner's control. Path resolution checks components with lstat and rejects links, but concurrent directory replacement between validation and use is outside this API's guarantees. Userdata listing returns metadata and paths relative to the requested directory. Filter directory entries for a files-only response.

Pass the models directory to `PathCatalog.new`. Load operator-controlled YAML with `load_yaml` or pass the configuration directory and text to `merge_yaml`. Default paths move to the front as they are processed. Aliases share roots and cache entries. Discovery checks directory modification timestamps on subsequent reads. Call `invalidate()` after writes on filesystems with coarse timestamps. Discovery by extension does not authorize deserialization of model formats.

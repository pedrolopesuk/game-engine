# Gameplay tags and data tables

## Gameplay tags

`gameplay::GameplayTagRegistry` loads a bounded `gameplay-tags.fptags` project file with the header
`fps-gameplay-tags 1` and one canonical tag path per line. Dots divide hierarchy segments; each
parent must appear before its child. Segments begin with an ASCII letter or underscore and then use
ASCII letters, digits or underscores. Blank lines and `#` comments are ignored. Duplicate paths,
malformed names, missing parents and 64-bit FNV-1a collisions reject the new load without replacing
the last valid registry.

`TagId` is the nonzero FNV-1a value of the exact canonical UTF-8 name. The registry maps IDs/names to
entries and provides parent matching. IDs are deterministic, independent of insertion order, and are
not persisted as row indexes. Use tag paths at source/configuration boundaries and IDs for runtime
comparisons. The initial project registry is loaded and validated at sandbox startup; the Content
Drawer validates a selected `.fptags` file. A dedicated tag editor is not included.

## Typed data table resource

Version-1 `.fpstable` is a UTF-8-readable tab-delimited source asset. It consists of
`fps-data-table 1`, `schema=BotTuning`, the exact six-column header, then rows keyed by unique names:
`name`, `speed`, `perception-range`, `reaction-seconds`, `aim-error-degrees`, and `engage-distance`.
Every numeric column is a finite float; ranges follow the existing Bot configuration contract. Files
are limited to 256 KiB and 1024 rows. Unknown versions/schema/columns, duplicate rows, missing cells,
invalid floats, invalid ranges, and empty tables fail with ResourceManager diagnostics.

`ResourceKind::DataTable` gives each table a stable `table://` project-relative identity and the
existing manager lifecycle, cache, snapshots, reload, and Content Drawer resource state. The closed
`resources::BotTuningRow` schema is the first typed table schema, deliberately avoiding a property
bag or dynamic type/reflection framework. The starter arena runtime selects `StarterBot` from
`assets/bot-tuning.fpstable`, converts it to the existing validated `BotConfig`, and passes it to the
existing Bot. Existing `bot.cfg` remains loadable as a compatibility adapter; checked-in legacy data
formats and `.fps*` formats are unchanged.

The Content Drawer shows table schema/row values read-only through its selected asset details and
reports parse/import failures. There is no table editor, generic table authoring, arbitrary schema
registration, data asset inheritance, cooking, or automatic migration. See ADR 0025 for the proposed
identity/schema decisions and deferred work.

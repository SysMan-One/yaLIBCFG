# yaLIBCFG

A C library for configuration files shaped as a tree, in a syntax compatible with libconfig,
for programs that keep their configuration declaratively: the file states the wanted state,
the program compares it with the running one and applies the difference.

What it adds over libconfig:

- **lossless write-back** - comments and layout survive; an unchanged file is written byte for byte;
- **schema validation** - types, ranges, keywords, required items, keys of lists, with
  OpenVMS-style condition values that name the file, line and column; a setting with a default in
  the program may take it instead of a bad value, with a warning (CFG$M_FALLBACK);
- **diagnostics as data** - besides putting them out to the log (CFG$PUTERRS), the program can
  take each diagnostic in parts - condition value, text, path, value, file, line, column
  (CFG$DIAG_COUNT, CFG$DIAG_GET, CFG$DIAG_MESSAGE); a long one is never cut silently;
- **diff of two trees** - add / modify / delete with paths, lists of groups matched by key, a
  listing in the manner of the OpenVMS DIFFERENCES utility, a UUID fingerprint of a configuration.

Status: parse, tree, paths, lossless write-back, schema validation, comparison with a
VMS-style listing and fingerprints are done and tested.  The manual is
`doc/yalibcfg_manual.md` (in Russian: `doc/yalibcfg_manual_ru.md`), rendered as PDF into
`doc/yalibcfg_programmers_manual.pdf` and `doc/yalibcfg_programmers_manual_ru.pdf` by
`python3 doc/mkpdf.py <md>:<pdf> ...` (pandoc and xelatex); the design (in Russian) is
`doc/yalibcfg_design_rus.md`.

License: Apache-2.0.  Copyright 2026 StarLet Squad and Ruslan R. Laishev (AKA: BadAss SysMan).

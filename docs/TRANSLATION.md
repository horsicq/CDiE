# GUI translation

The native CDiE GUI uses the UTF-8 PO reader from xxfclib through
xxwidgets. One catalog translates both CDiE captions and xxwidgets controls.
The scan engine retains its identifiers and report data. Console scanning and
structured reports keep their existing output.

Select a catalog when starting the GUI:

```sh
die --translation /path/to/de.po file.bin
CDIE_TRANSLATION=/path/to/de.po die file.bin
```

On Windows, the same option works with `die.exe`;
Unicode command-line and environment paths are converted to UTF-8. Options may
precede or follow the initial file; `--` ends option recognition. An explicit
`--translation` overrides the environment. Repeated explicit options use the
last path. A missing path is an argument error. With neither option nor a
nonempty environment value, the language set in Options is used: the system's by
default, English when it has no catalog.

The catalog is loaded before controls are created, so initial captions, common
buttons, scan options, status text and modal titles share the selected language.
An unreadable or malformed catalog reports an error at startup. Missing, empty
or fuzzy messages fall back to the original English. Languages are selected at
startup; changing already-created labels requires restarting the GUI.

The 23 bundled PO catalogs cover shared xxwidgets messages and CDiE
captions. Coverage varies by language. The template `translations/cdie.pot`
combines source messages from CDiE and the configured xxwidgets source tree.
Built frontend directories carry a `translations` folder
beside the executable; a macOS bundle carries it in `Contents/Resources`.
Linux installation puts catalogs in `share/cdie/translations` under the install
prefix (the FHS layout beside die in `lib/cdie`). Options > Appearance > Language
lists the catalogs found there under the languages' own names, with `System`
(the system's language, the default) and `English`; the setting `cdie/Lang`
keeps the language's code. "Choose translation..." adds another .po file to the
list and opens in whichever of these folders exists (`cdie_translations_dir()`), including the one inside
the macOS bundle. The command-line path is interpreted relative to the current directory;
use an absolute path when launching from other directories.

## Editing catalogs

The ready-to-use PO files are checked in. Building and installing CDiE
requires no gettext tools or Qt installation. To regenerate the catalogs
from this repository, first refresh the template with GNU xgettext if any
source captions changed, then run the Python 3 generator from `cdie_source`.

```sh
cmake --build build --target cdie_update_translations
python3 translations/update_catalogs.py
python3 translations/update_catalogs.py --check
```

The generator replaces the bundled catalogs. It matches finished, unambiguous
captions from `../die_source/translations/die_*.ts` by exact English source
text and fills gaps from `../_mylibs/XTranslation/dicts`. The latter also
supplies the plural rules. Corrections belong in those source catalogs.
Multiline text, format strings, plurals and unmatched captions fall back to
English. For a separate custom translation, copy a PO file outside this
directory and load it with **Choose translation**.

New source captions use `CDIE_TR("English text")`. Static source text can be
marked with `CDIE_N_` and translated when displayed. Captions returned by an
engine (file names, signatures, versions, tags, format names) remain application
data. Only the UI's Automatic sentinel is translated; its numeric value stays
zero. Cocoa menu/accessibility labels use equivalent NSString helpers.

Formatted messages use `CDIE_FMT` or `cdie_translation_snprintf`; the Windows
helper bounds UTF-16 formatting. A message whose wording depends on a count
uses `cdie_translation_ngettext(singular, plural, n)` (never an English suffix
such as `%s`), which picks the catalog's `msgstr[n]` form, and on Windows
`cdie_translation_swprintf_utf8` to format the selected form. Preserve the exact ordered printf conversion
specifications, including widths, precisions and length modifiers. Adding,
removing or changing conversions, `%n`, or positional reordering causes the
runtime to use the original English format. UTF-8 truncation removes an
incomplete final character. This validation also works for Cocoa `%@` messages.
The template marks formatted messages so `msgfmt --check` can validate them.

The implementation is shared by every xxwidgets application: `xxwidgets_tr.h`
(see `docs/TRANSLATION.md` in xxwidgets). `src/app/cdie_translation.h` only
gives it CDiE's names. It binds the single interactive application without
owning its catalog. GUI startup calls
`cdie_translation_open` before creating controls and unbinds before destroying
the xxwidgets app. Other engine and library entry points do not acquire this
process-local UI binding.

## Verification

Run these checks without a display or the engine compatibility suite.

```sh
cmake -S . -B build -DCDIE_BUILD_GUI=ON -DCDIE_BUILD_TRANSLATION_TESTS=ON
cmake --build build --target cdie_catalog_probe
ctest --test-dir build -R '^cdie[.](bundled_catalogs|catalog_sources)$' --output-on-failure
```

`cdie.bundled_catalogs` resolves every supported language code, loads its
catalog with the native PO reader and checks that **Open file** is translated.
The probe also accepts a path to an installed translations directory.
`cdie.catalog_sources` compares the files with regenerated output when
Python 3 and both translation source trees are available.

For a Windows install check, start with a clean portable profile and no
language overrides. In **Options → Appearance → Language**, verify that
System and English appear alongside the 23 catalogs. Select Deutsch,
save and restart. **Options** should now read **Optionen** and the selection
should still be Deutsch.

<!-- Author: Codex/MeyerK -->

# Native PDF printer

The PDF printer writes PDF 1.1 directly from GEOS GStrings through the
standard spooler. It uses no PostScript or host converter. Output is streamed;
there is no page buffer and no seek on the destination.

## Integration

The core under Library/Trans/Graphics/Vector/PDF is a printer backend,
not yet a classic ImpEx filter. It provides PDF* calls, not the Trans* entry
points and format information required by ImpEx. A future ImpEx export
adapter can reuse the core but must supply transfer VM GString loading,
page setup, file/stream output and cleanup.

The backend is pdf.lib in SYSTEM; the driver is pdf.drvr in SYSTEM/PRINTER.
Both installed files are named pdf.geo (pdfec.geo for EC). Publish the
backend's pdf.ldf with pmake lib before linking the printer driver.
The interface is declared in Include/pdf.def:

PDFCREATE starts a job with a stream token/strategy and page dimensions.
For each page, call PDFSTARTPAGE, PDFSETTRANSFORM, PDFGSTRING and PDFENDPAGE.
PDFDESTROY finalizes output and always frees the job context, including on
error. The spooler owns the destination stream. PS_expansionInfo holds the
context handle; job state is not shared through globals.

## Code paths

- [pdfGeos.c](pdfGeos.c) owns GString playback, native state, transforms,
  clipping and text. Known standard faces use PDF fonts; other outline fonts
  and unmapped characters use native glyph paths. Paths are not searchable text.
  Mapped TrueType Nimbus Roman, Sans and Mono families also use standard PDF
  faces. Standard Symbols PS uses PDF Symbol. Each mapped ID must have the
  expected registered family name; a configured ID alone is not sufficient.
- [pdfRaster.c](pdfRaster.c) uses native 300 dpi tiles for drawing masks,
  system hatches, bitmap fonts and outline text. These tiles also have no
  searchable text.
- [pdfBitmap.c](pdfBitmap.c) validates GEOS bitmap storage and decodes
  uncompacted, PackBits and LZG rows in bounded chunks.
  [pdfImage.c](pdfImage.c) writes those rows as PDF ASCIIHex inline images.
  Keep source codecs separate from PDF encoding.
- [pdfShape.c](pdfShape.c) constructs curves with fixed-point arithmetic.
  [pdfWriter.c](pdfWriter.c) writes PDF objects and operators with a 512-byte
  buffer. The page tree and cross-reference table are written at job end.
- [pdfStream.asm](pdfStream.asm) connects C code to native stream/font APIs.
  Stream writes check both errors and short writes.

## Rules to preserve

- Prime GString playback once, then extract each element before one-element
  playback. Stop immediately on GSRT_COMPLETE: kernel cleanup rewinds the
  source. Bitmap records and continuation slices are consumed explicitly;
  normal playback would invoke callbacks and consume the slices itself.
- Let the kernel maintain graphics state. Object transforms change path
  geometry; only the page transform scales stroke widths and dash lengths.
  Rebuild clips from native state at painting. Union fills/clips use native
  regions at 300 dpi in translated strips; other paths retain vector curves.
- Decode native text-field records using the wire layout: a 14-byte saved
  header, then 26-byte run headers before the characters. Native TextAttr is
  24 bytes; the packed C declaration is 23 bytes. Keep native fractional
  advances, kerning and space padding separate from glyph construction.
- Resolve native font substitution before choosing text output. In glyphPath,
  set the temporary pen to document zero after the placement transform;
  the font driver applies its own pen translation. Omitting this step makes
  glyphs overlap at object origins.
- Keep separate 256 by 8 mono coverage and RGB tiles. Coverage uses MM_SET
  with CMM_ON_BLACK cleared, so white ink remains visible and gaps preserve
  earlier PDF content. Apply page/DPI/tile transforms to the bitmap window,
  save/restore the playback GState, and preserve eight-pixel mask phase.
- Mono bitmap zero bits and clear stored-mask bits leave prior content
  unchanged. Validate slice order, geometry, DPI, palettes and row lengths
  before output. Process bounded chunks rather than allocating a full image
  or a full decoded color scanline.
- Call movable point-transform callbacks through ProcCallFixedOrMovable_pascal.
  Their virtual code segments are not CPU segments. Keep the word-return
  declarations for the packed pattern getters; a C structure return has a
  different ABI.
- Release each temporary block, path snapshot, bitmap window and VM file on
  every exit. Return printer conversion faults as GSRT_FAULT with carry clear
  so the spooler destroys its loaded GString. Report page/job errors, including
  finalization errors. A latched error must not produce a success trailer;
  failed jobs can leave incomplete files.

## Limits and system dependencies

The implementation supports SBCS. Current ceilings are 256 physical pages,
31 nested saved states, 32760-byte output records, 32-byte native glyph
commands and checked 16.16 PDF operands. Out-of-range or unsupported input
must fail explicitly. Fonts are not embedded, images are inline ASCIIHex,
and dashed hairlines use a 1/16-point scale. See [Notes/todo.md](Notes/todo.md)
for missing features.

Use the matching kernel, spooler, TrueType and memory video driver changes.
The PDF path depends on corrected C getters and path/region handling,
TrueType outline width/weight and script-height handling, empty-span guards,
and spooler output-format and EndJob error handling.

## Base-14 font checks

Run the host selector test with `python3 Test/base14.py` from this directory.
It uses the installed Open Watcom compiler, the actual selector and character
converter, and the repository font IDs. It checks every 16-bit FontID against
valid, incorrect, similar and missing registered family names. Temporary test
files are removed after the run. The test does not run GEOS or measure native
glyph positions.

Keep GEOS stopped during development. Before accepting the Base-14 change,
the user must print the same multipage GEOS document with the old and new
backend and supply both PDFs. Include Nimbus Roman, Sans and Mono in regular,
bold, italic and bold-italic, German umlauts and sharp s, mathematical symbols,
kerning, space padding, scripts and decorations. Also include another TrueType
family, nonstandard width and weight, rotated text and clipped text.

Check that ordinary Nimbus text is searchable, that all physical styles and
glyph positions are correct, and that outline fallback still works. Record
the effective IDs, family names, styles, width, weight and path status for a
small sample if a runtime trace is available. The expected mapped IDs are
0x5000 (Roman), 0x5200 (Sans), 0x5a00 (Mono) and 0x5800 (Symbols). Verify that
an unrelated family assigned one of these IDs still uses native outlines.

Use `pdffonts`, `pdftotext` and `pdftoppm` on both PDFs. Use `qpdf --check`
when available. Compare file sizes only for the same document and print
settings. The Base-14 change must pass this manual runtime gate before work
on font embedding starts. Host tests and EC/NC builds do not pass this gate.

# Goal Handoff

## Overall Goal

Implement the accepted native PDF printing gaps. See ORIGINAL_PLAN.md and
PLAN.md. Keep all agreed limits. Keep PC/GEOS stopped. Do not commit or push.

## Status

ACTIVE for remaining PR acceptance. The user confirmed Employee Evaluation
works, requested an additional ttpath.c review, then asked to correct its
findings. ttpath.c now skips normal width/weight percentage arithmetic and
keeps fake bold out of script glyph height. The actual extracted matrix
code passes 1,105,152 Watcom host cases. See the final checkpoint for build
results and native validation limits. The earlier implementation was
committed by the user as 4cdb80e66. Keep GEOS stopped here.

## Progress

A-C: prior implementation and host/build checks complete; native acceptance
remains user-run. D: replaced the failing RGB bitmap mask-edit route with
independent normal RGB and mono coverage tiles. Host checks and EC/NC build
pass. No native rerun has been performed by the agent.

## Current Chunk

L: corrected both findings from the ttpath.c review. Host checks and
TrueType EC/NC builds pass. Existing empty/large/fixed-resource diagnostics
remain as recorded below. Native EPS and broader style appearance checks
remain user-run.

## Verified Findings

pdfGeos.c:text retains native character advances and uses glyphPath for
nonstandard outline fonts, changed width/weight and unmapped PDF characters.
TrueType/Adapter/ttpath.c:TrueType_Gen_Path now scales xx by the same width
and weight percentages as the rasterizer. Known standard faces retain PDF
text. Ordinary bitmap fonts and TS_OUTLINE use native tiles.

pdfRaster.c uses separate 256x8 RGB and mono bitmaps (6400 pixel bytes in
total). Each pass uses its own window and the normal native drawing entry.
MM_SET with CMM_ON_BLACK cleared marks mono coverage independently of color. The source GState is
saved, attached to a private bitmap window, and restored before destruction.
Page/DPI/tile transforms belong to the window. Tile origins preserve 8x8 mask
phase. Bitmap slices get complete local headers and retained palettes after
shared row and palette validation through PdfImageCheckBegin.

Kernel bounds copy only part of a supplied GState. The replay prologue adds
text attributes. Saved-field bounds omit automatic hyphens and use TextMode;
font metrics provide a conservative margin. Empty fields avoid the native
bounds loop. Retained paths and brush polylines use page bounds.

Standard text objects draw inline graphics separately from saved text fields:
Library/Text/TextLine/tlCommonDraw.asm:CommonFieldDraw, DrawEmbeddedGraphic.
No new inline-graphic callback interface was added.

## Changes

Uncommitted source changes: PDF pdfGeos.c, pdfImage.c/.h, pdfStream.asm,
pdfBitmap.h, pdfWriter.h, local.mk, pdf.gp, README and Notes/todo; new
pdfRaster.c and Test/Raster.c, Test/check.sh, Test/NO_MKMF. Also changed
TrueType/Adapter/ttpath.c and Appl/SDK_C/PDFPrint/pdfprint.goc.
Installed PDF Makefile/dependencies were generated with mkmf/pmake depend.
local.mk keeps the original object/resource order and appends pdfRaster.
Continuity files are untracked. AGENTS.md has the resume rule (git-ignored).
The portable pdfWriter.c is unchanged.

Outside the repository, swat.rc has send pdf, send truetype, send pdfprint
and explicit paths for both PDF geodes using the selected EC/NC filename.
Its last line is c. The graphics/font wiki entries record the source findings.

## Verification

EC/NC builds through aihelp.py completed for the PDF library, PDF printer,
TrueType driver and PDFPrint application. pmake lib published pdf.ldf for the
printer integration build. The initial missing-ldf failure was resolved.

Watcom Linux host tests pass. They compile the actual tile controller with
real CInclude structures and drawing stubs, then test transparency, white
foregrounds, mask phase across a tile boundary, palette validation, and
allocation/file/playback/row error cleanup. pdftoppm checks visible pixels.
The printer escape ABI check passes. Diff whitespace, ASCII source and line
ending checks pass. No temporary test output remains.

Remaining diagnostics: PDF pdfGeos_TEXT/pdfShape_TEXT and TrueType
 ttraster_TEXT code-size warnings; fixed-memory size warnings; a generated
empty ttadapter_TEXT segment; unused PrintClearStyles in the shared printer
no-style module. These concern existing modules, generated layout or shared
stubs. No compile/link errors remain. Splitting existing resources or changing
shared printer stubs was left outside this feature change.

## Decisions

Preserve PDF 1.1, bounded memory and existing exports. Use native drawing for
masks/hatches/bitmap fonts/outline text rather than duplicating device rules.
Use native paths for outline fonts; do not add font embedding. Paths and tiles
are not searchable text. All agreed deferred features remain deferred.

## Runtime Evidence and Repair

The user supplied an ILLEGAL_HANDLE trace from VMDirty/HugeArrayDirty during
native saved-field drawing. It passes through Clr24MaskInfo and the VidMem
region/rectangle cleanup. The old PDF renderer selected BM_EDIT_MASK on a
color bitmap. That route dispatches through Clr24MaskInfo and MonoEditMask.
The exact low-level driver defect was not established from the trace alone.
The decoded C frame arguments are inconsistent; do not assume gs was zero.

The PDF renderer now creates normal RGB and mono bitmaps. It no longer calls
GrSetBitmapMode or creates a BMT_MASK destination. It reads 32 coverage bytes
and 768 RGB bytes as separate row parts, releasing each HugeArray lock first.
Both GStates are destroyed on every cleanup path, including failure while
creating the second bitmap. Coverage also clears CMM_ON_BLACK because native
ModeSET otherwise can write zero according to the source color mapping.

The updated Watcom host tests enforce the two unmasked destination formats,
separate row sizes, transparent white pixels, tile phase, color mapping, and
second-bitmap creation failure cleanup. Tests and the printer ABI check pass.
PDF EC/NC builds succeed. The unchanged large pdfGeos_TEXT/pdfShape_TEXT and
fixed-memory warnings remain; no compiler/linker errors were reported.
Only PDF backend code, its host test and README were changed in this repair.
The wiki records confirmed dispatch and MM_SET mapping rules, not a guessed
cause of the illegal handle. swat.rc already sends the rebuilt PDF backend,
includes the other rebuilt geodes, and still ends in c. No test output remains.

## Open Issues

The second native run still fails. There is no confirmed rendering fix yet.
Near-frame naming cannot identify the actual video entry reliably. The next
required evidence is the automatic bad-handle/block/tile report in swat.rc.
Other application acceptance checks from README also remain.

## Next Action

The next Swat attach to the existing fatal stop, or a new matching failure,
will print the PDF/HUGEARRAY report automatically. Use that report to identify
the corrupt block or invalid lifetime before changing rendering code again.
No manual Swat commands are required. Keep GEOS stopped here.

## Resume Instructions

Read AGENTS.md, PLAN.md and this document, then compare git status and source.
All feature changes remain uncommitted. Do not repeat the implementation or
revert the user's other work. Continue D from actual native evidence.

## Second native failure and automatic report

The second supplied trace reaches VMDirty/HugeArrayDirty from a saved text
field (135-byte record), with valid-looking C arguments. It again labels a
near frame Clr24MaskInfo, but mainMain.asm:161 is the normal color dispatch,
not editMask. The previous mask-edit diagnosis was too narrow. Swat's near
frame labels alone do not establish the active video entry.

swat.rc now defines geos::ILLEGAL_HANDLE. The existing why handler calls it
automatically. It reports only a stack containing CheckHandleLegal,
HugeArrayDirty and PDFRASTERPAINT. It captures rejected BX, the array DS and
first eight header words, actual heap handle/base/owner/flags/lock count,
video CS and cached stride/data offset if symbols resolve, and PDF pass,
x/y, VM file/window, and both bitmap handles/states. It restores the selected
frame, tolerates unavailable locals, and prints no complete page/context.
An attach-time check also invokes it if the target is already in FatalError.
The user's commented send pdfprint line is preserved; swat.rc ends in c.

A host Tcl harness checked the helper's control flow and data formatting,
filtering, missing-locals path and frame restoration. Host adapters account
for Swat's old string-match argument order and outer defsubr syntax. The
actual target inspection is not host-tested. No GEOS process was started.

Only a misleading source comment in pdfRaster.c changed in this round.
PDF EC/NC rebuild succeeded with the same existing large-code/fixed-memory
warnings. The next necessary evidence is the automatic PDF/HUGEARRAY report.
Do not claim the crash fixed or change more rendering paths without it.

## Confirmed cause and repair (limit checkpoint)

The user's latest report shows the RGB pass at x=512, y=832. The locked
HugeArray data block is 1584 bytes and its first eight header words are zero.
The handle is zero, not freed: its resident heap block remains locked.

Confirmed producer defect: Driver/Font/TrueType/FreeType/ttraster.c:
Vertical_Region_Sweep_Span rounds the left endpoint upward and the right
endpoint downward, but does not check e1 <= e2. A subpixel span such as
1.25..1.75 becomes (2,1), an empty inclusive region span.

Confirmed consumer defect: Driver/Video/VidCom/vidcomOutput.asm:
DrawLRClippedRect does not reject left > right after clipping. DrawSimpleRect
passes DX=right-left=-1 to Clr24/clr24Output.asm:DrawOptRect. INC DX makes
CX zero, but optLoop1 executes before LOOP. LOOP wraps zero to 65535 and
writes 65536 RGB pixels, wrapping the segment and zeroing its header when
printing black text. This matches the reported zero header and dirty failure.

Two small changes have just been made, preserving existing CRLF endings:
- ttraster.c rejects e1 > e2 before storing a span.
- vidcomOutput.asm rejects SI > DI after clipping, also protecting output
  from previously cached invalid glyph regions. One-pixel spans remain valid.

Completed checks and build results:
- Extracted the actual Vertical_Region_Sweep_Span from HEAD and the working
  source and compiled both with installed Watcom wcl386 for Linux. Checked
  rounded/clipped/subpixel spans, zero-width destinations, valid one-pixel
  spans and output guards. The original fails; the fixed source passes.
  The temporary geode-local fixture and all generated files were removed.
- TrueType and VidMem EC/NC builds through aihelp.py succeed. Added the
  missing static Lock_Render_Pool prototype and LONG annotations at
  VidCom/vidcomRaster.asm:handleNormalBitmap and DumbCom/dumbcomUtils.asm:
  SetDither to resolve the prototype and double/triple-jump warnings.
- Remaining TrueType diagnostics: empty ttadapter_TEXT (EC/NC), large
  ttraster_TEXT (EC), fixed-memory reduction advice (EC/NC). These require
  existing resource-layout work beyond the small span correction.
- Remaining VidMem diagnostics: two NOPs inserted in Clr4/Clr8/Clr24 escape
  dispatches (EC/NC); unused bigDitherRotY (EC/NC) and DrawNOTRect (EC);
  large cmykgroup and monogroup (EC/NC), and clr8group (EC). These come
  from existing code/layout. No unrelated dispatch, variable or resource
  restructuring was made.
- swat.rc includes send truetype and send vidmem, preserves the user's
  commented send pdfprint, and ends in c. Keep the automatic failure
  report until native confirmation; video-cache address parsing in that
  report is still unavailable, but block/tile values were sufficient.
- Updated the reusable span/count contract in pcgeos-tools/wiki/
  graphics-font-callbacks.md. Source line endings remain CRLF.

NEXT ACTION: the user must rerun native printing after both updated drivers
are transferred. Do not claim runtime confirmation from the host test. No
GEOS process was started here. Changes remain uncommitted. The user reports
the five-hour usage limit is near; use this handoff to resume without
repeating feature implementation.

## PDF inspection after interrupted print

The user reported a corrupt gbuild PDF, then confirmed the job apparently
had not finished before shutdown. Inspected the original, without changing it:
/home/konstantinmeyer/gbuild/localpc/ENSEMBLE/DOCUMENT/UNNAMED.PDF
File size: 42,993,664 bytes. No xref, trailer, startxref or %%EOF is present.
Page 1 is complete (content object 17, length object 18, page object 19).
Page 2 content object 20 refers to length object 21, which was never written.
The file ends during inline image data on page 2. This explains pdfinfo's
missing object 21, stream-length and trailer errors; there is no evidence
of an xref-offset serialization error in a completed document.

Page 1 stream length is exactly 23,631,412 bytes, matching object 18. All
72,408 RGB inline images have their expected hex data lengths and closing
EI markers. 37,694 of those image payloads are entirely white. A temporary
copy with page 2 removed and a page tree/xref/trailer added passes pdfinfo
and renders via pdftoppm at 72 dpi without diagnostics. Visual inspection
shows a readable Ensemble Installation Help page. The temporary PDF and
PNG were deleted; the original file was not modified. No geode source
changed and no GEOS instance was started for this inspection.

NEXT ACTION: finish one native print job before checking PDF validity.
The very large output (about 23 MB per text page in this sample) remains
a PR concern: the native text raster route produces many small RGB image
tiles, including entirely clipped/white payloads. Do not treat incomplete
output from shutdown as a new writer corruption defect. Runtime acceptance
and practical raster-output size/performance still need review.

## Unresolved print hang and new automatic diagnostics

The user corrected the previous inspection conclusion: the job appeared
complete but apparently hung internally and never actually finished. The
missing trailer only proves incomplete output; shutdown is not an established
root cause. The user confirmed GEOS is now shut down. The earlier 42,993,664
byte DOCUMENT/UNNAMED.PDF is no longer present. The WASTE/UNNAMED.PDF is an
older, 2,653,184-byte file; do not substitute it as current hang evidence.

No hang cause or hang fix has been established. The tile/image loops and
finalization path were inspected, but an actual stopped stack or progress
trace is needed to distinguish long rendering, replay, VM or stream waits.
Do not tell the user simply to wait for printing to finish again.

Added temporary EC diagnostics (remove after the hang is resolved):
- pdfRaster.c: PDF_RASTER_PROGRESS (504ah) before the first tile and every
  64 attempted tiles in each record. Only EC builds allocate the word counter
  or emit notices. NC rendering and output behavior are unchanged.
- pdfGeos.c: PDF_PAGE_COMPLETE (504bh) after PdfEndPage, and PDF_JOB_COMPLETE
  (504ch) after PdfFinish, before the context is released. Both show error
  state, so an error notification is not mistaken for successful completion.
- pdfStream.asm: appended the three private warning names.
- swat.rc: the warning callbacks report completed page count, output bytes
  and error. Raster notices also show opcode, record size, tile count, x/y
  and bounds. They return zero so Swat continues automatically.
- swat.rc: pdf-stall-report runs on attach and scans spooler threads for
  PDF translation/raster/finalization frames. It prints at most 20 stack
  frames per matching thread plus relevant locals. It restores the original
  thread and selected frame, tolerates unavailable locals and is silent when
  no PDF work is active. Existing illegal-handle diagnostics remain.

Verification: host Tcl adapters checked warning callback continuation,
progress values, active-thread filtering, missing locals and thread/frame
restoration on a stack-report error. The PDF tile/transparency/palette/cleanup
host suite passes. Final PDF EC/NC builds succeed through aihelp.py.
Remaining diagnostics are the existing large pdfGeos_TEXT (EC/NC), large
pdfShape_TEXT (EC), and fixed-memory advice (EC/NC); resource restructuring
is outside this diagnostic change. An initial missing ec.h include in
pdfRaster.c was corrected; the final build has no prototype/link errors.
Line endings remain LF for these three PDF source files. Swat retains all
required send lines, the user's commented pdfprint line and its final c.
All temporary test files were removed. No GEOS process was started.

NEXT ACTION: the user must reproduce with the rebuilt EC PDF library and
the earlier updated TrueType/VidMem drivers. Review progress/page/job notices.
If it stalls, reattach Swat to capture the stopped PDF spooler stack
automatically. No manual Swat commands are needed. Keep GEOS stopped here.
Changes remain uncommitted. Continue from native evidence, not a guessed
shutdown or throughput diagnosis.

## Completed print, font mismatch and empty-raster work

The user supplied successful final diagnostics:
- PDF_PAGE_COMPLETE: completed pages=2, bytes=28630199, error=0.
- PDF_JOB_COMPLETE: completed pages=2, bytes=28630795, error=0.
- filestr exited; spool thread 1 exited zero.
The current DOCUMENT/UNNAMED.PDF is complete, has two streams/pages and a
proper xref/trailer/%%EOF. pdfinfo reports two Letter pages, PDF 1.1, with
no diagnostics. Do not continue to label this run an unresolved infinite loop.

The user identified the source template as Employee Evaluation. The source
file is Tools/build/product/bbxensem/Userdata/Template/NewWrite/employee.000.
The runtime document is gbuild/localpc/ENSEMBLE/EMPLOYEE.000. The completed
PDF now shows the employee evaluation form, not the older Installation Help
test. No user document or PDF was changed during inspection.

Read the actual VM character element arrays (VM block 0038h, chunk 0010h;
38-byte VisTextCharAttr records, 12-byte TextElementArrayHeader). The main
array has Nimbus URW Roman (1000h), URW Sans (1200h), Franklin Gothic (1204h),
solid mask SDM_100 (25), PT_SOLID, and no TS_OUTLINE. A separate single-record
array (00b0h) uses Berkeley (0202h). Template and saved document arrays match.
The target's FREEGEOS/600BETA/BOOT/NETEC.INI, [FontMapping], has NimbusRoman
20480 (5000h), NimbusSans 20992 (5200h), NYTFranklin 20996 (5204h). The
matching TrueType files are installed.

Root cause of excess rasterization: PDFFONTISOUTLINE directly read
GS_fontAttr.FCA_fontID and called FontDrFindFontInfo, an exact lookup, before
the kernel resolved manufacturer substitution. Missing Nimbus IDs were
classified as bitmap-only despite available TrueType outline replacements.
FindFont/SubstituteFont -> LibFindBestFace/IsFontAvailable resolves these
IDs and writes the effective font/size/style back into the GState.

Repairs:
- pdfStream.asm: PDFFONTISOUTLINE and PDFGENCHAR call FontDrLockFont while
  the GState is locked, release its font handle, then inspect the resolved
  font ID. The GState and info-block locks remain balanced.
- pdfGeos.c:text resolves the native font before copying font ID, size/style.
  Mapped TrueType faces can use native vector outlines. Native printing
  after this repair is not yet confirmed; do not promise a measured size.
- pdfRaster.c now renders mono coverage first. Empty coverage skips RGB
  replay. Within this loop pass=0 now means mono, pass=1 RGB (the older
  illegal-handle reports used the old order).
- pdfImage.c/h: skip fully hidden fragments while still consuming and
  validating partial input rows. One private word tracks tile visibility.
  Preserve covered white foreground pixels; do not remove images by color.
- swat.rc: removed recordP[0] from the required progress report because that
  typed pointer expression raised Var_Fetch VOID on native Swat. Required
  x/y/size now print before optional tile-count/bounds locals. Host callback
  checks pass, including optional-local failure. Native report after this
  change is not yet verified.

Tests and findings:
- Watcom host controller/image suite passes, including transparent-white
  output, all-empty coverage (six mono draws and no RGB draws), no PDF bytes
  for a hidden row, seven-byte RGB input chunks across a hidden fragment,
  visible white pixel over black background, palette validation and cleanup.
- PDF EC/NC builds through aihelp.py succeed. Remaining diagnostics are
  existing large pdfGeos_TEXT (EC/NC), large pdfShape_TEXT (EC), and fixed
  memory reduction advice (EC/NC). No new compiler or linker warnings remain.
- Offline inspection found 45,205 zero-rectangle-clipped RGB fragments using
  13,809,519 bytes of the completed 28,630,795-byte PDF. Deleting only these
  fragments and rebuilding temporary stream lengths/xref gives 14,821,276
  bytes. This is an offline size estimate, not measured new native output.
- Do NOT claim pixel-identical render comparison: Poppler and Ghostscript
  renders of the filtered copy differ at some ink edges. At 72 dpi Poppler
  differences are up to 15 gray levels; at 300 dpi without AA some formerly
  white pixels become black. All changed Poppler pixels darken. Omitting
  zero-coverage fragments has the intended no-paint semantics, now checked
  independently over a black background. Native appearance still needs a
  comparison. Temporary reconstructed PDFs/PNGs and fixtures were removed.
- One initial black-background host assertion assumed exact clip-edge pixel
  placement at 72 dpi; image clip edges can include adjacent renderer pixels.
  The final test asserts the entire hidden row stays black, the covered white
  pixel is present and the far background stays black. It passes.
- Updated README and the reusable font-resolution wiki entry. Source line
  endings are preserved. swat.rc still sends pdf/TrueType/VidMem, preserves
  the user's commented pdfprint line and ends with c. No GEOS was started.

NEXT ACTION: print Employee Evaluation with the rebuilt PDF library. Confirm
that the ordinary text now follows the vector path and compare file size,
time and appearance. True bitmap fonts, non-solid masks, hatches and outline
text still require native raster fallback. Standard PDF font substitution
for mapped TrueType faces is not newly generalized; native outlines preserve
the actual face. Keep the agreed initial SBCS limits. Remove temporary
progress notices after native acceptance. All changes remain uncommitted.

## Font semaphore regression after the substitution repair

The next native run produced only 1024 bytes in DOCUMENT/UNNAMED.PDF.
The file stops in the initial font dictionaries, before a page stream is
flushed. pdfinfo reports missing trailer/xref. The user confirmed there
were no PDF_JOB_COMPLETE or spool-thread completion messages. This is
incomplete output from a blocked job, not a completed blank PDF.

A concrete error was introduced in the previous font-substitution repair:
PDFFONTISOUTLINE and PDFGENCHAR called FontDrLockFont then MemUnlock.
DoFontLock calls HandleP for a non-default font. MemUnlock releases only
the memory lock and leaves that semaphore held. The next access can block
on HandleP with no fatal-error warning. The correct pair is
FontDrLockFont / FontDrUnlockFont; the latter calls NearUnlockFont, which
releases the memory lock and calls HandleV for a non-default font.
Evidence: Library/Kernel/Graphics/graphicsChars.asm:DoFontLock,
FontDrUnlockFont, NearUnlockFont. PDFSCRIPTY already uses the correct pair.

The two incorrect calls in pdfStream.asm now use FontDrUnlockFont. The
GState MemLock/MemUnlock pair remains unchanged. The source stays LF.
The reusable wiki entry now explicitly names the required unlock function
and semaphore contract. No new abstraction, diagnostic or test was added
for this two-line correction.

Verification: PDF EC/NC builds through aihelp.py succeed. Remaining
warnings are unchanged: large pdfGeos_TEXT (EC/NC), large pdfShape_TEXT
(EC), and fixed-memory reduction advice (EC/NC). These existing resource
layout warnings remain outside the two-line lock correction. Diff checks,
LF endings, the send pdf entry/final c in swat.rc, and scratch cleanup pass.
All three FontDrLockFont sites in pdfStream.asm now use FontDrUnlockFont.

NEXT ACTION: the user must restart GEOS before reprinting Employee
Evaluation, to clear the semaphore held by the old code. Sending a replacement file does not release the old runtime lock.
The font-selection repair and raster optimizations still require native
appearance/size/time confirmation after this correction. No GEOS instance
was started or controlled by the agent. All changes remain uncommitted.

## Completed vector output with overlapping glyphs

The user reported the job finished but boxes were present with missing or
overlapped text, then clarified that characters were drawn over each other.
Inspected DOCUMENT/UNNAMED.PDF directly: 1,483,960 bytes, two Letter pages,
PDF 1.1, valid xref/trailer, pdfinfo and pdftoppm without diagnostics. Page 1
has 2071 glyph fills and no text/image operators. Glyph coordinates stay
near the local origin (for example, the NAME field glyphs around x=0..8,
y=-7..0) despite correct surrounding box/object translations. The rendered
page shows small black piles at object origins. The original PDF was not
changed. The font-ID and semaphore repairs are now observed to reach
complete vector output, but this run is not appearance acceptance.

Confirmed coordinate contract: GEOS stores GS_penPos in transformed
coordinates. graphicsUtils.asm:GetDocWWFPenPos inverse-transforms it with
the current GS_TMatrix. GrGetCurPos rounds the resulting document position.
TrueType_Gen_Path reads GrGetCurPos and applies that position with
GrApplyTranslationDWord before the font transform. glyphPath had set its
caller placement and Y inversion without resetting its temporary pen. The
subsequent font-driver pen translation canceled the requested placement,
with only rounding remnants left.

Repair in pdfGeos.c:glyphPath:
- Call GrMoveTo(string, 0, 0) after translation/scale and before PDFGENCHAR.
  This sets a real document-zero pen under the final caller matrix.
- Consume the first GR_MOVE_TO in the recorded stream as the setup move,
  without adding it to the output path or setting contour. Later moves
  still begin real contours. Empty spaces remain valid; missing non-space
  outlines still fail rather than being accepted as a setup-only contour.

Verification:
- Extracted the actual glyphPath and GlyphPoint functions and compiled them
  with installed Watcom for Linux, real GEOS headers and a small model of
  transformed pen storage / inverse document queries and driver prologue.
  The function receives fractional origins 40.25/60.75 and baseline 100.5.
  Checks pass for separate glyph placement, script half-scale, an existing
  retained-path callback with parent translation, space and missing outline,
  with no extra setup contour and balanced cleanup. Reversing the placement
  change makes the same regression fail as expected. This is a host model,
  not execution of the native font driver.
- PDF EC/NC builds through aihelp.py succeed. Existing warnings remain:
  large pdfGeos_TEXT (EC/NC), large pdfShape_TEXT (EC), and fixed-memory
  reduction advice (EC/NC). No new compiler/linker diagnostics remain.
- Updated the existing font-outline contract in the graphics-gstring-c-api
  wiki entry with source evidence. The temporary host fixture and PDF/PNG
  inspection files were removed. No target was started or controlled.

NEXT ACTION: print Employee Evaluation with the rebuilt PDF library. Verify
text is readable at its intended positions, not merely that the job ends or
the PDF validates. Compare spacing, script text and normal/nonstandard fonts
as part of the original acceptance checks. Keep the font substitution and
lock fixes, small raster improvements and agreed SBCS limits. All changes
remain uncommitted.

## Additional ttpath.c review with Watcom host tests

The user confirmed Employee Evaluation now works, then requested an
additional review of the sensitive TrueType outline change. Reviewed the
9-line ttpath.c change in commit 4cdb80e66 against its parent. No driver or
other production code changed during this review.

Scope and callers:
- Only local TM_e11 horizontal scale is changed. The getters read the same
  raw GState width/weight used by TrueTypeGenWidths/TrueTypeGenChar and
  TrueTypeGenInRegion. There is no new ABI, resource identity, persistent
  state, allocation or retained lock in this change.
- TT_Load_Glyph is called without TTLOAD_SCALE_GLYPH. FreeType clears hint
  processing when scaling is disabled, so outlines arrive in design units.
  CalcScaleAndScaleOutline normalizes them to the 1000-unit grid; width and
  weight are not already baked into that outline. No duplicate percentage
  scale was found in this path.
- EPS DownloadFont creates its own recording GState at normal width/weight.
  AddMetricsStyles applies source-run width/weight separately. This route
  therefore does not double-apply the correction. No live EPS test was run.

Host checks used installed wcl386 -bt=linux -zp1, the real GEOS and driver
headers, source-extracted CalcTransformMatrix, InitDriversTransformMatrix
and CalcScaleForWidths, plus the exact new arithmetic block from
TrueType_Gen_Path. Small C89 math adapters model the native 16.16 unsigned
division and signed product bits 16..47 (including sign corner checks).
Both matrix routes used a common 1000-unit em grid to compare the percentage
arithmetic without conflating pre-existing glyph normalization quantization.
These checks do not execute native font loading, outline conversion or EPS.

Results:
- 3,328 default matrices (13 sizes/raw boundary values x 256 style masks)
  are byte-identical before/after the patch at width=weight=100.
- 1,101,824 width/weight cases cover all 256 x 256 byte combinations across
  16 geometric-style combinations at 12.25 pt, plus selected percentage
  extremes and all those styles at 13 point-size/raw boundaries.
- Every matrix component except e11 remains byte-identical to the original.
  There is no new negative/wrapped horizontal scale in the checked range.
- Every adjusted outline e11 equals the existing CalcScaleForWidths advance
  scale exactly on the common em grid. Non-script region matrices also match
  exactly. Script region matrices differ through multiplication order: the
  maximum observed difference is 2/65536 in documented width 25..200 and
  weight 75..125 ranges, or 5/65536 at extreme byte values (255/255).

Non-blocking review findings:
- Lines 225-226 always evaluate both percentage multiplications. Even at
  100/100 this adds two kernel fixed-point divisions and two multiplies per
  generated glyph. The region and advance routines guard normal attributes.
  Recommend the same guards here; no change was made during this review.
- A separate, pre-existing CalcTransformMatrix issue appears for fake bold
  plus script: its reused scaleFactor also changes yy, whereas the region
  renderer keeps bold out of yy. The patch leaves that old behavior intact.
  Treat it as a separate driver issue rather than attributing it to this
  horizontal correction.

The first exploratory script-region comparison used an overly tight four-LSB
expectation; the extreme-byte sweep exposed five LSB. Follow-up comparisons
confirmed exact agreement with the independent advance-width routine and
quantified the region-route rounding difference as above. It was not hidden
or changed into a claim of bit-identical raster output.

Compilation of the final host fixture had no diagnostics, and all asserted
checks passed. Temporary source, executables and the geode-local Test folder
were removed. No geode rebuild was needed because production code was not
changed; GEOS was not started. The repository wiki now records the supported
cross-function scaling and EPS contracts.

## Corrected ttpath.c review findings

The user explicitly requested correction of the review findings. Changed
only Driver/Font/TrueType/Adapter/ttpath.c in production code, preserving
its LF line endings:
- Read each width/weight percentage once into a byte. Skip MUL_100_WWFIXED
  when the attribute is FWI_MEDIUM or FW_NORMAL. The normal case avoids
  two fixed-point divisions and two multiplications.
- CalcTransformMatrix keeps the original vertical scale separately. Fake
  bold continues to modify horizontal scale. Script text halves horizontal
  and vertical scales independently, so fake bold no longer increases
  script height. Horizontal scale, italic shear and script translation
  preserve their previous values. No ABI, resource or persistent data change.
- Kept percentage multiplication order, which agrees with advance-width
  scaling. Small script rounding differences against the region X matrix
  are not a separate behavior defect and were not altered.

Host regression: used the installed Watcom compiler, real GEOS/driver
headers, the exact current and HEAD matrix functions/arithmetic blocks,
and the independent InitDriversTransformMatrix / CalcScaleForWidths source.
A small C89 fixed-point model uses native signed-product truncation and
unsigned integer-divisor rules. Checks pass for 1,105,152 matrices: 3,328
default-attribute/style combinations, the full byte percentage sweep over
16 geometric-style combinations, and representative percentage extremes
at 13 raw point-size boundaries. All horizontal scale, shear, translation
and other fields are unchanged from HEAD; all vertical scales match the
region renderer on the common 1000-unit em grid. The intended height
correction was exercised in 409,536 cases. Exact advance-scale agreement
is retained.

Math/getter counts also pass: 100/100 uses one base-scale division and no
multiply; one non-default attribute uses two divisions/one multiply; both
non-default use three divisions/two multiplies. Each attribute getter is
called once. These counts exclude unrelated glyph-loading operations.
The temporary geode-local host fixture and Test folder were removed before
the geode build. No GEOS process was started.

TrueType EC/NC builds through aihelp.py succeed. The unchanged diagnostics
are an empty ttadapter_TEXT segment (EC/NC), large ttraster_TEXT (EC), and
fixed-memory reduction advice (EC/NC). These are existing module/resource
layout issues; restructuring those resources is outside this small transform
correction. No new compiler or linker diagnostics remain. Diff checks,
source LF endings, the send truetype entry/final c in swat.rc and scratch
cleanup pass.

NEXT ACTION: the corrections are ready for review. Native EPS and broader
style appearance checks remain user-run before PR acceptance. Keep all
earlier accepted PDF limits. No commit or push was made.
